// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// stereoinplace_test.cpp (1.3, the second change to the same mode): a change of the way the eyes are drawn
// (CGraphicContext::Flip()) that leaves the output as it is goes in place, with no loss of the display and no commit
// of the mode, and every other one sets the resolution as before:
//  1. the rule of the tree (STEREO::InPlace()): in place with every fact for it, and not with any one against it;
//  2. the facts as CWinSystemGbm::SetStereoModeInPlace() gathers them, on the modes of displays, with the output that
//     the tree's rules give for the new way of drawing (STEREO::Choose(), WholeEyesMode(), OwnSizeMode(),
//     STEREO_OUTPUT::WholeEyesFrame()): in place for the two halves of a TV without 3D modes (the start, a change
//     and the end of a 3D video), interlaced at the display's own size already and side by side in a frame twice as
//     wide; never for frame packing, the half modes of i915/xe and amdgpu, the InfoFrame of nvidia-drm, the way back
//     from any of them, another mode for interlaced or each eye whole, native Dolby Vision, a change that waits or a
//     modeset that is pending; and the changes of the display that each sequence makes (losses and commits);
//  3. in the source of the tree, that it is used so (Flip(), SetVideoResolutionInternal(), each fact from its
//     member, the GLES context with native Dolby Vision, PrepareStereoInfoFrame() with the same InfoFrame rule).
// Built with -DOLD_RULE, the rule before (every change of the way of drawing sets the mode again), which must fail.
// Prints a FAIL line for each failed check, then "STEREO-IN-PLACE PASSED|FAILED (<n> failed)".
#include "guilib/StereoOutputChoice.h"
#include "windowing/gbm/drm/DRMStereo.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
int failures = 0;
int checks = 0;
void check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
int Count(const std::string& text, const std::string& what)
{
  int n = 0;
  for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1))
    ++n;
  return n;
}
// the body of a function of the source, from its signature to the first line that is "}"
std::string Body(const std::string& text, const std::string& signature)
{
  const size_t at = text.find(signature);
  if (at == std::string::npos)
    return {};
  const size_t end = text.find("\n}\n", at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

using M = RenderStereoMode;
namespace SO = KODI::GUILIB::STEREO_OUTPUT;
namespace ST = KODI::WINDOWING::GBM::STEREO;

// The rule under test: the tree's, or the one before with -DOLD_RULE
bool InPlaceRule(const ST::InPlaceFacts& f)
{
#ifdef OLD_RULE
  (void)f;
  return false;
#else
  return ST::InPlace(f);
#endif
}

ST::Mode Mode(int w, int h, int htotal, int vtotal, double hz, uint32_t flags = 0)
{
  ST::Mode m;
  m.hdisplay = static_cast<uint16_t>(w);
  m.vdisplay = static_cast<uint16_t>(h);
  m.htotal = static_cast<uint16_t>(htotal);
  m.vtotal = static_cast<uint16_t>(vtotal);
  m.hsyncStart = static_cast<uint16_t>(w + 8);
  m.hsyncEnd = static_cast<uint16_t>(w + 16);
  m.vsyncStart = static_cast<uint16_t>(h + 4);
  m.vsyncEnd = static_cast<uint16_t>(h + 8);
  m.clock = static_cast<uint32_t>(std::lround(hz * htotal * vtotal / 1000.0));
  m.flags = flags;
  return m;
}

// A display and what Kodi knows of its output, before the change of the way of drawing
struct Output
{
  std::vector<ST::Mode> modes;
  std::vector<ST::Offer> offers;
  int preferred{-1}; //!< the display's own size (CDRMUtils::GetPreferredModeIndex())
  int onOutput{0}; //!< the selected mode, committed
  int window{0}; //!< the mode whose size the window has
  ST::Layout layoutShown{ST::Layout::NONE}; //!< m_stereoLayout
  bool infoFrameHeld{false};
  bool wholeEyesAsked{false};
  bool atomic{true};
  bool modesetPending{false};
  bool lostSent{false};
  bool held{false};
  bool nativeDV{false};
};

// What CWinSystemGbm::GetStereoOutputMode() gives for res (the mode of Kodi's resolution, base) drawn this way, by
// the tree's rules, and whether the display is told of a half layout by the vendor InfoFrame in that mode
// (InfoFrameLayoutFor())
int OutputFor(const Output& o, int base, M drawn, bool& infoFrame)
{
  infoFrame = false;
  ST::Allowed allowed;
  const ST::Mode& entry = o.modes[static_cast<size_t>(base)];
  if (drawn == M::INTERLACED)
  {
    const int own = o.preferred >= 0 ? ST::OwnSizeMode(o.offers, base, o.preferred, allowed) : -1;
    return own >= 0 ? own : base;
  }
  if (drawn != M::SPLIT_HORIZONTAL && drawn != M::SPLIT_VERTICAL)
    return base;
  if (drawn == M::SPLIT_VERTICAL && SO::WholeEyesFrame(entry.hdisplay, entry.vdisplay))
    return base;
  if (drawn == M::SPLIT_VERTICAL && o.wholeEyesAsked)
  {
    const int whole = ST::WholeEyesMode(o.offers, base, allowed);
    if (whole >= 0)
      return whole;
  }
  const ST::Choice choice = ST::Choose(o.offers, base,
                                       drawn == M::SPLIT_HORIZONTAL ? ST::Arrangement::TOP_AND_BOTTOM
                                                                    : ST::Arrangement::SIDE_BY_SIDE,
                                       allowed);
  if (choice.layout == ST::Layout::NONE)
    return base;
  if (choice.infoFrame && choice.mode == base)
  {
    infoFrame = true;
    return base;
  }
  return choice.mode;
}

// The facts as SetStereoModeInPlace() gathers them, for the mode of Kodi's resolution base drawn the new way
ST::InPlaceFacts Facts(const Output& o, int base, M drawn)
{
  bool infoFrame = false;
  const int out = OutputFor(o, base, drawn, infoFrame);
  const ST::Mode& mode = o.modes[static_cast<size_t>(out)];
  const ST::Mode& selected = o.modes[static_cast<size_t>(o.onOutput)];
  const ST::Mode& window = o.modes[static_cast<size_t>(o.window)];
  ST::InPlaceFacts f;
  f.atomic = o.atomic;
  // (the window of a frame-packed mode is its whole frame: another size than any 2D mode)
  f.sameWindow = ST::LayoutOf(mode.flags) == ST::LayoutOf(window.flags) && mode.hdisplay == window.hdisplay &&
                 mode.vdisplay == window.vdisplay;
  f.modeOfRes = true;
  f.sameMode = mode == selected;
  f.selectedCommitted = !o.modesetPending;
  f.layoutMode = ST::LayoutOf(selected.flags) != ST::Layout::NONE || ST::LayoutOf(mode.flags) != ST::Layout::NONE;
  f.layoutShown = o.layoutShown != ST::Layout::NONE;
  f.infoFrameHeld = o.infoFrameHeld;
  f.infoFrameWanted = infoFrame && !f.layoutMode;
  f.lostSent = o.lostSent;
  f.held = o.held;
  f.outputBusy = o.nativeDV;
  return f;
}

// A change of the way of drawing: 0 where it goes in place, else 1 (a loss of the display and a commit of the mode)
int Changes(const Output& o, int base, M drawn)
{
  return InPlaceRule(Facts(o, base, drawn)) ? 0 : 1;
}
} // namespace

int main()
{
  // --- 1. The rule ------------------------------------------------------------------------------------------------
  ST::InPlaceFacts all;
  all.atomic = all.sameWindow = all.modeOfRes = all.sameMode = all.selectedCommitted = true;
  check(InPlaceRule(all), "every fact for it: in place");
  const auto against = [&all](const char* name, auto set)
  {
    ST::InPlaceFacts f = all;
    set(f);
    check(!InPlaceRule(f), std::string("in place although ") + name);
#ifndef OLD_RULE
    check(!ST::InPlace(f), std::string("(the tree's rule) ") + name);
#endif
  };
  against("not atomic modesetting", [](ST::InPlaceFacts& f) { f.atomic = false; });
  against("another window", [](ST::InPlaceFacts& f) { f.sameWindow = false; });
  against("no mode of the connector", [](ST::InPlaceFacts& f) { f.modeOfRes = false; });
  against("another mode", [](ST::InPlaceFacts& f) { f.sameMode = false; });
  against("the selected mode not committed", [](ST::InPlaceFacts& f) { f.selectedCommitted = false; });
  against("a mode of a 3D layout", [](ST::InPlaceFacts& f) { f.layoutMode = true; });
  against("the output in a 3D layout", [](ST::InPlaceFacts& f) { f.layoutShown = true; });
  against("an InfoFrame held", [](ST::InPlaceFacts& f) { f.infoFrameHeld = true; });
  against("an InfoFrame wanted", [](ST::InPlaceFacts& f) { f.infoFrameWanted = true; });
  against("the loss told already", [](ST::InPlaceFacts& f) { f.lostSent = true; });
  against("a change of mode held", [](ST::InPlaceFacts& f) { f.held = true; });
  against("native Dolby Vision output", [](ST::InPlaceFacts& f) { f.outputBusy = true; });

  // --- 2. Displays ------------------------------------------------------------------------------------------------
  using L = ST::Layout;
  // A TV without 3D modes (the LG C5): 2160p and 1080p at 23.976, 24 and 60 Hz
  Output tv;
  tv.modes = {Mode(3840, 2160, 5500, 2250, 24), Mode(3840, 2160, 4400, 2250, 60), Mode(1920, 1080, 2750, 1125, 24),
              Mode(1920, 1080, 2200, 1125, 60), Mode(3840, 2160, 5500, 2250, 23.976)};
  tv.offers = ST::Offers(tv.modes);
  tv.preferred = 1;
  tv.onOutput = tv.window = 0;
  check(Changes(tv, 0, M::SPLIT_VERTICAL) == 0, "TV without 3D: the start of a side-by-side video, in place");
  check(Changes(tv, 0, M::SPLIT_HORIZONTAL) == 0, "TV without 3D: the start of an over/under video, in place");
  check(Changes(tv, 0, M::OFF) == 0, "TV without 3D: the end of a 3D video (back to 2D), in place");
  check(Changes(tv, 4, M::SPLIT_VERTICAL) == 1, "TV without 3D: another mode (23.976 Hz) is set");
  {
    Output at = tv;
    at.onOutput = at.window = 4;
    check(Changes(at, 4, M::SPLIT_VERTICAL) == 0, "TV without 3D at 23.976 Hz: in place");
  }
  // the whole video: the start, a change of the layout by the user, the end
  {
    int changes = 0;
    for (const M drawn : {M::SPLIT_VERTICAL, M::SPLIT_HORIZONTAL, M::OFF})
      changes += Changes(tv, 0, drawn);
    check(changes == 0, "TV without 3D: a 3D video changes the display " + std::to_string(changes) +
                            " times for its way of drawing (0: the mode it plays in is set once, by the player)");
  }
  // interlaced at 2160p on a passive TV whose own size is 2160p: in place; from 1080p it goes to 2160p
  {
    Output passive = tv;
    passive.preferred = 0;
    check(Changes(passive, 0, M::INTERLACED) == 0, "passive TV at its own size: interlaced in place");
    passive.onOutput = passive.window = 2;
    check(Changes(passive, 2, M::INTERLACED) == 1, "passive TV at 1080p24: interlaced goes to 2160p24, a change");
  }
  // a 3D TV with frame packing at 1080p24 and the half modes at 1080p60 (i915/xe, amdgpu)
  Output fp;
  fp.modes = {Mode(1920, 1080, 2750, 1125, 24), Mode(1920, 1080, 2750, 1125, 24, ST::FLAG_3D_FRAME_PACKING),
              Mode(1920, 1080, 2200, 1125, 60), Mode(1920, 1080, 2200, 1125, 60, ST::FLAG_3D_SIDE_BY_SIDE_HALF),
              Mode(1920, 1080, 2200, 1125, 60, ST::FLAG_3D_TOP_AND_BOTTOM)};
  fp.offers = ST::Offers(fp.modes);
  fp.onOutput = fp.window = 0;
  check(Changes(fp, 0, M::SPLIT_HORIZONTAL) == 1, "frame packing: the change of mode is made");
  {
    Output in = fp;
    in.onOutput = in.window = 1;
    in.layoutShown = L::FRAME_PACKING;
    check(Changes(in, 0, M::OFF) == 1, "back to 2D from frame packing: the change of mode is made");
  }
  fp.onOutput = fp.window = 2;
  check(Changes(fp, 2, M::SPLIT_VERTICAL) == 1, "the half mode of side by side: the change of mode is made");
  check(Changes(fp, 2, M::SPLIT_HORIZONTAL) == 1, "the half mode of over/under: the change of mode is made");
  {
    Output in = fp;
    in.onOutput = in.window = 3;
    in.layoutShown = L::SIDE_BY_SIDE_HALF;
    check(Changes(in, 2, M::OFF) == 1, "back to 2D from a half mode: the change of mode is made");
  }
  // nvidia-drm: the half layouts told by the vendor InfoFrame in the 2D mode
  Output nv;
  nv.modes = {Mode(1920, 1080, 2200, 1125, 60), Mode(3840, 2160, 5500, 2250, 24)};
  nv.offers = ST::Offers(nv.modes);
  nv.offers[0].infoFrameSideBySide = nv.offers[0].infoFrameTopAndBottom = true;
  nv.onOutput = nv.window = 0;
  check(Changes(nv, 0, M::SPLIT_VERTICAL) == 1, "nvidia-drm: the InfoFrame of side by side goes with a commit");
  check(Changes(nv, 0, M::SPLIT_HORIZONTAL) == 1, "nvidia-drm: the InfoFrame of over/under goes with a commit");
  {
    Output in = nv;
    in.infoFrameHeld = true;
    check(Changes(in, 0, M::OFF) == 1, "nvidia-drm: back to 2D, the InfoFrame that says no 3D goes with a commit");
  }
  nv.onOutput = nv.window = 1;
  check(Changes(nv, 1, M::SPLIT_VERTICAL) == 0, "nvidia-drm at a mode with no InfoFrame for it: in place");
  // AR glasses: 3840x1080 (each eye whole) and 1920x1080
  Output glasses;
  glasses.modes = {Mode(1920, 1080, 2200, 1125, 60), Mode(3840, 1080, 4400, 1125, 60)};
  glasses.offers = ST::Offers(glasses.modes);
  glasses.onOutput = glasses.window = 1;
  check(Changes(glasses, 1, M::SPLIT_VERTICAL) == 0, "AR glasses at 3840x1080: side by side in place");
  glasses.onOutput = glasses.window = 0;
  glasses.wholeEyesAsked = true;
  check(Changes(glasses, 0, M::SPLIT_VERTICAL) == 1, "AR glasses at 1920x1080, each eye whole: to 3840x1080");
  glasses.wholeEyesAsked = false;
  check(Changes(glasses, 0, M::SPLIT_VERTICAL) == 0, "AR glasses at 1920x1080, side by side (half): in place");
  // what waits or holds the output
  {
    Output o = tv;
    o.nativeDV = true;
    check(Changes(o, 0, M::SPLIT_VERTICAL) == 1, "native Dolby Vision output: as before");
    o = tv;
    o.held = true;
    check(Changes(o, 0, M::SPLIT_VERTICAL) == 1, "a change of mode held: as before");
    o = tv;
    o.modesetPending = true;
    check(Changes(o, 0, M::SPLIT_VERTICAL) == 1, "a modeset pending: as before");
    o = tv;
    o.lostSent = true;
    check(Changes(o, 0, M::SPLIT_VERTICAL) == 1, "the loss told already: as before");
    o = tv;
    o.atomic = false;
    check(Changes(o, 0, M::SPLIT_VERTICAL) == 1, "legacy modesetting: as before");
    o = tv;
    o.window = 2;
    check(Changes(o, 0, M::SPLIT_VERTICAL) == 1, "a window of another size: as before");
  }

  // --- 3. The source ----------------------------------------------------------------------------------------------
  const std::string gc = Read("xbmc/windowing/GraphicContext.cpp");
  const std::string flip = Body(gc, "void CGraphicContext::Flip(bool rendered, bool videoLayer)");
  check(Count(flip, "SetVideoResolutionInternal(GetVideoResolution(), true, true);") == 1 &&
            Count(flip, "IsProcessThread()") == 1 && Count(flip, "SetVideoResolution(GetVideoResolution(), true);") == 1,
        "Flip(): the resolution set again for the way of drawing, with stereoChange, on the thread that sets it");
  const std::string internal = Body(gc, "void CGraphicContext::SetVideoResolutionInternal(RESOLUTION res,");
  check(Count(internal, "if (stereoChange && res == lastRes && m_bFullScreenRoot &&") == 1 &&
            Count(internal, "SetStereoModeInPlace(info_org))\n    switched = true;\n  else if (") == 1,
        "SetVideoResolutionInternal(): in place only for that change, for the same resolution, else as before");
  const std::string switched = Body(gc, "void CGraphicContext::ResolutionSwitched(const RESOLUTION_INFO& info)");
  check(Count(internal, "  if (switched)\n  {\n    ResolutionSwitched(info_org);\n  }\n") == 1 &&
            Count(switched, "SetStereoView(RenderStereoView::OFF);") == 1 &&
            Count(switched, "GUI_MSG_WINDOW_RESIZE") == 1,
        "SetVideoResolutionInternal(): Kodi's state set as for any change (ResolutionSwitched())");
  check(Count(Read("xbmc/windowing/WinSystem.h"),
              "virtual bool SetStereoModeInPlace(RESOLUTION_INFO& res) { return false; }") == 1,
        "CWinSystemBase: false by default (other window systems as before)");

  const std::string gbm = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  const std::string inPlace = Body(gbm, "bool CWinSystemGbm::SetStereoModeInPlace(RESOLUTION_INFO& res)");
  for (const char* fact :
       {"facts.atomic = drm && drm->IsActive();", "facts.sameWindow = res.iWidth == m_nWidth && res.iHeight == m_nHeight;",
        "facts.modeOfRes = mode != nullptr;", "CCommittedMode<drmModeModeInfo>::SameTiming(*mode, *selected);",
        "facts.selectedCommitted = drm && drm->IsSelectedModeCommitted();",
        "facts.layoutShown = m_stereoLayout != STEREO::Layout::NONE;",
        "m_stereoInfoFrame.IsValid() || m_stereoInfoFramePending.IsValid() || m_stereoInfoFrameQueued;",
        "InfoFrameLayoutFor(res, drawn, split, !facts.layoutMode) != STEREO::Layout::NONE;",
        "facts.lostSent = m_displayLostSent;", "m_modeHold.Holding() != CModeChangeHold::Kind::NONE || m_modeHeldFrom ||",
        "m_modeAnnounce.Pending() != CHeldModeAnnouncement::Step::NONE;", "facts.outputBusy = NativeDVOutputInUse();",
        "if (!STEREO::InPlace(facts))\n    return false;", "CheckStereoOutput();"})
    check(Count(inPlace, fact) == 1, std::string("SetStereoModeInPlace(): ") + fact);
  check(Count(inPlace, "OnLostDevice") == 0 && Count(inPlace, "SetVideoMode") == 0 && Count(inPlace, "FlipPage") == 0,
        "SetStereoModeInPlace(): no loss of the display, no mode set, no commit");
  const std::string prepare = Body(gbm, "void CWinSystemGbm::PrepareStereoInfoFrame(const RESOLUTION_INFO& res)");
  check(Count(prepare, "const STEREO::Layout wanted = InfoFrameLayoutFor(res, drawn, split, plain);") == 1 &&
            Count(prepare, "STEREO::Choose(") == 0,
        "PrepareStereoInfoFrame(): the InfoFrame by the same rule (InfoFrameLayoutFor())");
  const std::string layoutFor = Body(gbm, "STEREO::Layout CWinSystemGbm::InfoFrameLayoutFor(");
  check(Count(layoutFor, "return choice.infoFrame && choice.mode == base ? choice.layout : STEREO::Layout::NONE;") == 1 &&
            Count(layoutFor, "KODI::GUILIB::STEREO_OUTPUT::WholeEyesFrame(res.iScreenWidth, res.iScreenHeight)") == 1,
        "InfoFrameLayoutFor(): the rule PrepareStereoInfoFrame() had");

  const std::string gles = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const std::string glesDV = Body(gles, "bool CWinSystemGbmGLESContext::SetStereoModeInPlace(RESOLUTION_INFO& res)");
  check(Count(glesDV, "m_outputHandover.HoldsOutput() || m_dvEndDeferred || m_dvMovePending || m_dvHandOver ||") ==
                1 &&
            Count(glesDV, "m_dvStartWaits || m_dvMenus || g_modeChangeOutput != 0 || m_flipOutputOff ||") == 1,
        "GLES: not with native Dolby Vision or a change that waits for the next change of mode");
  check(Count(gles, "bool CWinSystemGbmGLESContext::SetStereoModeInPlace(RESOLUTION_INFO& res)") == 2 &&
            Count(gles, "CRenderSystemGLES::ResetRenderSystem(res.iWidth, res.iHeight);\n  return true;\n}") >= 2 &&
            Count(glesDV, "EndDVConversion();") == 1,
        "GLES: with and without the bridge; the conversion and the renderer as after a change of mode");

  std::printf("%d checks\n", checks);
  std::printf("STEREO-IN-PLACE %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
