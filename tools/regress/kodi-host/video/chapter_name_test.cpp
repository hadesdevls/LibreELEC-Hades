// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What the TV and the phones show as the name of a chapter: video/ChapterName.h, over names as the programs that make
// files write them and as people do. All of them are made up.
#include "video/ChapterName.h"

#include <cstdio>
#include <string>

int main()
{
  int checks = 0, failures = 0;
  const auto check = [&](const std::string& name, int number, const std::string& numbered, const std::string& expected)
  {
    ++checks;
    const std::string got = KODI::VIDEO::ChapterName(name, number, numbered);
    if (got != expected && ++failures)
      std::printf("\"%s\" (%d): \"%s\", not \"%s\"\n", name.c_str(), number, got.c_str(), expected.c_str());
  };
  const std::string ENGLISH = "Chapter {0:d}";

  // Nothing but its number, however a program writes it
  for (const char* name : {"", "  ", "06", "6", " 6 ", "006", "#6", "6.", "(6)", "[06]", "Chapter 06", "Chapter 6", "CHAPTER 6", "chapter06",
                           "Chapter #6", "Chapter 6.", "Chapter 06:", "Chapter 6 - ", "Chap. 6", "Ch. 06", "Kapitel 06", "Chapitre 6",
                           "Capítulo 06", "Capitulo 6", "Capitolo 06", "Hoofdstuk 6", "Rozdział 06", "Kapitola 6", "Глава 6", "チャプター 06",
                           "チャプター06", "第6章", "第 6 章", "챕터 6", "Chapter 6/12", "Chapter 6 / 12", "Chapter 06 (6)", "Chapter 13"})
    check(name, 6, ENGLISH, "");
  // ... or its time
  for (const char* name : {"00:05:12", "0:05:12", "5:12", "00:05:12.345", "00:05:12.345000000", "00:05:12,345 ", "(00:05:12)", "00:05:12:07",
                           "Chapter 06 00:05:12", "Chapter 6 (00:05:12.345)", "00:05:12 Chapter"})
    check(name, 6, ENGLISH, std::string(name) == "00:05:12 Chapter" ? "Chapter" : "");

  // Its name, without what is told beside it
  for (const char* name : {"The Hunt", " The Hunt ", "Chapter 6: The Hunt", "Chapter 6 - The Hunt", "Chapter 06 – The Hunt", "Chapter 6 — The Hunt",
                           "Chapter 6. The Hunt", "Chapter 6 The Hunt", "Chapter 6, The Hunt", "Chapter 6 (The Hunt)", "Chapter 6 | The Hunt",
                           "Chapter 6:The Hunt", "chapter 006 _ The Hunt", "Kapitel 6: The Hunt", "6. The Hunt", "06 - The Hunt", "6) The Hunt",
                           "00:05:12 The Hunt", "00:05:12.345 - The Hunt", "Chapter 13: The Hunt"})
    check(name, 6, ENGLISH, "The Hunt");
  check("Capítulo 6: Años después", 6, ENGLISH, "Años después");
  check("第6章狩り", 6, ENGLISH, "狩り");
  check("第6章　狩り", 6, ENGLISH, "狩り");
  check("Chapter 6：狩り", 6, ENGLISH, "狩り");

  // What somebody wrote stays, with numbers too
  for (const char* name : {"Chapter One", "Chapter VI", "1984", "2049", "Chapter 2 of the story", "Chapter 2\tof the story", "3:10 to Yuma", "12 Angry Men", "7 - The End",
                           "7. The End", "6-Pack", "6.5", "Chapter 6.5", "Chapter 6-1", "6:00 AM Monday", "2001: A Space Odyssey", "100 %",
                           "The Hunt 2", "The Hunt: 6", "Apollo 13", "Part 6", "Chapter Two: 1984", "00:01:00Alpha", "Chapters 6", "Chapter 12345",
                           "Intro", "1. Introduction", "Αθήνα", "章", "6 6 6", "6 minutes later", "Grey ramp: Y 64 to 723 (0 to 1000 cd/m2)"})
    check(name, 6, ENGLISH, name);
  check("Chapter 6: 1984", 6, ENGLISH, "1984");
  for (const char* name : {"00:01:00 1917", "00:01:00. 1917", "00:01:00 - 1917 "})
    check(name, 6, ENGLISH, "1917");
  for (const char* name : {"00:01:00 - Bridge", "00:01:00.480 / Bridge", "00:01:00,900 Bridge"})
    check(name, 1, ENGLISH, "Bridge");
  check("Chapter 6: the hunt", 6, ENGLISH, "the hunt");
  check("Chapter 6: 3:10 to Yuma", 6, ENGLISH, "3:10 to Yuma");
  check("Chapter 6: Chapter 6", 6, ENGLISH, "Chapter 6");
  check("6. The Hunt", 0, ENGLISH, "6. The Hunt");

  // By the word that Kodi has in its language, also after the number
  check("Κεφάλαιο 06", 6, ENGLISH, "Κεφάλαιο 06");
  check("Κεφάλαιο 06", 6, "Κεφάλαιο {0:d}", "");
  check("κεφαλαιο 6: Αθήνα", 6, "Κεφάλαιο {0:d}", "Αθήνα");
  check("Chapter 06", 6, "Κεφάλαιο {0:d}", "");
  check("6. fejezet", 6, "{0:d}. fejezet", "");
  check("6. fejezet: Vadászat", 6, "{0:d}. fejezet", "Vadászat");
  check("16. fejezet Vadászat", 6, "{0:d}. fejezet", "Vadászat");
  check("16. fejezete Vadászat", 6, "{0:d}. fejezet", "16. fejezete Vadászat");
  check("6-bob", 6, "{0:d}-bob", "");
  check("6-bobsled", 6, "{0:d}-bob", "6-bobsled");
  // A text that is not what it should be changes nothing
  for (const char* numbered : {"", "{0:d}", "Chapter", "}{"})
  {
    check("16 The Hunt", 6, numbered, "16 The Hunt");
    check("Chapter 06", 6, numbered, "");
  }

  std::printf("Chapter name failures: %d/%d\n", failures, checks);
  return failures != 0;
}
