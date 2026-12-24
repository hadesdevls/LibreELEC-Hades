// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// mvwork_test.cpp (1.3, point 63: the figure of the log of the decoder of both views): what the window of
// KODI::MULTIVIEW::Worked() measures is the time that the player waited in the decoder; the log says it as that time a
// picture next to the time of a picture of the video (SayWork()), with the verdict of Worked() itself, for windows of a
// decoder that keeps ahead (the player waited 0, 0.06 and 13.5 ms a picture: 17000 and 74 "pictures a second" in the
// log before), one that holds the playback back, and a video whose rate is not known; Worked() itself is unchanged
// (the same slow windows and the same verdict); and, in the source of the tree, the periodic line of
// CMultiviewPacker::Paced() says it so. Time the same pairs separately with a simulated clock.
// Built with -DOLD_RULE (the figure as a rate of pictures a second), which must fail.
// Prints a FAIL line for each failed check, then "MV-WORK PASSED|FAILED (<n> failed)".
#include "cores/VideoPlayer/MultiviewChoice.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
int checks = 0;
void check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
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

namespace MV = KODI::MULTIVIEW;

// One window: WORK_SKIP pictures first, then WORK_WINDOW pictures for which the player waited busyMs each
bool Window(MV::Work& work, double busyMs, double fps)
{
  bool slow = false;
  const unsigned int pictures = MV::WORK_WINDOW + (MV::WORK_SKIP - work.skipped);
  for (unsigned int i = 0; i < pictures; ++i)
    slow = MV::Worked(work, busyMs, fps, true);
  return slow;
}

// The figure that the log prints, in ms a picture where it is a time
double Figure(const MV::Work& work, double fps)
{
#ifdef OLD_RULE
  (void)fps;
  return work.rate; // "pictures of two views a second of its work"
#else
  return MV::SayWork(work, fps).waitedMs;
#endif
}
bool Near(double a, double b)
{
  return std::fabs(a - b) <= 1e-9 * std::max(1.0, std::fabs(b));
}
#ifndef OLD_RULE
void TestSpan()
{
  using namespace std::chrono;
  constexpr double rate = 48000.0 / 1001.0;
  MV::Work work;
  MV::WorkSpan span;
  steady_clock::time_point time{};
  unsigned int reads = 0;
  bool slow = false;
  const auto pair = [&](bool judged, double fps, double busyMs)
  {
    slow = MV::Worked(work, busyMs, fps, judged);
    return span.Advance(work, judged && fps > 0.0, [&]
    {
      ++reads;
      return time;
    });
  };
  const auto window = [&](int ms, double busyMs)
  {
    for (unsigned int i = 1; i < MV::WORK_WINDOW; ++i)
    {
      time += milliseconds(1);
      check(!pair(true, rate, busyMs), "a partial window has no time to report");
    }
    time += milliseconds(ms - static_cast<int>(MV::WORK_WINDOW) + 1);
    return pair(true, rate, busyMs);
  };
  for (unsigned int i = 0; i < MV::WORK_SKIP; ++i)
  {
    time += seconds(1);
    check(!pair(true, rate, 200.0), "grace: exclude startup time");
  }
  check(reads == 1, "one clock read at the end of the grace period");
  for (const int ms : {1837, 1757, 1001})
  {
    const auto elapsed = window(ms, 17.0);
    const auto said = MV::SayWork(work, rate);
    check(elapsed && Near(*elapsed, ms), "time the whole window, including waits outside FFmpeg");
    check(!slow && !said.holdsBack && Near(said.waitedMs, 17.0) &&
              Near(said.pictureMs * MV::WORK_WINDOW, 1001.0),
          "a long interval alone cannot force a fallback");
  }
  check(reads == 4, "read the clock only at window boundaries");
  for (const bool judged : {false, true})
  {
    const auto before = reads;
    time += seconds(5);
    check(!pair(judged, judged ? 0.0 : rate, 500.0) && reads == before,
          "an excluded pair cannot start a timer");
    check(!window(1001, 17.0), "omit the span across an interruption");
    const auto next = window(1001, 17.0);
    check(next && Near(*next, 1001.0), "resume on the next complete interval");
  }
  check(!window(0, 17.0) && !window(-1, 17.0), "discard zero and negative intervals");
  work = {};
  span = {};
  for (unsigned int i = 0; i < MV::WORK_SKIP; ++i)
    check(!pair(true, rate, 1.0), "a seek starts a fresh interval");
  const auto first = window(1520, 30.0);
  check(first && Near(*first, 1520.0) && !slow, "one slow decoder window after a seek");
  const auto second = window(1523, 30.0);
  check(second && Near(*second, 1523.0) && slow, "the original decoder limit still applies");
}
#endif
} // namespace

int main()
{
  const double fps = 24000.0 / 1001.0;
  const double picture = 1000.0 / fps;
  struct Case
  {
    double busyMs;
    const char* what;
  };
  for (const Case c : {Case{0.0, "never waited"}, Case{1000.0 / 17000.0, "waited 0.06 ms (\"17000 a second\")"},
                       Case{1000.0 / 74.0, "waited 13.5 ms (\"74 a second\")"}})
  {
    MV::Work work;
    const bool slow = Window(work, c.busyMs, fps);
    check(!slow && work.slowWindows == 0, std::string("keeps ahead, ") + c.what + ": no slow window");
    check(Near(Figure(work, fps), c.busyMs), std::string("the figure is the time waited a picture, ") + c.what);
#ifndef OLD_RULE
    const MV::WorkSaid said = MV::SayWork(work, fps);
    check(!said.holdsBack && Near(said.pictureMs, picture), std::string("verdict: keeps ahead, ") + c.what);
#endif
  }
  {
    // the decoder holds the playback back: 50 ms a picture at 23.976
    MV::Work work;
    check(!Window(work, 50.0, fps) && work.slowWindows == 1, "50 ms a picture: one slow window");
    check(Near(Figure(work, fps), 50.0), "50 ms a picture: the figure is 50 ms");
#ifndef OLD_RULE
    check(MV::SayWork(work, fps).holdsBack, "50 ms a picture: verdict, it holds the playback back");
#endif
    check(Window(work, 50.0, fps), "two slow windows: the processor is taken not to keep up (as before)");
  }
  {
    // just under the margin of Worked(): 41.7 / 0.9 = 46.3 ms a picture is the edge
    MV::Work work;
    Window(work, picture / MV::WORK_MARGIN * 0.99, fps);
    check(work.slowWindows == 0, "just inside the margin: no slow window");
#ifndef OLD_RULE
    check(!MV::SayWork(work, fps).holdsBack, "just inside the margin: the verdict agrees with Worked()");
    Window(work, picture / MV::WORK_MARGIN * 1.01, fps);
    check(work.slowWindows == 1 && MV::SayWork(work, fps).holdsBack,
          "just outside the margin: the verdict agrees with Worked()");
#endif
  }
#ifndef OLD_RULE
  {
    MV::Work work;
    work.rate = 30.0;
    const MV::WorkSaid said = MV::SayWork(work, 0.0);
    check(said.pictureMs == 0.0 && !said.holdsBack, "a rate of the video not known: no verdict");
  }
#endif

#ifndef OLD_RULE
  TestSpan();
#endif

  // the source
  const std::string packer = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/MultiviewPacker.cpp");
  check(Count(packer, "KODI::MULTIVIEW::SayWork(m_work, fps)") == 1 &&
            Count(packer, "\"CMultiviewPacker: the player waited {:.2f} ms a picture for the decoder of both \"") == 1,
        "Paced(): the log says the time waited a picture (SayWork())");
  check(Count(packer, "\"CMultiviewPacker: the decoder of both views gives {:.1f} pictures of two views a \"") == 0,
        "Paced(): no rate that is not one");

#ifndef OLD_RULE
  check(Count(packer, "m_workSpan = {};") == 1 &&
            Count(packer, "m_workSpan.Advance(m_work, judged && fps > 0.0,") == 1 &&
            Count(packer, "*elapsed, WORK_WINDOW * said.pictureMs") == 1 &&
            Count(packer, "the decoder keeps ahead") == 0,
        "report elapsed time separately and reset on a seek");
#endif

  std::printf("%d checks\n", checks);
  std::printf("MV-WORK %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
