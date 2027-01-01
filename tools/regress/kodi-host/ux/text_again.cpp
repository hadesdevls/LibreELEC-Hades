/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  When a text is laid out again (guilib/GUITextLayout.*, GUIFont.h, GUIListLabel.cpp): a text that is the same, in letters
 *  that are not. A letter of this font is as wide as the font says at that time, as when the resolution changes under it.
 */

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace KODI::UTILS::COLOR { using Color = uint32_t; }
using character_t = uint64_t;
using vecText = std::vector<character_t>;

struct CGUIFont
{
  float letter{10};
  uint32_t GetStyle() const { return 0; }
#include "count.inc"
};
#include "after.inc"

struct CHadesLook
{
  inline static uint32_t colors{1};
  static bool Active() { return true; }
  static uint32_t Colors() { return colors; }
};
struct Converter
{
  void utf8ToW(const std::string& text, std::wstring& wide, bool) { wide.assign(text.begin(), text.end()); }
} g_charsetConverter;

struct Line
{
  vecText m_text;
};
struct CGUITextLayout
{
  explicit CGUITextLayout(CGUIFont* font) : m_font(font) {}
  bool Update(const std::string& text, float maxWidth = 0, bool forceUpdate = false, bool forceLTRReadingOrder = false);
  bool UpdateW(const std::wstring& text, float maxWidth = 0, bool forceUpdate = false, bool forceLTRReadingOrder = false);
  void UpdateCommon(const std::wstring& text, float maxWidth, bool forceLTRReadingOrder);
  void UpdateStyled(const vecText& text, const std::vector<uint32_t>& colors, float maxWidth, bool forceLTRReadingOrder);
  bool IsStale() const;
  bool IsRecolored() const;
#include "recolored.inc"

  void ParseText(const std::wstring& text, uint32_t, uint32_t, std::vector<uint32_t>&, vecText& parsed) { parsed.assign(text.begin(), text.end()); }
  void WrapText(const vecText& text, float, bool) { m_lines = {{text}}; }
  void LineBreakText(const vecText& text, std::vector<Line>& lines) { lines = {{text}}; }
  void BidiTransform(std::vector<Line>&, bool) {}
  void CalcTextExtent() { ++laid, width = static_cast<float>(m_lines.empty() ? 0 : m_lines[0].m_text.size()) * m_font->letter; }

  CGUIFont* m_font;
  bool m_wrap{false}, m_lastUpdateW{false}, m_lastForceLTR{false}, m_tagged{false};
  uint32_t m_textColor{0}, m_colorsSeen{0};
  unsigned int m_fontsSeen{0};
  std::string m_lastUtf8Text;
  std::wstring m_lastText;
  std::vector<uint32_t> m_colors;
  std::vector<Line> m_lines;
  float width{0};
  int laid{0};
};
#include "layout.inc"

// A label of a list whose words are always the same: nobody asks for them again
struct CGUIListItem
{
};
struct Info
{
  bool constant{true};
  bool IsConstant() const { return constant; }
  std::string GetItemLabel(const CGUIListItem*) const { return "Resume"; }
  std::string GetLabel(int, bool) const { return "Resume"; }
};
struct Label
{
  CGUITextLayout layout;
  bool IsStale() const { return layout.IsStale(); }
};
struct CGUIListLabel
{
  Info m_info;
  Label m_label;
  bool m_bInvalidated{false};
  int m_parentID{0}, asked{0};
  void SetLabel(const std::string& text) { ++asked, m_label.layout.Update(text); }
  void UpdateInfo(const CGUIListItem* item);
};
#include "list.inc"

int main()
{
  int checks = 0, failures = 0;
  const auto check = [&](const char* what, bool right)
  {
    ++checks;
    if (!right)
      ++failures, std::printf("Text again: %s\n", what);
  };
  const auto made = [](CGUIFont& font, float letter) { font.letter = letter, Reload(); };

  CGUIFont font;
  CGUITextLayout text(&font);
  check("the first time", text.Update("Your rating") && text.width == 110 && !text.IsStale());
  check("the same words, nothing", !text.Update("Your rating") && text.laid == 1);
  made(font, 7);
  check("other letters: what it measures is not so any more", text.IsStale());
  check("the same words are measured again", text.Update("Your rating") && text.width == 77);
  check("and only once", !text.IsStale() && !text.Update("Your rating") && text.laid == 2);

  CGUITextLayout wide(&font);
  check("a wide text", wide.UpdateW(L"Show fanart") && wide.width == 77 && !wide.UpdateW(L"Show fanart"));
  made(font, 10);
  check("it too", wide.UpdateW(L"Show fanart") && wide.width == 110 && !wide.UpdateW(L"Show fanart") && wide.laid == 2);

  // Other colours let what is being read stay where it is; other letters do not, also with other colours
  CGUITextLayout box(&font);
  const std::string words = "A [COLOR grey]plot[/COLOR]";
  box.Update(words);
  CHadesLook::colors = 2;
  check("other colours alone", box.IsRecolored(words) && box.Update(words) && !box.IsRecolored(words));
  CHadesLook::colors = 3;
  made(font, 12);
  check("other colours and other letters", !box.IsRecolored(words) && box.Update(words) && !box.Update(words));

  CGUIListItem item;
  CGUIListLabel fixed{{}, {CGUITextLayout(&font)}};
  fixed.SetLabel("Resume");
  fixed.UpdateInfo(&item), fixed.UpdateInfo(nullptr);
  check("in a list, words that never change are not asked for", fixed.asked == 1);
  made(font, 8);
  fixed.UpdateInfo(&item);
  check("but for other letters", fixed.asked == 2 && fixed.m_label.layout.width == 48);
  fixed.UpdateInfo(nullptr);
  check("and once", fixed.asked == 2);
  fixed.m_bInvalidated = true;
  fixed.UpdateInfo(nullptr);
  check("or when it has to be drawn again", fixed.asked == 3);
  fixed.m_bInvalidated = false;
  fixed.m_info.constant = false;
  fixed.UpdateInfo(&item);
  check("those that change always are", fixed.asked == 4);

  std::printf("Text again failures: %d/%d\n", failures, checks);
  return failures != 0;
}
