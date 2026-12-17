#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise the calibration handlers from a reviewed Kodi checkout on a fake display."""

from pathlib import Path
import subprocess
import sys
import tempfile


def between(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a + len(start))]


src = (Path(sys.argv[1]) / "xbmc/settings/windows/GUIWindowSettingsScreenCalibration.cpp").read_text()
test = r"""
#include <cassert>
#include <cstdio>
#include <memory>
#include <vector>

enum { ACTION_CHANGE_RESOLUTION, GUI_MSG_WINDOW_DEINIT, GUI_MSG_WINDOW_RESIZE,
       WINDOW_SCREEN_CALIBRATION, GUI_MSG_NOTIFY_ALL, CONTROL_VIDEO };
namespace SUBTITLES { enum class Align { MANUAL, AUTO }; }
struct CApplicationPlayer
{
  bool playing = false;
  unsigned updates = 0;
  bool IsPlayingVideo() { return playing; }
  void TriggerUpdateResolution() { ++updates; }
};
struct CDisplaySettings
{
  static CDisplaySettings& GetInstance() { static CDisplaySettings s; return s; }
  std::shared_ptr<CApplicationPlayer> player;
  int current = 23976, requests = 0, saved = 0, written = 0, resized = 0;
  bool calibrating = true, empty = false;
  using Align = SUBTITLES::Align;
  Align align = Align::AUTO;
  static auto& GetAppComponents() { return GetInstance(); }
  template<class T> auto GetComponent() { return player; }
  static auto* GetSettingsComponent() { return &GetInstance(); }
  static auto* GetWinSystem() { return &GetInstance(); }
  static auto* GetGUI() { return &GetInstance(); }
  auto* GetSettings() { return this; }
  auto* GetSubtitlesSettings() { return this; }
  auto GetAlignment() { return align; }
  auto& GetWindowManager() { return *this; }
  auto& GetGfxContext() { return *this; }
  int GetCurrentResolution() { return 120000; }
  int GetVideoResolution() { return current; }
  void GetAllowedResolutions(std::vector<int>& v) { if (!empty) v = {23976, 120000}; }
  void Save() { ++saved; }
  void UpdateCalibrations() { ++written; }
  void SetCalibrating(bool c) { calibrating = c; }
  void SetVideoResolution(int r, bool force) { assert(!force); ++requests; current = r; }
  void SendMessage(int, int, int, int what) { assert(what == GUI_MSG_WINDOW_RESIZE); ++resized; }
};
using CServiceBroker = CDisplaySettings;
#define SET_CONTROL_VISIBLE(id) visible = true
#define SET_CONTROL_HIDDEN(id) visible = false
@PLAYER@
struct CGUIWindowSettingsScreenCalibration
{
  unsigned int m_iCurRes = 0;
  std::vector<int> m_Res;
  bool visible = false, m_isSubtitleBarEnabled = true;
  void ResetControls() { assert(m_iCurRes < m_Res.size()); }
  unsigned int FindCurrentResolution() { return 0; }
  void UpdateResolutions(bool opening);
  bool Change()
  {
    switch (int id = ACTION_CHANGE_RESOLUTION; id) {
      @ACTION@
    }
    return false;
  }
  void Close()
  {
    switch (int id = GUI_MSG_WINDOW_DEINIT; id) {
      @EXIT@
    }
  }
};
@MODES@
int main()
{
  auto& d = CDisplaySettings::GetInstance();
  for (int state = 0; state < 3; ++state)
    for (bool play : {false, true})
      for (bool manual : {false, true})
      {
        d = {};
        if (state != 2)
          d.player = std::make_shared<CApplicationPlayer>();
        if (d.player)
          d.player->playing = (state == 1);
        d.align = manual ? SUBTITLES::Align::MANUAL : SUBTITLES::Align::AUTO;
        CGUIWindowSettingsScreenCalibration window;
        window.UpdateResolutions(true);
        assert(window.visible == (state == 1));
        if (d.player)
          d.player->playing = play;
        const bool video = play && d.player;
        assert(window.Change());
        assert(d.requests == (video ? 0 : 1));
        d.current = 23976;
        window.UpdateResolutions(false);
        assert(window.visible == video && window.m_isSubtitleBarEnabled == (!video || manual));
        assert(window.m_Res.size() == (video ? 1u : 2u));
        if (d.player)
          assert(d.player->updates == unsigned(state == 1));
        const int before = d.requests;
        const int resized = d.resized;
        window.Close();
        assert(d.saved == 1 && d.written == 1 && !d.calibrating && d.resized == resized + 1);
        if (d.requests - before != !video || d.current != (video ? 23976 : 120000))
          return 2;
      }
  d = {};
  d.empty = true;
  CGUIWindowSettingsScreenCalibration window;
  window.UpdateResolutions(true);
  assert(window.Change() && d.requests == 0 && window.m_Res.size() == 1);
  puts("CALIBRATION PASSED: 12 playback and subtitle combinations, empty mode list");
}
"""
for key, begin, end in (
    ("@PLAYER@", "auto VideoPlayerForCalibration()", "} // unnamed namespace"),
    ("@ACTION@", "case ACTION_CHANGE_RESOLUTION:", "// ignore all gesture"),
    ("@EXIT@", "case GUI_MSG_WINDOW_DEINIT:", "case GUI_MSG_WINDOW_INIT:"),
    ("@MODES@", "void CGUIWindowSettingsScreenCalibration::UpdateResolutions(",
     "unsigned int CGUIWindowSettingsScreenCalibration::FindCurrentResolution()"),
):
    test = test.replace(key, between(src, begin, end))
if "UpdateResolutions(false);" not in between(src, "case GUI_MSG_NOTIFY_ALL:", "case GUI_MSG_GESTURE_NOTIFY:"):
    sys.exit("Resize no longer refreshes playback modes")
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "calibration"
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-O1", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-x", "c++", "-", "-o", str(exe)],
                   input=test, text=True, check=True)
    sys.exit(subprocess.run([str(exe)], timeout=10).returncode)
