/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// What a calibration writes in the settings (Kodi: measure/Kept.h), with a disk that is not there: the power goes at each
// of the times that something is written, and the next start has either all of it or all that there was.
//   kept_test

#include "Kept.h"

#include <cstdio>
#include <map>
#include <random>
#include <set>

using namespace KODI::WINDOWING::GBM::MEASURE;

namespace
{
int g_checks = 0, g_failed = 0;

void Say(bool good, const std::string& what)
{
  ++g_checks;
  g_failed += !good;
  std::printf("%s: %s\n", good ? "ok" : "FAIL", what.c_str());
}

using Settings = std::map<std::string, std::string, std::less<>>;
struct Cut {};

const Settings BEFORE{{"videoscreen.hadeslut3d", "false"},
                      {"videoscreen.hadeslut3dsdr", "special://masterprofile/hades-calibration/my own.cube"},
                      {"videoscreen.hadeslut3dhdr", ""},
                      {"videoscreen.hadeslut3dsdrgamut", "2"},
                      {"videoscreen.hadesgreysdr", ""},
                      {"videoscreen.hadesgreyhdr", ""},
                      {"videoscreen.hadesfinesdr", "2:1.0 0.98 1.01"},
                      {"videoscreen.hadesfinehdr", ""},
                      {"videoscreen.hadesdvsdrtarget", "0"},
                      {"videoscreen.hadesdvsdrwhite", "203"},
                      {"videoscreen.hadesdvsdrgamma", "2.400000"},
                      {"videoscreen.hadeshdr10adapt", "2"},
                      {"videoscreen.hadesdvhdr10map", "0"},
                      {"videoscreen.hadesdvhdr10peak", "1000"},
                      {"videoscreen.hadesdvhdr10black", "0.000000"},
                      {"videoscreen.hadesdisplaycolours", ""}};

class Shelf : public IShelf
{
public:
  Settings now = BEFORE; // in memory,
  Settings disk = BEFORE; // and on the disk
  std::string records;
  std::set<std::string> files;
  std::set<std::string> removed;
  int cutAt = 0, writes = 0;
  bool eager = false; // (the player writes its settings by itself after each change)
  std::string fails; // what cannot be written

  std::string Get(std::string_view id) override { return now.at(std::string(id)); }
  bool Set(std::string_view id, const std::string& value) override
  {
    if (id == fails)
      return false;
    now[std::string(id)] = value;
    if (eager)
      Save();
    return true;
  }
  bool Save() override
  {
    Power();
    disk = now;
    return true;
  }
  std::string Read() override { return records; }
  bool Write(const std::string& text) override
  {
    if (fails == "records")
      return false;
    Power();
    records = text;
    return true;
  }
  void Remove(const std::string& path) override { removed.insert(path); }
  void Start()
  {
    now = disk;
    cutAt = 0;
  }

private:
  void Power()
  {
    if (++writes == cutAt)
      throw Cut{};
  }
};

Keeping Good(bool hdr)
{
  Keeping k;
  k.hdr = hdr;
  k.corrected = true;
  k.adapts = hdr;
  k.greys = hdr ? "special://masterprofile/hades-calibration/greys hdr.cube" : "special://masterprofile/hades-calibration/greys.cube";
  k.cube = hdr ? "special://masterprofile/hades-calibration/colours hdr.cube" : "special://masterprofile/hades-calibration/colours.cube";
  k.white = hdr ? 743.0 : 187.4;
  k.transfer = hdr ? Transfer::PQ : Transfer::BT1886;
  k.facts.black = {0.02, 0.021, 0.025};
  k.facts.noise.floor = 0.001;
  k.facts.red = {0.68, 0.32};
  k.facts.green = {0.265, 0.69};
  k.facts.blue = {0.15, 0.06};
  k.facts.whiteAt = {0.3127, 0.329};
  k.colours = hdr;
  return k;
}

Record Of(bool hdr)
{
  Record record;
  record.display = "A display 55";
  record.hdr = hdr;
  record.when = "23 December 2026";
  record.meter = "A meter";
  record.kind = "oled";
  return record;
}

std::string Has(const Values& values, std::string_view id)
{
  for (const Value& one : values)
    if (one.id == id)
      return one.value;
  return "(not there)";
}

void Written()
{
  Values v = SettingsOf(Good(false));
  Say(Has(v, "videoscreen.hadeslut3dsdr").ends_with("colours.cube") && Has(v, "videoscreen.hadeslut3d") == "true" &&
          Has(v, "videoscreen.hadeslut3dsdrgamut") == "0" && Has(v, "videoscreen.hadesgreysdr").ends_with("greys.cube") &&
          Has(v, "videoscreen.hadesfinesdr").empty(),
      "SDR: both corrections, with nothing of what was there under them");
  Say(Has(v, "videoscreen.hadesdvsdrtarget") == "3" && Has(v, "videoscreen.hadesdvsdrwhite") == "187" && Has(v, "videoscreen.hadesdvsdrgamma") == "2.4",
      "... and the light and the curve that the display has with them");
  Say(Has(v, "videoscreen.hadesdisplaycolours") == "(not there)", "... and not its colours, which are those of its SDR alone");
  v = SettingsOf(Good(true));
  Say(Has(v, "videoscreen.hadesdvhdr10peak") == "740" && Has(v, "videoscreen.hadesdvhdr10black") == "0.0210" &&
          Has(v, "videoscreen.hadeshdr10adapt") == "1" && Has(v, "videoscreen.hadesdvhdr10map") == "1" &&
          Has(v, "videoscreen.hadesdisplaycolours") == "0.6800 0.3200 0.2650 0.6900 0.1500 0.0600 0.3127 0.3290",
      "HDR: never more light than it gives, and its black and its colours");
  Keeping k = Good(false);
  k.cube.clear();
  v = SettingsOf(k);
  Say(Has(v, "videoscreen.hadeslut3dsdr").empty() && Has(v, "videoscreen.hadeslut3d") == "(not there)",
      "the greys alone: a 3D LUT that was made over the greys of before is not used, and the switch stays as it was");
  k = Good(false);
  k.asleep = true;
  Say(Has(SettingsOf(k), "videoscreen.hadeslut3dhdr").empty() && Has(SettingsOf(k), "videoscreen.hadeslut3dhdr") != "(not there)",
      "a 3D LUT of HDR that is turned off does not wake up with the one of SDR");
  k = Good(false);
  k.corrected = false;
  k.greys = k.cube = {};
  k.facts.gamma = 2.27;
  v = SettingsOf(k);
  Say(v.size() == 3 && Has(v, "videoscreen.hadesdvsdrgamma") == "2.2", "only measured: what the display has, and the user's corrections stay");
  k = Good(true);
  k.facts.black = {0.001, 0.002, 0.001};
  k.white = 5200.0;
  v = SettingsOf(k);
  {
    // what is written of a result: the colours of a display are those of its HDR, if it has any
    Result result;
    result.greys = true;
    result.white = 612.0;
    result.facts = k.facts;
    Wanted wanted;
    const auto colours = [&](bool hasHdr) { return Has(SettingsOf(KeepingOf(result, wanted, true, hasHdr)), "videoscreen.hadesdisplaycolours"); };
    const bool sdr = colours(true) == "(not there)" && colours(false).starts_with("0.6800 ");
    wanted.transfer = Transfer::PQ;
    const bool hdr = colours(true).starts_with("0.6800 ");
    const Values all = SettingsOf(KeepingOf(result, wanted, true, true));
    Say(sdr && hdr && Has(all, "videoscreen.hadesdvhdr10peak") == "610" && Has(all, "videoscreen.hadeshdr10adapt") == "1", "of a result: its light, and its colours where they are to be written down");
    wanted.ownWhite = true;
    const bool none = colours(true) == "(not there)" && colours(false) == "(not there)";
    wanted.transfer = Transfer::BT1886;
    Say(none && colours(false) == "(not there)" && Has(SettingsOf(KeepingOf(result, wanted, true, true)), "videoscreen.hadesdvsdrwhite") == "612",
        "the colours that a Spyder3 sees are never written down as those of the display, and its light is");
  }
  Say(Has(v, "videoscreen.hadesdvhdr10black") == "0.0000" && Has(v, "videoscreen.hadesdvhdr10peak") == "4000",
      "a black that is not seen over the noise is none, and nothing goes out of what its setting takes");
  for (const bool hdr : {false, true})
    for (const Value& one : SettingsOf(Good(hdr)))
      if (const auto& all = SettingsFor(hdr); std::ranges::find(all, one.id) == all.end())
        Say(false, one.id + " is not one of those that it says that it writes");
}

void ThePower()
{
  for (const bool eager : {false, true})
    for (const bool hdr : {false, true})
    {
      Settings done = BEFORE;
      Keeping keeping = Good(hdr);
      keeping.asleep = hdr; // (there is a 3D LUT of SDR there, turned off)
      for (const Value& one : SettingsOf(keeping))
        done[one.id] = one.value;
      Shelf whole;
      whole.eager = eager;
      const bool kept = Keep(whole, Of(hdr), Good(hdr)) && whole.disk == done;
      const int writes = whole.writes;
      Say(kept, std::string(hdr ? "HDR" : "SDR") + (eager ? ", and the player writes whenever it wants" : "") + ": it is kept, in " + std::to_string(writes) + " writes");
      int bad = 0;
      for (int cut = 1; cut <= writes; ++cut)
        for (int again = 0; again <= 3; ++again)
        {
          Shelf shelf;
          shelf.eager = eager;
          shelf.cutAt = cut;
          try
          {
            Keep(shelf, Of(hdr), Good(hdr));
          }
          catch (const Cut&)
          {
          }
          shelf.Start();
          if (again) // (and once more while it is put back)
          {
            shelf.cutAt = shelf.writes + again;
            try
            {
              Recover(shelf, "A display 55");
            }
            catch (const Cut&)
            {
            }
            shelf.Start();
          }
          Recover(shelf, "A display 55");
          CRecords records;
          records.Parse(shelf.records);
          bad += (shelf.now != BEFORE && shelf.now != done) || shelf.now != shelf.disk || records.Unfinished("A display 55");
        }
      Say(!bad, "... the power goes at each of them, and once more while it starts again: " + std::to_string(bad) + " end in between");
      // and going back
      Shelf back = whole;
      const int from = back.writes;
      const bool went = GoBack(back, "A display 55", hdr) && back.now == BEFORE && back.disk == BEFORE;
      Say(went && !GoBack(back, "A display 55", hdr), "it goes back to what there was, once");
      Say(back.removed.size() == 2, "... and its two corrections go");
      bad = 0;
      for (int cut = 1; cut <= back.writes - from; ++cut)
      {
        Shelf shelf = whole;
        shelf.writes = 0;
        shelf.cutAt = cut;
        try
        {
          GoBack(shelf, "A display 55", hdr);
        }
        catch (const Cut&)
        {
        }
        shelf.Start();
        Recover(shelf, "A display 55");
        bad += shelf.now != BEFORE && shelf.now != done;
      }
      Say(!bad, "... and the power goes in it: " + std::to_string(bad) + " end in between");
    }
  Shelf shelf;
  shelf.fails = "videoscreen.hadesdvsdrwhite";
  Say(!Keep(shelf, Of(false), Good(false)), "a setting that cannot be written: it says so");
  Settings rest = shelf.now;
  Say(rest == BEFORE, "... and all of the others are as they were");
  Shelf full;
  full.fails = "records";
  Say(!Keep(full, Of(false), Good(false)) && full.now == BEFORE, "what there was cannot be written down: nothing changes");
}

void TheTwo()
{
  const auto now = [](Shelf& shelf) { return [&shelf](std::string_view id) { return shelf.Get(id); }; };
  // one after the other, and back in both orders
  for (const bool first : {false, true})
  {
    Shelf shelf;
    Keep(shelf, Of(false), Good(false));
    Keep(shelf, Of(true), Good(true));
    CRecords records;
    records.Parse(shelf.records);
    Say(records.All().size() == 2 && IsInUse(*records.Last("A display 55", false), now(shelf)) && IsInUse(*records.Last("A display 55", true), now(shelf)),
        "SDR and HDR, each with its own record");
    GoBack(shelf, "A display 55", first);
    Say(shelf.now["videoscreen.hadeslut3d"] == "true" && !shelf.now[first ? "videoscreen.hadeslut3dsdr" : "videoscreen.hadeslut3dhdr"].empty(),
        std::string("back in ") + (first ? "HDR" : "SDR") + ": the other one is still corrected");
    GoBack(shelf, "A display 55", !first);
    Say(shelf.now == BEFORE, "... and then the other: all as it was");
  }
  {
    Shelf shelf;
    Keep(shelf, Of(false), Good(false));
    Keeping second = Good(false);
    second.greys = "special://masterprofile/hades-calibration/greys (2).cube";
    second.cube.clear();
    Keep(shelf, Of(false), second);
    GoBack(shelf, "A display 55", false);
    Say(shelf.now["videoscreen.hadesgreysdr"].ends_with("greys.cube") && shelf.removed.size() == 1, "twice the same: back goes to the first one, whose corrections are still there");
    GoBack(shelf, "A display 55", false);
    Say(shelf.now == BEFORE, "... and once more, to before both");
  }
  {
    Shelf shelf;
    Keep(shelf, Of(true), Good(true));
    shelf.now["videoscreen.hadeslut3dsdr"] = "special://masterprofile/hades-calibration/another.cube";
    shelf.now["videoscreen.hadesdisplaycolours"] = "0.6 0.3 0.3 0.6 0.15 0.06 0.3127 0.329";
    GoBack(shelf, "A display 55", true);
    Say(shelf.now["videoscreen.hadeslut3dsdr"].ends_with("another.cube") && shelf.now["videoscreen.hadeslut3d"] == "true" &&
            shelf.now["videoscreen.hadesdisplaycolours"].starts_with("0.6 "),
        "what the user put since then for the other kind of picture stays, and so does what it needs");
    Record another = Of(true);
    another.display = "Another 65";
    Say(!GoBack(shelf, "Another 65", true) && !Recover(shelf, "A display 55"), "there is nothing to go back to for another display");
  }
}

void TheFile()
{
  Shelf shelf;
  Keep(shelf, Of(false), Good(false));
  Keep(shelf, Of(true), Good(true));
  CRecords records;
  records.Parse(shelf.records);
  Say(records.Text() == shelf.records && records.All().size() == 2 && records.All()[0].meter == "A meter" && records.All()[1].done, "it is read as it was written");
  std::string text = shelf.records;
  const size_t at = text.find("before videoscreen.hadesgreysdr");
  text.insert(at, "before system.anything true\n");
  records.Parse(text);
  Say(records.All().size() == 1, "a setting that is none of a calibration: that record is not taken");
  records.Parse(shelf.records.substr(0, shelf.records.size() - 20));
  Say(records.All().size() == 1, "one that was cut: the one before it is");
  records.Parse(std::string(CRecords::MOST_BYTES + 1, 'a'));
  Say(records.All().empty(), "a file that is too long is none");
  for (size_t i = 0; i < CRecords::MOST + 5; ++i)
  {
    Record one = Of(false);
    one.display = std::to_string(i);
    one.before = one.after = {{"videoscreen.hadeslut3d", "true"}};
    records.Add(one);
  }
  Say(records.All().size() == CRecords::MOST && !records.Last("4", false) && records.Last("5", false), "the oldest ones go first");
  std::mt19937 random(7);
  int bad = 0;
  for (int i = 0; i < 20000; ++i)
  {
    text = shelf.records;
    for (unsigned int n = 1 + random() % 6; n; --n)
    {
      const size_t where = random() % text.size();
      if (const unsigned int what = random() % 3; what == 0)
        text[where] = static_cast<char>(random());
      else if (what == 1)
        text.erase(where, 1 + random() % 40);
      else
        text.insert(where, 1, static_cast<char>(random()));
    }
    CRecords any;
    any.Parse(text);
    for (const Record& one : any.All())
    {
      bad += one.before.size() != one.after.size() || one.before.empty() || one.display.empty();
      for (const Value& value : one.before)
        if (const auto& all = SettingsFor(one.hdr); std::ranges::find(all, value.id) == all.end())
          ++bad;
    }
  }
  Say(!bad, "twenty thousand files changed at random: none has a setting that is not one of these");
}
} // namespace

int main()
{
  Written();
  ThePower();
  TheTwo();
  TheFile();
  std::printf("%s: %d failed of %d checks\n", g_failed ? "FAILED" : "PASSED", g_failed, g_checks);
  return g_failed ? 1 : 0;
}
