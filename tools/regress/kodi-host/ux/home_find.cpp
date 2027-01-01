/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// What answers to a few words, and in which order: windows/HomeFind.h, on names of all kinds.
#include "utils/FoldText.h"
#include "windows/HomeFind.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace KODI::HOME;
using KODI::UTILS::Fold;

namespace
{
int checks, failures;
void Check(const char* what, const std::string& got, const std::string& expected)
{
  ++checks;
  if (got == expected)
    return;
  ++failures;
  std::printf("%s: \"%s\", not \"%s\"\n", what, got.c_str(), expected.c_str());
}

struct Name
{
  std::wstring title;
  std::wstring other;
  int weight{0};
};
const std::vector<Name> LIBRARY{
    {L"The Last Ferry", L"", 0},      {L"Rain", L"Lluvia", 0},       {L"Purple Rain", L"", 0},
    {L"Rainbow Valley", L"", 0},      {L"Rain Man", L"", 0},         {L"Terrain", L"", 0},
    {L"Amélie: l'été", L"Le Fabuleux Destin", 0}, {L"Ночной дозор", L"Night Watch", 0}, {L"雨の夜", L"", 0},
    {L"Man of the Rain", L"", 0},     {L"Rainer", L"", 5},           {L"Rainer", L"", 9},
    {L"El faro", L"The Lighthouse", 0}, {L"House of the Faro", L"Faro", 0}};

std::string Found(std::wstring_view words, size_t limit = MAX_FOUND)
{
  std::vector<FoldedName> names;
  for (const auto& [title, other, weight] : LIBRARY)
    names.push_back({static_cast<int>(names.size()), Fold(title), Fold(other), weight});
  std::string all;
  for (const size_t place : Best(names, Fold(words), limit))
    all += (all.empty() ? "" : " ") + std::to_string(place);
  return all;
}

// Songs, with who sings them and how often each was played
const std::vector<Name> SONGS{
    {L"Salt", L"Ember Lane", 0},  {L"Embers in the Rain", L"Ember Lane", 0}, {L"Ember", L"Ember Lane", 0},
    {L"Lantern Song", L"The Tin Harbour", 9}, {L"Ember and Ash", L"The Tin Harbour", 0}, {L"Slow Ember", L"Ember Lane", 0},
    {L"Paper Boats", L"Ember Lane", 3}, {L"Ember Lane", L"Nadia", 0}, {L"Salt", L"", 0}};
std::string Sung(std::wstring_view words)
{
  std::vector<FoldedName> names;
  for (const auto& [title, who, played] : SONGS)
    names.push_back({static_cast<int>(names.size()), Fold(title), Fold(who), played, false});
  std::string all;
  for (const size_t place : Best(names, Fold(words), MAX_FOUND))
    all += (all.empty() ? "" : " ") + std::to_string(place);
  return all;
}

// Settings: where each one is, and what explains it
struct Setting
{
  std::wstring title;
  std::wstring where;
  std::wstring help;
};
const std::vector<Setting> SETTINGS{
    {L"Sync playback to display", L"Player / Videos", L"Changes the refresh rate by a little"},
    {L"Adjust display refresh rate", L"Player / Videos", L"The one of the film"},
    {L"Refresh rate", L"System / Display", L""},
    {L"Resolution", L"System / Display", L"With its refresh rate, in the whitelist"},
    {L"Rows", L"Skin settings / Home", L"What Home shows below the menu"}};
std::string Set(std::wstring_view words)
{
  std::vector<FoldedName> names;
  for (const auto& [title, where, help] : SETTINGS)
    names.push_back({0, Fold(title), Fold(where), 0, false, Fold(help)});
  std::string all;
  for (const size_t place : Best(names, Fold(words), MAX_FOUND))
    all += (all.empty() ? "" : " ") + std::to_string(place);
  return all;
}

std::string Words(const std::vector<std::vector<std::string>>& groups, size_t limit = MAX_SUGGESTED)
{
  std::string all;
  for (const auto& text : Suggested(groups, limit))
    all += (all.empty() ? "" : " | ") + text;
  return all;
}
} // namespace

int main()
{
  // The name itself; what starts with it, first who is in more, and of the rest the shortest; then a word inside
  Check("the name, its beginning, a word", Found(L"rain"), "1 11 10 4 3 2 9");
  Check("no more than the limit, and the best", Found(L"rain", 3), "1 11 10");
  Check("never in the middle of a word", Found(L"errain"), "");
  Check("with accents or without them", Found(L"AMELIE l ete"), "6");
  Check("by its original title", Found(L"lluvia"), "1");
  Check("the original title counts as much", Found(L"night"), "7");
  Check("by the name that answers better", Found(L"faro"), "13 12");
  Check("in its own letters", Found(L"дозор"), "7");
  Check("letters without spaces", Found(L"雨"), "8");
  Check("in any order", Found(L"rain man"), "4 9");
  Check("only some of them", Found(L"rain boat"), "");
  Check("no words, nothing", Found(L" : "), "");
  Check("nothing asked for", Found(L"rain", 0), "");

  // What a song is called, and then who sings it: those that were played most, first
  Check("the titles before the rest of who sings", Sung(L"ember"), "2 7 4 1 5 6 0");
  Check("who sings, after a song of that name", Sung(L"ember lane"), "7 6 0 2 5 1");
  Check("only by who sings", Sung(L"tin harbour"), "3 4");
  Check("a song and who sings it", Sung(L"salt ember lane"), "0");
  Check("in any order, too", Sung(L"lane salt"), "0");
  Check("a word of each that is not there", Sung(L"salt nadia"), "");
  Check("both of a film are its names", Found(L"night ночной"), "");

  // By what it is called, then by where it is, and last by what explains it, in the order of the windows
  Check("the name before what explains it", Set(L"refresh rate"), "2 1 0 3");
  Check("where it is before what explains it", Set(L"display"), "0 1 3 2");
  Check("only what explains it", Set(L"whitelist"), "3");
  Check("a word of the name, or of where it is, and one of what explains it", Set(L"rows menu") + ", " + Set(L"skin menu"), "4, 4");
  Check("in none of them", Set(L"refresh menu"), "");

  Check("one of each at a time", Words({{"a", "b", "c"}, {"d"}, {"e", "f"}}), "a | d | e | b | f | c");
  Check("not the same one twice", Words({{"Orbital"}, {"orbital!", "Órbital", "Other"}}), "Orbital | Other");
  Check("one that is only signs", Words({{"...", "One"}}), "One");
  Check("no more than there is place for", Words({{"a", "b", "c"}, {"d", "e"}}, 3), "a | d | b");
  Check("only one group has something", Words({{}, {}, {"a", "b"}}), "a | b");
  Check("nothing", Words({}), "");

  {
    // The names that were read, for a moment, and only for who could see them
    using namespace std::chrono_literals;
    using Names = Fresh<std::string, std::pair<int, bool>>;
    Names names(20s);
    const Names::Clock::time_point start{1000s};
    int read = 0;
    const auto get = [&](int profile, bool master, std::chrono::seconds after)
    {
      return *names.Get({profile, master}, start + after,
                        [&] { return std::make_shared<std::string>(std::to_string(++read)); });
    };
    Check("read", get(1, true, 0s), "1");
    Check("still fresh", get(1, true, 19s), "1");
    Check("the code was taken back", get(1, false, 19s), "2");
    Check("fresh for who has no code", get(1, false, 20s), "2");
    Check("and given again", get(1, true, 20s), "3");
    Check("another profile", get(2, true, 21s), "4");
    Check("no longer fresh", get(2, true, 41s), "5");
    Check("fresh from then on", get(2, true, 60s), "5");
  }
  {
    // What a job finds: together while there is time, and then as it comes
    Arrivals<std::string> found;
    const auto take = [&found](bool waits)
    {
      const auto all = found.Take(waits);
      std::string text = all ? "" : "nothing to say";
      for (const auto& one : all.value_or(std::vector<std::string>{}))
        text += one + ";";
      return text;
    };
    Check("nothing yet", take(true), "nothing to say");
    found.Add("films");
    found.Add("series");
    Check("there may be more", take(true), "nothing to say");
    Check("what there is, when nobody waits longer", take(false), "films;series;");
    Check("told once", take(false), "nothing to say");
    found.Add("people");
    Check("the rest as it comes", take(true), "people;");
    found.Add("episodes");
    found.End();
    Check("and the last, that ended meanwhile", found.Ended() ? take(true) : "", "episodes;");
    Check("no more", take(true), "nothing to say");
    Arrivals<std::string> none;
    none.End();
    const auto all = none.Take(true);
    Check("that there is nothing is said once", all && all->empty() && !none.Take(true) ? "yes" : "no", "yes");
  }

  std::printf("Search failures: %d/%d\n", failures, checks);
  return failures != 0;
}
