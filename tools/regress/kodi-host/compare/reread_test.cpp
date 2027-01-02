// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// A picture profile chosen while the video plays, in the mappings that Hades made with it: the window system's own
// functions (reread_gen.py takes them from the tree), with mappings made here. What a profile gives is followed from
// the next picture; the peak, the gamut and the kind of output, which the display was told of, never move; and how
// the picture of the video goes out, for the comparison of two profiles.

#include "settings/HadesProfileCompare.h"
#include "windowing/gbm/ProfileMapping.h"

#include <atomic>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

namespace KODI::UTILS::PLAYBACK_SUMMARY
{
enum class State
{
  NONE,
  READY
};
}

namespace
{
int g_failed = 0;
int g_logs = 0;

void Check(bool ok, const char* what)
{
  g_failed += !ok;
  std::printf("%s%s\n", ok ? "ok   " : "FAIL ", what);
}
} // namespace

constexpr int LOGINFO = 1;
struct CLog
{
  template<typename... T>
  static void Log(int, const char*, T&&...)
  {
    ++g_logs;
  }
};
const char* dvbridge_hdr10_curve_name(dvbridge_hdr10_curve)
{
  return "";
}
std::string DVBrighterShapeText(int, int)
{
  return {};
}
bool dvbridge_hdr10_mapping_valid(const dvbridge_hdr10_mapping* m)
{
  return !m->enabled || (m->peak >= 10.0f && m->brightness >= 0 && m->brightness <= 4);
}

struct Bridge
{
  struct Info
  {
    bool mapped = false;
  } info;
  bool drawn = false;
  const Info* DrawnPictureInfo() const { return drawn ? &info : nullptr; }
};

struct CWinSystemGbmGLESContext
{
  struct WithoutProfile
  {
    bool profiled = false;
    dvbridge_hdr10_mapping mapping{};
  };
  using MakeMapping = std::function<dvbridge_hdr10_mapping(bool saved, bool* profiled)>;
  struct
  {
    bool lowLatency = false, tunnel = false;
    bool HeldLowLatency() const { return lowLatency; }
    bool HeldHdr10Tunnel() const { return tunnel; }
  } m_outputHandover;
  struct
  {
    KODI::UTILS::PLAYBACK_SUMMARY::State state = KODI::UTILS::PLAYBACK_SUMMARY::State::READY;
    KODI::UTILS::PLAYBACK_SUMMARY::State GetState() const { return state; }
  } m_playSummary;
  std::atomic<bool> m_dvProfileChanged{false}, m_profileMappingsChanged{false};
  std::atomic<unsigned> m_handChanges{0};
  static void HandTell(const char*, const dvbridge_hdr10_mapping&) {}
  bool m_tunnelWindow = false;
  bool m_dvSignalling = false, m_dvMenus = false, m_conversionCopied = false, m_dvConvertMappingPlain = false;
  std::unique_ptr<Bridge> m_dvConvertBridge;
  dvbridge_hdr10_mapping m_dvConvertMapping{}, m_dvLowLatencyMapping{};
  MakeMapping m_dvConvertMake, m_dvLowLatencyMake;
  WithoutProfile m_dvConvertWithout, m_dvLowLatencyWithout;

  void DVProfileChanged();
  void ProfileMappingsReread();
  KODI::SETTINGS::PROFILES::COMPARE::Route PictureProfileRoute() const;
};

#include "reread_window.inc"

int main()
{
  using KODI::SETTINGS::PROFILES::COMPARE::Route;
  dvbridge_hdr10_mapping told{};
  told.enabled = true;
  told.peak = 1000.0f;
  told.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
  told.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
  told.trims = true;

  CWinSystemGbmGLESContext window;
  int made = 0;
  dvbridge_hdr10_mapping saved = told, profile = told;
  bool profiled = false;
  const auto make = [&](bool asSaved, bool* gave)
  {
    ++made;
    if (gave)
      *gave = profiled;
    return asSaved ? saved : profile;
  };
  window.m_dvConvertMapping = told;
  window.m_dvConvertMake = make;

  window.ProfileMappingsReread();
  Check(made == 0 && dvbridge_hdr10_mapping_same(&window.m_dvConvertMapping, &told),
        "without a change of profile nothing is made again");

  profiled = true;
  profile.curve = DVBRIDGE_HDR10_CURVE_BT2390;
  profile.trims = false;
  profile.trims_off = 2;
  profile.expand = DVBRIDGE_EXPAND_HIGHLIGHTS;
  profile.expand_start = 200;
  profile.expand_held = 40;
  profile.brightness = 2;
  profile.highlight_detail = 0.3f;
  window.DVProfileChanged();
  Check(window.m_dvProfileChanged && made == 0, "a change is only told, for the thread that draws");
  window.ProfileMappingsReread();
  Check(dvbridge_hdr10_mapping_same(&window.m_dvConvertMapping, &profile) && g_logs == 1,
        "the next picture has all that the profile gives, and the log says it once");
  Check(window.m_dvConvertWithout.profiled && dvbridge_hdr10_mapping_same(&window.m_dvConvertWithout.mapping, &told),
        "the analyser compares with the settings saved");
  const int once = made;
  window.ProfileMappingsReread();
  Check(made == once, "and only the first picture after the change reads it");

  // the settings of the display changed meanwhile: the TV was told of those of the start
  profile.peak = 4000.0f;
  profile.gamut = DVBRIDGE_HDR10_GAMUT_BT2020;
  profile.black = 0.1f;
  profile.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
  window.DVProfileChanged();
  window.ProfileMappingsReread();
  const auto& now = window.m_dvConvertMapping;
  Check(now.peak == 1000.0f && now.gamut == DVBRIDGE_HDR10_GAMUT_P3_D65 && now.black == 0.0f &&
            now.curve == DVBRIDGE_HDR10_CURVE_SPLINE,
        "what the display was told of stays: only the profile is followed");

  const dvbridge_hdr10_mapping kept = now;
  profile.brightness = 9;
  window.DVProfileChanged();
  window.ProfileMappingsReread();
  Check(dvbridge_hdr10_mapping_same(&window.m_dvConvertMapping, &kept), "a mapping that cannot be used changes nothing");
  profile = {};
  window.DVProfileChanged();
  window.ProfileMappingsReread();
  Check(dvbridge_hdr10_mapping_same(&window.m_dvConvertMapping, &kept), "nor one that is off now");
  profile = told;
  profile.target = DVBRIDGE_HDR10_TARGET_SDR;
  window.DVProfileChanged();
  window.ProfileMappingsReread();
  Check(dvbridge_hdr10_mapping_same(&window.m_dvConvertMapping, &kept), "nor one of another kind of output");

  profile = told;
  profiled = false;
  window.DVProfileChanged();
  window.ProfileMappingsReread();
  Check(dvbridge_hdr10_mapping_same(&window.m_dvConvertMapping, &told) && !window.m_dvConvertWithout.profiled,
        "none again: the mapping of the start, with nothing to compare");

  // Low-Latency by its own
  window.m_dvLowLatencyMapping = told;
  window.m_dvLowLatencyMake = [&](bool, bool* gave)
  {
    if (gave)
      *gave = true;
    auto m = told;
    m.expand = DVBRIDGE_EXPAND_MIDTONES;
    return m;
  };
  window.DVProfileChanged();
  window.ProfileMappingsReread();
  Check(window.m_dvLowLatencyMapping.expand == DVBRIDGE_EXPAND_MIDTONES && window.m_dvLowLatencyWithout.profiled &&
            window.m_dvConvertMapping.expand == DVBRIDGE_EXPAND_OFF,
        "the mapping of Low-Latency follows its own");

  // ---- how the picture goes out
  CWinSystemGbmGLESContext out;
  const auto route = [&out]() { return out.PictureProfileRoute(); };
  Check(route() == Route::AS_IT_IS, "pictures that Kodi draws go out as they are");
  out.m_playSummary.state = KODI::UTILS::PLAYBACK_SUMMARY::State::NONE;
  Check(route() == Route::UNKNOWN, "nothing is said before the output has settled");
  out.m_playSummary.state = KODI::UTILS::PLAYBACK_SUMMARY::State::READY;
  out.m_dvSignalling = true;
  Check(route() == Route::DV_STANDARD, "native Dolby Vision that the TV maps");
  out.m_outputHandover.lowLatency = true;
  Check(route() == Route::DV_LOW_LATENCY, "... and that Hades maps");
  out.m_outputHandover.tunnel = true;
  Check(route() == Route::HDR_TUNNEL, "HDR over the tunnel goes out bit for bit");
  out.m_outputHandover = {};
  out.m_dvMenus = true;
  Check(route() == Route::AS_IT_IS, "the menus in Dolby Vision are no video of it");
  out.m_dvSignalling = out.m_dvMenus = false;
  out.m_dvConvertBridge = std::make_unique<Bridge>();
  Check(route() == Route::UNKNOWN, "a bridge that has drawn no picture says nothing");
  out.m_conversionCopied = true;
  out.m_dvConvertBridge->drawn = true;
  Check(route() == Route::AS_IT_IS, "a picture rebuilt and sent as mastered");
  out.m_dvConvertBridge->info.mapped = true;
  Check(route() == Route::DV_AS_HDR10, "Dolby Vision mapped to an HDR10 display");
  out.m_dvSignalling = out.m_outputHandover.tunnel = out.m_tunnelWindow = true;
  Check(route() == Route::DV_AS_HDR10, "... and so where it goes over the tunnel (3.1.1)");
  out.m_dvSignalling = out.m_outputHandover.tunnel = out.m_tunnelWindow = false;
  out.m_dvConvertMappingPlain = true;
  Check(route() == Route::HDR10_ADAPTED, "HDR10 adapted to it");
  out.m_dvConvertMapping.target = DVBRIDGE_HDR10_TARGET_SDR;
  Check(route() == Route::HDR_AS_SDR, "HDR10 mapped to SDR");
  out.m_dvConvertMappingPlain = false;
  Check(route() == Route::DV_AS_SDR, "Dolby Vision mapped to SDR");

  std::printf("%s\n", g_failed ? "SOME FAILED" : "ALL PASSED");
  return g_failed ? 1 : 0;
}
