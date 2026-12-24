#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Print a test of the wait for a slow display when only the kind of signal changes: what CWinSystemGbm does after
each frame, over a player and a display made here. A video that follows another one, with the menus in between or
without them, gets the wait of its own change, and a change that comes while the display is lost starts it again.

Usage: display_signal.py <Kodi tree> > test.cpp
"""
from pathlib import Path
import sys

text = (Path(sys.argv[1]) / 'xbmc/windowing/gbm/WinSystemGbm.cpp').read_text(encoding='utf-8')


def method(signature):
    if text.count('\n' + signature) != 1:
        raise ValueError(signature)
    at = text.index('\n' + signature) + 1
    return text[at:text.index('\n}\n', at) + 3]


print(r'''#include "windowing/gbm/DisplayWait.h"

#include <iostream>
#include <memory>
#include <string>

using namespace KODI::WINDOWING::GBM;
namespace KODI::UTILS
{
enum class Eotf { TRADITIONAL_SDR = 0, PQ = 2, HLG = 3 };
}
using KODI::UTILS::Eotf;
constexpr int LOGINFO = 0;
struct CLog
{
  template<class... A>
  static void Log(A&&...) {}
};

//! The player: a video is open from the start of its opening, and shown once its renderer is made
struct CApplicationPlayer
{
  bool open{false}, shown{false};
  bool IsPlaying() const { return open; }
  bool IsPlayingAudio() const { return false; }
  bool IsRenderingVideo() const { return shown; }
};
static const auto player = std::make_shared<CApplicationPlayer>();
struct Components
{
  template<class T>
  std::shared_ptr<T> GetComponent() const { return player; }
};
struct Settings
{
  int GetInt(const std::string&) const { return 0; }
};
struct SettingsComponent
{
  const Settings* GetSettings() const { static Settings settings; return &settings; }
};
struct Strings
{
  std::string Get(int) const { return {}; }
};
struct Resources
{
  const Strings& GetLocalizeStrings() const { static Strings strings; return strings; }
};
struct CServiceBroker
{
  static Components GetAppComponents() { return {}; }
  static const SettingsComponent* GetSettingsComponent() { static SettingsComponent settings; return &settings; }
  static Resources GetResourcesComponent() { return {}; }
};
struct StringUtils
{
  static std::string Format(const std::string& text, int) { return text; }
};
static int notices = 0;
struct CGUIDialogKaiToast
{
  enum eMessageType { Info };
  static void QueueNotification(eMessageType, const std::string&, const std::string&, int, bool, int, const char*)
  {
    ++notices;
  }
  static void CloseGroup(const char*) {}
};
constexpr int TOAST_MESSAGE_TIME = 1000;
constexpr const char* DISPLAY_WAIT_NOTICE = "";
static int64_t clockMs = 100000;
static int64_t SteadyMs() { return clockMs; }

struct CWinSystemGbm
{
  Eotf m_eotf{Eotf::TRADITIONAL_SDR};
  bool m_dispReset{false}, m_displayWaitTold{false}, native{false};
  int ofDisplay{8000}, losses{0};
  DISPLAY_WAIT::CDisplayWait m_displayWait;
  DISPLAY_WAIT::CSignalChange m_signalChange;
  bool NativeDVOutputInUse() const { return native; }
  int DisplayWaitMs() const { return ofDisplay; }
  std::string DisplayWaitKey() const { return {}; }
  void OnLostDevice()
  {
    if (m_dispReset)
      return; // not told again
    ++losses;
    m_dispReset = true;
  }
  void StartDisplayReset();
  bool DisplayResetDue(unsigned int video);
  // A frame of this video, and the time until the display is back, or -1 where nothing waits for it
  int64_t Frame(unsigned int video, Eotf eotf, bool dv = false)
  {
    m_eotf = eotf;
    native = dv;
    clockMs += 20;
    if (DisplayResetDue(video))
      m_dispReset = false;
    return m_dispReset ? m_displayWait.Left(clockMs) : -1;
  }
  // Until the display is back
  void Back(unsigned int video)
  {
    for (int i = 0; m_dispReset && i < 2000; ++i)
      Frame(video, m_eotf, native);
  }
};
namespace
{''')
print(method('bool VideoOpen()'))
# (the test fails, and is still built, on a tree that does not have it)
print(method('bool VideoShown()') if 'bool VideoShown()' in text else '')
print('}')
print(method('void CWinSystemGbm::StartDisplayReset()'))
print(method('bool CWinSystemGbm::DisplayResetDue('))
print(r'''
static int failed = 0;
static void Check(const std::string& what, bool ok)
{
  std::cout << (ok ? "ok   " : "FAIL ") << what << "\n";
  failed += !ok;
}

int main()
{
  constexpr auto SDR = Eotf::TRADITIONAL_SDR, PQ = Eotf::PQ;
  for (const bool menus : {false, true})
  {
    const std::string how = menus ? ", with a frame of the menus before the next one" : "";
    CWinSystemGbm w;
    *player = {};
    w.Frame(0, SDR);
    *player = {true, false};
    Check("nothing waits for a video that opens" + how, w.Frame(1, SDR) == -1);
    player->shown = true;
    Check("the first picture in HDR10 is waited for" + how, w.Frame(1, PQ) == 8 && w.losses == 1);
    w.Back(1);
    Check("once" + how, !w.m_dispReset && w.Frame(1, PQ) == -1 && w.losses == 1);
    if (menus)
    {
      // One video replaces another, and it is open already as the first one leaves the screen
      player->shown = false;
      Check("the menus are not waited for" + how, w.Frame(2, SDR) == -1 && w.losses == 1);
      for (int i = 0; i < 100; ++i) // 2 s to open it
        w.Frame(2, SDR);
      player->shown = true;
    }
    Check("the next video in Dolby Vision is" + how, w.Frame(2, PQ, true) == 8 && w.losses == 2);
    w.Back(2);
    Check("and goes on" + how, w.Frame(2, PQ, true) == -1 && w.losses == 2);
  }
  {
    CWinSystemGbm w;
    *player = {true, true};
    w.Frame(1, SDR);
    w.Frame(1, PQ);
    for (int i = 0; i < 150; ++i) // 3 s
      w.Frame(1, PQ);
    const auto before = w.m_displayWait.Left(clockMs);
    Check("Dolby Vision three seconds after HDR10: from then on, with no other loss",
          before == 5 && w.Frame(1, PQ, true) == 8 && w.losses == 1);
    w.Back(1);
    Check("the same video does not wait again", w.Frame(1, PQ) == -1 && w.losses == 1);
    player->shown = player->open = false;
    Check("nor do the menus after it", w.Frame(1, SDR) == -1 && w.losses == 1);
    w.ofDisplay = 0;
    *player = {true, true};
    Check("nothing without a wait for this display", w.Frame(2, PQ) == -1 && w.losses == 1);
    Check("and the wait was told", notices > 0);
  }
  std::cout << (failed ? "FAILED\n" : "ALL PASSED\n");
  return failed != 0;
}''')
