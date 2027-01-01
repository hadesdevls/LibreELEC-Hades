// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// choice3d_test.cpp (point 8 of 1.3: false colours of a Dolby Vision 3D film of profile 20 with "Dolby Vision as
// HDR10"): what a 3D video's pictures are rebuilt for (DVPlaybackPolicy.h: ConversionTargetOf() with ChoiceFor3D(),
// as DVBRIDGE::ConversionTargetOf() of the window system calls it) and what the output signals for them
// (CWinSystemGbmGLESContext::HdrAsSdr(): the video's "As SDR" first, then the choice for 3D video, AsSdr() of
// Stereo3DVideo.h) agree, for every choice of the video, every choice for 3D video, each state of the check of HDR in
// 3D, and profiles 20, 5, 8.1 and 8.4: a picture rebuilt for HDR10 goes out with HDR, one mapped to SDR without it.
// Built with -DOLD_RULE it takes the choice for 3D video only with Automatic for the video, as 1.2.3 did, which must
// fail (the eight openings of ht2tweak's log with "Dolby Vision as HDR10").
// Then, in the source: the one caller, the lines of kodi.log that say why, and the help.
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#include "utils/Stereo3DVideo.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
int checks = 0;
void check(bool ok, const std::string& what)
{
  ++checks;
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
bool Has(const std::string& t, const std::string& w)
{
  return t.find(w) != std::string::npos;
}

using DVBRIDGE::ConversionSetting;
using DVBRIDGE::ConversionTarget;
using DVBRIDGE::OutputChoice;
namespace S = KODI::UTILS::STEREO3D;

DVBRIDGE::OutputChoice Choice3D(OutputChoice choice, bool asSdr)
{
#ifdef OLD_RULE
  return choice == OutputChoice::AUTOMATIC && asSdr ? OutputChoice::SDR : choice;
#else
  return DVBRIDGE::ChoiceFor3D(choice, asSdr);
#endif
}
} // namespace

int main()
{
  const OutputChoice choices[] = {OutputChoice::AUTOMATIC,     OutputChoice::HDR10,
                                  OutputChoice::KODI,          OutputChoice::MEASURED,
                                  OutputChoice::DOLBY_VISION,  OutputChoice::HDR10PLUS,
                                  OutputChoice::REBUILT_HDR10, OutputChoice::REBUILT_HDR10PLUS,
                                  OutputChoice::SDR};
  const S::Choice choices3D[] = {S::Choice::AUTOMATIC, S::Choice::HDR, S::Choice::SDR_BT2020,
                                 S::Choice::SDR_BT709};
  const S::HdrIn3D displays[] = {S::HdrIn3D::NOT_CHECKED, S::HdrIn3D::WORKS, S::HdrIn3D::REFUSED};
  struct Profile
  {
    int profile, compatibility;
    bool el;
    const char* what;
  };
  const Profile profiles[] = {{20, 0, false, "profile 20"},
                              {5, 0, false, "profile 5"},
                              {8, 1, false, "profile 8.1"},
                              {8, 4, false, "profile 8.4"}};
  int rows = 0, rebuiltP20 = 0;
  for (const OutputChoice c : choices)
    for (const S::Choice c3 : choices3D)
      for (const S::HdrIn3D d : displays)
        for (const Profile& p : profiles)
          for (const bool reference : {false, true})
          {
            // An output that takes HDR10 and HDR in 2D, OpenGL ES 3, nothing failed: SupportsDVConversion() true,
            // SupportsDVConversionToSdr() false, HdrAsSdrChoosable() true, DVConversionToSdrChosen() true; a stereo
            // stream the bridge draws a view at a time (StereoBridgeTakes()): stereoKept false
            const bool asSdr3D = S::AsSdr(c3, d);
            const OutputChoice choice = Choice3D(c, asSdr3D);
            const ConversionTarget target = DVBRIDGE::ConversionTargetOf(
                true, choice == OutputChoice::SDR, ConversionSetting::NEEDED, reference, choice, p.profile,
                p.compatibility, p.el, false, false, false, false);
            // HdrAsSdr() of a PQ picture of a 3D video: "As SDR" of the video, else the choice for 3D video
            const bool sdrSignal = c == OutputChoice::SDR || asSdr3D;
            ++rows;
            if (target == ConversionTarget::HDR10)
              check(!sdrSignal, std::string(p.what) + ": rebuilt for HDR10 but sent as SDR (choice " +
                                    std::to_string(static_cast<int>(c)) + ", 3D " +
                                    std::to_string(static_cast<int>(c3)) + ", check " +
                                    std::to_string(static_cast<int>(d)) + ")");
            if (target == ConversionTarget::SDR)
              check(sdrSignal, std::string(p.what) + ": mapped to SDR but sent with HDR (choice " +
                                   std::to_string(static_cast<int>(c)) + ")");
            // A base layer that is no picture by itself is always rebuilt (but for Kodi's own output, not offered for it)
            if (p.profile == 20 && c != OutputChoice::KODI)
            {
              check(target != ConversionTarget::NONE,
                    "profile 20 not rebuilt (choice " + std::to_string(static_cast<int>(c)) + ", 3D " +
                        std::to_string(static_cast<int>(c3)) + ")");
              rebuiltP20 += target != ConversionTarget::NONE;
            }
          }
  check(rows == 9 * 4 * 3 * 4 * 2, "every row of the table ran (" + std::to_string(rows) + ")");
  check(rebuiltP20 == 8 * 4 * 3 * 2, "profile 20 rebuilt in every row but Kodi's own (" +
                                         std::to_string(rebuiltP20) + ")");
  // ht2tweak's case: "Dolby Vision as HDR10", Automatic for 3D on a display not checked: SDR both ways
  {
    const OutputChoice choice = Choice3D(OutputChoice::REBUILT_HDR10, S::AsSdr(S::Choice::AUTOMATIC, S::HdrIn3D::NOT_CHECKED));
    const ConversionTarget target = DVBRIDGE::ConversionTargetOf(true, choice == OutputChoice::SDR, ConversionSetting::NEEDED,
                                                                  false, choice, 20, 0, false, false, false, false, false);
    check(target == ConversionTarget::SDR, "ht2tweak: profile 20 with Dolby Vision as HDR10, 3D Automatic, not checked: "
                                           "rebuilt for SDR, which the output sends");
  }
  // 2D is not touched: the choice of the video as it is
  check(DVBRIDGE::ChoiceFor3D(OutputChoice::REBUILT_HDR10, false) == OutputChoice::REBUILT_HDR10 &&
            DVBRIDGE::ChoiceFor3D(OutputChoice::KODI, true) == OutputChoice::KODI,
        "the choice of the video as it is where 3D does not send SDR, and Kodi's own output always");

  // In the source
  const std::string w = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  check(Has(w, "    choice = ChoiceFor3D(choice, window->Stereo3DAsSdr() && window->HdrAsSdrChoosable());\n") &&
            !Has(w, "if (choice == OutputChoice::AUTOMATIC && window->Stereo3DAsSdr()"),
        "DVBRIDGE::ConversionTargetOf(): the choice for 3D video by ChoiceFor3D(), for every choice of the video");
  check(Has(w, "const bool sdr = S::AsSdr(choice, display);"),
        "HdrAsSdr(): the signal of a 3D picture by the same AsSdr()");
  check(Has(w, "                    : \"SDR on an output that takes HDR, as chosen for 3D video \"\n"
               "                      \"(videoscreen.hades3dcolour)\","),
        "the bridge's line says the choice for 3D video, not the user's \"As SDR\"");
  const std::string dec = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp");
  check(Has(dec, ": m_dvConvertSdr && DVBRIDGE::Stereo3DAsSdrOf(hints)\n"
                 "            ? \"decoded to be rebuilt and mapped to SDR, as chosen for 3D video \"") &&
            dec.find("DVBRIDGE::Stereo3DAsSdrOf(hints)") < dec.find("the output takes no HDR10, and the \""),
        "the decoder's line says the choice for 3D video before \"the output takes no HDR10\"");
  const std::string po = Read("addons/resource.language.en_gb/resources/strings.po");
  check(Has(po, "This setting also takes priority over the output chosen for a single video in its video settings"),
        "the help of 3D video output says that it goes before the video's own choice");
  for (const char* l : {"es_es", "es_ar", "es_mx"})
    check(Has(Read(std::string("addons/skin.estuary/language/resource.language.") + l + "/strings.po"),
              "Este ajuste también tiene prioridad sobre la salida elegida para un solo"),
          std::string("... in Estuary, ") + l);

  std::printf("%d checks\n%s (%d failed)\n", checks, failures ? "CHOICE-3D FAILED" : "CHOICE-3D PASSED", failures);
  return failures != 0;
}
