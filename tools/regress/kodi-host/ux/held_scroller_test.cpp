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

// With no movements in the look, the list is in its place in the first frame, and nothing is ahead of it
static void Still()
{
  CHadesLook::still = true;
  for (int kind = 0; kind < 3; ++kind)
  {
    CScroller s(200, Curve(kind));
    s.Update(984);
    s.ScrollTo(300);
    expect(s.GetValueAhead(0) == 300 && s.GetValueAhead(40) == 300, "still: it is there already");
    s.Update(1000);
    expect(s.GetValue() == 300 && !s.IsScrolling(), "still: one frame, curve " + std::to_string(kind));
  }
  CHadesLook::still = false;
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

// Three columns and three rows, with focus at the bottom right (item 8).
// A held key can reach item 14 in one action, or end on item 9 when
// only one tile remains. Only the destination gets the focused layout.
static void Panel(int kind, bool shortRow, bool reverse, bool preload, int delay)
{
  using namespace KODI::INPUT;
  const ListPosition origin{0, 8};
  const ListPosition last = shortRow ? ListPosition{1, 6} : ListPosition{2, 8};
  const auto from = reverse ? last : origin;
  const auto to = reverse ? origin : last;
  CScroller s(200, Curve(kind));
  // ScrollCorrectionRange is one row. The final scroll starts one row
  // from the destination in either direction.
  s.SetValue((to.row + (reverse ? 1 : -1)) * 100.0f);
  s.ScrollTo(to.row * 100.0f);
  HeldListSound sound;
  sound.Arm(0, 1, 3, from, to);
  int clicks = 0;
  bool highlighted = false;
  for (unsigned int t = 1000; t <= 1300; t += 10)
  {
    s.Update(t);
    const float begin = (to.row + to.slot / 3) * 100.0f - s.GetValue();
    const float end = begin + 100;
    const bool inView = begin < 300 && end > 0;
    const bool rendered = preload || inView;
    highlighted |= inView;
    if (sound.Pending())
    {
      sound.Draw(to, s.GetValueAhead(delay), 100);
      sound.PanelFocus(rendered, begin, end, 300);
    }
    if (sound.Presented(1))
      ++clicks;
  }
  expect(highlighted && clicks == 1 && !sound.Pending(), "one click for the focused tile");
}

static void PanelEdges()
{
  using namespace KODI::INPUT;
  for (int kind = 0; kind < 3; ++kind)
    for (bool shortRow : {false, true})
      for (bool reverse : {false, true})
        for (bool preload : {false, true})
          for (int delay : {0, 40, 200})
            Panel(kind, shortRow, reverse, preload, delay);

  HeldListSound sound;
  sound.Arm(0, 1, 3, {0, 8}, {2, 8});
  for (bool rendered : {false, true})
  {
    sound.Draw({2, 8}, 120, 100);
    sound.PanelFocus(rendered, 300, 400, 300);
    expect(!sound.Presented(1) && sound.Pending(), "no focus at the bottom clip edge");
  }
  sound.Draw({2, 8}, 140, 100);
  sound.PanelFocus(true, 280, 380, 300);
  expect(sound.Presented(1) == 3 && !sound.Pending(), "tile enters before the projected row");

  sound.Arm(0, 2, 4, {2, 0}, {0, 0});
  sound.Draw({0, 0}, 80, 100);
  sound.PanelFocus(true, -100, 0, 300);
  expect(!sound.Presented(2) && sound.Pending(), "no focus at the top clip edge");
  sound.Arm(2, 3, 3, {0, 0}, {2, 0});
  sound.Draw({2, 0}, 150, 100);
  sound.PanelFocus(true, 20, 120, 300);
  expect(!sound.Presented(3) && !sound.Pending(), "no click when an unseen move is undone");

  sound.Arm(0, 4, 3, {0, 7}, {0, 8});
  sound.Draw({0, 8}, 0, 100);
  sound.PanelFocus(true, 200, 300, 300);
  expect(sound.Presented(4) == 3 && !sound.Pending(), "a new column within the row");
  sound.Arm(0, 5, 3, {0, 8}, {1, 8});
  sound.Draw({1, 8}, 45, 100);
  sound.PanelFocus(true, 290, 390, 300);
  expect(!sound.Presented(5) && sound.Pending(), "ordinary panel scroll still uses the projection");
  sound.Draw({1, 8}, 50, 100);
  sound.PanelFocus(true, 285, 385, 300);
  expect(sound.Presented(5) == 3 && !sound.Pending(), "ordinary panel scroll at the crossing");

  // A quick repeat can replace the selected tile between two frames. Even
  // when the audio lead reaches the target, a clipped tile has not appeared.
  for (bool preload : {false, true})
  {
    sound.Arm(0, 6, 3, {0, 8}, {1, 8});
    sound.Draw({1, 8}, 75, 100);
    sound.PanelFocus(preload, 300, 400, 300);
    expect(!sound.Presented(6) && sound.Pending(), "projected tile is still below the grid");
    sound.Arm(6, 7, 3, {1, 8}, {2, 8});
    sound.Draw({2, 8}, 175, 100);
    sound.PanelFocus(true, 292, 392, 300);
    expect(sound.Presented(7) == 3 && !sound.Pending(), "only the replacement entered the grid");

    sound.Arm(0, 8, 4, {1, 0}, {0, 0});
    sound.Draw({0, 0}, 25, 100);
    sound.PanelFocus(preload, -100, 0, 300);
    expect(!sound.Presented(8) && sound.Pending(), "projected tile is still above the grid");
    sound.Arm(8, 9, 3, {0, 0}, {1, 0});
    sound.Draw({1, 0}, 100, 100);
    sound.PanelFocus(true, 0, 100, 300);
    expect(!sound.Presented(9) && !sound.Pending(), "turning back before a visible change");
  }
}

// Accelerating across the edge of a list can move both the cursor
// and the first row in a single repeat. Only one item gets focus.
static void ListEdges()
{
  using namespace KODI::INPUT;
  for (bool reverse : {false, true})
    for (bool preload : {false, true})
    {
      const ListPosition from = reverse ? ListPosition{1, 1} : ListPosition{0, 1};
      const ListPosition to = reverse ? ListPosition{0, 0} : ListPosition{1, 2};
      HeldListSound sound;
      sound.Arm(0, 1, 3, from, to);
      int clicks = 0;
      for (int step = 0; step <= 10; ++step)
      {
        const float pixels = (reverse ? 10 - step : step) * 10.0f;
        const float begin = (to.row + to.slot) * 100.0f - pixels;
        sound.Draw(to, pixels, 100);
        if (sound.MovesCursorAndOffset())
          sound.PanelFocus(preload || step > 0, begin, begin + 100, 300);
        if (sound.Presented(1))
        {
          expect(step > 0, "no click with the target still clipped");
          ++clicks;
        }
      }
      expect(clicks == 1 && !sound.Pending(), "one click across the edge of a list");
    }

  HeldListSound sound;
  sound.Arm(0, 1, 3, {0, 1}, {0, 2});
  expect(!sound.MovesCursorAndOffset(), "the cursor alone moved");
  sound.Arm(1, 2, 3, {0, 2}, {1, 2});
  expect(sound.MovesCursorAndOffset(), "two repeats before the same draw");
  sound.Arm(2, 3, 4, {1, 2}, {0, 1});
  sound.Draw({0, 1}, 0, 100);
  expect(!sound.Presented(3) && !sound.Pending(), "reversal before the next page appeared");
  sound.Arm(0, 4, 3, {0, 2}, {2, 2});
  expect(!sound.MovesCursorAndOffset(), "the offset alone moved");
}

// Waiting for an ancestor that clips the selection must not keep
// asking for sound forever, or replay it after an idle redraw.
static void HiddenFocus()
{
  using namespace KODI::INPUT;
  for (unsigned int start : {0u, 400u, 0xffffffc0u})
  {
    HeldListSound sound;
    const ListPosition from{0, 1}, to{0, 2};
    const auto draw = [&](unsigned int now, bool shown) {
      sound.Draw(to, 0, 100);
      sound.PanelFocus(shown, 0, 100, 300);
      sound.LimitFocusWait(now, 200);
      return sound.Presented(1);
    };
    sound.Arm(0, 1, 3, from, to);
    expect(!draw(start, false) && sound.Pending(), "clipped selection");
    expect(draw(start + 199, true) == 3 && !sound.Pending(), "selection enters view");
    sound.Arm(0, 1, 3, from, to);
    expect(!draw(start, false) && !draw(start + 200, false) && !sound.Pending(),
           "release a permanently clipped selection");
    sound.Arm(0, 1, 3, from, to);
    expect(!draw(start, false) && !draw(start + 60000, true) && !sound.Pending(),
           "no stale click after an idle redraw");
    sound.Arm(0, 1, 3, from, to);
    expect(draw(start + 61000, true) == 3, "no delay for a fresh selection");
  }
}

int main()
{
  HiddenFocus();
  ListEdges();
  PanelEdges();
  Ahead();
  Still();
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
