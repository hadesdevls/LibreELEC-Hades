/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  hdr10menus_test.cpp: Hdr10Menus.h (videoscreen.hadeshdr10menus): when the menus may go out in HDR10 (Start(),
 *  every combination of what it asks against the order written here), what ends them (Stays(), and what it must not
 *  look at), which video takes the output from them (VideoTakes()), when a video that ends gives it back
 *  (AfterVideo(), every combination), how Dolby Vision for the menus gives way to them (GivesWay(), for every reason
 *  and count of failures, and over sequences of reasons as Kodi meets them), their static metadata (MetadataOf(),
 *  every white from 0 to 400 % against the values written here), the wait after a failure and what is told in the
 *  log. Prints FAIL lines and HDR10MENUS-TEST PASSED or FAILED last.
 */

#include "Hdr10Menus.h"

#include <cmath>
#include <cstdio>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

using KODI::WINDOWING::GBM::CDVMenus;
using KODI::WINDOWING::GBM::CHdr10Menus;
using Why = CHdr10Menus::Why;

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

static bool Bit(unsigned int v, int n)
{
  return ((v >> n) & 1u) != 0;
}

// ---- Start(): the order of the reasons, written out
static Why WantedStart(const CHdr10Menus::State& s, bool waiting)
{
  const std::vector<std::pair<bool, Why>> order = {
      {!s.setting, Why::SETTING},     {!s.hdrOn, Why::HDR_OFF},  {s.asSdr, Why::AS_SDR},
      {s.dolbyVision, Why::DOLBY_VISION}, {s.video, Why::VIDEO}, {s.asleep, Why::ASLEEP},
      {!s.settled, Why::LOOK},        {s.busy, Why::BUSY},       {s.regions, Why::REGIONS},
      {s.stereo, Why::STEREO},        {!s.display, Why::DISPLAY}, {waiting, Why::FAILED},
  };
  for (const auto& [holds, why] : order)
    if (holds)
      return why;
  return Why::NONE;
}

static CHdr10Menus::State StateOf(unsigned int v)
{
  CHdr10Menus::State s;
  s.setting = Bit(v, 0);
  s.hdrOn = Bit(v, 1);
  s.asSdr = Bit(v, 2);
  s.dolbyVision = Bit(v, 3);
  s.video = Bit(v, 4);
  s.asleep = Bit(v, 5);
  s.settled = Bit(v, 6);
  s.busy = Bit(v, 7);
  s.regions = Bit(v, 8);
  s.stereo = Bit(v, 9);
  s.display = Bit(v, 10);
  return s;
}

static void TestStart()
{
  unsigned int none = 0;
  for (unsigned int v = 0; v < (1u << 12); ++v)
  {
    const CHdr10Menus::State s = StateOf(v);
    const bool waiting = Bit(v, 11);
    const Why got = CHdr10Menus::Start(s, waiting);
    const Why want = WantedStart(s, waiting);
    CHECK(got == want, "Start(%03x): %s, wanted %s", v, CHdr10Menus::Text(got), CHdr10Menus::Text(want));
    if (got == Why::NONE)
      none++;
  }
  // (one combination alone lets them start: the setting, HDR on, HDR10 as HDR, Dolby Vision giving way, nothing
  // playing, awake, settled, nothing on the output, whole redraws, 2D, a display of HDR10, no failure waited for)
  CHECK(none == 1, "Start(): %u combinations let them start, not 1", none);
}

// ---- Stays(): what ends them, and what it does not look at (a video is handled where it starts, Dolby Vision
// for the menus ends them itself)
static void TestStays()
{
  for (unsigned int v = 0; v < (1u << 7); ++v)
  {
    CHdr10Menus::State s;
    s.setting = Bit(v, 0);
    s.hdrOn = Bit(v, 1);
    s.asSdr = Bit(v, 2);
    s.asleep = Bit(v, 3);
    s.stereo = Bit(v, 4);
    const bool hotplug = Bit(v, 5);
    const bool game = Bit(v, 6);
    const Why want = !s.setting ? Why::SETTING
                     : !s.hdrOn ? Why::HDR_OFF
                     : s.asSdr  ? Why::AS_SDR
                     : s.asleep ? Why::ASLEEP
                     : hotplug  ? Why::LOOK
                     : game     ? Why::VIDEO
                     : s.stereo ? Why::STEREO
                                : Why::NONE;
    // what Stays() must not look at, each way
    for (unsigned int o = 0; o < (1u << 6); ++o)
    {
      CHdr10Menus::State t = s;
      t.dolbyVision = Bit(o, 0);
      t.video = Bit(o, 1);
      t.busy = Bit(o, 2);
      t.regions = Bit(o, 3);
      t.display = Bit(o, 4);
      t.settled = Bit(o, 5);
      const Why got = CHdr10Menus::Stays(t, hotplug, game);
      CHECK(got == want, "Stays(%02x, other %02x): %s, wanted %s", v, o, CHdr10Menus::Text(got),
            CHdr10Menus::Text(want));
    }
  }
}

// ---- VideoTakes(): HDR10 that goes out as HDR10 alone
static void TestVideoTakes()
{
  for (unsigned int v = 0; v < 16; ++v)
  {
    const bool pq = Bit(v, 0), asSdr = Bit(v, 1), native = Bit(v, 2), stereo = Bit(v, 3);
    const bool want = v == 1; // PQ, not as SDR, not native, not 3D
    CHECK(CHdr10Menus::VideoTakes(pq, asSdr, native, stereo) == want,
          "VideoTakes(pq %d, as SDR %d, native %d, 3D %d): %d, wanted %d", pq, asSdr, native, stereo, !want, want);
  }
}

// ---- AfterVideo(): every combination; one alone gives the output back
static void TestAfterVideo()
{
  unsigned int back = 0;
  for (unsigned int v = 0; v < (1u << 13); ++v)
  {
    CHdr10Menus::After a;
    a.setting = Bit(v, 0);
    a.hdrOn = Bit(v, 1);
    a.asSdr = Bit(v, 2);
    a.dolbyVision = Bit(v, 3);
    a.signalled = Bit(v, 4);
    a.composite = Bit(v, 5);
    a.native = Bit(v, 6);
    a.asleep = Bit(v, 7);
    a.regions = Bit(v, 8);
    a.stereo = Bit(v, 9);
    a.hotplug = Bit(v, 10);
    a.display = Bit(v, 11);
    const bool waiting = Bit(v, 12);
    const bool want = a.setting && a.hdrOn && !a.asSdr && !a.dolbyVision && a.signalled && a.composite &&
                      !a.native && !a.asleep && !a.regions && !a.stereo && !a.hotplug && a.display && !waiting;
    const bool got = CHdr10Menus::AfterVideo(a, waiting);
    CHECK(got == want, "AfterVideo(%04x): %d, wanted %d", v, got, want);
    if (got)
      back++;
  }
  CHECK(back == 1, "AfterVideo(): %u combinations give the output back, not 1", back);
}

// ---- GivesWay(): every reason of Dolby Vision for the menus, with 0 to 5 failures
static const char* WayName(std::optional<bool> w)
{
  return !w ? "nothing new" : *w ? "gives way" : "does not";
}

static void TestGivesWay()
{
  using DV = CDVMenus::Why;
  const std::vector<std::pair<DV, const char*>> lasting = {
      {DV::SETTING, "SETTING"}, {DV::NATIVE_OFF, "NATIVE_OFF"}, {DV::DISABLED, "DISABLED"},
      {DV::SIGNAL, "SIGNAL"},   {DV::WINDOW, "WINDOW"},         {DV::DISPLAY, "DISPLAY"},
      {DV::REGIONS, "REGIONS"}, {DV::STEREO, "STEREO"},         {DV::SDR_OFF, "SDR_OFF"},
      {DV::NOT_KEPT, "NOT_KEPT"}};
  const std::vector<std::pair<DV, const char*>> passing = {
      {DV::VIDEO, "VIDEO"}, {DV::BUSY, "BUSY"}, {DV::ASLEEP, "ASLEEP"}, {DV::LOOK, "LOOK"}};
  for (unsigned int failures = 0; failures <= 5; ++failures)
  {
    std::optional<bool> w = CHdr10Menus::GivesWay(DV::NONE, failures);
    CHECK(w.has_value() && !*w, "GivesWay(NONE, %u): %s, wanted: does not", failures, WayName(w));
    for (const auto& [why, name] : lasting)
    {
      w = CHdr10Menus::GivesWay(why, failures);
      CHECK(w.has_value() && *w, "GivesWay(%s, %u): %s, wanted: gives way", name, failures, WayName(w));
    }
    for (const auto& [why, name] : passing)
    {
      w = CHdr10Menus::GivesWay(why, failures);
      CHECK(!w.has_value(), "GivesWay(%s, %u): %s, wanted: nothing new", name, failures, WayName(w));
    }
    w = CHdr10Menus::GivesWay(DV::FAILED, failures);
    if (failures >= 3)
      CHECK(w.has_value() && *w, "GivesWay(FAILED, %u): %s, wanted: gives way", failures, WayName(w));
    else
      CHECK(!w.has_value(), "GivesWay(FAILED, %u): %s, wanted: nothing new", failures, WayName(w));
  }
}

// ... and over sequences of reasons, as DVMenusUpdate() keeps the answer (m_dvMenusLetHdr10, false at the start)
// and Hdr10MenusState() reads it: whether the menus may go out in HDR10 after each look
static bool Let(const std::vector<std::pair<CDVMenus::Why, unsigned int>>& looks)
{
  bool let = false;
  for (const auto& [why, failures] : looks)
    if (const auto way = CHdr10Menus::GivesWay(why, failures))
      let = *way;
  return let;
}

static void TestSequences()
{
  using DV = CDVMenus::Why;
  struct Case
  {
    const char* what;
    std::vector<std::pair<DV, unsigned int>> looks;
    bool let;
  };
  const std::vector<Case> cases = {
      {"no look yet", {}, false},
      {"Dolby Vision for the menus off", {{DV::SETTING, 0}}, true},
      {"a display without Dolby Vision, then a video and what it left", {{DV::DISPLAY, 0}, {DV::VIDEO, 0}, {DV::BUSY, 0}},
       true},
      {"Dolby Vision possible, then a video: Dolby Vision after it", {{DV::NONE, 0}, {DV::VIDEO, 0}, {DV::BUSY, 0}},
       false},
      {"a video right after the start: nothing known", {{DV::VIDEO, 0}, {DV::BUSY, 0}, {DV::LOOK, 0}}, false},
      {"Dolby Vision failed once and twice: it is waited for", {{DV::NONE, 0}, {DV::FAILED, 1}, {DV::FAILED, 2}},
       false},
      {"Dolby Vision failed a third time", {{DV::NONE, 0}, {DV::FAILED, 1}, {DV::FAILED, 2}, {DV::FAILED, 3}}, true},
      {"not kept in this signal", {{DV::NOT_KEPT, 0}}, true},
      {"another display that takes Dolby Vision, after a look", {{DV::DISPLAY, 0}, {DV::LOOK, 0}, {DV::NONE, 0}},
       false},
      {"asleep and woken, the display as before", {{DV::WINDOW, 0}, {DV::ASLEEP, 0}, {DV::WINDOW, 0}}, true},
  };
  for (const auto& c : cases)
    CHECK(Let(c.looks) == c.let, "%s: the menus %s go out in HDR10, wanted %s", c.what,
          Let(c.looks) ? "may" : "may not", c.let ? "may" : "may not");
}

// ---- MetadataOf(): written out for every white
static constexpr int WHITE_FROM = 0;
static constexpr int WHITE_TO = 400;

static void TestMetadata()
{
  for (int percent = WHITE_FROM; percent <= WHITE_TO; ++percent)
  {
    const int p = percent < 25 ? 25 : percent > 300 ? 300 : percent;
    const int white = static_cast<int>(std::lround(2.03 * p));
    const CHdr10Menus::Metadata m = CHdr10Menus::MetadataOf(percent);
    CHECK(m.maxCll == white && m.maxFall == white, "MetadataOf(%d): MaxCLL %d MaxFALL %d, wanted %d", percent,
          m.maxCll, m.maxFall, white);
    CHECK(m.maxLuminance == (white > 100 ? white : 100), "MetadataOf(%d): the mastering display's peak %d", percent,
          m.maxLuminance);
    CHECK(m.minLuminance == 1, "MetadataOf(%d): its black %d (0.0001 cd/m2), wanted 1", percent, m.minLuminance);
    // BT.709 and D65, in units of 0.00002
    CHECK(m.primaries[0][0] == 32000 && m.primaries[0][1] == 16500 && m.primaries[1][0] == 15000 &&
              m.primaries[1][1] == 30000 && m.primaries[2][0] == 7500 && m.primaries[2][1] == 3000,
          "MetadataOf(%d): the primaries are not those of BT.709 (red, green, blue)", percent);
    CHECK(m.whitePoint[0] == 15635 && m.whitePoint[1] == 16450, "MetadataOf(%d): the white point is not D65",
          percent);
  }
  // the values written out by hand: the default white, the least and the most
  CHECK(CHdr10Menus::MetadataOf(100).maxCll == 203, "the default white is 203 cd/m2 (BT.2408)");
  CHECK(CHdr10Menus::MetadataOf(25).maxCll == 51 && CHdr10Menus::MetadataOf(25).maxLuminance == 100,
        "the least white: MaxCLL 51, the mastering display at 100 cd/m2");
  CHECK(CHdr10Menus::MetadataOf(300).maxCll == 609 && CHdr10Menus::MetadataOf(300).maxLuminance == 609,
        "the most white: 609 cd/m2");
  // the picture carries them as fractions (x / 50000, the peak / 1, the black / 10000), and CWinSystemGbm::SetHDR()
  // takes them back as std::round(av_q2d(q) * 50000.0), std::round(av_q2d(q)), std::round(av_q2d(q) * 10000.0):
  // the same numbers come back, for every white
  for (int percent = WHITE_FROM; percent <= WHITE_TO; ++percent)
  {
    const CHdr10Menus::Metadata m = CHdr10Menus::MetadataOf(percent);
    for (const auto& xy : m.primaries)
      for (const uint16_t c : xy)
        CHECK(std::round(static_cast<double>(c) / 50000.0 * 50000.0) == c, "a primary of %u does not come back",
              c);
    for (const uint16_t c : m.whitePoint)
      CHECK(std::round(static_cast<double>(c) / 50000.0 * 50000.0) == c, "the white point's %u does not come back",
            c);
    CHECK(std::round(static_cast<double>(m.maxLuminance) / 1.0) == m.maxLuminance, "the peak does not come back");
    CHECK(std::round(static_cast<double>(m.minLuminance) / 10000.0 * 10000.0) == m.minLuminance,
          "the black does not come back");
  }
}

// ---- the wait after a failure, and what is told
static void TestPolicy()
{
  CHdr10Menus p;
  CHECK(!p.Waiting(0), "nothing failed: no wait");
  p.Failed(1000);
  CHECK(p.Waiting(1000 + 29999) && !p.Waiting(1000 + 30000), "the first wait is 30 s");
  p.Failed(100000);
  CHECK(p.Waiting(100000 + 299999) && !p.Waiting(100000 + 300000), "the second wait is 5 minutes");
  p.Failed(500000);
  CHECK(p.Waiting(500000 + 1000LL * 3600 * 24 * 365), "after the third: until forgiven");
  CHECK(p.Failures() == 3, "three failures counted, not %u", p.Failures());
  p.Forgive();
  CHECK(!p.Waiting(500001) && p.Failures() == 0, "forgiven: no wait");
  CHECK(p.Tell(Why::DISPLAY) && !p.Tell(Why::DISPLAY) && p.Tell(Why::VIDEO), "a reason is told once until another");
  p.TellAgain();
  CHECK(p.Tell(Why::VIDEO), "told again after TellAgain()");
  const std::vector<Why> debug = {Why::NONE, Why::SETTING, Why::DOLBY_VISION, Why::VIDEO,
                                  Why::ASLEEP, Why::LOOK, Why::BUSY};
  const std::vector<Why> info = {Why::HDR_OFF, Why::AS_SDR, Why::REGIONS, Why::STEREO, Why::DISPLAY, Why::FAILED};
  for (const Why w : debug)
    CHECK(!CHdr10Menus::Lasts(w), "%s is told for debugging only", CHdr10Menus::Text(w));
  for (const Why w : info)
    CHECK(CHdr10Menus::Lasts(w), "%s is told as information", CHdr10Menus::Text(w));
  for (const Why w : debug)
    CHECK(CHdr10Menus::Text(w)[0] != '\0', "a reason without words");
  for (const Why w : info)
    CHECK(CHdr10Menus::Text(w)[0] != '\0', "a reason without words");
  CHECK(std::string_view(CHdr10Menus::SETTING) == "videoscreen.hadeshdr10menus", "the setting's name");
}

int main()
{
  TestStart();
  TestStays();
  TestVideoTakes();
  TestAfterVideo();
  TestGivesWay();
  TestSequences();
  TestMetadata();
  TestPolicy();
  std::printf("%d checks, %d failed\n", checks, fails);
  std::printf("HDR10MENUS-TEST %s\n", fails ? "FAILED" : "PASSED");
  return fails ? 1 : 0;
}
