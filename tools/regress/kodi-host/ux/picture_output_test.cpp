// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The log, the player information and the restore button must agree on
// which settings can affect the picture at the output in use.
#include "settings/PictureDefaults.h"

#include <cstdio>
#include <map>
#include <string>

int main()
{
  using namespace KODI::SETTINGS::PICTURE;
  int failed = 0;
  int count = 0;
  const auto check = [&](bool ok, const char* label) {
    ++count;
    if (!ok)
    {
      ++failed;
      std::printf("FAIL: %s\n", label);
    }
  };
  const std::string force = "videoscreen.hadesdvllalways";
  const std::string manual = "videoscreen.hadesdvllmanual";
  const std::string black = "videoscreen.hadesdvllblackedid";
  const std::string brighter = "videoscreen.hadesdvbrighter";
  const std::string trims = "videoscreen.hadesdvnotrims";
  std::map<std::string, int> edits{{force, 1}};
  const auto read = [&](const char* id) -> std::optional<Value> {
    const auto it = edits.find(id);
    if (it == edits.end())
      return std::nullopt;
    return Value{it->second, false};
  };
  const unsigned native = ScopeOf("dolbyvision", "native", "dv");
  const auto active = [&](bool ll) { return ChangedFor(ForDVOutput(native, ll), read); };
  const auto ids = [](const std::vector<Changed>& changed) {
    std::string result;
    for (const auto& item : changed)
      result += (result.empty() ? "" : ";") + item.setting;
    return result;
  };
  // A saved preference can be true even with its parent turned off.
  check(active(false).empty(), "TV-led has no active Low-Latency override");
  check(Line(active(false), nullptr).empty(), "no misleading row in the overview");
  check(LogLine("native Dolby Vision", active(false)).find(force) == std::string::npos,
        "the saved Low-Latency preference is absent from the log");
  check(ids(active(true)) == force, "the override counts again on Low-Latency");
  check(Line(active(true), nullptr) == "Low-Latency forced", "the active override is named");
  edits = {{manual, 1}};
  check(active(false).empty(), "a manual mapping target does not change TV-led");
  check(ids(active(true)) == manual, "a manual mapping target affects Low-Latency");
  edits = {{black, 0}};
  check(active(false).empty(), "TV-led does not use the Low-Latency black adjustment");
  check(ids(active(true)) == black, "Low-Latency reports the black adjustment");
  edits = {{force, 1}, {brighter, 2}, {trims, 1}};
  check(ids(active(false)) == trims + ";" + brighter, "TV-led restore list");
  check(ids(active(true)) == trims + ";" + force, "Low-Latency restore list");
  check(edits.size() == 3 && edits.at(force) == 1 && edits.at(brighter) == 2,
        "looking up a different output retains the preferences");
  for (const bool ll : {false, true})
  {
    const unsigned converted = ScopeOf("hdr10plus", "", "dv", "hdr10pluscurve");
    const unsigned mapped = ForDVOutput(converted, ll);
    check((mapped & (HDR10 | MADE_DV_HDR10PLUS)) == (HDR10 | MADE_DV_HDR10PLUS),
          "preserve source and conversion settings");
    check(ids(ChangedFor(mapped, read)) == ids(active(ll)), "same route for converted content");
    check(ForDVOutput(DV_HDR10, ll) == DV_HDR10 && ForDVOutput(HLG, ll) == HLG &&
              ForDVOutput(HDR10, ll) == HDR10 && ForDVOutput(0, ll) == 0,
          "no native output added");
    check(KindName(ForDVOutput(native, ll)) == KindName(native), "native picture still identified");
  }
  std::printf("DV output settings: %d checks, %d failed\n", count, failed);
  return failed != 0 || count != 20;
}
