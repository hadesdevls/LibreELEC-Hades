// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The look of Hades (guilib/HadesPalette.h, guilib/HadesStyle.h): as it comes not one colour changes; with any accent,
// at any strength and in every theme, what is read has the contrast that it needs over what it is on; the code that
// people share says the same look on the other side, and nothing else is taken for one; and the pictures that are
// drawn in place of those that the skin names. usage: look_test <cases.tsv> [colors folder of the skin],
// or, to write them: look_test --cases, look_test --theme <Eclipse|Aurora>
#include "guilib/HadesStyle.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <tuple>
#include <vector>

using namespace HADES_PALETTE;
using namespace HADES_STYLE;

namespace
{
int failed = 0;
int checks = 0;

#define CHECK(what, ...) \
  do \
  { \
    ++checks; \
    if (!(what)) \
    { \
      if (++failed <= 40) \
      { \
        std::printf("FAIL: %s:%d %s: ", __FILE_NAME__, __LINE__, #what); \
        std::printf(__VA_ARGS__); \
        std::printf("\n"); \
      } \
    } \
  } while (0)

uint32_t Named(const char* name, const Look& look, bool own)
{
  for (const Tone& tone : TONES)
    if (tone.name == name)
      return ColorOf(tone, look, own);
  std::printf("no colour %s\n", name);
  std::exit(2);
}

//! One colour over another, as the screen blends them
uint32_t Blend(uint32_t top, uint32_t below)
{
  const double a = (top >> 24) / 255.0;
  uint32_t out = 0xFF;
  for (const int shift : {16, 8, 0})
    out = out << 8 |
          static_cast<uint32_t>(std::lround((top >> shift & 0xFF) * a + (below >> shift & 0xFF) * (1 - a)));
  return out;
}

struct Worst
{
  double contrast{99};
  std::string where;
};

void Readable()
{
  constexpr double TEXT_NEEDS = 4.5; // WCAG 2 AA
  std::map<std::string, Worst> worst;
  const auto pair = [&worst](const std::string& name, uint32_t text, uint32_t on, const std::string& where)
  {
    const double contrast = Contrast(text, on);
    Worst& so = worst[name];
    if (contrast < so.contrast)
      so = {contrast, where};
  };
  for (const Theme& theme : THEMES)
    for (int hue = 0; hue < 360; ++hue)
      for (int vivid = 0; vivid <= 100; vivid += 5)
      {
        const Look look = LookOf(theme, Accent{static_cast<double>(hue), vivid / 100.0});
        const uint32_t ground = Named("primary_background", look, true);
        const uint32_t card = Named("dialog_tint", look, true);
        const uint32_t header = Named("dialog_header_tint", look, true);
        const uint32_t rest = Blend(Named("rest", look, true), card);
        const uint32_t strong = Blend(Named("rest_strong", look, true), card);
        const uint32_t focus = Named("focus", look, true);
        const std::string where = std::string(theme.name) + " " + std::to_string(hue) + " " + std::to_string(vivid);
        for (const char* text : {"silver", "grey", "warm"})
        {
          const uint32_t color = Named(text, look, true);
          pair(std::string(text) + " on the ground", color, ground, where);
          pair(std::string(text) + " on a card", color, card, where);
          pair(std::string(text) + " on a header", color, header, where);
          pair(std::string(text) + " on what rests", color, rest, where);
        }
        const Lights drawn = LightsOf(look);
        for (const uint32_t light : {drawn.light, drawn.second})
          for (const char* text : {"silver", "grey", "warm"})
          {
            const uint32_t color = Named(text, look, true);
            pair(std::string(text) + " on a light of the background", color, light, where);
            pair(std::string(text) + " on a card over a light", color, Blend(Named("rest", look, true), light), where);
          }
        pair("white on what rests, strong", 0xFFF7F6F2, strong, where);
        pair("warm on what rests, strong", Named("warm", look, true), strong, where);
        pair("silver on what rests, strong", Named("silver", look, true), strong, where);
        pair("the words on the focus", Named("on_focus", look, true), focus, where);
        pair("the second line on the focus", Named("on_focus_soft", look, true), focus, where);
        // the focus is seen for what it is beside what rests
        CHECK(Contrast(focus, rest) >= 4.5, "%s: the focus beside what rests, %.2f", where.c_str(),
              Contrast(focus, rest));
        CHECK(Named("primary_background", look, true) >> 24 == 0xFF, "%s", where.c_str());
        if (theme.black)
          CHECK(ground == 0xFF000000, "%s: black is black", where.c_str());
      }
  for (const auto& [name, so] : worst)
  {
    std::printf("  %-40s %5.2f  (%s)\n", name.c_str(), so.contrast, so.where.c_str());
    CHECK(so.contrast >= TEXT_NEEDS, "%s: %.2f at %s", name.c_str(), so.contrast, so.where.c_str());
  }
}

void AsItComes()
{
  const Look look = LookOf(THEMES[0], std::nullopt);
  for (const Tone& tone : TONES)
    CHECK(ColorOf(tone, look, false) == tone.argb, "%s %08X became %08X", std::string(tone.name).c_str(), tone.argb,
          ColorOf(tone, look, false));
  // white is not of the look by its value: what has the focus and what does not are both white
  for (const uint32_t value : {0xFFF7F6F2u, 0xFFFFFFFFu, 0x40FFFFFFu, 0xFF000000u, 0xFFF2A23Cu, 0xFFCE4421u})
    CHECK(!HADES_PALETTE::ByValue(value), "%08X stays", value);
  const Tone* silver = HADES_PALETTE::ByValue(0x80C6C9D0);
  CHECK(silver && silver->name == "silver", "silver at half its strength");
  std::set<uint32_t> values;
  for (const Tone& tone : TONES)
    if (tone.name.empty())
    {
      CHECK(tone.argb >> 24 == 0xFF, "%08X", tone.argb);
      CHECK(values.insert(tone.argb).second, "%08X is there twice", tone.argb);
    }
  // each accent of the row is one that can be told from the one beside it, and all of them are shown as they are
  for (size_t i = 1; i < CHOSEN.size(); ++i)
  {
    const Lch color = LchOf(Named("warm", LookOf(THEMES[0], CHOSEN[i]), true));
    const double off = std::abs(std::remainder(color.h - CHOSEN[i].hue, 360));
    CHECK(off < 4, "tone %zu has the hue %.0f and not %.0f", i, color.h, CHOSEN[i].hue);
    CHECK(color.c > 0.075, "tone %zu is grey: %.3f", i, color.c);
  }
  CHECK(Named("warm", LookOf(THEMES[0], CHOSEN[0]), true) == 0xFFF7F6F2, "with no colour what is on is white");
}

void Codes()
{
  std::mt19937 random(7);
  const auto any = [&random](unsigned int most) { return std::uniform_int_distribution<unsigned int>(0, most)(random); };
  std::set<std::string> codes;
  std::vector<Style> styles{Style{}};
  for (int i = 0; i < 4000; ++i)
  {
    Style style;
    style.theme = any(THEMES.size() - 1);
    style.own = any(1);
    if (style.own)
    {
      style.hue = any(359);
      style.vivid = any(100);
    }
    style.film = any(1);
    style.ground = static_cast<HADES_STYLE::Ground>(any(GROUNDS - 1));
    style.shape = static_cast<Shape>(any(2));
    style.cards = any(1);
    style.text = any(1);
    style.motion = static_cast<Motion>(any(2));
    CHECK(Valid(style), "a style of the test");
    styles.push_back(style);
  }
  for (const Style& style : styles)
  {
    const std::string code = Code(style);
    CHECK(code.size() == 11 && code[3] == '-' && code[7] == '-', "%s", code.c_str());
    const auto back = FromCode(code);
    CHECK(back && *back == style, "%s says another look", code.c_str());
    std::string typed;
    for (const char letter : code)
      typed += letter == '-' ? ' ' : letter == '0' ? 'o' : letter == '1' ? 'l' : static_cast<char>(std::tolower(letter));
    const auto read = FromCode(typed);
    CHECK(read && *read == style, "as it is typed: %s", typed.c_str());
  }
  // one letter that is wrong, and two that are swapped
  for (size_t n = 0; n < 60; ++n)
  {
    const std::string code = Code(styles[n]);
    for (size_t at = 0; at < code.size(); ++at)
    {
      if (code[at] == '-')
        continue;
      for (const char letter : LETTERS)
        if (std::string wrong = code; letter != code[at])
        {
          wrong[at] = letter;
          CHECK(!FromCode(wrong), "%s was taken for %s", wrong.c_str(), code.c_str());
        }
      for (size_t other = at + 1; other < code.size(); ++other)
        if (std::string wrong = code; code[other] != '-' && code[other] != code[at])
        {
          std::swap(wrong[at], wrong[other]);
          CHECK(!FromCode(wrong), "%s was taken for %s", wrong.c_str(), code.c_str());
        }
    }
  }
  // what is not a code: it comes from outside
  for (const char* text : {"", "-", "7K2", "AAA-AAA-AAA", "000-000-000", "ZZZ-ZZZ-ZZZ", "7K2-QF9-M4X-1", "UUU-UUU-UUU",
                           "<script>", "../../../etc", "7K2QF9M4\n", "\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1"})
    CHECK(!FromCode(text), "'%s' was taken for a look", text);
  CHECK(!FromCode(std::string(4000, '-')), "a long nothing");
  int taken = 0;
  for (int i = 0; i < 400000; ++i)
  {
    std::string text;
    for (int k = 0; k < 9; ++k)
      text += LETTERS[any(31)];
    if (const auto style = FromCode(text))
    {
      ++taken;
      CHECK(Valid(*style), "%s is a look that there is not", text.c_str());
    }
  }
  // (one in 1024 passes the check, and few of those are of this kind and valid)
  CHECK(taken < 60, "%d of 400000 taken at random", taken);
}

void Pieces()
{
  const auto of = [](const char* file, float side, Shape shape, bool tinted)
  { return PieceOf(file, side, shape, tinted, false); };
  for (const char* file : {"r22", "sheet", "ring", "switch-on", "mask-64", "meridian", "eclipse", "shadow", "r5", "rxx"})
    CHECK(of(file, 100, Shape::ROUNDED, false) == Piece{}, "%s changes in the look as it comes", file);
  CHECK(PieceOf("meridian", 0, Shape::ROUNDED, false, true).ground, "the background is drawn");
  CHECK(!of("meridian", 0, Shape::STRAIGHT, true).ground, "the landscape stays");
  // Every theme comes with the landscape, and the one for an OLED with that whose dark parts are black
  for (size_t theme = 0; theme < HADES_PALETTE::THEMES.size(); ++theme)
  {
    const Style style{.theme = static_cast<uint8_t>(theme)};
    const char* name = HADES_PALETTE::THEMES[theme].name.data();
    CHECK(Drawn(style) == Ground::LANDSCAPE, "%s does not come with the landscape", name);
    const Piece piece = PieceOf("meridian", 0, Shape::ROUNDED, false, false, Unlit(style));
    CHECK(!piece.ground && piece.file == (HADES_PALETTE::THEMES[theme].black ? "meridian-black" : ""),
          "%s: its landscape is %s", name, piece.file.c_str());
    Style own = style;
    own.ground = Ground::LANDSCAPE;
    CHECK(Kept(own) == style, "%s: the landscape is told twice", name);
    own.ground = Ground::CROWN;
    CHECK(Kept(own) == own, "%s: a background of the user is changed", name);
    CHECK(Drawn(own) == Ground::CROWN, "%s: a background of the user stays", name);
    CHECK(PieceOf("meridian", 0, Shape::ROUNDED, false, true, Unlit(style)).file.empty(), "%s: and is drawn", name);
  }
  for (const int corner : CORNERS)
    for (int side = 0; side <= 400; ++side)
    {
      if (corner < 10)
        continue;
      const std::string file = "r" + std::to_string(corner);
      const Piece round = of(file.c_str(), static_cast<float>(side), Shape::ROUND, false);
      const Piece straight = of(file.c_str(), static_cast<float>(side), Shape::STRAIGHT, false);
      CHECK(straight.file == "r05" && straight.border == 5, "%s straight", file.c_str());
      if (round == Piece{})
        continue;
      const int wanted = std::atoi(round.file.c_str() + 1);
      CHECK(wanted > corner && wanted * 2 <= side && round.border == wanted, "%s of %d became %s", file.c_str(), side,
            round.file.c_str());
      CHECK(std::ranges::find(CORNERS, wanted) != CORNERS.end(), "there is no %s", round.file.c_str());
    }
  CHECK(of("r22", 300, Shape::ROUND, false).file == "r32", "r22 round is %s",
        of("r22", 300, Shape::ROUND, false).file.c_str());
  CHECK(of("r22", 0, Shape::ROUND, false) == Piece{}, "of a size that is not known");
  CHECK((of("sheet", 0, Shape::ROUNDED, true) == Piece{.file = "sheet-white", .sheet = true}), "a tinted panel");
  CHECK((of("switch-on", 0, Shape::STRAIGHT, true) == Piece{.file = "switch-on-white", .warm = true}), "a switch");
  CHECK(of("sheet", 0, Shape::ROUND, true).file == "sheet-round-white", "a round tinted panel");
  CHECK(of("mask-continue", 0, Shape::ROUND, false) == Piece{}, "the line of what is in progress");
}

//! (3.1) What is seen larger than it is has another picture. \param folder media/hades of the skin
void Large(const std::filesystem::path& folder)
{
  // the pixels of a picture, from its first bytes
  const auto shorter = [](const std::filesystem::path& path)
  {
    std::ifstream file(path, std::ios::binary);
    std::array<unsigned char, 24> head{};
    file.read(reinterpret_cast<char*>(head.data()), head.size());
    const auto side = [&](size_t at)
    { return file ? head[at] << 24 | head[at + 1] << 16 | head[at + 2] << 8 | head[at + 3] : 0; };
    return std::min(side(16), side(20));
  };
  std::set<std::string> listed;
  const auto one = [&](std::string_view name, float usual, float large, std::initializer_list<const char*> kinds)
  {
    CHECK(!SeenLarge(name, 0) && !SeenLarge(name, usual), "%s takes the large one where its own is enough", name.data());
    CHECK(SeenLarge(name, 1.25f * usual) && SeenLarge(name, 4 * usual), "%s is stretched", name.data());
    for (const char* kind : kinds)
    {
      const std::string file = std::string(name) + kind + ".png";
      listed.insert(file);
      const int is = shorter(folder / "large" / file);
      CHECK(is >= large, "large/%s has %d pixels", file.c_str(), is);
      if (!name.starts_with("Default"))
      {
        // (that of the episodes that are not to be seen is where Kodi looks for it, a folder above)
        const int own = shorter((name.starts_with("Overlay") ? folder.parent_path() : folder) / file);
        CHECK(own == usual, "%s has %d pixels", file.c_str(), own);
      }
    }
  };
  CHECK(std::ranges::is_sorted(LARGE_ICONS) && std::ranges::is_sorted(LARGE_DEFAULTS), "their names are not in order");
  for (const auto name : LARGE_ICONS)
    one(name, ICON_SIDE, 320, {""});
  for (const auto name : LARGE_DEFAULTS)
    one(name, DEFAULT_SIDE, 960, {""});
  for (const auto& [name, side] : LARGE_SHAPES)
    if (name.starts_with("mask-") && name != "mask-map")
      one(name, side, 2 * side, {"", "-round", "-straight"});
    else
      one(name, side, 1.5f * side, {""});
  for (const char* file : {"meridian", "r22", "vinyl", "DefaultIconInfo", ""})
    CHECK(!SeenLarge(file, 4000), "%s has no large one", file);
  size_t there = 0;
  for (const auto& file : std::filesystem::directory_iterator(folder / "large"))
  {
    ++there;
    CHECK(listed.contains(file.path().filename().string()), "large/%s is of nobody", file.path().filename().c_str());
  }
  CHECK(there == listed.size(), "%zu large pictures of %zu", there, listed.size());
  // (every icon: one that is added has its large one too)
  for (const auto& file : std::filesystem::directory_iterator(folder))
    if (file.path().extension() == ".png" && shorter(file.path()) == ICON_SIDE &&
        !file.path().stem().string().starts_with("look-")) // (those are drawn for one place)
      CHECK(SeenLarge(file.path().stem().string(), 200), "%s has no large one", file.path().filename().c_str());
}

//! The same numbers as the page of the phones (page/palette.js)
void Cases(const char* path)
{
  std::ifstream file(path);
  std::string line;
  int count = 0;
  while (std::getline(file, line))
  {
    std::istringstream in(line);
    std::string kind;
    in >> kind;
    if (kind.empty() || kind[0] == '#')
      continue;
    ++count;
    if (kind == "color")
    {
      int theme = 0;
      int own = 0;
      double hue = 0;
      double vivid = 0;
      std::string name;
      std::string expected;
      in >> theme >> own >> hue >> vivid >> name >> expected;
      const Look look = LookOf(THEMES[theme], own ? std::optional(Accent{hue, vivid / 100}) : std::nullopt);
      const uint32_t color = Named(name.c_str(), look, own);
      char text[16];
      std::snprintf(text, sizeof(text), "%08X", color);
      CHECK(expected == text, "%s: %s", line.c_str(), text);
    }
    else if (kind == "code")
    {
      std::string code;
      int v[10]{};
      in >> code;
      for (int& value : v)
        in >> value;
      const Style style{static_cast<uint8_t>(v[0]), v[1] != 0, static_cast<uint16_t>(v[2]), static_cast<uint8_t>(v[3]),
                        v[4] != 0, static_cast<HADES_STYLE::Ground>(v[5]), static_cast<Shape>(v[6]), v[7] != 0,
                        v[8] != 0, static_cast<Motion>(v[9])};
      CHECK(Code(style) == code, "%s: %s", line.c_str(), Code(style).c_str());
    }
  }
  CHECK(count >= 60, "%d cases", count);
}

//! The files of the themes say what the arithmetic says, but for what the four that people know chose by eye
void Themes(const std::string& folder)
{
  for (const Theme& theme : THEMES)
  {
    if (theme.name != "Eclipse" && theme.name != "Aurora")
      continue;
    std::ifstream file(folder + "/" + std::string(theme.name) + ".xml");
    std::stringstream all;
    all << file.rdbuf();
    const std::string text = all.str();
    const Look look = LookOf(theme, std::nullopt);
    for (const Tone& tone : TONES)
    {
      if (tone.name.empty())
        continue;
      const std::string name = "name=\"" + std::string(tone.name) + "\">";
      const size_t at = text.find(name);
      const uint32_t color = at != std::string::npos ? std::stoul(text.substr(at + name.size(), 8), nullptr, 16) : tone.argb;
      CHECK(color == ColorOf(tone, look, false), "%s: %s is %08X and not %08X", std::string(theme.name).c_str(),
            std::string(tone.name).c_str(), color, ColorOf(tone, look, false));
    }
  }
}

//! What the page of the phone has to say too, with its own arithmetic (hades-web/page/palette.js)
void WriteCases()
{
  std::puts("# color <theme> <own accent> <hue> <vivid %> <name> <the colour>; code <the code> <the ten fields of a Style>");
  std::puts("# written by look_test --cases; read by look_test and by the test of palette.js of the web page");
  constexpr std::string_view NAMES[] = {"primary_background", "dialog_tint", "silver", "grey", "focus", "on_focus",
                                        "on_focus_soft", "warm", "rest"};
  for (size_t theme = 0; theme < THEMES.size(); ++theme)
    for (const auto [own, hue, vivid] : {std::tuple{0, 0, 0}, {1, 25, 62}, {1, 110, 100}, {1, 264, 80}, {1, 359, 7}})
      for (const std::string_view name : NAMES)
      {
        const Look look = LookOf(THEMES[theme], own ? std::optional(Accent{double(hue), vivid / 100.0}) : std::nullopt);
        std::printf("color\t%zu\t%d\t%d\t%d\t%s\t%08X\n", theme, own, hue, vivid, std::string(name).c_str(),
                    Named(std::string(name).c_str(), look, own));
      }
  std::mt19937 random(31);
  for (int i = 0; i < 40; ++i)
  {
    Style style;
    if (i)
    {
      style = {uint8_t(random() % THEMES.size()), random() % 2 != 0,  uint16_t(random() % 360), uint8_t(random() % 101),
               random() % 2 != 0, static_cast<HADES_STYLE::Ground>(random() % GROUNDS), static_cast<Shape>(random() % 3),
               random() % 2 != 0, random() % 2 != 0, static_cast<Motion>(random() % 3)};
      if (!style.own)
        style.hue = style.vivid = 0;
    }
    std::printf("code\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", Code(style).c_str(), style.theme,
                style.own, style.hue, style.vivid, style.film, int(style.ground), int(style.shape), style.cards,
                style.text, int(style.motion));
  }
}

void WriteTheme(const std::string& wanted)
{
  for (const Theme& theme : THEMES)
    if (theme.name == wanted)
    {
      const Look look = LookOf(theme, std::nullopt);
      std::puts("<?xml version='1.0' encoding='utf-8'?>\n<colors>");
      for (const Tone& tone : TONES)
        if (!tone.name.empty() && ColorOf(tone, look, false) != tone.argb)
          std::printf("\t<color name=\"%s\">%08X</color>\n", std::string(tone.name).c_str(), ColorOf(tone, look, false));
      std::puts("</colors>");
    }
}

//! The hue by its slider, that has a hundred places for the 360
void Slider()
{
  for (int hue = 0; hue < 360; ++hue)
  {
    const int at = HADES_STYLE::PercentOf(hue);
    CHECK(HADES_STYLE::HueAt(hue, at) == hue, "%d stays where it is", hue);
    const int more = HADES_STYLE::HueAt(hue, at + 1) - hue;
    const int less = hue - HADES_STYLE::HueAt(hue, at - 1);
    CHECK((more == 3 || more == 4 || hue + more == 359) && (less == 3 || less == 4 || hue == less),
          "a step from %d: %d and %d", hue, more, less);
  }
  CHECK(HADES_STYLE::HueAt(200, 0) <= 2 && HADES_STYLE::HueAt(200, 100) >= 357, "with the pointer, to its ends");
}

void Film()
{
  const auto picture = [](std::vector<std::pair<uint32_t, int>> parts)
  {
    std::vector<uint8_t> bgra;
    for (const auto& [color, count] : parts)
      for (int i = 0; i < count; ++i)
        for (const int shift : {0, 8, 16, 24})
          bgra.push_back(color >> shift & 0xFF);
    return bgra;
  };
  CHECK(!Of(picture({{0xFF808080, 500}, {0xFF101010, 500}})), "a film in black and white has no colour");
  CHECK(!Of(picture({})), "nothing");
  CHECK(!Of(picture({{0xFF404448, 900}, {0xFFE02020, 3}})), "a red speck");
  const auto sail = Of(picture({{0xFF50585C, 800}, {0xFFC02828, 200}}));
  CHECK(sail && std::abs(std::remainder(sail->hue - LchOf(0xC02828).h, 360)) < 8, "a red sail on a grey sea");
  const auto teal = Of(picture({{0xFF0E4650, 700}, {0xFFE08A30, 250}}));
  CHECK(teal && teal->vivid >= 0.40 && teal->vivid <= 0.72, "a poster in teal and orange");
  const Accent from{350, 0.6};
  const Accent to{20, 0.6};
  CHECK(Between(from, to, 0.5).hue < 10 || Between(from, to, 0.5).hue > 350, "by the short way");
  CHECK(std::abs(Between(from, to, 1).hue - 20) < 0.01 && std::abs(Between(from, to, 0).hue - 350) < 0.01, "its ends");
}
} // namespace

int main(int argc, char** argv)
{
  const std::string first = argc > 1 ? argv[1] : "";
  if (first == "--cases")
    return WriteCases(), 0;
  if (first == "--tones")
  { // those of the twelve that are offered: "<hue> <vivid>:<what is lit>" (tones_check.py)
    for (const Accent& accent : CHOSEN)
      std::printf("%d %d:%08X\n", int(accent.hue), int(std::lround(accent.vivid * 100)),
                  Named("warm", LookOf(THEMES[0], accent), true));
    return 0;
  }
  if (first == "--theme" && argc > 2)
    return WriteTheme(argv[2]), 0;
  AsItComes();
  Readable();
  Codes();
  Pieces();
  Slider();
  Film();
  if (argc > 1)
    Cases(argv[1]);
  if (argc > 2)
  {
    Themes(argv[2]);
    Large(std::filesystem::path(argv[2]).parent_path() / "media/hades");
  }
  std::printf("%d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
