// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// stereo64_test.cpp (1.3, point 64: the 3D outputs as one choice): the rules of the tree that decide
//  - where each eye is drawn and with which pixels (STEREO_OUTPUT::EyeOf(), CalibrationOfEye(), as
//    CGraphicContext::GetResInfo() and SetResInfo() use them): byte for byte as before for every frame and mode that
//    is not new (a table of frames, modes and flags against a copy of the code of 1.2.3); side by side in a frame twice
//    as wide (3840x1080, 3840x1200, 5120x1440, 7680x2160) with each eye whole, of its own shape; interlaced drawn as
//    over/under where the window system interleaves its lines;
//  - the 2D mode of side by side with each eye whole and the one of interlaced, the display's own size
//    (STEREO::WholeEyesMode(), STEREO::OwnSizeMode()), on the modes of a TV, AR glasses, a projector that takes
//    7680x2160 and a passive 3D TV, with and without a whitelist;
//  - the order of the lines of interlaced (STEREO_INTERLEAVE::SourceLine());
//  - the mode asked for and the layout drawn (STEREO_OUTPUT::DrawnFor()): side by side with each eye whole is drawn
//    side by side, and every other mode as before;
// and, in the source of the tree, that they are used so (the pseudo mode resolved in SetStereoMode(), which every
// way of asking for a mode goes through; the list of the preferred mode; the interleave after the gap of each frame
// swapped; the strings in en_gb and in Spanish).
// Built with -DOLD_RULE, the rules of 1.2.3 (no whole eyes, interlaced not drawn top and bottom, no such modes, no
// interleave), which must fail.
// Prints a FAIL line for each failed check, then "STEREO-64 PASSED|FAILED (<n> failed)".
#include "guilib/StereoOutputChoice.h"
#include "windowing/gbm/StereoRowInterleave.h"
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

using M = RenderStereoMode;
namespace SO = KODI::GUILIB::STEREO_OUTPUT;
namespace ST = KODI::WINDOWING::GBM::STEREO;

constexpr unsigned int TB = 16; // D3DPRESENTFLAG_MODE3DTB
constexpr unsigned int SBS = 8; // D3DPRESENTFLAG_MODE3DSBS

struct Scan
{
  int left{0}, top{0}, right{0}, bottom{0};
  bool operator==(const Scan&) const = default;
};
struct Info
{
  int iWidth{0}, iHeight{0}, iScreenWidth{0}, iScreenHeight{0}, iBlanking{0}, iSubtitles{0};
  float fPixelRatio{1.0f};
  unsigned int dwFlags{0};
  Scan Overscan;
  bool operator==(const Info&) const = default;
};

Info Frame(int w, int h, unsigned int flags = 0, int blanking = 0, float ratio = 1.0f)
{
  Info i;
  i.iWidth = w;
  i.iHeight = h;
  i.iScreenWidth = w;
  i.iScreenHeight = flags & TB ? (h - blanking) / 2 : h;
  i.iBlanking = blanking;
  i.iSubtitles = h * 9 / 10;
  i.fPixelRatio = ratio;
  i.dwFlags = flags;
  i.Overscan = {0, 0, w, h};
  return i;
}

// The code of CGraphicContext::GetResInfo() of 1.2.3, as it was
void Before(Info& info, M mode)
{
  if (mode == M::SPLIT_HORIZONTAL)
  {
    if ((info.dwFlags & TB) == 0)
    {
      info.fPixelRatio /= 2;
      info.iBlanking = 0;
      info.dwFlags |= TB;
    }
    info.iHeight = (info.iHeight - info.iBlanking) / 2;
    info.Overscan.top /= 2;
    info.Overscan.bottom = (info.Overscan.bottom - info.iBlanking) / 2;
    info.iSubtitles = (info.iSubtitles - info.iBlanking) / 2;
  }
  if (mode == M::SPLIT_VERTICAL)
  {
    if ((info.dwFlags & SBS) == 0)
    {
      info.fPixelRatio *= 2;
      info.iBlanking = 0;
      info.dwFlags |= SBS;
    }
    info.iWidth = (info.iWidth - info.iBlanking) / 2;
    info.Overscan.left /= 2;
    info.Overscan.right = (info.Overscan.right - info.iBlanking) / 2;
  }
}

// The rule under test: the tree's, or 1.2.3's with -DOLD_RULE
void Eye(Info& info, M mode, bool interlacedTB)
{
#ifdef OLD_RULE
  (void)interlacedTB;
  Before(info, mode);
#else
  SO::EyeOf(info, mode, interlacedTB, TB, SBS);
#endif
}
M Drawn(M asked)
{
#ifdef OLD_RULE
  return asked;
#else
  return SO::DrawnFor(asked);
#endif
}
int WholeMode(std::span<const ST::Offer> offers, int base, const ST::Allowed& allowed)
{
#ifdef OLD_RULE
  (void)offers, (void)base, (void)allowed;
  return -1;
#else
  return ST::WholeEyesMode(offers, base, allowed);
#endif
}
int OwnMode(std::span<const ST::Offer> offers, int base, int preferred, const ST::Allowed& allowed)
{
#ifdef OLD_RULE
  (void)offers, (void)base, (void)preferred, (void)allowed;
  return -1;
#else
  return ST::OwnSizeMode(offers, base, preferred, allowed);
#endif
}
int Line(int line, int height)
{
#ifdef OLD_RULE
  (void)height;
  return line; // (sent as drawn)
#else
  return KODI::WINDOWING::GBM::STEREO_INTERLEAVE::SourceLine(line, height);
#endif
}

// A DRM mode of a timing: the clock (kHz) from the refresh rate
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
} // namespace

int main()
{
#ifdef OLD_RULE
  std::printf("the rules before (OLD_RULE): it must fail\n");
#endif
  // --- 1. Where nothing is new, the eye is the one of 1.2.3, byte for byte --------------------------------------
  const std::vector<Info> frames = {
      Frame(1920, 1080),           Frame(3840, 2160),         Frame(1280, 720),
      Frame(2560, 1080),           Frame(4096, 2160),         Frame(1920, 1080, 0, 0, 0.75f),
      Frame(1920, 2205, TB, 45),   Frame(1280, 1470, TB, 30), Frame(1920, 1080, SBS),
      Frame(1920, 1080, TB, 0),    Frame(720, 576, 0, 0, 1.4222f)};
  const M modes[] = {M::OFF,      M::SPLIT_HORIZONTAL, M::SPLIT_VERTICAL, M::ANAGLYPH_RED_CYAN,
                     M::INTERLACED, M::CHECKERBOARD,   M::MONO,           M::HARDWAREBASED};
  int same = 0;
  for (const Info& frame : frames)
  {
    for (const M mode : modes)
    {
      for (const bool interlacedTB : {false, true})
      {
        if (interlacedTB && mode == M::INTERLACED)
          continue; // new: below
        Info a = frame;
        Info b = frame;
        Before(a, mode);
        Eye(b, mode, interlacedTB);
        check(a == b, "the eye of " + std::to_string(frame.iWidth) + "x" + std::to_string(frame.iHeight) +
                          " flags " + std::to_string(frame.dwFlags) + " mode " +
                          std::to_string(static_cast<int>(mode)) + " is as in 1.2.3");
        ++same;
      }
    }
  }
  std::printf("%d frames and modes as in 1.2.3\n", same);

  // --- 2. Side by side in a frame twice as wide: each eye whole, its own shape ----------------------------------
  struct Whole
  {
    int w, h;
  };
  for (const Whole f : {Whole{3840, 1080}, Whole{3840, 1200}, Whole{5120, 1440}, Whole{7680, 2160}})
  {
    Info eye = Frame(f.w, f.h);
    Eye(eye, M::SPLIT_VERTICAL, true);
    const double shape = eye.iWidth * static_cast<double>(eye.fPixelRatio) / eye.iHeight;
    const std::string name = std::to_string(f.w) + "x" + std::to_string(f.h);
    check(eye.iWidth == f.w / 2 && std::fabs(eye.fPixelRatio - 1.0f) < 1e-6f,
          name + " side by side: each eye " + std::to_string(f.w / 2) + "x" + std::to_string(f.h) +
              " with square pixels (got ratio " + std::to_string(eye.fPixelRatio) + ")");
    check(std::fabs(shape - (f.w / 2.0) / f.h) < 1e-6, name + ": the eye has the shape of its half");
#ifndef OLD_RULE
    check(SO::WholeEyesFrame(f.w, f.h), name + " holds two whole pictures");
    // a calibration made in the eye keeps the frame's pixels
    Info frame = Frame(f.w, f.h);
    Info calibrated = frame;
    SO::CalibrationOfEye(calibrated, eye, TB, SBS);
    check(std::fabs(calibrated.fPixelRatio - frame.fPixelRatio) < 1e-6f, name + ": a calibration in 3D keeps its pixels");
#endif
  }
  // ... and not in an ordinary frame (half side by side stretched by the display), nor in 21:9
  for (const Whole f : {Whole{1920, 1080}, Whole{3840, 2160}, Whole{2560, 1080}, Whole{3440, 1440}, Whole{2880, 1080}})
  {
    Info eye = Frame(f.w, f.h);
    Eye(eye, M::SPLIT_VERTICAL, true);
    check(std::fabs(eye.fPixelRatio - 2.0f) < 1e-6f,
          std::to_string(f.w) + "x" + std::to_string(f.h) + ": side by side (half), pixels twice as wide as before");
  }
  // every frame and mode: a calibration made in the eye is the frame's again (CalibrationOfEye() pairs with EyeOf())
#ifndef OLD_RULE
  for (const Info& frame : frames)
  {
    for (const M mode : modes)
    {
      Info eye = frame;
      SO::EyeOf(eye, mode, true, TB, SBS);
      Info calibrated = frame;
      calibrated.fPixelRatio = eye.fPixelRatio;
      SO::CalibrationOfEye(calibrated, eye, TB, SBS);
      check(std::fabs(calibrated.fPixelRatio - frame.fPixelRatio) < 1e-5f,
            "calibration of the eye of mode " + std::to_string(static_cast<int>(mode)) + " in " +
                std::to_string(frame.iWidth) + "x" + std::to_string(frame.iHeight) + " gives the frame's pixels");
    }
  }
#endif

  // --- 3. Interlaced drawn as over/under where its lines are interleaved ---------------------------------------
  for (const Whole f : {Whole{3840, 2160}, Whole{1920, 1080}})
  {
    Info tb = Frame(f.w, f.h);
    Before(tb, M::SPLIT_HORIZONTAL);
    Info il = Frame(f.w, f.h);
    Eye(il, M::INTERLACED, true);
    check(il == tb, std::to_string(f.w) + "x" + std::to_string(f.h) + ": interlaced drawn as over/under");
    Info kodi = Frame(f.w, f.h);
    Eye(kodi, M::INTERLACED, false);
    check(kodi == Frame(f.w, f.h), "interlaced of a render system with masks: the frame as it is (Kodi's way)");
  }
#ifndef OLD_RULE
  check(SO::DrawnTopAndBottom(M::INTERLACED, true) && !SO::DrawnTopAndBottom(M::INTERLACED, false) &&
            SO::DrawnTopAndBottom(M::SPLIT_HORIZONTAL, false) && !SO::DrawnTopAndBottom(M::SPLIT_VERTICAL, true),
        "DrawnTopAndBottom()");
#endif
  // the lines: even ones from the left eye (upper half), odd ones from the right eye, each eye's in order, every
  // line of the frame once
  for (const int h : {2, 720, 1080, 1200, 2160})
  {
    std::vector<int> seen(static_cast<size_t>(h), 0);
    bool ordered = true;
    for (int t = 0; t < h; ++t)
    {
      const int s = Line(t, h);
      if (s < 0 || s >= h)
      {
        ordered = false;
        break;
      }
      ++seen[static_cast<size_t>(s)];
      const int want = (t % 2 == 0) ? t / 2 : h / 2 + t / 2;
      ordered = ordered && s == want;
    }
    bool once = true;
    for (const int n : seen)
      once = once && n == 1;
    check(ordered && once, std::to_string(h) + " lines interleaved: left eye on the first line, each line once");
  }

  // --- 4. The mode asked for and the layout drawn -----------------------------------------------------------------
  check(Drawn(M::SPLIT_VERTICAL_FULL) == M::SPLIT_VERTICAL, "side by side with each eye whole is drawn side by side");
  for (const M mode : modes)
    check(Drawn(mode) == mode, "mode " + std::to_string(static_cast<int>(mode)) + " drawn as it is");
  check(Drawn(M::AUTO) == M::AUTO, "the automatic mode is resolved before, as it was");

  // --- 5. The 2D modes: each eye whole, the display's own size ---------------------------------------------------
  ST::Allowed any;
  ST::Allowed listed;
  listed.otherSize = false;
  {
    // a TV: 2160p and 1080p, no mode twice as wide
    const std::vector<ST::Mode> tv = {Mode(3840, 2160, 4400, 2250, 60), Mode(3840, 2160, 5500, 2250, 24),
                                      Mode(1920, 1080, 2200, 1125, 60), Mode(1920, 1080, 2750, 1125, 24)};
    const auto offers = ST::Offers(tv);
    for (int b = 0; b < 4; ++b)
      check(WholeMode(offers, b, any) == -1, "a TV has no mode twice as wide: side by side stays half");
  }
  {
    // AR glasses that list both: 1920x1080@60 and 3840x1080@60 (and 1920x1080@50 without its wide one); and
    // 1920x1200@60 with 3840x1200@60
    const std::vector<ST::Mode> glasses = {Mode(1920, 1080, 2200, 1125, 60), Mode(3840, 1080, 4400, 1125, 60),
                                           Mode(1920, 1080, 2640, 1125, 50), Mode(1920, 1200, 2080, 1235, 60),
                                           Mode(3840, 1200, 4160, 1235, 60)};
    auto offers = ST::Offers(glasses);
    check(WholeMode(offers, 0, any) == 1, "AR glasses: 3840x1080@60 for 1920x1080@60");
    check(WholeMode(offers, 2, any) == -1, "AR glasses: none at 50 Hz (never another refresh rate)");
    check(WholeMode(offers, 3, any) == 4, "AR glasses: 3840x1200@60 for 1920x1200@60");
    check(WholeMode(offers, 1, any) == -1, "a frame twice as wide is not doubled again");
    check(WholeMode(offers, 0, listed) == -1, "with a whitelist, not a mode outside it");
    for (auto& o : offers)
      o.whitelisted = o.base == 1;
    check(WholeMode(offers, 0, listed) == 1, "with a whitelist, the mode of it");
  }
  {
    // a projector that takes 7680x2160 at 24 Hz
    const std::vector<ST::Mode> projector = {Mode(3840, 2160, 5500, 2250, 24), Mode(7680, 2160, 11000, 2250, 24),
                                             Mode(3840, 2160, 4400, 2250, 60)};
    const auto offers = ST::Offers(projector);
    check(WholeMode(offers, 0, any) == 1, "7680x2160@24 for 3840x2160@24");
    check(WholeMode(offers, 2, any) == -1, "no 7680x2160@60: none");
  }
  {
    // a 4:3 mode twice as wide is not two whole pictures of 16:9
    const std::vector<ST::Mode> four = {Mode(1440, 1080, 1650, 1125, 60), Mode(2880, 1080, 3300, 1125, 60)};
    check(WholeMode(ST::Offers(four), 0, any) == -1, "2880x1080 is no frame of two whole pictures");
  }
  {
    // a passive 3D TV of 2160p (its preferred mode 3840x2160@60), Kodi at 1080p24 for a film
    const std::vector<ST::Mode> passive = {Mode(3840, 2160, 4400, 2250, 60), Mode(3840, 2160, 5500, 2250, 24),
                                           Mode(1920, 1080, 2750, 1125, 24), Mode(1920, 1080, 2640, 1125, 50),
                                           Mode(1920, 1080, 2200, 1125, 60)};
    auto offers = ST::Offers(passive);
    check(OwnMode(offers, 2, 0, any) == 1, "interlaced: 3840x2160@24 for 1920x1080@24 (the TV's own size)");
    check(OwnMode(offers, 4, 0, any) == 0, "interlaced: 3840x2160@60 for 1920x1080@60");
    check(OwnMode(offers, 3, 0, any) == -1, "interlaced: no 2160p at 50 Hz: none (never another rate)");
#ifndef OLD_RULE
    check(OwnMode(offers, 0, 0, any) == -1 && OwnMode(offers, 1, 0, any) == -1,
          "interlaced at the TV's own size already: none");
    check(OwnMode(offers, 2, -1, any) == -1, "no preferred mode: none");
#endif
    check(OwnMode(offers, 2, 0, listed) == -1, "with a whitelist without it: none");
    for (auto& o : offers)
      o.whitelisted = o.base == 1;
    check(OwnMode(offers, 2, 0, listed) == 1, "with a whitelist that has it: it");
  }

  // --- 6. The source of the tree uses them so --------------------------------------------------------------------
  const std::string sm = Read("xbmc/guilib/StereoscopicsManager.cpp");
  check(Count(sm, "applyMode = KODI::GUILIB::STEREO_OUTPUT::DrawnFor(applyMode);") == 1 &&
            Count(sm, "SetStereoWholeEyes(wholeEyes)") == 1,
        "SetStereoMode() resolves side by side with each eye whole, and tells the window system");
  check(Count(sm, "          LabelOfOutput(mode));") == 1 && Count(sm, "LabelOfOutput(applyMode)") == 1,
        "the notification says what goes out");
  check(Count(sm, "GetHadesString(63530, 55530)") == 1 && Count(sm, "GetHadesString(63531, 55531)") == 1,
        "the names of the two outputs");
  check(Count(sm, "{\"split_vertical_full\", RenderStereoMode::SPLIT_VERTICAL_FULL}") == 1,
        "the builtin and JSON-RPC name");
  check(Count(sm, "SetStereoModeByUser(") >= 6 && Count(sm, "void CStereoscopicsManager::SetStereoModeByUser") == 1,
        "every choice of the user goes through SetStereoModeByUser() and SetStereoMode()");
  const std::string ds = Read("xbmc/settings/DisplaySettings.cpp");
  // (1.3.1: the list of the mode in use has it too, SettingOptionsStereoscopicModesFiller(); each list once)
  const std::string full = "static_cast<int>(RenderStereoMode::SPLIT_VERTICAL_FULL)";
  const auto filler = [&ds](const std::string& head)
  {
    const size_t from = ds.find(head);
    return from == std::string::npos ? std::string() : ds.substr(from, ds.find("\n}\n", from) - from);
  };
  check(Count(filler("void CDisplaySettings::SettingOptionsPreferredStereoscopicViewModesFiller("), full) == 1,
        "the list of the preferred mode has it");
  check(Count(filler("void CDisplaySettings::SettingOptionsStereoscopicModesFiller("), full) == 1 &&
            Count(ds, full) == 2,
        "the list of the mode in use has it (1.3.1), and no other list");
  const std::string gc = Read("xbmc/windowing/GraphicContext.cpp");
  check(Count(gc, "KODI::GUILIB::STEREO_OUTPUT::EyeOf(info, m_stereoMode, InterlacedAsTopAndBottom(),") == 1 &&
            Count(gc, "KODI::GUILIB::STEREO_OUTPUT::CalibrationOfEye(curr, info,") == 1 &&
            Count(gc, "DrawnTopAndBottom(m_stereoMode, InterlacedAsTopAndBottom())") == 1,
        "GetResInfo(), SetResInfo() and StereoCorrection() use the rules");
  check(Count(gc, "m_stereoMode == RenderStereoMode::INTERLACED) &&") == 1, "UpdateStereoOutput() asks for interlaced");
  const std::string wg = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  check(Count(wg, "if (mode == RenderStereoMode::INTERLACED)\n    return InterlacedOutputMode(res, info);") == 1 &&
            Count(wg, "STEREO::WholeEyesMode(plain, base, plainAllowed)") == 1 && Count(wg, "STEREO::OwnSizeMode(offers, base, preferred, allowed)") == 1,
        "GetStereoOutputMode(): interlaced and each eye whole");
  const std::string ctx = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  check(Count(ctx, "ClearStereoGap(); // (Hades)\n      InterleaveStereoRows(); // (Hades)") == 1 &&
            Count(ctx, "      ClearStereoGap();\n      InterleaveStereoRows();\n") == 1 &&
            Count(ctx, "ClearStereoGap();") == 2,
        "the lines are interleaved in both ways a frame is swapped, after its gap");
  const std::string s3 = Read("xbmc/utils/Stereo3DVideo.h");
  const size_t mixes = s3.find("constexpr bool MixesEyes(");
  check(mixes != std::string::npos &&
            s3.substr(mixes, s3.find('}', mixes) - mixes).find("INTERLACED") == std::string::npos,
        "interlaced is no way that mixes the eyes for the bridge (it draws each eye)");
  const std::string en = Read("addons/resource.language.en_gb/resources/strings.po");
  check(Count(en, "msgctxt \"#63530\"") == 1 && Count(en, "msgctxt \"#63531\"") == 1 &&
            Count(en, "msgctxt \"#63532\"") == 1,
        "the core strings in en_gb");
  for (const char* lang : {"en_gb", "es_es", "es_ar", "es_mx"})
  {
    const std::string po = Read(std::string("addons/skin.estuary/language/resource.language.") + lang + "/strings.po");
    bool all = true;
    for (const char* id : {"#55530", "#55531", "#55532"})
    {
      const size_t at = po.find(std::string("msgctxt \"") + id + "\"");
      const size_t str = at == std::string::npos ? at : po.find("msgstr \"", at);
      all = all && str != std::string::npos &&
            (std::string(lang) == "en_gb" || po.compare(str, 9, "msgstr \"\"") != 0);
    }
    check(all, std::string("the Estuary strings of ") + lang);
  }
  check(Count(Read("system/settings/settings.xml"), "label=\"36524\" help=\"63532\"") == 1 &&
            Count(Read("xbmc/settings/dialogs/GUIDialogSettingsBase.cpp"), "GetHadesString(63532, 55532)") == 1,
        "the help of the preferred mode, translated");

  std::printf("%d checks\n", checks);
  if (failures)
    std::printf("STEREO-64 FAILED (%d failed)\n", failures);
  else
    std::printf("STEREO-64 PASSED\n");
  return failures ? 1 : 0;
}
