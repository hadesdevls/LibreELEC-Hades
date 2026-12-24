// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// projector_commands_test: the commands of a projector (xbmc/network/ProjectorCommands.h), what goes with each kind of
// film and the notices of the hours of its light (ProjectorPanel.cpp), built as they are.
// Prints "ok: ..." or "FAIL: ..." for each check and "PROJECTOR-COMMANDS PASSED" or "PROJECTOR-COMMANDS FAILED (n)".
#include "ProjectorPanel.h"
#include "ProjectorStereo.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

using namespace PROJECTOR;

namespace
{
int g_fails = 0;
int g_checks = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  g_fails += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
}

constexpr uint16_t MODELS[] = {MODEL::X550,  MODEL::XC6890, MODEL::X750,  MODEL::NX9,   MODEL::NX7,       MODEL::NX5,
                               MODEL::NZ700, MODEL::NZ500,  MODEL::NZ900, MODEL::NZ800, MODEL::JVC_OTHER, MODEL::EPSON};
} // namespace

int main()
{
  // ---- the tables
  std::set<std::string> ids;
  bool named = true;
  for (size_t i = 0; i < ITEMS; ++i)
  {
    const std::string id = ITEM_IDS[i];
    named = named && !id.empty() && ids.insert(id).second && ItemOf(id) == static_cast<Item>(i) &&
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789") == std::string::npos;
  }
  Check(named && !ItemOf("light2") && !ItemOf(""), "each item has a name of its own, that a page may say");

  bool once = true;
  bool whole = true;
  bool values = true;
  bool numbers = true;
  bool own = true;
  for (const uint16_t model : MODELS)
  {
    std::set<std::string> commands;
    for (size_t i = 0; i < ITEMS; ++i)
    {
      const auto item = static_cast<Item>(i);
      int rows = 0;
      for (const Row& row : ROWS)
        rows += row.item == item && Has(row.models, model);
      once = once && rows <= 1;
      const Row* row = RowOf(item, model);
      if (!row)
        continue;
      own = own && commands.insert(row->command).second;
      whole = whole && (model == MODEL::EPSON ? std::string(row->command).find_first_of("?= ") == std::string::npos
                                              : std::string(row->command).size() == 4);
      std::set<std::string> codes;
      size_t length = 0;
      for (const Value* value : ValuesOf(*row, model))
      {
        const std::string code = value->code;
        length = length ? length : code.size();
        values = values && codes.insert(code).second && code.size() == length &&
                 code.find_first_not_of("0123456789ABCDEF") == std::string::npos;
        values = values && Takes(*row, model, code) == (!value->said && i < SETTABLE);
      }
      if (row->form == Form::NUMBER && i < SETTABLE)
        numbers = numbers && row->least < row->most && row->least > 0;
    }
  }
  Check(once, "an item has one command at most on each model");
  Check(own, "a command is of one item only on each model");
  Check(whole, "the commands of a JVC are of four letters");
  Check(values, "the values of an item are of one length, each once, and all but those only said are taken");
  Check(numbers, "a number that can be set has both its ends");

  Check(ModelOf(Brand::JVC, "B8A2") == MODEL::NZ800 && ModelOf(Brand::JVC, "XHP3") == MODEL::X750 &&
            ModelOf(Brand::JVC, "E9A1") == MODEL::JVC_OTHER && ModelOf(Brand::JVC, "") == MODEL::JVC_OTHER,
        "a model by what it says it is, and one that is in no document");
  Check(ModelOf(Brand::SONY_ADCP, "VPL-XW5000") == 0 && ModelOf(Brand::EPSON, "") == MODEL::EPSON, "the other brands");
  Check(!RowOf(Item::LIGHT, MODEL::JVC_OTHER) && RowOf(Item::HOURS, MODEL::JVC_OTHER),
        "one that is in no document has only what all of them give alike");
  Check(!RowOf(Item::ESHIFT, MODEL::NX5) && !RowOf(Item::ESHIFT, MODEL::NX7) && RowOf(Item::ESHIFT, MODEL::NX9) &&
            !RowOf(Item::ESHIFT, MODEL::NZ500) && !RowOf(Item::LIGHT, 0),
        "e-shift is on the models whose column has it");

  const Row* laser = RowOf(Item::LASER, MODEL::NZ900);
  Check(laser && Takes(*laser, MODEL::NZ900, "006D") && Takes(*laser, MODEL::NZ900, "00DB") && !Takes(*laser, MODEL::NZ900, "006C") &&
            !Takes(*laser, MODEL::NZ900, "00DC") && !Takes(*laser, MODEL::NZ900, "FF9C") && !Takes(*laser, MODEL::NZ900, "160") &&
            !Takes(*laser, MODEL::NZ900, ""),
        "the laser between the two ends that the documents give");
  const Row* hours = RowOf(Item::HOURS, MODEL::NZ900);
  Check(hours && !Takes(*hours, MODEL::NZ900, "0000"), "the hours are not set");

  Check(NumberText(-3) == "FFFD" && NumberText(200) == "00C8" && NumberOf(Brand::JVC, "FFFD") == -3 &&
            NumberOf(Brand::JVC, "04D2") == 1234 && !NumberOf(Brand::JVC, "4D2") && !NumberOf(Brand::JVC, "04d2") &&
            !NumberOf(Brand::JVC, "04D2 ") && NumberOf(Brand::EPSON, "1234") == 1234 && !NumberOf(Brand::EPSON, "12A4") &&
            !NumberOf(Brand::EPSON, "123456") && !NumberOf(Brand::EPSON, ""),
        "the numbers as each says them, and what is none");
  Check(MemoriesOf(Brand::JVC, MODEL::NZ500) == 5 && MemoriesOf(Brand::JVC, MODEL::NZ800) == 10 &&
            MemoriesOf(Brand::JVC, MODEL::JVC_OTHER) == 10 && MemoriesOf(Brand::JVC, MODEL::X750) == 10 &&
            MemoriesOf(Brand::JVC, MODEL::X550) == 5 && MemoriesOf(Brand::SONY_ADCP, 0) == 7,
        "the lens memories of each");
  Check(CPanel::Modes(Brand::JVC, MODEL::NZ500).size() == 12 && CPanel::Modes(Brand::JVC, MODEL::NZ800).size() == 20 &&
            CPanel::Modes(Brand::JVC, MODEL::JVC_OTHER).size() > 20 && !CPanel::Modes(Brand::SONY_SDCP, 0).empty(),
        "the picture modes of each, and of one that is not known, those of the protocol");
  bool all = true;
  for (const uint16_t model : MODELS)
    for (const ModeName& mode : CPanel::Modes(model == MODEL::EPSON ? Brand::EPSON : Brand::JVC, model))
      all = all && ModeNameOf(model == MODEL::EPSON ? Brand::EPSON : Brand::JVC, mode.code) != nullptr;
  Check(all, "each of them is one that the settings and the session know");

  // ---- where each control is, at the TV and in a page: those of the light together, and in sight what most people look for
  std::string places[5];
  for (size_t i = 0; i < SETTABLE; ++i)
    places[static_cast<size_t>(PartOf(static_cast<Item>(i)))] += std::string(" ") + ITEM_IDS[i];
  Check(places[0] == " light laser dynamic aperture black clearblack" &&
            places[1] == " mode gamma temperature profile hdrlevel eshift" && places[3] == " mask anamorphic" &&
            places[4] == " lenslock pattern" && places[2].find(" motion") != std::string::npos &&
            places[2].find(" stereo") != std::string::npos,
        "each control has its place");
  bool film = true;
  for (size_t i = 0; i < SETTABLE; ++i)
    if (const auto item = static_cast<Item>(i); PartOf(item) == Part::LENS || PartOf(item) == Part::AID)
      film = film && !OfAFilm(item);
  Check(film, "and what is of the lens goes with no kind of film");
  std::string switches;
  for (size_t i = 0; i < SETTABLE; ++i)
    if (const Row* row = RowOf(static_cast<Item>(i), MODEL::NZ800); row && IsSwitch(*row))
      switches += std::string(" ") + ITEM_IDS[i];
  Check(switches == " black optimizer eshift latency mask lenslock pattern", "an NZ800 has these switches (" + switches + ")");
  Check(NumberText(Brand::JVC, 200) == "00C8" && NumberText(Brand::EPSON, 200) == "200" && NumberOf(Brand::JVC, "00C8") == 200,
        "a number as each brand writes it");

  // ---- what goes with each kind of film
  const std::string text = "sdr.light=0 hdr10.light=1 hdr10.dynamic=3 dv.gamma=15";
  KindExtras kinds = ReadKinds(text);
  Check(kinds[static_cast<size_t>(Signal::HDR10)] == Extras{{Item::LIGHT, "1"}, {Item::DYNAMIC, "3"}} &&
            kinds[static_cast<size_t>(Signal::SDR)] == Extras{{Item::LIGHT, "0"}} && kinds[static_cast<size_t>(Signal::HLG)].empty(),
        "read for each kind");
  Check(KindsText(kinds) == text, "and written the same");
  Check(KindsText(ReadKinds("hdr10.dynamic=3 hdr10.light=1")) == "hdr10.light=1 hdr10.dynamic=3", "the light goes before the rest");
  Check(KindsText(ReadKinds("hdr10.light=1 hdr10.light=0 x.light=1 hdr10.x=1 hdr10.light hdr10=1 =. .= hdr10.mode=01 hdr10.mask=1 "
                            "hdr10.gamma=9999999 hdr10.gamma=0a hdr10.pattern=1  sdr.gamma=")) == "hdr10.light=1",
        "what it does not know, is not whole, is of the room or has a mode of its own is left out");
  Check(KindsText(ReadKinds(std::string(MOST_KINDS_TEXT + 1, 'a'))).empty() && KindsText(ReadKinds("")).empty(), "nothing, and too much");
  Check(KindsWith(text, Signal::HDR10, Item::LIGHT, "2") == "sdr.light=0 hdr10.light=2 hdr10.dynamic=3 dv.gamma=15" &&
            KindsWith(text, Signal::HDR10, Item::LIGHT, "") == "sdr.light=0 hdr10.dynamic=3 dv.gamma=15" &&
            KindsWith("", Signal::MENUS, Item::APERTURE, "1") == "menus.aperture=1" && KindsWith(text, Signal::NONE, Item::LIGHT, "1") == text,
        "one changed, taken out, put");
  size_t most = 0;
  KindExtras full;
  for (const auto& [kind, id] : KIND_IDS)
    for (size_t i = 0; i < SETTABLE; ++i)
      if (OfAFilm(static_cast<Item>(i)))
        full[static_cast<size_t>(kind)].emplace_back(static_cast<Item>(i), "00DB");
  most = KindsText(full).size();
  Check(KindsText(ReadKinds(KindsText(full))) == KindsText(full), "all that there can be fits (" + std::to_string(most) + ")");
  Check(KindNamed("3d") == Signal::THREE_D && KindNamed("") == Signal::NONE && KindNamed("none") == Signal::NONE &&
            std::string(IdOfKind(Signal::SDR_P3)) == "sdrp3",
        "the kinds by their names");

  // ---- 3D that it is told nothing of
  const Row* stereo = RowOf(Item::STEREO, MODEL::NZ900);
  Check(stereo && !RowOf(Item::STEREO, MODEL::NZ500) && !RowOf(Item::STEREO, MODEL::JVC_OTHER) && !RowOf(Item::STEREO, MODEL::EPSON) &&
            RowOf(Item::STEREO, MODEL::NX5) && RowOf(Item::STEREO, MODEL::X550),
        "the 3D setting is on the models whose document has it");
  Check(stereo && Takes(*stereo, MODEL::NZ900, std::string(StereoCode(UntoldStereo::SIDE_BY_SIDE))) &&
            Takes(*stereo, MODEL::NZ900, std::string(StereoCode(UntoldStereo::TOP_AND_BOTTOM))) &&
            StereoCode(UntoldStereo::NONE).empty() && !Takes(*stereo, MODEL::NZ900, "2") && !OfAFilm(Item::STEREO),
        "with the values that it takes, and it goes with no kind of film");
  const auto step = [](const char* wanted, const char* now, const char* had, const char* send, const char* keeps)
  {
    const StereoStep s = NextStereoStep(wanted, now, had);
    return s.send == send && s.had == keeps;
  };
  Check(step("3", "1", "", "3", "1") && step("3", "3", "1", "", "1") && step("4", "3", "1", "4", "1") && step("4", "0", "", "4", "0"),
        "switched, with what it had kept from the first time");
  Check(step("3", "3", "", "", ""), "it was so already: nothing is Hades's to give back");
  Check(step("", "3", "1", "1", "1") && step("", "4", "0", "0", "0") && step("", "1", "1", "", "") && step("", "0", "1", "", "") &&
            step("", "3", "", "", "") && step("", "3", "3", "", ""),
        "over: given back only where it still shows 3D whatever arrives");
  CStereoFollow follow;
  Check(!follow.Update(0, true, UntoldStereo::SIDE_BY_SIDE, "a") && !follow.Update(2.9, true, UntoldStereo::SIDE_BY_SIDE, "a") &&
            !follow.Update(3.0, true, UntoldStereo::SIDE_BY_SIDE, "b") && !follow.Update(5.9, true, UntoldStereo::SIDE_BY_SIDE, "b") &&
            follow.Update(6.0, true, UntoldStereo::SIDE_BY_SIDE, "b") && !follow.Update(20, true, UntoldStereo::SIDE_BY_SIDE, "b"),
        "taken once the output lasted, its mode too");
  Check(follow.Due(6.0, false, false) && !follow.Update(21, false, UntoldStereo::NONE, "b") && follow.Taken() == UntoldStereo::SIDE_BY_SIDE,
        "and with nothing told it stays");
  follow.Done();
  Check(!follow.Due(30, true, false) && follow.Due(30, true, true), "done: not asked again, unless somebody wants to know");
  follow.Later(40);
  Check(!follow.Due(39, true, true) && follow.Due(40, true, true), "nor before its time");
  Check(!follow.Update(50, true, UntoldStereo::NONE, "b") && follow.Update(53, true, UntoldStereo::NONE, "b") && follow.Due(53, true, false) &&
            !follow.Due(53, false, false),
        "over: due only where there is something to give back");
  int tries = 1;
  while (follow.Again(60 + tries))
    ++tries;
  Check(tries == CStereoFollow::TRIES && !follow.Due(60 + tries, true, false) && follow.Due(60 + tries + 2, true, false),
        "tried enough (" + std::to_string(tries) + ")");

  // ---- the hours
  HoursSaid said;
  Check(HoursToSay(1234, 0, said) == HoursNotice::NONE && said.hundreds == 10, "the first count says nothing of those before");
  Check(HoursToSay(1499, 0, said) == HoursNotice::NONE && HoursToSay(1501, 0, said) == HoursNotice::EVERY &&
            HoursToSay(1503, 0, said) == HoursNotice::NONE,
        "each 500, once");
  Check(HoursToSay(1890, 2000, said) == HoursNotice::NONE && HoursToSay(1901, 2000, said) == HoursNotice::NEAR &&
            HoursToSay(1950, 2000, said) == HoursNotice::NONE && HoursToSay(2003, 2000, said) == HoursNotice::REACHED &&
            HoursToSay(2100, 2000, said) == HoursNotice::NONE,
        "near the limit once, and when it is reached, once");
  Check(HoursToSay(2101, 2200, said) == HoursNotice::NEAR, "another limit begins again");
  Check(HoursToSay(3, 2200, said) == HoursNotice::NONE && HoursToSay(2150, 2200, said) == HoursNotice::NEAR, "a new lamp too");
  Check(HoursToSay(-1, 2200, said) == HoursNotice::NONE && HoursToSay(5000, 0, said) == HoursNotice::EVERY, "none, and no limit");

  std::printf("%d checks\n", g_checks);
  if (g_fails)
    std::printf("PROJECTOR-COMMANDS FAILED (%d)\n", g_fails);
  else
    std::printf("PROJECTOR-COMMANDS PASSED\n");
  return g_fails ? 1 : 0;
}
