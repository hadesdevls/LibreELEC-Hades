// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// stereoout_test.cpp (issue #33, Khazar321: "SBS as preferred 3D mode gets ignored"): which layout Kodi draws for
// the 3D mode asked for (StereoOutputChoice.h of the tree, as CStereoscopicsManager::SetStereoMode() and
// CWinSystemGbm::GetStereoOutputArrangement() use it), and in the source of the tree that they use it so.
//  - the automatic mode ("Same as movie"): a side-by-side video (Full-SBS, Half-SBS, MVC and MV-HEVC, which Kodi
//    decodes side by side) is drawn over/under where the display takes frame packing, side by side where it does not;
//  - a layout the user chose (the preferred mode, the choice when a 3D video starts, one picked while it plays, the
//    keys and builtins): drawn as chosen, side by side also where the display takes frame packing;
//  - the notification of the mode says "Frame packing" for over/under drawn for frame packing, and the layout's own
//    name otherwise.
// Built with -DOLD_RULE it decides as 1.2.3 did (side by side always drawn over/under where frame packing is taken),
// which must fail.
// Prints a FAIL line for each failed check, then "STEREO-OUT PASSED|FAILED (<n> failed)".
#include "guilib/StereoOutputChoice.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
bool Has(const std::string& text, const std::string& what)
{
  return text.find(what) != std::string::npos;
}

using M = RenderStereoMode;
namespace SO = KODI::GUILIB::STEREO_OUTPUT;

// SetStereoMode() for a mode asked for: the automatic mode resolved to the video's layout, then the arrangement of
// the window system (GetStereoOutputArrangement(): over/under where frame packing is what the display takes)
M Drawn(M asked, M video, bool framePacking)
{
  const M wanted = asked == M::AUTO ? video : asked;
#ifdef OLD_RULE
  if (wanted == M::SPLIT_VERTICAL && framePacking)
    return M::SPLIT_HORIZONTAL;
#else
  if (SO::MayDrawForFramePacking(wanted, asked == M::AUTO) && framePacking)
    return M::SPLIT_HORIZONTAL;
#endif
  return wanted;
}

const char* Name(M m)
{
  switch (m)
  {
    case M::OFF:
      return "off";
    case M::SPLIT_HORIZONTAL:
      return "over/under";
    case M::SPLIT_VERTICAL:
      return "side by side";
    case M::MONO:
      return "2D";
    case M::AUTO:
      return "automatic";
    default:
      return "other";
  }
}
} // namespace

int main()
{
  // The videos: side by side (Full-SBS, Half-SBS, and MVC and MV-HEVC, which Kodi decodes into side by side:
  // VideoPlayerVideo.cpp), top and bottom, and 2D
  struct Video
  {
    const char* what;
    M layout;
  };
  const Video videos[] = {{"Full-SBS", M::SPLIT_VERTICAL},  {"Half-SBS", M::SPLIT_VERTICAL},
                          {"MVC", M::SPLIT_VERTICAL},       {"MV-HEVC", M::SPLIT_VERTICAL},
                          {"top and bottom", M::SPLIT_HORIZONTAL}, {"2D", M::OFF}};
  const M asked[] = {M::AUTO, M::SPLIT_VERTICAL, M::SPLIT_HORIZONTAL, M::MONO, M::OFF};
  int rows = 0;
  for (const Video& v : videos)
    for (const M a : asked)
      for (const bool fp : {false, true})
      {
        M want = a == M::AUTO ? v.layout : a;
        if (a == M::AUTO && v.layout == M::SPLIT_VERTICAL && fp)
          want = M::SPLIT_HORIZONTAL; // frame packing, automatic only
        const M got = Drawn(a, v.layout, fp);
        ++rows;
        check(got == want, std::string(v.what) + ", asked " + Name(a) + (fp ? ", display takes frame packing" : "") +
                               ": drawn " + Name(got) + " (want " + Name(want) + ")");
      }
  check(rows == 60, "60 rows of the table");

  // Said as frame packing: over/under drawn in place of side by side, and only that
  check(SO::DrawnForFramePacking(M::SPLIT_HORIZONTAL, M::SPLIT_VERTICAL), "over/under for side by side: frame packing");
  check(!SO::DrawnForFramePacking(M::SPLIT_HORIZONTAL, M::SPLIT_HORIZONTAL), "over/under asked: over/under");
  check(!SO::DrawnForFramePacking(M::SPLIT_VERTICAL, M::SPLIT_VERTICAL), "side by side: side by side");

  // In the source
  const std::string sm = Read("xbmc/guilib/StereoscopicsManager.cpp");
  check(Has(sm, "  applyMode = CServiceBroker::GetWinSystem()->GetStereoOutputArrangement(\n"
                "      applyMode, mode == RenderStereoMode::AUTO);"),
        "SetStereoMode(): every mode through the window system, automatic only for AUTO");
  check(!Has(sm, "if (applyMode == RenderStereoMode::SPLIT_VERTICAL)\n    applyMode = CServiceBroker"),
        "SetStereoMode(): no side by side taken to over/under whoever asked for it");
  check(Has(sm, "const auto stepFrom = [this, mode](int step) { return GetNextSupportedStereoMode(mode, step); };"),
        "the next and previous steps skip no mode: side by side is a step of its own again");
  check(Has(sm, "m_drawnForFramePacking = KODI::GUILIB::STEREO_OUTPUT::DrawnForFramePacking(applyMode, wanted);") &&
            Has(sm, "  if (mode == RenderStereoMode::SPLIT_HORIZONTAL && m_drawnForFramePacking)\n"
                    "    return CGUIUtils::GetHadesString(62990, 54990);") &&
            Has(sm, "          LabelOfOutput(mode));") &&
            Has(sm, "KODI::GUILIB::STEREO_OUTPUT::KeptForFramePacking(m_drawnForFramePacking, m_settingFromHere);"),
        "the notification says Frame packing for over/under drawn for it (kept while the mode is in use: "
        "stereolabel_test.cpp)");
  const std::string gbm = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  check(Has(gbm, "RenderStereoMode CWinSystemGbm::GetStereoOutputArrangement(RenderStereoMode wanted, bool automatic)\n") &&
            Has(gbm, "  if (!KODI::GUILIB::STEREO_OUTPUT::MayDrawForFramePacking(wanted, automatic) || !m_DRM)\n  {\n"
                     "    m_stereoDrawnForFramePacking = false;"),
        "GetStereoOutputArrangement(): frame packing only for the automatic mode, and forgotten otherwise");
  const std::string ws = Read("xbmc/windowing/WinSystem.h");
  check(Has(ws, "virtual RenderStereoMode GetStereoOutputArrangement(RenderStereoMode wanted, bool automatic)"),
        "the window system's interface says whether the mode is the automatic one");
  const std::string core = Read("addons/resource.language.en_gb/resources/strings.po");
  check(Has(core, "msgctxt \"#62990\"\nmsgid \"Frame packing\"\nmsgstr \"\""), "the string, in English (core)");
  for (const char* lang : {"en_gb", "es_es", "es_ar", "es_mx"})
  {
    const std::string est = Read(std::string("addons/skin.estuary/language/resource.language.") + lang + "/strings.po");
    check(Has(est, std::string("msgctxt \"#54990\"\nmsgid \"Frame packing\"\nmsgstr \"") +
                       (std::string(lang) == "en_gb" ? "" : "Frame packing") + "\""),
          std::string("the string in Estuary, ") + lang);
  }

  std::printf("%s (%d failed)\n", failures ? "STEREO-OUT FAILED" : "STEREO-OUT PASSED", failures);
  return failures != 0;
}
