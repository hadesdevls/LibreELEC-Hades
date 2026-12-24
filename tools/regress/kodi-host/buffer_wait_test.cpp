/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of what is said when the thread of the video waited in vain for a buffer of the renderer
 * (cores/VideoPlayer/BufferWait.h, KODI::VIDEOPLAYER::WhyNoBuffer(), called by CVideoPlayerVideo::OutputPicture()):
 * the causes found in the 107 such warnings of the reports of 1.2.2 and 1.2.3 (a change of the display's mode at the
 * start of a video, 0.45 to 0.66 s after it began; a pause, whose clock stops before the thread of the video hears of
 * it; a wait for the audio; a reset of the display; a long pass of the thread that presents) are said with their cause
 * as information, and only a wait that none of them explains stays a warning, with the word it always had.
 * With -DOLD_RULE the rule before (every one a warning): 10 of the 14 cause checks fail.
 *   g++ -std=c++20 -Wall -Wextra -Werror -I <kodi>/xbmc -o t buffer_wait_test.cpp && ./t
 */
#include "cores/VideoPlayer/BufferWait.h"

#include <cstdio>
#include <string>

using namespace KODI::VIDEOPLAYER;

#ifdef OLD_RULE
static BufferWaitCause Why(const BufferWaitFacts&)
{
  return BufferWaitCause::UNEXPLAINED;
}
#else
static BufferWaitCause Why(const BufferWaitFacts& f)
{
  return WhyNoBuffer(f);
}
#endif

static int g_failed;

static void Check(bool ok, const std::string& what)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what.c_str());
  if (!ok)
    ++g_failed;
}

int main()
{
  // the thread that presents, as it runs: a pass begun 16 ms ago, none long
  auto running = []
  {
    BufferWaitFacts f;
    f.waitedMs = 500;
    f.sincePassMs = 16;
    f.queued = 3;
    f.discard = 0;
    return f;
  };
  struct Case
  {
    const char* what;
    BufferWaitFacts f;
    BufferWaitCause want;
  };
  Case cases[] = {
      {"a change of the display's mode under way for 470 ms", running(), BufferWaitCause::MODE_CHANGE},
      {"a change of the display's mode that ended 120 ms ago", running(), BufferWaitCause::MODE_CHANGE},
      {"the clock paused (a pause the thread of the video has not heard of yet)", running(),
       BufferWaitCause::CLOCK_PAUSED},
      {"the clock paused while the thread that presents is away", running(), BufferWaitCause::CLOCK_PAUSED},
      {"the renderer set up again (a reset of the display)", running(), BufferWaitCause::NOT_CONFIGURED},
      {"the thread that presents in one pass for 300 ms", running(), BufferWaitCause::PRESENTER_HELD},
      {"a pass of 260 ms that ended within the wait", running(), BufferWaitCause::PRESENTER_HELD},
      {"nothing of these: the clock runs, the thread that presents runs, a change of mode 3 s ago", running(),
       BufferWaitCause::UNEXPLAINED},
      {"nothing of these: a pass of 260 ms that ended before the wait", running(), BufferWaitCause::UNEXPLAINED},
      {"a picture that lasts an hour (a colour meter measures the display)", running(), BufferWaitCause::LONG_PICTURE},
      {"one of a slide a second, half of it left", running(), BufferWaitCause::LONG_PICTURE},
      {"nothing of these: the next picture of 24 Hz goes in 41 ms", running(), BufferWaitCause::UNEXPLAINED},
      {"nothing of these: the next picture should have gone 300 ms ago", running(), BufferWaitCause::UNEXPLAINED},
      {"a pause while a picture lasts", running(), BufferWaitCause::CLOCK_PAUSED},
  };
  cases[0].f.modeChangeForMs = 470;
  cases[0].f.sincePassMs = 470;
  cases[1].f.sinceModeChangeMs = 120;
  cases[2].f.clockPaused = true;
  cases[3].f.clockPaused = true;
  cases[3].f.sincePassMs = 400;
  cases[4].f.configured = false;
  cases[5].f.sincePassMs = 300;
  cases[6].f.longPassMs = 260;
  cases[7].f.sinceModeChangeMs = 3000;
  // (PresenterFacts() gives a long pass only where it ended within the wait: -1 otherwise)
  cases[8].f.longPassMs = -1;
  cases[9].f.nextInMs = 3500000;
  cases[10].f.nextInMs = 480;
  cases[11].f.nextInMs = 41;
  cases[12].f.nextInMs = -300;
  cases[13].f.clockPaused = true;
  cases[13].f.nextInMs = 480;
  for (const Case& c : cases)
  {
    const BufferWaitCause got = Why(c.f);
    Check(got == c.want, std::string(c.what) + ": " +
                             (got == BufferWaitCause::UNEXPLAINED ? "a warning" : "information") +
                             (got == c.want ? "" : " (not the cause wanted)"));
  }
  // what kodi.log says
  const std::string mode = DescribeBufferWait(cases[0].f, BufferWaitCause::MODE_CHANGE);
  Check(mode.find("mode is being changed (for 470 ms)") != std::string::npos &&
            mode.find("none is lost") != std::string::npos,
        "the line of a change of mode says it and that no picture is lost: " + mode);
  const std::string lasts = DescribeBufferWait(cases[9].f, BufferWaitCause::LONG_PICTURE);
  Check(lasts.find("the next one goes in 3500000 ms") != std::string::npos, "the line of a picture that lasts: " + lasts);
  const std::string left = DescribeBufferWait(cases[7].f, BufferWaitCause::UNEXPLAINED);
  Check(left.rfind("timeout waiting for buffer: ", 0) == 0 && left.find("3 queued") != std::string::npos,
        "the warning keeps its words and says what it saw: " + left);
  Check(PRESENTER_HELD_MS > 42, "a pass held is longer than a frame of 24 Hz");
  std::printf("%s\n", g_failed ? "FAILED" : "PASSED");
  return g_failed != 0;
}
