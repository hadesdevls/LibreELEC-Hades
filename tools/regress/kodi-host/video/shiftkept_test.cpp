// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// shiftkept_test.cpp (1.3, point 12, issue #30: "Shift+Print Screen" did nothing of its own): which keys pressed with
// Shift alone keep Shift (ShiftKept.h of the tree under test, as CKeyboardStat::TranslateKey() uses it), and, in the
// source, that TranslateKey() asks it and that the keymap of Hades gives Shift+Print Screen its action.
//  - Print Screen keeps Shift: <printscreen mod="shift"> is reached
//  - the letters and F1 to F24 keep it, as before; Shift+8 (the asterisk), Shift+1, the arrows, Enter and Home do not,
//    as before
// -DOLD_RULE decides as before 1.3 (Print Screen loses Shift), which must fail.
// Prints FAIL lines and "SHIFT-KEPT PASSED" or "SHIFT-KEPT FAILED (n)" last.
#include "input/keyboard/ShiftKept.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int failures = 0;

void check(bool ok, const std::string& what)
{
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

bool Kept(uint32_t unicode, uint32_t vkey)
{
#if defined(OLD_RULE)
  return (unicode >= 'A' && unicode <= 'Z') || (unicode >= 'a' && unicode <= 'z') ||
         (vkey >= XBMCVK_F1 && vkey <= XBMCVK_F24);
#else
  return KODI::KEYBOARD::ShiftKept(unicode, vkey);
#endif
}
} // namespace

int main()
{
  check(Kept(0, XBMCVK_PRINTSCREEN), "Shift+Print Screen keeps Shift");
  check(Kept('A', XBMCVK_A) && Kept('z', XBMCVK_Z), "Shift+A to Z keep Shift, as before");
  check(Kept(0, XBMCVK_F1) && Kept(0, XBMCVK_F24), "Shift+F1 to F24 keep Shift, as before");
  check(!Kept('*', XBMCVK_8) && !Kept('!', XBMCVK_1), "Shift+8 and Shift+1 are the asterisk and !, as before");
  check(!Kept(0, XBMCVK_LEFT) && !Kept(0, XBMCVK_RETURN) && !Kept(0, XBMCVK_HOME) && !Kept(0, XBMCVK_PAUSE),
        "Shift+arrow, Enter, Home and Pause lose Shift, as before");

  const std::string stat = Read("xbmc/input/keyboard/KeyboardStat.cpp");
  check(stat.find("if (modifiers == CKey::MODIFIER_SHIFT && !ShiftKept(unicode, vkey))\n    modifiers = 0;") !=
            std::string::npos,
        "KeyboardStat.cpp: TranslateKey() keeps Shift where ShiftKept() says so");
  const std::string keymap = Read("system/keymaps/keyboard.xml");
  check(keymap.find("<printscreen mod=\"shift\">TakeScreenshot(video)</printscreen>") != std::string::npos,
        "keyboard.xml: Shift+Print Screen saves the frame of the video");
  std::printf("%s (%d failed)\n", failures ? "SHIFT-KEPT FAILED" : "SHIFT-KEPT PASSED", failures);
  return failures ? 1 : 0;
}
