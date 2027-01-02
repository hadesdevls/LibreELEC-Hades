// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades

// What there is to go on watching, the rows of the first page of Home and how a name is compared, without Kodi.

#include "utils/FoldText.h"
#include "windows/HomeNext.h"
#include "windows/HomeRows.h"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace KODI::HOME;
using KODI::UTILS::Fold;
using KODI::UTILS::Match;
using KODI::UTILS::Matches;

namespace
{
int checked[5]{};
int failed[5]{};
int part = 0;

void Check(bool value, int line)
{
  ++checked[part];
  if (!value)
  {
    ++failed[part];
    std::fprintf(stderr, "Home, first page: line %d\n", line);
  }
}
#define CHECK(condition) Check((condition), __LINE__)

constexpr const char* DAY[] = {"",
                               "2026-12-01 21:00:00",
                               "2026-12-02 21:00:00",
                               "2026-12-03 21:00:00",
                               "2026-12-04 21:00:00",
                               "2026-12-05 21:00:00"};
constexpr const char* OLD = "2026-01-01 10:00:00";

Seen Watched(int id, int show, int season, int episode, int day)
{
  return {id, show, season, episode, true, false, DAY[day], OLD};
}
Seen Unseen(int id, int show, int season, int episode, std::string added = OLD)
{
  return {id, show, season, episode, false, false, "", std::move(added)};
}
Seen HalfWay(int id, int show, int season, int episode, int day)
{
  return {id, show, season, episode, false, true, DAY[day], OLD};
}

void Next()
{
  part = 0;
  // The one after the last that was seen, and nothing of a series that was not begun or that was finished.
  auto all = GoingOn({Unseen(3, 1, 1, 3), Watched(1, 1, 1, 1, 1), Watched(2, 1, 1, 2, 2), Unseen(4, 1, 1, 4),
                      Unseen(10, 2, 1, 1), Unseen(11, 2, 1, 2), Watched(20, 3, 1, 1, 3), Watched(21, 3, 1, 2, 3)});
  CHECK(all.size() == 1 && all[0].id == 3 && all[0].why == Why::NEXT && all[0].when == DAY[2]);

  // It goes on to the next season.
  all = GoingOn({Watched(1, 1, 1, 9, 1), Unseen(2, 1, 2, 1), Unseen(3, 1, 2, 2)});
  CHECK(all.size() == 1 && all[0].id == 2);
  // One that was seen already is not told to be the next one.
  all = GoingOn({Watched(1, 1, 1, 1, 5), Watched(2, 1, 1, 2, 1), Unseen(3, 1, 1, 3)});
  CHECK(all.size() == 1 && all[0].id == 3);
  // A whole season marked at once has one date, and it is the last of them that counts.
  all = GoingOn({Watched(1, 1, 1, 1, 1), Watched(2, 1, 1, 2, 1), Watched(3, 1, 1, 3, 1), Unseen(4, 1, 1, 4)});
  CHECK(all.size() == 1 && all[0].id == 4);
  // Marked as seen without a date
  all = GoingOn({Watched(1, 1, 1, 1, 0), Unseen(2, 1, 1, 2)});
  CHECK(all.size() == 1 && all[0].id == 2 && all[0].why == Why::NEXT);

  // What was left half way goes before what comes next.
  all = GoingOn({Watched(1, 1, 1, 1, 1), HalfWay(2, 1, 1, 2, 2), Unseen(3, 1, 1, 3)});
  CHECK(all.size() == 1 && all[0].id == 2 && all[0].why == Why::RESUME && all[0].when == DAY[2]);
  // Also in the first episode of all
  all = GoingOn({HalfWay(1, 1, 1, 1, 3), Unseen(2, 1, 1, 2)});
  CHECK(all.size() == 1 && all[0].id == 1 && all[0].why == Why::RESUME && all[0].touched == DAY[3]);
  // An old one that was never ended does not hold the series back.
  all = GoingOn({HalfWay(1, 1, 1, 1, 1), Watched(2, 1, 1, 2, 2), Watched(3, 1, 1, 3, 3), Unseen(4, 1, 1, 4)});
  CHECK(all.size() == 1 && all[0].id == 4 && all[0].why == Why::NEXT);
  // The next one is the one that was begun, though the one before it was seen again later.
  all = GoingOn({Watched(1, 1, 1, 1, 4), HalfWay(2, 1, 1, 2, 2), Unseen(3, 1, 1, 3)});
  CHECK(all.size() == 1 && all[0].id == 2 && all[0].why == Why::RESUME && all[0].when == DAY[4]);
  // Of two half way, the last one
  all = GoingOn({HalfWay(1, 1, 1, 1, 3), HalfWay(2, 1, 1, 2, 2)});
  CHECK(all.size() == 1 && all[0].id == 1);
  // One that is seen again and left half way
  Seen again = HalfWay(2, 1, 1, 2, 5);
  again.seen = true;
  all = GoingOn({Watched(1, 1, 1, 1, 1), again, Unseen(3, 1, 1, 3)});
  CHECK(all.size() == 1 && all[0].id == 2 && all[0].why == Why::RESUME);

  // Of those of one date, the later in the series
  all = GoingOn({Watched(1, 1, 1, 1, 1), Unseen(2, 1, 1, 2), Watched(3, 1, 1, 3, 1), Unseen(4, 1, 1, 4)});
  CHECK(all.size() == 1 && all[0].id == 4);
  // Specials do not slip in, before or after, unless one was left half way.
  all = GoingOn({Unseen(9, 1, 0, 1), Watched(1, 1, 1, 1, 1), Unseen(2, 1, 1, 2)});
  CHECK(all.size() == 1 && all[0].id == 2);
  all = GoingOn({Watched(9, 1, 0, 1, 5), Unseen(8, 1, 0, 2), Unseen(1, 1, 1, 1)});
  CHECK(all.empty());
  all = GoingOn({HalfWay(9, 1, 0, 1, 5), Unseen(1, 1, 1, 1)});
  CHECK(all.size() == 1 && all[0].id == 9 && all[0].why == Why::RESUME);

  // An episode that arrives later brings the series back, at its date.
  all = GoingOn({Watched(1, 1, 1, 1, 1), Unseen(2, 1, 1, 2, DAY[4]), HalfWay(5, 2, 1, 1, 3)});
  CHECK(all.size() == 2 && all[0].id == 2 && all[0].why == Why::FRESH && all[0].when == DAY[4] &&
        all[0].touched == DAY[1] && all[1].id == 5);
  // The most recent first
  all = GoingOn({Watched(1, 1, 1, 1, 1), Unseen(2, 1, 1, 2), Watched(3, 2, 1, 1, 3), Unseen(4, 2, 1, 2),
                 HalfWay(5, 3, 1, 1, 2)});
  CHECK(all.size() == 3 && all[0].id == 4 && all[1].id == 5 && all[2].id == 2);
  CHECK(GoingOn({}).empty());

  // An add-on's list, by its numbers
  CHECK(Following({{1, 1, true, false}, {1, 2, true, true}, {1, 3, true, false}}, 1, 2) == 2U);
  CHECK(Following({{1, 3, true, false}, {1, 2, true, true}, {1, 1, true, false}}, 1, 2) == 0U);
  CHECK(Following({{1, 5, true, false}, {1, 4, true, false}, {1, 3, true, false}, {1, 2, true, true}}, 1, 2) == 2U);
  CHECK(Following({{1, 2, true, true}, {1, 3, true, false}, {1, 4, true, false}}, 1, 2) == 1U);
  CHECK(Following({{-1, 4, true, false}, {-1, 5, true, false}}, 2, 4) == 1U);
  CHECK(Following({{1, 9, true, true}, {2, 2, true, false}, {2, 1, true, false}}, 1, 9) == 2U);
  CHECK(!Following({{1, 1, true, false}, {1, 2, true, true}, {-1, -1, true, false}}, 1, 2));
  CHECK(!Following({{1, 2, true, true}, {1, 3, false, false}}, 1, 2));
  // and by its order, when it has none
  CHECK(Following({{-1, -1, true, false}, {-1, -1, true, true}, {-1, -1, false, false}, {-1, -1, true, false}}, -1,
                  -1) == 3U);
  CHECK(!Following({{-1, -1, true, false}, {-1, -1, true, true}}, -1, -1));
  CHECK(!Following({{-1, -1, true, false}, {-1, -1, true, false}}, -1, -1));
  CHECK(!Following({{-1, -1, true, true}, {-1, -1, true, true}, {-1, -1, true, false}}, -1, -1));
  CHECK(!Following({}, 1, 1));
  // A list of what to watch next has several series
  CHECK(Following({{1, 2, true, true}, {1, 3, true, false, true}, {1, 4, true, false}}, 1, 2) == 2U);
  CHECK(!Following({{1, 2, true, true}, {1, 3, true, false, true}}, 1, 2));
  CHECK(!Following({{-1, -1, true, true}, {-1, -1, true, false, true}, {-1, -1, true, false}}, -1, -1));

  CHECK(WorthKeeping(5400, false) && !WorthKeeping(150, false) && WorthKeeping(150, true) && !WorthKeeping(20, true) &&
        !WorthKeeping(0, false));

  // A video that was noted, and what Kodi says of it now: left there, known, episode, half way, seen
  CHECK(WhatBecame(true, true, false, true, false) == Became::LEFT && WhatBecame(false, true, true, true, true) == Became::LEFT);
  CHECK(WhatBecame(true, true, false, false, true) == Became::GONE && WhatBecame(true, true, true, false, true) == Became::SEEN &&
        WhatBecame(false, true, true, false, true) == Became::SEEN && WhatBecame(false, true, false, false, true) == Became::GONE);
  CHECK(WhatBecame(true, true, true, false, false) == Became::GONE && WhatBecame(false, true, true, false, false) == Became::SAME);
  CHECK(WhatBecame(true, false, false, false, false) == Became::SAME && WhatBecame(true, false, false, true, false) == Became::SAME &&
        WhatBecame(true, false, true, false, true) == Became::SEEN);

  const std::vector<Candidate> titles{{"ember", DAY[1], DAY[1], ""},
                                      {"meridian", DAY[3], DAY[3], ""},
                                      {"ember", DAY[4], DAY[4], ""},
                                      {"taken out", DAY[5], DAY[2], DAY[3]},
                                      {"seen since", DAY[2], DAY[4], DAY[3]}};
  CHECK((InOrder(titles, 25) == std::vector<size_t>{2, 1, 4}));
  CHECK((InOrder(titles, 2) == std::vector<size_t>{2, 1}));
  CHECK(InOrder({}, 5).empty());

  // What was left long ago, counted from the last thing that was watched
  constexpr int HALF_A_YEAR = 183;
  const std::string now = "2026-12-30 21:00:00";
  CHECK(InTheRow({}, now, HALF_A_YEAR) == 0 && InTheRow({"2024-01-01 10:00:00"}, now, HALF_A_YEAR) == 1);
  CHECK(InTheRow({"2026-12-30 10:00:00", "2026-12-01 10:00:00", "2026-06-30 23:59:59", "2026-06-29 10:00:00", "2025-01-01 10:00:00"}, now, HALF_A_YEAR) == 3);
  CHECK(InTheRow({"2024-03-10 10:00:00", "2024-02-28 10:00:00", "2023-09-09 10:00:00", "2023-09-08 10:00:00"}, now, HALF_A_YEAR) == 3);
  // and for how long is for the user to say: a month, three, a year and for ever
  const std::vector<std::string> left{"2026-12-30 10:00:00", "2026-11-29 10:00:00", "2026-11-28 10:00:00", "2026-09-29 10:00:00",
                                      "2026-09-28 10:00:00", "2025-12-29 10:00:00", "2025-12-28 10:00:00", "1999-01-01 10:00:00"};
  CHECK(InTheRow(left, now, 31) == 2 && InTheRow(left, now, 92) == 4 && InTheRow(left, now, 366) == 6 && InTheRow(left, now, 0) == 8);
  // A clock that was wrong hides nothing, and neither does what has no date.
  CHECK(InTheRow({"2031-01-01 10:00:00", "2026-12-30 10:00:00", "2026-11-01 10:00:00", "2020-01-01 10:00:00"}, now, HALF_A_YEAR) == 3);
  CHECK(InTheRow({"2031-01-01 10:00:00", "2030-01-01 10:00:00"}, now, HALF_A_YEAR) == 2);
  CHECK(InTheRow({"2026-12-30 10:00:00", "", ""}, now, HALF_A_YEAR) == 3 && InTheRow({"", ""}, now, HALF_A_YEAR) == 2);
  CHECK(InTheRow({"2026-12-30 10:00:00", "not a date", "2026-13-40 10:00:00"}, now, HALF_A_YEAR) == 3);
  CHECK(DayOf("1970-01-02 00:00:00") == 1 && DayOf("2024-03-01") == *DayOf("2024-02-28") + 2 && !DayOf("2023-02-29") &&
        !DayOf("2026-1-01 10:00") && !DayOf("2026-12"));
}

void Pictures()
{
  part = 4;
  // What the user wants of a row, and what it is shown as
  CHECK(Shaped(Look::POSTER, Shape::USUAL) == Look::POSTER && Shaped(Look::LANDSCAPE, Shape::USUAL) == Look::LANDSCAPE);
  CHECK(Shaped(Look::POSTER, Shape::WIDE) == Look::LANDSCAPE && Shaped(Look::LANDSCAPE, Shape::WIDE) == Look::LANDSCAPE);
  CHECK(Shaped(Look::POSTER, Shape::UPRIGHT) == Look::POSTER && Shaped(Look::LANDSCAPE, Shape::UPRIGHT) == Look::WORDED);
  for (const auto shape : {Shape::USUAL, Shape::UPRIGHT, Shape::WIDE})
    CHECK(Shaped(Look::TILES, shape) == Look::TILES);
  CHECK(LookName(Look::WORDED) == "worded" && LookName(Look::POSTER) == "poster" && LookName(Look::LANDSCAPE) == "landscape" &&
        LookName(Look::TILES) == "tiles");

  const std::string a(64, 'a'), b(64, 'b');
  Shapes shapes;
  CHECK(shapes.Save().empty() && Shapes::Read("").Save().empty() && shapes.Of("continue") == Shape::USUAL);
  shapes.Set("continue", Shape::UPRIGHT);
  shapes.Set(a, Shape::WIDE);
  shapes.Set("genre:Drama", Shape::WIDE);
  CHECK(shapes.Save() == "v1:pcontinue,w" + a + ",wgenre:Drama" && Shapes::Read(shapes.Save()).Save() == shapes.Save());
  CHECK(shapes.Of("continue") == Shape::UPRIGHT && shapes.Of(a) == Shape::WIDE && shapes.Of(b) == Shape::USUAL);
  shapes.Set("continue", Shape::WIDE);
  CHECK(shapes.Save() == "v1:w" + a + ",wgenre:Drama,wcontinue");
  shapes.Set("continue", Shape::USUAL);
  CHECK(shapes.Of("continue") == Shape::USUAL && shapes.Save() == "v1:w" + a + ",wgenre:Drama");
  // Those of add-ons go with their row, and those of the library are there when they are back
  shapes.Set(b, Shape::UPRIGHT);
  shapes.Keep([&b](const std::string& key) { return key == b; });
  CHECK(shapes.Save() == "v1:wgenre:Drama,p" + b);
  // What was written by hand, or by another version
  CHECK(Shapes::Read("v2:pcontinue").Save().empty() && Shapes::Read("pcontinue").Save().empty());
  CHECK(Shapes::Read("v1:,p,xcontinue,pnothing,pcontinue,p" + std::string(64, 'g') + ",p" + std::string(63, 'a') + ",lfilms,wfilms,").Save() ==
        "v1:pcontinue,wfilms");
  CHECK(Shapes::Read("v1:" + std::string(9000, 'p')).Save().empty());
  shapes = {};
  for (int i = 0; i < 200; ++i)
    shapes.Set("genre:" + std::to_string(i), Shape::WIDE);
  CHECK(shapes.Of("genre:79") == Shape::WIDE && shapes.Of("genre:80") == Shape::USUAL && Shapes::Read(shapes.Save()).Save() == shapes.Save());
}

std::string Names(const FirstRows& rows)
{
  std::string all;
  for (size_t i = 0; i < rows.Count(); ++i)
    all += (i ? " " : "") + rows[i].id;
  return all;
}

void Rows()
{
  part = 1;
  const std::string a(64, 'a'), b(64, 'b'), c(64, 'c');
  CHECK(Names(FirstRows::Read("", {})) == "continue films episodes shortcuts");
  // Those of add-ons that the user had before go after what goes on, in their order.
  CHECK(Names(FirstRows::Read("", {a, b})) == "continue " + a + " " + b + " films episodes shortcuts");
  auto rows = FirstRows::Read("v1:lfilms,k" + a + ",lcontinue", {a});
  CHECK(Names(rows) == "films " + a + " continue");
  CHECK(!rows[1].library && rows[2].library);
  CHECK(Names(FirstRows::Read(rows.Save(), {a})) == Names(rows));
  // One that is new goes after those of its kind; one that is no longer there leaves nothing.
  CHECK(Names(FirstRows::Read(rows.Save(), {a, b})) == "films " + a + " continue " + b);
  CHECK(Names(FirstRows::Read("v1:lfilms,k" + a + ",lepisodes", {a, b})) == "films " + a + " " + b + " episodes");
  CHECK(Names(FirstRows::Read(rows.Save(), {})) == "films continue");
  CHECK(Names(FirstRows::Read(rows.Save(), {c})) == "films continue " + c);
  // All were taken out: that is a choice too, not the lack of one.
  CHECK(FirstRows::Read("v1:", {}).Count() == 0);
  CHECK(Names(FirstRows::Read("v1:", {a})) == a);
  // What was written by hand, or by another version
  CHECK(Names(FirstRows::Read("v2:lfilms", {})) == "continue films episodes shortcuts");
  CHECK(Names(FirstRows::Read("v1:lfilms,lfilms,,x,l,lwhat,kzz,q1,lgenre:,lgenre:Science%20fiction", {})) ==
        "films genre:Science%20fiction");
  CHECK(Names(FirstRows::Read("v1:lgenre:Sci fi,lgenre:" + std::string(300, 'a') + ",lshort", {})) == "short");
  CHECK(Names(FirstRows::Read("v1:" + std::string(9000, 'l'), {})) == "continue films episodes shortcuts");

  rows = FirstRows::Read("v1:lfilms,lepisodes,lshort", {});
  CHECK(rows.Swap(0, 1) && Names(rows) == "episodes films short");
  CHECK(!rows.Swap(0, 3) && !rows.Swap(1, 1));
  CHECK(!rows.Add({"films", true}) && !rows.Add({"nothing", true}));
  CHECK(rows.AddFirst({"continue", true}) && Names(rows) == "continue episodes films short");
  CHECK(!rows.Add({"genre:Drama,War", true}));
  CHECK(rows.Add({"genre:Drama", true}) && rows.Find("genre:Drama") == 4);
  CHECK(rows.Remove(1) && Names(rows) == "continue films short genre:Drama" && !rows.Remove(4));
  rows = {};
  for (size_t i = 0; i < FirstRows::MAX; ++i)
    CHECK(rows.Add({"genre:" + std::to_string(i), true}));
  CHECK(!rows.Add({"films", true}) && FirstRows::Read(rows.Save(), {a}).Count() == FirstRows::MAX);
  for (const auto& row : LIBRARY_ROWS)
    CHECK(FindLibraryRow(row.id) == &row);
  CHECK(!FindLibraryRow("genre:Drama"));
}

void Names()
{
  part = 2;
  CHECK(Fold(L"Amélie: L’Été") == L"amelie l ete");
  CHECK(Fold(L"  ¡Átame!  ") == L"atame");
  CHECK(Fold(L"Señor ÑANDÚ") == L"senor nandu");
  CHECK(Fold(L"Straße Ørsted Łódź Þór") == L"strase orsted lodz tor");
  CHECK(Fold(L"ΟΔΥΣΣΕΙΑ") == Fold(L"Οδύσσεια") && Fold(L"ΟΔΟΣ") == Fold(L"οδός"));
  CHECK(Fold(L"ЁЛКИ") == Fold(L"елки") && Fold(L"Йод") == Fold(L"йод"));
  CHECK(Fold(L"İSTANBUL ışık") == L"istanbul isik");
  CHECK(Fold(L"الأَفْلام") == Fold(L"الافلام"));
  CHECK(Fold(L"שָׁלוֹם") == Fold(L"שלום"));
  CHECK(Fold(L"千と千尋の神隠し") == L"千と千尋の神隠し");
  CHECK(Fold(L"ＡＢＣ １２") == L"abc 12");
  CHECK(Fold(L"e\x0301t\x0308") == L"et");
  CHECK(Fold(L"WALL·E 2") == L"wall e 2" && Fold(L"...").empty() && Fold(L"").empty());
  CHECK(Fold(std::string("Vietnam: Đất nước")) == "vietnam dat nuoc");

  part = 3;
  const auto match = [](const wchar_t* name, const wchar_t* words) { return Matches(Fold(name), Fold(words)); };
  CHECK(match(L"Ember", L"EMBER") == Match::WHOLE);
  CHECK(match(L"Ember Rising", L"ember r") == Match::START);
  CHECK(match(L"The Ember", L"emb") == Match::WORD);
  CHECK(match(L"The last ember", L"ember last") == Match::WORDS);
  CHECK(match(L"September", L"ember") == Match::NONE);
  CHECK(match(L"The last ember", L"ember first") == Match::NONE);
  CHECK(match(L"La última ola", L"ultima") == Match::WORD);
  CHECK(match(L"千と千尋の神隠し", L"神隠し") == Match::WORD);
  CHECK(match(L"Ember", L"") == Match::NONE && match(L"", L"ember") == Match::NONE);
  CHECK(Match::WHOLE < Match::START && Match::START < Match::WORD && Match::WORD < Match::WORDS);
}
} // namespace

int main()
{
  Next();
  Rows();
  Names();
  Pictures();
  std::printf("Home first page failures: next %d/%d rows %d/%d names %d/%d matches %d/%d pictures %d/%d\n", failed[0], checked[0],
              failed[1], checked[1], failed[2], checked[2], failed[3], checked[3], failed[4],
              checked[4]);
  return failed[0] || failed[1] || failed[2] || failed[3] || failed[4];
}
