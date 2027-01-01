/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Which channels answer to a few words, and in which order: windows/HomeFindTv.h. And which addresses are a genre.
#include "utils/FoldText.h"
#include "windows/HomeFindTv.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace KODI::HOME;
using KODI::UTILS::Fold;
using By = FoundChannel::By;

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

struct Channel
{
  const wchar_t *number, *name, *now, *next;
  bool locked{false};
};
const std::vector<Channel> HOUSE{
    {L"1", L"Harbour One", L"The evening news", L"Terror on the pier"},
    {L"2", L"Kestrel News", L"Weather", L"The evening news"},
    {L"3", L"Canción Sur", L"El tiempo mañana", L"Canción de otoño"},
    {L"12", L"Channel 3", L"Terror on the pier", L"Harbour lights"},
    {L"13.1", L"Night Owl", L"Terror at noon", L"Weather", true},
    {L"14", L"Silent", nullptr, nullptr},
    {L"15", L"The News Hour", L"News of the harbour", L"Tomorrow"},
};

std::string Found(std::wstring_view words, size_t limit = 20, bool tells = false)
{
  FoldedChannels channels;
  for (const auto& [number, name, now, next, locked] : HOUSE)
  {
    const int place = static_cast<int>(channels.names.size());
    channels.numbers.push_back(Fold(number));
    channels.names.push_back({place, Fold(name), {}, 0});
    if (now)
      channels.now.push_back({place, Fold(now), {}, 0});
    if (next)
      channels.next.push_back({place, Fold(next), {}, 0});
  }
  std::string all, asked;
  const auto may = [&asked](size_t place, By by)
  {
    asked += (asked.empty() ? "" : " ") + std::to_string(place) + (by == By::NOW ? "n" : by == By::NEXT ? "x" : "?");
    return !HOUSE[place].locked;
  };
  for (const auto& [place, by] : BestChannels(channels, Fold(words), limit, may))
    all += (all.empty() ? "" : " ") + std::to_string(place) + (by == By::NOW ? "n" : by == By::NEXT ? "x" : "");
  return tells ? asked : all;
}
} // namespace

int main()
{
  // By its number: that one first, and then those that have it in the name
  Check("a number", Found(L"3"), "2 3");
  Check("a number of two parts", Found(L"13.1"), "4");
  Check("a number is whole", Found(L"14"), "5");
  Check("half a number is of none", Found(L"13"), "");

  // By its name, by what is on now and by what comes next, in that order, and each one once
  Check("a name", Found(L"kestrel"), "1");
  Check("without its accent", Found(L"cancion"), "2");
  Check("with it", Found(L"CANCIÓN"), "2");
  Check("a name before a programme", Found(L"news"), "1 6 0n");
  Check("now, and then next", Found(L"evening news"), "0n 1x");
  Check("a name, now and next", Found(L"harbour"), "0 6n 3x");
  Check("the programme without its accents", Found(L"manana"), "2n");
  Check("the one that comes next", Found(L"otono"), "2x");
  Check("nothing", Found(L"zebra"), "");
  Check("no words", Found(L""), "");

  // One that is behind the code of the parents is found by its name, and never by its programme
  Check("a locked one is not found by what it shows", Found(L"terror"), "3n 0x");
  Check("nor by what comes next", Found(L"weather"), "1n");
  Check("it is by its name", Found(L"owl"), "4");
  Check("it is asked for those found by the programme", Found(L"terror", 20, true), "4n 3n 0x");
  Check("and for no other", Found(L"harbour", 20, true), "6n 3x");
  Check("nor for one that is there already", Found(L"cancion", 20, true), "");
  Check("a locked one takes the place of no other", Found(L"terror", 1), "3n");

  // No more than those that fit, whatever they are found by
  Check("one", Found(L"news", 1), "1");
  Check("two", Found(L"news", 2), "1 6");
  Check("the programme fills what is left", Found(L"harbour", 2), "0 6n");
  Check("no place, no question", Found(L"news", 2, true), "");
  Check("none", Found(L"3", 0), "");
  Check("the number has the only place", Found(L"3", 1), "2");

  Check("no channels", std::to_string(BestChannels({}, L"3", 20, [](size_t, By) { return true; }).size()), "0");

  const auto genre = [](const char* url, bool is) { Check(url, IsGenre(url) ? "yes" : "no", is ? "yes" : "no"); };
  genre("videodb://movies/genres/3/", true);
  genre("videodb://tvshows/genres/123/", true);
  genre("videodb://movies/genres/", false);
  genre("videodb://movies/genres//", false);
  genre("videodb://movies/genres/3", false);
  genre("videodb://movies/genres/3/7", false);
  genre("videodb://movies/genres/3/7/", false);
  genre("videodb://tvshows/genres/3/7/", false);
  genre("videodb://movies/genres/x/", false);
  genre("videodb://musicvideos/genres/3/", false);
  genre("videodb://movies/actors/3/", false);
  genre("", false);
  std::printf("Channels in the search failures: %d/%d\n", failures, checks);
  return failures != 0;
}
