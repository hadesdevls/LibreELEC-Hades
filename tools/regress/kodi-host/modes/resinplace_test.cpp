/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// resinplace_test: a change to another resolution whose output is the one on the screen (the mode of the menus,
// RES_DESKTOP, and its own entry in the list, which the window of video calibration steps to; a video that told of
// such a change, as a caller might) keeps the output as it is, and every change that is one sets the mode as before
// (RESOLUTION_IN_PLACE::InPlace(),
// CWinSystemGbm::SetResolutionInPlace(), CGraphicContext::SetVideoResolutionInternal()).
// (1) the rule: in place with every fact for it, and not with any one against it; (2) the changes of a session,
// with the facts as SetResolutionInPlace() gathers them, from real modes and the real LinkDepth.h and
// CCommittedMode: how many times the display is lost (each change that is not in place tells a loss); (3) the
// source of the tree (KODI_TREE): the facts are gathered so, and the only way in place is the gate of
// SetVideoResolutionInternal(), for changes that are not forced.
// -DOLD_RULE: the rule before (every change of resolution set the mode again): (2) must fail.

#include "windowing/gbm/LinkDepth.h"
#include "windowing/gbm/ResolutionInPlace.h"
#include "windowing/gbm/drm/DRMCommittedMode.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using namespace KODI::WINDOWING::GBM;
namespace RIP = KODI::WINDOWING::GBM::RESOLUTION_IN_PLACE;

namespace
{
int g_fail = 0;
int g_checks = 0;

void Check(bool ok, const std::string& what)
{
  g_checks++;
  if (!ok)
    g_fail++;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

bool RuleUnderTest(const RIP::Facts& f)
{
#ifdef OLD_RULE
  return false && f.atomic;
#else
  return RIP::InPlace(f);
#endif
}

// ---------------------------------------------------------------------------------------- (1) the rule
RIP::Facts AllFor()
{
  RIP::Facts f;
  f.atomic = f.sameWindow = f.modeOfRes = f.sameTiming = f.selectedCommitted = true;
  return f;
}

void TheRule()
{
  Check(RIP::InPlace(AllFor()), "rule: in place with every fact for it");
  struct Flip
  {
    const char* name;
    void (*apply)(RIP::Facts&);
  };
  const Flip flips[] = {
      {"legacy modesetting, or the output off", [](RIP::Facts& f) { f.atomic = false; }},
      {"another window", [](RIP::Facts& f) { f.sameWindow = false; }},
      {"no mode of the connector", [](RIP::Facts& f) { f.modeOfRes = false; }},
      {"another timing", [](RIP::Facts& f) { f.sameTiming = false; }},
      {"a modeset pending, or the mode on the output not known",
       [](RIP::Facts& f) { f.selectedCommitted = false; }},
      {"3D", [](RIP::Facts& f) { f.stereo = true; }},
      {"native Dolby Vision has the output or waits", [](RIP::Facts& f) { f.nativeDV = true; }},
      {"a video opens in native Dolby Vision", [](RIP::Facts& f) { f.nativeDVOpens = true; }},
      {"what the link carries changes", [](RIP::Facts& f) { f.linkChanges = true; }},
      {"the first commit on the output", [](RIP::Facts& f) { f.firstCommit = true; }},
      {"a change of mode held or announced", [](RIP::Facts& f) { f.held = true; }},
      {"a loss told already", [](RIP::Facts& f) { f.lostSent = true; }},
      {"the end of a loss not told yet", [](RIP::Facts& f) { f.resetPending = true; }},
      {"the output off after stalled flips", [](RIP::Facts& f) { f.outputOff = true; }},
  };
  for (const auto& flip : flips)
  {
    RIP::Facts f = AllFor();
    flip.apply(f);
    Check(!RIP::InPlace(f), std::string("rule: not in place with ") + flip.name);
  }
}

// ---------------------------------------------------------------------------------------- (2) a session
struct Mode
{
  uint32_t clock;
  uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
  uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
  uint32_t vrefresh, flags, type;
};
constexpr uint32_t INTERLACE = 1 << 4;
constexpr uint32_t LAYOUT_TAB = 7u << 14; // DRM_MODE_FLAG_3D_TOP_AND_BOTTOM

// CEA-861 timings, as a connector lists them
constexpr Mode P1080_60{148500, 1920, 2008, 2052, 2200, 0, 1080, 1084, 1089, 1125, 0, 60, 0x5, 0};
constexpr Mode P1080_5994{148352, 1920, 2008, 2052, 2200, 0, 1080, 1084, 1089, 1125, 0, 60, 0x5, 0};
constexpr Mode P1080_50{148500, 1920, 2448, 2492, 2640, 0, 1080, 1084, 1089, 1125, 0, 50, 0x5, 0};
constexpr Mode P1080_24{74250, 1920, 2558, 2602, 2750, 0, 1080, 1084, 1089, 1125, 0, 24, 0x5, 0};
constexpr Mode I1080_60{74250, 1920, 2008, 2052, 2200, 0, 1080, 1084, 1094, 1125, 0, 60, 0x5 | INTERLACE, 0};
constexpr Mode P2160_60{594000, 3840, 4016, 4104, 4400, 0, 2160, 2168, 2178, 2250, 0, 60, 0x5, 0};
constexpr Mode TAB1080_60{148500, 1920, 2008, 2052, 2200, 0, 1080, 1084, 1089, 1125, 0, 60, 0x5 | LAYOUT_TAB, 0};

enum class Opened
{
  NONE, //!< no video told of the change (the menus, or someone else)
  ORDINARY,
  HDR,
  NATIVE_DV,
};

// What the window system and the GLES context know, as SetResolutionInPlace() reads it
struct World
{
  bool atomic = true, active = true;
  int winW = 1920, winH = 1080;
  Mode selected = P1080_60;
  KODI::WINDOWING::GBM::CCommittedMode<Mode> committed;
  bool needModeset = false;
  int drawn = 0, next = 0; //!< the way the eyes are drawn (0: OFF)
  bool infoFrame = false, layoutShown = false;
  bool nativeInUse = false, dvEndDeferred = false;
  LinkContent current = LinkContent::SDR; //!< CurrentLinkContent()
  bool hdrSettingOn = true, hdrDisplay = true;
  bool linkNew = false, held = false, lostSent = false, resetPending = false, flipOff = false;
  bool depthManaged = true; //!< QueueLinkDepth() acts on the output (managed, put back, or the user's depth)
  int losses = 0;
};

struct Ask
{
  Mode mode;
  int w = 1920, h = 1080;
  bool layoutFlags = false; //!< res.dwFlags has a 3D mode
  Opened opened = Opened::NONE;
  bool deep = false; //!< the stream has more than 8 bits
  bool forced = false, sameIndex = false;
};

// The GLES context's LinkContentOfMode(): the video told of, else what the output carries now
LinkContent ContentOfMode(const World& w, const Ask& a)
{
  if (a.opened == Opened::NONE)
    return w.current;
  const bool hdr = a.opened == Opened::HDR && w.hdrSettingOn && w.hdrDisplay;
  return LinkContentOfVideo(a.opened == Opened::NATIVE_DV, hdr, a.deep);
}

// The facts, as ResolutionInPlaceFacts() and AddResolutionInPlaceFacts() gather them
RIP::Facts Gather(const World& w, const Ask& a)
{
  using CM = KODI::WINDOWING::GBM::CCommittedMode<Mode>;
  RIP::Facts f;
  f.atomic = w.atomic && w.active;
  f.sameWindow = a.w == w.winW && a.h == w.winH;
  f.modeOfRes = true;
  f.sameTiming = CM::SameTiming(a.mode, w.selected);
  f.selectedCommitted = w.atomic && w.committed.Is(&w.selected, w.needModeset);
  f.stereo = a.layoutFlags || (a.mode.flags & LAYOUT_TAB) || (w.selected.flags & LAYOUT_TAB) ||
             w.drawn != 0 || w.next != 0 || w.infoFrame || w.layoutShown;
  f.nativeDV = w.nativeInUse || w.dvEndDeferred;
  f.linkChanges = ContentOfMode(w, a) != w.current;
  f.firstCommit = w.linkNew && w.depthManaged;
  f.held = w.held;
  f.lostSent = w.lostSent;
  f.resetPending = w.resetPending;
  f.outputOff = w.flipOff;
  f.nativeDVOpens = a.opened == Opened::NATIVE_DV;
  return f;
}

// SetVideoResolutionInternal(): returns whether the display was lost for the change
bool Change(World& w, const Ask& a)
{
  if (!a.forced && !a.sameIndex && RuleUnderTest(Gather(w, a)))
  {
    w.selected = a.mode; // (SetMode(): the same timing)
    return false;
  }
  // SetFullScreen(): told, selected, committed
  w.losses++;
  w.selected = a.mode;
  w.committed.Accepted(true, &w.selected);
  w.needModeset = false;
  w.winW = a.w;
  w.winH = a.h;
  return true;
}

World Started(const Mode& menus, int w = 1920, int h = 1080)
{
  World s;
  s.selected = menus;
  s.winW = w;
  s.winH = h;
  s.committed.Accepted(true, &s.selected);
  return s;
}

void Expect(World& w, const Ask& a, bool lost, const std::string& what)
{
  const bool got = Change(w, a);
  Check(got == lost, what + (lost ? ": the mode is set (a loss)" : ": in place (no loss)"));
}

void Session()
{
  // menus at 1080p60 (RES_DESKTOP); the entry of the list with the same mode is set (video calibration's
  // "nextresolution"), RES_DESKTOP again (calibration closed), and the entry for an 8-bit video that told of it
  {
    World w = Started(P1080_60);
    Expect(w, {P1080_60}, false, "the entry of the list of the mode of the menus (calibration's next)");
    Expect(w, {P1080_60}, false, "... and back to the menus (RES_DESKTOP) as calibration closes");
    Expect(w, {P1080_60, 1920, 1080, false, Opened::ORDINARY, false}, false,
           "the entry for an 8-bit video that told of the change");
    Check(w.losses == 0, "three changes between RES_DESKTOP and its own entry: 0 losses of the display (" +
                             std::to_string(w.losses) + ")");
  }
  // what is a change, and stays one
  {
    World w = Started(P1080_60);
    Expect(w, {P1080_24, 1920, 1080, false, Opened::ORDINARY}, true, "24 fps: 1080p60 to 1080p24 (cadence)");
    Expect(w, {P1080_60}, true, "... back to the menus at 1080p60");
    Expect(w, {P1080_5994, 1920, 1080, false, Opened::ORDINARY}, true,
           "29.97 fps: 1080p60 to 1080p59.94 (another clock)");
    Expect(w, {P1080_60}, true, "... back");
    Expect(w, {P1080_50, 1920, 1080, false, Opened::ORDINARY}, true, "25 fps: 1080p60 to 1080p50");
    Expect(w, {P1080_60}, true, "... back");
    Expect(w, {I1080_60, 1920, 1080, false, Opened::ORDINARY}, true, "1080i60, the same rate interlaced");
    Expect(w, {P1080_60}, true, "... back");
    Check(w.losses == 8, "four videos at other modes: 8 losses, as before (" + std::to_string(w.losses) + ")");
  }
  {
    World w = Started(P1080_60);
    Expect(w, {P2160_60, 3840, 2160, false, Opened::ORDINARY}, true, "2160p60 from 1080p60 (another window)");
  }
  {
    World w = Started(P2160_60, 3840, 2160);
    Expect(w, {P2160_60, 1920, 1080, false, Opened::ORDINARY}, true,
           "the same mode with another GUI size (window)");
  }
  // HDR, depth, Dolby Vision at the same mode
  {
    World w = Started(P2160_60, 3840, 2160);
    Expect(w, {P2160_60, 3840, 2160, false, Opened::HDR, true}, true,
           "HDR10 at the mode of the menus (its signalling and depth: LinkContent HDR)");
    w.current = LinkContent::HDR;
    Expect(w, {P2160_60, 3840, 2160}, false,
           "... back to the menus while its HDR is still on the output (nothing of the output changes)");
  }
  {
    World w = Started(P2160_60, 3840, 2160);
    w.hdrSettingOn = false;
    Expect(w, {P2160_60, 3840, 2160, false, Opened::HDR, false}, false,
           "an 8-bit HDR stream with Kodi's HDR output off (goes out as SDR)");
  }
  {
    World w = Started(P2160_60, 3840, 2160);
    Expect(w, {P2160_60, 3840, 2160, false, Opened::ORDINARY, true}, true,
           "a 10-bit SDR video (SDR_DEEP: the depth of the link)");
  }
  {
    World w = Started(P2160_60, 3840, 2160);
    Expect(w, {P2160_60, 3840, 2160, false, Opened::NATIVE_DV, true}, true,
           "a video in native Dolby Vision at the mode of the menus (its start signal)");
    w.nativeInUse = true;
    Expect(w, {P2160_60, 3840, 2160}, true, "... back to the menus while native output has it");
    w.nativeInUse = false;
    w.dvEndDeferred = true;
    Expect(w, {P2160_60, 3840, 2160}, true, "... back to the menus while its end waits for a change of mode");
  }
  // 3D
  {
    World w = Started(P1080_60);
    Expect(w, {TAB1080_60, 1920, 1080, true, Opened::ORDINARY}, true, "a 3D mode of the same timing");
  }
  {
    World w = Started(P1080_60);
    w.next = 3;
    Expect(w, {P1080_60, 1920, 1080, false, Opened::ORDINARY}, true,
           "the eyes about to be drawn side by side (the 3D change sets the resolution itself)");
    w.next = 0;
    w.drawn = 3;
    Expect(w, {P1080_60}, true, "back to the menus with the eyes drawn split");
    w.drawn = 0;
    w.infoFrame = true;
    Expect(w, {P1080_60, 1920, 1080, false, Opened::ORDINARY}, true, "the driver has a vendor InfoFrame");
  }
  // what waits
  {
    World w = Started(P1080_60);
    w.needModeset = true;
    Expect(w, {P1080_60, 1920, 1080, false, Opened::ORDINARY}, true, "a modeset pending");
  }
  {
    World w;
    w.selected = P1080_60; // (no commit known)
    Expect(w, {P1080_60, 1920, 1080, false, Opened::ORDINARY}, true, "the mode on the output not known");
  }
  {
    World w = Started(P1080_60);
    w.atomic = false;
    Expect(w, {P1080_60}, true, "legacy modesetting");
  }
  {
    World w = Started(P1080_60);
    w.active = false;
    Expect(w, {P1080_60}, true, "the output off");
  }
  for (int i = 0; i < 5; i++)
  {
    World w = Started(P1080_60);
    const char* what[] = {"the first commit on the output", "a change of mode held",
                          "a loss told already", "the end of a loss not told yet",
                          "the output off after stalled flips"};
    bool* fact[] = {&w.linkNew, &w.held, &w.lostSent, &w.resetPending, &w.flipOff};
    *fact[i] = true;
    Expect(w, {P1080_60, 1920, 1080, false, Opened::ORDINARY}, true, what[i]);
  }
  {
    // (virtio-gpu, nouveau: QueueLinkDepth() never takes the first commit, m_linkNewOutput stays; found in QEMU)
    World w = Started(P1080_60);
    w.linkNew = true;
    w.depthManaged = false;
    Expect(w, {P1080_60}, false, "an output whose depth Kodi does not manage (its first commit has nothing to do)");
  }
  {
    World w = Started(P1080_60);
    Ask forced{P1080_60};
    forced.forced = true;
    Expect(w, forced, true, "a forced change of the same resolution (asked to set the mode again)");
  }
}

// ---------------------------------------------------------------------------------------- (3) the source
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

// The body of a function: from its first line to the first line that is "}" alone
std::string Body(const std::string& src, const std::string& first)
{
  const auto at = src.find(first);
  if (at == std::string::npos)
    return {};
  const auto end = src.find("\n}\n", at);
  return src.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

void Has(const std::string& text, const std::string& what, const std::string& where)
{
  Check(text.find(what) != std::string::npos, where + " has: " + what);
}

void Lacks(const std::string& text, const std::string& what, const std::string& where)
{
  Check(!text.empty() && text.find(what) == std::string::npos, where + " has no: " + what);
}

void TheSource()
{
  const std::string gc = Read("xbmc/windowing/GraphicContext.cpp");
  const std::string svr = Body(gc, "void CGraphicContext::SetVideoResolutionInternal(");
  Has(svr,
      "if (!forceUpdate && res != lastRes && IsValidResolution(lastRes) && lastRes >= RES_DESKTOP &&\n"
      "      res >= RES_DESKTOP && CServiceBroker::GetWinSystem()->SetResolutionInPlace(info_org))\n"
      "  {\n    ResolutionSwitched(info_org);\n    return;\n  }",
      "SetVideoResolutionInternal()");
  const auto gate = svr.find("SetResolutionInPlace(info_org)");
  Check(gate != std::string::npos && gate > svr.find("GetStereoOutputInfo(res, info_org);") &&
            gate < svr.find("->SetFullScreen("),
        "the gate comes after the 3D output of res is known, and before SetFullScreen()");
  Check(svr.find("->SetResolutionInPlace(") == svr.rfind("->SetResolutionInPlace("),
        "SetVideoResolutionInternal() keeps the output in one place only");
  Has(svr, "  if (switched)\n  {\n    ResolutionSwitched(info_org);\n  }", "SetVideoResolutionInternal()");
  const std::string sw = Body(gc, "void CGraphicContext::ResolutionSwitched(");
  for (const char* s : {"m_scissors.SetRect(0, 0, (float)m_iScreenWidth, (float)m_iScreenHeight);",
                        "SetStereoView(RenderStereoView::OFF);",
                        "SetMouseResolution(info.iWidth, info.iHeight, 1, 1);",
                        "GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_WINDOW_RESIZE"})
    Has(sw, s, "ResolutionSwitched()");

  const std::string gbm = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  const std::string sip = Body(gbm, "bool CWinSystemGbm::SetResolutionInPlace(");
  for (const char* s : {"RESOLUTION_IN_PLACE::Facts facts = ResolutionInPlaceFacts(res);",
                        "AddResolutionInPlaceFacts(res, facts);",
                        "if (!RESOLUTION_IN_PLACE::InPlace(facts))\n    return false;",
                        "if (!m_DRM->SetMode(res))\n    return false;"})
    Has(sip, s, "CWinSystemGbm::SetResolutionInPlace()");
  for (const char* s : {"OnLostDevice", "SetVideoMode", "FlipPage", "m_dispResetTimer", "QueueLinkDepth",
                        "AllowModeset", "SetActive"})
    Lacks(sip, s, "CWinSystemGbm::SetResolutionInPlace()");
  const std::string facts = Body(gbm, "RESOLUTION_IN_PLACE::Facts CWinSystemGbm::ResolutionInPlaceFacts(");
  for (const char* s :
       {"facts.atomic = drm && drm->IsActive();",
        "facts.sameWindow = res.iWidth == m_nWidth && res.iHeight == m_nHeight;",
        "facts.modeOfRes = mode != nullptr;",
        "mode && selected && CCommittedMode<drmModeModeInfo>::SameTiming(*mode, *selected);",
        "facts.selectedCommitted = drm && drm->IsSelectedModeCommitted();",
        "(res.dwFlags & (D3DPRESENTFLAG_MODE3DSBS | D3DPRESENTFLAG_MODE3DTB)) != 0",
        "(mode && STEREO::LayoutOf(mode->flags) != STEREO::Layout::NONE)",
        "(selected && STEREO::LayoutOf(selected->flags) != STEREO::Layout::NONE)",
        "gfx.GetStereoMode() != RenderStereoMode::OFF", "gfx.GetNextStereoMode() != RenderStereoMode::OFF",
        "StereoInfoFrameActsWith(res)", "m_stereoInfoFramePending.IsValid()", "m_stereoInfoFrameQueued",
        "m_stereoLayout != STEREO::Layout::NONE", "m_stereoRefusedFramePacking", "m_stereoRefusedHalfModes",
        "m_stereoRefusedInfoFrame", "facts.nativeDV = NativeDVOutputInUse();",
        "facts.linkChanges = LinkContentOfMode(res) != CurrentLinkContent();",
        "facts.firstCommit =",
        "m_linkNewOutput && (m_linkDepth.managed || m_linkDepth.defaultsToMaximum || m_maxBitsChoice);",
        "m_modeHold.Holding() != CModeChangeHold::Kind::NONE",
        "m_modeHeldFrom", "m_modeAnnounce.Pending() != CHeldModeAnnouncement::Step::NONE",
        "facts.lostSent = m_displayLostSent;", "facts.resetPending = m_dispReset;"})
    Has(facts, s, "ResolutionInPlaceFacts()");
  // (SetFullScreen() as it was: it tells the loss, selects, commits)
  const std::string sfs = Body(gbm, "bool CWinSystemGbm::SetFullScreen(");
  for (const char* s : {"if (!std::exchange(m_displayLostSent, false))\n    OnLostDevice();",
                        "auto result = m_DRM->SetVideoMode(res, bo);", "m_dispResetTimer.Set(delay);"})
    Has(sfs, s, "CWinSystemGbm::SetFullScreen()");

  const std::string gles = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const std::string gsip = Body(gles, "bool CWinSystemGbmGLESContext::SetResolutionInPlace(");
  for (const char* s : {"if (!CWinSystemGbm::SetResolutionInPlace(res))\n    return false;", "EndDVConversion();",
                        "CRenderSystemGLES::ResetRenderSystem(res.iWidth, res.iHeight);"})
    Has(gsip, s, "CWinSystemGbmGLESContext::SetResolutionInPlace()");
  const std::string gadd = Body(gles, "void CWinSystemGbmGLESContext::AddResolutionInPlaceFacts(");
  for (const char* s : {"facts.outputOff = facts.outputOff || m_flipOutputOff;",
                        "facts.nativeDV = facts.nativeDV || m_dvEndDeferred || m_dvMovePending || m_dvHandOver ||",
                        "m_dvStartWaits || m_dvMenus || m_outputHandover.HoldsOutput();",
                        "OutputToldFor(res) == static_cast<int>(DVBRIDGE::OpenedOutput::NATIVE_DV);"})
    Has(gadd, s, "AddResolutionInPlaceFacts()");
  // (the GLES SetFullScreen() as it was: what native Dolby Vision and the holds do with a change of mode)
  const std::string gsfs = Body(gles, "bool CWinSystemGbmGLESContext::SetFullScreen(");
  for (const char* s : {"const bool heldEnd = EndModeHoldForModeChange();", "DVModeMoves(res)",
                        "DVStartSignal(res)", "HoldsModeForVideo(res) && HoldModeChange(res)"})
    Has(gsfs, s, "CWinSystemGbmGLESContext::SetFullScreen()");
  Lacks(gsfs, "SetResolutionInPlace", "CWinSystemGbmGLESContext::SetFullScreen()");
}
} // namespace

int main()
{
  TheRule();
  Session();
  TheSource();
  std::printf("%d checks\n", g_checks);
  std::printf(g_fail ? "FAILED %d\n" : "RES-IN-PLACE PASSED\n", g_fail);
  return g_fail ? 1 : 0;
}
