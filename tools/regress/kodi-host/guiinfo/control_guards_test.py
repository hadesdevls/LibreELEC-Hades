#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Verify the lifetime of the GUI guard in the real Python control methods."""

from pathlib import Path
import subprocess
import sys
import tempfile


source = (Path(sys.argv[1]) / "xbmc/interfaces/legacy/Control.cpp").read_text()


def method(name):
    start = source.index(name)
    return source[start:source.index("\n    }", start) + 6]


code = r"""
#include <cassert>
#include <cstdio>
#include <string>
using String = std::string;
using CVariant = std::string;
int depth, calls, reads, writes, failures;
struct DelayedCallGuard { explicit DelayedCallGuard(void*) {} };
namespace XBMCAddonUtils
{
struct GuiLock
{
  GuiLock(void*, bool offScreen)
  {
    assert(!offScreen && depth == 0);
    ++calls;
    ++depth;
  }
  ~GuiLock() { --depth; }
};
}
struct CGUIControl
{
  bool shown = true;
  bool IsVisible() const
  {
    ++reads;
    failures += depth != 1;
    return shown;
  }
};
struct CGUIEditControl : CGUIControl
{
  enum INPUT_TYPE { TEXT, NUMBER };
  INPUT_TYPE selected = TEXT;
  String label;
  void SetInputType(INPUT_TYPE type, const CVariant& heading)
  {
    ++writes;
    failures += depth != 1;
    selected = type;
    label = heading;
  }
};
struct Control
{
  void* languageHook{};
  CGUIControl* pGUIControl{};
  bool isVisible();
};
struct ControlEdit : Control { void setType(int type, const String& heading); };
"""
code += method("bool Control::isVisible()") + "\n"
code += method("void ControlEdit::setType(") + "\n"
code += r"""
int main()
{
  ControlEdit control;
  CGUIEditControl edit;
  control.pGUIControl = &edit;
  for (int i = 0; i < 10000; ++i)
  {
    edit.shown = i % 2 == 0;
    assert(control.isVisible() == edit.shown && depth == 0);
    control.setType(i % 2, edit.shown ? "text" : "number");
    assert(edit.selected == i % 2 && edit.label == (edit.shown ? "text" : "number"));
    assert(depth == 0);
  }
  assert(calls == 20000 && reads == 10000 && writes == 10000);
  control.pGUIControl = nullptr;
  assert(!control.isVisible());
  control.setType(1, "detached");
  assert(reads == 10000 && writes == 10000 && depth == 0);
  std::printf("Control accesses outside the GUI guard: %d of 20000\n", failures);
  return failures != 0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / "control_guards"
    subprocess.run(["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-x", "c++",
                    "-", "-o", exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True, timeout=10)
