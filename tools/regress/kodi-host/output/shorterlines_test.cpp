// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades: modes with shorter lines (windowing/gbm/drm/ShorterLines.h): which modes have them, that the picture, the rate
// and everything that is not the line stay as they were, and that the result is the line of 30 and 60 Hz, which those
// adapters show. Prints FAIL lines, and SHORTERLINES-TEST PASSED or FAILED last.
#include "drm/ShorterLines.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace SL = KODI::WINDOWING::GBM::SHORTER_LINES;

namespace
{
int fails = 0, checks = 0;

void Check(bool ok, const std::string& text)
{
  ++checks;
  if (ok)
    return;
  ++fails;
  std::printf("FAIL: %s\n", text.c_str());
}

// (drmModeModeInfo of xf86drmMode.h, with its own types)
struct Mode
{
  uint32_t clock;
  uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
  uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
  uint32_t vrefresh;
  uint32_t flags;
  uint32_t type;
  char name[32];
};

Mode Of(uint32_t clock, int w, int ss, int se, int ht, int h, int vs, int ve, int vt, uint32_t hz, uint32_t flags = 5)
{
  Mode m{clock, static_cast<uint16_t>(w), static_cast<uint16_t>(ss), static_cast<uint16_t>(se), static_cast<uint16_t>(ht), 0,
         static_cast<uint16_t>(h), static_cast<uint16_t>(vs), static_cast<uint16_t>(ve), static_cast<uint16_t>(vt), 0, hz, flags,
         0x40, {}};
  std::snprintf(m.name, sizeof(m.name), "%dx%d", w, h);
  return m;
}

double Rate(const Mode& m) { return m.clock * 1000.0 / (static_cast<double>(m.htotal) * m.vtotal); }

struct Case
{
  const char* what;
  Mode mode;
  int total; //!< of the mode with shorter lines; 0: it has none
  uint32_t clock;
};

const Mode UHD24 = Of(297000, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250, 24);
} // namespace

int main()
{
  const Case cases[] = {
      {"3840x2160 at 24", UHD24, 4400, 237600},
      {"3840x2160 at 23.976", Of(296703, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250, 24), 4400, 237362},
      {"3840x2160 at 25", Of(297000, 3840, 4896, 4984, 5280, 2160, 2168, 2178, 2250, 25), 4400, 247500},
      {"3840x2160 at 50", Of(594000, 3840, 4896, 4984, 5280, 2160, 2168, 2178, 2250, 50), 4400, 495000},
      {"3840x2160 at 30", Of(297000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, 30), 0, 0},
      {"3840x2160 at 60", Of(594000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, 60), 0, 0},
      {"4096x2160 at 24", Of(297000, 4096, 5116, 5204, 5500, 2160, 2168, 2178, 2250, 24), 4400, 237600},
      {"4096x2160 at 25", Of(297000, 4096, 5064, 5152, 5280, 2160, 2168, 2178, 2250, 25), 4400, 247500},
      {"4096x2160 at 60", Of(594000, 4096, 4184, 4272, 4400, 2160, 2168, 2178, 2250, 60), 0, 0},
      {"1920x1080 at 24", Of(74250, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 1125, 24), 2200, 59400},
      {"1920x1080 at 23.976", Of(74176, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 1125, 24), 2200, 59341},
      {"1920x1080 at 25, which those adapters show", Of(74250, 1920, 2448, 2492, 2640, 1080, 1084, 1089, 1125, 25), 0, 0},
      {"1920x1080 at 50, which those adapters show", Of(148500, 1920, 2448, 2492, 2640, 1080, 1084, 1089, 1125, 50), 0, 0},
      {"1920x1080 at 60", Of(148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, 60), 0, 0},
      {"1280x720 at 24, of another size", Of(59400, 1280, 3040, 3080, 3300, 720, 725, 730, 750, 24), 0, 0},
      {"3840x2160 at 24 with other lines above and below", Of(297000, 3840, 5116, 5204, 5500, 2160, 2163, 2168, 2222, 24), 0, 0},
      {"1920x1080 interlaced at 50 (2304 pixels a line)", Of(72000, 1920, 1952, 2120, 2304, 1080, 1126, 1136, 1250, 50, 0x19), 0, 0},
  };
  for (const Case& c : cases)
  {
    const auto got = SL::Of(c.mode);
    const std::string what = c.what;
    Check(got.has_value() == (c.total != 0), what + (c.total ? ": it has shorter lines" : ": as it is"));
    if (!got || !c.total)
      continue;
    Check(got->htotal == c.total && got->clock == c.clock,
          what + ": " + std::to_string(got->htotal) + " pixels a line at " + std::to_string(got->clock) + " kHz");
    Check(std::abs(Rate(*got) / Rate(c.mode) - 1) < 7e-6, what + ": the same number of pictures a second");
    Check(got->hdisplay == c.mode.hdisplay && got->vdisplay == c.mode.vdisplay && got->vsync_start == c.mode.vsync_start &&
              got->vsync_end == c.mode.vsync_end && got->vtotal == c.mode.vtotal && got->vrefresh == c.mode.vrefresh &&
              got->flags == c.mode.flags && got->type == c.mode.type && !std::strcmp(got->name, c.mode.name),
          what + ": the picture and the rest as they were");
    Check(got->hsync_start > got->hdisplay && got->hsync_end > got->hsync_start && got->htotal > got->hsync_end,
          what + ": the sync is in the pause");
    // (the pause and the sync of the mode of 30 or 60 Hz of that size)
    const int two = c.mode.vdisplay == 2160 ? 2 : 1;
    Check(got->hsync_end - got->hsync_start == 44 * two, what + ": the sync of 30 and 60 Hz");
    Check(!SL::Of(*got).has_value(), what + ": those with shorter lines have none shorter");
  }

  Check(SL::Offers("DP", false), "offered on DisplayPort");
  Check(!SL::Offers("DP", true), "not where the graphics card drives that connector as HDMI itself");
  for (const char* type : {"HDMI-A", "HDMI-B", "eDP", "DVI-D", "VGA", "Virtual", ""})
    Check(!SL::Offers(type, false), std::string("not on ") + type);

  // what is no plain mode is left alone
  Mode m = UHD24;
  m.flags |= 1u << 4;
  Check(!SL::Of(m), "interlaced: as it is");
  m = UHD24;
  m.flags |= 1u << 5;
  Check(!SL::Of(m), "double scan: as it is");
  for (uint32_t layout = 1; layout < 32; ++layout)
  {
    m = UHD24;
    m.flags |= layout << 14;
    Check(!SL::Of(m), "3D layout " + std::to_string(layout) + ": as it is");
  }
  m = UHD24;
  m.hskew = 1;
  Check(!SL::Of(m), "with skew: as it is");
  m = UHD24;
  m.vscan = 2;
  Check(!SL::Of(m), "each line twice: as it is");
  m = UHD24;
  m.clock = 0;
  Check(!SL::Of(m), "with no clock: nothing");
  // the aspect ratio of a mode of CTA-861 does not go with one that is none
  for (uint32_t aspect = 1; aspect <= 4; ++aspect)
  {
    m = UHD24;
    m.flags |= aspect << 19;
    const auto got = SL::Of(m);
    Check(got && got->flags == UHD24.flags, "aspect ratio " + std::to_string(aspect) + ": it is not said");
  }
  // where the line begins: one pixel more than what is left as it is
  m = Of(74250, 1920, 2448, 2492, 1920 + SL::LONGEST_LEFT, 1080, 1084, 1089, 1125, 25);
  Check(!SL::Of(m), "a pause of 720 pixels: as it is");
  ++m.htotal;
  Check(SL::Of(m).has_value(), "a pause of 721: shorter");

  std::printf("SHORTERLINES-TEST %s (%d checks%s)\n", fails ? "FAILED" : "PASSED", checks,
              fails ? (", " + std::to_string(fails) + " failed").c_str() : "");
  return fails ? 1 : 0;
}
