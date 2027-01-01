#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Exercise the list branch with the two results of a selection and a change
# of input window, including a dialog that closes back to the original ID.
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc'
media = (root / 'windows/GUIMediaWindow.cpp').read_text(encoding='utf-8')
first = media.index('else if (m_viewControl.HasControl(iControl))', media.index('case GUI_MSG_CLICKED:'))
last = media.index('\n    }\n    break;', first)
branch = media[first:last]

print(r'''
#include <cstdio>
#include <cstdint>
#include <initializer_list>

enum Action
{
  ACTION_SELECT_ITEM,
  ACTION_MOUSE_LEFT_CLICK,
  ACTION_CONTEXT_MENU,
  ACTION_MOUSE_RIGHT_CLICK,
  ACTION_NAV_BACK,
  ACTION_MOVE_UP,
  ACTION_MOVE_DOWN,
  ACTION_PLAYER_PLAY
};

struct Windows
{
  uint64_t activation{1};
  int id{1};
  uint64_t GetInputActivation() const { return activation; }
  Windows& GetWindowManager() { return *this; }
} gui;

struct CServiceBroker
{
  static Windows* GetGUI() { return &gui; }
};

struct View
{
  int selected{0};
  int GetSelectedItem() const { return selected; }
  bool HasControl(int id) const { return id == 50; }
};

struct Message
{
  Action action;
  int GetParam1() const { return action; }
};

struct List
{
  View m_viewControl;
  bool accepted{false};
  int transitions{0};
  int selections{0};
  int menus{0};
  int forwarded{0};

  bool OnSelect(int)
  {
    ++selections;
    gui.activation += transitions;
    if (transitions == 1)
      ++gui.id;
    return accepted;
  }
  void OnPopupMenu(int) { ++menus; }
  bool Click(Message message, int iControl = 50)
  {
    do
    {
      if (iControl < 0)
        return false;
''')
print(branch)
print(r'''
    } while (false);
    ++forwarded;
    return false;
  }
};

int main()
{
  int failed = 0;
  auto check = [&](bool ok, const char* name)
  {
    if (!ok)
    {
      std::printf("FAIL %s\n", name);
      ++failed;
    }
  };
  for (Action action : {ACTION_SELECT_ITEM, ACTION_MOUSE_LEFT_CLICK})
  {
    for (int transitions : {0, 1, 2})
    {
      for (bool accepted : {false, true})
      {
        List view;
        view.transitions = transitions;
        view.accepted = accepted;
        const bool expected = accepted || transitions != 0;
        const int previous = gui.id;
        const bool handled = view.Click({action});
        check(view.selections == 1 && !view.menus && handled == expected &&
              view.forwarded == !expected && gui.id == previous + (transitions == 1),
              "consume a handled selection or a change of input window");
      }
    }

    List repeat;
    repeat.accepted = true;
    repeat.transitions = 2;
    const bool first = repeat.Click({action});
    const bool second = repeat.Click({action});
    check(first && second && repeat.selections == 2 && !repeat.forwarded, "second deliberate press");

    List empty;
    empty.m_viewControl.selected = -1;
    check(!empty.Click({action}) && !empty.selections && empty.forwarded == 1, "empty selection");
    List outside;
    check(!outside.Click({action}, 99) && !outside.selections && outside.forwarded == 1, "other control");
  }
  for (Action action : {ACTION_CONTEXT_MENU, ACTION_MOUSE_RIGHT_CLICK})
  {
    List view;
    check(view.Click({action}) && view.menus == 1 && !view.selections && !view.forwarded, "context menu");
  }
  for (Action action : {ACTION_NAV_BACK, ACTION_MOVE_UP, ACTION_MOVE_DOWN, ACTION_PLAYER_PLAY})
  {
    List view;
    check(!view.Click({action}) && !view.menus && !view.selections && view.forwarded == 1, "other action");
  }
  if (!failed)
    std::puts("ALL PASSED");
  return failed != 0;
}
''')
