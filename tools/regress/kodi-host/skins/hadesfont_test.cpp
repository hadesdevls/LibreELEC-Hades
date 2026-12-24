// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The letters of the windows of Hades in a skin that has them, in one that doesn't, and in one without any font:
// GetFont() and LoadHadesFont() of GUIFontManager.cpp (hadesfont_gen.py).

#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <strings.h>
#include <vector>

constexpr int FONT_STYLE_NORMAL = 0;
constexpr int FONT_STYLE_BOLD = 1;

struct StringUtils
{
  static bool EqualsNoCase(const std::string& a, const std::string& b)
  {
    return strcasecmp(a.c_str(), b.c_str()) == 0;
  }
};
struct RESOLUTION_INFO
{
  std::string name;
};
struct CFileUtils
{
  static inline bool there = false; //!< the letter of Hades, which is in the image with its skin
  static bool Exists(const std::string&) { return there; }
};
namespace ADDON
{
struct CSkinInfo
{
  static void TranslateResolution(const std::string& name, RESOLUTION_INFO& resolution) { resolution.name = name; }
};
} // namespace ADDON

struct CGUIFont
{
  std::string name;
  const std::string& GetFontName() const { return name; }
};
struct OrigFontInfo
{
  int size;
  float aspect;
  std::string fileName;
  RESOLUTION_INFO sourceRes;
  bool preserveAspect;
  int weight;
  int style{0};
  float lineSpacing{1.0f};
};

class GUIFontManager
{
public:
  CGUIFont* GetFont(const std::string& strFontName, bool fallback = true);
  CGUIFont* LoadHadesFont(const std::string& fontName);
  CGUIFont* LoadTTF(const std::string& name, const std::string& file, int, int, int size, int style, bool, float lineSpacing,
                    float aspect, const RESOLUTION_INFO* source, bool preserveAspect, int weight)
  {
    ++loaded;
    m_vecFonts.push_back(std::make_unique<CGUIFont>(name));
    m_vecFontInfo.push_back({size, aspect, file, *source, preserveAspect, weight, style, lineSpacing});
    return m_vecFonts.back().get();
  }
  void Add(const std::string& name, const std::string& file, int size)
  {
    m_vecFonts.push_back(std::make_unique<CGUIFont>(name));
    m_vecFontInfo.push_back({size, 0.9f, file, {"720p"}, true, 300});
  }
  std::vector<std::unique_ptr<CGUIFont>> m_vecFonts;
  std::vector<OrigFontInfo> m_vecFontInfo;
  int loaded{0};
};

namespace
{
int failures = 0;
int checks = 0;

void Check(bool good, const std::string& what)
{
  ++checks;
  failures += !good;
  std::cout << (good ? "ok: " : "FAIL: ") << what << '\n';
}
} // namespace

#include "hadesfont.inc"

int main()
{
  {
    GUIFontManager fonts;
    fonts.Add("font10", "Other.ttf", 40);
    fonts.Add("font13", "Letter.ttf", 52);
    Check(fonts.GetFont("font10")->name == "font10" && !fonts.loaded, "a font of the skin is found");
    Check(fonts.GetFont("fontX")->name == "font13" && !fonts.loaded, "one that it lacks is its font13, as always");
    Check(!fonts.GetFont("HadesPanel", false) && !fonts.loaded, "asked whether it has it, it doesn't");
    Check(!fonts.GetFont(""), "no name, no font");
    const auto* panel = fonts.GetFont("HadesPanel");
    const auto& info = fonts.m_vecFontInfo.back();
    Check(panel && panel->name == "HadesPanel" && fonts.loaded == 1 && info.size == 23 && info.style == FONT_STYLE_NORMAL,
          "a font of the windows of Hades is made at its size");
    Check(info.fileName == "Letter.ttf" && info.preserveAspect && info.weight == 300 && info.aspect == 0.9f,
          "of the letter of font13");
    Check(info.sourceRes.name == "1080i", "for windows drawn for 1080, whatever the skin is drawn for");
    Check(fonts.GetFont("hadespanel") == panel && fonts.loaded == 1, "once");
    fonts.GetFont("HadesHeading");
    Check(fonts.loaded == 2 && fonts.m_vecFontInfo.back().size == 33 &&
              fonts.m_vecFontInfo.back().style == FONT_STYLE_BOLD,
          "each one with its own size and weight");
  }
  {
    GUIFontManager fonts;
    fonts.Add("font13", "Letter.ttf", 30);
    fonts.Add("HadesPanel", "Jost.ttf", 24);
    Check(fonts.GetFont("HadesPanel")->name == "HadesPanel" && !fonts.loaded, "a skin that has them shows its own");
  }
  {
    GUIFontManager fonts;
    fonts.Add("font10", "Other.ttf", 40);
    Check(!fonts.GetFont("HadesPanel") && !fonts.loaded, "a skin without font13 has nothing to make them of");
  }
  // the fonts of a window that is drawn around its numbers are of the letter of Hades, in every skin
  for (const bool there : {false, true})
  {
    CFileUtils::there = there;
    GUIFontManager fonts;
    fonts.Add("font13", "Letter.ttf", 52);
    int heavy = 0;
    int right = 0;
    int close = 0;
    int spaced = 0;
    for (const HadesFont& font : HADES_FONTS)
    {
      fonts.GetFont(std::string(font.name));
      const auto& made = fonts.m_vecFontInfo.back();
      const bool own = there && font.weight;
      heavy += font.weight != 0;
      close += font.lineSpacing < 1.0f;
      spaced += made.lineSpacing == font.lineSpacing;
      right += made.size == font.size && made.style == font.style && made.sourceRes.name == "1080i" &&
               made.fileName == (own ? HADES_LETTER : "Letter.ttf") && made.weight == (own ? font.weight : 300) &&
               made.aspect == (own ? 1.0f : 0.9f) && made.preserveAspect == !own;
    }
    Check(heavy > 0 && heavy < static_cast<int>(HADES_FONTS.size()) && right == static_cast<int>(HADES_FONTS.size()),
          there ? "those that say how heavy they are, and only those, are of the letter of Hades"
                : "and where its file is not there, every one is of the letter of the skin");
    Check(close > 0 && close < static_cast<int>(HADES_FONTS.size()) && spaced == static_cast<int>(HADES_FONTS.size()),
          "with its lines as far apart as it says");
  }
  if (failures)
    std::cout << "NOT ALL PASSED: " << failures << " of " << checks << " failed\n";
  else
    std::cout << "ALL PASSED: " << checks << " of " << checks << '\n';
  return failures ? 1 : 0;
}
