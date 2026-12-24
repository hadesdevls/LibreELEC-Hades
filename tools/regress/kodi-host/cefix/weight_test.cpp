// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test of the weight that a skin asks a variable font for (<weight> of its Font.xml): the code of Kodi's
// GUIFontTTF.cpp with FreeType and HarfBuzz, on Jost, the font of the Hades skin, and on one without weights.
// weight_test <Jost-VariableFont_wght.ttf> <NotoSans-Regular.ttf>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <ft2build.h>
#include <hb-ft.h>
#include <hb.h>

#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_OUTLINE_H
#include FT_STROKER_H

namespace
{
std::vector<uint8_t> Read(const std::string& name)
{
  std::ifstream f(name, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
} // namespace
enum
{
  LOGERROR
};
struct CLog
{
  template<class... T>
  static void LogF(T...)
  {
  }
};
struct CURL // "mem:" is a file that is not on a local drive
{
  explicit CURL(const std::string& name) : m_name(name) {}
  std::string GetProtocol() const { return m_name.starts_with("mem:") ? "mem" : ""; }
  std::string GetFileName() const { return m_name.starts_with("mem:") ? m_name.substr(4) : m_name; }
  std::string m_name;
};
struct CSpecialProtocol
{
  static std::string TranslatePath(const std::string& name) { return name; }
};
namespace XFILE
{
struct CFile
{
  int LoadFile(const CURL& url, std::vector<uint8_t>& out)
  {
    out = Read(url.GetFileName());
    return static_cast<int>(out.size());
  }
};
} // namespace XFILE
struct MathUtils
{
  static int round_int(double x) { return static_cast<int>(std::floor(x + 0.5)); }
};
struct StringUtils
{
  template<class... T>
  static std::string Format(std::format_string<T...> f, T&&... args)
  {
    return std::format(f, std::forward<T>(args)...);
  }
};
struct GUIFontManager
{
  static std::string GetFontIdent(const std::string&, float, float, bool, int);
};
#include "weight_pieces.h"

namespace
{
int failures = 0, checks = 0;
void Check(const char* what, bool ok)
{
  ++checks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  failures += !ok;
}

//! the area between the points of a letter, what grows with its weight
long Area(const FT_Outline& outline)
{
  long area = 0;
  int first = 0;
  for (int c = 0; c < outline.n_contours; ++c)
  {
    const int last = outline.contours[c];
    for (int i = first; i <= last; ++i)
    {
      const FT_Vector& a = outline.points[i];
      const FT_Vector& b = outline.points[i == last ? first : i + 1];
      area += a.x * b.y - b.x * a.y;
    }
    first = last + 1;
  }
  return std::labs(area) / 2;
}

struct Look
{
  long ink{0}, width{0}, shaped{0}, cell{0};
  bool operator==(const Look&) const = default;
};
//! how much ink and width a text has, as FreeType draws it and as HarfBuzz places it
Look Measure(CFreeTypeLibrary& library, const std::string& name, int weight)
{
  std::vector<uint8_t> memory;
  FT_Face face = library.GetFont(name, 40.0f, 1.0f, memory, weight);
  Look look;
  if (!face)
    return look;
  const std::string text = "Resume the light";
  for (const char c : text)
  {
    if (FT_Load_Char(face, static_cast<unsigned char>(c), FT_LOAD_NO_HINTING))
      return {};
    look.ink += Area(face->glyph->outline);
    look.width += face->glyph->advance.x;
  }
  hb_font_t* font = hb_ft_font_create(face, nullptr);
  hb_buffer_t* buffer = hb_buffer_create();
  const hb_feature_t plain[] = {{HB_TAG('k', 'e', 'r', 'n'), 0, 0, static_cast<unsigned int>(-1)},
                                {HB_TAG('l', 'i', 'g', 'a'), 0, 0, static_cast<unsigned int>(-1)}};
  hb_ft_font_set_load_flags(font, FT_LOAD_NO_HINTING);
  hb_buffer_add_utf8(buffer, text.c_str(), -1, 0, -1);
  hb_buffer_guess_segment_properties(buffer);
  hb_shape(font, buffer, plain, 2);
  unsigned int n = 0;
  const hb_glyph_position_t* at = hb_buffer_get_glyph_positions(buffer, &n);
  for (unsigned int i = 0; i < n; ++i)
    look.shaped += at[i].x_advance;
  hb_buffer_destroy(buffer);
  hb_font_destroy(font);
  // the height of a line, as CGUIFontTTF::Load() takes it
  look.cell = std::max<long>(face->bbox.yMax, face->ascender) - std::min<long>(face->bbox.yMin, face->descender);
  CFreeTypeLibrary::ReleaseFont(face);
  return look;
}
} // namespace

int main(int argc, char** argv)
{
  if (argc != 3)
    return 2;
  const std::string jost = argv[1], noto = argv[2];
  CFreeTypeLibrary library;
  const Look plain = Measure(library, jost, 0), light = Measure(library, jost, 300),
             regular = Measure(library, jost, 400), medium = Measure(library, jost, 500),
             semi = Measure(library, jost, 600), bold = Measure(library, jost, 700),
             black = Measure(library, jost, 900);
  std::printf("ink %ld %ld %ld %ld %ld %ld, width %ld %ld %ld %ld %ld %ld\n", light.ink, regular.ink, medium.ink,
              semi.ink, bold.ink, black.ink, light.width, regular.width, medium.width, semi.width, bold.width,
              black.width);
  Check("the font is read", plain.ink > 0 && plain.width > 0);
  Check("without a weight, the default one of the font", plain == regular);
  Check("each weight has more ink than the one before", light.ink < regular.ink && regular.ink < medium.ink &&
                                                            medium.ink < semi.ink && semi.ink < bold.ink &&
                                                            bold.ink < black.ink);
  Check("and the width that its designer gave it", regular.width < medium.width && medium.width < bold.width);
  bool placed = true;
  for (const Look& look : {light, regular, medium, semi, bold, black})
    placed &= std::labs(look.shaped - look.width) <= 16; // a quarter of a pixel in 16 letters
  Check("the letters are placed with that width", placed);
  Check("the height of a line is the same at every weight",
        light.cell == regular.cell && medium.cell == regular.cell && semi.cell == regular.cell &&
            bold.cell == regular.cell && black.cell == regular.cell);
  Check("a weight past the ends is the last one",
        Measure(library, jost, 5000) == black && Measure(library, jost, 1) == Measure(library, jost, 100));
  Check("a font from memory too", Measure(library, "mem:" + jost, 600) == semi);
  Check("one face does not change another", [&] {
    std::vector<uint8_t> a, b;
    FT_Face heavy = library.GetFont(jost, 40.0f, 1.0f, a, 900);
    FT_Face usual = library.GetFont(jost, 40.0f, 1.0f, b, 0);
    FT_Load_Char(usual, 'R', FT_LOAD_NO_HINTING);
    const long one = Area(usual->glyph->outline);
    FT_Load_Char(heavy, 'R', FT_LOAD_NO_HINTING);
    const long other = Area(heavy->glyph->outline);
    CFreeTypeLibrary::ReleaseFont(heavy);
    CFreeTypeLibrary::ReleaseFont(usual);
    return one < other;
  }());
  const Look fixed = Measure(library, noto, 0);
  Check("a font without weights stays as it is", fixed.ink > 0 && Measure(library, noto, 600) == fixed);
  Check("a missing file is still no font", Measure(library, "/nonexistent.ttf", 600) == Look{});

  using M = GUIFontManager;
  Check("a font without a weight keeps the name that it had", M::GetFontIdent("a.ttf", 30, 1, false, 0) ==
                                                                  "a.ttf_30.000000_1.000000" &&
                                                                  M::GetFontIdent("a.ttf", 30, 1, true, 0) ==
                                                                      "a.ttf_30.000000_1.000000_border");
  Check("each weight is a file of its own", M::GetFontIdent("a.ttf", 30, 1, false, 500) !=
                                                    M::GetFontIdent("a.ttf", 30, 1, false, 600) &&
                                                M::GetFontIdent("a.ttf", 30, 1, true, 500) !=
                                                    M::GetFontIdent("a.ttf", 30, 1, false, 500));
  std::printf("WEIGHT-TEST %s: %d of %d checks failed\n", failures ? "FAILED" : "PASSED", failures, checks);
  return failures != 0;
}
