/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of the film of native Dolby Vision made smaller to go into the shape of the user's screen
 * (windowing/gbm/NativeFit.h with the fidelity step-down as it is, 3.0): off, no frame is another than before; on, while the
 * GPU keeps up the film stays in the shape; where it does not, it goes back to its place, with its enhancement layer and at
 * its cadence, and what was found says nothing of the frames that go out as they come; the videos of that kind that come
 * after it stay in their place from the start, in another session too; and off and on tries it again.
 *   g++ -std=c++20 -Wall -Wextra -Werror -I <kodi>/xbmc -o t native_fit_test.cpp && ./t
 */
#include "windowing/gbm/NativeFit.h"

#include <cstdio>
#include <string>

using namespace KODI::WINDOWING::GBM;

static int g_checks = 0, g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

static uint64_t LoadOf(int bars, bool residual)
{
  CDVFrameLoad load;
  return CDVFrameLoad::Residual(load.Take(3840, 2160, 0, 0, bars, bars, residual), residual);
}

struct Played
{
  int smaller = 0; //!< its frames that were made smaller
  int last = -1; //!< ... the last of them
  uint64_t lowered = 0; //!< the load of a frame that a lower level was asked for, as it comes (0: none)
  bool kept = true; //!< the load of every frame was its own, but for the bit of one made smaller
};

// A video as the window system plays it: the renderer asks NotSmooth(), the frame its load and its level, and its GPU time
// and its presentation come back. smallMs: what a frame made smaller takes; plainMs: one as it comes; needs: the film goes
// into the screen only made smaller
static Played Play(CNativeFit& fit, CDVStepDown& steps, unsigned int video, int frames, bool asked, uint64_t load,
                   double smallMs, double plainMs, bool needs = true, unsigned int ladder = 1)
{
  constexpr double PERIOD = 1000.0 / 24;
  constexpr auto PACE = CDVStepDown::Pace::AHEAD;
  Played p;
  for (int n = 0; n < frames; ++n)
  {
    const bool smaller = asked && needs && !fit.NotSmooth();
    const uint64_t at = fit.Frame(asked, video, smaller, load, steps);
    p.kept = p.kept && (smaller ? CDVFrameLoad::IsSmaller(at) && at == CDVFrameLoad::Smaller(load) : at == load);
    if (smaller)
    {
      ++p.smaller;
      p.last = n;
    }
    const auto step = steps.Draw(at, CNativeFit::Ladder(at, ladder));
    fit.Found(at, step.why);
    if (!CDVFrameLoad::IsSmaller(at) && step.level > 0)
      p.lowered = at;
    const int level = CDVFrameLoad::IsSmaller(at) ? 0 : step.level;
    const double ms = CDVFrameLoad::IsSmaller(at) ? smallMs : plainMs;
    fit.Found(at, steps.Measured(at, level, ms, PERIOD, PACE, false, true, CNativeFit::Ladder(at, ladder)).why);
    steps.Presented(at, level, ms > PERIOD, PACE, CNativeFit::Ladder(at, ladder));
  }
  return p;
}

int main()
{
  const uint64_t fel = LoadOf(0, true), scope = LoadOf(276, true), plain = LoadOf(0, false);
  Check(CDVFrameLoad::Smaller(0) == 0 && CDVFrameLoad::Smaller(fel) != fel && CDVFrameLoad::WithResidual(CDVFrameLoad::Smaller(fel)) &&
            CDVFrameLoad::Active64ths(CDVFrameLoad::Smaller(scope)) == CDVFrameLoad::Active64ths(scope) &&
            CDVFrameLoad::Residual(CDVFrameLoad::Smaller(fel), false) == CDVFrameLoad::Smaller(plain),
        "a frame made smaller is a load of its own, with its residual and its area");

  {
    CNativeFit fit;
    CDVStepDown steps;
    const Played p = Play(fit, steps, 1, 3000, false, fel, 60, 20);
    Check(p.smaller == 0 && p.kept && p.lowered == 0 && !fit.NotSmooth() && steps.Known().empty(),
          "off: every frame of the load that it was, and nothing is said");
  }
  {
    CNativeFit fit;
    CDVStepDown steps;
    const Played p = Play(fit, steps, 1, 3000, true, fel, 25, 20);
    Check(p.smaller == 3000 && p.kept && !fit.NotSmooth() && steps.Level(fel) == 0,
          "on, with a GPU that keeps up: the whole film in the shape");
  }
  CNativeFit fit;
  CDVStepDown steps;
  Played p = Play(fit, steps, 1, 3000, true, fel, 60, 20);
  Check(p.smaller > 0 && p.smaller < 24 * 8 && p.last == p.smaller - 1 && p.kept,
        "on, with one that does not: back in its place within eight seconds, once, for the rest of the video");
  Check(p.lowered == 0 && steps.Level(fel) == 0 && fit.NotSmooth(),
        "... the frames in their place as faithful as ever, and it is said");
  p = Play(fit, steps, 2, 500, true, fel, 60, 20);
  Check(p.smaller == 0 && fit.NotSmooth(), "the next video of that kind stays in its place from its first frame");
  p = Play(fit, steps, 3, 3000, true, plain, 25, 20);
  Check(p.smaller == 2999 && !fit.NotSmooth(), "one of another kind, that keeps up, goes into the shape");
  p = Play(fit, steps, 3, 10, true, fel, 60, 20);
  Check(p.smaller <= 1 && fit.NotSmooth(), "... until a scene of the kind that did not");

  // another session
  CNativeFit later;
  CDVStepDown again;
  Check(again.Recall(steps.Known()) && again.Level(CDVFrameLoad::Smaller(fel)) > 0 && again.Level(fel) == 0,
        "it is kept for another session, of the film made smaller alone");
  p = Play(later, again, 1, 500, true, fel, 60, 20);
  Check(p.smaller <= 1 && later.NotSmooth(), "... where at most one frame is drawn in the shape");
  p = Play(later, again, 1, 5, false, fel, 60, 20);
  Check(p.smaller == 0, "turned off, none");
  p = Play(later, again, 1, 3000, true, fel, 25, 20);
  Check(p.smaller >= 2999 && !later.NotSmooth() && again.Known().empty(), "... and on again, it is tried again, and stays");

  // a picture that is not made smaller (one of 1080p, or one moved) is what it was, with the option on too
  {
    CNativeFit moved;
    CDVStepDown known;
    p = Play(moved, known, 1, 3000, true, plain, 60, 20, false);
    Check(p.smaller == 0 && p.kept && !moved.NotSmooth() && known.Level(plain) == 0,
          "a picture moved, or drawn larger, is the load that it was");
  }
  std::printf(g_failures ? "FAILED: %d of %d\n" : "PASSED: %d failed of %d\n", g_failures, g_checks);
  return g_failures ? 1 : 0;
}
