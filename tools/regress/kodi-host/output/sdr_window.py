#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""First SDR picture and the next video. Only the window and driver are stand-ins."""
from pathlib import Path
import sys

x = Path(sys.argv[1]) / 'xbmc'
egl = (x / 'windowing/gbm/WinSystemGbmEGLContext.cpp').read_text()
video = (x / 'cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp').read_text()


def method(source, cls, name, kind='bool'):
    pos = source.index(kind + ' ' + cls + '::' + name + '(')
    return source[pos:source.index('\n}', pos) + 2].replace(cls + '::', '')


print(r'''
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
using EGLint = int;
using EGLConfig = unsigned;
enum { EGL_NATIVE_VISUAL_ID, EGL_NO_SURFACE = 0, EGL_NO_DISPLAY = 0, LOGWARNING, LOGERROR, LOGINFO,
       AVCOL_TRC_BT709, AVCOL_PRI_BT709, AVCOL_SPC_BT709, PQ, WIDE, HLG,
       FLOAT_OUTPUT_ATTEMPTS = 3, FLOAT_OUTPUT_WAIT = 5 };
namespace KODI::WINDOWING::GBM { constexpr int QUIRK_NEEDSPRIMARY = 1; }
struct CLog { template<class... Ts> static void LogF(Ts...) {} };
struct StringUtils { template<class... Ts> static std::string Format(Ts...) { return {}; } };
struct DRMHELPERS { static int FourCCToString(unsigned id) { return id; } };
struct COwnScanout { static bool IsUnorm16(unsigned id) { return id == 64; } };
struct VideoPicture {
  int colorBits = 10, color_transfer = PQ, color_primaries = WIDE, color_space = WIDE;
  bool hasDisplayMetadata = true, hasLightMetadata = true;
  int displayMetadata = 1, lightMetadata = 1;
  void SetParams(const VideoPicture& p) { *this = p; }
};
struct outputformat { bool active; int bpp; unsigned drm; int alpha = 0; };
struct gbm_bo {};
struct CWinSystemGbm {
  bool accept = true, videoPlane = false;
  int visits = 0;
  bool SetVideoOutput(const VideoPicture* p) {
    ++visits;
    if (accept) videoPlane = p != nullptr;
    return accept;
  }
};
struct Screen : CWinSystemGbm {
  std::shared_ptr<int> m_videoLayerBridge;
  std::shared_ptr<int> retired;
  int planeAtRetirement = 0;
  void RetireVideoLayer() {
    planeAtRetirement = plane;
    retired = std::move(m_videoLayerBridge);
  }
  struct EGL {
    unsigned fmt = 8;
    bool ten = false, display = true, surface = true;
    unsigned GetConfigAttrib(int) const { return fmt; }
    unsigned GetEGLConfig() const { return fmt; }
    void SetEGLConfig(unsigned f) { fmt = f; }
    int GetEGLDisplay() const { return display; }
    int GetEGLSurface() const { return surface; }
    bool ChooseConfig(int, unsigned f, bool, int, bool = false) {
      if (!display || (f == 10 && !ten)) return false;
      fmt = f;
      return true;
    }
  } m_eglContext;
  struct DRM {
    bool allowFloat = true;
    std::vector<outputformat> GetOutputFormats() {
      return {{true,8,8}, {true,10,10}, {true,16,16}, {true,16,64}};
    }
    bool TestFramebuffer(gbm_bo*) const { return allowFloat; }
    bool TakeFlipRefused() { return false; }
    bool TakeFlipDropped() { return false; }
    bool HasQuirk(int) { return false; }
    void SetActive(bool) {}
    void AllowModeset() {}
  } drm;
  DRM* m_DRM = &drm;
  int m_renderableType = 1, m_videoBits = 0, createdCount = 0, plane = 8;
  unsigned m_videosStarted = 1, m_floatOutputVideo = 0, m_displayChanges = 0, m_floatOutputDisplay = 0;
  int m_floatOutputFailures = 0, m_floatOutputWait = 0, m_ownFailures = 0, m_ownWait = 0;
  bool m_floatOutputShown = false, m_floatOutputBlocked = false, m_ownShown = false, m_ownBlocked = false;
  bool m_ownFramePacked = false, m_deepRgbAsked = false, m_ownDeepRgb = false, m_highBitDepthReported = false;
  bool own = false, floatingAllowed = false, refuseTen = false, refuseEight = false;
  bool FloatOutputUsable() { return floatingAllowed && !m_floatOutputBlocked; }
  bool IsFloatFormat(unsigned f) { return f == 16; }
  bool OutputBufferDeep() const { return m_eglContext.fmt > 8; }
  int GetOutputBitDepth() const { return m_eglContext.fmt; }
  int DescribeWindowConfigs(int, int) { return 0; }
  bool OwnScanoutOn() { return false; }
  bool OwnScanoutWanted(int) { return own; }
  bool OwnScanoutStart(int) { return own; }
  void OwnScanoutStop(const char*, bool) {}
  void RequeueOutputProperties() {}
  void FloatOutputFailed(const char*) { m_floatOutputBlocked = true; }
  void SetOutputPlaneFormat(gbm_bo*) { plane = m_eglContext.fmt; }
  gbm_bo buffer;
  bool CreateOutputSurface(unsigned f, gbm_bo*& bo) {
    ++createdCount;
    bo = &buffer;
    return m_eglContext.surface = !((f == 10 && refuseTen) || (f == 8 && refuseEight));
  }
''')
print(method(video, 'CDVBridgeGLES', 'ConversionOutputSdr'))
for name in ('ChooseEGLConfig', 'VideoOutputKeepsSurface', 'SetVideoOutput'):
    print(method(egl, 'CWinSystemGbmEGLContext', name))
print(method(egl, 'CWinSystemGbmEGLContext', 'VideoOutputBitDepth', 'int'))
print(r'''
};
int main() {
  int cases = 0, bad = 0;
  const auto check = [&](bool ok, const char* what) {
    ++cases;
    if (!ok) { ++bad; std::fprintf(stderr, "FAIL %s\n", what); }
  };
  for (int depth : {10,12}) {
    VideoPicture pq, sdr;
    pq.colorBits = depth;
    Screen s;
    check(s.ConversionOutputSdr(pq,sdr) && !sdr.hasDisplayMetadata && !sdr.hasLightMetadata, "metadata");
    check(!s.VideoOutputKeepsSurface(&sdr) && s.m_eglContext.fmt == 8, "strict handover probe");
    check(s.SetVideoOutput(&sdr) && s.videoPlane && s.visits == 1, "first picture");
    check(s.plane == 8 && s.createdCount == 0 && s.m_eglContext.surface, "reuse GUI surface");
    check(s.m_videoBits == depth && sdr.colorBits == depth && pq.color_transfer == PQ, "source precision");
    check(s.SetVideoOutput(nullptr) && !s.videoPlane && s.createdCount == 0, "menus");
    s.m_eglContext.ten = true;
    check(s.SetVideoOutput(&pq) && s.videoPlane && s.plane == 10, "next PQ video");
    check(s.SetVideoOutput(&sdr) && s.plane == 10 && s.createdCount == 1, "keep deep output");
    check(s.SetVideoOutput(nullptr) && s.plane == 8 && !s.videoPlane, "restore after PQ");
    Screen replacement;
    replacement.m_eglContext.ten = true;
    auto renderer = replacement.m_videoLayerBridge = std::make_shared<int>(12);
    check(replacement.SetVideoOutput(&pq) && replacement.m_videoLayerBridge == renderer &&
          !replacement.retired && replacement.plane == 10, "keep the layer with its renderer");
    renderer.reset();
    check(replacement.SetVideoOutput(nullptr) && !replacement.m_videoLayerBridge &&
          replacement.retired && *replacement.retired == 12 && replacement.planeAtRetirement == 10 &&
          replacement.plane == 8, "retire the old layer before changing plane");
    Screen h;
    check(!h.SetVideoOutput(&pq) && !h.videoPlane, "PQ must fail");
    for (int field = 0; field < 3; ++field) {
      VideoPicture changed = sdr;
      if (field == 0) changed.color_space = WIDE;
      if (field == 1) changed.color_transfer = HLG;
      if (field == 2) changed.color_primaries = WIDE;
      check(!h.SetVideoOutput(&changed) && !h.videoPlane, "other transfer or gamut");
    }
    Screen absent;
    absent.m_eglContext.surface = false;
    check(!absent.SetVideoOutput(&sdr) && absent.visits == 0, "no live surface");
    Screen refused;
    refused.accept = false;
    check(!refused.SetVideoOutput(&sdr) && refused.visits == 1, "plane refused");
    Screen f;
    f.floatingAllowed = true;
    check(f.SetVideoOutput(&sdr) && f.plane == 16 && f.videoPlane, "float available");
    Screen g;
    g.floatingAllowed = true;
    g.drm.allowFloat = false;
    check(g.SetVideoOutput(&sdr) && g.plane == 8 && g.videoPlane && g.createdCount == 2, "float refused");
    Screen r;
    r.m_eglContext.ten = r.refuseTen = true;
    check(r.SetVideoOutput(&sdr) && r.plane == 8 && r.videoPlane && r.createdCount == 2 &&
          r.m_eglContext.surface, "fixed surface refused");
    Screen none;
    none.m_eglContext.ten = none.refuseTen = none.refuseEight = true;
    check(!none.SetVideoOutput(&sdr) && !none.m_eglContext.surface && !none.videoPlane, "both refused");
    Screen hdr;
    hdr.floatingAllowed = true;
    hdr.drm.allowFloat = false;
    check(!hdr.SetVideoOutput(&pq) && !hdr.videoPlane, "no HDR on failed float");
    Screen a;
    a.own = true;
    check(a.SetVideoOutput(&sdr) && a.videoPlane && a.createdCount == 0, "own scanout");
  }
  std::printf("SDR window checks=%d failures=%d\n", cases, bad);
  return bad != 0;
}
''')
