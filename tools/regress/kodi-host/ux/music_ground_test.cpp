// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Built by music_ground.py with music/HadesMusicGround.* of the source.
#include <algorithm>
#include <chrono>
#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "HadesMusicGround.h"
#include "HadesMusicGround.cpp"

using namespace KODI::MUSIC;
using namespace std::chrono_literals;
using Art = std::map<std::string, std::string, std::less<>>;
using Pictures = std::vector<std::string>;

int checks = 0, failures = 0;
void check(bool right, const char* said)
{
  ++checks;
  if (!right)
  {
    ++failures;
    std::cout << "FAIL: " << said << '\n';
  }
}

int main()
{
  const Art band{{"album.thumb", "cover"}, {"artist.fanart", "a"}, {"artist.fanart1", "b"}, {"artist.fanart2", "c"},
                 {"artist.thumb", "face"}, {"albumartist.fanart", "z"}, {"albumartist.fanart1", "y"}};
  check(GroundsOf(band, "a") == Pictures{"a", "b", "c"}, "all those of the artist, and nothing else of him");
  check(GroundsOf(band, "b") == Pictures{"b", "a", "c"}, "first the one that Kodi takes, and once");
  check(GroundsOf(band, "own") == Pictures{"own", "a", "b", "c"}, "and one that is of the song itself");
  check(GroundsOf(band, "") == Pictures{"a", "b", "c"}, "none of its own");
  check(GroundsOf({}, "") == Pictures{} && GroundsOf({}, "a") == Pictures{"a"}, "one, as always");
  check(GroundsOf({{"artist.fanart", "a"}, {"artist1.fanart", "b"}, {"artist1.fanart3", "c"}}, "a") == Pictures{"a", "b", "c"}, "of all who sing");
  check(GroundsOf({{"albumartist.fanart", "z"}, {"albumartist1.fanart", "y"}}, "z") == Pictures{"z", "y"}, "of whose record it is, with none of who sings");
  check(GroundsOf({{"artist.fanart", ""}, {"artist.fanart1", "b"}, {"artist.fanart2", "b"}}, "") == Pictures{"b"}, "one that is empty, and one that is twice");
  check(GroundsOf({{"artist.fanartsmall", "s"}, {"artist.fanart1.old", "o"}, {"artists.fanart", "p"}, {"myartist.fanart", "m"}, {"fanart", "f"}, {"artist.banner", "n"}, {"albums.fanart", "l"}}, "") == Pictures{}, "other names");
  check(GroundsOf({{"artist10.fanart12", "a"}}, "") == Pictures{"a"}, "numbers of two digits");

  const Pictures three{"a", "b", "c"}, one{"a"}, others{"x", "y"};
  {
    CMusicGround ground;
    Clock::time_point now{1000s};
    const auto seen = [&](const std::string& song, const Pictures& pictures, bool still = false) { return ground.Picture(song, pictures, still, now); };
    check(seen("1", three) == "a", "the first one");
    now += 119s;
    check(seen("1", three) == "a", "for two minutes");
    now += 1s;
    check(seen("1", three) == "b", "and then the next one");
    now += 100s;
    check(seen("1", three) == "b" && (now += 20s, seen("1", three)) == "c", "for as long");
    now += 120s;
    check(seen("1", three) == "a", "and from the start");
    now += 60s;
    check(seen("2", three) == "b" && seen("2", three) == "b", "another song, another picture, once");
    now += 119s;
    check(seen("2", three) == "b" && (now += 1s, seen("2", three)) == "c", "with its whole time");
    now += 130s;
    ground.Rest(now);
    check(seen("2", three) == "c" && (now += 120s, seen("2", three)) == "a", "the screen was closed for a while");
  }
  {
    CMusicGround ground;
    Clock::time_point now{1000s};
    const auto seen = [&](const std::string& song, const Pictures& pictures, bool still = false) { return ground.Picture(song, pictures, still, now); };
    seen("1", three, true);
    now += 500s;
    check(seen("1", three, true) == "a", "it stays, for whom wants less to move");
    check(seen("2", three, true) == "b", "but for the next song");
    now += 10s;
    check(seen("3", {}, true) == "b", "the last one stays while those of the next song are not known");
    now += 1s;
    check(seen("3", others, true) == "x", "and then the first one of the other artist");
    now += 119s;
    check(seen("3", others) == "x" && (now += 1s, seen("3", others)) == "y", "that has its whole time as well");
    check(seen("4", {}) == "y" && (now += 2s, seen("4", {})) == "", "an artist without any");
    check(seen("4", others) == "x" && seen("4", {}) == "", "and one whose pictures were taken away");
    check(seen("5", one) == "a" && (now += 300s, seen("5", one)) == "a" && seen("6", one) == "a", "a single one is always there");
  }
  std::cout << "Pictures of the music failures: " << failures << '/' << checks << '\n';
  return failures ? 1 : 0;
}
