/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  sdrashdr10_test.cpp: SdrAsHdr10.h (videoscreen.hadessdrashdr10): the values of the setting and the expansion of
 *  dvbridge_graphics.h that each one is, when an SDR video may be sent in HDR10 (Check(), every combination of what
 *  it asks against the order written here; nothing but off is asked of the setting off), the peak its curve goes
 *  towards (PeakOf()) and the static metadata that the display is told (MetadataOf(), every white from 0 to 400 % by
 *  every top, against the values written here: never below the menus' own, never a maximum below MaxCLL). Prints FAIL
 *  lines and SDRASHDR10-TEST PASSED or FAILED last.
 */

#include "SdrAsHdr10.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using KODI::WINDOWING::GBM::CHdr10Menus;
using KODI::WINDOWING::GBM::CSdrAsHdr10;
using Why = CSdrAsHdr10::Why;

static int fails = 0;
static int checks = 0;

#define CHECK(cond, ...) \
  do \
  { \
    checks++; \
    if (!(cond)) \
    { \
      fails++; \
      std::printf("FAIL (line %d): ", __LINE__); \
      std::printf(__VA_ARGS__); \
      std::printf("\n"); \
    } \
  } while (0)

int main()
{
  // ---- the setting's values: anything else is off
  for (int v = -3; v <= 9; ++v)
  {
    const auto mode = CSdrAsHdr10::ModeOf(v);
    const int want = v >= 1 && v <= 3 ? v : 0;
    CHECK(static_cast<int>(mode) == want, "value %d of the setting is mode %d", v, static_cast<int>(mode));
    CHECK(CSdrAsHdr10::ExpansionOf(mode) == (want == 2 ? 1 : want == 3 ? 2 : 0), "the expansion of value %d is %d", v,
          CSdrAsHdr10::ExpansionOf(mode));
  }

  // ---- Check(): every combination, the first reason in the order written here
  for (int mode = 0; mode <= 3; ++mode)
    for (int bits = 0; bits < 32; ++bits)
    {
      CSdrAsHdr10::State s;
      s.mode = CSdrAsHdr10::ModeOf(mode);
      s.hdrOn = bits & 1;
      s.asSdr = bits & 2;
      s.stereo = bits & 4;
      s.display = bits & 8;
      s.gles3 = bits & 16;
      const std::vector<std::pair<bool, Why>> order = {
          {mode == 0, Why::SETTING}, {!s.hdrOn, Why::HDR_OFF},   {s.asSdr, Why::AS_SDR},
          {s.stereo, Why::STEREO},   {!s.display, Why::DISPLAY}, {!s.gles3, Why::SHADER},
      };
      Why want = Why::NONE;
      for (const auto& [holds, why] : order)
        if (holds)
        {
          want = why;
          break;
        }
      CHECK(CSdrAsHdr10::Check(s) == want, "mode %d, bits %d: \"%s\", not \"%s\"", mode, bits,
            CSdrAsHdr10::Text(CSdrAsHdr10::Check(s)), CSdrAsHdr10::Text(want));
    }
  CHECK(CSdrAsHdr10::Check({}) == Why::SETTING, "nothing known: the setting is off");

  // ---- the peak: by hand first, then the display's, then that of most HDR10; never above PQ's
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  struct
  {
    double hand, declared, want;
  } const peaks[] = {{0, 0, 1000},        {0, 603, 603},      {800, 603, 800}, {800, 0, 800},      {-5, 603, 603},
                     {-5, -1, 1000},      {nan, 700, 700},    {nan, nan, 1000}, {inf, 450, 450},   {0, inf, 1000},
                     {20000, 0, 10000},   {0, 12000, 10000},  {0, 1.0, 1.0}};
  for (const auto& p : peaks)
    CHECK(CSdrAsHdr10::PeakOf(p.hand, p.declared) == p.want, "the peak of %g by hand and %g declared is %g, not %g",
          p.hand, p.declared, CSdrAsHdr10::PeakOf(p.hand, p.declared), p.want);

  // ---- the metadata
  int below = 0, menus = 0, up = 0, colours = 0;
  for (int white = 0; white <= 400; ++white)
  {
    const auto base = CHdr10Menus::MetadataOf(white);
    for (const double top : {0.0, 50.0, 203.0, 420.4, 1000.0, 1237.6, 4000.0, 10000.0, 20000.0, nan, inf, -3.0})
    {
      const auto m = CSdrAsHdr10::MetadataOf(white, top);
      const bool raised = std::isfinite(top) && top > base.maxCll;
      const int want = raised ? static_cast<int>(std::lround(std::fmin(top, 10000.0))) : base.maxCll;
      up += m.maxCll != want || m.maxFall != want || m.maxLuminance != (raised && want > base.maxLuminance
                                                                            ? want
                                                                            : base.maxLuminance);
      below += m.maxLuminance < m.maxCll || m.maxCll < base.maxCll || m.maxCll < m.maxFall;
      menus += !raised && (m.maxCll != base.maxCll || m.maxFall != base.maxFall);
      colours += m.primaries != base.primaries || m.whitePoint != base.whitePoint ||
                 m.minLuminance != base.minLuminance;
    }
  }
  CHECK(up == 0, "%d metadata do not say the top of the picture", up);
  CHECK(below == 0, "%d metadata say less than the picture has", below);
  CHECK(menus == 0, "%d metadata of a picture as it was mastered are not the menus'", menus);
  CHECK(colours == 0, "%d metadata have other primaries, white point or black than the menus'", colours);
  const auto m = CSdrAsHdr10::MetadataOf(100, 420.4);
  CHECK(m.maxLuminance == 420 && m.maxCll == 420 && m.maxFall == 420 && m.primaries[0][0] == 32000 &&
            m.primaries[0][1] == 16500,
        "white 203 cd/m2 taken up to 420.4: maximum %d, MaxCLL %d, MaxFALL %d", m.maxLuminance, m.maxCll, m.maxFall);

  // ---- every reason has words
  for (const Why w : {Why::NONE, Why::SETTING, Why::HDR_OFF, Why::AS_SDR, Why::STEREO, Why::DISPLAY, Why::SHADER})
    CHECK(std::string(CSdrAsHdr10::Text(w)).size() > 3, "reason %d has no words", static_cast<int>(w));

  std::printf("%d checks\nSDRASHDR10-TEST %s\n", checks, fails ? "FAILED" : "PASSED");
  return fails ? 1 : 0;
}
