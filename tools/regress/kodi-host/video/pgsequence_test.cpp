// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// pgsequence_test.cpp (2.0: "the subtitles of a 3D Blu-ray sometimes go 2D"): the plane offset sequence that a subtitle
// stream follows, which a Blu-ray playlist names for each play item (its stereoscopic table), followed into each play
// item as its pictures are shown (CSequenceHistory of PtsOffsetHistory.h of the tree), with the store of the disc's
// plane offsets of the tree (BlurayOffsetMetadata.cpp) and a model of the player around them, as CVideoPlayer has them
// (ptsoffset_test.cpp, with the offset of each picture as it was read): the demuxer reads ahead of what is shown, the
// next play item is joined without the streams opened again, and its clip carries sequences of its own. Each picture
// shown asks for its plane offset (GetSubtitlePlaneOffset()): none means the subtitle at the screen, flat.
//  - a play item whose playlist names sequence 1 of two, then one that names sequence 0 of one, read 1, 3 and 8 s
//    ahead: before, the sequence of the first play item was asked of the second, which has none: flat;
//  - a seek back into the first play item after the second was read, and one into the second;
//  - three play items, the middle one naming none (the title places that stream at the screen there, as it says);
//  - one play item (nothing changes), and the history itself;
// And the source of the tree: where the player follows the play item read, and asks with the sequence of the picture.
// Built with -DOLD_RULE the sequence of the play item that the stream was opened in is asked of all, as before; with
// -DNOW_RULE the one of the play item read is asked of every picture shown, also of those read before it: both must
// fail. Prints "ok:"/"FAIL:" lines, then "PG-SEQUENCE PASSED|FAILED (<n> failed)".
#include "cores/VideoPlayer/DVDDemuxers/BlurayOffsetMetadata.h"
#include "cores/VideoPlayer/PtsOffsetHistory.h"

#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
int Count(const std::string& text, const std::string& what)
{
  int n = 0;
  for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1))
    ++n;
  return n;
}
// the body of a function of the source, from its name to the first line that closes a block at column 0
std::string Body(const std::string& text, const std::string& head)
{
  const size_t at = text.find(head);
  if (at == std::string::npos)
    return {};
  const size_t end = text.find("\n}\n", at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

namespace B = KODI::VIDEO::BLURAY;
namespace P = KODI::VIDEOPLAYER::PTS_OFFSET;

constexpr double TB = 1000000.0; // DVD_TIME_BASE
constexpr double FD = TB * 1001.0 / 24000.0; // a frame at 23.976
constexpr int GOP = 24;

struct Item
{
  double rawStart; // the demuxer's time of its first picture
  int frames;
  std::vector<int> offsets; // what each sequence that its clip carries asks for
  int sequence; // the one its playlist names for the subtitle stream, or -1 (none)
};

struct Result
{
  int flat = 0; // pictures shown with no offset where their play item names one: the subtitle at the screen
  int wrong = 0; // with another offset than their play item's sequence asks for, or one where it names none
};

// One playback: the pictures of the play items in order, read `ahead` pictures before they are shown; a seek (flush)
// to picture `seekTo` when picture `seekAt` is shown (-1: none)
Result Play(const std::vector<Item>& items, int ahead, int seekAt = -1, int seekTo = -1)
{
  struct Pic
  {
    double raw;
    int item;
    int index; // in its play item
  };
  std::vector<Pic> pics;
  for (int c = 0; c < static_cast<int>(items.size()); ++c)
    for (int i = 0; i < items[c].frames; ++i)
      pics.push_back({items[c].rawStart + i * FD, c, i});

  B::COffsetMetadataStore store;
  P::CHistory offsetRead; // m_offsetRead
  P::CSequenceHistory sequenceRead; // m_sequenceRead
  double offsetPts = 0.0; // m_offset_pts
  double lastPlayer = -1.0;
  int lastItem = -1; // the play item of the last picture read (the player's continuity)
  // the stream is opened in the first play item (UpdateSubtitleOffsetSequence(), OpenStream())
  int evaluated = 0; // m_subtitleOffsetPlayItem
  int now = items[0].sequence; // m_subtitleOffsetSequence
  offsetRead.Reset(offsetPts);
  sequenceRead.Reset(now);
  std::vector<double> player(pics.size(), 0.0);

  int read = 0;
  bool seeked = false;
  Result r;
  const auto readOne = [&](int n)
  {
    const Pic& pic = pics[static_cast<size_t>(n)];
    // CheckContinuity(): the jump of the times at the next clip
    if (lastItem >= 0 && pic.item != lastItem)
    {
      const double want = lastPlayer + FD;
      offsetPts += (pic.raw - offsetPts) - want;
      offsetRead.Changed(pic.raw - offsetPts, offsetPts);
    }
    lastItem = pic.item;
    player[static_cast<size_t>(n)] = pic.raw - offsetPts;
    lastPlayer = player[static_cast<size_t>(n)];
    // FollowSubtitleOffsetPlayItem(): the play item read is not the one the sequence was named by
    if (pic.item != evaluated)
    {
      evaluated = pic.item;
      now = items[pic.item].sequence;
#if defined(NOW_RULE)
      sequenceRead.Reset(now);
#elif !defined(OLD_RULE)
      sequenceRead.Changed(player[static_cast<size_t>(n)], now);
#endif
    }
    // the dependent view: the offsets of a GOP with its first picture, every sequence of its clip
    if (pic.index % GOP == 0)
    {
      const Item& item = items[pic.item];
      B::OffsetMetadata m;
      m.sequences = static_cast<unsigned int>(item.offsets.size());
      m.frames = GOP;
      for (const int offset : item.offsets)
        m.offsets.insert(m.offsets.end(), GOP, static_cast<int8_t>(offset));
      store.Add(pic.raw, FD, std::move(m));
    }
    else
      store.NoteFrame(pic.raw);
  };

  for (int shown = 0; shown < static_cast<int>(pics.size()); ++shown)
  {
    if (shown == seekAt && seekTo >= 0 && !seeked)
    {
      seeked = true;
      // FlushBuffers(): OffsetReadAnew() begins both histories again, the sequence with the one of now
      store.Flush();
      offsetRead.Reset(offsetPts);
#if !defined(OLD_RULE)
      sequenceRead.Reset(now);
#endif
      lastItem = pics[static_cast<size_t>(seekTo)].item;
      lastPlayer = pics[static_cast<size_t>(seekTo)].raw - offsetPts - FD;
      read = seekTo;
      shown = seekTo;
    }
    while (read < static_cast<int>(pics.size()) && read <= shown + ahead)
      readOne(read++);
    const double p = player[static_cast<size_t>(shown)];
    const int sequence = sequenceRead.At(p);
    const std::optional<int> got =
        sequence < 0 ? std::nullopt : store.GetOffset(p + offsetRead.At(p), static_cast<unsigned int>(sequence));
    const Item& item = items[pics[static_cast<size_t>(shown)].item];
    // (the first pictures after a seek, before the first GOP read: the title says nothing of them, as always)
    const bool afterSeek = seeked && shown >= seekTo && shown < seekTo + GOP && !got;
    if (item.sequence < 0)
    {
      if (got)
        ++r.wrong;
    }
    else if (!got)
    {
      if (!afterSeek)
        ++r.flat;
    }
    else if (*got != item.offsets[static_cast<size_t>(item.sequence)])
      ++r.wrong;
  }
  return r;
}

std::string Said(const Result& r)
{
  return std::to_string(r.flat) + " pictures flat, " + std::to_string(r.wrong) + " at another depth";
}
} // namespace

int main()
{
#if defined(OLD_RULE)
  std::printf("the rule before (OLD_RULE: the sequence of the play item the stream was opened in): it must fail\n");
#elif defined(NOW_RULE)
  std::printf("the sequence of the play item read for every picture (NOW_RULE): it must fail\n");
#endif
  // sequence 1 of two (3 and 7 pixels), then sequence 0 of one (-4), each clip with its own clock
  const std::vector<Item> two = {{10.0 * TB, 1440, {3, 7}, 1}, {10.0 * TB, 1440, {-4}, 0}};
  for (const int seconds : {1, 3, 8})
  {
    const Result r = Play(two, seconds * 24);
    check(r.flat == 0 && r.wrong == 0,
          "two play items naming sequence 1 of two, then 0 of one, read " + std::to_string(seconds) + " s ahead: " +
              Said(r));
  }
  {
    const Result back = Play(two, 72, 1500, 600);
    check(back.flat == 0 && back.wrong == 0, "a seek back into the first play item: " + Said(back));
    const Result forward = Play(two, 72, 300, 1440 + 23 * GOP);
    check(forward.flat == 0 && forward.wrong == 0, "a seek into the second play item: " + Said(forward));
  }
  {
    const std::vector<Item> three = {
        {600.0 * TB, 1440, {5, 2, 9}, 2}, {40.0 * TB, 960, {1, 1}, -1}, {1200.0 * TB, 480, {-6, 4}, 0}};
    const Result r = Play(three, 72);
    check(r.flat == 0 && r.wrong == 0,
          "three play items, the middle one naming none (flat there, as the title says), read 3 s ahead: " + Said(r));
  }
  {
    const Result r = Play({{10.0 * TB, 2880, {2, 8}, 1}}, 72);
    check(r.flat == 0 && r.wrong == 0, "one play item: every picture at its depth, as before: " + Said(r));
  }
  {
    P::CSequenceHistory h;
    check(h.At(-1e12) == -1 && h.At(1e12) == -1, "a new history: no sequence");
    h.Reset(3);
    h.Changed(100.0, 0);
    h.Changed(200.0, -1);
    check(h.At(50.0) == 3 && h.At(100.0) == 0 && h.At(199.0) == 0 && h.At(250.0) == -1,
          "each part of the player's time with the sequence of its play item");
  }

  // the source of the tree
  const std::string vp = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const std::string asked = Body(vp, "std::optional<int> CVideoPlayer::GetSubtitlePlaneOffset(double pts)");
  check(Count(asked, "const int sequence{m_sequenceRead.At(pts)};") == 1 &&
            Count(asked, "m_subtitleOffsetSequence") == 0,
        "GetSubtitlePlaneOffset() asks with the sequence of the picture's play item");
  check(Count(Body(vp, "void CVideoPlayer::ProcessVideoData("), "FollowSubtitleOffsetPlayItem(*pPacket);") == 1,
        "each video packet read follows its play item (ProcessVideoData())");
  const std::string follow = Body(vp, "void CVideoPlayer::FollowSubtitleOffsetPlayItem(");
  check(Count(follow, "bluray->GetPlayItem() == m_subtitleOffsetPlayItem") == 1 &&
            Count(follow, "UpdateSubtitleOffsetSequence(") == 1 && Count(follow, ", from);") == 1,
        "a play item that is not the one the sequence was named by names it again, from that packet on");
  const std::string update = Body(vp, "void CVideoPlayer::UpdateSubtitleOffsetSequence(");
  check(Count(update, "m_subtitleOffsetPlayItem = bluray->GetPlayItem();") == 1 &&
            Count(update, "m_sequenceRead.Changed(from, sequence);") == 1 &&
            Count(update, "m_sequenceRead.Reset(sequence);") == 1,
        "UpdateSubtitleOffsetSequence(): the play item it asked, from a packet on or for all");
  check(Count(Body(vp, "void CVideoPlayer::OffsetReadAnew()"), "m_sequenceRead.Reset(m_subtitleOffsetSequence);") == 1,
        "a flush begins the sequences again with the one of now (OffsetReadAnew())");
  const std::string bh = Read("xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.h");
  const std::string bc = Read("xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp");
  check(Count(bh, "uint32_t GetPlayItem() const { return m_playItem; }") == 1 &&
            Count(Body(bc, "int CDVDInputStreamBluray::GetSubtitleOffsetSequence("), "const uint32_t item{m_playItem};") ==
                1,
        "the input tells the play item read, and names the sequence of that play item");

  if (failures)
    std::printf("PG-SEQUENCE FAILED (%d failed)\n", failures);
  else
    std::printf("PG-SEQUENCE PASSED\n");
  return failures ? 1 : 0;
}
