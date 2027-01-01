#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""Run Kodi's Dolby Vision start and end frames with a recording EGL and display."""
from pathlib import Path
import sys

xbmc = Path(sys.argv[1]) / 'xbmc'
window = (xbmc / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text()
egl = (xbmc / 'utils/EGLUtils.cpp').read_text()


def method(source, owner, name):
    signature = owner + '::' + name + '('
    if source.count(signature) != 1:
        sys.exit(f'expected one definition of {signature}')
    pos = source.index(signature)
    code = source[source.rindex('\n', 0, pos) + 1:source.index('\n}', pos) + 2]
    return code.replace(signature, name + '(', 1)


print(r'''
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#include "windowing/gbm/DVStartSignal.h"
#include "windowing/gbm/ModeChangeHold.h"
#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>
#include <type_traits>

using namespace KODI::WINDOWING::GBM;
constexpr int EGL_NO_DISPLAY = 0, EGL_NO_SURFACE = 0, EGL_TRUE = 1, EGL_OPENGL_ES3_BIT = 64;
enum { LOGWARNING, LOGINFO };

struct CLog
{
  static inline std::string reason;
  static inline unsigned warnings = 0;

  // The bridge supplies the diagnostic as a string argument. The elapsed time varies.
  template<class... Args>
  static void Log(int level, const char*, Args... args)
  {
    if (level != LOGWARNING)
      return;
    ++warnings;
    ([&] {
      if constexpr (std::is_convertible_v<Args, const char*>)
        reason = args;
    }(), ...);
  }
};

struct RESOLUTION_INFO
{
  int iScreenWidth = 3840, iScreenHeight = 2160;
  float fRefreshRate = 23.976f;
};

struct CServiceBroker
{
  bool m_videoDVStartSignal = true;
  static CServiceBroker* GetSettingsComponent()
  {
    static CServiceBroker broker;
    return &broker;
  }
  CServiceBroker* GetAdvancedSettings() { return this; }
};

enum class Fault { NONE, DRAW, SWAP, DISPLAY, SURFACE, PREPARE, COMMIT };

struct Window
{
  Fault fault;
  std::string calls;
  Window* m_dvBridge = this;
  Window* m_DRM = this;
  CDVStartSignal m_dvStart;
  CModeChangeHold m_modeHold;
  CHeldModeAnnouncement m_modeAnnounce;
  struct Output { bool HoldsOutput() const { return false; } } m_outputHandover;
  int m_nWidth = 3840, m_nHeight = 2160, m_renderableType = EGL_OPENGL_ES3_BIT;
  int g_dvStreamProfile = 7, g_dvStreamCompatibility = 6;
  bool m_videoOutputUp = false, m_guiCompositing = false;
  bool m_dvEndDeferred = false, m_dvMovePending = false, m_dvHandOver = false;
  bool m_dvStartRefreshAsked = true;
  bool m_dvStartWaits = false, m_dvStartFirstFrame = false, m_dvStartReset = false;
  bool m_dvEndOfStreamSent = false;
  std::chrono::steady_clock::time_point m_dvStartAt{}, m_dvRestoreRetry{};
  int m_eglDisplay = 1, m_eglSurface = 1, accepted = 0;

  explicit Window(Fault value) : fault(value)
  {
    CLog::reason.clear();
    CLog::warnings = 0;
    if (fault == Fault::DISPLAY)
      m_eglDisplay = EGL_NO_DISPLAY;
    if (fault == Fault::SURFACE)
      m_eglSurface = EGL_NO_SURFACE;
  }

  DVBRIDGE::Rasters DVRasters() { return DVBRIDGE::Rasters::ONLY_2160; }
  int OutputToldFor(const RESOLUTION_INFO&) { return static_cast<int>(DVBRIDGE::OpenedOutput::NATIVE_DV); }
  CModeChangeHold::Change ModeChangeOf(const RESOLUTION_INFO&)
  {
    return {true, true, true, false, false, false, true, false, false};
  }
  bool DVTransportModeOf(const RESOLUTION_INFO&) { return true; }
  bool NativeDVLowLatency() { return false; }
  bool NativeDVHdmi14b() { return false; }
  bool NativeDVOutputDisabled() { return false; }
  int GetOutputBitDepth() { return 8; }
  void VideoSeen() {}
  bool BeginDVBridge() { return true; }
  bool SetMode(const RESOLUTION_INFO&) { return true; }
  void SetVideoMode(const RESOLUTION_INFO&, std::nullptr_t) {}
  void AnnounceHeldModeChange(bool) {}
  void HeldModeChangeCommitted(bool, bool) {}
  int64_t NowMs() { return 1; }
  void DVStartRelease() { calls += 'L'; }
  void StartSignalPresented(bool ok) { accepted += ok ? 1 : -1; }
  bool EndDVBridge() { calls += 'R'; return true; }
  const char* DVEndOfStreamUnfit() { return nullptr; }

  bool DrawStartSignal(int, int, int, bool, unsigned int& packets, const char*& why)
  {
    calls += 'D';
    if (fault == Fault::DRAW)
    {
      why = "drawing failed";
      return false;
    }
    packets = 1;
    return true;
  }
  bool DrawEndOfStream(int fb, int w, int h, bool flip, unsigned int& packets, const char*& why)
  {
    return DrawStartSignal(fb, w, h, flip, packets, why);
  }
  void glFinish() { calls += 'W'; }
  bool SwapOutputBuffers() { calls += 'S'; return TrySwapBuffers(); }
  int eglSwapBuffers(int, int)
  {
    calls += 'E';
    return fault == Fault::SWAP ? 0 : EGL_TRUE;
  }

  bool FlipDVBridgePage(Output&, bool)
  {
    // The same false result can mean a failure before the driver was asked.
    calls += 'P';
    if (fault == Fault::PREPARE)
      return false;
    calls += 'K';
    return fault != Fault::COMMIT;
  }
''')

print(method(egl, 'CEGLContextUtils', 'TrySwapBuffers'))
for name in ('DVStartSignal', 'PresentDVEndOfStream'):
    print(method(window, 'CWinSystemGbmGLESContext', name))

print(r'''
};

static unsigned checks = 0, errors = 0;
static void Check(bool ok, const char* part, const char* test)
{
  ++checks;
  errors += !ok;
  std::printf("%s: %u %s %s\n", ok ? "ok" : "FAIL", checks, part, test);
}

int main()
{
  struct Case
  {
    Fault fault;
    const char* name;
    const char* calls;
    const char* reason;
  };
  constexpr Case cases[]{
      {Fault::NONE, "success", "DWSEPK", ""},
      {Fault::DRAW, "drawing", "D", "drawing failed"},
      {Fault::SWAP, "swap", "DWSE", "its buffer could not be swapped"},
      {Fault::DISPLAY, "no display", "DWS", "its buffer could not be swapped"},
      {Fault::SURFACE, "no surface", "DWS", "its buffer could not be swapped"},
      {Fault::PREPARE, "preparation", "DWSEP", "its buffer could not be presented"},
      {Fault::COMMIT, "commit", "DWSEPK", "its buffer could not be presented"},
  };

  for (const auto& c : cases)
  {
    const bool ok = c.fault == Fault::NONE;
    const bool draw = c.fault == Fault::DRAW;
    Window start(c.fault);
    const bool handled = start.DVStartSignal({});
    const std::string expected = std::string(c.calls) + (ok ? "" : draw ? "L" : "R");
    Check(handled == !draw && start.calls == expected && start.accepted == (ok ? 1 : -1) &&
              start.m_dvStartWaits == ok && start.m_dvStartRefreshAsked == !ok &&
              start.m_dvStart.Off() == !ok &&
              CLog::reason == c.reason && CLog::warnings == !ok,
          "start", c.name);

    Window end(c.fault);
    end.PresentDVEndOfStream();
    Check(end.m_dvEndOfStreamSent && end.calls == c.calls && CLog::reason == c.reason &&
              CLog::warnings == !ok,
          "end", c.name);
  }
  std::printf("DV signal: %u checks, %u failed\n", checks, errors);
  return errors ? 1 : 0;
}
''')
