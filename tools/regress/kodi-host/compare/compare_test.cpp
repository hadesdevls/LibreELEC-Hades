// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The rules of two picture profiles compared while a video plays (settings/HadesProfileCompare.h): which settings
// reach the picture in each output, when two profiles give it the same, and the decision that takes the place of the
// video's own at each step, with the one of before given back at the end whatever happens, and only to its own video.

#include "settings/HadesProfileCompare.h"

#include <cstdio>
#include <map>

namespace P = KODI::SETTINGS::PROFILES;
namespace C = KODI::SETTINGS::PROFILES::COMPARE;
using C::Route;

namespace
{
int g_failed = 0;

void Check(bool ok, const char* what)
{
  g_failed += !ok;
  std::printf("%s%s\n", ok ? "ok   " : "FAIL ", what);
}

std::map<std::string, int> g_saved;

std::optional<int> Saved(const std::string& id)
{
  const auto it = g_saved.find(id);
  return it == g_saved.end() ? std::nullopt : std::optional<int>(it->second);
}

P::Decision With(std::map<std::string, int> values, int profile = 0)
{
  P::Decision d;
  d.on = true;
  d.profile = profile;
  for (const auto& [id, value] : values)
  {
    P::Applied a;
    a.setting = "videoscreen." + id;
    a.value = value;
    d.applied.push_back(a);
  }
  return d;
}

bool Same(Route route, std::map<std::string, int> a, std::map<std::string, int> b)
{
  return C::SamePicture(route, With(std::move(a)), With(std::move(b)), Saved);
}
} // namespace

int main()
{
  for (const std::string& id : P::Settings())
    g_saved[id] = 0;

  // every setting of a profile is seen in some output, and none where the picture goes out as it is
  bool somewhere = true, nowhere = true, unknown = true;
  for (const std::string& id : P::Settings())
  {
    bool seen = false;
    for (const Route r : {Route::DV_STANDARD, Route::DV_LOW_LATENCY, Route::DV_AS_HDR10, Route::DV_AS_SDR,
                          Route::HDR10_ADAPTED, Route::HDR_AS_SDR, Route::AS_IT_IS})
      seen = seen || C::Reaches(r, id);
    somewhere = somewhere && seen;
    // (3.0: but how a 4:3 video fills the screen, which is where the picture goes and not what is in it)
    nowhere = nowhere && C::Reaches(Route::HDR_TUNNEL, id) == (id == "videoplayer.stretch43");
    unknown = unknown && C::Reaches(Route::UNKNOWN, id);
  }
  Check(somewhere, "every setting that a profile can give reaches the picture in some output");
  Check(nowhere, "none reaches a picture that goes out bit for bit in the transport of Dolby Vision");
  // (3.0) what a picture is given besides being drawn as it is (VideoRenderers/PictureExtras.h), by who draws it
  const auto reached = [](Route r)
  {
    std::string text;
    for (const char* id : {"hadeschromaedges", "hadesdeband", "hadessharpness"})
      text += C::Reaches(r, std::string("videoscreen.") + id) ? '1' : '0';
    return text;
  };
  Check(reached(Route::AS_IT_IS) == "111", "a picture drawn as it is: its edges, its bands and its sharpness");
  Check(reached(Route::DV_STANDARD) == "000" && reached(Route::DV_LOW_LATENCY) == "000", "native Dolby Vision: none");
  Check(reached(Route::DV_AS_HDR10) == "001" && reached(Route::DV_AS_SDR) == "001",
        "Dolby Vision rebuilt: its sharpness (its chroma is as its specification says)");
  Check(reached(Route::HDR10_ADAPTED) == "101" && reached(Route::HDR_AS_SDR) == "101",
        "HDR mapped: its edges and its sharpness");
  Check(unknown, "any may, where the output is not known");
  // (3.0) how it is made larger: the upscalers in every output but the transport, Kodi's own scalers where Kodi draws
  bool upscaled = true, kodis = true;
  for (const Route r : {Route::DV_STANDARD, Route::DV_LOW_LATENCY, Route::DV_AS_HDR10, Route::DV_AS_SDR,
                        Route::HDR10_ADAPTED, Route::HDR_AS_SDR, Route::AS_IT_IS, Route::HDR_TUNNEL})
  {
    for (const char* id : {"hd", "sd", "fast", "anime"})
      upscaled = upscaled && C::Reaches(r, std::string("videoplayer.hadesupscaler") + id) == (r != Route::HDR_TUNNEL);
    kodis = kodis && C::Reaches(r, "videoplayer.hqscalers") == (r == Route::AS_IT_IS);
  }
  Check(upscaled, "an upscaler reaches every picture that is drawn here, native Dolby Vision too");
  Check(kodis, "from how much larger on Kodi's good scalers work: only where Kodi draws the picture");
  Check(!C::Reaches(Route::UNKNOWN, "audiooutput.volumesteps"), "a setting that is not of the picture never does");

  Check(!Same(Route::DV_AS_SDR, {{"hadesdvsdrcurve", 1}}, {{"hadesdvsdrcurve", 2}}),
        "two curves of SDR are two pictures in SDR");
  Check(Same(Route::DV_LOW_LATENCY, {{"hadesdvsdrcurve", 1}}, {{"hadesdvsdrcurve", 2}}),
        "... and the same one in Low-Latency");
  Check(!Same(Route::DV_STANDARD, {{"hadesdvcm40", 1}}, {}), "a profile against none, whose setting is as saved");
  Check(Same(Route::DV_STANDARD, {{"hadesdvcm40", 0}}, {}), "... with the value that is saved: the same");
  Check(Same(Route::DV_AS_HDR10, {{"hadesdvbrighterstart", 100}}, {{"hadesdvbrighteramount", 50}}),
        "the shape of brighter than mastered is nothing while it is off");
  Check(!Same(Route::DV_AS_HDR10, {{"hadesdvexpand", 1}, {"hadesdvbrighterstart", 100}}, {{"hadesdvexpand", 1}}),
        "... and is seen where it is on");
  Check(!Same(Route::DV_STANDARD, {{"hadesdvbrighter", 1}, {"hadesdvbrighteramount", 50}}, {{"hadesdvbrighter", 1}}),
        "... also where the TV maps, by its own setting");
  Check(Same(Route::DV_STANDARD, {{"hadesdvblackliftcurve", 1}}, {}) &&
            !Same(Route::DV_STANDARD, {{"hadesdvblacklift", 32}, {"hadesdvblackliftcurve", 1}}, {{"hadesdvblacklift", 32}}) &&
            !Same(Route::UNKNOWN, {{"hadesdvblackliftcurve", 1}}, {}),
        "how the lift of the black falls: nothing while there is none, a picture of its own with one");
  // (one with the trims of other displays adapted and one without: the trims for an HDR display, for SDR, all left out)
  const auto between = [](Route r, int hdr, int sdr, int none)
  {
    std::map<std::string, int> v{{"hadesdvtrimpasshdr", hdr}, {"hadesdvtrimpass", sdr}, {"hadesdvnotrims", none}};
    std::map<std::string, int> w = v;
    v["hadesdvtrimbetween"] = 1;
    w["hadesdvtrimbetween"] = 0;
    return !Same(r, std::move(v), std::move(w));
  };
  Check(between(Route::DV_LOW_LATENCY, 1, 0, 0) && between(Route::DV_AS_HDR10, 1, 0, 0) &&
            !between(Route::DV_STANDARD, 1, 1, 0) && !between(Route::HDR10_ADAPTED, 1, 1, 0),
        "the trims of other displays adapted: seen where Hades maps Dolby Vision, not where the TV does");
  Check(!between(Route::DV_LOW_LATENCY, 0, 1, 0) && !between(Route::DV_AS_HDR10, 1, 1, 1) &&
            between(Route::UNKNOWN, 0, 0, 1),
        "... and nothing while no trim is applied");
  Check(between(Route::DV_AS_SDR, 0, 1, 0) && !between(Route::DV_AS_SDR, 1, 0, 0),
        "... as SDR by the trims of SDR, not by those of an HDR display");
  Check(!Same(Route::UNKNOWN, {{"hadesdvbrighterstart", 100}}, {}), "nothing is called the same in an output not known");
  Check(Same(Route::AS_IT_IS, {{"hadeshdr10brightness", 1}}, {{"hadeshdr10brightness", 2}}),
        "a picture that goes out as it is is the same with any two");

  // ---- the video's place
  const auto before = std::make_shared<const P::Decision>(With({{"hadesdvcm40", 1}}, 1));
  const auto a = std::make_shared<const P::Decision>(With({{"hadesdvcm40", 1}}, 1));
  const auto b = std::make_shared<const P::Decision>(With({}, -1));
  const C::Side first{a, {false, "Cinema"}}, second{b, {true, {}}};
  C::CComparison compare;
  Check(!compare.Active() && !compare.Switch() && !compare.End(before), "without a comparison nothing is changed");
  Check(!compare.Begin(7, nullptr, first, second) && !compare.Begin(0, before, first, second) &&
            !compare.Begin(7, before, first, {}) && !compare.Begin(7, before, first, first) && !compare.Active(),
        "none begins without a video, its decision and two sides");
  Check(compare.Begin(7, before, first, second) == a && compare.Active() && compare.Video() == 7 && !compare.Second(),
        "it begins with the first");
  Check(!compare.Begin(7, a, second, first) && compare.Of(false).decision == a, "one at a time");
  Check(compare.Switch() == b && compare.Second() && compare.Switch() == a && !compare.Second() &&
            compare.Switch() == b,
        "each switch gives the other one");
  Check(compare.WasBefore(false) && !compare.WasBefore(true), "the one that the video had is known by its profile");
  Check(compare.Of(true).chosen.none && compare.Of(false).chosen.name == "Cinema", "what to keep of each");
  Check(compare.End(b) == before && !compare.Active() && !compare.Of(true).decision, "the end gives back the one of before");
  Check(compare.Begin(8, before, first, second) == a && compare.End(a) == before, "from the first too, and in another video");
  const auto newer = std::make_shared<const P::Decision>(With({}, 2));
  Check(compare.Begin(9, before, first, second) == a && !compare.End(newer) && !compare.Active(),
        "a decision made meanwhile is not taken away");
  Check(compare.Begin(9, before, first, second) == a && !compare.End(nullptr) && !compare.Active(),
        "nor a place that is empty filled");

  std::printf("%s\n", g_failed ? "SOME FAILED" : "ALL PASSED");
  return g_failed ? 1 : 0;
}
