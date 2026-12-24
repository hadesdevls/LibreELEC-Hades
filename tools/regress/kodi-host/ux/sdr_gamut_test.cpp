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

// Exercise the shader's actual format selection without creating a GL context.
#include "shader_format.h"
struct BaseYUV2RGBGLSLShader
{
  int m_width{3840};
  int m_height{2160};
  EShaderFormat m_format{SHADER_NONE};
  CConvertMatrix m_convMatrix;
  float m_chromaCodes{0.0f};

  void SetColParams(AVColorSpace space, int bits, bool limited, int textureBits);
};
#include "set_col_params.h"

// Compare sampled texture values with the independent digital Y'CbCr equations.
// Work before clipping. Even the small errors near gray matter after quantization.
void CheckCodeValues()
{
  BaseYUV2RGBGLSLShader shader;
  double worst = 0.0;
  unsigned int cases = 0;
  unsigned int otherCodes = 0;
  for (const int depth : {10, 12})
  {
    const int step = 1 << (depth - 8);
    const int maxCode = (1 << depth) - 1;
    const int neutral = 128 * step;
    const double high = (1 << (16 - depth)) / 65535.0;
    constexpr double low = 1.0 / 65535.0;
    for (const auto space : {AVCOL_SPC_BT470BG, AVCOL_SPC_BT709, AVCOL_SPC_BT2020_NCL})
    {
      const double kr = space == AVCOL_SPC_BT709 ? .2126 : space == AVCOL_SPC_BT470BG ? .299 : .2627;
      const double kb = space == AVCOL_SPC_BT709 ? .0722 : space == AVCOL_SPC_BT470BG ? .114 : .0593;
      for (const bool limited : {true, false})
      {
        const int black = limited ? 16 * step : 0;
        const int yRange = limited ? 219 * step : maxCode;
        const int cRange = limited ? 224 * step : maxCode;
        for (const bool dstLimited : {true, false})
        {
          auto checkFormat = [&](EShaderFormat format, int textureBits, double sample)
          {
            shader.m_format = format;
            shader.SetColParams(space, depth, limited, textureBits);
            // (what the edges of the chroma are told by: one code of 8 bits, as the texture gives it)
            if (!(std::fabs(shader.m_chromaCodes * sample * step - 1.0) < .005))
              ++otherCodes;
            const Matrix4 m = shader.m_convMatrix.SetDestinationLimitedRange(dstLimited).GetYuvMat();
            double peak = 0.0;
            auto checkPixel = [&](int y, int cb, int cr)
            {
              const double luma = static_cast<double>(y - black) / yRange;
              const double red = luma + 2 * (1 - kr) * (cr - neutral) / cRange;
              const double blue = luma + 2 * (1 - kb) * (cb - neutral) / cRange;
              const double rgb[] = {red, (luma - kr * red - kb * blue) / (1 - kr - kb), blue};
              for (int i = 0; i < 3; ++i)
              {
                const double value = m[0][i] * (y * sample) + m[1][i] * (cb * sample) +
                                     m[2][i] * (cr * sample) + m[3][i];
                const double expected = dstLimited ? 64 + 876 * rgb[i] : 1023 * rgb[i];
                const double error = std::fabs(1023 * value - expected);
                peak = std::isfinite(error) ? std::max(peak, error) : 1e9;
              }
            };
            for (int y = 0; y <= maxCode; ++y)
              checkPixel(y, neutral, neutral);
            for (int c : {0, neutral - 1, neutral + 1, maxCode})
            {
              checkPixel(neutral, c, neutral);
              checkPixel(neutral, neutral, c);
              checkPixel(neutral, c, maxCode - c);
            }
            if (peak > .002)
              std::printf("format %d depth %d texture %d space %d limited %d to %d error %.8g\n",
                          format, depth, textureBits, space, limited, dstLimited, peak);
            worst = std::max(worst, peak);
            ++cases;
          };

          // Same depth and textureBits, different storage. Reuse the same matrix in both directions.
          checkFormat(SHADER_NV12_RRG, 8, high);
          if (depth == 10)
          {
            checkFormat(SHADER_Y410, 8, 1.0 / maxCode);
            checkFormat(SHADER_NV12_RRG, 8, high);
          }
          else
            checkFormat(SHADER_Y412, 8, high);
          checkFormat(SHADER_Y210, 8, high);
          checkFormat(SHADER_NV12_RRG, depth, low);
          checkFormat(depth == 10 ? SHADER_YV12_10 : SHADER_YV12_12, depth, low);
        }
      }
    }
  }
  std::printf("%u shader configurations, worst error %.8g in 10-bit RGB levels\n", cases, worst);
  Check(cases == 132 && worst <= .002, "GLES preserves 10-bit and 12-bit sample values");
  Check(otherCodes == 0, "the edges of the chroma are told by codes of 8 bits, wherever the samples are in the texture");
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
  CheckCodeValues();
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
