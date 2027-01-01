// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The letters of a list (guilib/HadesLetters.*), with the tables of Kodi that say how a letter is sorted
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace
{
std::string g_language = "eng";
int g_checks = 0, g_failures = 0;
}

namespace capitals
{
//CAPITALS
}

struct StringUtils
{
  static std::wstring ToUpper(std::wstring_view of)
  {
    std::wstring text(of);
    for (auto& letter : text)
      letter = capitals::toupperUnicode(letter);
    return text;
  }
  static wchar_t GetNordicCollationWeight(std::string_view languageCode, wchar_t codepoint) noexcept;
};
struct CLangCodeExpander
{
  static constexpr int ISO_639_2 = 0;
};
struct
{
  std::string GetLanguageAs(int, bool) const { return g_language; }
} g_langInfo;
static bool CollationMirrorsMySql()
{
  return false;
}

//WEIGHTS

#include "HadesLetters.h"
#include "HadesLetters.cpp"

using namespace KODI::GUILIB::LETTERS;

static std::string Utf8(const std::wstring& text)
{
  std::string out;
  for (const wchar_t c : text)
  {
    if (c < 0x80)
      out += static_cast<char>(c);
    else if (c < 0x800)
      (out += static_cast<char>(0xC0 | c >> 6)) += static_cast<char>(0x80 | (c & 63));
    else if (c < 0x10000)
      ((out += static_cast<char>(0xE0 | c >> 12)) += static_cast<char>(0x80 | (c >> 6 & 63))) += static_cast<char>(0x80 | (c & 63));
    else
      out += "?";
  }
  return out;
}

static std::vector<Letter> LettersOf(const std::vector<std::wstring>& names)
{
  return Of(names.size(), [&names](size_t i) -> const std::wstring& { return names[i]; },
            [](wchar_t letter) { return GetCollationWeight(letter); });
}

// names already in their order, the letters that are shown, and the row of each
static void Check(const char* what, const std::vector<std::wstring>& names, const std::wstring& shown, const std::vector<int>& rows)
{
  ++g_checks;
  std::wstring got;
  std::vector<int> at;
  for (const auto& letter : LettersOf(names))
    got += letter.shown, at.push_back(letter.row);
  if (got == shown && at == rows)
    return;
  ++g_failures;
  std::printf("%s: got '%s' instead of '%s', rows", what, Utf8(got).c_str(), Utf8(shown).c_str());
  for (const int row : at)
    std::printf(" %d", row);
  std::printf("\n");
}

static void Is(const char* what, int got, int wanted)
{
  ++g_checks;
  if (got == wanted)
    return;
  ++g_failures;
  std::printf("%s: %d instead of %d\n", what, got, wanted);
}

int main()
{
  Check("nothing", {}, L"", {});
  Check("one", {L"Alba", L"arena"}, L"A", {0});
  Check("Latin, with accents and small letters", {L"Alba", L"\u00c1ngel", L"bruma", L"Eco", L"\u00c9rase", L"\u00eatre", L"Efecto", L"\u00d1and\u00fa", L"Nube", L"\u0106ma"},
        L"ABENC", {0, 2, 3, 7, 9});
  Check("numbers and signs together", {L"!Ya", L"'Heroes'", L"\u00a1Ay!", L"\u00bfQui\u00e9n?", L"\u2026And", L"\u201cHeroes\u201d", L"10cc", L"2001", L"99", L"\u0661\u0662", L"\u06f1", L"\uff11", L"\u300cA\u300d", L"_x", L"[z]", L"Abba"}, L"#A", {0, 15});
  Check("Greek", {L"\u0386\u03bd\u03bf\u03b9\u03be\u03b7", L"\u03b1\u03b3\u03ac\u03c0\u03b7", L"\u0392\u03ac\u03c1\u03ba\u03b1", L"\u0388\u03bd\u03b1", L"\u0395\u03bb\u03bb\u03ac\u03b4\u03b1", L"\u1f1c\u03c1\u03c9\u03c2", L"\u038f\u03c1\u03b1", L"\u03c9\u03b4\u03ae"},
        L"\u0391\u0392\u0395\u03a9", {0, 2, 3, 6});
  Check("Russian", {L"\u0410\u043d\u043d\u0430", L"\u0431\u0435\u0440\u0435\u0433", L"\u0415\u043b\u043a\u0430", L"\u0401\u0436\u0438\u043a", L"\u0435\u0449\u0451", L"\u042f\u0431\u043b\u043e\u043a\u043e"},
        L"\u0410\u0411\u0415\u042f", {0, 1, 2, 5});
  // あい いぬ がらす さくら ざる ぱん んだ アニメ ガラス パン 漢字 東京
  Check("Japanese", {L"\u3042\u3044", L"\u3044\u306c", L"\u304c\u3089\u3059", L"\u3055\u304f\u3089", L"\u3056\u308b", L"\u3071\u3093", L"\u3083\u3042", L"\u3093\u3060", L"\u30a2\u30cb\u30e1", L"\u30ac\u30e9\u30b9", L"\u30d1\u30f3", L"\u6771\u4eac", L"\u6f22\u5b57", L"\uf900"},
        L"\u3042\u304b\u3055\u306f\u3084\u308f\u30a2\u30ab\u30cf\u6f22", {0, 2, 3, 5, 6, 7, 8, 9, 10, 11});
  Check("small ones of Japanese", {L"\u3041\u3042", L"\u3043", L"\u3095", L"\u3096", L"\u3063\u3066", L"\u3087"}, L"\u3042\u308f\u305f\u3084", {0, 2, 4, 5});
  // 가 까 나 다 따 라 하
  Check("Korean", {L"\uac00\uc744", L"\uae4c\ub9c8\uadc0", L"\ub098\ubb34", L"\ub2e4\ub9ac", L"\ub530\ub73b", L"\ub77c\ub77c", L"\ud558\ub298", L"\ud7a3"}, L"\u3131\u3134\u3137\u3139\u314e", {0, 2, 3, 5, 6});
  Check("Arabic", {L"\u0622\u0633\u064a\u0627", L"\u0623\u0645", L"\u0625\u0644\u0649", L"\u0627\u0644\u0644\u064a\u0644", L"\u0671\u0644", L"\u0628\u062d\u0631", L"\u0645\u0635\u0631", L"\u064a\u0648\u0645"}, L"\u0627\u0628\u0645\u064a", {0, 5, 6, 7});
  Check("Hebrew", {L"\u05d0\u05d1\u05d0", L"\u05d1\u05d9\u05ea", L"\u05d1\u05df"}, L"\u05d0\u05d1", {0, 1});
  Check("Georgian keeps the letters it writes with", {L"\u10d0\u10db\u10d1\u10d0\u10d5\u10d8", L"\u10d1\u10d0\u10d7\u10e3\u10db\u10d8", L"\u10d0\u10db"}, L"\u10d0\u10d1\u10d0", {0, 1, 2});
  Check("Chinese is thousands of characters, and one letter", {L"Zoo", L"\u3400", L"\u4e00\u5929", L"\u5317\u4eac", L"\u9fa5", {static_cast<wchar_t>(0x20001)}}, L"Z\u6f22", {0, 1});
  Check("outside what Kodi weighs", {L"Zoo", {static_cast<wchar_t>(0x1F3B5)}, {static_cast<wchar_t>(0x1F3B5), L'a'}}, {L'Z', static_cast<wchar_t>(0x1F3B5)}, {0, 1});
  Check("several alphabets", {L"7", L"Abba", L"Zoo", L"\u0391\u03b8\u03ae\u03bd\u03b1", L"\u0410\u043d\u043d\u0430", L"\u3042\u3044", L"\uac00\uc744"}, L"#AZ\u0391\u0410\u3042\u3131", {0, 1, 2, 3, 4, 5, 6});
  Check("a name without anything is of no letter", {L"", L"Abba", L"", L"Ayer", L"Bruma"}, L"AB", {1, 4});
  Check("the other way", {L"Zoo", L"Nube", L"\u00c9rase", L"Eco", L"Alba", L"99"}, L"ZNEA#", {0, 1, 2, 4, 5});
  Check("the folders first, and then the alphabet again", {L"Alba", L"Eco", L"Zoo", L"Arena", L"\u00c9rase", L"Eco", L"Zeta"}, L"AEZAEZ", {0, 1, 2, 3, 4, 6});
  // (a collation that leaves them after Z)
  Check("a place of its own after the alphabet", {L"Alba", L"Eco", L"Zoo", L"\u00c1ngel", L"\u00e1mbar", L"\u00c9rase", L"\u00e9tude"}, L"AEZ\u00c1\u00c9", {0, 1, 2, 3, 5});

  g_language = "swe";
  Check("Swedish", {L"Abba", L"Oslo", L"Zoo", L"\u00c5ngest", L"\u00e5r", L"\u00c4lska", L"\u00d6ga"}, L"AOZ\u00c5\u00c4\u00d6", {0, 1, 2, 3, 5, 6});
  g_language = "dan";
  Check("Danish", {L"Abba", L"Oslo", L"Zoo", L"\u00c6ble", L"\u00d8l", L"\u00f6l", L"\u00c5r"}, L"AOZ\u00c6\u00d8\u00c5", {0, 1, 2, 3, 4, 6});
  g_language = "eng";

  const auto letters = LettersOf({L"", L"Alba", L"Arena", L"Bruma", L"Eco", L"\u00c9rase", L"Efecto"});
  Is("letters", static_cast<int>(letters.size()), 3);
  Is("at: before the first", At(letters, 0), -1);
  Is("at: the first of its letter", At(letters, 3), 1);
  Is("at: inside", At(letters, 5), 2);
  Is("at: none", At({}, 5), -1);
  Is("down from before", Beside(letters, 0, 1), 0);
  Is("down", Beside(letters, 1, 1), 1);
  Is("down from inside", Beside(letters, 2, 1), 1);
  Is("down from the last", Beside(letters, 4, 1), -1);
  Is("up to where it begins", Beside(letters, 6, -1), 2);
  Is("up", Beside(letters, 4, -1), 1);
  Is("up from the first", Beside(letters, 1, -1), -1);
  Is("up from before", Beside(letters, 0, -1), -1);
  Is("without letters", Beside({}, 3, 1), -1);
  Is("without letters, up", Beside({}, 3, -1), -1);
  Is("all fit", First(5, 4, 8), 0);
  Is("as many as fit", First(8, 7, 8), 0);
  Is("the first ones", First(30, 2, 9), 0);
  Is("the middle", First(30, 15, 9), 11);
  Is("the last ones", First(30, 29, 9), 21);
  Is("before the first", First(30, -1, 9), 0);
  std::printf("Letters of the lists failures: %d/%d\n", g_failures, g_checks);
  return g_failures != 0;
}
