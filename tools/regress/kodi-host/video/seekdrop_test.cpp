// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: an accurate seek begins with the picture at its target (xbmc/cores/VideoPlayer/SeekDrop.h). With the
// real rules, a simulation of what the player, the decoder and the video thread do with them: the packets before the
// target dropped by their decoding time, or by the time of the picture in a file that has no other
// (CVideoPlayer::CheckPlayerInit()), a decoder that gives the pictures in their order, some packets late, all that it
// holds at the key frame of a closed group, with their times cut to whole microseconds, and that leaves out the
// pictures it may. Streams without B pictures, with one to seven of them in the order of a file or of a pyramid, at six
// rates, with decoding times and without, in one long group or in short closed ones, sought to at every picture, a
// little before it and a little after it: the first one shown is always the first at or after the target, every one
// after it is shown, and no picture is left out that another needs. A target far from its key frame, and a part cut out.
// -DOLD_RULE: from the time of the first packet kept, to the last bit; -DOLD_WITH_PACKETS: all that the decoder gives
// while packets are dropped, up to 250: both as before, and must fail.
// And in the source (KODI_TREE): the player sends the target, and the video thread asks the rules with it.
#include "SeekDrop.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace SD = KODI::VIDEOPLAYER::SEEK_DROP;

namespace
{
int g_checks = 0, g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok && ++g_failures <= 20)
    std::printf("FAIL: %s\n", what.c_str());
}

constexpr double NONE = DVD_NOPTS_VALUE;

struct Packet
{
  int picture; //!< its place in the order that the pictures are shown in
  double dts;
  double pts;
  bool key; //!< of a closed group: the decoder gives all it holds
  bool needed; //!< another picture is made from it
};

struct Stream
{
  int bs;
  bool pyramid;
  double frame;
  bool dts;
  int pictures;
  int group; //!< 0: one
};

struct Coded
{
  int picture;
  bool needed;
};

// the B pictures between two others, in the order that they are decoded in
void Pyramid(int from, int to, std::vector<Coded>& order)
{
  if (to - from < 2)
    return;
  const int middle = (from + to) / 2;
  order.push_back({middle, to - from > 2});
  Pyramid(from, middle, order);
  Pyramid(middle, to, order);
}

std::vector<Packet> Packets(const Stream& s, int& late)
{
  std::vector<Coded> order;
  const int group = s.group ? s.group : s.pictures;
  for (int first = 0; first < s.pictures; first += group)
  {
    const int last = std::min(first + group, s.pictures) - 1;
    order.push_back({first, true});
    for (int before = first; before < last;)
    {
      const int next = std::min(before + s.bs + 1, last);
      order.push_back({next, true});
      if (s.pyramid)
        Pyramid(before, next, order);
      else
        for (int b = before + 1; b < next; ++b)
          order.push_back({b, false});
      before = next;
    }
  }
  // (a packet is decoded no later than its picture is shown)
  late = 0;
  for (size_t n = 0; n < order.size(); ++n)
    late = std::max(late, static_cast<int>(n) - order[n].picture);
  std::vector<Packet> packets;
  for (size_t n = 0; n < order.size(); ++n)
    packets.push_back({order[n].picture, s.dts ? (static_cast<int>(n) - late) * s.frame : NONE,
                       order[n].picture * s.frame, order[n].picture % group == 0, order[n].needed});
  return packets;
}

#if defined(OLD_RULE) || defined(OLD_WITH_PACKETS)
// (as the video thread did it)
struct Rule
{
  bool waiting = true, dropping = false;
  double from = NONE;
  int count = 0;
  SD::CSeekDrop::Ask Packet(bool drop, double dts, double pts, double target, double)
  {
    if (waiting && drop)
      dropping = true;
    else if (waiting)
    {
      waiting = false;
      if (dropping)
#ifdef OLD_RULE
        from = dts != NONE ? dts : pts;
      static_cast<void>(target);
#else
        from = SD::From(dts, pts, target);
#endif
      dropping = false;
    }
    return {drop, false};
  }
  bool Picture(double pts)
  {
    if (!dropping && from == NONE)
      return false;
#ifdef OLD_RULE
    const bool before = dropping || pts < from;
#else
    const bool before = dropping || SD::Before(pts, from);
#endif
    if (before && ++count <= 250)
      return true;
    waiting = dropping = false;
    from = NONE;
    return false;
  }
};
#else
using Rule = SD::CSeekDrop;
#endif

struct Shown
{
  int first = -1;
  int lost = 0; //!< of those after it
  int left = 0; //!< pictures not decoded
  int spare = 0; //!< those before the target that could be left out
};

// cut: the packets from this decoding time to the other are dropped as well (CVideoPlayer::CheckSceneSkip())
Shown Seek(const std::vector<Packet>& packets, double target, int latency, double reorder, double cut = NONE, double cutEnd = NONE)
{
  Shown shown;
  Rule rule;
  bool inited = false;
  std::map<int, double> held; // the pictures in the decoder
  int next = 0;
  bool flagged = false;
  const auto give = [&](size_t keep)
  {
    while (held.size() > keep)
    {
      const auto [picture, pts] = *held.begin();
      held.erase(held.begin());
      const bool dropped = rule.Picture(pts);
      if (dropped || flagged)
        continue;
      if (shown.first < 0)
        shown.first = next = picture;
      shown.lost += picture - next;
      next = picture + 1;
    }
  };
  for (const Packet& packet : packets)
  {
    const double current = packet.dts != NONE ? packet.dts : packet.pts;
    double sent = inited ? NONE : target;
    bool drop = !inited && current < target;
    inited = inited || !drop;
    if (cut != NONE && current >= cut && current < cutEnd)
    {
      drop = true;
      sent = NONE;
    }
    const auto ask = rule.Packet(drop, packet.dts, packet.pts, sent, reorder);
    flagged = ask.drop;
    shown.spare += !packet.needed && drop && packet.pts < target - 2;
    if (packet.key)
      give(0);
    if (ask.spare && !packet.needed)
      ++shown.left;
    else
      held[packet.picture] = static_cast<double>(static_cast<int64_t>(packet.pts));
    give(static_cast<size_t>(latency));
  }
  give(0);
  return shown;
}

std::string Read(const std::string& file)
{
  std::ifstream in(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/" + file);
  std::string text;
  for (char c; in.get(c);)
    if (c != ' ' && c != '\n')
      text += c;
  return text;
}
} // namespace

int main()
{
  int left = 0, spare = 0;
  for (const double fps : {24000.0 / 1001, 24.0, 25.0, 30000.0 / 1001, 50.0, 60000.0 / 1001})
    for (const bool dts : {true, false})
      for (int bs = 0; bs <= 7; ++bs)
        for (const bool pyramid : {false, true})
          for (const int group : {0, 24, 13})
          {
            const Stream stream{bs, pyramid, DVD_TIME_BASE / fps, dts, 97, group};
            const double frame = stream.frame;
            int late = 0;
            const std::vector<Packet> packets = Packets(stream, late);
            int wrong = 0, lost = 0, seeks = 0;
            std::string which;
            // (a decoder gives a picture once none before it can come: as many packets later as they are reordered by)
            for (int more = 0; more <= 8; more += 4)
              for (int to = 1; to < 60; ++to)
                for (const double beside : {-0.4 * frame, -2.0, 0.0, 0.4 * frame})
                {
                  const Shown shown = Seek(packets, to * frame + beside, late + 1 + more, 0.0);
                  const int expected = beside > 0 ? to + 1 : to;
                  ++seeks;
                  lost += shown.lost;
                  left += shown.left;
                  spare += shown.spare;
                  if (shown.first != expected && ++wrong == 1)
                    which = ", as to picture " + std::to_string(expected) + ": " + std::to_string(shown.first);
                }
            Check(wrong == 0 && lost == 0,
                  std::to_string(wrong) + " of " + std::to_string(seeks) + " seeks began elsewhere and " +
                      std::to_string(lost) + " pictures were lost after it (" + std::to_string(bs) + " B pictures" +
                      (pyramid ? " in a pyramid" : "") + ", groups of " + std::to_string(group) + ", " +
                      std::to_string(fps) + " fps, " + (dts ? "with" : "without") + " decoding times)" + which);
          }
  Check(left > 0 && left == spare,
        "of the pictures before the target, " + std::to_string(left) + " of " + std::to_string(spare) + " left out");

  // a target up to 15 s from the key frame, at 60 pictures a second: more than 250 of them
  {
    int late = 0, wrong = 0;
    const double frame = DVD_TIME_BASE / 60.0;
    const std::vector<Packet> packets = Packets({3, true, frame, true, 960, 0}, late);
    for (int to = 200; to < 900; to += 7)
    {
      const Shown shown = Seek(packets, to * frame, late + 9, 0.0);
      wrong += shown.first != to || shown.lost != 0;
    }
    Check(wrong == 0, std::to_string(wrong) + " of 100 seeks far from the key frame began elsewhere");
  }
  // to a place in a part that is cut out: nothing of it, also what the key frames in it bring out
  for (const int group : {0, 24, 13})
  {
    int late = 0, wrong = 0;
    const double frame = DVD_TIME_BASE / 24.0;
    const std::vector<Packet> packets = Packets({3, false, frame, true, 97, group}, late);
    for (int to = 5; to < 40; ++to)
    {
      const Shown shown = Seek(packets, to * frame, late + 1, 0.0, 3 * frame, 60 * frame);
      wrong += shown.first < 60 || shown.first > 60 + late || shown.lost != 0;
    }
    Check(wrong == 0, std::to_string(wrong) + " of 35 seeks into a part cut out showed something of it");
  }

  Check(SD::From(NONE, NONE, 5.0) == NONE && SD::From(NONE, 7.0, NONE) == 7.0 && SD::From(6.0, 7.0, NONE) == 6.0,
        "without a target, or without a time, as before");
  Check(SD::From(6.0, 7.0, 5.0) == 5.0 && SD::From(3.0, 9.0, 5.0) == 3.0, "the target, or a packet that is earlier");
  Check(!SD::Before(99.0, 100.0) && SD::Before(98.0, 100.0), "a microsecond lost on the way is not a picture before it");
  Check(SD::Spare(50.0, 100.0, 0.0) && !SD::Spare(50.0, 100.0, 60.0) && !SD::Spare(100.0, 100.0, 0.0) &&
            !SD::Spare(NONE, 100.0, 0.0) && !SD::Spare(50.0, NONE, 0.0),
        "only a picture with a time, before the target by more than the decoder reorders");
  {
    SD::CSeekDrop seek;
    Check(!seek.Dropping() && !seek.Picture(5.0), "without a seek nothing is dropped");
    auto ask = seek.Packet(true, 10.0, NONE, 100.0, 0.0);
    Check(!ask.drop && !ask.spare && seek.Picture(50.0) && seek.Picture(NONE),
          "a packet whose picture has no time: each picture is looked at, and one without a time does not end it");
    int more = 0;
    seek.Packet(false, 100.0, 100.0, 100.0, 0.0);
    while (more < 1000 && seek.Picture(NONE))
      ++more;
    Check(more == SD::CSeekDrop::AFTER_MOST && !seek.Dropping() && !seek.Picture(5.0),
          "the video begins all the same where no picture has a time");
    seek.Flush();
    Check(seek.Count() == 0 && !seek.Dropping(), "a flush begins again");
    ask = seek.Packet(false, 1.0, 1.0, NONE, 0.0);
    ask = seek.Packet(true, 2.0, 2.0, NONE, 0.0);
    Check(ask.drop && !ask.spare && !seek.Dropping(), "a part cut out while it plays: with its packets, as before");
  }

  const std::string player = Read("VideoPlayer.cpp"), video = Read("VideoPlayerVideo.cpp");
  const size_t target = player.find("doubletarget=m_CurrentVideo.inited?DVD_NOPTS_VALUE:m_CurrentVideo.startpts;");
  const size_t init = player.find("if(CheckPlayerInit(m_CurrentVideo))");
  const size_t cut = player.find("if(CheckSceneSkip(m_CurrentVideo)){drop=true;");
  const size_t none = player.find("target=DVD_NOPTS_VALUE;}", cut);
  const size_t sent = player.find("CDVDMsgDemuxerPacket>(pPacket,drop,target)");
  Check(target < init && init < cut && cut < none && none < sent && sent != std::string::npos,
        "the player sends the target, taken before the first packet kept takes its place, and none for a part cut out");
  Check(video.find("=m_seekDrop.Packet(bPacketDrop,pPacket->dts,pPacket->pts,std::static_pointer_cast<"
                   "CDVDMsgDemuxerPacket>(pMsg)->GetTarget(),m_hints.codec==AV_CODEC_ID_HEVC?0.0:"
                   "KODI::VIDEOPLAYER::SEEK_DROP::REORDER_MOST*frametime);") != std::string::npos &&
            video.find("if(seek.drop)codecControl|=DVD_CODEC_CTRL_DROP;if(seek.spare)codecControl|=DVD_CODEC_CTRL_SPARE;") !=
                std::string::npos &&
            video.find("if(m_seekDrop.Picture(hasTimestamp?m_picture.pts:DVD_NOPTS_VALUE))m_picture.iFlags|=DVP_FLAG_DROPPED;") !=
                std::string::npos,
        "the video thread asks the rules with it");
  std::printf("SEEK-DROP %s: %d checks, %d failed\n", g_failures ? "FAILED" : "PASSED", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
