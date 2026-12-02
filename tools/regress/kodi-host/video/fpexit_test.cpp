// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// fpexit_test.cpp (point 28 of 1.3, issue #33): the HDMI vendor InfoFrame when the output leaves frame packing on
// nvidia-drm. The driver tells the display of a mode with a 3D layout itself and turns its InfoFrame off with the next
// 2D mode; nothing told the display "no 3D" (HDMI_Video_Format 0), as Hades does when a half layout that it told
// ends. DRMStereo.h's NextInfoFrameStep() with the output leaving such a mode, every other case as before; and in
// the source, WinSystemGbm.cpp's PrepareStereoInfoFrame() asking it so. Built with -DOLD_RULE it asks without
// saying that the output leaves the mode (as 1.2.3), which must fail.
#include "windowing/gbm/drm/DRMStereo.h"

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
bool Has(const std::string& t, const std::string& w)
{
  return t.find(w) != std::string::npos;
}
namespace S = KODI::WINDOWING::GBM::STEREO;
S::InfoFrameStep Step(S::Layout held, bool holdsNo, S::Layout wanted, bool tells, bool refused, bool leaves)
{
#ifdef OLD_RULE
  (void)leaves;
  return S::NextInfoFrameStep(held, holdsNo, wanted, tells, refused);
#else
  return S::NextInfoFrameStep(held, holdsNo, wanted, tells, refused, leaves);
#endif
}
} // namespace

int main()
{
  using L = S::Layout;
  using T = S::InfoFrameStep;
  // Leaving frame packing for a 2D mode that the driver tells nothing of: "no 3D"
  check(Step(L::NONE, false, L::NONE, false, false, true) == T::GIVE_NO_LAYOUT,
        "frame packing to 1080p or 2160p60: the display is told \"no 3D\"");
  // ... but not where the driver tells the display itself (2160p at 24 to 30 Hz, its HDMI VIC), nor where the
  // driver did not take "no 3D" before
  check(Step(L::NONE, false, L::NONE, true, false, true) == T::LEAVE, "to 2160p24 the driver tells: nothing given");
  check(Step(L::NONE, false, L::NONE, false, true, true) == T::LEAVE, "\"no 3D\" refused before: nothing given");
  // ... and once given, it stays, as after a half layout
  check(Step(L::NONE, true, L::NONE, false, false, false) == T::LEAVE, "\"no 3D\" held: it stays in the 2D modes after");
  check(Step(L::NONE, true, L::NONE, true, false, false) == T::TAKE_AWAY, "\"no 3D\" held, frame packing again: taken away");
  // Every case of before is the same where the output leaves no 3D mode
  const L layouts[] = {L::NONE, L::TOP_AND_BOTTOM, L::SIDE_BY_SIDE_HALF, L::FRAME_PACKING};
  int same = 0, all = 0;
  for (const L held : layouts)
    for (const bool holdsNo : {false, true})
      for (const L wanted : layouts)
        for (const bool tells : {false, true})
          for (const bool refused : {false, true})
          {
            ++all;
            same += S::NextInfoFrameStep(held, holdsNo, wanted, tells, refused, false) ==
                    S::NextInfoFrameStep(held, holdsNo, wanted, tells, refused);
          }
  check(same == all, "without leaving a 3D mode, " + std::to_string(all) + " cases as before: " +
                         std::to_string(same));
  // Leaving a 3D mode for one with a half layout told from here: the layout, as before
  check(Step(L::NONE, false, L::SIDE_BY_SIDE_HALF, false, false, true) == T::GIVE_LAYOUT,
        "frame packing to side by side told from here: the layout");

  const std::string w = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  check(Has(w, "  const bool leaving = m_stereoLayout != STEREO::Layout::NONE;\n"
               "  if (!split && !m_stereoInfoFrame.IsValid() && !leaving)\n    return;"),
        "PrepareStereoInfoFrame(): the 2D mode after a 3D layout's mode is not skipped");
  check(Has(w, "!connector->SupportsProperty(\"NV_HDMI_VSIF_METADATA\")"),
        "... only where the driver takes the InfoFrame from Kodi (nvidia-drm)");
  check(Has(w, "  const bool leavesLayoutMode = leaving && plain;\n") &&
            Has(w, "                                m_stereoInfoFrameNoEnd, leavesLayoutMode);") &&
            Has(w, "m_stereoInfoFrameNoEnd,\n                                     leavesLayoutMode);"),
        "both askings of NextInfoFrameStep() say it");
  std::printf("%s (%d failed)\n", failures ? "FP-EXIT FAILED" : "FP-EXIT PASSED", failures);
  return failures != 0;
}
