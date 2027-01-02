/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  The letters of a label (guilib/GUILabel.*, CGUIButtonControl::ShareRoom()): the large ones of the look where all of the
 *  text is seen with them, and smaller ones, or two lines, for a text that is too long; and which labels may take them
 *  (guilib/GUIControlFactory.cpp); the room of the name of a row, to where its value begins
 *  (CGUILabelControl::Reach()); and a button with a picture and two texts that is as wide as they are
 *  (CGUIRadioButtonControl::SetPill()). Every letter of these fonts is half as wide as the font is high.
 */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

enum { XBFONT_LEFT = 0, XBFONT_RIGHT = 1, XBFONT_CENTER_X = 2, XBFONT_CENTER_Y = 4, XBFONT_TRUNCATED = 8, XBFONT_TRUNCATED_LEFT = 64 };
namespace KODI::UTILS::COLOR { using Color = uint32_t; }
namespace KODI::GUILIB::GUIINFO
{
struct CGUIInfoColor
{
  uint32_t value{};
  operator uint32_t() const { return value; }
  bool Update() { return false; }
};
} // namespace KODI::GUILIB::GUIINFO
using character_t = uint64_t;
using vecText = std::vector<character_t>;

struct CRect
{
  float x1{}, y1{}, x2{}, y2{};
  CRect() = default;
  CRect(float a, float b, float c, float d) : x1(a), y1(b), x2(c), y2(d) {}
  void SetRect(float a, float b, float c, float d) { *this = {a, b, c, d}; }
  float Width() const { return x2 - x1; }
  float Height() const { return y2 - y1; }
  bool operator==(const CRect&) const = default;
  bool IsEmpty() const { return x2 <= x1 || y2 <= y1; }
  CRect& Intersect(const CRect& o)
  {
    x1 = std::max(x1, o.x1), y1 = std::max(y1, o.y1), x2 = std::min(x2, o.x2), y2 = std::min(y2, o.y2);
    return *this;
  }
};

struct CScrollInfo
{
  static const int defaultSpeed = 60;
  unsigned int m_loopCount{};
  int resets{};
  CScrollInfo(unsigned int = 50, float = 0, int = defaultSpeed, const std::string& = "") {}
  void Reset() { ++resets; }
};

struct CHadesLook
{
  inline static bool large = false;
  static bool LargeText() { return large; }
};
struct CGUIFont
{
  float size;
  CGUIFont* smaller{};
  CGUIFont* larger{};
  CGUIFont* Large() const { return CHadesLook::large ? larger : nullptr; }
  CGUIFont* GetSmaller() const { return smaller; }
  float GetTextHeight(int lines) const { return size * static_cast<float>(lines); }
  float GetTextBaseLine() const { return size * 0.75f; }
};

struct CGUITextLayout
{
  CGUIFont* font;
  bool wrap;
  float high;
  std::string last;
  std::vector<std::string> lines;
  float width{}, height{};
  bool some{};
  inline static int laid = 0;
  inline static uint32_t drawn = 0;
  CGUITextLayout(CGUIFont* f, bool w, float h) : font(f), wrap(w), high(h) {}
  float Of(const std::string& text) const { return font ? static_cast<float>(text.size()) * font->size / 2 : 0; }
  void Lay(float max)
  {
    ++laid;
    lines.clear();
    std::string line;
    if (!wrap || max <= 0)
      lines = {last};
    else
    {
      const size_t most = high > 0 ? static_cast<size_t>(std::ceil(high / font->size)) : 99;
      std::string rest = last + " ";
      while (!rest.empty())
      {
        const std::string word = rest.substr(0, rest.find(' '));
        rest.erase(0, word.size() + 1);
        if (!line.empty() && Of(line + " " + word) > max)
          lines.push_back(std::exchange(line, "")); // as in Kodi, what is over the last line is lost
        line += (line.empty() ? "" : " ") + word;
      }
      lines.push_back(line);
      if (lines.size() > most)
        lines.resize(most), lost = true;
      else
        lost = false;
    }
    width = 0;
    for (const auto& one : lines)
      width = std::max(width, Of(one));
    height = font ? font->GetTextHeight(static_cast<int>(lines.size())) : 0;
  }
  bool lost{};
  void SetFont(CGUIFont* f) { font = f; own = nullptr; last.clear(); some = false; }
  void SetWrap(bool w) { wrap = w; }
  void SetMaxHeight(float h) { high = h; }
  void LayOutAgain(CGUIFont* f, bool w, float max, float h)
  {
    font = f, wrap = w, high = h, own = nullptr;
    Lay(max);
  }
  CGUIFont* own{}; //!< that of the skin, while it has the large one
  bool IsLarge() const { return own; }
  bool IsStale() const { return false; }
  bool UseLargeFont(bool large, float max)
  {
    if (large == IsLarge() || (large && !(font && font->Large())))
      return false;
    if (large)
      own = font, font = font->Large();
    else
      font = std::exchange(own, nullptr);
    Lay(max);
    return true;
  }
  bool Update(const std::string& text, float max, bool force)
  {
    if (some && text == last && !force)
      return false;
    last = text, some = true;
    Lay(max);
    return true;
  }
  bool UpdateW(const std::wstring& text, float max, bool force) { return Update(std::string(text.begin(), text.end()), max, force); }
  void UpdateStyled(const vecText& text, const std::vector<uint32_t>&, float max)
  {
    last.assign(text.size(), 'x');
    Lay(max);
  }
  void GetTextExtent(float& w, float& h) const { w = width, h = height; }
  float GetTextWidth() const { return width; }
  float GetTextWidth(const std::wstring& text) const { return static_cast<float>(text.size()) * font->size / 2; }
  float GetTextHeight() const { return height; }
  bool UpdateScrollinfo(CScrollInfo&) { return true; }
  void Render(float, float, float, uint32_t, uint32_t, uint32_t align, float, bool = false) { drawn = align; }
  void RenderScrolling(float, float, float, uint32_t, uint32_t, uint32_t, float, const CScrollInfo&) {}
};

#include "GUILabel.h"
#include "GUILabel.cpp"

// What a button has of it
struct Said
{
  std::string text;
  std::string GetLabel(int) const { return text; }
};
struct CGUIButtonControl
{
  CGUILabel m_label, m_label2;
  float m_posX{}, m_posY{}, m_width{}, m_height{}, m_minWidth{}, m_maxWidth{}, m_labelMaxWidth{}, m_label2Lower{};
  Said m_info, m_info2;
  int m_parentID{};
  uint32_t m_hitColor{};
  CRect hit;
  CGUIButtonControl(CGUILabel first, CGUILabel second) : m_label(first), m_label2(second) {}
  virtual ~CGUIButtonControl() = default;
  void SetMinWidth(float width) { m_minWidth = width; }
  bool HasFocus() const { return false; }
  void SetInvalid() {}
  void MarkDirtyRegion() {}
  void SetHitRect(const CRect& rect, uint32_t) { hit = rect; }
  CGUILabel::COLOR GetTextColor() const { return CGUILabel::COLOR_TEXT; }
  std::string GetLabel2() const { return m_info2.text; }
  virtual std::string GetDescription() const { return m_info.text; }
  virtual float BeforeText() const { return 0; }
  virtual float AfterText() const { return 0; }
  virtual float BetweenTexts() const { return 10; }
  float GetWidth() const;
  bool ShareRoom(float width);
  void SetLabel2Look(const CLabelInfo& look);
  void ProcessText(unsigned int currentTime);
};
#include "button.inc"
constexpr int RENDER_ORDER_FRONT_TO_BACK = 1;
struct CServiceBroker
{
  CServiceBroker* operator->() { return this; }
  static CServiceBroker GetWinSystem() { return {}; }
  CServiceBroker& GetGfxContext() { return *this; }
  int GetRenderOrder() const { return 0; }
};
struct Name // ... of a setting, which its value is beside
{
  CGUILabel label;
  float width;
  float GetWidth() const { return width; }
  float GetHeight() const { return 76; }
  float GetXPosition() const { return 0; }
  float GetYPosition() const { return 0; }
  void SetMaxWidth(float) {}
  void Render() {}
};
struct CGUISpinControl
{
  CGUILabel m_label;
  explicit CGUISpinControl(CGUILabel label) : m_label(label)
  {
    m_label.GetLabelInfo().offsetX = 15;
    m_label.GetLabelInfo().align = XBFONT_RIGHT | XBFONT_CENTER_Y;
  }
  virtual ~CGUISpinControl() = default;
  bool HasFocus() const { return true; }
  float GetSpinWidth() const { return 20; }
  CGUILabel::COLOR GetTextColor() const { return CGUILabel::COLOR_TEXT; }
  bool Say(const std::string& text);
  void Draw() { RenderText(0, 0, m_label.GetTextWidth() + 2 * m_label.GetLabelInfo().offsetX, 76); }
  virtual float GetTextRoom() const;
  virtual void RenderText(float posX, float posY, float width, float height);
};
struct CGUISpinControlEx : CGUISpinControl
{
  Name m_buttonControl;
  CGUISpinControlEx(CGUILabel name, CGUILabel value, float width) : CGUISpinControl(value), m_buttonControl{name, width} {}
  float GetTextRoom() const override;
  void RenderText(float posX, float posY, float width, float height) override;
};
#include "spin.inc"
struct Picture
{
  float width;
  float GetWidth() const { return width; }
};
struct CGUIRadioButtonControl : CGUIButtonControl
{
  float m_radioPosX = 20, m_pillSpace = 0;
  Picture picture{28};
  Picture* m_imgRadioOnFocus = &picture;
  bool m_pill = false, m_bSelected = false;
  using CGUIButtonControl::CGUIButtonControl;
  CGUIRadioButtonControl(const CGUIRadioButtonControl&) = delete;
  void SetPill(float minWidth, float space);
  float BeforeText() const override;
  float AfterText() const override;
  float BetweenTexts() const override;
  std::string GetDescription() const override;
};
#include "radio.inc"

// What the file of a skin says of a label
struct TiXmlNode
{
  int fits;
};
namespace XMLUtils
{
bool GetBoolean(const TiXmlNode* node, const char*, bool& value)
{
  if (node->fits < 0)
    return false;
  value = node->fits > 0;
  return true;
}
} // namespace XMLUtils

// What the controls of a row have of theirs
enum GUICONTROLTYPES { GUICONTROL_GROUP, GUICONTROL_LABEL, GUICONTROL_TEXTBOX, GUICONTROL_IMAGE };
struct CGUIControl
{
  GUICONTROLTYPES type;
  float m_posX, m_width;
  bool visible = true;
  const CGUIControl* parent = nullptr;
  CGUIControl(GUICONTROLTYPES of, float x, float width) : type(of), m_posX(x), m_width(width) {}
  virtual ~CGUIControl() = default;
  GUICONTROLTYPES GetControlType() const { return type; }
  float GetXPosition() const { return m_posX; }
  bool IsVisible() const { return visible; }
  bool IsGroup() const { return type == GUICONTROL_GROUP; }
  const CGUIControl* GetParentControl() const { return parent; }
};
struct CGUIControlGroup : CGUIControl
{
  std::vector<CGUIControl*> children;
  explicit CGUIControlGroup(float x) : CGUIControl{GUICONTROL_GROUP, x, 560} {}
  const std::vector<CGUIControl*>& Children() const { return children; }
  void Hold(std::vector<CGUIControl*> of)
  {
    for (auto* control : children = std::move(of))
      control->parent = this;
  }
};
struct TextOf
{
  float width;
  float GetTextWidth() const { return width; }
};
struct CGUILabelControl : CGUIControl
{
  TextOf m_label;
  float start;
  CGUILabelControl(float x, float width, float text, float begins = 0)
    : CGUIControl{GUICONTROL_LABEL, x, width}, m_label{text}, start(begins) {}
  float GetTextStart() const { return start; }
  float Reach() const;
};
struct CGUITextBox : CGUIControl
{
  CLabelInfo m_label;
  float text;
  CGUITextBox(float x, float width, float of, uint32_t align) : CGUIControl{GUICONTROL_TEXTBOX, x, width}, text(of) { m_label.align = align; }
  float GetTextWidth() const { return text; }
  float GetTextStart() const;
};
#include "start.inc"
#include "reach.inc"

namespace
{
bool May(bool insideContainer, int said)
{
  const TiXmlNode node{said};
  const TiXmlNode* pControlNode = &node;
  CLabelInfo labelInfo;
#include "factory.inc"
  return labelInfo.fits;
}

int checks = 0;
int failures = 0;
void check(const std::string& what, bool right)
{
  ++checks;
  if (!right)
    ++failures, std::printf("Label: %s\n", what.c_str());
}

CGUIFont tiny{16};
CGUIFont small{20, &tiny};
CGUIFont great{28};
CGUIFont font{24, &small, &great};
CGUIFont alone{24};

CGUILabel Make(float width, float height, uint32_t align = XBFONT_CENTER_Y, CGUIFont* of = &font, bool fits = true,
               CGUILabel::OVER_FLOW overflow = CGUILabel::OVER_FLOW_TRUNCATE)
{
  CLabelInfo info;
  info.font = of;
  info.align = align;
  info.fits = fits;
  return {0, 0, width, height, info, overflow};
}
//! The size of its letters, and its lines
std::string Look(const CGUILabel& label)
{
  return std::to_string(static_cast<int>(label.m_textLayout.font->size)) + "x" + std::to_string(label.m_textLayout.lines.size());
}
std::string Letters(int count) { return std::string(static_cast<size_t>(count), 'a'); }
const std::string WORDS = "aaaaaaaaa bbbbbbbbb"; // 19

void One()
{
  auto label = Make(120, 30);
  label.SetText(Letters(10));
  check("it fits, and is let alone", Look(label) == "24x1" && !label.m_fitted);
  label.SetText(Letters(12));
  check("a step smaller, and no more than one", Look(label) == "20x1" && label.GetNaturalWidth() == 144 && !label.Scrolls());
  label.Render();
  check("whole", !(CGUITextLayout::drawn & XBFONT_TRUNCATED));
  label.SetText(Letters(10));
  check("its own again", Look(label) == "24x1" && !label.m_fitted && label.GetNaturalWidth() == 120);
  label.SetText(Letters(13));
  check("no way: as it was, and cut", Look(label) == "24x1");
  label.Render();
  check("and it says so", CGUITextLayout::drawn & XBFONT_TRUNCATED);
  label.SetScrolling(true);
  check("or it scrolls", label.Scrolls());
  const int laid = CGUITextLayout::laid;
  for (int i = 0; i < 9; ++i)
    label.SetText(Letters(13)), label.SetMaxRect(0, 0, 120, 30);
  check("nothing is laid out again for nothing", CGUITextLayout::laid == laid);

  label = Make(120, 30, 0);
  label.SetText(Letters(12));
  check("in the middle of its line", label.GetRenderRect().y1 == 2);
  label = Make(120, 30, XBFONT_CENTER_Y);
  label.SetText(Letters(12));
  check("in the middle of its place", label.GetRenderRect().y1 == 5);
}

void Two()
{
  auto label = Make(120, 44);
  label.SetText(WORDS);
  check("two lines", Look(label) == "20x2" && label.GetRenderRect().Height() == 40);
  label.SetText(WORDS + " ccccccccc");
  check("three do not fit", Look(label) == "24x1");
  label.SetText(Letters(24));
  check("one word does not break", Look(label) == "24x1");
  label = Make(120, 38);
  label.SetText(WORDS);
  check("no height for two", Look(label) == "24x1");
  label = Make(120, 400, 0);
  label.SetText(WORDS);
  check("a height that is not of the text", Look(label) == "24x1");
  label = Make(120, 400, XBFONT_CENTER_Y);
  label.SetText(WORDS);
  check("but in the middle of it, yes", Look(label) == "20x2");
  label = Make(120, 56, 0);
  label.SetText(WORDS);
  check("a height for two lines and little more", Look(label) == "20x2" && label.GetRenderRect().y1 == 0);
  label.SetMaxRect(0, 0, 120, 30);
  check("its height changes", Look(label) == "24x1");
  label.SetMaxRect(0, 0, 230, 30);
  check("its width too", Look(label) == "24x1" && !label.m_fitted);
  label.SetMaxRect(0, 0, 200, 30);
  check("and back", Look(label) == "20x1");
}

void Others()
{
  for (auto label : {Make(120, 60, 4, &alone), Make(120, 60, 4, &font, false), Make(120, 60, 4, nullptr), Make(120, 60, 4, &font, true, CGUILabel::OVER_FLOW_CLIP),
                     Make(120, 60, 4, &font, true, CGUILabel::OVER_FLOW_TRUNCATE_LEFT), Make(120, 60, 4, &font, true, CGUILabel::OVER_FLOW_SCROLL)})
  {
    label.SetText(Letters(12));
    check("another skin, a list, an edit, one that always scrolls", label.m_textLayout.font == label.m_label.font && !label.m_fitted);
  }
  auto label = Make(120, 60);
  label.SetText(WORDS);
  label.SetOverflow(CGUILabel::OVER_FLOW_CLIP);
  label.SetText(WORDS);
  check("it begins to be written in", Look(label) == "24x1");
  label = Make(120, 60);
  label.SetText(WORDS);
  label.SetLabelFont(&alone);
  check("as it is from then on", !label.m_fitted && !label.m_textLayout.wrap);
  label.SetText(WORDS);
  check("another font", Look(label) == "24x1" && label.m_textLayout.font == &alone);
  label = Make(120, 60);
  label.SetText(WORDS);
  label.SetLabelFont(&alone);
  check("another font: the text is to be laid out in it", label.m_invalid && !label.m_fitted && !label.m_textLayout.wrap);
  label = Make(120, 60);
  label.SetText(WORDS);
  label.SetStyledText(vecText(19), {});
  check("a text with colours of its own", Look(label) == "24x1" && !label.m_fitted);
  label = Make(120, 60);
  label.SetTextW(L"aaaaaaaaaaaa");
  check("a wide text", Look(label) == "20x1");
  label.GetLabelInfo().offsetX = 10;
  label.SetTextW(L"aaaaaaaaaab");
  check("less its margins", Look(label) == "24x1");
  label = Make(120, 60);
  label.GetLabelInfo().width = 80;
  label.SetText(Letters(8));
  check("a width of its own", Look(label) == "20x1");
  label = Make(120, 60);
  label.SetText(WORDS);
  const CGUILabel same(label);
  check("a copy", same.m_fitted && same.GetNaturalWidth() == label.GetNaturalWidth());
}

void Room()
{
  auto label = Make(100, 30);
  label.SetRoom(std::numeric_limits<float>::max());
  label.SetText(Letters(60));
  label.SetMaxRect(0, 0, 720, 30);
  check("one that grows with its text", Look(label) == "24x1" && !label.m_fitted);
  check("less room", label.SetRoom(600) && Look(label) == "20x1" && !label.SetRoom(600));
  check("all of it", label.SetRoom(720) && Look(label) == "24x1");
  label.SetRoom(600);
  const int laid = CGUITextLayout::laid;
  label.SetRoom(600);
  check("the same room is nothing new", CGUITextLayout::laid == laid);

  bool roomy = false;
  const auto share = [&roomy](int first, int second, float width, float offset = 0, float own = 0)
  {
    CGUIButtonControl button{Make(width, 30), Make(width, 30)};
    button.m_label.GetLabelInfo().offsetX = button.m_label2.GetLabelInfo().offsetX = offset;
    button.m_label.GetLabelInfo().width = own;
    button.m_label.SetText(Letters(first));
    button.m_label2.SetText(second ? Letters(second) : "");
    button.ShareRoom(width);
    const auto once = Look(button.m_label) + " " + Look(button.m_label2);
    const int laid = CGUITextLayout::laid;
    const bool again = button.ShareRoom(width);
    roomy = button.m_label.m_room > 5000;
    check("shared once and for all", !again && laid == CGUITextLayout::laid && once == Look(button.m_label) + " " + Look(button.m_label2));
    return once;
  };
  check("both fit", share(10, 10, 260) == "24x1 24x1");
  check("the first is the long one", share(22, 7, 360) == "20x1 24x1");
  check("the second is", share(7, 22, 360) == "24x1 20x1");
  check("both are", share(16, 16, 360) == "20x1 20x1");
  check("nor does one take back what the other gave", share(15, 15, 360) == "20x1 20x1");
  check("one that has no other", share(30, 0, 360) == "24x1 24x1");
  check("no limit", share(300, 100, 0) == "24x1 24x1" && roomy);
  CGUIButtonControl grows{Make(100, 30), Make(100, 30)};
  grows.m_label.SetText(Letters(20)), grows.m_label2.SetText(Letters(30));
  grows.ShareRoom(0);
  check("nor in one that will grow to them", Look(grows.m_label) == "24x1" && Look(grows.m_label2) == "24x1");
  check("neither gives way twice", share(15, 16, 360) == "20x1 20x1");
  check("with margins", share(15, 14, 390, 15) == "20x1 24x1" && share(15, 14, 390, 0) == "24x1 24x1");
  check("with a width of its own", share(11, 0, 360, 0, 120) == "20x1 24x1");
}

void Large()
{
  CHadesLook::large = true;
  auto label = Make(140, 30);
  label.SetText(Letters(10));
  check("the large letters, where they fit", Look(label) == "28x1" && label.GetNaturalWidth() == 120 && !label.m_fitted);
  label.SetText(Letters(11));
  check("those of the skin, where they do not", Look(label) == "24x1");
  label.SetText(Letters(14));
  check("smaller ones, where those do not either", Look(label) == "20x1");
  label.SetText(Letters(10));
  check("and the large ones again", Look(label) == "28x1" && !label.m_fitted);
  label.SetMaxRect(0, 0, 130, 30);
  check("less width", Look(label) == "24x1");
  label.SetMaxRect(0, 0, 140, 30);
  check("and more", Look(label) == "28x1");
  label = Make(140, 25);
  label.SetText(Letters(5));
  check("a little higher than its place, as those of the skin are too", Look(label) == "28x1");
  great.size = 29;
  label.SetText(Letters(6));
  check("but no more than that", Look(label) == "24x1");
  great.size = 28;
  for (auto one : {Make(140, 30, 4, &font, false), Make(140, 30, 4, &font, true, CGUILabel::OVER_FLOW_SCROLL)})
  {
    one.SetText(Letters(10));
    const bool large = Look(one) == "28x1";
    one.SetText(Letters(14));
    check("in a list and where it scrolls too, with nothing smaller", large && Look(one) == "24x1");
    const int resets = one.m_scrollInfo.resets;
    one.SetMaxRect(0, 0, 138, 30);
    check("and what scrolls goes on", one.m_scrollInfo.resets == resets);
  }
  label = Make(100, 30);
  label.SetRoom(std::numeric_limits<float>::max());
  label.SetText(Letters(60));
  check("one that grows with its text", Look(label) == "28x1");
  // Two that do not fit with the large ones go back to those of the skin before one is cut, and stay so
  auto left = Make(300, 30), right = Make(300, 30, XBFONT_CENTER_Y | XBFONT_RIGHT);
  left.SetText(Letters(12)), right.SetText(Letters(10));
  check("two in one place", Look(left) == "28x1" && Look(right) == "28x1" && !CGUILabel::CheckAndCorrectOverlap(left, right) &&
                                Look(left) == "24x1" && Look(right) == "24x1");
  CGUIButtonControl button{Make(300, 30), Make(300, 30)};
  button.m_label.SetText(Letters(11)), button.m_label2.SetText(Letters(9));
  button.ShareRoom(300);
  const auto once = Look(button.m_label) + Look(button.m_label2);
  check("shared once and for all, with the large ones too", !button.ShareRoom(300) && once == "28x128x1" && once == Look(button.m_label) + Look(button.m_label2));
  // The setting goes off
  label = Make(140, 30);
  label.SetText(Letters(10));
  auto plain = Make(140, 30, 4, &font, false);
  plain.SetText(Letters(10));
  CHadesLook::large = false;
  plain.SetText(Letters(9));
  check("off again, in a list", Look(plain) == "24x1");
  label.SetText(Letters(9));
  check("off again", Look(label) == "24x1" && label.GetNaturalWidth() == 108);
}

void Row()
{
  // In the group of its value, that is drawn twice, one of them at a time
  CGUILabelControl name(4, 100, 300), value(150, 250, 90, 310), other(150, 250, 90, 200);
  CGUIControl line{GUICONTROL_IMAGE, 50, 400};
  CGUIControlGroup row(1000);
  row.Hold({&name, &value, &other, &line});
  other.visible = false;
  check("a name goes on to its value", name.Reach() == 310 - 20 - 4);
  other.visible = true;
  check("to the nearest of two", name.Reach() == 200 - 20 - 4);
  row.Hold({&name, &other, &value});
  check("in any order", name.Reach() == 200 - 20 - 4);
  name.m_label.width = 120;
  check("no more than it needs", name.Reach() == 120);
  name.m_label.width = 100;
  check("and nothing where it has room", name.Reach() == 0);
  name.m_label.width = 300;
  CGUILabelControl before(0, 3, 3, 1), alone(0, 100, 300);
  row.Hold({&before, &name, &value});
  check("not to what is before it", name.Reach() == 310 - 20 - 4);
  row.Hold({&name});
  check("nothing beside", name.Reach() == 0 && alone.Reach() == 0);
  // In a group of its own, beside a value of more lines
  CGUIControlGroup holder(7), list(500), page(0);
  CGUITextBox text(150, 250, 90, XBFONT_RIGHT), second(150, 250, 180, XBFONT_RIGHT);
  holder.Hold({&name});
  list.Hold({&holder, &text});
  check("beside the group that holds it", name.Reach() == 310 - 20 - 11);
  list.Hold({&holder, &second, &text});
  check("the longest value", name.Reach() == 220 - 20 - 11);
  list.Hold({&holder, &text, &second});
  check("the longest value, in any order", name.Reach() == 220 - 20 - 11);
  list.Hold({&holder, &line});
  CGUILabelControl far(600, 250, 90, 900);
  page.Hold({&list, &far});
  check("and no further", name.Reach() == 0);
  name.parent = &line;
  check("what holds it is not a group", name.Reach() == 0);
  text = {150, 250, 400, XBFONT_RIGHT};
  check("a value longer than its place begins with it", text.GetTextStart() == 150);
  text = {150, 250, 100, XBFONT_LEFT};
  check("one on the left too", text.GetTextStart() == 150);
  text = {150, 250, 100, XBFONT_CENTER_X};
  check("one in the middle", text.GetTextStart() == 225);
}

// The value of a setting: each one is drawn in a place as wide as itself
void Spin()
{
  const auto value = [](auto& spin, int letters)
  {
    spin.Say(Letters(letters));
    spin.Draw();
  };
  CGUISpinControlEx spin(Make(0, 76), Make(0, 76), 640);
  value(spin, 5);
  check("a short value", Look(spin.m_label) == "24x1" && spin.m_label.GetRenderRect().x2 == 570);
  value(spin, 6); // 72, or 60 as the one before with smaller letters
  check("a longer one after it is as large", Look(spin.m_label) == "24x1" && spin.m_label.GetRenderRect().x2 == 570 &&
                                               std::abs(spin.m_label.GetRenderRect().Width() - 72) < 0.1f);
  value(spin, 24); // 288 of 270
  check("one that is longer than its half takes smaller letters", Look(spin.m_label) == "20x1" && spin.m_label.GetRenderRect().x2 == 570);
  value(spin, 5);
  check("and the next one its own again", Look(spin.m_label) == "24x1");
  CGUISpinControl alone(Make(0, 76));
  value(alone, 5);
  value(alone, 40);
  check("and one without a name has all the room that it wants", Look(alone.m_label) == "24x1");
}

void Pill()
{
  const auto lay = [](CGUIButtonControl& button, int first, int second)
  {
    button.m_info.text = Letters(first), button.m_info2.text = second ? Letters(second) : "";
    for (int i = 0; i < 3; ++i) // (it is as wide as the texts of the last time that it was drawn)
      button.ProcessText(0);
  };
  const auto place = [](const CGUIButtonControl& button, float begins, float ends, float width)
  {
    const float x = button.m_posX;
    const auto& last = button.m_info2.text.empty() ? button.m_label : button.m_label2;
    return std::abs(button.m_label.GetRenderRect().x1 - x - begins) < 0.1f && std::abs(last.GetRenderRect().x2 - x - ends) < 0.1f &&
           std::abs(button.GetWidth() - width) < 0.1f;
  };
  CLabelInfo less;
  less.font = &tiny, less.align = XBFONT_CENTER_Y, less.fits = true, less.textColor.value = 7;
  const auto dress = [&less](CGUIButtonControl& button, float most)
  {
    button.m_posX = 100, button.m_posY = 50, button.m_height = 56, button.m_width = button.m_maxWidth = most;
    button.SetLabel2Look(less);
  };
  CGUIRadioButtonControl pill(Make(0, 56), Make(0, 56));
  dress(pill, 640);
  pill.SetPill(1, 12);
  lay(pill, 10, 2); // 20 28 12 [120] 12 [16] 20
  check("a picture and two texts, one after another", place(pill, 60, 208, 228) && pill.m_label2.GetRenderRect().x1 == 292);
  check("on the same line", pill.m_label.GetRenderRect().y1 == 66 && pill.m_label2.GetRenderRect().y1 == 72);
  check("each with its letters", Look(pill.m_label) == "24x1" && Look(pill.m_label2) == "16x1" && pill.m_label2.GetLabelInfo().textColor == 7);
  check("the hand finds all of it", pill.hit.x1 == 100 && pill.hit.x2 == 328);
  check("both are read out", pill.GetDescription() == Letters(10) + " " + Letters(2));
  lay(pill, 10, 0);
  check("and one alone, with the same margins", place(pill, 60, 180, 200) && pill.GetDescription() == Letters(10));
  lay(pill, 60, 10);
  check("no wider than it may be", pill.GetWidth() == 640 && pill.m_label.GetRenderRect().x1 == 160 &&
                                     pill.m_label.GetRenderRect().x2 < pill.m_label2.GetRenderRect().x1 && pill.m_label2.GetRenderRect().x2 == 720);
  lay(pill, 42, 6); // 504 of 492: a step smaller it is whole
  check("a long one, in smaller letters", Look(pill.m_label) == "20x1" && !pill.m_label.Scrolls() &&
                                            pill.m_label.GetRenderRect().x2 < pill.m_label2.GetRenderRect().x1);

  CGUIRadioButtonControl other(Make(0, 56), Make(0, 56));
  dress(other, 400);
  other.m_label.GetLabelInfo().offsetX = 10;
  lay(other, 10, 0);
  check("any other is as it was", place(other, 10, 130, 400) && other.GetDescription() == Letters(10) + " ( )" && other.hit.IsEmpty());
  CGUIButtonControl button(Make(0, 56), Make(0, 56));
  button.m_posX = 100, button.m_height = 56, button.m_width = button.m_maxWidth = 640;
  button.SetMinWidth(1);
  button.m_label.GetLabelInfo().offsetX = button.m_label2.GetLabelInfo().offsetX = 15;
  lay(button, 10, 5); // 15 [120] 15 10 15 [60] 15
  check("and a button that grows with its texts", place(button, 15, 235, 250));
  CGUIRadioButtonControl grown(Make(0, 56), Make(0, 56));
  dress(grown, 640);
  grown.SetMinWidth(1);
  lay(grown, 10, 2);
  check("nor is a picture given room where nobody asked", place(grown, 0, 146, 146));
}
} // namespace

int main()
{
  check("a label may, and one of a list may not", May(false, -1) && !May(true, -1));
  check("unless its file says otherwise", May(true, 1) && !May(false, 0));
  One();
  Two();
  Others();
  Room();
  Pill();
  Spin();
  Large();
  Row();
  std::printf("Label failures: %d/%d\n", failures, checks);
  return failures ? 1 : 0;
}
