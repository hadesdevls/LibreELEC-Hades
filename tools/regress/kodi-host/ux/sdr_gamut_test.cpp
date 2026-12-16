/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// sdr_gamut_test: an SDR video in the gamut that "SDR videos: gamut of the output" asks for
// (videoscreen.hadessdrgamut, KODI::UTILS::SDRWIDE of utils/SdrWide.h), and the conversion that Kodi's shaders draw it
// into that container with (CConvertMatrix of ConversionMatrix.cpp, with the exponent of
// SDRWIDE::ConversionAloneGamma() that YUV2RGBShaderGLES takes): which pictures it is about, which container each value
// asks for, when it is refused, and that the video is converted as the GUI over it is (ITU-R BT.2087 case #1: BT.1886's
// 2.40 on both sides), so that a colour of the video and the same colour of a subtitle stay the same, and grey stays the
// code it is. Prints PASSED last.

#include "cores/VideoPlayer/VideoRenderers/VideoShaders/ConversionMatrix.h"
#include "utils/SdrWide.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace S = KODI::UTILS::SDRWIDE;

namespace
{
int g_fails = 0;

void Check(bool ok, const char* what)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_fails;
}

// a colour of an SDR video (the non-linear signal of its primaries, 0 to 1) as Kodi's shaders draw it into the
// primaries dst: to linear light by the exponent, the matrix of the primaries, back by the same exponent (the
// conversion alone of YUV2RGBShaderGLES: m_gammaSrc and m_gammaDstInv)
std::array<double, 3> Drawn(const std::array<double, 3>& c, AVColorPrimaries src, AVColorPrimaries dst, double* gamma)
{
  CConvertMatrix m;
  m.SetSourceColorPrimaries(src).SetDestinationColorPrimaries(dst);
  const Matrix3 prim = m.GetPrimMat(); // (by columns, for glUniformMatrix3fv: GetPrimMat() transposes it)
  const double g = S::ConversionAloneGamma(dst, m.GetGammaSrc());
  if (gamma)
    *gamma = g;
  std::array<double, 3> lin{};
  for (int i = 0; i < 3; ++i)
    lin[i] = std::pow(std::max(c[i], 0.0), g);
  std::array<double, 3> out{};
  for (int r = 0; r < 3; ++r)
  {
    double v = 0;
    for (int k = 0; k < 3; ++k)
      v += prim[k][r] * lin[k];
    out[r] = std::pow(std::max(v, 0.0), 1.0 / g);
  }
  return out;
}

double MaxDiff(const std::array<double, 3>& a, const std::array<double, 3>& b)
{
  double d = 0;
  for (int i = 0; i < 3; ++i)
    d = std::max(d, std::fabs(a[i] - b[i]));
  return d;
}
} // namespace

int main()
{
  // which pictures: an SDR one of any primaries; never PQ or HLG (HDR mapped to SDR has its own setting)
  Check(S::PlainCandidate(AVCOL_TRC_BT709) && S::PlainCandidate(AVCOL_TRC_BT2020_10) &&
            S::PlainCandidate(AVCOL_TRC_SMPTE170M) && S::PlainCandidate(AVCOL_TRC_UNSPECIFIED),
        "an SDR video is a picture of the setting, whatever its transfer of SDR");
  Check(!S::PlainCandidate(AVCOL_TRC_SMPTE2084) && !S::PlainCandidate(AVCOL_TRC_ARIB_STD_B67),
        "PQ and HLG are not: HDR mapped to SDR is videoscreen.hadessdrhdrgamut's");
  // which container each value asks for
  Check(S::PlainContainerOfSetting(0) == S::Container::BT709 && S::PlainContainerOfSetting(1) == S::Container::BT2020,
        "0: BT.709, as Kodi sends SDR (the default); 1: BT.2020");
  Check(S::PlainContainerOfSetting(2) == S::Container::BT709 && S::PlainContainerOfSetting(-1) == S::Container::BT709,
        "any other value: BT.709 (DCI-P3 is not offered for SDR videos)");
  // when it is refused: as an HDR picture mapped to SDR is (the facts that SdrVideoContainer() asks with)
  S::Facts f;
  f.setting = true;
  f.mapped = true;
  f.container = S::Container::BT2020;
  f.display = true;
  f.driver = true;
  Check(S::Check(f) == S::Why::NONE, "BT.2020, with the display and the driver taking it: it goes out in BT.2020");
  S::Facts g = f;
  g.display = false;
  Check(S::Check(g) == S::Why::DISPLAY, "a display whose EDID does not declare BT.2020: BT.709, said");
  g = f;
  g.driver = false;
  Check(S::Check(g) == S::Why::DRIVER, "a connector without BT2020_RGB: BT.709, said");
  g = f;
  g.nativeDV = true;
  Check(S::Check(g) == S::Why::DOLBY_VISION, "native Dolby Vision holds the output: BT.709");
  g = f;
  g.stereo = true;
  Check(S::Check(g) == S::Why::STEREO, "a 3D mode that puts both eyes into one picture: BT.709");
  // the exponent of a conversion alone: BT.1886's into a wide container, the source's elsewhere (as before)
  Check(S::ConversionAloneGamma(AVCOL_PRI_BT2020, 2.2) == 2.4 && S::ConversionAloneGamma(AVCOL_PRI_SMPTE432, 2.2) == 2.4,
        "into BT.2020 or DCI-P3 (D65): 2.40 on both sides, whatever the source");
  Check(S::ConversionAloneGamma(AVCOL_PRI_BT709, 2.4) == 2.4 && S::ConversionAloneGamma(AVCOL_PRI_BT709, 2.2) == 2.2,
        "into BT.709 (an SDR video of BT.2020 drawn as Kodi draws it, or of BT.601): the source's, as before");

  // the conversion of the video is the GUI's: the matrix of BT.2087 and the same exponent
  double gamma = 0;
  Drawn({0.5, 0.5, 0.5}, AVCOL_PRI_BT709, AVCOL_PRI_BT2020, &gamma);
  Check(gamma == S::BT1886_GAMMA, "a BT.709 video into BT.2020 is taken to linear light by BT.1886's 2.40");
  {
    CConvertMatrix m;
    m.SetSourceColorPrimaries(AVCOL_PRI_BT709).SetDestinationColorPrimaries(AVCOL_PRI_BT2020);
    const Matrix3 prim = m.GetPrimMat();
    double d = 0;
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c)
        d = std::max(d, std::fabs(prim[c][r] - S::BT709_TO_BT2020[r][c]));
    char line[160];
    std::snprintf(line, sizeof(line),
                  "Kodi's matrix of BT.709 to BT.2020 is BT.2087's, which the GUI is converted with (largest "
                  "difference %.2g)",
                  d);
    Check(d < 1e-4, line);
  }
  const std::array<std::array<double, 3>, 8> colours{{{1, 0, 0},
                                                      {0, 1, 0},
                                                      {0, 0, 1},
                                                      {1, 1, 0},
                                                      {0.8, 0.3, 0.1},
                                                      {0.2, 0.6, 0.9},
                                                      {0.05, 0.1, 0.02},
                                                      {0.9, 0.85, 0.2}}};
  double worst = 0, worstOld = 0;
  for (const auto& c : colours)
  {
    worst = std::max(worst, MaxDiff(Drawn(c, AVCOL_PRI_BT709, AVCOL_PRI_BT2020, nullptr),
                                    S::ToContainer(c, S::Container::BT2020)));
    // (what the shaders drew with the source's 2.2 on both sides, as a conversion alone did before)
    CConvertMatrix m;
    m.SetSourceColorPrimaries(AVCOL_PRI_BT709).SetDestinationColorPrimaries(AVCOL_PRI_BT2020);
    const Matrix3 prim = m.GetPrimMat();
    const double old = m.GetGammaSrc();
    std::array<double, 3> o{};
    for (int r = 0; r < 3; ++r)
    {
      double v = 0;
      for (int k = 0; k < 3; ++k)
        v += prim[k][r] * std::pow(c[k], old);
      o[r] = std::pow(std::max(v, 0.0), 1.0 / old);
    }
    worstOld = std::max(worstOld, MaxDiff(o, S::ToContainer(c, S::Container::BT2020)));
  }
  char line[200];
  std::snprintf(line, sizeof(line),
                "each colour of the video lands where the same colour of the GUI does (largest difference %.2g of "
                "full scale; with the 2.2 of before %.2g)",
                worst, worstOld);
  Check(worst < 2e-4 && worstOld > 2e-3, line);
  double grey = 0;
  for (double v = 0; v <= 1.0; v += 1.0 / 255)
    grey = std::max(grey, MaxDiff(Drawn({v, v, v}, AVCOL_PRI_BT709, AVCOL_PRI_BT2020, nullptr), {v, v, v}));
  std::snprintf(line, sizeof(line), "every grey stays the code it is (largest difference %.2g of full scale)", grey);
  Check(grey < 1e-4, line);

  std::printf("%s\n", g_fails ? "FAILED" : "PASSED");
  return g_fails ? 1 : 0;
}
