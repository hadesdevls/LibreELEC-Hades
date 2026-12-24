#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""pointer_focus.py <Kodi source>: the arrows of a remote after its pointer went over a button that they cannot reach.

The parts of CGUIWindow::OnAction() and OnMouseAction() that give the focus back, and the two rules that they ask, of
the source, against doubles of the controls. With any of those rules gone, the same checks must fail."""
from pathlib import Path
import subprocess
import sys
import tempfile

TESTS = r'''
#include <algorithm>
#include <array>
#include <cstdio>
#include <set>
#include <vector>
enum { ACTION_MOVE_LEFT = 1, ACTION_MOVE_RIGHT, ACTION_MOVE_UP, ACTION_MOVE_DOWN, ACTION_SELECT_ITEM = 7 };
enum { GUI_MSG_SETFOCUS = 40 };
struct CAction { int id; int GetID() const { return id; } };
struct CGUIAction { bool any; bool HasAnyActions() const { return any; } };
struct CGUIMessage { CGUIMessage(int m, int, int c) : message(m), control(c) {} int message, control; };
struct CGUIControl
{
  enum GUICONTROLTYPES { GUICONTROL_BUTTON, GUICONTROL_SLIDER, GUICONTROL_LIST };
  int id; GUICONTROLTYPES type = GUICONTROL_BUTTON; std::set<int> to{}; bool can = true; int took = 0;
  int GetID() const { return id; }
  GUICONTROLTYPES GetControlType() const { return type; }
  CGUIAction GetAction(int arrow) const { return {to.contains(arrow)}; }
};
@RULES@
struct Window
{
  std::vector<CGUIControl> controls; CGUIControl* focus = nullptr;
  int m_focusBeforePointer = 0, m_defaultControl = 5;
  int GetID() const { return 10000; }
  int GetFocusedControlID() const { return focus ? focus->id : 0; }
  CGUIControl* GetFocusedControl() { return focus; }
  CGUIControl* GetFirstFocusableControl(int id)
  {
    for (auto& c : controls) if ((!id || c.id == id) && c.can) return &c;
    return nullptr;
  }
  bool OnMessage(CGUIMessage& m) { focus = GetFirstFocusableControl(m.control); return focus != nullptr; }
  void Pointer(size_t over)
  {
@SEEN@
    focus = &controls[over];
  }
  bool OnAction(const CAction& action)
  {
    CGUIControl* focusedControl = GetFocusedControl();
@BACK@
    ++focusedControl->took;
    return true;
  }
};
int checks = 0, bad = 0;
void is(bool ok, const char* what) { ++checks; if (!ok) { ++bad; std::printf("FAILED %s\n", what); } }
using C = CGUIControl;
//! a menu (5) with a button (7), the ground around it, a slider with no id, and a close button that has its own way out
Window Menu() { return {{{5, C::GUICONTROL_LIST}, {7}, {0}, {0, C::GUICONTROL_SLIDER}, {0, C::GUICONTROL_BUTTON, {ACTION_MOVE_DOWN}}}}; }
int main()
{
  for (const int arrow : {ACTION_MOVE_LEFT, ACTION_MOVE_RIGHT, ACTION_MOVE_UP, ACTION_MOVE_DOWN})
  {
    Window w = Menu(); w.focus = &w.controls[1]; w.Pointer(2); w.Pointer(2);
    is(w.OnAction({arrow}) && w.GetFocusedControlID() == 7, "an arrow goes back to the button that had the focus");
    is(w.controls[1].took == 0, "and only that: the next one moves");
    w.OnAction({arrow}); is(w.controls[1].took == 1, "the next one is of that button");
  }
  { Window w = Menu(); w.focus = &w.controls[1]; w.Pointer(2); w.OnAction({ACTION_SELECT_ITEM});
    is(w.controls[2].took == 1, "OK is still a click where the pointer is"); }
  { Window w = Menu(); w.focus = &w.controls[1]; w.Pointer(0); w.Pointer(2); w.OnAction({ACTION_MOVE_UP});
    is(w.GetFocusedControlID() == 5, "to the last one that the pointer went over"); }
  { Window w = Menu(); w.focus = &w.controls[1]; w.Pointer(2); w.controls[1].can = false; w.OnAction({ACTION_MOVE_UP});
    is(w.GetFocusedControlID() == 5, "to the default one, where that one is gone"); }
  { Window w = Menu(); w.Pointer(2); w.OnAction({ACTION_MOVE_UP});
    is(w.GetFocusedControlID() == 5, "to the default one, where nothing had the focus"); }
  { Window w = Menu(); w.Pointer(2); w.controls[0].can = w.controls[1].can = false; w.OnAction({ACTION_MOVE_UP});
    is(w.controls[2].took == 1, "as before, where there is nowhere to go"); }
  { Window w = Menu(); w.focus = &w.controls[1]; w.Pointer(3); w.OnAction({ACTION_MOVE_LEFT});
    is(w.controls[3].took == 1, "a slider keeps its arrows"); }
  { Window w = Menu(); w.focus = &w.controls[1]; w.Pointer(4); w.OnAction({ACTION_MOVE_UP});
    is(w.controls[4].took == 1, "a button with a way out keeps its arrows"); }
  { Window w = Menu(); w.focus = &w.controls[1]; w.OnAction({ACTION_MOVE_UP});
    is(w.controls[1].took == 1, "a button with an id keeps its arrows"); }
  std::printf("Pointer focus failures: %d/%d\n", bad, checks);
  return bad != 0;
}
'''


def between(text, head, end, keep=True):
    assert text.count(head) == 1, (text.count(head), head)
    at = text.index(head)
    stop = text.index(end, at)
    return text[at:stop + len(end) if keep else stop]


def once(text, old, new):
    assert text.count(old) == 1, (text.count(old), old)
    return text.replace(old, new)


def run(rules, seen, back, folder):
    (folder / 't.cpp').write_text(TESTS.replace('@RULES@', rules).replace('@SEEN@', seen).replace('@BACK@', back))
    subprocess.run(['g++', '-std=c++20', '-O1', '-fsanitize=address,undefined', '-o', folder / 't', folder / 't.cpp'],
                   check=True)
    return subprocess.run([folder / 't'], capture_output=True, text=True)


source = (Path(sys.argv[1]) / 'xbmc/guilib/GUIWindow.cpp').read_text()
rules = (between(source, 'bool IsArrow(int action)\n', '\n}\n') +
         between(source, 'bool OnlyForThePointer(const CGUIControl& control)\n', '\n}\n'))
seen = between(source, '  if (const int focused = GetFocusedControlID())\n', '  UnfocusFromPoint(mousePoint);', False)
back = between(source, '  if (focusedControl && IsArrow(action.GetID())', '\n  }\n')
assert source.count('  m_focusBeforePointer = 0;\n') == 1  # a window that opens has seen no pointer
with tempfile.TemporaryDirectory() as folder:
    folder = Path(folder)
    good = run(rules, seen, back, folder)
    print(good.stdout, end='')
    broken = (
        ('as before', rules, seen, once(back, 'focusedControl && IsArrow', 'false && IsArrow')),
        ('any key', once(rules, 'return action == ACTION_MOVE_LEFT', 'return true || action == ACTION_MOVE_LEFT'), seen, back),
        ('a slider too', once(rules, ' || control.GetControlType() != CGUIControl::GUICONTROL_BUTTON', ''), seen, back),
        ('a button with a way out too', once(rules, 'return control.GetAction(arrow).HasAnyActions();', 'return false && arrow;'), seen, back),
        ('a button with an id too', once(rules, 'control.GetID() != 0 || ', ''), seen, back),
        ('always the default one', rules, '', back),
        ('one that is gone', rules, seen, once(back, '!id || !GetFirstFocusableControl(id)', '!id')))
    caught = 0
    for name, *parts in broken:
        result = run(*parts, folder)
        caught += result.returncode == 1
        if result.returncode != 1:
            print('NOT CAUGHT', name)
print(f'Changes caught: {caught}/{len(broken)}')
sys.exit(good.returncode or caught != len(broken))
