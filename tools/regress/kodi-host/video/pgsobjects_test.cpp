// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Forced objects are decoded even when subtitles are hidden. Only their own
// PGS track gets a note, and the player's flags and stream names stay intact.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace
{
enum Codec { OTHER, AV_CODEC_ID_HDMV_PGS_SUBTITLE };
enum Picture { EMPTY, DVDOVERLAY_TYPE_IMAGE };
enum class OverlayMessage { OC_BUFFER, OC_OVERLAY };
struct DemuxPacket
{
  double m_ptsOffset{123.0};
};
struct Overlay
{
  bool bForced;
  Picture type;
  int track{-1};
  double offset{0.0};
  bool hdr{false};
  bool IsOverlayType(Picture wanted) const { return type == wanted; }
  void SetSubtitleStream(int id) { track = id; }
  void SetOfHdrVideo(bool of) { hdr = of; }
  void ToFileTime(double time) { offset = time; }
  bool operator==(const Overlay& rhs) const { return bForced == rhs.bForced && type == rhs.type; }
};
using Line = std::shared_ptr<Overlay>;
struct Group
{
  std::vector<Line> m_overlays;
  bool external;
};
auto InitialiseNewOverlayGroup(const Line& first, bool external)
{
  return std::make_shared<Group>(Group{{first}, external});
}
struct Sink
{
  std::vector<std::shared_ptr<Group>> groups;
  void ProcessAndAddOverlayIfValid(const std::shared_ptr<Group>& group) { groups.push_back(group); }
};
struct Decoder
{
  std::vector<Line> lines;
  size_t next{0};
  bool ready{true};
  OverlayMessage Decode(DemuxPacket*) const
  {
    return ready ? OverlayMessage::OC_OVERLAY : OverlayMessage::OC_BUFFER;
  }
  Line GetOverlay() { return next < lines.size() ? lines[next++] : nullptr; }
};
struct CVideoPlayerSubtitle
{
  Decoder* m_pOverlayCodec;
  Sink* m_pOverlayContainer;
  struct { Codec codec; } m_streaminfo;
  bool m_fromFile;
  int m_subtitleStream{42};
  bool m_hdrVideo{true};
  bool DecodePacket(DemuxPacket* pPacket);
};

enum class StreamType { AUDIO, SUBTITLE };
struct CCurrentStream
{
  int source, demuxerId, id;
};
struct SelectionStream : CCurrentStream
{
  StreamType type;
  Codec codecId;
  bool hasForcedPgs{false};
#include "identity.inc"
};
struct CSelectionStreams
{
  std::vector<SelectionStream> m_Streams;
  bool MarkForcedPgs(const CCurrentStream& current);
};

enum StreamFlags { FLAG_DEFAULT = 1, FLAG_FORCED = 2, FLAG_HEARING_IMPAIRED = 4,
                   FLAG_VISUAL_IMPAIRED = 8, FLAG_ORIGINAL = 16 };
struct SubtitleStreamInfo
{
  std::string name;
  int flags;
  bool hasForcedPgs;
  int language{0};
};
struct SubtitleStreamInfoExt : SubtitleStreamInfo
{
  int streamId{}, languageDesc{};
  bool isDefault{}, isForced{}, isHearingImpaired{}, isVisualImpaired{}, isOriginal{};
  SubtitleStreamInfoExt(int id, const SubtitleStreamInfo& info);
};
namespace KODI::GUILIB::GUIINFO::CGUIInfoUtils
{
int FormatLanguage(int language) { return language; }
}
struct CServiceBroker
{
  static CServiceBroker& GetResourcesComponent()
  {
    static CServiceBroker broker;
    return broker;
  }
  CServiceBroker& GetLocalizeStrings() { return *this; }
  std::string Get(int id) const { return id == 65802 ? "Includes forced lines" : ""; }
};

#include "pgs.inc"

int failures = 0;
void Check(bool pass, const char* what)
{
  std::printf("%s: %s\n", pass ? "ok" : "FAIL", what);
  if (!pass)
    ++failures;
}

void TestPictures()
{
  bool indication = true, sequence = true, timing = true;
  DemuxPacket packet;
  // All sequences up to five pictures, with and without the external file
  // clock. The decoder can return either a display set or a partial packet.
  for (auto codec : {OTHER, AV_CODEC_ID_HDMV_PGS_SUBTITLE})
  {
    for (bool external : {false, true})
    {
      for (bool ready : {false, true})
      {
        for (unsigned n = 0; n <= 5; ++n)
        {
          for (unsigned mask = 0; mask < (1u << n); ++mask)
          {
            Decoder decoder;
            decoder.ready = ready;
            for (unsigned i = 0; i < n; ++i)
              decoder.lines.emplace_back(std::make_shared<Overlay>(
                  Overlay{(mask & (1u << i)) != 0, DVDOVERLAY_TYPE_IMAGE}));
            Sink sink;
            CVideoPlayerSubtitle sub{&decoder, &sink, {codec}, external};
            const bool expected = ready && codec == AV_CODEC_ID_HDMV_PGS_SUBTITLE && mask;
            indication &= sub.DecodePacket(&packet) == expected;
            std::vector<Line> out;
            for (const auto& g : sink.groups)
            {
              timing &= g->external == (external && codec == AV_CODEC_ID_HDMV_PGS_SUBTITLE);
              out.insert(out.end(), g->m_overlays.begin(), g->m_overlays.end());
            }
            sequence &= ready ? out == decoder.lines : out.empty();
            for (const auto& p : out)
            {
              sequence &= p->track == 42 && p->hdr; // (3.1: and each knows that its video is HDR)
              timing &= p->offset == (external ? 123.0 : 0.0);
            }
          }
        }
      }
    }
  }
  Check(indication, "504 combinations of codec, clock, packet status and forced object order");
  Check(sequence, "all objects delivered in order, on the same stream");
  Check(timing, "only external lines move to the file clock");
  Decoder decoder;
  decoder.lines.emplace_back(std::make_shared<Overlay>(Overlay{true, EMPTY}));
  Sink sink;
  CVideoPlayerSubtitle sub{&decoder, &sink, {AV_CODEC_ID_HDMV_PGS_SUBTITLE}, false};
  Check(!sub.DecodePacket(&packet), "an empty replacement is not a forced picture");
  decoder = Decoder{};
  decoder.lines.emplace_back(std::make_shared<Overlay>(Overlay{true, DVDOVERLAY_TYPE_IMAGE}));
  const bool seen = sub.DecodePacket(&packet);
  decoder = Decoder{};
  Check(seen && !sub.DecodePacket(&packet), "no observation leaks into an empty display set");
}

void TestTracks()
{
  const CCurrentStream current{8, 13, 2};
  constexpr auto pg = AV_CODEC_ID_HDMV_PGS_SUBTITLE;
  constexpr auto sub = StreamType::SUBTITLE;
  const std::vector<SelectionStream> others{
      {{9, 13, 2}, sub, pg}, {{8, 14, 2}, sub, pg}, {{8, 13, 1}, sub, pg},
      {current, StreamType::AUDIO, pg}, {current, sub, OTHER}};
  CSelectionStreams tracks{others};
  Check(!tracks.MarkForcedPgs(current), "another source, demuxer, id, type or codec cannot match");
  tracks.m_Streams.push_back({current, sub, pg});
  CSelectionStreams screen = tracks;
  std::reverse(screen.m_Streams.begin(), screen.m_Streams.end());
  Check(tracks.MarkForcedPgs(current) && screen.MarkForcedPgs(current) &&
            tracks.m_Streams.back().hasForcedPgs && screen.m_Streams.front().hasForcedPgs &&
            std::count_if(tracks.m_Streams.begin(), tracks.m_Streams.end(),
                          [](const auto& s) { return s.hasForcedPgs; }) == 1,
        "a stand-in is identified in both lists despite a different order");
  Check(!tracks.MarkForcedPgs(current), "another forced object requires no new notification");
  screen = CSelectionStreams{others};
  screen.m_Streams.push_back({current, sub, pg});
  Check(!screen.m_Streams.back().hasForcedPgs, "a new movie starts without observations");
}

void TestDescription()
{
  bool labels = true, intact = true;
  for (int flags = 0; flags < 32; ++flags)
  {
    for (bool seen : {true, false})
    {
      for (const char* name : {"", "English"})
      {
        const SubtitleStreamInfo info{name, flags, seen, 7};
        SubtitleStreamInfoExt row{4, info};
        std::string expected = name;
        if (seen && !(flags & FLAG_FORCED))
          expected += expected.empty() ? "[Includes forced lines]" : " [Includes forced lines]";
        labels &= row.name == expected;
        intact &= row.streamId == 4 && row.languageDesc == 7 && row.flags == flags &&
                  row.isForced == static_cast<bool>(flags & FLAG_FORCED) &&
                  info.name == name && info.flags == flags;
      }
    }
  }
  Check(labels, "128 combinations of track name, flags and observation");
  Check(intact, "the source name, flags, language and selected id are unchanged");
}
} // namespace

int main()
{
  TestPictures();
  TestTracks();
  TestDescription();
  std::printf("PGSOBJECTS %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
