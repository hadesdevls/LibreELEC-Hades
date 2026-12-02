// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// bdjstill_test.cpp (1.3, point 32; CB1 #26, ketchup67: The X-Files, a BD-J title started while the intro was held at
// an infinite still: "Error creating demuxer", playback ended). The order of the events of that trace, replayed on the
// rules of the hold of the Blu-ray input (CDVDInputStreamBluray: Read(), NextStream(), ProcessEvent(), as their code
// reads; a model) with the rules of the tree under test (BlurayStillWait.h: EndsStill(), StillWaitStep()), and the
// player's open of a demuxer (OpenDemuxStream(): ten probes) and its wait (the main loop). Then, in the source, that
// the input and the player use them so.
//  - the trace: the demuxer opens once the disc starts its next playlist; before, ten probes and playback ended
//  - the wait without the rule that a change of what plays ends a still where NextStream() takes it: never opens
//  - an HDMV title held at a still: ten probes, as before; nothing to play (NONE) in the wait: playback ends
//  - a timed still in the wait: skipped at its deadline, not while paused
// -DOLD_RULE replays the rules before 1.3 (no wait, nothing but a read ends a still): it must fail.
// Prints FAIL lines and "BDJ-STILL PASSED" or "BDJ-STILL FAILED (n)" last.
#include "cores/VideoPlayer/DVDInputStreams/BlurayStillWait.h"

#include <cstdio>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>

using namespace KODI::VIDEOPLAYER::BLURAY_STILL;

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

#if defined(OLD_RULE)
constexpr bool WAITS = false;
constexpr bool RULE2 = false;
#elif defined(NO_RULE2)
constexpr bool WAITS = true;
constexpr bool RULE2 = false;
#else
constexpr bool WAITS = true;
constexpr bool RULE2 = true;
#endif

enum Hold
{
  NONE,
  DATA,
  HELD,
  STILL
};

// The input, as its code holds: the disc's queue of events and what a read gives
struct Input
{
  Hold hold = DATA;
  bool bdj = true;
  std::deque<uint32_t> queue; // events libbluray queued (NextStream() takes them)
  bool parked = true; // the playlist before is held at its still: reads give 0 bytes and the still again
  bool nothingMore = false;

  void Process(uint32_t event)
  {
    if (RULE2 && hold == STILL && EndsStill(event))
      hold = HELD;
    if (event == BD_EVENT_STILL_TIME)
      hold = STILL;
    if (event == BD_EVENT_PLAYLIST)
      parked = false;
  }
  CDVDInputStream::ENextStream NextStream()
  {
    if (nothingMore)
      return CDVDInputStream::NEXTSTREAM_NONE;
    while (!queue.empty())
    {
      Process(queue.front());
      queue.pop_front();
    }
    if (hold == STILL)
      return CDVDInputStream::NEXTSTREAM_RETRY;
    hold = DATA;
    return CDVDInputStream::NEXTSTREAM_OPEN;
  }
  // a read for a probe: data, or 0 bytes and the still (Read(): STILL_TIME, HELD unless held)
  int ReadBytes()
  {
    if (!parked)
    {
      hold = NONE;
      return 6144;
    }
    if (hold != STILL)
    {
      hold = HELD;
      queue.push_front(BD_EVENT_STILL_TIME);
    }
    return 0;
  }
  bool IsBdjStill() const { return bdj && hold == STILL; }
};

enum class Outcome
{
  OPENED,
  ENDED,
  ABORTED,
  STILL_WAITING
};

// OpenDemuxStream() with its ten probes (a probe reads; no data: the demuxer is not made), then the main loop's wait
Outcome Play(Input& in, int waitRounds, int playlistAt, bool paused = false, int* skippedAt = nullptr,
             int stillMs = 0)
{
  bool wait = false;
  auto open = [&]()
  {
    for (int attempts = 10; attempts-- > 0;)
    {
      if (in.ReadBytes() > 0)
        return true;
      const auto next = in.NextStream();
      if (next == CDVDInputStream::NEXTSTREAM_NONE)
        return false;
      if (WAITS && next == CDVDInputStream::NEXTSTREAM_RETRY && in.IsBdjStill())
      {
        wait = true;
        return false;
      }
    }
    return false;
  };
  if (open())
    return Outcome::OPENED;
  if (!wait)
    return Outcome::ABORTED;
  int elapsedMs = 0;
  for (int round = 0; round < waitRounds; ++round)
  {
    if (round == playlistAt)
      in.queue.push_back(BD_EVENT_PLAYLIST);
    const WaitStep step = StillWaitStep(in.NextStream());
    if (step == WaitStep::END)
      return Outcome::ENDED;
    if (step == WaitStep::OPEN)
      return open() ? Outcome::OPENED : Outcome::ABORTED;
    // the still's deadline (SkipStillAtDeadline()), not while paused; each round is 100 ms
    elapsedMs += 100;
    if (stillMs > 0 && !paused && elapsedMs >= stillMs)
    {
      if (skippedAt)
        *skippedAt = elapsedMs;
      in.hold = HELD; // (SkipStill(): bd_read_skip_still(), HOLD_HELD)
      in.parked = false;
      stillMs = 0;
    }
  }
  return Outcome::STILL_WAITING;
}
} // namespace

int main()
{
  // The trace: the intro held at its still (0: infinite), the title changed, the demuxer closed; the Xlet starts its
  // next playlist 3 s later
  {
    Input in;
    in.hold = STILL;
    in.queue.push_back(BD_EVENT_TITLE);
    check(in.NextStream() == CDVDInputStream::NEXTSTREAM_OPEN || !RULE2,
          "a new title taken by NextStream() during a still: OPEN");
    in.hold = DATA; // (the demuxer closed for the new title, NEXTSTREAM_OPEN)
    check(Play(in, 100, 30) == Outcome::OPENED,
          "The X-Files: the demuxer opens once the disc starts its next playlist (not ten probes and the end)");
  }
  // An HDMV title held at a still: ten probes, as before
  {
    Input in;
    in.bdj = false;
    check(Play(in, 100, 30) == Outcome::ABORTED, "an HDMV title at a still: ten probes, as before");
  }
  // Nothing more to play while it waits: playback ends
  {
    Input in;
    const Outcome first = Play(in, 1, -1);
    in.nothingMore = true;
    const WaitStep step = StillWaitStep(in.NextStream());
    check(first == Outcome::STILL_WAITING && step == WaitStep::END,
          "nothing more to play while it waits: playback ends");
  }
  // A timed still of 2 s in the wait: skipped at its deadline, not while paused
  {
    Input in;
    int at = 0;
    const Outcome o = Play(in, 100, -1, false, &at, 2000);
    check(o == Outcome::OPENED && at == 2000, "a timed still in the wait: skipped at its deadline (2 s)");
    Input paused;
    check(Play(paused, 100, -1, true, nullptr, 2000) == Outcome::STILL_WAITING,
          "a timed still in the wait: not skipped while paused");
  }

  // The source of the tree
  const std::string in = Read("xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp");
  const std::string vp = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  check(in.find("if (m_hold == HOLD_STILL && KODI::VIDEOPLAYER::BLURAY_STILL::EndsStill(m_event.event))\n    "
                "m_hold = HOLD_HELD;") != std::string::npos,
        "ProcessEvent(): a change of what plays ends a still");
  check(in.find("m_hold == HOLD_STILL && IsBdjTitle();") != std::string::npos, "IsBdjStill(): a BD-J title at a still");
  check(vp.find("if (next == CDVDInputStream::NEXTSTREAM_RETRY && DiscStillWait())") != std::string::npos &&
            vp.find("m_bdjStillWait = true;\n        return false;") != std::string::npos,
        "OpenDemuxStream(): a BD-J title at a still is waited for, the probes not spent");
  check(vp.find("const WaitStep step = StillWaitStep(m_pInputStream->NextStream());") != std::string::npos &&
            vp.find("if (m_playSpeed != DVD_PLAYSPEED_PAUSE)\n            SkipStillAtDeadline();") !=
                std::string::npos,
        "the main loop waits with NextStream(), the still's deadline applied, not while paused");
  check(vp.find("      PrepareFailed();\n      return;\n    }\n    // (Hades, point 32") != std::string::npos,
        "Prepare(): the open is left to the main loop for a BD-J title at a still");
  std::printf("%s (%d failed)\n", failures ? "BDJ-STILL FAILED" : "BDJ-STILL PASSED", failures);
  return failures ? 1 : 0;
}
