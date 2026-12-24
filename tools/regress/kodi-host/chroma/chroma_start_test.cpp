/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * A slow start must change a filter earlier only if the full measurement,
 * including the cheapest possible remaining pictures, would require it.
 */
#include "ChromaStepDown.h"

#include <cmath>
#include <cstdio>
#include <limits>

using namespace KODI::CHROMA;

namespace
{
using Measure = CStepDown::Measure;
int checks = 0;
int errors = 0;

void Check(bool ok, const char* what)
{
  ++checks;
  if (!ok)
  {
    ++errors;
    std::printf("FAIL: %s\n", what);
  }
}

bool Feed(CStepDown& s, unsigned int count, double ms, double period)
{
  bool changed = false;
  for (unsigned int i = 0; i < count; ++i)
    changed = s.Timed(ms, period) || changed;
  return changed;
}

void ColdStart()
{
  constexpr unsigned int skip = CStepDown::SKIP;
  static_assert(skip == 48 && CStepDown::WINDOW == 48);
  for (double period : {1001.0 / 24, 1000.0 / 50, 1001.0 / 60, 1000.0 / 60})
  {
    // At two periods per picture, a window of 47 after discarding the
    // slowest is past its entire budget on the 25th timed picture.
    CStepDown s;
    s.Start();
    Check(!Feed(s, skip, 250, period), "warm-up is still excluded");
    Check(!Feed(s, 24, 2 * period, period), "the 24th can still be saved");
    Check(s.Timed(2 * period, period) && s.Current() == Filter::SPLINE16,
          "the 25th cannot be saved, try Spline16 first");
    const auto& w = s.Last();
    Check(w.frames == 25 && w.over == 25 && w.behind && w.periodMs == period &&
              std::abs(w.averageMs - 2 * period) < 1e-8 && w.maxMs == 2 * period,
          "log the measured window, not the projected one");
    Check(!Feed(s, skip + CStepDown::WINDOW - w.frames, 250, period),
          "a new level gets its own warm-up after the old window");
    Check(!Feed(s, 11, 5 * period, period), "never on fewer than twelve pictures");
    Check(s.Timed(5 * period, period) && s.Current() == Filter::SITED && !s.Measuring(),
          "the second level is independently over budget");
    s.Start();
    Check(s.Current() == Filter::LANCZOS3 && !s.Forced() && s.Windows() == 0,
          "a fresh start forgets both steps");
  }
  CStepDown tie;
  tie.Start();
  Feed(tie, skip, 1, 11);
  Check(!Feed(tie, 12, 47, 11), "exact budget remains eligible");
  Check(tie.Timed(47, 11), "one more exhausts the budget");
  // 20 * 2.35 * p and 47 * p are equal in real arithmetic. In double
  // precision the shorter product can round up while the sum rounds down.
  constexpr double p = 1000.0 / 120;
  tie.Start();
  Feed(tie, skip, 1, p);
  Check(!Feed(tie, 21, 2.35 * p, p), "a rounded tie cannot cause an early change");
  Check(tie.Timed(2.35 * p, p), "a further sample breaks the rounded tie");
}

void Transient()
{
  constexpr double p = 20;
  constexpr unsigned int n = CStepDown::WINDOW;
  for (unsigned int spike = 0; spike < n; ++spike)
  {
    CStepDown s;
    s.Start();
    Feed(s, CStepDown::SKIP, 1, p);
    bool changed = false;
    for (unsigned int i = 0; i < n; ++i)
      changed = s.Timed(i == spike ? 5000 : 5, p) || changed;
    Check(!changed && s.Current() == Filter::LANCZOS3 && s.Last().frames == n &&
              s.Last().averageMs == 5 && s.Last().maxMs == 5000,
          "a solitary spike never reduces quality");
  }
  // Even a large burst must wait when one picture is fast. The long
  // window will decide under the original rules if the load persists.
  for (unsigned int fast = 0; fast < 12; ++fast)
  {
    CStepDown s;
    s.Start();
    Feed(s, CStepDown::SKIP, 1, p);
    bool changed = false;
    for (unsigned int i = 0; i < n - 1; ++i)
      changed = s.Timed(i == fast ? 1 : 120, p) || changed;
    Check(!changed && s.Windows() == 0 && s.Timed(120, p),
          "the fastest sample can veto an early change");
  }
  // A burst long enough to overload the first level must not reach
  // a Spline16 window that used to start only at picture 145.
  CStepDown burst;
  burst.Start();
  Check(Feed(burst, 144, 120, p) && burst.Windows() == 1 &&
            burst.Current() == Filter::SPLINE16 && burst.Last().frames == 12,
        "a burst ending before the second measurement window costs just one step");
  Check(!Feed(burst, 48, 3, p) && burst.Windows() == 2 &&
            burst.Current() == Filter::SPLINE16 && burst.Last().averageMs == 3,
        "the next level starts its measurement on picture 145");
  CStepDown narrow;
  narrow.Start();
  Feed(narrow, CStepDown::SKIP, 2, p);
  Check(!Feed(narrow, 11, 120, p) && !narrow.Timed(0.95 * p, p) &&
            !Feed(narrow, 35, 120, p) && narrow.Timed(120, p),
        "a picture over the warning threshold can veto an early change");
  CStepDown later;
  later.Start();
  Feed(later, CStepDown::SKIP + n, 1, p);
  Check(!Feed(later, n - 1, 120, p) && later.Timed(120, p),
        "a later window keeps its original length");
  CStepDown near;
  near.Start();
  Feed(near, CStepDown::SKIP, 1, p);
  Check(!Feed(near, n, p, p) && near.Last().behind && near.Last().frames == n,
        "a full first window on the boundary needs a second");
  Check(!Feed(near, n - 1, p, p) && near.Timed(p, p), "second window unchanged");
  for (int i = 0; i < FILTERS; ++i)
  {
    CStepDown locked;
    locked.Start(i);
    Check(!Feed(locked, 512, 1000, p) && locked.Current() == static_cast<Filter>(i),
          "a manual choice stays in force");
  }
}

void DifferentPeriods()
{
  for (Measure how : {Measure::GPU_TIME, Measure::MISSED_REFRESHES})
  {
    for (unsigned int partial : {0u, 1u, 47u})
    {
      CStepDown s;
      s.Start(-1, how);
      auto window = [&](unsigned int count, double period)
      {
        bool changed = false;
        for (unsigned int i = 0; i < count; ++i)
        {
          const bool down = how == Measure::GPU_TIME ? s.Timed(0.95 * period, period)
                                                     : s.Presented(true, period);
          changed = down || changed;
        }
        return changed;
      };
      Check(!window(CStepDown::SKIP + CStepDown::WINDOW + partial, 1000.0 / 60) &&
                s.Last().behind && s.Windows() == 1, "one slow window at the previous rate");
      Check(!window(CStepDown::WINDOW, 1001.0 / 24) && s.Current() == Filter::LANCZOS3 &&
                s.Last().behind && s.Windows() == 2, "a new rate cannot inherit a slow window");
      Check(window(CStepDown::WINDOW, 1001.0 / 24) && s.Current() == Filter::SPLINE16,
            "two consecutive windows of the new rate count");
    }
  }
  CStepDown switched;
  switched.Start();
  Check(!Feed(switched, CStepDown::SKIP + 24, 40, 20) &&
            !Feed(switched, 48, 40, 42) && switched.Last().frames == 48 &&
            switched.Last().periodMs == 42, "no early change across a rate switch");
}

void Missing()
{
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (double bad : {inf, nan, -1.0})
  {
    CStepDown t;
    t.Start();
    Check(!Feed(t, 48, bad, 20) && !Feed(t, 48, 120, bad) &&
              !Feed(t, CStepDown::SKIP, 120, 20) && t.Windows() == 0,
          "invalid measurements never use up warm-up");
    Check(!Feed(t, 11, 120, 20) && !Feed(t, 48, bad, 20) && t.Timed(120, 20),
          "only valid pictures count");
    CStepDown f;
    f.Start(-1, Measure::MISSED_REFRESHES);
    for (unsigned int i = 0; i < 240; ++i)
      f.Presented(true, bad);
    Check(f.Windows() == 0, "invalid refresh periods are ignored");
  }
}
} // namespace

int main()
{
  ColdStart();
  Transient();
  DifferentPeriods();
  Missing();
  std::printf("%d checks, %d failed\n", checks, errors);
  std::puts(errors ? "CHROMA-START FAILED" : "CHROMA-START PASSED");
  return errors ? 1 : 0;
}
