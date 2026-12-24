#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The value beside a slider: a sign where it is more or less, and none where it is nothing.

CGUIControlSliderSetting::FormatText() is Kodi's own text.
"""

from pathlib import Path
import subprocess
import sys
import tempfile


source = (Path(sys.argv[1]) / "xbmc/settings/windows/GUIControlSettings.cpp").read_text()
start = source.index("bool CGUIControlSliderSetting::FormatText(")
text = source[start:source.index("\n}\n", start) + 3]

code = r"""
#include <cstdint>
#include <cstdio>
#include <format>
#include <stdexcept>
#include <string>
#define LOGERROR 0
struct CLog { template<typename... A> static void Log(A&&...) {} };
struct StringUtils
{
  template<typename A> static std::string Format(const std::string& f, A a) { return std::vformat(f, std::make_format_args(a)); }
};
struct CVariant
{
  double d = 0.0;
  bool whole = false;
  bool isDouble() const { return !whole; }
  double asDouble() const { return d; }
  int64_t asInteger() const { return static_cast<int64_t>(d); }
};
struct CGUIControlSliderSetting
{
  static bool FormatText(const std::string&, const CVariant&, const std::string&, std::string&);
};
//TEXT
int main()
{
  struct { const char* format; double value; bool whole; const char* said; } of[] = {
    {"{:+.1f} %", 0.0, false, "0.0 %"}, {"{:+.1f} %", 0.04, false, "0.0 %"}, {"{:+.1f} %", -0.04, false, "0.0 %"},
    {"{:+.1f} %", 0.5, false, "+0.5 %"}, {"{:+.1f} %", -10.0, false, "-10.0 %"}, {"{0:+d} %", 0, true, "0 %"},
    {"{0:+d} %", 100, true, "+100 %"}, {"{0:+d} %", -5, true, "-5 %"}, {"{:d} Hz", 0, true, "0 Hz"}, {"{:.2f}", 1.0, false, "1.00"}};
  int bad = 0;
  for (const auto& one : of)
  {
    std::string said;
    if (!CGUIControlSliderSetting::FormatText(one.format, {one.value, one.whole}, "a.setting", said) || said != one.said)
      ++bad, std::printf("said: %s, not %s\n", said.c_str(), one.said);
  }
  std::string said;
  bad += CGUIControlSliderSetting::FormatText("{:s}", {1.0, true}, "a.setting", said) ? 1 : 0; // (a format that is not one)
  std::printf("Values with the wrong sign: %d/11\n", bad);
  return bad != 0;
}
"""

BROKEN = (("npos &&", "npos ||"), ('"123456789"', '"0123456789"'), ("formattedText.starts_with('+') || ", ""),
          (" || formattedText.starts_with('-')", ""))


def run(directory, name, text):
    exe = Path(directory) / name
    subprocess.run(["g++", "-std=c++20", "-O1", "-Wall", "-x", "c++", "-", "-o", exe], input=code.replace("//TEXT", text),
                   text=True, check=True)
    return subprocess.run([exe], timeout=20, text=True, capture_output=True)


with tempfile.TemporaryDirectory() as directory:
    whole = run(directory, "whole", text)
    print(whole.stdout, end="")
    caught = 0
    for number, (old, new) in enumerate(BROKEN):
        assert text.count(old) == 1, old
        caught += run(directory, "broken%d" % number, text.replace(old, new)).returncode == 1
    print("Changes caught: %d/%d" % (caught, len(BROKEN)))
    sys.exit(whole.returncode or caught != len(BROKEN))
