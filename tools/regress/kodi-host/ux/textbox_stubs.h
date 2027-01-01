// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Stand-ins for the parts of Kodi's GUI that GUITextBox.cpp uses, so that the real file can be compiled and run on the
// build host (textbox_test.cpp). The font has letters of 10 by 20 and writes down what it draws.
#pragma once

#include "guilib/HadesStyle.h"
#include "utils/TransformMatrix.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

class CGUIListItem;
struct CDirtyRegion
{
};
using CDirtyRegionList = std::vector<CDirtyRegion>;
enum
{
  GUI_MSG_LABEL_SET,
  GUI_MSG_LABEL_RESET,
  GUI_MSG_PAGE_CHANGE,
  GUI_MSG_SET_TYPE,
  GUI_MSG_ITEM_SELECT
};
enum
{
  CONTAINER_NUM_PAGES,
  CONTAINER_CURRENT_PAGE,
  CONTAINER_HAS_NEXT,
  CONTAINER_HAS_PREVIOUS
};
class CGUIMessage
{
public:
  CGUIMessage(int message, int sender, int control, int param1 = 0, int param2 = 0)
    : m_message(message), m_sender(sender), m_control(control), m_param1(param1), m_param2(param2)
  {
  }
  int GetMessage() const { return m_message; }
  int GetSenderId() const { return m_sender; }
  int GetControlId() const { return m_control; }
  int GetParam1() const { return m_param1; }
  void SetLabel(const std::string& label) { m_label = label; }
  std::string GetLabel() const { return m_label; }
  std::string m_label;
  int m_message, m_sender, m_control, m_param1, m_param2;
};

enum ANIMATION_TYPE
{
  ANIM_TYPE_NONE,
  ANIM_TYPE_WINDOW_OPEN
};
class CGUIControl
{
public:
  enum GUICONTROLTYPES
  {
    GUICONTROL_UNKNOWN,
    GUICONTROL_TEXTBOX
  };
  CGUIControl(int parentID, int controlID, float posX, float posY, float width, float height)
    : m_parentID(parentID), m_controlID(controlID), m_posX(posX), m_posY(posY), m_width(width), m_height(height)
  {
  }
  CGUIControl(const CGUIControl&) = default;
  virtual ~CGUIControl() = default;
  virtual CGUIControl* Clone() const = 0;
  virtual void DoProcess(unsigned int time, CDirtyRegionList& regions)
  {
    UpdateInfo(nullptr);
    const bool invalid = (m_dirty & DIRTY_STATE_CONTROL) != 0;
    m_dirty = 0;
    if (IsVisible())
      Process(time, regions);
    if (invalid || (m_dirty & DIRTY_STATE_CONTROL))
      regions.emplace_back();
  }
  virtual void Process(unsigned int, CDirtyRegionList&) {}
  virtual void Render() {}
  virtual bool OnMessage(CGUIMessage&) { return false; }
  virtual float GetHeight() const { return m_height; }
  virtual bool CanFocus() const { return true; }
  virtual void AssignDepth() {}
  virtual void QueueAnimation(ANIMATION_TYPE) {}
  virtual bool GetCondition(int, int) const { return false; }
  virtual std::string GetDescription() const { return {}; }
  void SendWindowMessage(CGUIMessage&) {}
  static constexpr unsigned int DIRTY_STATE_CONTROL = 1;
  static constexpr unsigned int DIRTY_STATE_CHILD = 2;
  void MarkDirtyRegion(unsigned int state = DIRTY_STATE_CONTROL) { m_dirty |= state; }
  void SetInvalid() { MarkDirtyRegion(); }
  bool IsVisible() const { return m_visible; }
  unsigned int m_dirty{0};
  bool m_visible{true};
  int GetID() const { return m_controlID; }
  int GetParentID() const { return m_parentID; }

protected:
  virtual void UpdateVisibility(const CGUIListItem*) {}
  virtual bool UpdateColors(const CGUIListItem*) { return false; }
  virtual void UpdateInfo(const CGUIListItem*) {}
  int m_parentID, m_controlID;
  float m_posX, m_posY, m_width, m_height;
  TransformMatrix m_cachedTransform;
  GUICONTROLTYPES ControlType = GUICONTROL_UNKNOWN;
};

namespace KODI::GUILIB::GUIINFO
{
class CGUIInfoLabel
{
public:
  void SetLabel(const std::string& label, const std::string&, int) { m_label = label; }
  std::string GetLabel(int) const { return m_label; }
  std::string GetItemLabel(const CGUIListItem*) const { return m_label; }
  std::string m_label;
};
} // namespace KODI::GUILIB::GUIINFO

using character_t = uint64_t;
using vecText = std::vector<character_t>;
constexpr int XBFONT_RIGHT = 1 << 0;
constexpr int XBFONT_CENTER_X = 1 << 1;
constexpr int XBFONT_CENTER_Y = 1 << 2;
constexpr int XBFONT_TRUNCATED = 1 << 3;
constexpr int XBFONT_JUSTIFIED = 1 << 4;

struct Drawn
{
  float y;
  vecText text;
  uint32_t align;
};
class CGUIFont
{
public:
  float GetLineHeight() const { return m_high; }
  float GetTextHeight(int lines) const { return m_high * lines; }
  float GetTextWidth(std::span<const character_t> text) const { return 10.0f * text.size(); }
  void Begin() {}
  void End() {}
  void DrawVScrollingText(float, float y, const std::vector<uint32_t>&, uint32_t, const vecText& text, uint32_t align,
                          float, bool)
  {
    m_drawn.push_back({y, text, align});
  }
  std::vector<Drawn> m_drawn;
  float m_high{20.0f};
  CGUIFont* m_large{nullptr}; //!< the same with the large letters of the look, if it has them
};
//! What GUITextBox.cpp takes of the look (HadesLook.h)
struct CHadesLook
{
  static bool LargeText() { return large; }
  static HADES_STYLE::Motion Motion() { return motion; }
  inline static bool large{false};
  inline static HADES_STYLE::Motion motion{HADES_STYLE::Motion::FULL};
};
class CGUIString
{
public:
  vecText m_text;
  bool m_carriageReturn;
};
//! the lines come as they are from the test, one per '\n', '|' where the text goes on in the same paragraph
class CGUITextLayout
{
public:
  CGUITextLayout(CGUIFont* font, bool) : m_font(font), m_normal(font) {}
  bool Update(const std::string& text, float);
  void Reset()
  {
    m_lines.clear();
    m_last = "\x01";
  }
  void SetMonoFont(CGUIFont*) {}
  void UseMonoFont(bool) {}
  std::string GetText() const { return m_last; }
  float GetTextWidth() const
  {
    float wide = 0.0f;
    for (const CGUIString& line : m_lines)
      wide = std::max(wide, m_font->GetTextWidth(line.m_text));
    return wide;
  }
  inline static bool recolored{false}; //!< the colours of the look changed, and the text has not been made again since
  inline static bool stale{false}; //!< the fonts were made again (text_again.py), as the large letters do

protected:
  bool IsRecolored(const std::string& text) const { return recolored && !stale && text == m_last; }
  // (as in GUITextLayout.cpp, but for the lines, which are those of the test)
  bool UseLargeFont(bool large, float)
  {
    CGUIFont* const font = large ? m_normal->m_large : m_normal;
    if (!font || font == m_font)
      return false;
    m_font = font;
    return true;
  }
  CGUIFont* m_font;
  CGUIFont* m_normal;
  uint32_t m_textColor{0};
  std::vector<uint32_t> m_colors{0xffffffff};
  std::vector<CGUIString> m_lines;
  std::string m_last{"\x01"};
};
class CLabelInfo
{
public:
  bool UpdateColors() { return false; }
  uint32_t textColor{0xffffffff}, shadowColor{0}, align{0};
  CGUIFont* font{nullptr};
};

namespace INFO
{
constexpr int DEFAULT_CONTEXT = 0;
struct InfoBool
{
  bool Get(int) const { return enabled; }
  inline static bool enabled{true};
};
using InfoPtr = std::shared_ptr<InfoBool>;
} // namespace INFO
enum ANIMATION_PROCESS
{
  ANIM_PROCESS_NONE,
  ANIM_PROCESS_NORMAL,
  ANIM_PROCESS_REVERSE
};
enum ANIMATION_STATE
{
  ANIM_STATE_NONE,
  ANIM_STATE_DELAYED,
  ANIM_STATE_IN_PROCESS,
  ANIM_STATE_APPLIED
};
// The clock and state transitions come from VisibleEffect.cpp. Only the fade is simulated.
struct CAnimEffect
{
};
class CAnimation
{
public:
  static CAnimation CreateFader(float, float, unsigned int delay, unsigned int length)
  {
    CAnimation animation;
    animation.m_delay = delay;
    animation.m_length = length;
    return animation;
  }
  void QueueAnimation(ANIMATION_PROCESS);
  void Animate(unsigned int, bool);
  ANIMATION_PROCESS GetProcess() const { return m_currentProcess; }
  ANIMATION_STATE GetState() const { return m_currentState; }
  void ResetAnimation();
  void RenderAnimation(TransformMatrix& matrix)
  {
    if (m_currentState != ANIM_STATE_NONE)
      matrix.SetFader(1.0f - static_cast<float>(m_amount) / m_length);
    if (m_currentState == ANIM_STATE_APPLIED)
      m_currentProcess = ANIM_PROCESS_NONE;
  }

private:
  static bool Fades(const CAnimEffect&) { return true; }
  std::pair<unsigned int, unsigned int> Times() const;
  inline static const CAnimEffect fade{};
  std::vector<const CAnimEffect*> m_effects{&fade};
  bool m_held{false};
  enum { ANIM_REPEAT_NONE, ANIM_REPEAT_PULSE, ANIM_REPEAT_LOOP };
  int m_repeatAnim{ANIM_REPEAT_NONE};
  bool m_lastCondition{false};
  unsigned int m_start{0}, m_amount{0}, m_delay{0}, m_length{1000};
  ANIMATION_PROCESS m_queuedProcess{ANIM_PROCESS_NONE}, m_currentProcess{ANIM_PROCESS_NONE};
  ANIMATION_STATE m_currentState{ANIM_STATE_NONE};
};

enum RENDER_ORDER
{
  RENDER_ORDER_BACK_TO_FRONT,
  RENDER_ORDER_FRONT_TO_BACK
};
struct CGraphicContext
{
  RENDER_ORDER GetRenderOrder() const { return RENDER_ORDER_BACK_TO_FRONT; }
  TransformMatrix parent;
  TransformMatrix shown;
  TransformMatrix AddTransform(const TransformMatrix& matrix) { return parent * matrix; }
  void SetTransform(const TransformMatrix& matrix) { shown = matrix; }
  void RemoveTransform() {}
  bool SetClipRegion(float, float, float, float) { return true; }
  void RestoreClipRegion() {}
};
struct CWinSystemBase
{
  CGraphicContext& GetGfxContext() { return m_gfx; }
  CGraphicContext m_gfx;
};
struct InfoManager
{
  INFO::InfoPtr Register(const std::string&, int) { return std::make_shared<INFO::InfoBool>(); }
};
struct Gui
{
  InfoManager& GetInfoManager() { return m_info; }
  InfoManager m_info;
};
struct CServiceBroker
{
  static CWinSystemBase* GetWinSystem()
  {
    static CWinSystemBase w;
    return &w;
  }
  static Gui* GetGUI()
  {
    static Gui g;
    return &g;
  }
};
struct TiXmlElement;
struct TiXmlNode
{
  const TiXmlElement* FirstChildElement(const char*) const { return nullptr; }
  std::string ValueStr() const { return {}; }
};
struct TiXmlElement : TiXmlNode
{
  const char* Attribute(const char*, int*) const { return nullptr; }
  const TiXmlNode* FirstChild() const { return nullptr; }
};
