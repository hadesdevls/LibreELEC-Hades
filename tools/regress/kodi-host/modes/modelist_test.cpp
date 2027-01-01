/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades (1.0 RC4): the modes of the display in use read again
 * while Kodi runs (windowing/gbm/ModeListRefresh.h). The rule: after a refresh, every choice of a
 * resolution is the one a start makes with the new list. The real header of the tree decides;
 * what Kodi does around it is transcribed from the tree:
 *  - CDRMUtils::GetResolutionInfo(): the size, the refresh rate (clock * 1000 / (htotal * vtotal),
 *    halved for interlace) and the flags of a mode;
 *  - CDRMUtils::GetModes() and CWinSystemGbm::UpdateResolutions(): a resolution for each mode
 *    without a 3D layout, from RES_CUSTOM (17) on, its strId the place of its mode; RES_DESKTOP
 *    (16) a copy of the last one whose size, rate and flags are those of the desktop mode;
 *  - CDRMUtils::FindPreferredMode(), at a start without a mode left by the console;
 *  - CDRMUtils::FindCrtc(): a start in the mode that the console left, only where that mode is
 *    one of the resolutions (MODELIST::StartsInConsoleMode(), TestStartMode());
 *  - CDRMDisplayWatch::GoneToPanel(): Kodi on the panel of the machine while the display of its
 *    output is away, and back without a question to the same display (DRMOutputChoice.h,
 *    TestGoneToPanel());
 *  - CDisplaySettings::GetStringFromResolution(), GetResolutionFromString() and
 *    FindBestMatchingResolution() (square_error(), the first best from RES_DESKTOP on), and the
 *    choice of CApplication::CreateGUI();
 *  - a start: the desktop, the current resolution of the settings, the interface set in it.
 * Policies run on the same changes of a display: KEEP (the code before: the list of the start stays),
 * BY_INDEX (the list made again, the numbers kept), IDENTITY (a first fix: each resolution kept by the
 * timing of its mode where it is offered) and TREE. Only TREE must give what a start gives.
 */
#include "windowing/gbm/ModeListRefresh.h"
#include "windowing/gbm/drm/DRMOutputChoice.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace MODELIST = KODI::WINDOWING::GBM::MODELIST;

static int g_failures = 0;
static int g_checks = 0;
static bool g_quiet = false; //!< passes are not printed
static bool g_silent = false; //!< nothing is printed: another policy is being counted
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
    ++g_failures;
  if (!g_silent && (!ok || !g_quiet))
    std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what.c_str());
}

// The fields of drmModeModeInfo
struct Mode
{
  uint32_t clock = 0;
  uint16_t hdisplay = 0, hsync_start = 0, hsync_end = 0, htotal = 0, hskew = 0;
  uint16_t vdisplay = 0, vsync_start = 0, vsync_end = 0, vtotal = 0, vscan = 0;
  uint32_t vrefresh = 0;
  uint32_t flags = 0;
  uint32_t type = 0;
  std::string name;
};

constexpr uint32_t PHSYNC = 1u << 0, PVSYNC = 1u << 2, INTERLACE = 1u << 4;
constexpr uint32_t FP = 1u << 14, TAB = 7u << 14, SBS = 8u << 14;
constexpr uint32_t PREFERRED = 1u << 3, DRIVER = 1u << 6;
constexpr uint32_t MASK3D = 0x1fu << 14;

Mode M(const char* name, uint32_t clock, uint16_t h, uint16_t hs, uint16_t he, uint16_t ht,
       uint16_t v, uint16_t vs, uint16_t ve, uint16_t vt, uint32_t hz, uint32_t flags = 0)
{
  Mode m;
  m.name = name;
  m.clock = clock;
  m.hdisplay = h;
  m.hsync_start = hs;
  m.hsync_end = he;
  m.htotal = ht;
  m.vdisplay = v;
  m.vsync_start = vs;
  m.vsync_end = ve;
  m.vtotal = vt;
  m.vrefresh = hz;
  m.flags = PHSYNC | PVSYNC | flags;
  m.type = DRIVER;
  return m;
}
Mode Pref(Mode m)
{
  m.type |= PREFERRED;
  return m;
}
Mode With3D(Mode m, uint32_t layout, const char* name)
{
  m.flags |= layout;
  m.name = name;
  return m;
}

// CTA-861 timings of a 4K TV
const Mode UHD60 = M("2160p60", 594000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, 60);
const Mode UHD5994 = M("2160p59.94", 593407, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, 60);
const Mode UHD50 = M("2160p50", 594000, 3840, 4896, 4984, 5280, 2160, 2168, 2178, 2250, 50);
const Mode UHD30 = M("2160p30", 297000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, 30);
const Mode UHD2997 = M("2160p29.97", 296703, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250, 30);
const Mode UHD25 = M("2160p25", 297000, 3840, 4896, 4984, 5280, 2160, 2168, 2178, 2250, 25);
const Mode UHD24 = M("2160p24", 297000, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250, 24);
const Mode UHD23976 = M("2160p23.976", 296703, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250, 24);
const Mode FHD60 = M("1080p60", 148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, 60);
const Mode FHD5994 = M("1080p59.94", 148352, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, 60);
const Mode FHD50 = M("1080p50", 148500, 1920, 2448, 2492, 2640, 1080, 1084, 1089, 1125, 50);
const Mode FHD24 = M("1080p24", 74250, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 1125, 24);
const Mode FHD23976 = M("1080p23.976", 74176, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 1125, 24);
const Mode FHD60I = M("1080i60", 74250, 1920, 2008, 2052, 2200, 1080, 1084, 1094, 1125, 30, INTERLACE);
const Mode HD60 = M("720p60", 74250, 1280, 1390, 1430, 1650, 720, 725, 730, 750, 60);
const Mode FHD24FP = With3D(FHD24, FP, "1080p24 frame packing");
const Mode FHD24TAB = With3D(FHD24, TAB, "1080p24 top-and-bottom");
const Mode FHD60SBS = With3D(FHD60, SBS, "1080p60 side-by-side");
// A monitor of another make: the same sizes, other timings (VESA reduced blanking)
const Mode QHD60 = M("1440p60", 241500, 2560, 2608, 2640, 2720, 1440, 1443, 1448, 1481, 60);
const Mode FHD60RB = M("1080p60 CVT-RB", 138500, 1920, 1968, 2000, 2080, 1080, 1083, 1088, 1111, 60);

// ---- what Kodi does around the header (transcribed) ----

constexpr int RES_DESKTOP = 16;
constexpr int RES_CUSTOM = 17;
constexpr unsigned F_INTERLACED = 1, F_PROGRESSIVE = 4, F_MODEMASK = 1 | 8 | 16;

struct Info // the fields of RESOLUTION_INFO that the choices read
{
  int w = 0, h = 0;
  float refresh = 0;
  unsigned flags = 0;
  int place = -1; // strId
};

bool SameInfo(const Info& a, const Info& b)
{
  return a.w == b.w && a.h == b.h && a.refresh == b.refresh && a.flags == b.flags;
}

// CDRMUtils::GetResolutionInfo()
Info InfoOf(const Mode& m, int place)
{
  Info i;
  i.w = m.hdisplay;
  i.h = m.vdisplay;
  if (m.clock && m.htotal && m.vtotal)
  {
    double numerator = static_cast<double>(m.clock) * 1000;
    double denominator = static_cast<double>(m.vtotal) * m.htotal;
    if (m.flags & INTERLACE)
      denominator /= 2;
    i.refresh = static_cast<float>(numerator / denominator);
  }
  else
    i.refresh = static_cast<float>(m.vrefresh);
  i.flags = (m.flags & INTERLACE) ? F_INTERLACED : F_PROGRESSIVE;
  i.place = place;
  return i;
}

// CDRMUtils::FindPreferredMode(), as it is in the tree, on a list
int FindPreferredModeTranscribed(const std::vector<Mode>& modes)
{
  int foundAt = -1;
  for (int i = 0, area = 0; i < static_cast<int>(modes.size()); i++)
  {
    const Mode* current_mode = &modes[i];
    if (current_mode->flags & MASK3D)
      continue;
    if (current_mode->type & PREFERRED)
    {
      foundAt = i;
      break;
    }
    auto current_area = current_mode->hdisplay * current_mode->vdisplay;
    if (current_area > area)
    {
      foundAt = i;
      area = current_area;
    }
  }
  return foundAt;
}

// CWinSystemGbm::UpdateResolutions() with GetModes(): desktop is the desktop mode's resolution
std::vector<Info> Make(const std::vector<Mode>& modes, const Info& desktop)
{
  std::vector<Info> list(RES_CUSTOM);
  for (int i = 0; i < static_cast<int>(modes.size()); ++i)
  {
    if (modes[i].flags & MASK3D)
      continue;
    const Info res = InfoOf(modes[i], i);
    list.push_back(res);
    if (SameInfo(res, desktop))
      list[RES_DESKTOP] = res; // (no break: the last one)
  }
  return list;
}

// CDisplaySettings::GetStringFromResolution() of a resolution other than the desktop one
std::string StringOf(const Info& i)
{
  char text[64];
  std::snprintf(text, sizeof(text), "%05d%05d%09.5f%sstd", i.w, i.h, static_cast<double>(i.refresh),
                (i.flags & F_INTERLACED) ? "i" : "p");
  return text;
}

float square_error(float x, float y)
{
  float yonx = (x > 0) ? y / x : 0;
  float xony = (y > 0) ? x / y : 0;
  return std::max(yonx, xony);
}

// CDisplaySettings::GetResolutionFromString() and FindBestMatchingResolution()
int ResolutionFromString(const std::vector<Info>& list, const std::string& s)
{
  if (s == "DESKTOP")
    return RES_DESKTOP;
  if (s.size() < 20)
    return RES_DESKTOP;
  const int width = static_cast<int>(std::strtol(s.substr(0, 5).c_str(), nullptr, 10));
  const int height = static_cast<int>(std::strtol(s.substr(5, 5).c_str(), nullptr, 10));
  const float refresh = static_cast<float>(std::strtod(s.substr(10, 9).c_str(), nullptr));
  unsigned flags = s.substr(19, 1) == "i" ? F_INTERLACED : 0;
  int best = RES_DESKTOP;
  float bestScore = 1e30f;
  flags &= F_MODEMASK;
  for (int r = RES_DESKTOP; r < static_cast<int>(list.size()); ++r)
  {
    const Info& info = list[r];
    if ((info.flags & F_MODEMASK) != flags)
      continue;
    float score = 10 * (square_error(static_cast<float>(info.w), static_cast<float>(width)) +
                        square_error(static_cast<float>(info.h), static_cast<float>(height)) +
                        square_error(info.refresh, refresh));
    if (score < bestScore)
    {
      bestScore = score;
      best = r;
    }
  }
  return best;
}

const Mode* ModeOf(const std::vector<Info>& list, const std::vector<Mode>& modes, int res)
{
  if (res < RES_DESKTOP || res >= static_cast<int>(list.size()))
    return nullptr;
  const int place = list[res].place;
  if (place < 0 || place >= static_cast<int>(modes.size()))
    return nullptr;
  return &modes[place];
}

// Kodi running on a display
struct Kodi
{
  std::vector<Mode> modes; // of the connector, as Kodi read it
  std::vector<Info> res;
  Mode screen; // the mode on the screen (CDRMUtils::m_mode)
  int gfx = RES_DESKTOP; // CGraphicContext::m_Resolution
  int current = RES_DESKTOP; // CDisplaySettings::m_currentResolution
  std::string setting = "DESKTOP"; // videoscreen.screenmode
  bool restartTold = false;
  int modesets = 0;
};

int DisplayResolution(const Kodi& k)
{
  int r = ResolutionFromString(k.res, k.setting);
  if (r < RES_DESKTOP || r >= static_cast<int>(k.res.size()))
    r = RES_DESKTOP;
  return r;
}

// A start of Kodi on that display (InitWindowSystem(), CreateGUI())
Kodi Start(const std::vector<Mode>& modes, const std::string& setting)
{
  Kodi k;
  k.modes = modes;
  k.setting = setting;
  const int desktop = FindPreferredModeTranscribed(modes);
  k.res = Make(modes, InfoOf(modes[desktop], desktop));
  k.current = DisplayResolution(k);
  k.gfx = k.current;
  k.screen = *ModeOf(k.res, modes, k.gfx);
  return k;
}

std::string SettingOf(const Mode& m)
{
  return StringOf(InfoOf(m, 0));
}

enum class Policy
{
  KEEP,
  BY_INDEX,
  IDENTITY,
  TREE,
};

void Refresh(Kodi& k, const std::vector<Mode>& now, Policy policy)
{
  if (policy == Policy::KEEP)
    return;
  if (policy == Policy::BY_INDEX)
  {
    const int desktop = FindPreferredModeTranscribed(now);
    k.modes = now;
    k.res = Make(now, InfoOf(now[desktop], desktop));
    return;
  }
  if (policy == Policy::IDENTITY)
  {
    // the first fix: the desktop resolution, the current one and the mode on the screen kept by the
    // timing of their modes where they are offered
    const Mode* desktopMode = ModeOf(k.res, k.modes, RES_DESKTOP);
    const Mode* currentMode = ModeOf(k.res, k.modes, k.current);
    const int deskAt = desktopMode ? MODELIST::PlaceOf(now, *desktopMode) : -1;
    const int curAt = currentMode ? MODELIST::PlaceOf(now, *currentMode) : -1;
    const int scrAt = MODELIST::PlaceOf(now, k.screen);
    const int desktop = deskAt >= 0 ? deskAt : FindPreferredModeTranscribed(now);
    const bool currentWasDesktop = k.current == RES_DESKTOP;
    const bool gfxWasDesktop = k.gfx == RES_DESKTOP;
    k.modes = now;
    k.res = Make(now, InfoOf(now[desktop], desktop));
    const auto resOf = [&k](int place)
    {
      for (int i = RES_CUSTOM; i < static_cast<int>(k.res.size()); ++i)
        if (k.res[i].place == place)
          return i;
      return -1;
    };
    k.current = curAt < 0 ? DisplayResolution(k)
                          : (currentWasDesktop && deskAt >= 0 ? RES_DESKTOP : resOf(curAt));
    if (scrAt >= 0)
      k.gfx = gfxWasDesktop && deskAt == scrAt ? RES_DESKTOP : resOf(scrAt);
    else
    {
      k.gfx = k.current;
      k.screen = *ModeOf(k.res, now, k.gfx);
      ++k.modesets;
    }
    return;
  }

  // TREE: CWinSystemGbm::RefreshModes()
  const MODELIST::Plan plan = MODELIST::MakePlan(k.modes, now);
  if (plan.kind == MODELIST::Plan::Kind::SAME)
    return;
  if (plan.kind == MODELIST::Plan::Kind::REFUSE)
  {
    k.restartTold = true;
    return;
  }
  if (plan.desktop < 0 || plan.desktop >= static_cast<int>(now.size()))
  {
    k.restartTold = true; // (GetModeInfo() fails: told as a restart)
    return;
  }
  const int screenAt = MODELIST::PlaceOf(now, k.screen);
  const Mode* screen = screenAt >= 0 ? &now[screenAt] : &k.screen;
  k.modes = now;
  k.res = Make(now, InfoOf(now[plan.desktop], plan.desktop));
  k.current = DisplayResolution(k);
  const Mode* chosen = ModeOf(k.res, now, k.current);
  if (MODELIST::ScreenStays(screen, chosen))
  {
    k.gfx = k.current;
    k.screen = *screen;
    return;
  }
  k.gfx = k.current;
  if (chosen)
    k.screen = *chosen;
  ++k.modesets;
}

// What has to hold after the display changed to now: what a start on now gives
// \return the number of checks that failed
int Holds(const Kodi& before, const Kodi& k, const std::vector<Mode>& now, const std::string& name)
{
  const int failed = g_failures;
  if (MODELIST::SameList(before.modes, now))
  {
    Check(k.gfx == before.gfx && k.current == before.current && !k.restartTold &&
              k.modesets == 0 && MODELIST::SameTiming(k.screen, before.screen),
          name + ": the same modes, the same one preferred: nothing changes");
    return g_failures - failed;
  }
  const Kodi start = Start(now, before.setting);
  bool sameList = k.res.size() == start.res.size();
  for (std::size_t i = RES_DESKTOP; sameList && i < k.res.size(); ++i)
    sameList = SameInfo(k.res[i], start.res[i]) && k.res[i].place == start.res[i].place;
  Check(sameList, name + ": the resolutions and the desktop one are those of a start");
  Check(k.current == start.current, name + ": the current resolution is that of a start");
  Check(k.gfx == start.gfx, name + ": the interface is in the resolution of a start");
  Check(MODELIST::SameTiming(k.screen, start.screen), name + ": the mode on the screen is that of a start");
  const bool wasThere = MODELIST::SameTiming(before.screen, start.screen);
  Check(k.modesets == (wasThere ? 0 : 1),
        name + (wasThere ? ": the mode on the screen is that one already: no mode set"
                         : ": another mode: set once"));
  Check(!k.restartTold, name + ": no restart told");
  return g_failures - failed;
}

struct Case
{
  const char* name;
  std::vector<Mode> before;
  std::vector<Mode> now;
  std::string setting;
  bool expectRefuse = false;
  bool afterVideo = false; // the interface left in the mode of a video
};

// The LG C5 with HDMI Deep Colour on, and the same input in HDMI 1.4 mode (no 4K above 30 Hz)
const std::vector<Mode> C5 = {Pref(UHD60), UHD5994, UHD50, UHD30, UHD2997, UHD25, UHD24, UHD23976,
                              FHD60, FHD5994, FHD50, FHD24, FHD23976, FHD60I, HD60, FHD24FP,
                              FHD24TAB, FHD60SBS};
const std::vector<Mode> C5_HDMI14 = {Pref(UHD30), UHD2997, UHD25, UHD24, UHD23976, FHD60, FHD5994,
                                     FHD50, FHD24, FHD23976, FHD60I, HD60, FHD24FP, FHD24TAB};

std::vector<Case> Cases()
{
  const std::vector<Mode> monitor = {Pref(QHD60), FHD60RB, HD60};
  std::vector<Mode> otherPreferred = C5;
  otherPreferred[0].type = DRIVER;
  otherPreferred[3].type |= PREFERRED;
  std::vector<Mode> otherDriverBits = C5;
  otherDriverBits[5].type = 0;
  std::vector<Mode> dup = C5_HDMI14;
  dup.push_back(UHD24);
  return {
      {"HDMI 1.4 -> Deep Colour, settings: desktop", C5_HDMI14, C5, "DESKTOP"},
      {"Deep Colour -> HDMI 1.4, settings: desktop", C5, C5_HDMI14, "DESKTOP"},
      {"HDMI 1.4 -> Deep Colour, settings: 1080p60", C5_HDMI14, C5, SettingOf(FHD60)},
      {"Deep Colour -> HDMI 1.4, settings: 1080p60", C5, C5_HDMI14, SettingOf(FHD60)},
      {"Deep Colour -> HDMI 1.4, settings: 2160p60 (gone: the nearest)", C5, C5_HDMI14, SettingOf(UHD60)},
      {"HDMI 1.4 -> Deep Colour, settings: 2160p60 (offered again)", C5_HDMI14, C5, SettingOf(UHD60)},
      {"HDMI 1.4 -> Deep Colour, settings: 2160p30", C5_HDMI14, C5, SettingOf(UHD30)},
      {"HDMI 1.4 -> Deep Colour, settings: 1080i60", C5_HDMI14, C5, SettingOf(FHD60I)},
      {"HDMI 1.4 -> Deep Colour, the interface left in 2160p24 by a video", C5_HDMI14, C5, "DESKTOP", false, true},
      {"Deep Colour -> HDMI 1.4, settings: 1080p60, the interface left in 2160p24 by a video", C5, C5_HDMI14, SettingOf(FHD60), false, true},
      {"a monitor instead of the TV, settings: desktop", C5, monitor, "DESKTOP"},
      {"a monitor instead of the TV, settings: 2160p60", C5, monitor, SettingOf(UHD60)},
      {"the TV instead of the monitor, settings: 1440p60", monitor, C5, SettingOf(QHD60)},
      {"the same modes, another one preferred", C5, otherPreferred, "DESKTOP"},
      {"the same modes, other types but the preferred one", C5, otherDriverBits, "DESKTOP"},
      {"the same modes", C5, C5, SettingOf(FHD24)},
      {"two modes with one timing", C5_HDMI14, dup, "DESKTOP", true},
      {"no mode at all", C5, {}, "DESKTOP", true},
      {"3D modes only", C5, {FHD24FP, FHD24TAB}, "DESKTOP", true},
  };
}

void LeaveInVideoMode(Kodi& k)
{
  // after a video with "adjust refresh rate" at its start only: the interface stays in its mode
  for (const Mode& video : {UHD24, FHD24})
  {
    for (int i = RES_CUSTOM; i < static_cast<int>(k.res.size()); ++i)
    {
      if (MODELIST::SameTiming(*ModeOf(k.res, k.modes, i), video))
      {
        k.gfx = i;
        k.screen = video;
        return;
      }
    }
  }
}

int RunCases(Policy policy, const char* label)
{
  const int failed = g_failures;
  for (const Case& c : Cases())
  {
    // (a list that cannot be taken is for the tree alone: the others would index nothing)
    if (c.expectRefuse && policy != Policy::TREE)
      continue;
    Kodi start = Start(c.before, c.setting);
    if (c.afterVideo)
      LeaveInVideoMode(start);
    Kodi k = start;
    Refresh(k, c.now, policy);
    const std::string name = std::string(label) + ": " + c.name;
    if (c.expectRefuse)
    {
      if (policy == Policy::TREE)
      {
        Check(k.restartTold, name + ": refused, a restart told");
        Check(k.gfx == start.gfx && k.current == start.current &&
                  k.modes.size() == start.modes.size() && k.modesets == 0,
              name + ": refused: the resolutions stay as they were");
      }
      continue;
    }
    Holds(start, k, c.now, name);
  }
  return g_failures - failed;
}

// ---- the parts of the header ----

void TestWhen()
{
  using MODELIST::When;
  Check(MODELIST::WhenToLook(false, 1000000, 1000000, nullptr) == When::NOT_DUE,
        "no hot-plug event: nothing is done");
  Check(MODELIST::WhenToLook(false, 0, 0, "x") == When::NOT_DUE,
        "no hot-plug event, something in the way: nothing is done either");
  Check(MODELIST::WhenToLook(true, 2999, 1000000, nullptr) == When::LATER, "still settling: later");
  Check(MODELIST::WhenToLook(true, 3000, 1000000, nullptr) == When::NOW, "settled: now");
  Check(MODELIST::WhenToLook(true, 1000000, 9999, nullptr) == When::LATER, "a video not long ago: later");
  Check(MODELIST::WhenToLook(true, 1000000, 10000, nullptr) == When::NOW, "a video long ago: now");
  Check(MODELIST::WhenToLook(true, 1000000, 1000000, "x") == When::LATER, "something in the way: later");
}

void TestInTheWay()
{
  MODELIST::Busy none;
  Check(MODELIST::InTheWay(none) == nullptr, "nothing busy: nothing in the way");
  bool MODELIST::Busy::*fields[] = {
      &MODELIST::Busy::stopping,    &MODELIST::Busy::noInterface, &MODELIST::Busy::playing,
      &MODELIST::Busy::output,      &MODELIST::Busy::modeChange,  &MODELIST::Busy::dialog,
      &MODELIST::Busy::calibrating, &MODELIST::Busy::slideshow,   &MODELIST::Busy::stereo,
      &MODELIST::Busy::dark};
  const char* names[] = {"stopping", "no interface", "playing", "output", "mode change",
                         "dialog", "calibrating", "slideshow", "stereo", "dark"};
  for (std::size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
  {
    MODELIST::Busy b;
    b.*fields[i] = true;
    Check(MODELIST::InTheWay(b) != nullptr, std::string("in the way: ") + names[i]);
  }
  // (issue #61) side by side drawn for a display that shows two pictures by itself (AR glasses in
  // 3D) goes out in one of its modes: not in the way, or their switch back to 2D is never taken
  MODELIST::Busy glasses;
  glasses.stereo = true;
  glasses.twoPictures = true;
  Check(MODELIST::InTheWay(glasses) == nullptr,
        "AR glasses in 3D, the interface side by side for them: not in the way");
  MODELIST::Busy glassesPlaying = glasses;
  glassesPlaying.playing = true;
  Check(MODELIST::InTheWay(glassesPlaying) != nullptr, "AR glasses in 3D, something plays: in the way");
}

// (issue #61) the output of a display that went, on a port that its driver holds while the output is on
// (issue #61) a dialog that was open as the display went, or took other modes: waited for only while the display may
// show it
void TestDialog()
{
  MODELIST::Busy none;
  Check(!MODELIST::OnlyDialogInTheWay(none), "dialog: none open, it is not what is in the way");
  MODELIST::Busy dialog;
  dialog.dialog = true;
  Check(MODELIST::OnlyDialogInTheWay(dialog), "dialog: one open and nothing else: only the dialog is in the way");
  MODELIST::Busy glasses = dialog;
  glasses.stereo = glasses.twoPictures = true;
  Check(MODELIST::OnlyDialogInTheWay(glasses), "dialog: ... also on AR glasses in 3D");
  bool MODELIST::Busy::*fields[] = {
      &MODELIST::Busy::stopping,   &MODELIST::Busy::noInterface, &MODELIST::Busy::playing,
      &MODELIST::Busy::output,     &MODELIST::Busy::modeChange,  &MODELIST::Busy::calibrating,
      &MODELIST::Busy::slideshow,  &MODELIST::Busy::stereo,      &MODELIST::Busy::dark};
  for (const auto field : fields)
  {
    MODELIST::Busy b = dialog;
    b.*field = true;
    Check(!MODELIST::OnlyDialogInTheWay(b), "dialog: something else is in the way too: that is waited for");
  }

  // released, connected, edidRead, sameEdid, holdsPort, modeListed
  Check(!MODELIST::DialogSeen(false, false, false, false, true, false),
        "dialog: the display went and its port is held (i915, DisplayPort): nobody sees it");
  Check(MODELIST::DialogSeen(false, false, false, false, false, false),
        "dialog: the display went on another output, for which a look does nothing: waited for");
  Check(!MODELIST::DialogSeen(true, true, true, true, true, true),
        "dialog: the output is off for a display that went: nobody sees it");
  Check(!MODELIST::DialogSeen(false, true, true, false, true, false),
        "dialog: another display, not in the mode of the output (AR glasses, 3D to 2D): nobody sees it");
  Check(MODELIST::DialogSeen(false, true, true, false, true, true),
        "dialog: another display that takes the mode of the output: it shows it, waited for");
  Check(MODELIST::DialogSeen(false, true, true, true, true, false),
        "dialog: the same display with other modes (the link assessed again): waited for");
  Check(MODELIST::DialogSeen(false, true, false, false, true, false),
        "dialog: no EDID that can be read (a display that wakes up): waited for");
}

void TestGone()
{
  Check(MODELIST::HoldsGonePort("i915", true) && MODELIST::HoldsGonePort("xe", true),
        "gone: i915 and xe hold the port of a DisplayPort connector");
  Check(!MODELIST::HoldsGonePort("i915", false) && !MODELIST::HoldsGonePort("xe", false),
        "gone: not another connector of i915 or xe (HDMI, the panel)");
  Check(!MODELIST::HoldsGonePort("amdgpu", true) && !MODELIST::HoldsGonePort("nvidia-drm", true) &&
            !MODELIST::HoldsGonePort("virtio_gpu", true),
        "gone: no other driver: the output stays on as before");
  Check(MODELIST::LookAgainMs(0) == 500 && MODELIST::LookAgainMs(1) == 1000 && MODELIST::LookAgainMs(2) == 2000,
        "gone: looked at again after 0.5 s, 1 s, then every 2 s");
  int64_t total = 0;
  unsigned int n = 0;
  for (; n < 1000 && MODELIST::LookAgainMs(n) >= 0; ++n)
    total += MODELIST::LookAgainMs(n);
  Check(n == 32 && total == 61500, "gone: about a minute of looks, then only after hot-plug events");
  using MODELIST::Found;
  Check(MODELIST::TakesBack(true, Found::SAME_EDID) && MODELIST::TakesBack(true, Found::SAME_MODES) &&
            MODELIST::TakesBack(true, Found::OTHER_MODES),
        "gone: the display back with an EDID, the output on again");
  Check(!MODELIST::TakesBack(true, Found::NOT_CONNECTED) && !MODELIST::TakesBack(true, Found::NO_EDID),
        "gone: not back, or no EDID read yet: the output stays off");
  Check(!MODELIST::TakesBack(false, Found::OTHER_MODES),
        "gone: an output that was not turned off for this is not turned on by it");
}

void TestOf()
{
  using MODELIST::Found;
  Check(MODELIST::Of(false, true, false, false) == Found::NOT_CONNECTED, "not connected");
  Check(MODELIST::Of(false, true, true, true) == Found::NOT_CONNECTED, "not connected, whatever else");
  Check(MODELIST::Of(true, false, false, false) == Found::NO_EDID, "no EDID");
  Check(MODELIST::Of(true, true, true, false) == Found::OTHER_MODES,
        "the same EDID, other modes (the driver assessed the link again): taken");
  Check(MODELIST::Of(true, true, true, true) == Found::SAME_EDID, "the same EDID and modes: nothing");
  Check(MODELIST::Of(true, true, false, true) == Found::SAME_MODES, "another EDID, the same modes");
  Check(MODELIST::Of(true, true, false, false) == Found::OTHER_MODES, "another EDID, other modes");
}

// (fixS, 1.1) the Samsung Odyssey G60SD of the tests: its HDMI FRL link could not be assessed when
// nvidia-drm found it at the start of the PC (start 43, "no FRL: the assessment of the link found
// none"), so its modes of more than 600 MHz were not offered; a hot-plug event 16 s later assessed
// it again ("FRL up to 4 lanes at 10 Gb/s") with the same EDID, and Kodi kept the modes of its start
// (120 Hz at most) until a restart. Timings from the kernel log of that start.
const Mode G120 = Pref(M("1440p120 G60SD", 555720, 2560, 2688, 2720, 2880, 1440, 1443, 1453, 1608, 120));
const Mode G360 = M("1440p360 G60SD", 1667170, 2560, 2688, 2720, 2880, 1440, 1443, 1453, 1608, 360);
const Mode G240 = M("1440p240 G60SD", 1111250, 2560, 2688, 2720, 2880, 1440, 1443, 1453, 1608, 240);
const Mode G120CVT = M("1440p120 CVT", 497750, 2560, 2608, 2640, 2720, 1440, 1443, 1448, 1525, 120);
const Mode G60 = M("1440p60 G60SD", 277860, 2560, 2688, 2720, 2880, 1440, 1443, 1453, 1608, 60);
const Mode G1080x360 = M("1080p360 G60SD", 937750, 1920, 2008, 2040, 2160, 1080, 1083, 1093, 1206, 360);
const Mode G1080x120 = M("1080p120", 297000, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, 120);

void TestLinkAssessedAgain()
{
  const std::vector<Mode> tmds = {G120, G120CVT, G60, G1080x120};
  const std::vector<Mode> frl = {G120, G360, G240, G120CVT, G60, G1080x360, G1080x120};
  // the menus were set at 360 Hz before (videoscreen.screenmode, and the mode of the display)
  Kodi k = Start(tmds, SettingOf(G360));
  Check(k.screen.clock == G120.clock || k.screen.clock == G120CVT.clock,
        "G60SD, link not assessed at the start: the menus in a mode of 120 Hz, the nearest");
  const bool sameEdid = true;
  const MODELIST::Found found =
      MODELIST::Of(true, true, sameEdid, MODELIST::SameList(k.modes, frl));
  Check(found == MODELIST::Found::OTHER_MODES,
        "G60SD, the link assessed again with the same EDID: the new modes are taken");
  if (found == MODELIST::Found::OTHER_MODES)
    Refresh(k, frl, Policy::TREE);
  Check(k.screen.clock == G360.clock,
        "G60SD: the menus go to 2560x1440 at 360 Hz, the mode of the settings, without a restart");
  // and the same modes again, with the same EDID: nothing at all
  Check(MODELIST::Of(true, true, sameEdid, MODELIST::SameList(frl, frl)) ==
            MODELIST::Found::SAME_EDID,
        "G60SD, the next hot-plug event with the same EDID and modes: nothing is done");
}

void TestParts()
{
  using L = std::vector<Mode>;
  const L a = {UHD60, UHD30, FHD60};
  L driverBits = a;
  driverBits[1].type = 0;
  L preferred = a;
  preferred[1].type |= PREFERRED;
  Check(MODELIST::SameList(a, a), "a list is the same list");
  Check(MODELIST::SameList(a, driverBits), "other types but the preferred one: the same list");
  Check(!MODELIST::SameList(a, preferred), "another one preferred: another list (a start chooses another)");
  Check(!MODELIST::SameList(a, L{UHD30, UHD60, FHD60}), "the same modes, other places: another list");
  Check(!MODELIST::SameList(a, L{UHD60, UHD30}), "one mode less: another list");
  Check(!MODELIST::SameList(a, L{UHD60, UHD30, FHD60, HD60}), "one mode more: another list");
  Check(!MODELIST::SameList(a, L{UHD60, UHD2997, FHD60}), "another clock: another list");
  Check(!MODELIST::SameList(L{FHD60}, L{FHD60RB}), "the same size and rate, another timing: another list");
  Check(!MODELIST::SameList(L{FHD24}, L{FHD24FP}), "a 3D layout: another mode");

  Check(MODELIST::PlaceOf(a, FHD60) == 2, "the place of a mode");
  Check(MODELIST::PlaceOf(a, HD60) == -1, "a mode that is not there");
  Check(MODELIST::PlaceOf(L{FHD60, UHD30, FHD60}, FHD60) == -2, "two with one timing");
  Check(MODELIST::PlaceOf(L{FHD60RB}, FHD60) == -1, "a mode is found by its timing, not by its size");
  Check(MODELIST::PlaceOf(L{UHD5994}, UHD60) == -1, "59.94 is not 60");

  Check(MODELIST::PreferredPlace(L{UHD30, Pref(FHD60), UHD60}) == 1, "the preferred mode");
  Check(MODELIST::PreferredPlace(L{UHD30, FHD60, UHD60}) == 0, "none preferred: the first largest");
  Check(MODELIST::PreferredPlace(L{Pref(FHD24FP), FHD60}) == 1, "a preferred 3D mode is not taken");
  Check(MODELIST::PreferredPlace(L{FHD24FP, FHD24TAB}) == -1, "3D modes only: none");
  Check(MODELIST::PreferredPlace(L{}) == -1, "no mode: none");
  Check(MODELIST::PreferredPlace(L{FHD60, Pref(UHD30), Pref(UHD60)}) == 1, "two preferred: the first");

  using K = MODELIST::Plan::Kind;
  Check(MODELIST::MakePlan(a, a).kind == K::SAME, "the same list: SAME");
  {
    const auto plan = MODELIST::MakePlan(C5_HDMI14, C5);
    Check(plan.kind == K::REMADE && plan.desktop == 0, "1.4 -> Deep Colour: made again, the desktop 2160p60");
  }
  {
    const auto plan = MODELIST::MakePlan(C5, C5_HDMI14);
    Check(plan.kind == K::REMADE && plan.desktop == 0, "Deep Colour -> 1.4: made again, the desktop 2160p30");
  }
  Check(MODELIST::MakePlan(a, L{}).kind == K::REFUSE, "no mode: REFUSE");
  Check(MODELIST::MakePlan(a, L{FHD60, FHD60}).kind == K::REFUSE, "two with one timing: REFUSE");
  Check(MODELIST::MakePlan(a, L{FHD24FP}).kind == K::REFUSE, "3D only: REFUSE");

  Check(MODELIST::ScreenStays(&UHD30, &UHD30), "the screen in the chosen mode: it stays");
  Check(!MODELIST::ScreenStays(&UHD30, &UHD60), "another mode chosen: it is set");
  Check(!MODELIST::ScreenStays(&FHD60, &FHD60RB), "the same size and rate, another timing: it is set");
  Check(!MODELIST::ScreenStays<Mode>(nullptr, &UHD60), "no mode known on the screen: it is set");
  Check(!MODELIST::ScreenStays<Mode>(&UHD60, nullptr), "no mode chosen: it is set");
}

// ---- random lists ----

struct Lcg
{
  uint64_t s;
  uint32_t Next()
  {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    return static_cast<uint32_t>(s >> 33);
  }
  uint32_t Below(uint32_t n) { return n ? Next() % n : 0; }
};

std::vector<Mode> RandomList(Lcg& rng, const std::vector<Mode>& pool, bool allowDuplicate)
{
  std::vector<Mode> list;
  for (const Mode& m : pool)
    if (rng.Below(3) != 0)
      list.push_back(m);
  for (std::size_t i = list.size(); i > 1; --i)
    std::swap(list[i - 1], list[rng.Below(static_cast<uint32_t>(i))]);
  if (!list.empty() && rng.Below(3) != 0)
    list[rng.Below(static_cast<uint32_t>(list.size()))].type |= PREFERRED;
  if (allowDuplicate && !list.empty() && rng.Below(20) == 0)
    list.push_back(list[rng.Below(static_cast<uint32_t>(list.size()))]);
  return list;
}

void TestRandom(int runs)
{
  const std::vector<Mode> pool = {UHD60, UHD5994, UHD50, UHD30, UHD2997, UHD25, UHD24, UHD23976,
                                  FHD60, FHD5994, FHD50, FHD24, FHD23976, FHD60I, HD60, FHD24FP,
                                  FHD24TAB, FHD60SBS, QHD60, FHD60RB};
  Lcg rng{20261028};
  int planned = 0, remade = 0, refused = 0, same = 0, startMismatch = 0, treeFail = 0,
      keepFail = 0, indexFail = 0, identityFail = 0, stays = 0, sets = 0;
  const bool quiet = g_quiet;
  for (int run = 0; run < runs; ++run)
  {
    std::vector<Mode> before = RandomList(rng, pool, false);
    if (FindPreferredModeTranscribed(before) < 0)
      continue;
    std::vector<Mode> now = rng.Below(10) == 0 ? before : RandomList(rng, pool, true);
    if (rng.Below(15) == 0 && !now.empty())
    {
      now = before; // the same modes, another preferred
      for (auto& m : now)
        m.type &= ~PREFERRED;
      now[rng.Below(static_cast<uint32_t>(now.size()))].type |= PREFERRED;
    }
    if (MODELIST::PreferredPlace(now) != FindPreferredModeTranscribed(now))
      ++startMismatch;

    std::string setting = "DESKTOP";
    if (rng.Below(2) == 0)
    {
      const Mode& m = pool[rng.Below(static_cast<uint32_t>(pool.size()))];
      if (!(m.flags & MASK3D))
        setting = SettingOf(m);
    }
    Kodi start = Start(before, setting);
    if (rng.Below(3) == 0)
    {
      const int pick = RES_CUSTOM + static_cast<int>(rng.Below(static_cast<uint32_t>(
                                        start.res.size() - RES_CUSTOM)));
      start.gfx = pick;
      start.screen = *ModeOf(start.res, before, pick);
    }

    const MODELIST::Plan plan = MODELIST::MakePlan(before, now);
    ++planned;
    bool duplicate = false;
    for (std::size_t i = 0; i < now.size(); ++i)
      for (std::size_t j = i + 1; j < now.size(); ++j)
        duplicate = duplicate || MODELIST::SameTiming(now[i], now[j]);
    const bool sameList = MODELIST::SameList(before, now);
    const bool takeable = !now.empty() && !duplicate && MODELIST::PreferredPlace(now) >= 0;

    g_quiet = true;
    using K = MODELIST::Plan::Kind;
    Check(sameList == (plan.kind == K::SAME), "random: SAME exactly where the list is the same");
    if (!sameList)
    {
      Check(!takeable == (plan.kind == K::REFUSE), "random: REFUSE exactly where the list cannot be taken");
      if (plan.kind == K::REMADE)
        Check(plan.desktop == FindPreferredModeTranscribed(now), "random: the desktop is the start's");
    }
    const int f0 = g_failures;
    Kodi k = start;
    Refresh(k, now, Policy::TREE);
    if (takeable || sameList)
      Holds(start, k, now, "random tree");
    else
      Check(k.restartTold && k.gfx == start.gfx && k.current == start.current,
            "random tree: refused, nothing changed, a restart told");
    treeFail += g_failures - f0;
    if (plan.kind == K::REMADE)
      (k.modesets ? sets : stays)++;
    {
      const int failed = g_failures;
      const int checks = g_checks;
      g_silent = true;
      if (takeable && !sameList)
      {
        Kodi keep = start;
        Refresh(keep, now, Policy::KEEP);
        keepFail += Holds(start, keep, now, "random keep") > 0 ? 1 : 0;
        Kodi idx = start;
        Refresh(idx, now, Policy::BY_INDEX);
        indexFail += Holds(start, idx, now, "random by index") > 0 ? 1 : 0;
        Kodi ident = start;
        Refresh(ident, now, Policy::IDENTITY);
        identityFail += Holds(start, ident, now, "random identity") > 0 ? 1 : 0;
      }
      g_failures = failed;
      g_checks = checks;
      g_silent = false;
    }
    g_quiet = quiet;
    switch (plan.kind)
    {
      case K::SAME: ++same; break;
      case K::REMADE: ++remade; break;
      case K::REFUSE: ++refused; break;
    }
  }
  g_quiet = quiet;
  Check(startMismatch == 0, "random: PreferredPlace() is FindPreferredMode() (" +
                                std::to_string(startMismatch) + " lists differ)");
  Check(treeFail == 0, "random: the tree gives what a start gives on every list (" +
                           std::to_string(treeFail) + " failed checks)");
  std::printf("random: %d plans: %d same, %d made again (%d with the screen as it was, %d with a "
              "mode set), %d refused; lists where a start gives something else with the policy of "
              "the code before (KEEP): %d, a refresh by index: %d, the rule of a first fix (IDENTITY): %d\n",
              planned, same, remade, stays, sets, refused, keepFail, indexFail, identityFail);
  Check(keepFail > 0 && indexFail > 0 && identityFail > 0,
        "random: KEEP, BY_INDEX and IDENTITY are wrong in some cases");
}

// ---- Kodi on the panel of the machine while the display of its output is away (issue #61)

namespace OC = KODI::WINDOWING::GBM;

// Everything that lets Kodi go to the panel: each case below changes one thing
OC::DRMGoneFacts GoneReady()
{
  OC::DRMGoneFacts facts;
  facts.driver = "i915";
  facts.type = "DP";
  facts.knownDisplay = true;
  facts.lid = OC::DRMLid::OPEN;
  facts.quietMs = OC::GONE_PANEL_MS;
  facts.looked = true;
  facts.gone = true;
  facts.panel = true;
  facts.budget = true;
  return facts;
}

// The step, and whether a reason is given where it is not PANEL or LOOK (the log says why)
OC::DRMGoneStep GoneStep(const OC::DRMGoneFacts& facts)
{
  const char* why = nullptr;
  const OC::DRMGoneStep step = OC::WhenInUseGone(facts, why);
  const bool told = step == OC::DRMGoneStep::PANEL || step == OC::DRMGoneStep::LOOK ? why == nullptr
                                                                                    : why != nullptr;
  Check(told, "panel: a reason is told where Kodi does not go to the panel, none where it does");
  return step;
}

OC::DRMOutput OutputOf(const char* name, const char* type, bool connected)
{
  OC::DRMOutput output;
  output.name = name;
  output.type = type;
  output.device = "i915";
  output.connected = connected;
  output.usable = connected;
  return output;
}

void TestAmdPanel()
{
  using OC::CAmdPanelCheck;
  using Result = CAmdPanelCheck::Result;
  const std::string node = "/dev/dri/card0";
  auto panel = OutputOf("eDP-1", "eDP", true);
  auto glasses = OutputOf("DP-1", "DP", true);
  panel.device = glasses.device = "amdgpu";
  panel.edid = "panel";
  glasses.edid = "glasses";
  const OC::DRMLook seen{{node, "/dev/dri/card1"}, {{panel, glasses}, {}}, {true, true}};
  auto away = seen;
  auto& port = away.outputs[0][1];
  port.connected = port.usable = false;
  port.disconnected = true;
  port.edid.clear();

  constexpr int64_t start = 1000;
  constexpr int64_t first = start + OC::GONE_PANEL_MS;
  constexpr int64_t next = first + 2000;
  CAmdPanelCheck check;
  Check(check.Check(first, glasses, glasses.edid, away, node) == Result::STOP,
        "AMD: no USB removal, no change");
  check.Removed(start, glasses, glasses.edid, seen, node);
  Check(check.Check(first, glasses, glasses.edid, away, node) == Result::AGAIN &&
            check.Check(next - 1, glasses, glasses.edid, away, node) == Result::AGAIN &&
            check.Check(next, glasses, glasses.edid, away, node) == Result::CONFIRMED,
        "AMD: two explicit disconnects two seconds apart");
  const auto reject = [&](const OC::DRMLook& survey, const char* why)
  {
    check.Removed(start, glasses, glasses.edid, seen, node);
    Check(check.Check(first, glasses, glasses.edid, away, node) == Result::AGAIN &&
              check.Check(next, glasses, glasses.edid, survey, node) == Result::STOP &&
              !check.Since(next),
          why);
  };
  reject(seen, "AMD: glasses still connected or back, including unrelated USB removal");
  auto survey = away;
  survey.outputs[0][1].disconnected = false;
  reject(survey, "AMD: unknown is not a disconnect");
  survey = away;
  survey.read[0] = false;
  reject(survey, "AMD: failed survey cannot confirm a disconnect");
  survey = away;
  survey.read[1] = false;
  reject(survey, "AMD: an unread second GPU could have a connected display");
  survey = away;
  survey.outputs[0].pop_back();
  reject(survey, "AMD: no connector is not a disconnect");
  survey = away;
  survey.outputs[0][0].edid = "different panel";
  reject(survey, "AMD: the panel changed");
  survey = away;
  survey.outputs[0][0].connected = false;
  reject(survey, "AMD: the panel is no longer available");
  survey = away;
  survey.outputs[1].push_back(OutputOf("HDMI-A-1", "HDMI-A", true));
  reject(survey, "AMD: another graphics card with a screen");
  survey = away;
  survey.outputs[1].swap(survey.outputs[0]);
  reject(survey, "AMD: same output names on another device");
  check.Removed(start, glasses, glasses.edid, seen, node);
  Check(check.Check(first, glasses, "different glasses", away, node) == Result::STOP,
        "AMD: display changed during the wait");
  check.Removed(start, glasses, glasses.edid, seen, node);
  Check(!check.Since(start + 60001), "AMD: an old USB event expires");
  check.Removed(start, glasses, glasses.edid, seen, node);
  check.Cancel();
  Check(!check.Since(first), "AMD: a manual move cancels recovery");
  check.Removed(start, glasses, "", seen, node);
  Check(!check.Since(first), "AMD: missing EDID of the old display");
  auto other = glasses;
  other.type = "HDMI-A";
  check.Removed(start, other, other.edid, seen, node);
  Check(!check.Since(first), "AMD: no recovery for HDMI");
  other = glasses;
  other.device = "nvidia-drm";
  check.Removed(start, other, other.edid, seen, node);
  Check(!check.Since(first), "AMD: the other GPU is outside this policy");

  auto facts = GoneReady();
  facts.driver = "amdgpu";
  facts.amdRemoval = true;
  facts.looked = false;
  Check(GoneStep(facts) == OC::DRMGoneStep::LOOK, "AMD: require a fresh survey");
  facts.looked = true;
  Check(GoneStep(facts) == OC::DRMGoneStep::WAIT, "AMD: no move on a single reading");
  facts.amdConfirmed = true;
  Check(GoneStep(facts) == OC::DRMGoneStep::PANEL, "AMD: confirmed loss permits recovery");
}

void TestGoneToPanel()
{
  using OC::DRMGoneStep;
  using OC::DRMLid;
  OC::DRMGoneFacts facts = GoneReady();
  Check(GoneStep(facts) == DRMGoneStep::PANEL,
        "panel: i915, DisplayPort, away 10 s with nothing played, the lid open: Kodi on the panel");
  facts.driver = "xe";
  Check(GoneStep(facts) == DRMGoneStep::PANEL, "panel: xe, the same");
  facts = GoneReady();
  facts.lid = DRMLid::UNKNOWN;
  Check(GoneStep(facts) == DRMGoneStep::PANEL, "panel: a lid that nothing tells counts as open");
  facts.lid = DRMLid::CLOSED;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: the lid closed: not now");
  facts = GoneReady();
  facts.playing = true;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: something plays: not now");
  facts.looked = false;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: something plays: the outputs are not even looked at");
  facts = GoneReady();
  facts.asleep = true;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: Kodi's display sleeps: not now");
  facts = GoneReady();
  facts.busy = true;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: a library is updated, or a recording runs: not now");
  // (a dialog that is open waits for an answer on a display that is not there)
  facts = GoneReady();
  facts.dialog = true;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: away 10 s with a dialog open: not yet");
  facts.quietMs = OC::GONE_PANEL_DIALOG_MS - 1;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: away just under 30 s with a dialog open: not yet");
  facts.quietMs = OC::GONE_PANEL_DIALOG_MS;
  Check(GoneStep(facts) == DRMGoneStep::PANEL, "panel: away 30 s with a dialog open: Kodi on the panel");
  facts = GoneReady();
  facts.quietMs = OC::GONE_PANEL_MS - 1;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: away for less than 10 s: not yet");
  facts = GoneReady();
  facts.looked = false;
  facts.gone = facts.panel = facts.budget = false;
  Check(GoneStep(facts) == DRMGoneStep::LOOK, "panel: away 10 s: the outputs are looked at first");
  facts = GoneReady();
  facts.gone = false;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: the display is there again: Kodi stays");
  facts = GoneReady();
  facts.budget = false;
  Check(GoneStep(facts) == DRMGoneStep::STAY, "panel: the count of starts unasked spent: Kodi stays");
  facts = GoneReady();
  facts.spent = true;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: the count spent and nobody there since: not until a key");
  facts.looked = false;
  Check(GoneStep(facts) == DRMGoneStep::WAIT, "panel: ... and the outputs are not looked at meanwhile");
  facts = GoneReady();
  facts.panel = false;
  Check(GoneStep(facts) == DRMGoneStep::STAY, "panel: no panel with its display on the device: Kodi stays");
  facts = GoneReady();
  facts.knownDisplay = false;
  Check(GoneStep(facts) == DRMGoneStep::STAY,
        "panel: the EDID of the display that went is not known: Kodi stays");
  for (const char* driver : {"amdgpu", "nvidia-drm", "virtio_gpu"})
  {
    facts = GoneReady();
    facts.driver = driver;
    Check(GoneStep(facts) == DRMGoneStep::STAY, std::string("panel: not on ") + driver);
  }
  for (const char* type : {"HDMI-A", "eDP", "DVI-D"})
  {
    facts = GoneReady();
    facts.type = type;
    Check(GoneStep(facts) == DRMGoneStep::STAY, std::string("panel: not from a ") + type + " output");
  }

  // The count of starts that nobody asked for: room for the way to the panel and back
  const std::string edp = "eDP-1 (i915)";
  const std::string dp = "DP-1 (i915)";
  Check(OC::RoomToPanelAndBack({}, 2, edp, dp), "count: none made yet: room to the panel and back");
  Check(!OC::RoomToPanelAndBack({"HDMI-A-1 (i915)"}, 2, edp, dp),
        "count: one made already: no room for both ways");
  Check(OC::RoomToPanelAndBack({"HDMI-A-1 (i915)"}, 3, edp, dp), "count: three, one made: room");
  Check(!OC::RoomToPanelAndBack({edp}, 3, edp, dp), "count: the panel made already");
  Check(!OC::RoomToPanelAndBack({dp}, 3, edp, dp), "count: the display made already");

  // ... which starts anew once someone has used Kodi after the last of them
  constexpr int64_t started = 1000000;
  Check(!OC::UsedSince(started + 60000, 60000, started), "count: no key since Kodi started: as it was");
  Check(!OC::UsedSince(started + 60000, 70000, started), "count: the last key before Kodi started: as it was");
  Check(!OC::UsedSince(started + 60000, 58000, started), "count: a key within 5 s of the start: as it was");
  Check(OC::UsedSince(started + 60000, 0, started), "count: a key now: anew");
  Check(OC::UsedSince(started + 60000, 30000, started), "count: a key half a minute after the start: anew");

  // A USB device that came or went, and no word of the graphics driver: the display is looked at once
  Check(OC::CUsbLook::Applies("i915", "DP") && OC::CUsbLook::Applies("xe", "DP"), "USB: on DisplayPort of Intel");
  Check(!OC::CUsbLook::Applies("nvidia-drm", "DP") && !OC::CUsbLook::Applies("amdgpu", "DP") &&
            !OC::CUsbLook::Applies("i915", "HDMI-A") && !OC::CUsbLook::Applies("i915", "eDP") &&
            !OC::CUsbLook::Applies("", ""),
        "USB: nowhere else");
  {
    constexpr int64_t at = 5000000;
    OC::CUsbLook look;
    Check(!look.Due(at), "USB: nothing came or went: no look");
    look.Usb(at);
    Check(!look.Due(at + OC::USB_LOOK_MS - 1), "USB: not at once: the driver may still tell");
    Check(look.Due(at + OC::USB_LOOK_MS), "USB: 4 s and no word of the driver: a look");
    look.Usb(at + 3000);
    Check(!look.Due(at + 3000 + OC::USB_LOOK_MS - 1), "USB: another device: 4 s from that one");
    look.Heard(at + 3500);
    Check(!look.Due(at + 100000), "USB: the driver told of it meanwhile: no look");
    look.Usb(at + 3500 + OC::USB_LOOK_MS - 1);
    Check(!look.Due(at + 100000), "USB: the driver told of it just before: no look");
    look.Usb(at + 3500 + OC::USB_LOOK_MS);
    Check(look.Due(at + 100000), "USB: long after what the driver told: a look");
    look.Later(at + 200000);
    Check(!look.Due(at + 199999) && look.Due(at + 200000), "USB: put off, and owed all the same");
    look.Looked(at + 200000);
    Check(!look.Due(at + 900000), "USB: looked at: nothing owed");
    look.Usb(at + 201000);
    Check(!look.Due(at + 200000 + OC::USB_LOOK_AGAIN_MS - 1) && look.Due(at + 200000 + OC::USB_LOOK_AGAIN_MS),
          "USB: a device that comes and goes has a look every 15 s at most");
  }
  Check(OC::OtherThanKnown(0, false, "", "a"), "USB: the display has gone");
  Check(OC::OtherThanKnown(1, true, "a", "a"), "USB: the display that had gone is back");
  Check(!OC::OtherThanKnown(0, true, "", "a"), "USB: gone, and known to be");
  Check(!OC::OtherThanKnown(1, false, "a", "a"), "USB: there, and the same");
  Check(OC::OtherThanKnown(1, false, "b", "a"), "USB: there, and another EDID (3D glasses in 2D now)");
  Check(!OC::OtherThanKnown(1, false, "", "a") && !OC::OtherThanKnown(1, false, "b", ""),
        "USB: an EDID that is not known tells nothing");
  Check(!OC::OtherThanKnown(-1, false, "", "a") && !OC::OtherThanKnown(-1, true, "", "a"),
        "USB: outputs that could not be looked at tell nothing");
  {
    OC::DRMLook look;
    look.nodes = {"/dev/dri/card0", "/dev/dri/card1"};
    look.read = {true, true};
    OC::DRMOutput glasses;
    glasses.name = "DP-1";
    glasses.connected = true;
    glasses.edid = "glasses";
    OC::DRMOutput away = glasses;
    away.name = "DP-2";
    away.connected = false;
    OC::DRMOutput other = glasses;
    other.edid = "another card";
    look.outputs = {{glasses, away}, {other}};
    Check(OC::EdidInLook(look, "/dev/dri/card0", "DP-1") == "glasses" &&
              OC::EdidInLook(look, "/dev/dri/card1", "DP-1") == "another card" &&
              OC::EdidInLook(look, "/dev/dri/card0", "DP-2").empty() &&
              OC::EdidInLook(look, "/dev/dri/card0", "DP-3").empty(),
          "USB: the EDID of that output of that card, while its display is there");
    look.read = {false, true};
    Check(OC::EdidInLook(look, "/dev/dri/card0", "DP-1").empty(), "USB: none of a card that was not read");
  }

  // The display, by its EDID
  const std::vector<uint8_t> edidA = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x10, 0x20};
  std::vector<uint8_t> edidB = edidA;
  edidB.back() = 0x21;
  Check(OC::EdidSum({}).empty(), "EDID: none, no sum");
  Check(OC::EdidSum({'a'}) == "af63dc4c8601ec8c", "EDID: the sum is FNV-1a of 64 bits");
  Check(OC::EdidSum(edidA).size() == 16 && OC::EdidSum(edidA) != OC::EdidSum(edidB),
        "EDID: one byte apart, another sum");

  // The note, and the way back
  const OC::DRMGoneNote goneNote{edp, dp, OC::EdidSum(edidA)};
  const OC::DRMGoneNote parsed = OC::ParseGoneNote(OC::GoneNoteText(goneNote));
  Check(parsed.panel == edp && parsed.gone == dp && parsed.edid == goneNote.edid, "note: read as written");
  Check(OC::ParseGoneNote("panel eDP-1 (i915)\ngone DP-1 (i915)\n").gone.empty(),
        "note: without its EDID, none");
  Check(OC::ParseGoneNote("").panel.empty(), "note: empty, none");
  const OC::DRMOutput panelOut = OutputOf("eDP-1", "eDP", true);
  OC::DRMOutput backOut = OutputOf("DP-1", "DP", true);
  backOut.edid = OC::EdidSum(edidA);
  Check(OC::ReturnsUnasked(goneNote, panelOut, backOut),
        "back: the same display on its output: Kodi goes back without a question");
  OC::DRMOutput other = backOut;
  other.edid = OC::EdidSum(edidB);
  Check(!OC::ReturnsUnasked(goneNote, panelOut, other),
        "back: another display on that output (another EDID): the question");
  other = backOut;
  other.edid.clear();
  Check(!OC::ReturnsUnasked(goneNote, panelOut, other), "back: an EDID that was not read: the question");
  other = backOut;
  other.name = "DP-2";
  Check(!OC::ReturnsUnasked(goneNote, panelOut, other), "back: the same display on another output: the question");
  Check(!OC::ReturnsUnasked(goneNote, OutputOf("HDMI-A-1", "HDMI-A", true), backOut),
        "back: Kodi not on the panel it was started on for it: the question");
  Check(!OC::ReturnsUnasked(OC::DRMGoneNote(), panelOut, backOut), "back: no note: the question");

  // The lid, the driver, and what a look shows
  Check(OC::LidOfAcpiState("state:      open\n") == DRMLid::OPEN, "lid: open");
  Check(OC::LidOfAcpiState("state:      closed\n") == DRMLid::CLOSED, "lid: closed");
  Check(OC::LidOfAcpiState("state:      unsupported\n") == DRMLid::UNKNOWN &&
            OC::LidOfAcpiState("") == DRMLid::UNKNOWN,
        "lid: unsupported, or nothing: not known");
  Check(OC::DriverOfDevice("i915") == "i915" && OC::DriverOfDevice("i915 0000:00:02.0") == "i915",
        "driver: of a device name, with or without its place");
  OC::DRMLook seen;
  seen.nodes = {"/dev/dri/card0", "/dev/dri/card1"};
  OC::DRMOutput hmd = OutputOf("eDP-2", "eDP", true);
  hmd.nonDesktop = true;
  seen.outputs = {{hmd, OutputOf("DP-1", "DP", false), OutputOf("eDP-1", "eDP", true)},
                  {OutputOf("HDMI-A-1", "HDMI-A", true)}};
  seen.read = {true, true};
  Check(OC::ConnectedInLook(seen, "/dev/dri/card0", "DP-1") == 0 &&
            OC::ConnectedInLook(seen, "/dev/dri/card0", "eDP-1") == 1,
        "look: the output in use not connected, the panel connected");
  Check(OC::ConnectedInLook(seen, "/dev/dri/card9", "DP-1") == -1, "look: another device: not known");
  Check(OC::PanelOfDevice(seen, "/dev/dri/card0").name == "eDP-1",
        "look: the panel of the device in use, not a head-mounted display");
  Check(OC::PanelOfDevice(seen, "/dev/dri/card1").name.empty(), "look: no panel on the other device");
  seen.read = {false, true};
  Check(OC::ConnectedInLook(seen, "/dev/dri/card0", "DP-1") == -1 &&
            OC::PanelOfDevice(seen, "/dev/dri/card0").name.empty(),
        "look: a device that could not be asked tells nothing");
}

// ---- the mode a start takes where the console left the output in one (issue #61)

// The fields of RESOLUTION_INFO that MODELIST::SameResolution() compares, as
// CDRMUtils::GetResolutionInfo() fills them where the size of the interface is not limited
struct Res
{
  int iScreenWidth = 0, iScreenHeight = 0, iWidth = 0, iHeight = 0;
  float fRefreshRate = 0;
  unsigned dwFlags = 0;
};

Res ResOf(const Mode& m)
{
  const Info i = InfoOf(m, -1);
  Res r;
  r.iScreenWidth = r.iWidth = i.w;
  r.iScreenHeight = r.iHeight = i.h;
  r.fRefreshRate = i.refresh;
  r.dwFlags = i.flags;
  return r;
}

// A start of Kodi on an output that the console left on in a mode: FindCrtc() takes that mode where
// MODELIST::StartsInConsoleMode() says so, else FindPreferredMode() takes the one the display prefers;
// UpdateResolutions() makes the desktop resolution of the mode taken (Make()). desktopSet: one of the
// resolutions is the desktop one (else RES_DESKTOP keeps what it holds before any is made: no mode)
struct Started
{
  bool consoleMode = false;
  int place = -1; // the place of the mode taken where it is FindPreferredMode()'s
  Info desktop;
  bool desktopSet = false;
};

Started StartFrom(const Mode& console, const std::vector<Mode>& modes)
{
  Started s;
  Info current;
  if (MODELIST::StartsInConsoleMode(console, modes, ResOf))
  {
    s.consoleMode = true;
    current = InfoOf(console, -1);
  }
  else
  {
    s.place = FindPreferredModeTranscribed(modes);
    if (s.place >= 0)
      current = InfoOf(modes[s.place], s.place);
  }
  const std::vector<Info> list = Make(modes, current);
  s.desktop = list[RES_DESKTOP];
  s.desktopSet = s.desktop.place >= 0;
  return s;
}

void TestStartMode()
{
  // AR glasses switched to 3D before the PC started (issue #61, Xreal Air 1 on Intel): one mode,
  // 3840x1200 at 60 Hz (its timing is a model: the reports do not carry that EDID); the console lit
  // them in 640x480 at 60 Hz (25175 kHz), which they do not list
  const Mode glasses3D = Pref(M("3840x1200 60 Hz", 296400, 3840, 3888, 3920, 4000, 1200, 1203, 1209, 1235, 60));
  const Mode vga = M("640x480 60 Hz", 25175, 640, 656, 752, 800, 480, 490, 492, 525, 60, 0);
  const std::vector<Mode> glasses = {glasses3D};
  Check(!MODELIST::StartsInConsoleMode(vga, glasses, ResOf),
        "start: 640x480, which the glasses do not list, is not the mode Kodi starts in");
  const Started g = StartFrom(vga, glasses);
  Check(!g.consoleMode && g.place == 0, "start: the glasses, Kodi starts in the mode they prefer");
  Check(g.desktopSet && g.desktop.w == 3840 && g.desktop.h == 1200,
        "start: the glasses, the desktop resolution is 3840x1200, one of the resolutions");

  // A TV that the console lit in one of its modes: Kodi starts in it, as before
  const std::vector<Mode> tv = {Pref(UHD60), UHD5994, UHD50, UHD24, FHD60, FHD5994, FHD50, FHD24, FHD24FP, HD60};
  Check(MODELIST::StartsInConsoleMode(FHD60, tv, ResOf), "start: 1080p60 of the TV, Kodi starts in it");
  const Started t = StartFrom(FHD60, tv);
  Check(t.consoleMode && t.desktopSet && t.desktop.w == 1920 && t.desktop.refresh == InfoOf(FHD60, 4).refresh,
        "start: 1080p60 of the TV is the desktop resolution");
  Check(MODELIST::StartsInConsoleMode(FHD24, tv, ResOf),
        "start: 1080p24 of the TV, listed with its frame packing too, Kodi starts in it");
  // ... a mode with a 3D layout (a Kodi that ended in 3D) is none of the resolutions
  Check(!MODELIST::StartsInConsoleMode(FHD24FP, tv, ResOf),
        "start: 1080p24 frame packing, Kodi starts in the mode the TV prefers");
  // ... nor a mode of another refresh rate or timing of the same size
  const std::vector<Mode> sixty = {Pref(UHD60), FHD60, HD60};
  Check(!MODELIST::StartsInConsoleMode(FHD5994, sixty, ResOf),
        "start: 1080p59.94 that the display does not list, Kodi starts in the mode it prefers");
  Check(!MODELIST::StartsInConsoleMode(FHD60RB, sixty, ResOf),
        "start: 1080p60 of reduced blanking that the display does not list, Kodi starts in the mode it prefers");
  const Started r = StartFrom(FHD60RB, sixty);
  Check(!r.consoleMode && r.desktopSet && r.desktop.w == 3840, "start: ... the desktop resolution is the one it prefers");
  Check(!MODELIST::StartsInConsoleMode(FHD60, std::vector<Mode>(), ResOf), "start: a display with no mode, no console mode");
}

int main(int argc, char** argv)
{
  // (a mutant may end it halfway: what it said until then is counted, wherever a buffer would end)
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const int runs = argc > 1 ? std::atoi(argv[1]) : 20000;
  TestWhen();
  TestInTheWay();
  TestOf();
  TestLinkAssessedAgain();
  TestParts();
  TestStartMode();
  TestDialog();
  TestGone();
  TestGoneToPanel();
  TestAmdPanel();

  const auto count = [](Policy policy, const char* label)
  {
    const int failed = g_failures, checks = g_checks;
    g_silent = true;
    const int n = RunCases(policy, label);
    g_failures = failed;
    g_checks = checks;
    g_silent = false;
    return n;
  };
  const int keepFails = count(Policy::KEEP, "KEEP");
  const int indexFails = count(Policy::BY_INDEX, "BY_INDEX");
  const int identityFails = count(Policy::IDENTITY, "IDENTITY");
  std::printf("the cases: checks that fail with the policy of the code before (KEEP): %d; with a refresh "
              "by index: %d; with the rule of a first fix (IDENTITY): %d\n",
              keepFails, indexFails, identityFails);
  Check(keepFails > 0 && indexFails > 0 && identityFails > 0,
        "the cases tell KEEP, BY_INDEX and IDENTITY from the tree");
  RunCases(Policy::TREE, "TREE");

  TestRandom(runs);

  std::printf("%s: %d of %d checks failed\n", g_failures ? "FAILED" : "PASSED", g_failures, g_checks);
  return g_failures ? 1 : 0;
}
