// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// guidepth_test.cpp (1.3, point 65: "the OSD does not respect the depth setting in Kodi"): the shift of the
// interface over a 3D video (STEREO_OUTPUT::GuiDepthOverVideo() of the tree) follows "Stereoscopic 3D effect strength"
// (lookandfeel.stereostrength): at 0 none, as the setting's help says its zero does; at its default (5) and above,
// the whole shift, as before; in between, that share. And, in the source of the tree, that
// CGraphicContext::UpdateCameraPosition() gives it the setting's value.
// Built with -DOLD_RULE the shift is the same at any strength, as before, which must fail.
// Prints FAIL lines, then "GUI-DEPTH PASSED|FAILED (<n> failed)".
#include "guilib/StereoOutputChoice.h"

#include <cmath>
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
float Shift(float pixels, int strength)
{
#ifdef OLD_RULE
  (void)strength;
  return pixels;
#else
  return KODI::GUILIB::STEREO_OUTPUT::GuiDepthOverVideo(pixels, strength);
#endif
}
} // namespace

int main()
{
  // (a shift of 19.2 pixels: 2 % of a 1920 picture, half to each eye: the most CPlanner gives)
  const float most = 19.2f;
  check(Shift(most, 0) == 0.0f, "strength 0: the interface is not brought forward over the video");
  for (int s = 1; s < 5; ++s)
    check(std::fabs(Shift(most, s) - most * s / 5.0f) < 1e-5f,
          "strength " + std::to_string(s) + ": " + std::to_string(s) + "/5 of the shift");
  for (int s = 5; s <= 10; ++s)
    check(Shift(most, s) == most, "strength " + std::to_string(s) + " (the default 5 and above): the whole shift, as before");
  check(Shift(0.0f, 3) == 0.0f && Shift(-4.0f, 5) == -4.0f, "nothing measured: nothing; the sign kept");

  std::ifstream in(std::string(KODI_TREE) + "/xbmc/windowing/GraphicContext.cpp");
  std::stringstream s;
  s << in.rdbuf();
  const std::string gc = s.str();
  check(gc.find("KODI::GUILIB::STEREO_OUTPUT::GuiDepthOverVideo(m_guiDepthOverVideo, strength)") !=
                std::string::npos &&
            gc.find("float scaleX = static_cast<float>(strength) * scaleRes;") != std::string::npos,
        "UpdateCameraPosition() gives it the strength that the skin's depth is scaled by");

  if (failures)
    std::printf("GUI-DEPTH FAILED (%d failed)\n", failures);
  else
    std::printf("GUI-DEPTH PASSED\n");
  return failures ? 1 : 0;
}
