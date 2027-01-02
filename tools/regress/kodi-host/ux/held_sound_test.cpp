// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// held_sound_test.cpp: whether a repeat of a held key plays its click (xbmc/input/HeldActionSound.h of the Kodi tree,
// issue #49). Kodi played the click of every repeat that the GUI took, and a list at its end, or one that waits for
// the hold to add up to the next step, takes them all: with a key held, a click many times a second while nothing
// moved. Now a repeat clicks only when it was taken and changed what one sees: the window on top, the control with
// the focus or another control's value. A list change waits for its rendered position. Prints PASSED or
// FAILED (n) last. (3.1.1) And no faster than the output can play it.
#include "input/HeldActionSound.h"

#include <chrono>
#include <cstdio>
#include <string>

using KODI::INPUT::GuiFocusState;
using KODI::INPUT::HeldActionPlaysSound;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

int main()
{
  int a = 0, b = 0;
  GuiFocusState list;
  list.window = 10025; // the videos window
  list.control = &a;
  list.controlId = 50;
  list.item = 41; // its last item

  // held down at the end of the list: taken, nothing moves
  expect(!HeldActionPlaysSound(true, list, list), "a list at its end: a repeat that moves nothing is silent");
  // the hold has not added up to the next step yet (CGUIBaseContainer::OnAction() takes it and moves nothing)
  expect(!HeldActionPlaysSound(true, list, list), "a repeat before the next step is silent");
  // the selection moved
  GuiFocusState moved = list;
  moved.item = 42;
  expect(HeldActionPlaysSound(true, list, moved), "a list whose selection moved clicks");
  // not taken: never (as Kodi)
  expect(!HeldActionPlaysSound(false, list, moved), "a repeat that nothing took is silent");
  // the focus went to another control, of the same id or not
  GuiFocusState other = list;
  other.control = &b;
  expect(HeldActionPlaysSound(true, list, other), "the focus on another control (the same id) clicks");
  other = list;
  other.controlId = 51;
  expect(HeldActionPlaysSound(true, list, other), "the focus on a control of another id clicks");
  // another window or dialog on top
  other = list;
  other.window = 10140;
  expect(HeldActionPlaysSound(true, list, other), "another window on top clicks");
  // a slider in the settings: its value is what it shows
  GuiFocusState slider;
  slider.window = 10140;
  slider.control = &b;
  slider.controlId = 7;
  slider.text = "50 %";
  GuiFocusState up = slider;
  up.text = "51 %";
  expect(HeldActionPlaysSound(true, slider, up), "a slider whose value changed clicks");
  expect(!HeldActionPlaysSound(true, slider, slider), "a slider at its end is silent");
  // nothing has the focus (an empty window): a repeat that changes nothing is silent
  GuiFocusState none;
  none.window = 10000;
  expect(!HeldActionPlaysSound(true, none, none), "no focus and nothing changed: silent");

  using KODI::INPUT::HeldListSound;
  HeldListSound sound;
  sound.Arm(0, 1, 3, {0, 5}, {1, 5});
  sound.Draw({1, 5}, 0, 100);
  expect(sound.Presented(1) == 0 && sound.Pending(), "no click before scrolling");
  sound.Draw({1, 5}, 25, 100);
  expect(sound.Presented(1) == 0 && sound.Pending(), "below the next row");
  sound.Draw({1, 5}, 50, 100);
  sound.Draw({1, 5}, 50, 100);
  expect(sound.Presented(1) == 3 && !sound.Pending(), "one row once across two draws");
  expect(!sound.Presented(1), "no second click on the same frame");

  sound.Arm(0, 2, 4, {5, 2}, {4, 2});
  sound.Draw({4, 2}, 450, 100);
  expect(sound.Presented(2) == 4, "reverse scroll has the same crossing point");
  sound.Arm(0, 3, 3, {-2, 0}, {-1, 0});
  sound.Draw({-1, 0}, -150, 100);
  expect(sound.Presented(3) == 3, "negative first row in a wrapping list");

  sound.Arm(0, 4, 3, {1, 2}, {2, 2});
  sound.Arm(4, 5, 3, {2, 2}, {3, 2});
  sound.Draw({3, 2}, 160, 100);
  expect(sound.Presented(5) == 3 && sound.Pending(), "the earlier step was still visible");
  sound.Draw({3, 2}, 230, 100);
  expect(!sound.Presented(5), "between rows");
  sound.Draw({3, 2}, 270, 100);
  expect(sound.Presented(5) == 3 && !sound.Pending(), "final row after key release");

  sound.Arm(0, 6, 3, {1, 2}, {2, 2});
  sound.Arm(6, 7, 4, {2, 2}, {1, 2});
  sound.Draw({1, 2}, 100, 100);
  expect(!sound.Presented(7) && !sound.Pending(), "reversal before the next visible row");
  sound.Arm(0, 8, 3, {1, 2}, {1, 3});
  sound.Draw({1, 3}, 100, 100);
  expect(sound.Presented(8) == 3 && !sound.Pending(), "panel column or highlight moves");
  sound.Arm(0, 9, 3, {1, 2}, {7, 2});
  sound.Draw({7, 2}, 700, 100);
  expect(sound.Presented(9) == 3 && !sound.Pending(), "one click for one drawn jump");

  sound.Arm(0, 10, 3, {1, 2}, {2, 2});
  sound.Draw({2, 2}, 0, 100);
  expect(!sound.Presented(10) && sound.Pending(), "first press is already accounted for");
  sound.Draw({2, 2}, 200, 100);
  expect(!sound.Presented(11) && !sound.Pending(), "the focus changed");
  sound.Arm(0, 12, 3, {1, 2}, {2, 2});
  sound.Draw({2, 2}, 200, 100);
  sound.Cancel();
  expect(!sound.Presented(12), "list reset");
  sound.Arm(0, 13, 3, {1, 2}, {2, 2});
  expect(!sound.Presented(13), "list was not drawn");
  sound.Arm(0, 14, 3, {1, 2}, {2, 2});
  sound.Draw({3, 2}, 300, 100);
  expect(!sound.Presented(14), "a later selection replaces the pending one");
  sound.Arm(0, 15, 3, {1, 2}, {2, 2});
  sound.Draw({2, 2}, 200, 0);
  expect(!sound.Presented(15), "invalid size");

  // (3.1.1) the steps of a list that speeds up under a held key come faster than the output plays their clicks. Here
  // three seconds of them, at the 33 ms of an ordinary list and at the 17 of a long one, and at the 125 of a remote
  using std::chrono::microseconds;
  const auto clicks = [](int step) {
    KODI::INPUT::SoundPace pace;
    const int click = 0;
    const std::chrono::steady_clock::time_point start{std::chrono::hours(1)};
    std::chrono::steady_clock::time_point last{};
    int played = 0;
    bool room = true;
    for (int at = 0; at < 3000000; at += step)
    {
      const auto now = start + microseconds(at);
      if (!pace.Plays(&click, now))
        continue;
      room &= !played || now - last >= std::chrono::milliseconds(50);
      last = now;
      ++played;
    }
    return room ? played : -1;
  };
  expect(clicks(33334) == 45, "a click every other step of a list that speeds up, and room for each in the output");
  expect(clicks(16667) == 45, "one every four steps of a long list");
  expect(clicks(125000) == 24, "every click of a remote");
  KODI::INPUT::SoundPace pace;
  const std::chrono::steady_clock::time_point now{std::chrono::hours(1)};
  expect(pace.Plays(&a, now), "the first sound");
  expect(pace.Plays(&b, now), "another sound right after it");
  expect(!pace.Plays(&b, now + microseconds(59999)), "the same one too soon");
  expect(pace.Plays(&b, now + microseconds(60000)), "and in time");

  std::printf(failed ? "FAILED (%d)\n" : "PASSED\n", failed);
  return failed ? 1 : 0;
}
