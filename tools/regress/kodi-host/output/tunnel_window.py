#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades

"""tunnel_window.py (3.1.1): the window of 16 bits that carries the HDR10 that Hades makes over the tunnel
(HDR10TunnelWindow.h), and when it is taken, let go and given up.

The real methods of the window system and of the renderer (Hdr10TunnelWanted(), AskHdr10Tunnel(), TunnelWindowBegin(),
TunnelWindowLetGo(), TunnelWindowFrame(), TunnelWindowTooSlow(), SdrAsHdr10Wanted(), LinkLevels(), the part of
SetVideoOutput() that goes on with a tunnel that is there, and CLinuxRendererGLES::TunnelWindowDrop()) run against a model
of the output. Then, in the source, the order that the renderer takes them in, and that nothing that is for a picture of
the bridge is done for one that is drawn into the window. What goes out is measured in tunnel_window_test.cpp."""
from pathlib import Path
import re
import sys

root = Path(sys.argv[1])
gbm = root / 'xbmc/windowing/gbm'
ctx = (gbm / 'WinSystemGbmGLESContext.cpp').read_text()
head = (gbm / 'WinSystemGbmGLESContext.h').read_text()
renderer = (root / 'xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp').read_text()
C = 'CWinSystemGbmGLESContext::'


def method(src, sig):
    at = src.index(sig)
    return src[at:src.index('\n}\n', at) + 3]


def flat(text):
    return re.sub(r'\s+', ' ', re.sub(r'//[^\n]*', '', text))


# ---- in the source: what cannot be run here
notes = []


def need(ok, what):
    notes.append((bool(ok), what))


def ordered(text, *parts):
    at = -1
    for part in parts:
        at = text.find(part, at + 1)
        if at < 0:
            return False
    return True


configure = method(renderer, 'bool CLinuxRendererGLES::Configure(')
need(ordered(configure, 'AskHdr10Tunnel(m_hdr10Tunnel, m_tunnelAsks ? &output : nullptr, m_tunnelWork)',
             'SetVideoOutput(&output)', 'SetColorimetry(&output)', 'TunnelWindowBegin(output.color_transfer)',
             'm_fullRange = m_sdrInMenus || m_tunnelWindow || m_fullRangeOrdinary;', 'SetHDR(&output)'),
     'Configure(): asked before the output transition, taken once the colorimetry is queued, before the HDR metadata')
# each output that is set up again for the picture itself has let the window go
after = configure[configure.index('m_passthroughHDR = CServiceBroker::GetWinSystem()->SetHDR(&output);'):]
falls = [m.start() for m in re.finditer(r'SetVideoOutput\(&picture\)', after)]
need(len(falls) == 3 and all('TunnelWindowDrop(dvWindow);' in after[after.rfind('\n  if (', 0, at):at] for at in falls),
     'Configure(): each fallback to the output of the picture gives the window up first')
changed = flat(method(renderer, 'bool CLinuxRendererGLES::DVBridgeConfigChanged('))
need('(m_tunnelAsks && window && (const_cast<KODI::WINDOWING::GBM::CWinSystemGbmGLESContext*>(window)->'
     'Hdr10TunnelWanted( m_tunnelOutput, &m_tunnelWork) != m_tunnelWindow || '
     '(m_tunnelWindow && !window->TunnelWindowOn())))' in changed,
     'DVBridgeConfigChanged(): configured again when the answer changes, or the window went')
uninit = flat(method(renderer, 'void CLinuxRendererGLES::UnInit()'))
need(ordered(uninit, 'if (m_dvRequested || m_tunnelWindow)', 'EndDVBridgeAfterVideo()', 'm_tunnelWindow = false;',
             'AskHdr10Tunnel(false, nullptr, {});', 'SetHDR(nullptr)'),
     'UnInit(): the tunnel ends as for the pictures of the bridge, and nothing is asked any more')
for name in ('bool CWinSystemGbmGLESContext::SetVideoOutput(', 'bool CWinSystemGbmGLESContext::EndDVBridge(',
             'bool CWinSystemGbmGLESContext::EndDVBridgeAfterVideo('):
    body = method(ctx, name)
    need(body[body.index('{') + 1:].strip().startswith('TunnelWindowLetGo();'), name.split('::')[1] + '): lets the window go first')
need('bool BridgeDraws() const { return m_outputHandover.HoldsOutput() && !m_tunnelWindow; }' in head and
     'return BridgeDraws() && !m_dvEndDeferred && !m_dvHandOver && !m_dvStartWaits;' in head,
     'the bridge draws the picture where it holds the output and there is no window; captures read the window')
for name, text in (('bool ' + C + 'BeginGuiComposite(', 'if (!BridgeDraws())'),
                   ('void ' + C + 'CompositeGui()', 'const bool dvComposite = BridgeDraws();'),
                   ('void ' + C + 'CompositeGui()', 'm_dvMenus && !m_dvFrame && BridgeDraws() && FrameCaptured()')):
    need(text in method(ctx, name), name.split('::')[1] + ': the GUI goes over the window as over the ordinary output')
present = ctx[ctx.index('void ' + C + 'PresentRender('):]
need(ordered(present, 'if (m_tunnelWindow && rendered)\n      TunnelWindowFrame();',
             'const bool attempted = m_dvFrame && m_dvBridge;', 'm_dvBridge->Pack(', 'm_dvBridge->Presented(presented);',
             'if (m_tunnelWindow)\n      glBindFramebuffer(GL_FRAMEBUFFER, KODI::RENDERING::OutputFramebuffer());'),
     'PresentRender(): a frame drawn into the window is packed, and the next one is drawn into it again')
need(ordered(method(ctx, 'void ' + C + 'ClearBack()'), 'if (m_tunnelWindow)\n    DVGpuTimerMark(true);', 'glClear('),
     'ClearBack(): the time of a frame of the window starts with its black')
guard = method(ctx, 'void ' + C + 'Hdr10TunnelGuardFrame(')
need(ordered(guard, 'if (mode && m_tunnelWindow)\n    TunnelWindowTooSlow(*mode);', 'else if (mode)', 'm_hdr10TunnelSlow.insert('),
     'Hdr10TunnelGuardFrame(): a slow window is remembered as one, and the pictures of the bridge are not')
for getter in ('int GetOutputBitDepth() const override\n  {\n    return m_tunnelWindow ? 16 :',
               'bool UseLimitedColor() override { return !m_tunnelWindow &&',
               'int GetBufferAge() override { return m_tunnelWindow ? 0 :'):
    need(getter in head, 'the window has 16 bits, full range, and nothing of the frame before')
need("m_compositeShader->SetLinkLevels(!dvComposite && !m_compositeShader->IsSdrWide() ? LinkLevels() : 0.0f, w, h);\n" in
     method(ctx, 'void ' + C + 'CompositeGui()') and
     ordered(method(ctx, 'void ' + C + 'CompositeGui()'), 'm_compositeShader->Disable();', 'm_compositeShader->SetLinkLevels(0.0f);'),
     'CompositeGui(): the GUI goes into the 8 bits of the link as the picture does, and nothing else of its shader')
need(ordered(method(ctx, 'void ' + C + 'LinkDitherDecide('), 'm_linkDither.exchange(why == LD::Why::USE) != (why == LD::Why::USE) '
             '&& m_guiCompositing', 'MarkDirty()'), 'LinkDitherDecide(): the menus on the screen are drawn again when it changes')
# the three pictures of the bridge that are copied into the window of 10 bits
need(len(re.findall(r'SetLinkLevels\((?:sdrAsHdr10 \? 0\.0f : )?LinkLevels\(\)\);\n  m_dvConvertBridge->SetConversionTarget\(', ctx)) == 3,
     'each picture that the bridge copies into the window is dithered where the link drops bits')

print(r'''
#include "windowing/gbm/HDR10Tunnel.h"
#include "windowing/gbm/HDR10TunnelWindow.h"
#include "windowing/gbm/LinkDither.h"
#include "windowing/gbm/MeasuredLatency.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace
{
int checks = 0, failures = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  failures += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
}
} // namespace

enum { LOGDEBUG, LOGINFO, LOGWARNING };
std::vector<std::string> said;
struct CLog
{
  template<class... Args>
  static void Log(int, const char* text, const Args&...)
  {
    said.push_back(text);
  }
};
struct StringUtils
{
  template<class... Args>
  static std::string Format(const char* text, const Args&...)
  {
    return text;
  }
};
bool Said(const std::string& part)
{
  return std::any_of(said.begin(), said.end(), [&](const auto& s) { return s.find(part) != std::string::npos; });
}

// ---- pictures
enum { AVCOL_TRC_BT709 = 1, AVCOL_TRC_SMPTE2084 = 16, AVCOL_TRC_ARIB_STD_B67 = 18, AVCOL_PRI_BT709 = 1, AVCOL_PRI_BT2020 = 9,
       AVCOL_SPC_BT709 = 1, AVCOL_SPC_BT2020_NCL = 9, DVP_FLAG_INTERLACED = 2 };
enum class StreamHdrType { HDR_TYPE_NONE, HDR_TYPE_HDR10, HDR_TYPE_DOLBYVISION, HDR_TYPE_HLG };
struct VideoPicture
{
  int color_transfer = AVCOL_TRC_SMPTE2084, color_primaries = AVCOL_PRI_BT2020, color_space = AVCOL_SPC_BT2020_NCL;
  StreamHdrType hdrType = StreamHdrType::HDR_TYPE_HDR10;
  unsigned int iFlags = 0, iWidth = 3840, iHeight = 2160;
  std::string stereoMode;
  bool sdrChoice = false, adapted = false;
  void SetParams(const VideoPicture& o) { *this = o; }
};
struct CHdr10Menus
{
  struct Metadata {};
};
void Hdr10PictureOf(VideoPicture& p, const CHdr10Menus::Metadata&, int width, int height)
{
  p.color_transfer = AVCOL_TRC_SMPTE2084;
  p.color_primaries = AVCOL_PRI_BT2020;
  p.color_space = AVCOL_SPC_BT2020_NCL;
  p.hdrType = StreamHdrType::HDR_TYPE_HDR10;
  p.iWidth = width;
  p.iHeight = height;
}

// ---- the display, the driver, the settings
struct drmModeModeInfo
{
  uint32_t clock = 0;
  uint16_t hdisplay = 0, htotal = 0, vdisplay = 0, vtotal = 0;
  uint32_t flags = 0;
};
constexpr drmModeModeInfo P24{297000, 3840, 5500, 2160, 2250, 0}, P60{594000, 3840, 4400, 2160, 2250, 0},
    HD24{74250, 1920, 2750, 1080, 1125, 0};
struct CDRMConnector
{
  std::string type = "HDMI-A";
  bool kms = true, tunnel = true;
  std::string GetType() const { return type; }
  std::string GetName() const { return type + "-1"; }
};
struct CDRMUtils
{
  virtual ~CDRMUtils() = default;
  drmModeModeInfo selected = P24;
  const drmModeModeInfo* GetSelectedMode() const { return &selected; }
};
struct CDRMAtomic : CDRMUtils
{
  CDRMConnector connector;
  CDRMConnector* GetConnector() { return &connector; }
};
struct CSettings
{
  static constexpr const char* SETTING_VIDEOSCREEN_HADESHDR10TUNNEL = "tunnel";
  static constexpr const char* SETTING_VIDEOSCREEN_HADESHDR10TUNNELALL = "all";
  static constexpr const char* SETTING_VIDEOSCREEN_HADESCOLORFORMAT = "format";
  static constexpr const char* SETTING_VIDEOSCREEN_HADESHDR420 = "hdr420";
  static constexpr const char* SETTING_VIDEOSCREEN_HADESMAXBPC = "maxbpc";
  static constexpr const char* SETTING_VIDEOSCREEN_HADESDVAHEADKEPT = "kept";
  std::map<std::string, int> ints{{"tunnel", 1}, {"all", 0}, {"format", 0}, {"hdr420", 0}, {"maxbpc", 0}, {"kept", 0}};
  std::string kept;
  const void* GetSetting(const std::string& name) const { return ints.count(name) ? this : nullptr; }
  int GetInt(const std::string& name) const { return ints.at(name); }
  void SetString(const std::string& name, const std::string& value)
  {
    if (name == SETTING_VIDEOSCREEN_HADESDVAHEADKEPT)
      kept = value;
  }
};
std::shared_ptr<CSettings> g_settings = std::make_shared<CSettings>();
std::shared_ptr<CSettings> SettingsNow()
{
  return g_settings;
}
bool BoolSetting(const std::shared_ptr<CSettings>& s, const char* name, bool)
{
  return s->ints.at(name) != 0;
}
namespace KODI::UTILS
{
enum class Eotf { TRADITIONAL_SDR, PQ = 2, HLG };
namespace STEREO3D
{
bool NativeOutputTakes(int mode)
{
  return mode == 0;
}
''')
print(method((root / 'xbmc/utils/Stereo3DVideo.h').read_text(encoding='utf-8'), 'constexpr bool IsStereo('))
print(r'''} // namespace STEREO3D
} // namespace KODI::UTILS

// ---- GL, the GUI, the bridge
enum { GL_FRAMEBUFFER, EGL_OPENGL_ES2_BIT, EGL_OPENGL_ES3_BIT };
unsigned int bound = 0;
void glBindFramebuffer(int, unsigned int framebuffer)
{
  bound = framebuffer;
}
namespace KODI::RENDERING
{
unsigned int output = 0;
unsigned int OutputFramebuffer()
{
  return output;
}
void SetOutputFramebuffer(unsigned int framebuffer)
{
  output = framebuffer;
}
} // namespace KODI::RENDERING
int dirty = 0;
struct Gui
{
  Gui& GetWindowManager() { return *this; }
  void MarkDirty() { ++dirty; }
};
struct CServiceBroker
{
  static Gui* GetGUI()
  {
    static Gui gui;
    return &gui;
  }
};
constexpr int64_t DVD_NOPTS_VALUE = -1;
struct Bridge
{
  bool makes = true, window = false, prepares = true;
  bool SetWindow(bool on)
  {
    window = on && makes;
    return !on || makes;
  }
  unsigned int WindowFramebuffer() const { return window ? 42 : 0; }
  bool PrepareWindow() { return window && prepares; }
};
struct Shader
{
  bool pq = true;
  bool IsPQ() const { return pq; }
};
using namespace KODI::WINDOWING::GBM;
struct COutputHandover
{
  enum class Driver { KMS_PROPERTIES, NVIDIA };
  static Driver DriverOf(const CDRMConnector& c) { return c.kms ? Driver::KMS_PROPERTIES : Driver::NVIDIA; }
  static bool SupportsHdr10Tunnel(const CDRMConnector& c) { return c.tunnel; }
  bool holds = false, tunnel = false;
  bool HoldsOutput() const { return holds; }
  bool HeldHdr10Tunnel() const { return holds && tunnel; }
};
uint64_t Hdr10TunnelModeKey(const drmModeModeInfo& mode)
{
  return uint64_t{mode.clock} << 20 ^ uint64_t{mode.hdisplay} << 8 ^ mode.htotal;
}

struct CWinSystemGbmEGLContext
{
  int windowBits = 8;
  int surfaces = 0; // how often the surface was set up
  int GetOutputBitDepth() const { return windowBits; }
  bool SetVideoOutput(const VideoPicture*)
  {
    ++surfaces;
    return true;
  }
};
struct CWinSystemGbmGLESContext : CWinSystemGbmEGLContext
{
  using Work = HDR10_TUNNEL::Work;
  using Link = HDR10_TUNNEL::Link;
  using CMeasuredLatency = KODI::WINDOWING::GBM::CMeasuredLatency;
  // what the model of the output has
  Link link = Link::RGB8;
  int asks = 0, began = 0, restored = 0, composites = 0, guards = 0, decided = 0, timed = 0, tagged = 0, disables = 0;
  int beganBits = 0;
  bool beginFails = false, keepsSurface = true, norm16 = true, notExact = false, ycbcr422 = true, hdr = true, sdrDrops = false;
  int stereo = 0, timestampBits = 36;
  KODI::UTILS::Eotf eotf = KODI::UTILS::Eotf::PQ;
  std::string why;
  unsigned int hotplugs = 0;
  bool sdrWanted = true;

  std::shared_ptr<CDRMUtils> m_DRM = std::make_shared<CDRMAtomic>();
  CDRMAtomic& drm() { return static_cast<CDRMAtomic&>(*m_DRM); }
  COutputHandover m_outputHandover;
  int m_renderableType = EGL_OPENGL_ES3_BIT, m_nWidth = 3840, m_nHeight = 2160;
  std::unique_ptr<Bridge> m_dvBridge = std::make_unique<Bridge>();
  std::unique_ptr<Shader> m_compositeShader;
  bool m_guiCompositing = false, m_compositeSdrWide = false, m_ownScanout = false;
  std::mutex m_hdr10TunnelLock;
  std::set<uint64_t> m_hdr10TunnelSlow, m_tunnelWindowSlow;
  std::atomic<bool> m_tunnelWindow{false}, m_tunnelWindowOff{false}, m_linkDither{false};
  bool m_tunnelWindowAsked = false, m_hdr10TunnelAsked = false, m_dvStartWaits = false, m_dvEndDeferred = false,
       m_dvHandOver = false, m_disabled = false;
  Work m_tunnelWindowWork;
  std::array<uint64_t, 2> m_hdr10TunnelToldKey{};
  std::array<int, 2> m_hdr10TunnelToldWhy{-1, -1};
  std::string m_dvAheadMemory;
  std::optional<int> m_tunnelPacket, m_tunnelLight;
  struct Guard
  {
    int* n;
    void Reset() { ++*n; }
  } m_hdr10TunnelGuard{&guards};
  bool m_hdr10TunnelSlowTold = true;
  struct Step
  {
    bool valid = false;
  } m_convStepDrawn, m_dvStepFrame, m_dvPrepared;
  struct Flips
  {
    bool WantsFlips() const { return false; }
    void Flipped(int, double) {}
  } m_convStep;
  unsigned int m_tunnelSerial = 9;
  int64_t m_dvFramePts = 5, m_lagFrameNs = 1;
  int m_dvGpuTimerFrame = 3;
  bool m_dvFrame = false, m_dvDrawnOver = true;
  std::optional<int> m_dvFilmFrame = 1;
  // SDR in HDR10
  struct Choice
  {
    int mode = 1;
    int why = 0;
    bool failed = false;
  } choice;
  struct CSdrAsHdr10
  {
    static constexpr int OFF = 0;
    struct Why
    {
      static constexpr int NONE = 0;
    };
  };
  using SdrAsHdr10Choice = Choice;
  std::mutex m_sdrAsHdr10Lock;
  std::vector<int> m_sdrAsHdr10Link8;
  unsigned int m_sdrAsHdr10Link8Hotplugs = 0;
  bool m_sdrAsHdr10 = false;
  float m_sdrAsHdr10Fps = 23.976f;

  bool HdrAsSdr(const VideoPicture& p) const { return p.sdrChoice; }
  bool Hdr10AdaptWanted(const VideoPicture& p) const { return p.adapted; }
  bool IsExtSupported(const char* name) const { return norm16 && std::string(name) == "GL_EXT_texture_norm16"; }
  bool OwnScanoutOn() const { return m_ownScanout; }
  bool Hdr10TunnelDisabled() const { return m_disabled; }
  bool OutputCheckNotExact(const CDRMConnector&) const { return notExact; }
  void DisplayTunnelFacts(bool, bool& has422, bool& hasHdr) const { has422 = ycbcr422, hasHdr = hdr; }
  CWinSystemGbmGLESContext& GetGfxContext() { return *this; }
  int GetStereoMode() const { return stereo; }
  bool PictureEligible(const VideoPicture*, bool) const { return false; }
  int Hdr10TunnelOrdinaryLink(const drmModeModeInfo&)
  {
    ++asks;
    return static_cast<int>(link);
  }
  std::string MeasuredName(CMeasuredLatency::Way way)
  {
    const auto& m = drm().selected;
    return CLatencyMemory::Name(0xabcdefull, m.hdisplay, m.vdisplay, m.clock, false, way);
  }
  const std::string& AheadMemory()
  {
    if (m_dvAheadMemory.empty())
      m_dvAheadMemory = g_settings->kept;
    return m_dvAheadMemory;
  }
  int GpuTimestampBits() const { return timestampBits; }
  double DVRefreshPeriodMs() const { return 41.7; }
  bool BeginDVBridge(bool tunnel, int)
  {
    ++began;
    beganBits = GetOutputBitDepth();
    if (beginFails || !tunnel)
      return false;
    m_outputHandover.holds = m_outputHandover.tunnel = true;
    return true;
  }
  void DisableHdr10Tunnel(const char* text, const std::string&)
  {
    ++disables;
    why = text;
    m_disabled = true;
  }
  std::string DVBeginRejectedCode() const { return ""; }
  void LinkDitherDecide(bool) { ++decided, m_linkDither = false; }
  bool SdrLinkDropsTo8() const { return sdrDrops; }
  KODI::UTILS::Eotf GetEotf() const { return eotf; }
  void DVGpuTimerCollect() { ++timed; }
  template<class... Args>
  void DVGpuTimerTag(Args...)
  {
    ++tagged;
  }
  bool VideoOutputKeepsSurface(const VideoPicture*) const { return keepsSurface; }
  bool SetGuiCompositing(int transfer)
  {
    ++composites;
    m_guiCompositing = true;
    m_compositeShader = std::make_unique<Shader>();
    m_compositeShader->pq = transfer == AVCOL_TRC_SMPTE2084;
    return true;
  }
  unsigned int DVMenusHotplugs() const { return hotplugs; }
  bool DVMenusSdrPicture(const VideoPicture& p) const { return sdrWanted && p.color_transfer == AVCOL_TRC_BT709; }
  int ProfileVideoOf(const VideoPicture&) const { return 0; }
  Choice SdrAsHdr10Now(int) const { return choice; }

  int GetOutputBitDepth() const { return m_tunnelWindow ? 16 : CWinSystemGbmEGLContext::GetOutputBitDepth(); }
  bool Hdr10TunnelWanted(const VideoPicture& picture, const KODI::WINDOWING::GBM::HDR10_TUNNEL::Work* window = nullptr);
  std::string TunnelWindowSlowName(const KODI::WINDOWING::GBM::HDR10_TUNNEL::Work& work);
  bool AskHdr10Tunnel(bool direct, const VideoPicture* output, const KODI::WINDOWING::GBM::HDR10_TUNNEL::Work& work);
  void TunnelWindowTooSlow(const drmModeModeInfo& mode);
  bool TunnelWindowBegin(int transfer);
  void TunnelWindowLetGo();
  void TunnelWindowFrame();
  void SdrAsHdr10KeepLink8();
  bool SdrAsHdr10Wanted(const VideoPicture& picture, float fps);
  float LinkLevels();
  bool SetVideoOutput(const VideoPicture* picture);
  bool native = false;
  void SetDVBridgeRendererNative(bool on) { native = on; }
};
''')
for sig in ('bool ' + C + 'Hdr10TunnelWanted(', 'std::string ' + C + 'TunnelWindowSlowName(', 'bool ' + C + 'AskHdr10Tunnel(',
            'void ' + C + 'TunnelWindowTooSlow(', 'bool ' + C + 'TunnelWindowBegin(', 'void ' + C + 'TunnelWindowLetGo()',
            'void ' + C + 'TunnelWindowFrame()', 'void ' + C + 'SdrAsHdr10KeepLink8()', 'bool ' + C + 'SdrAsHdr10Wanted(',
            'float ' + C + 'LinkLevels()'):
    print(method(ctx, sig))
whole = method(ctx, 'bool ' + C + 'SetVideoOutput(')
at = whole.index('  if (picture && m_hdr10TunnelAsked &&')
print('bool ' + C + 'SetVideoOutput(const VideoPicture* picture)\n{\n  TunnelWindowLetGo();\n' +
      whole[at:whole.index('\n  }\n', at) + 5] +
      '  ++restored; // (what follows gives the output back before the one of the video)\n'
      '  m_outputHandover.holds = false;\n  return CWinSystemGbmEGLContext::SetVideoOutput(picture);\n}\n')
print('''namespace KODI::WINDOWING::GBM
{
using ::CWinSystemGbmGLESContext;
}
struct CLinuxRendererGLES
{
  std::atomic<bool> m_tunnelWindow{false};
  bool m_tunnelAsks = false, m_sdrInMenus = false, m_fullRange = true, m_fullRangeOrdinary = false;
  void TunnelWindowDrop(KODI::WINDOWING::GBM::CWinSystemGbmGLESContext* window);
};
''')
print(method(renderer, 'void CLinuxRendererGLES::TunnelWindowDrop('))
print('int main()\n{')
for ok, what in notes:
    print('  Check(%s, R"~(%s)~");' % ('true' if ok else 'false', what))
print(r'''
  using Drawn = HDR10_TUNNEL::Drawn;
  using Link = HDR10_TUNNEL::Link;
  using Work = HDR10_TUNNEL::Work;
  const Work DV{Drawn::DOLBY_VISION, false, true};
  VideoPicture converted; // the output of a picture of Dolby Vision converted: HDR10, still of that stream
  converted.hdrType = StreamHdrType::HDR_TYPE_DOLBYVISION;
  const auto wants = [&](auto&& change, Work work = {Drawn::DOLBY_VISION, false, true}) {
    CWinSystemGbmGLESContext w;
    VideoPicture p = converted;
    g_settings = std::make_shared<CSettings>();
    change(w, p);
    return w.Hdr10TunnelWanted(p, &work);
  };
  // ---- when
  {
    CWinSystemGbmGLESContext w;
    Check(!w.Hdr10TunnelWanted(converted) && w.asks == 0, "a picture of Dolby Vision is not sent as it is");
    Check(w.Hdr10TunnelWanted(converted, &DV) && w.asks == 1,
          "converted to HDR10 where the link carries RGB at 8 bits: the window");
    Check(Said("it is drawn into a window of 16 bits"), "... and the log says so");
    said.clear();
    for (int i = 0; i < 5; ++i)
    {
      (void)w.Hdr10TunnelWanted(converted, &DV);
      VideoPicture hdr10;
      (void)w.Hdr10TunnelWanted(hdr10);
    }
    Check(said.size() == 1, "each way has its line, once");
  }
  Check(!wants([](auto& w, auto&) { w.link = Link::RGB_DEEP; }), "nothing where the link carries RGB at 10 bits or more");
  Check(!wants([](auto& w, auto&) { w.link = Link::YCBCR420; }), "... or 10 bits as YCbCr 4:2:0");
  Check(!wants([](auto& w, auto&) { w.link = Link::YCBCR422; }), "... or as YCbCr 4:2:2 of the driver");
  Check(!wants([](auto& w, auto&) { w.link = Link::UNKNOWN; }), "... nor where the driver does not say");
  Check(wants([](auto& w, auto&) { w.link = Link::RGB_DEEP, g_settings->ints["all"] = 1; }) &&
            wants([](auto& w, auto&) { w.link = Link::YCBCR420, g_settings->ints["all"] = 1; }),
        "both where the user asks for 12 bits in every mode");
  {
    CWinSystemGbmGLESContext w;
    w.link = Link::YCBCR420;
    Check(w.Hdr10TunnelWanted(VideoPicture()), "an HDR10 picture that goes as it is still replaces YCbCr 4:2:0");
  }
  Check(!wants([](auto&, auto&) { g_settings->ints["tunnel"] = 0; }), "the setting turns it off");
  Check(!wants([](auto&, auto&) { g_settings->ints["format"] = 2; }), "a colour format that the user chose stays");
  Check(!wants([](auto& w, auto&) { w.ycbcr422 = false; }), "a display without YCbCr 4:2:2 is not sent it");
  Check(!wants([](auto& w, auto&) { w.drm().connector.kms = w.drm().connector.tunnel = false; }), "NVIDIA has its own way");
  Check(!wants([](auto& w, auto&) { w.drm().connector.tunnel = false; }), "a kernel without the tunnel");
  Check(!wants([](auto& w, auto&) { w.drm().connector.type = "DP"; }), "DisplayPort");
  Check(!wants([](auto& w, auto&) { w.notExact = true; }), "a card whose output was seen to change the pixels");
  Check(!wants([](auto& w, auto&) { w.m_disabled = true; }), "a tunnel that failed on this display");
  Check(!wants([](auto& w, auto&) { w.norm16 = false; }) && !wants([](auto& w, auto&) { w.m_ownScanout = true; }) &&
            !wants([](auto& w, auto&) { w.m_renderableType = EGL_OPENGL_ES2_BIT; }),
        "no window without its format, with buffers of Kodi's own, or with OpenGL ES 2");
  Check(!wants([](auto& w, auto&) { w.m_nWidth = 1920, w.m_nHeight = 1080, w.drm().selected = HD24; }), "a mode of 1080 lines");
  Check(!wants([](auto& w, auto&) { w.stereo = 1; }) && !wants([](auto&, auto& p) { p.stereoMode = "left_right"; }), "3D");
  Check(wants([](auto&, auto& p) { p.stereoMode = "mono"; }, {}), "a 3D video gone back to 2D, as one in 2D from its start");
  Check(!wants([](auto&, auto& p) { p.sdrChoice = true; }), "HDR that the user sends as SDR");
  Check(wants([](auto&, auto& p) { p.color_transfer = AVCOL_TRC_ARIB_STD_B67, p.hdrType = StreamHdrType::HDR_TYPE_HLG; }, {}) &&
            wants([](auto&, auto& p) { p.iFlags = DVP_FLAG_INTERLACED, p.color_space = 10; }, {}),
        "HLG, and interlaced or another matrix, which Kodi draws");
  {
    CWinSystemGbmGLESContext w;
    VideoPicture p;
    p.adapted = true;
    const Work mapped{Drawn::MAPPED, false, true};
    said.clear();
    Check(!w.Hdr10TunnelWanted(p) && said.empty() && w.Hdr10TunnelWanted(p, &mapped),
          "HDR10 adapted to the display does not go as it is: through the window");
  }
  // ---- asked, taken, let go
  const auto fresh = [] { g_settings = std::make_shared<CSettings>(), said.clear(), bound = KODI::RENDERING::output = 0; };
  {
    fresh();
    CWinSystemGbmGLESContext w;
    Check(w.AskHdr10Tunnel(false, &converted, DV) && w.m_hdr10TunnelAsked, "asked before the output is set up");
    dirty = 0;
    Check(w.TunnelWindowBegin(16) && w.TunnelWindowBegin(16) && w.m_tunnelWindow, "taken");
    Check(w.beganBits == 8 && w.GetOutputBitDepth() == 16, "the output is begun as the 8 bits it is, and the window has 16");
    Check(bound == 42 && KODI::RENDERING::OutputFramebuffer() == 42 && dirty > 0, "everything is drawn into it");
    Check(w.guards == 2 && !w.m_hdr10TunnelSlowTold && w.decided == 2, "its time is measured from the start, and nothing is dithered");
    w.TunnelWindowFrame();
    Check(w.m_dvFrame && w.m_tunnelSerial == 0 && w.m_dvFramePts == DVD_NOPTS_VALUE && !w.m_dvDrawnOver && !w.m_dvFilmFrame &&
              w.timed == 1 && w.tagged == 1,
          "a frame drawn into it is one to pack, and nothing of the pictures of the bridge is left");
    w.TunnelWindowLetGo();
    Check(!w.m_tunnelWindow && bound == 0 && KODI::RENDERING::OutputFramebuffer() == 0 && !w.m_dvBridge->window && !w.m_dvFrame,
          "let go: the window of the output again, and its memory is given back");
    const int was = dirty;
    w.TunnelWindowLetGo();
    Check(dirty == was, "... once");
  }
  {
    fresh();
    CWinSystemGbmGLESContext w;
    Check(!w.AskHdr10Tunnel(true, &converted, DV) && w.m_hdr10TunnelAsked && !w.TunnelWindowBegin(16) && w.began == 0,
          "a picture that goes as it is asks for the tunnel, not for the window");
    Check(!w.AskHdr10Tunnel(false, nullptr, DV) && !w.m_hdr10TunnelAsked && w.asks == 0, "and nothing else asks for anything");
  }
  {
    fresh();
    CWinSystemGbmGLESContext w;
    w.beginFails = true;
    Check(w.AskHdr10Tunnel(false, &converted, DV) && !w.TunnelWindowBegin(16) && w.disables == 1 && !w.m_tunnelWindow &&
              !w.m_tunnelWindowAsked && !w.m_hdr10TunnelAsked && bound == 0,
          "an output that does not begin turns the tunnel off, as for the pictures of the bridge");
    Check(!w.AskHdr10Tunnel(false, &converted, DV), "... and it is not asked again");
  }
  {
    fresh();
    CWinSystemGbmGLESContext w;
    w.m_dvBridge->makes = false;
    Check(w.AskHdr10Tunnel(false, &converted, DV) && !w.TunnelWindowBegin(16) && w.disables == 0 && w.m_tunnelWindowOff,
          "a window that the graphics card does not make: no window again");
    Check(!w.AskHdr10Tunnel(false, &converted, DV) && w.Hdr10TunnelWanted(VideoPicture()), "... and HDR10 as it is goes on over the tunnel");
  }
  {
    fresh();
    CWinSystemGbmGLESContext w;
    w.timestampBits = 0;
    Check(!w.AskHdr10Tunnel(false, &converted, DV) && w.asks == 0, "no window where its time cannot be measured");
  }
  // ---- a graphics card that does not keep up
  {
    fresh();
    CWinSystemGbmGLESContext w;
    (void)w.AskHdr10Tunnel(false, &converted, DV);
    (void)w.TunnelWindowBegin(16);
    w.TunnelWindowTooSlow(P24);
    Check(!w.Hdr10TunnelWanted(converted, &DV), "the window that was slow is given up in this mode");
    const Work lighter{Drawn::DOLBY_VISION, false, false};
    Check(w.Hdr10TunnelWanted(converted, &lighter) && w.Hdr10TunnelWanted(VideoPicture()),
          "... and not a lighter one, nor the pictures of the bridge");
    w.drm().selected = P60;
    Check(w.Hdr10TunnelWanted(converted, &DV), "... nor another mode");
    CWinSystemGbmGLESContext next; // Kodi started again
    Check(!next.AskHdr10Tunnel(false, &converted, DV) && next.asks == 0 && next.AskHdr10Tunnel(false, &converted, lighter),
          "the next session knows it before it commits anything");
    g_settings = std::make_shared<CSettings>();
    CWinSystemGbmGLESContext other;
    Check(other.AskHdr10Tunnel(false, &converted, DV), "another driver or version tries it again");
    other.m_hdr10TunnelSlow.insert(Hdr10TunnelModeKey(P24));
    Check(!other.Hdr10TunnelWanted(converted, &DV), "no window in a mode where the pictures alone were slow");
  }
  // ---- SDR shown in HDR10
  {
    fresh();
    CWinSystemGbmGLESContext w;
    VideoPicture sdr;
    sdr.color_transfer = AVCOL_TRC_BT709, sdr.color_primaries = AVCOL_PRI_BT709, sdr.color_space = AVCOL_SPC_BT709;
    sdr.hdrType = StreamHdrType::HDR_TYPE_NONE;
    sdr.iWidth = 1920, sdr.iHeight = 1080;
    Check(w.SdrAsHdr10Wanted(sdr, 23.976f) && w.asks == 0, "an SDR video goes out in HDR10 where it was not seen to have 8 bits");
    w.m_sdrAsHdr10 = true;
    w.SdrAsHdr10KeepLink8();
    Check(w.SdrAsHdr10Wanted(sdr, 23.976f), "... and where it was, over the tunnel");
    w.ycbcr422 = false;
    Check(!w.SdrAsHdr10Wanted(sdr, 23.976f) && w.SdrAsHdr10Wanted(sdr, 50.0f), "... or in SDR, as before, where the display takes no 4:2:2");
    w.ycbcr422 = true;
    w.hotplugs = 1;
    w.m_sdrAsHdr10Link8.clear();
    const Work work{Drawn::SDR, false, false};
    w.m_tunnelWindowWork = work;
    w.TunnelWindowTooSlow(P24);
    Check(!w.SdrAsHdr10Wanted(sdr, 23.976f), "a slow window takes it back to SDR at once, not to HDR10 at 8 bits first");
    CWinSystemGbmGLESContext deep;
    deep.link = Link::YCBCR420;
    deep.m_sdrAsHdr10 = true;
    deep.m_tunnelWindowWork = work;
    deep.TunnelWindowTooSlow(P24);
    Check(deep.SdrAsHdr10Wanted(sdr, 23.976f), "... but to HDR10 where the link has 10 bits for it");
  }
  // ---- an output that goes on
  {
    fresh();
    CWinSystemGbmGLESContext w;
    (void)w.AskHdr10Tunnel(false, &converted, DV);
    (void)w.SetVideoOutput(&converted);
    Check(w.restored == 1, "the first output over the tunnel is set up as ever");
    (void)w.TunnelWindowBegin(16);
    (void)w.SetGuiCompositing(AVCOL_TRC_SMPTE2084);
    w.m_dvEndDeferred = true;
    (void)w.AskHdr10Tunnel(false, &converted, DV);
    (void)w.SetVideoOutput(&converted);
    Check(w.restored == 1 && w.surfaces == 2 && !w.m_dvEndDeferred && w.composites == 1 && !w.m_tunnelWindow,
          "configured again, or the next video: the tunnel goes on, and the TV keeps its picture");
    VideoPicture hlg;
    hlg.color_transfer = AVCOL_TRC_ARIB_STD_B67;
    (void)w.AskHdr10Tunnel(true, nullptr, {});
    (void)w.SetVideoOutput(&hlg);
    Check(w.restored == 1 && w.composites == 2 && !w.m_compositeShader->pq, "... with the GUI composed for HLG where the next one is HLG");
    w.keepsSurface = false;
    (void)w.SetVideoOutput(&hlg);
    Check(w.restored == 2, "another surface gives the output back first");
    w.keepsSurface = w.m_outputHandover.holds = true;
    (void)w.AskHdr10Tunnel(false, nullptr, {});
    (void)w.SetVideoOutput(&hlg);
    Check(w.restored == 3, "... and so does a video that does not go over the tunnel");
  }
  // ---- the renderer gives it up
  {
    fresh();
    CWinSystemGbmGLESContext w;
    CLinuxRendererGLES r;
    w.native = true;
    r.m_tunnelWindow = r.m_tunnelAsks = w.AskHdr10Tunnel(false, &converted, DV);
    r.TunnelWindowDrop(&w);
    Check(!r.m_tunnelWindow && !r.m_tunnelAsks && !w.m_tunnelWindowAsked && !w.native && !r.m_fullRange,
          "given up: not asked, the range of the output, and not again in this configuration");
  }
  // ---- the dither of what the bridge copies, where there is no tunnel
  {
    CWinSystemGbmGLESContext w;
    w.windowBits = 10;
    Check(w.LinkLevels() == 0.0f, "a link of 10 bits gets the codes of the window");
    w.m_linkDither = true;
    Check(w.LinkLevels() == 255.75f, "HDR on a link of 8 bits is dithered into them");
    w.m_tunnelWindow = true;
    Check(w.LinkLevels() == 0.0f, "... never into the window over the tunnel");
    w.m_tunnelWindow = false;
    w.eotf = KODI::UTILS::Eotf::TRADITIONAL_SDR;
    Check(w.LinkLevels() == 0.0f, "HDR mapped to SDR goes by the link of SDR");
    w.sdrDrops = true;
    Check(w.LinkLevels() == 255.75f, "... which drops them too");
    w.windowBits = 8;
    Check(w.LinkLevels() == 0.0f, "a window of 8 bits is dithered by the copy itself");
  }
  std::printf("TUNNEL WINDOW %s (%d checks, %d failed)\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
''')
