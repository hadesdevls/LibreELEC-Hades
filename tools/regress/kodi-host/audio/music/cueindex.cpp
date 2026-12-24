// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The time of an INDEX 01, in milliseconds and in frames of 1/75 s. A refusal
// leaves the whole album as one track, so only a time that says nothing is refused.
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>

struct CCueDocument
{
  static int ExtractTimeFromIndex(std::string_view index, int& tick);
};
#include "cueindex.inc"

int main()
{
  struct
  {
    const char* text;
    int ms;
    int frames;
  } constexpr CARRIED[] = {{" 00:00:75", 1000, 75},     {" 00:60:00", 60000, 4500},
                           {" 01:59:76", 120013, 9001}, {"\t02:75:80", 196066, 14705},
                           {" 35791:22:123", 2147483640, 161061273}},
              NOTED[] = {{" 00:00:01 ; moved", 13, 1}, {" 00:01:00\t// moved", 1000, 75}};
  constexpr const char* REFUSED[] = {"",          "0 00:01:00",      " 01:00",
                                     " :01:00",   " 01::00",         " 01:00:",
                                     " -1:00:00", " 00:-1:00",       " 00:00:-1",
                                     " 1x:00:00", " 00:1x:00",       " 00:00:1x",
                                     " 0:0:1:0",  " 35791:23:49",    " 4294967296:00:00",
                                     " 0:0:0x ;", " 0:4294967296:0", " 0:0:4294967296"};
  int plain = 0, carried = 0, noted = 0, refused = 0;
  // Every position of the first hour and a half
  for (int frame = 0; frame < 90 * 60 * 75; ++frame)
  {
    char text[32];
    std::snprintf(text, sizeof(text), " %02d:%02d:%02d", frame / 4500, frame / 75 % 60, frame % 75);
    int tick = -1;
    plain += CCueDocument::ExtractTimeFromIndex(text, tick) != frame * 40 / 3 || tick != frame;
  }
  const auto read = [](const auto& cases)
  {
    int failures = 0;
    for (const auto& c : cases)
    {
      int tick = -1;
      failures += CCueDocument::ExtractTimeFromIndex(c.text, tick) != c.ms || tick != c.frames;
    }
    return failures;
  };
  carried = read(CARRIED);
  noted = read(NOTED);
  for (const auto* text : REFUSED)
  {
    int tick = -1;
    refused += CCueDocument::ExtractTimeFromIndex(text, tick) != -1 || tick != -1;
  }
  std::printf("CUE index failures: plain %d/405000, carried %d/%zu, noted %d/%zu, refused %d/%zu\n",
              plain, carried, std::size(CARRIED), noted, std::size(NOTED), refused, std::size(REFUSED));
  return plain || carried || noted || refused;
}
