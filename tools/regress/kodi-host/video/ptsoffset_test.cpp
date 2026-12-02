// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// ptsoffset_test.cpp (1.3, point 65: "the subtitles of a 3D Blu-ray go 2D"): the depth of the subtitles of a 3D
// Blu-ray asked for with the offset each picture was read with (PtsOffsetHistory.h of the tree), with the store of
// the disc's plane offsets of the tree (BlurayOffsetMetadata.cpp) and a model of the player around them, as
// CVideoPlayer has them: the demuxer reads ahead of what is shown, keeps the plane offsets of each GOP of the
// dependent view under the demuxer's times, and the player takes an offset off the times (m_offset_pts) where they
// jump: at the next clip of a playlist, whose clock starts again. Each picture shown asks for its plane offset
// (GetSubtitlePlaneOffset()): none means the subtitle at the screen, flat.
//  - a playlist of two clips of 60 s, each with its own clock and its own offsets, read 1, 3 and 8 s ahead;
//  - a seek back into the first clip, and forward into the second, after the jump was read;
//  - three clips; a single clip (nothing changes); the history kept short.
// And the source of the tree: where the player sets and changes its offset, the history follows.
// Built with -DOLD_RULE the offset of now is taken, as before, which must fail.
// Prints FAIL lines, then "PTS-OFFSET PASSED|FAILED (<n> failed)".
#include "cores/VideoPlayer/DVDDemuxers/BlurayOffsetMetadata.h"
#include "cores/VideoPlayer/PtsOffsetHistory.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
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

namespace B = KODI::VIDEO::BLURAY;
namespace P = KODI::VIDEOPLAYER::PTS_OFFSET;

constexpr double TB = 1000000.0; // DVD_TIME_BASE
constexpr double FD = TB * 1001.0 / 24000.0; // a frame at 23.976
constexpr int GOP = 24;

struct Clip
{
  double rawStart; // the demuxer's time of its first picture
  int frames;
  int offset; // what its plane offset sequence 0 asks for
};

struct Result
{
  int flat = 0; // pictures shown with no offset: the subtitle at the screen
  int wrong = 0; // with another clip's offset
};

// One playback: the pictures of the clips in order, read `ahead` pictures before they are shown; a seek (flush) to
// picture `seekTo` when picture `seekAt` is shown (-1: none)
Result Play(const std::vector<Clip>& clips, int ahead, int seekAt = -1, int seekTo = -1)
{
  struct Pic
  {
    double raw;
    int clip;
    int index; // in its clip
  };
  std::vector<Pic> pics;
  for (int c = 0; c < static_cast<int>(clips.size()); ++c)
    for (int i = 0; i < clips[c].frames; ++i)
      pics.push_back({clips[c].rawStart + i * FD, c, i});

  B::COffsetMetadataStore store;
  P::CHistory history;
  double offsetPts = 0.0; // m_offset_pts
  double lastPlayer = -1.0; // the player's time of the last picture read
  int lastClip = -1;
  history.Reset(offsetPts);
  std::vector<double> player(pics.size(), 0.0); // the time of each picture, taken off when it was read

  int read = 0;
  bool seeked = false;
  Result r;
  const auto readOne = [&](int n)
  {
    const Pic& pic = pics[static_cast<size_t>(n)];
    // the player's continuity (CheckContinuity()): a jump of the times becomes a change of m_offset_pts that keeps
    // the player's clock going on from the last picture
    if (lastClip >= 0 && pic.clip != lastClip)
    {
      const double want = lastPlayer + FD;
      const double correction = (pic.raw - offsetPts) - want;
      offsetPts += correction;
#ifndef OLD_RULE
      history.Changed(pic.raw - offsetPts, offsetPts);
#endif
    }
    lastClip = pic.clip;
    player[static_cast<size_t>(n)] = pic.raw - offsetPts;
    lastPlayer = player[static_cast<size_t>(n)];
    // the dependent view: the offsets of a GOP with its first picture (CDVDDemuxBluray3D::ReadOffsetMetadata())
    if (pic.index % GOP == 0)
    {
      B::OffsetMetadata m;
      m.sequences = 1;
      m.frames = GOP;
      m.offsets.assign(GOP, static_cast<int8_t>(clips[pic.clip].offset));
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
      // a seek: the buffers are flushed (FlushBuffers()), reading goes on from the target; m_offset_pts stays what
      // it is (a disc seeks by its own times)
      store.Flush();
#ifndef OLD_RULE
      history.Reset(offsetPts);
#endif
      // (the player's times of a seek on a disc: what the demuxer gives, less the offset of now)
      lastClip = pics[static_cast<size_t>(seekTo)].clip;
      lastPlayer = pics[static_cast<size_t>(seekTo)].raw - offsetPts - FD;
      read = seekTo;
      shown = seekTo;
    }
    while (read < static_cast<int>(pics.size()) && read <= shown + ahead)
      readOne(read++);
    const double p = player[static_cast<size_t>(shown)];
#ifdef OLD_RULE
    const std::optional<int> got = store.GetOffset(p + offsetPts, 0);
#else
    const std::optional<int> got = store.GetOffset(p + history.At(p), 0);
#endif
    const int want = clips[pics[static_cast<size_t>(shown)].clip].offset;
    // (the first pictures after a seek, before the first GOP read: the title says nothing of them, as always)
    if (!got)
      ++r.flat;
    else if (*got != want)
      ++r.wrong;
  }
  return r;
}
} // namespace

int main()
{
#ifdef OLD_RULE
  std::printf("the rule before (OLD_RULE: the offset of now): it must fail\n");
#endif
  const std::vector<Clip> two = {{10.0 * TB, 1440, 7}, {10.0 * TB, 1440, -4}};
  for (const int seconds : {1, 3, 8})
  {
    const Result r = Play(two, static_cast<int>(seconds * 24));
    check(r.flat == 0 && r.wrong == 0,
          "two clips, each with its own clock, read " + std::to_string(seconds) + " s ahead: " +
              std::to_string(r.flat) + " pictures flat, " + std::to_string(r.wrong) + " with the other clip's depth");
  }
  // clips whose clocks do not start alike
  {
    const std::vector<Clip> three = {{600.0 * TB, 1440, 3}, {40.0 * TB, 960, -6}, {1200.0 * TB, 480, 12}};
    const Result r = Play(three, 72);
    check(r.flat == 0 && r.wrong == 0, "three clips, read 3 s ahead: " + std::to_string(r.flat) + " flat, " +
                                           std::to_string(r.wrong) + " wrong");
  }
  // a seek back into the first clip after the jump to the second was read, and one forward into the second
  {
    const Result back = Play(two, 72, 1500, 600);
    check(back.wrong == 0 && back.flat == 0,
          "a seek back into the first clip: " + std::to_string(back.flat) + " flat, " + std::to_string(back.wrong) +
              " wrong");
    const Result forward = Play(two, 72, 300, 1440 + 23 * GOP); // (a seek lands on a GOP)
    check(forward.wrong == 0 && forward.flat == 0,
          "a seek into the second clip: " + std::to_string(forward.flat) + " flat, " + std::to_string(forward.wrong) +
              " wrong");
  }
  // one clip: nothing changes (as before)
  {
    const Result r = Play({{10.0 * TB, 2880, 9}}, 72);
    check(r.flat == 0 && r.wrong == 0, "one clip: every picture at its depth");
  }
  // the history itself
  {
    P::CHistory h;
    h.Reset(5.0);
    check(h.At(-1e12) == 5.0 && h.At(1e12) == 5.0, "after a reset, one offset for every time");
    h.Changed(100.0, 7.0);
    h.Changed(200.0, 9.0);
    check(h.At(99.0) == 5.0 && h.At(100.0) == 7.0 && h.At(150.0) == 7.0 && h.At(250.0) == 9.0,
          "each part of the player's time with the offset it was read with");
    h.Changed(150.0, 8.0); // a jump read again earlier: what came after it goes
    check(h.At(120.0) == 7.0 && h.At(160.0) == 8.0 && h.At(250.0) == 8.0, "a jump read again replaces what followed");
    P::CHistory k;
    k.Reset(0.0);
    for (int i = 1; i <= 40; ++i)
      k.Changed(i * 10.0, i);
    check(k.At(400.0) == 40.0 && k.At(-5.0) == 25.0, "kept short: the oldest part kept answers for anything before");
  }

  // the source of the tree
  const std::string vp = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  check(Count(vp, "GetOffset(pts + m_offsetRead.At(pts),") == 1 && Count(vp, "GetOffset(pts + m_offset_pts") == 0,
        "GetSubtitlePlaneOffset() asks with the offset the picture was read with");
  check(Count(vp, "m_offsetRead.Changed(pPacket->dts, m_offset_pts);") == 1, "CheckContinuity() notes each change");
  check(Count(vp, "pts += m_offsetRead.At(pts);") == 1 && Count(vp, "pts += m_offset_pts;") == 0,
        "an external subtitle file opened while a video plays starts at the time of the picture shown");
  // every place that sets m_offset_pts anew resets the history, and FlushBuffers(). What matters is that the history
  // is begun again with the new offset before anything else reads or sets the offset or its history, and before the
  // block that sets it ends or returns; the order among the other lines that reset the player's state around it
  // (m_timeline, m_timelineSeeded) does not, so it is not looked at
  const auto resetFollows = [&vp](size_t at)
  {
    const size_t lineStart = vp.rfind('\n', at) + 1;
    const size_t indent = vp.find_first_not_of(' ', lineStart) - lineStart;
    for (size_t pos = vp.find('\n', at) + 1; pos != 0 && pos < vp.size();)
    {
      const size_t eol = std::min(vp.find('\n', pos), vp.size());
      const std::string line = vp.substr(pos, eol - pos);
      pos = eol + 1;
      const size_t first = line.find_first_not_of(' ');
      if (first == std::string::npos || line.compare(first, 2, "//") == 0)
        continue; // a blank line or a comment
      if (first < indent || line.compare(first, 6, "return") == 0)
        return false; // the block ends, or the function returns, first
      if (line.find("OffsetReadAnew();") != std::string::npos)
        return true;
      if (line.find("m_offset_pts") != std::string::npos || line.find("m_offsetRead") != std::string::npos)
        return false; // the offset or its history is used, or set again, first
    }
    return false;
  };
  int anew = 0;
  for (size_t at = vp.find("m_offset_pts = "); at != std::string::npos; at = vp.find("m_offset_pts = ", at + 1))
  {
    if (!resetFollows(at))
      std::printf("   m_offset_pts set without OffsetReadAnew(): %s\n", vp.substr(at, vp.find('\n', at) - at).c_str());
    else
      ++anew;
  }
  check(anew == Count(vp, "m_offset_pts = ") && anew == 5, "every new m_offset_pts begins the history again (" +
                                                               std::to_string(anew) + ")");
  const size_t flush = vp.find("void CVideoPlayer::FlushBuffers(");
  check(flush != std::string::npos && vp.find("OffsetReadAnew();", flush) < vp.find("\n}\n", flush),
        "FlushBuffers() begins it again");

  if (failures)
    std::printf("PTS-OFFSET FAILED (%d failed)\n", failures);
  else
    std::printf("PTS-OFFSET PASSED\n");
  return failures ? 1 : 0;
}
