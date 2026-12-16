// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// held_sound_test.cpp: whether a repeat of a held key plays its click (xbmc/input/HeldActionSound.h of the Kodi tree,
// issue #49). Kodi played the click of every repeat that the GUI took, and a list at its end, or one that waits for
// the hold to add up to the next step, takes them all: with a key held, a click many times a second while nothing
// moved. Now a repeat clicks only when it was taken and changed what one sees: the window on top, the control with
// the focus, a list's selected item, or what another control shows. Prints a line per failed check and PASSED or
// FAILED (n) last.
#include "input/HeldActionSound.h"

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

  std::printf(failed ? "FAILED (%d)\n" : "PASSED\n", failed);
  return failed ? 1 : 0;
}
