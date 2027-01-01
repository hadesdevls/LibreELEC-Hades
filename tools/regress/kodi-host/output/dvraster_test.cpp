// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY: native Dolby Vision at 1920x1080 (videoscreen.hadesdv1080): the sizes that it may go
// out in (DVPlaybackPolicy.h, DVBRIDGE::Rasters), the mode that a video gets (CResolutionUtils, its two functions
// out of Resolution.cpp, asked of random lists of modes and compared with the rule written here on its own), where
// the picture goes in a window of that size (DVViewGeometry.h), and the file of the answers (DVTrial.h). And the timing
// of that mode, which i915 and amdgpu take only where it has a CTA VIC (CtaTiming.h, CResolutionUtils::TakeDVTiming()).
#include "CtaTiming.h"
#include "DVTrial.h"
#include "DVViewGeometry.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"

#include <cstdio>
#include <random>
#include <string>
#include <vector>

using DVBRIDGE::Rasters;
namespace TRIAL = KODI::WINDOWING::GBM::DV_TRIAL;

static int g_checks, g_failed;
static bool Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok && ++g_failed <= 20)
    std::printf("FAIL: %s\n", what.c_str());
  return ok;
}

// ---- what the two functions of Resolution.cpp use of Kodi
using RESOLUTION = int;
constexpr int RES_INVALID = -1, LOGINFO = 1;
constexpr unsigned D3DPRESENTFLAG_INTERLACED = 1, D3DPRESENTFLAG_MODE3DSBS = 2, D3DPRESENTFLAG_MODE3DTB = 4;
struct RESOLUTION_INFO
{
  int iScreenWidth = 0, iScreenHeight = 0;
  float fRefreshRate = 0;
  unsigned dwFlags = 0;
  std::string strMode;
  bool cta = true; // what the driver says of its timing
};
static std::vector<RESOLUTION_INFO> g_modes; // the display's
static std::vector<int> g_white; // the whitelist
static Rasters g_rasters;
static bool g_takes60;
static std::vector<std::string> g_log;
struct CVariant
{
  std::string s;
  std::string asString() const { return s; }
};
struct CLog
{
  template<class... A>
  static void Log(int, const char* format, A&&...)
  {
    g_log.emplace_back(format);
  }
};
struct Gfx
{
  RESOLUTION_INFO GetResInfo(int r) const
  {
    return r < 0 || r >= static_cast<int>(g_modes.size()) ? RESOLUTION_INFO() : g_modes[r];
  }
  void GetAllowedResolutions(std::vector<int>& all) const
  {
    for (size_t i = 0; i < g_modes.size(); ++i)
      all.push_back(static_cast<int>(i));
  }
};
struct CSettings
{
  static constexpr const char* SETTING_VIDEOSCREEN_WHITELIST = "videoscreen.whitelist";
  std::vector<CVariant> GetList(const char*) const
  {
    std::vector<CVariant> list;
    for (const int i : g_white)
      list.push_back({std::to_string(i)});
    return list;
  }
};
struct CServiceBroker
{
  static CServiceBroker* GetWinSystem() { static CServiceBroker b; return &b; }
  static CServiceBroker* GetSettingsComponent() { return GetWinSystem(); }
  Gfx& GetGfxContext() { static Gfx g; return g; }
  CSettings* GetSettings() { static CSettings s; return &s; }
  bool TakesDVTiming(const RESOLUTION_INFO& res) const { return res.cta; }
};
struct CDisplaySettings
{
  static CDisplaySettings& GetInstance() { static CDisplaySettings d; return d; }
  int GetResFromString(const std::string& s) const { return std::stoi(s); }
};
struct MathUtils
{
  static bool FloatEquals(float a, float b, float d) { return std::fabs(a - b) < d; }
};
Rasters DVBRIDGE::RastersNow() { return g_rasters; }
bool DVBRIDGE::DisplayTakesRate(double refresh)
{
  return g_takes60 || !DVBRIDGE::TransportRateNeeds2160p60(refresh);
}
struct CResolutionUtils
{
  static bool IsDVTransportResolution(RESOLUTION);
  static bool FindDVTransportResolution(float, bool, RESOLUTION&);
  static void TakeDVTiming(RESOLUTION&);
};
#include "dvraster_methods.inc"

static const float RATES[] = {23.976025f, 24, 25, 29.97003f, 30, 50, 59.94006f, 60, 100, 119.88f, 120, 47.952047f, 48};
constexpr int ALL_RATES = 13;
static const int SIZES[][2] = {{3840, 2160}, {1920, 1080}, {4096, 2160}, {1280, 720}, {1920, 1200}, {2560, 1440}};

// (none at 47.952 and 48 Hz, where a mode of the display may be, as those of 3.0 that Kodi makes are)
static bool CtaRate(float hz) { return hz < 60.5f && (hz < 47 || hz > 49); }
// what the rule says: the size carries native output with these rasters
static bool Sized(int w, int h, Rasters r)
{
  return (w == 3840 && h == 2160 && r != Rasters::ONLY_1080) || (w == 1920 && h == 1080 && r != Rasters::ONLY_2160);
}
static bool Carries(const RESOLUTION_INFO& m, Rasters r)
{
  return m.dwFlags == 0 && CtaRate(m.fRefreshRate) && Sized(m.iScreenWidth, m.iScreenHeight, r);
}

// a mode as the kernel gives it (drmModeModeInfo)
struct Mode
{
  uint32_t clock;
  uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew, vdisplay, vsync_start, vsync_end, vtotal, vscan;
  uint32_t flags;
};

static void Timings()
{
  // (as modetest prints them: 60 and 59.94 Hz, 24 and 23.976 Hz as NVIDIA and as Intel round it, 25 and 50 Hz)
  const Mode uhd60{594000, 3840, 4016, 4104, 4400, 0, 2160, 2168, 2178, 2250, 0, 5};
  const Mode uhd24{297000, 3840, 5116, 5204, 5500, 0, 2160, 2168, 2178, 2250, 0, 5};
  const Mode uhd25{297000, 3840, 4896, 4984, 5280, 0, 2160, 2168, 2178, 2250, 0, 5};
  const Mode hd60{148500, 1920, 2008, 2052, 2200, 0, 1080, 1084, 1089, 1125, 0, 5};
  const auto with = [](Mode mode, auto change) { change(mode); return CTA_TIMING::HasTunnelVic(mode); };
  const auto clock = [&](const Mode& mode, uint32_t kHz) { return with(mode, [&](Mode& m) { m.clock = kHz; }); };
  Check(clock(uhd60, 594000) && clock(uhd60, 593407) && clock(uhd24, 297000) && clock(uhd24, 296703) &&
            clock(uhd24, 296700) && clock(uhd25, 297000) && clock(uhd25, 594000) && clock(hd60, 148500) &&
            clock(hd60, 148352) && clock(hd60, 74250) && clock(hd60, 74176),
        "the CTA timings and their 1000/1001 rates have a VIC");
  Check(!clock(uhd25, 296703) && !clock(uhd60, 533250) && !clock(uhd60, 590000) && !clock(uhd24, 594000) &&
            !clock(hd60, 0),
        "no other rate has one");
  for (const uint32_t syncs : {6u, 9u, 10u, 0u, 21u, 5u | 1u << 14})
    Check(!with(uhd60, [&](Mode& m) { m.flags = syncs; }) && !with(hd60, [&](Mode& m) { m.flags = syncs; }),
          "nor another sync polarity, interlaced or 3D");
  for (const auto member : {&Mode::hdisplay, &Mode::hsync_start, &Mode::hsync_end, &Mode::htotal, &Mode::hskew,
                            &Mode::vdisplay, &Mode::vsync_start, &Mode::vsync_end, &Mode::vtotal})
    Check(!with(uhd60, [&](Mode& m) { ++(m.*member); }), "nor another blanking");
  // 3840x2160 at 60 Hz as a monitor's own timing has it (CVT, reduced blanking)
  Check(!CTA_TIMING::HasTunnelVic(Mode{533250, 3840, 3888, 3920, 4000, 0, 2160, 2163, 2168, 2222, 0, 9}),
        "nor the timing of a monitor");
}

int main()
{
  Timings();
  const Rasters all[] = {Rasters::ONLY_2160, Rasters::BOTH, Rasters::ONLY_1080};
  // the modes that carry it
  for (const auto& s : SIZES)
    for (const float hz : RATES)
      for (const bool interlaced : {false, true})
      {
        for (const Rasters r : all)
          Check(DVBRIDGE::IsTransportMode(s[0], s[1], hz, interlaced, r) ==
                    (!interlaced && CtaRate(hz) && Sized(s[0], s[1], r)),
                "IsTransportMode " + std::to_string(s[0]) + "x" + std::to_string(s[1]) + " " + std::to_string(hz));
        Check(DVBRIDGE::IsTransportMode(s[0], s[1], hz, interlaced) ==
                  DVBRIDGE::IsTransportMode(s[0], s[1], hz, interlaced, Rasters::ONLY_2160),
              "IsTransportMode without a size asked is of 3840x2160");
      }
  // the size of a window: 3840x2160 but in one of 1920x1080 that may carry it; in the trial 1920x1080, whatever the
  // window (another one is refused, never drawn into)
  for (const auto& s : SIZES)
  {
    const auto off = DVBRIDGE::RasterOfWindow(s[0], s[1], Rasters::ONLY_2160);
    const auto both = DVBRIDGE::RasterOfWindow(s[0], s[1], Rasters::BOTH);
    const auto trial = DVBRIDGE::RasterOfWindow(s[0], s[1], Rasters::ONLY_1080);
    const bool small = s[0] == 1920 && s[1] == 1080;
    Check(off.width == 3840 && off.height == 2160, "the raster of a window, off");
    Check(both.width == (small ? 1920 : 3840) && both.height == (small ? 1080 : 2160), "the raster of a window, on");
    Check(trial.width == 1920 && trial.height == 1080, "the raster of a window, in the trial");
  }
  // the mode of a video, of random displays
  std::mt19937 random(20261222);
  const auto pick = [&random](int n) { return static_cast<int>(random() % n); };
  long small = 0, big = 0, none = 0, of48 = 0;
  for (int round = 0; round < 60000; ++round)
  {
    g_modes.clear();
    g_white.clear();
    g_log.clear();
    for (int i = 0, n = 1 + pick(14); i < n; ++i)
    {
      const auto& s = SIZES[pick(8) % 6];
      const unsigned flags = pick(6) ? 0 : 1u << pick(3);
      g_modes.push_back({s[0], s[1], RATES[pick(ALL_RATES)], flags, "mode " + std::to_string(i)});
    }
    if (pick(3) == 0)
      for (int i = 0; i < static_cast<int>(g_modes.size()); ++i)
        if (pick(2))
          g_white.push_back(i);
    g_rasters = all[pick(3)];
    g_takes60 = pick(2);
    const bool useWhitelist = pick(4) != 0;
    const int before = pick(static_cast<int>(g_modes.size()));
    // (the rate of the video's mode, or another: "without adjustment" asks for the one in use)
    const float hz = pick(4) ? g_modes[before].fRefreshRate : RATES[pick(8)];
    const bool film48 = hz > 47 && hz < 49;
    of48 += film48;
    int chosen = before;
    const bool found = CResolutionUtils::FindDVTransportResolution(hz, useWhitelist, chosen);
    // the rule, written on its own
    std::vector<int> from;
    if (useWhitelist && !g_white.empty())
      from = g_white;
    else
      Gfx().GetAllowedResolutions(from);
    const bool takes = g_takes60 || hz < 30.5f;
    int want = -1;
    const auto is = [&](int r, int w) { return g_modes[r].iScreenWidth == w; };
    if (Carries(g_modes[before], g_rasters) && is(before, 3840))
      want = before;
    for (const int r : from)
      if (want < 0 && takes && is(r, 3840) && Carries(g_modes[r], g_rasters) &&
          std::fabs(g_modes[r].fRefreshRate - hz) < 0.01f)
        want = r;
    if (want < 0 && Carries(g_modes[before], g_rasters))
      want = before;
    for (const int r : from)
      if (want < 0 && is(r, 1920) && Carries(g_modes[r], g_rasters) && std::fabs(g_modes[r].fRefreshRate - hz) < 0.01f)
        want = r;
    if (!Check(found == (want >= 0) && chosen == (want >= 0 ? want : before),
               "the mode of round " + std::to_string(round) + ": " + std::to_string(chosen) + ", not " +
                   std::to_string(want)))
      continue;
    // never another refresh rate than the one asked for, and off, never 1920x1080
    if (found && chosen != before)
      Check(std::fabs(g_modes[chosen].fRefreshRate - hz) < 0.01f, "the refresh rate stays");
    if (g_rasters == Rasters::ONLY_2160)
      Check(!found || is(chosen, 3840), "off, 3840x2160 alone");
    // (3.0: a film of 47.952 or 48 fps, of profile 20 or any other, in the mode that it has without Dolby Vision)
    if (film48)
      Check(!found && chosen == before, "at 48 Hz, no Dolby Vision and the mode as it was");
    (found ? is(chosen, 3840) ? big : small : none)++;
  }
  // the timing of the mode that carries it: one that the driver takes, of the same size and rate, where there is one
  long moved = 0, stayed = 0, alone = 0;
  for (int round = 0; round < 40000; ++round)
  {
    g_modes.clear();
    g_rasters = all[pick(3)];
    for (int i = 0, n = 1 + pick(12); i < n; ++i)
    {
      // (few rates in one list, so that a size at a rate is there more than once)
      const auto& size = SIZES[pick(3)];
      g_modes.push_back({size[0], size[1], RATES[(round + pick(2)) % 8], pick(6) ? 0 : 1u << pick(3),
                         "mode " + std::to_string(i), pick(3) == 0});
    }
    const int before = pick(static_cast<int>(g_modes.size()));
    if (!Carries(g_modes[before], g_rasters))
      continue;
    int want = before;
    if (!g_modes[before].cta)
      for (int r = static_cast<int>(g_modes.size()) - 1; r >= 0; --r)
        if (g_modes[r].cta && Carries(g_modes[r], g_rasters) &&
            g_modes[r].iScreenWidth == g_modes[before].iScreenWidth &&
            std::fabs(g_modes[r].fRefreshRate - g_modes[before].fRefreshRate) < 0.01f)
          want = r;
    int chosen = before;
    CResolutionUtils::TakeDVTiming(chosen);
    Check(chosen == want, "the timing of round " + std::to_string(round) + ": " + std::to_string(chosen) + ", not " +
                              std::to_string(want));
    (g_modes[before].cta ? stayed : chosen == before ? alone : moved)++;
  }
  std::printf("timings: %ld kept, %ld replaced, %ld without another\n", stayed, moved, alone);
  Check(stayed > 1000 && moved > 1000 && alone > 1000, "the rounds reach every end of the timings");
  std::printf("modes: %ld of 3840x2160, %ld of 1920x1080, %ld none\n", big, small, none);
  Check(big > 5000 && small > 2000 && none > 5000 && of48 > 5000, "the rounds reach every end");
  // what the output offers, and the words of the log
  const std::vector<DVBRIDGE::ModeTraits> hdmi14 = {{1920, 1080, 23.976, false}, {1920, 1080, 60, false}};
  using DVBRIDGE::TransportModes;
  Check(DVBRIDGE::TransportModesOf(hdmi14, 60) == TransportModes::NONE, "off, an output without 4K offers nothing");
  Check(DVBRIDGE::TransportModesOf(hdmi14, 60, Rasters::BOTH) == TransportModes::AT_RATE, "on, it offers 60 Hz");
  Check(DVBRIDGE::TransportModesOf(hdmi14, 50, Rasters::BOTH) == TransportModes::OTHER_RATES, "on, not 50 Hz");
  Check(DVBRIDGE::NoRateModeReason(50, {23.976, 60}).find("3840x2160") != std::string::npos &&
            DVBRIDGE::NoRateModeReason(50, {23.976, 60}, Rasters::BOTH).find("3840x2160 or 1920x1080") !=
                std::string::npos,
        "the log names the sizes that count");
  // where the picture goes: the same place of a window of half the size, and never beyond it
  for (int i = 0; i < 20000; ++i)
  {
    const double x1 = pick(1900), y1 = pick(1060), x2 = x1 + 4 + pick(2400), y2 = y1 + 4 + pick(1400);
    dvbridge_geometry g{};
    const bool drawn = DVBRIDGE::ViewGeometry(1920, 1080, 0, 0, 1920, 1080, x1, y1, x2, y2, g, 1920, 1080);
    const double left = 2 * std::ceil(x1 / 2), right = std::min(1920.0, 2 * std::floor(x2 / 2));
    Check(drawn == (right - left >= 2 && std::min(1080.0, y2) - y1 >= 2),
          "drawn where something of it lands on 1920x1080");
    if (drawn)
      Check(g.x >= 0 && g.y >= 0 && g.x % 2 == 0 && g.width % 2 == 0 && g.x + g.width <= 1920 &&
                g.y + g.height <= 1080,
            "within 1920x1080, on even columns");
  }
  // the file of the answers
  const std::string A = "0123456789abcdef", B = "fedcba9876543210";
  TRIAL::Kept kept = TRIAL::Answer({}, TRIAL::Way::RASTER_1080, A, true);
  Check(TRIAL::WriteKept(kept) == "1080p " + A + "\n" && TRIAL::ReadKept(TRIAL::WriteKept(kept)) == kept, "a Yes");
  Check(TRIAL::IsKept(kept, TRIAL::Way::RASTER_1080, A) && !TRIAL::IsKept(kept, TRIAL::Way::RASTER_1080, B) &&
            !TRIAL::IsKept(kept, TRIAL::Way::NONE, A) && !TRIAL::IsKept(kept, TRIAL::Way::CONVERTER, A) &&
            !TRIAL::IsKept(kept, TRIAL::Way::RASTER_1080, ""),
        "a Yes is of its way and its display");
  kept = TRIAL::Answer(kept, TRIAL::Way::RASTER_1080, B, true);
  Check(TRIAL::WriteKept(TRIAL::Answer(kept, TRIAL::Way::RASTER_1080, A, false)) == "1080p " + B + "\n",
        "a No takes the Yes of its display out, and no other");
  Check(TRIAL::Answer(kept, TRIAL::Way::RASTER_1080, "", true) == kept &&
            TRIAL::Answer(kept, TRIAL::Way::CONVERTER, A, true) == kept,
        "nothing is kept without a display, or for a way that keeps none here");
  for (const std::string& bad : std::vector<std::string>
       {"1080p " + A, std::string("1080p 0123\n"), "4320p " + A + "\n", "1080p  " + A + "\n", "1080p " + A + " \n",
        "1080p 0123456789ABCDEF\n", " \n", std::string("\0\0\n", 3), "1080p " + A + "\r\n"})
    Check(TRIAL::ReadKept(bad).empty(), "a line that this did not write, or cut short, is left out");
  Check(TRIAL::ReadKept("rubbish\n1080p " + A + "\n1080p " + A + "\n").size() == 1, "one line for a display");
  const std::string each = "1080p " + A + "\nhdr10plus " + A + "\nprofile20 " + A + "\ndisplay " + A + "\ndisplayll " + B + "\n";
  Check(TRIAL::WriteKept(TRIAL::ReadKept(each)) == each &&
            TRIAL::IsKept(TRIAL::ReadKept("profile20 " + A + "\n"), TRIAL::Way::PROFILE_20, A) &&
            !TRIAL::IsKept(TRIAL::ReadKept("profile20 " + A + "\n"), TRIAL::Way::DISPLAY, A),
        "each trial by its own name");
  kept = {};
  for (int i = 0; i < 100; ++i)
  {
    char id[17];
    std::snprintf(id, sizeof id, "%016x", i);
    kept = TRIAL::Answer(kept, TRIAL::Way::RASTER_1080, id, true);
  }
  Check(kept.size() == TRIAL::KEPT_LIMIT && kept.back() == "1080p 0000000000000063", "the latest 64 are kept");
  std::printf("DVRASTER-TEST %s (%d checks, %d failed)\n", g_failed ? "FAILED" : "PASSED", g_checks, g_failed);
  return g_failed != 0;
}
