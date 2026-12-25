// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// held_scroller_test.cpp: the click of a held key is asked for as much before the row crosses the highlight as the
// audio engine takes to play it (issue #49; CGUIBaseContainer::DrawHeldSound()). The CScroller of the Kodi tree
// (held_scroller_gen.py) and its HeldListSound, over a list of 100 px a row whose key is held: each row heard within
// one frame of its crossing, once, in order, and none after the list stopped; and GetValueAhead() where Update() will
// leave the scroll. Prints PASSED or FAILED (n) last.
#include "held_scroller.h"
#include "input/HeldActionSound.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

static std::shared_ptr<Tweener> Curve(int kind)
{
  std::shared_ptr<Tweener> tweener;
  if (kind == 1)
    tweener = std::make_shared<CubicTweener>();
  if (kind == 2)
    tweener = std::make_shared<SineTweener>();
  if (tweener)
    tweener->SetEasing(kind == 1 ? EASE_OUT : EASE_INOUT);
  return tweener;
}

static void Ahead()
{
  for (int kind = 0; kind < 3; ++kind)
    for (unsigned int ahead : {0u, 16u, 40u, 90u, 200u, 400u})
    {
      CScroller a(200, Curve(kind)), b(200, Curve(kind));
      double worst = 0;
      unsigned int now = 1000;
      for (CScroller* s : {&a, &b})
      {
        s->Update(now - 16); // (a list is drawn before a key moves it)
        s->ScrollTo(300);
      }
      // (asked for, and not begun: it begins with the next update)
      CScroller begun(b);
      begun.Update(now);
      begun.Update(now + ahead);
      expect(std::abs(a.GetValueAhead(ahead) - begun.GetValue()) < 1e-3f, "before its first update");
      for (int frame = 0; frame < 20; ++frame, now += 16)
      {
        a.Update(now);
        b.Update(now);
        CScroller later(b);
        later.Update(now + ahead);
        worst = std::max(worst, std::abs(static_cast<double>(a.GetValueAhead(ahead) - later.GetValue())));
        expect(a.GetValue() == b.GetValue(), "looking ahead moves nothing");
      }
      expect(worst < 1e-3, "curve " + std::to_string(kind) + ", " + std::to_string(ahead) + " ms ahead: off by " +
                               std::to_string(worst) + " px");
    }
}

// a key held for rows steps of stepMs each; the list drawn at 60 Hz; a click is heard delayMs after it is asked for
static void Held(int kind, int rows, int stepMs, int delayMs, bool ahead, double& worst, int& clicks, int& after)
{
  using KODI::INPUT::ListPosition;
  CScroller s(200, Curve(kind));
  KODI::INPUT::HeldListSound sound;
  uint64_t pending = 0, ticket = 0;
  std::vector<double> crossed, heard;
  int target = 0;
  double before = 0, stopped = 0;
  for (double t = 1000; t < 1000 + rows * stepMs + 1000; t += 1000.0 / 60)
  {
    while (target < rows && t >= 1000 + target * stepMs)
    {
      sound.Arm(pending, ++ticket, 3, ListPosition{target, 0}, ListPosition{target + 1, 0});
      pending = ticket;
      ++target;
      s.ScrollTo(target * 100.0f);
    }
    s.Update(static_cast<unsigned int>(t));
    const double at = s.GetValue();
    for (int row = 1; row <= rows; ++row)
      if (before < row * 100 - 50 && at >= row * 100 - 50)
        crossed.push_back(t);
    if (at != before)
      stopped = t;
    before = at;
    if (sound.Pending())
      sound.Draw({target, 0}, s.GetValueAhead(ahead ? delayMs : 0), 100);
    if (pending && sound.Presented(pending))
      heard.push_back(t + delayMs);
    if (!sound.Pending())
      pending = 0;
  }
  clicks = static_cast<int>(heard.size());
  expect(crossed.size() == static_cast<size_t>(rows), "every row crosses");
  worst = 0;
  after = 0;
  for (size_t i = 0; i < heard.size() && i < crossed.size(); ++i)
    worst = std::max(worst, std::abs(heard[i] - crossed[i]));
  for (double t : heard)
    after += t > stopped + 17;
}

int main()
{
  Ahead();
  for (int kind = 0; kind < 3; ++kind)
    for (int step : {100, 50, 34})
    {
      double worst;
      int clicks, after;
      const std::string what = "curve " + std::to_string(kind) + ", a row every " + std::to_string(step) + " ms";
      // the delay that the list can make up for: a row crosses some ms after its step
      Held(kind, 20, step, 40, true, worst, clicks, after);
      std::printf("%s, 40 ms: %d clicks, at most %.0f ms off, %d after the end\n", what.c_str(), clicks, worst, after);
      expect(clicks == 20 && after == 0, what + ": one click a row, none after the end");
      Held(kind, 20, step, 200, true, worst, clicks, after);
      const double with = worst;
      std::printf("%s, 200 ms: %d clicks, at most %.0f ms off, %d after the end", what.c_str(), clicks, worst, after);
      expect(clicks == 20, what + ": one click a row");
      Held(kind, 20, step, 200, false, worst, clicks, after);
      std::printf(" (asked for as it crosses: %.0f ms, %d)\n", worst, after);
      expect(with < worst - 40, what + ": nearer than asked for as the row crosses");
    }
  std::printf(failed ? "FAILED (%d)\n" : "PASSED\n", failed);
  return failed ? 1 : 0;
}
