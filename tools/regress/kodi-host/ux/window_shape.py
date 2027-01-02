#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""window_shape.py <Kodi source>: a window that is open while the screen gets another shape is opened again in it, as
when coming back to it: the settings stay in their section and category, and a folder stays where it was
(CGUIWindowManager::FrameMove()). Each of the changes listed below must make the same checks fail."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

SOURCE = (Path(sys.argv[1]) / 'xbmc/guilib/GUIWindowManager.cpp').read_text()
START, END = '  // A window of the skin that is open while the screen gets another shape', '  if (pWindow)\n    pWindow->FrameMove();'
if SOURCE.count(START) != 1 or SOURCE.count(END) != 1:
    sys.exit('The window that is opened again was not found')
CODE = SOURCE[SOURCE.index(START):SOURCE.index(END)]
CHANGES = (
    ('the section of the settings', 'WINDOW_INVALID, pWindow->GetID());', 'WINDOW_INVALID, 0);'),
    ('the category, or the folder', 'WINDOW_INVALID, pWindow->GetID());', 'pWindow->GetID(), pWindow->GetID());'),
    ('a question that is open', ' && !HasModalDialog(false)', ''),
    ('a profile that changes', ' && !IsSwitchingProfile()', ''),
    ('each frame', 'm_checkShape = false;', ''),
    ('Home, which does it', 'pWindow->GetID() != WINDOW_HOME && ', ''),
    ('the same shape', ' && pWindow->ShapeChanged()', ''),
    ('no end before', 'pWindow->OnMessage(leave);', ''))
TEST = r'''
#include <cstdio>
#include <initializer_list>
enum { GUI_MSG_WINDOW_INIT, GUI_MSG_WINDOW_DEINIT, WINDOW_INVALID = 9999, WINDOW_HOME = 10000, VIDEOS = 10025,
       SETTINGS = 10016, SYSTEM = 10018 };
struct CGUIMessage { int message, sender, control, one{}, two{}; };
int wide = 0;
struct CGUIWindow
{
  int id, section{}, place{7}, shape{}, opened{}, closed{};
  int GetID() const { return id + section; }
  bool ShapeChanged() const { return shape != wide; }
  void OnMessage(CGUIMessage& m)
  {
    if (m.message == GUI_MSG_WINDOW_DEINIT)
    {
      ++closed;
      return;
    }
    ++opened;
    if (id == SETTINGS)
      section = m.two - id; // (CGUIWindowSettingsCategory)
    if (m.one != WINDOW_INVALID)
      place = 0; // (the category of the settings, the folder of a list)
    shape = wide;
  }
};
struct Manager
{
  bool m_checkShape{}, dialog{}, profile{};
  bool HasModalDialog(bool) const { return dialog; }
  bool IsSwitchingProfile() const { return profile; }
  void FrameMove(CGUIWindow* pWindow)
  {
@CODE@
  }
};
int failed = 0;
void Check(const char* what, bool right)
{
  if (!right)
  {
    std::printf("FAILED: %s\n", what);
    ++failed;
  }
}
int main()
{
  for (const int id : {SETTINGS, VIDEOS})
  {
    CGUIWindow w{id, id == SETTINGS ? SYSTEM - SETTINGS : 0};
    const int before = w.GetID();
    Manager m;
    wide = 310;
    m.m_checkShape = m.dialog = true;
    m.FrameMove(&w);
    Check("not under a question", !w.opened);
    m.dialog = false;
    m.profile = true;
    m.FrameMove(&w);
    Check("not while the profile changes", !w.opened);
    m.profile = false;
    m.FrameMove(&w);
    Check("once, and closed before", w.opened == 1 && w.closed == 1);
    Check("the same window", w.GetID() == before);
    Check("where it was", w.place == 7);
    wide = 0;
    m.FrameMove(&w);
    Check("only when it is told", w.opened == 1);
    w.shape = 0;
    m.m_checkShape = true;
    m.FrameMove(&w);
    Check("only for another shape", w.opened == 1);
  }
  CGUIWindow home{WINDOW_HOME};
  Manager m;
  wide = 310;
  m.m_checkShape = true;
  m.FrameMove(&home);
  Check("Home does it by itself", !home.opened && !home.closed);
  return failed != 0;
}
'''


def run(code):
    with tempfile.TemporaryDirectory() as folder:
        source, program = Path(folder) / 't.cpp', Path(folder) / 't'
        source.write_text(TEST.replace('@CODE@', code))
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++20', '-Wall', '-Wextra', '-Wno-missing-field-initializers',
                        '-Werror', str(source), '-o', str(program)], check=True)
        return subprocess.run([str(program)], capture_output=True, text=True, timeout=20)


whole = run(CODE)
if whole.returncode:
    sys.exit(whole.stdout)
for name, old, new in CHANGES:
    if CODE.count(old) != 1:
        sys.exit(f'Not in the code, or more than once: {name}')
    if not run(CODE.replace(old, new)).returncode:
        sys.exit(f'Not caught: {name}')
print(f'Window shape: right, {len(CHANGES)} changes caught')
