/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Initial picture conditions in the profile engine. Build with -I <Kodi tree>/xbmc.
 *  The profiles stage supplies TMPDIR for the file round trips.
 */

#include "settings/HadesProfilesFile.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace P = KODI::SETTINGS::PROFILES;
namespace F = P::FILES;

static int checks = 0;
static int failed = 0;

static void Need(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

static constexpr const char* SETTING = "videoscreen.hadesdvcm40";

static bool Valid(const std::string& id, int value)
{
  return id == SETTING && value >= 0 && value <= 4;
}

static std::optional<int> Current(const std::string& id)
{
  return id == SETTING ? std::optional<int>{3} : std::nullopt;
}

static void RoundTrips(const std::string& old, const std::string& now)
{
  const char* tmp = std::getenv("TMPDIR");
  std::string dir = std::string(tmp ? tmp : "") + "/profilevideo.XXXXXX";
  if (!tmp || !*tmp || !mkdtemp(dir.data()))
  {
    Need(false, "private test folder");
    return;
  }
  const auto valid = [&](const std::string& before, const std::string& after)
  {
    const std::string backup = dir + "/" + F::BACKUP_NAME;
    const auto list = P::Parse(after);
    if (!list)
    {
      Need(false, "profile list for the file test");
      return;
    }
    const auto out = F::Export(dir, *list, 2026, 12, 20);
    Need(out.outcome == F::Outcome::DONE && F::ReadLocal(out.path).bytes == after + "\n",
         "export is in the least version required, byte for byte");
    std::string kept = before;
    const auto save = [&](const std::vector<P::Profile>& profiles)
    {
      kept = P::Serialize(profiles);
      return true;
    };
    const auto yes = [](const auto&) { return F::Answer::YES; };
    const auto no = [](const auto&) { return F::Answer::NO; };
    Need(F::Import(out.path, backup, before, Valid, no, save).outcome == F::Outcome::DECLINED &&
             kept == before && !F::HasBackup(backup),
         "declining leaves the list and backup alone");
    Need(F::Import(out.path, backup, before, Valid, yes, save).outcome == F::Outcome::DONE &&
             kept == after && F::ReadLocal(backup).bytes == before + "\n",
         "confirmed import preserves the other version");
    Need(F::Undo(backup, Valid, no, save).outcome == F::Outcome::DECLINED && kept == after &&
             F::HasBackup(backup),
         "declining Undo preserves the import and backup");
    Need(F::Undo(backup, Valid, yes, save).outcome == F::Outcome::DONE && kept == before &&
             !F::HasBackup(backup),
         "Undo restores the other version byte for byte");
    if (out.outcome == F::Outcome::DONE)
      unlink(out.path.c_str());
  };
  valid(old, now);
  valid(now, old);
  Need(rmdir(dir.c_str()) == 0, "the folder is empty");
}

// (3.0) whether the video is shown in 3D, which the third version of the text says
static void CheckViews()
{
  using V = P::Views;
  const auto word = [](uint32_t, const std::string& fallback) { return fallback; };
  const std::string text = "v3;Glasses,sdr,*,*,*:*:*:*:3d,videoscreen.hadesdvcm40=1;Plain,sdr,*,*,*:1080:*:p:2d,"
                           "videoscreen.hadesdvcm40=2;Room,sdr,*,*,*:*:*:*:*,videoscreen.hadesdvcm40=3";
  const auto read = P::Parse(text);
  Need(read && read->size() == 3 && P::Serialize(*read) == text && P::ViewsMatter(*read),
       "3D, 2D and either are lossless");
  if (!read || read->size() != 3)
    return;
  const auto& list = *read;
  Need(list[0].video.views == V::IN_3D && list[1].video.views == V::IN_2D && list[2].video == P::VideoSpec{},
       "what each of them says");
  std::string why;
  Need(!P::Parse("v3;Room,sdr,*,*,*:1080:*:p:*,videoscreen.hadesdvcm40=3", &why) && why.find("v3") != std::string::npos,
       "the third version without a 3D condition is no second spelling of the second");
  for (const std::string bad : {"*:*:*:*", "*:*:*:*:", "*:*:*:*:3D", "*:*:*:*:1", "*:*:*:*:3d:*", "3d:*:*:*:*"})
    Need(!P::Parse("v3;Glasses,sdr,*,*,*:*:*:*:3d,videoscreen.hadesdvcm40=1;Bad,sdr,*,*," + bad +
                   ",videoscreen.hadesdvcm40=1"),
         "the entire list is refused for " + bad);
  Need(!P::Parse("v2;Glasses,sdr,*,*,*:*:*:*:3d,videoscreen.hadesdvcm40=1"), "the second version has no such value");
  // the least version that says it: a list without the condition is written as before
  Need(P::Serialize({list[2]}).starts_with("v1;"), "without conditions, the first version");
  auto second = list[1];
  second.video.views = V::UNSPECIFIED;
  Need(P::Serialize({second}) == "v2;Plain,sdr,*,*,*:1080:*:p,videoscreen.hadesdvcm40=2" && !P::ViewsMatter({second, list[2]}),
       "without the 3D condition, the second version");
  // a 3D video shown in 3D; one shown in 2D, and a 2D one in an output that shows 3D, are no 3D
  P::Facts f;
  f.kind = P::Kind::SDR;
  f.video = P::FirstPicture(1920, 1080, 24.0f, false, false, true);
  Need(f.video.views == V::UNSPECIFIED, "the first picture alone does not say it");
  for (const bool two : {false, true})
    for (const bool stereo : {false, true})
    {
      const V before = f.video.views;
      const bool changed = f.SetViews(two, stereo);
      Need(f.video.views == (two && stereo ? V::IN_3D : V::IN_2D) && changed == (f.video.views != before) &&
               f.twoViews == two && f.stereo == stereo && !f.SetViews(two, stereo),
           "shown in 3D: a video of two views while 3D is shown");
      const auto d = P::Decide(f, list, true, Valid, Current);
      Need(d.profile == (two && stereo ? 0 : 1) && d.checkedVideo, "the profile of what is shown");
      Need(P::ProfileReason(d, word).ends_with(two && stereo ? " · 3D" : " · 2D"), "and why");
    }
  const auto line = P::LogLine(f, P::Decide(f, list, true, Valid, Current));
  Need(line.find("progressive, shown in 3D, profile 1 \"Glasses\" applies (first match, anyxany, any fps, any, shown in 3D)") !=
           std::string::npos,
       "the log says both: " + line);
}

static void CheckReasons(const P::Facts& facts, const std::vector<P::Profile>& profiles)
{
  using P::Format;
  const auto word = [](uint32_t, const std::string& fallback) { return fallback; };
  const auto why = [&](const P::Decision& d) { return P::ProfileReason(d, word); };
  auto list = profiles;
  const auto choose = [&](int forced = -1)
  { return P::Decide(facts, list, true, Valid, Current, forced); };
  const auto selected = choose();
  Need(why(selected) == "1/2 · Automatic · DV · 1920×1080i · 59.94 fps · Mastering peak: ≤1000 cd/m² · Display",
       "only the criteria of the first matching rule, without the profile or display name");
  Need(why(choose(1)) == "2/2 · Manual", "a manual selection does not claim a rule matched");
  Need(why(choose(P::NO_PROFILE)) == "Manual · None (each setting as it is)", "distinguish the explicit opt-out");
  Need(why(P::Decide(facts, list, false, Valid, Current)).empty() &&
           why(P::Decide(facts, {}, true, Valid, Current)).empty(),
       "no explanation while disabled or before any rules exist");
  auto unknown = facts;
  unknown.kind = P::Kind::SDR;
  Need(why(P::Decide(unknown, list, true, Valid, Current)) == "Automatic · None (each setting as it is)",
       "distinguish an automatic miss");
  list[0].format = Format::DV5;
  Need(why(choose()) == "2/2 · Automatic · DV", "do not include failed or unspecified conditions");
  list[0].format = Format::DV7;
  list[0].video = {0, 1080, 0, P::Scan::UNSPECIFIED};
  list[0].peak = {false, 500, 1000};
  list[0].display = {};
  list[0].sets[0].value = *Current(SETTING);
  Need(why(choose()) == "1/2 · Automatic · DV P7 · *×1080 · Mastering peak: >500, ≤1000 cd/m²",
       "a match still has a reason when no setting changes");
  list[0].video = {1920, 0, 0, P::Scan::UNSPECIFIED};
  list[0].peak = {false, 999, 0};
  const auto limited = choose();
  Need(why(limited) == "1/2 · Automatic · DV P7 · 1920×* · Mastering peak: >999 cd/m²",
       "width alone and no upper bound");
  const auto translated = [](uint32_t id, const std::string& fallback) -> std::string
  {
    if (id == 52116)
      return "Auto";
    if (id == 52579)
      return "{0} peak";
    return fallback;
  };
  Need(P::ProfileReason(limited, translated) == "1/2 · Auto · DV P7 · 1920×* · >999 cd/m² peak",
       "localization can place the range before the label");
  auto d = selected;
  d.matched = {0, 0, 23976, P::Scan::PROGRESSIVE};
  d.peak = {};
  d.display = false;
  const std::pair<Format, const char*> formats[]{
      {Format::ANY_HDR, "HDR"}, {Format::DV, "DV"}, {Format::DV5, "DV P5"},
      {Format::DV7, "DV P7"}, {Format::DV8, "DV P8"}, {Format::HDR10, "HDR10"},
      {Format::HDR10PLUS, "HDR10+"}, {Format::HLG, "HLG"}};
  for (const auto& [format, tag] : formats)
  {
    d.format = format;
    Need(why(d) == std::string("1/2 · Automatic · ") + tag + " · p · 23.976 fps",
         std::string("format and rate for ") + tag);
  }
}

int main()
{
  const std::string old = "v1;Room,dv,*,*,videoscreen.hadesdvcm40=2";
  const std::string first = "v2;Fields,dv,0-1000,1E6D:0102:TV,1920:1080:59940:i,videoscreen.hadesdvcm40=1";
  const std::string text = first + ";Room,dv,*,*,*:*:*:*,videoscreen.hadesdvcm40=2";
  const auto parsed = P::Parse(text);
  Need(parsed && parsed->size() == 2 && P::Serialize(*parsed) == text,
       "a list with and without picture conditions is lossless");
  Need(P::Parse(old) && P::Serialize(*P::Parse(old)) == old, "v1 remains byte for byte");
  Need(!P::Parse("v2") && !P::Parse("v2;Room,dv,*,*,*:*:*:*,videoscreen.hadesdvcm40=2"),
       "an empty extension is not a second spelling of v1");
  Need(!P::Parse("v3" + text.substr(2)) && !P::Parse("v4" + text.substr(2)) && !P::Parse("v1" + text.substr(2)) &&
           !P::Parse("v2" + old.substr(2)) && !P::Parse(first + old.substr(2)),
       "a future version, a missing or unexpected field, and mixed layouts are refused");
  for (const std::string condition : {
           "0:*:*:*", "*:0:*:*", "01:*:*:*", "65536:*:*:*", "*:-1:*:*", "*:65536:*:*",
           "*:*:0:*", "*:*:23.976:*", "*:*:23977:*", "*:*:120001:*", "*:*:*:P", "*:*:*:unknown",
           "*:*:*", "*:*:*:p:x", "::60000:p", "1920:1080:60000:p,extra"})
    Need(!P::Parse(first + ";Invalid,dv,*,*," + condition + ",videoscreen.hadesdvcm40=1"),
         "the entire list must be refused for " + condition);
  Need(!P::Parse(first + ";Bad,dv,*,*,*:*:*:i,videoscreen.hadesdvnative=1"),
       "a condition cannot make a transport setting eligible");
  Need(P::Parse("v2;Max,dv,*,*,65535:65535:120000:p,videoscreen.hadesdvcm40=2").has_value(),
       "the upper bounds are inclusive");
  Need(P::PLAYBACK_RATES == std::array<int, 16>{0, 23976, 24000, 25000, 29970, 30000, 47952, 48000,
                                                50000, 59940, 60000, 95904, 96000, 100000, 119880, 120000},
       "the UI and parser distinguish fractional rates from integers");
  for (const int rate : P::PLAYBACK_RATES)
  {
    const auto token = rate ? std::to_string(rate) : "*";
    const auto rule = "v2;Rate,dv,*,*,*:*:" + token + ":p,videoscreen.hadesdvcm40=1";
    const auto read = P::Parse(rule);
    Need(read && P::Serialize(*read) == rule && P::FirstPicture(
             0, 0, static_cast<float>(rate) / 1000.0f, false, false, false).milliFps == rate,
         "playback rate round trip " + token);
  }

  using Scan = P::Scan;
  const P::VideoSpec picture{1920, 1080, 59940, Scan::INTERLACED};
  const auto fractional = P::FirstPicture(1920, 1080, 60000.0f / 1001.0f, false, true, false);
  Need(picture == fractional && P::FirstPicture(1920, 1080, 59.94f, false, true, false) == picture,
       "59.94 and 60000/1001 match the same configuration");
  Need(P::FirstPicture(0, 0, 24000.0f / 1001.0f, true, true, false) ==
           P::VideoSpec{0, 0, 23976, Scan::PROGRESSIVE},
       "a film reconstructed from fields is progressive at the rate of the film");
  Need(P::FirstPicture(3840, 1600, 24.0f, false, false, true) ==
           P::VideoSpec{3840, 1600, 24000, Scan::PROGRESSIVE},
       "24 fps, progressive, with a cropped decoded size");
  Need(P::FirstPicture(0, 0, 25.0f, false, true, true).scan == Scan::INTERLACED,
       "interlacing overrides a progressive declaration");
  for (const float fps : {0.0f, -1.0f, 4.95f, 120.01f, std::numeric_limits<float>::infinity(),
                          std::numeric_limits<float>::quiet_NaN()})
    Need(P::FirstPicture(0, 0, fps, false, false, false) == P::VideoSpec{},
         "unknown scan and unusable rate");
  Need(P::RateText(23976) == "23.976" && P::RateText(24000) == "24" &&
           P::RateText(59940) == "59.94" && P::RateText(120000) == "120",
       "readable rate labels preserve the distinction");

  if (parsed && parsed->size() == 2)
  {
    auto list = *parsed;
    P::Facts f;
    f.kind = P::Kind::DV7;
    f.peak = 1000;
    f.display = {false, 0x1E6D, 0x0102, "TV"};
    f.video = picture;
    CheckReasons(f, list);
    const auto pick = [&](const P::Facts& facts, int forced = -1)
    { return P::Decide(facts, list, true, Valid, Current, forced); };
    const auto chosen = pick(f);
    Need(chosen.profile == 0 && chosen.checkedVideo && chosen.matched == picture &&
             chosen.applied.size() == 1 && chosen.applied[0].was == 3 && P::ValueFor(chosen, SETTING) == 1,
         "the first compatible rule wins without changing the saved setting");
    const auto why = P::LogLine(f, chosen);
    Need(why.find("first picture 1920x1080, 59.94 fps, interlaced") != std::string::npos &&
             why.find("profile 1 \"Fields\" applies (first match, 1920x1080, 59.94 fps, interlaced)") !=
                 std::string::npos,
         "the log explains the selected rule and facts");
    for (unsigned ruleMask = 0; ruleMask < 16; ++ruleMask)
    {
      list[0].video = {ruleMask & 1 ? 1920u : 0u, ruleMask & 2 ? 1080u : 0u,
                       ruleMask & 4 ? 59940 : 0, ruleMask & 8 ? Scan::INTERLACED : Scan::UNSPECIFIED};
      bool all = true;
      for (unsigned changed = 0; changed < 16; ++changed)
      {
        auto g = f;
        const int expected = (changed & ruleMask) ? 1 : 0;
        g.video = {changed & 1 ? 3840u : 1920u, changed & 2 ? 1600u : 1080u, changed & 4 ? 60000 : 59940,
                   changed & 8 ? Scan::PROGRESSIVE : Scan::INTERLACED};
        all &= pick(g).profile == expected;
        g.video = {changed & 1 ? 0u : 1920u, changed & 2 ? 0u : 1080u, changed & 4 ? 0 : 59940,
                   changed & 8 ? Scan::UNSPECIFIED : Scan::INTERLACED};
        all &= pick(g).profile == expected;
      }
      Need(all, "different and unknown values, condition mask " + std::to_string(ruleMask));
    }
    auto g = f;
    g.display.product++;
    Need(pick(g).profile == 1, "display still matters");
    g = f;
    g.peak++;
    Need(pick(g).profile == 1, "mastering peak still matters");
    g = f;
    g.kind = P::Kind::SDR;
    Need(pick(g).profile == -1, "the new conditions do not make SDR a match");
    g = f;
    g.video = {};
    const auto manual = pick(g, P::ForcedOf(P::Chosen{false, "Fields"}, list));
    Need(manual.forced && !manual.checkedVideo && P::ValueFor(manual, SETTING) == 1,
         "a manual choice takes priority even without the video facts");
    Need(pick(f, P::NO_PROFILE).forced && !P::ValueFor(pick(f, P::NO_PROFILE), SETTING),
         "manual None restores the saved setting");
    Need(!P::ValueFor(P::Decide(f, list, false, Valid, Current, 1), SETTING),
         "off restores the saved setting even for a remembered choice");
    Need(pick(g, P::ForcedOf(std::nullopt, list)).profile == 1 &&
             pick(f, P::ForcedOf(std::nullopt, list)).profile == 0 && Current(SETTING) == 3,
         "Automatic returns to the rules for the current picture");
    std::swap(list[0], list[1]);
    Need(pick(f).profile == 0 && !pick(f).checkedVideo && pick(f).name == "Room",
         "earlier general profile wins, specificity does not reorder profiles");
    list.erase(list.begin() + 1);
    Need(P::Serialize(list) == old, "deleting the last condition returns to the v1 format");
  }
  RoundTrips(old, text);
  CheckViews();
  if (failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", failed, checks);
  else
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  return failed ? 1 : 0;
}
