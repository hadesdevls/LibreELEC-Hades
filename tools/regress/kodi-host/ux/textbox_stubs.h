// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Stand-ins for the parts of Kodi's GUI that GUITextBox.cpp uses, so that the real file can be compiled and run on the
// build host (textbox_test.cpp). The font has letters of 10 by 20 and writes down what it draws.
#pragma once

#include "utils/TransformMatrix.h"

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
    Process(time, regions);
  }
  virtual void Process(unsigned int, CDirtyRegionList&) {}
  virtual void Render() {}
  virtual bool OnMessage(CGUIMessage&) { return false; }
  virtual float GetHeight() const { return m_height; }
  virtual bool CanFocus() const { return true; }
  virtual void AssignDepth() {}
  virtual bool GetCondition(int, int) const { return false; }
  virtual std::string GetDescription() const { return {}; }
  void SendWindowMessage(CGUIMessage&) {}
  void MarkDirtyRegion() {}
  void SetInvalid() {}
  bool IsVisible() const { return true; }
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
  float GetLineHeight() const { return 20.0f; }
  float GetTextHeight(int lines) const { return 20.0f * lines; }
  float GetTextWidth(std::span<const character_t> text) const { return 10.0f * text.size(); }
  void Begin() {}
  void End() {}
  void DrawVScrollingText(float, float y, const std::vector<uint32_t>&, uint32_t, const vecText& text, uint32_t align,
                          float, bool)
  {
    m_drawn.push_back({y, text, align});
  }
  std::vector<Drawn> m_drawn;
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
  CGUITextLayout(CGUIFont* font, bool) : m_font(font) {}
  bool Update(const std::string& text, float);
  void Reset()
  {
    m_lines.clear();
    m_last = "\x01";
  }
  void SetMonoFont(CGUIFont*) {}
  void UseMonoFont(bool) {}
  std::string GetText() const { return m_last; }

protected:
  CGUIFont* m_font;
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
  bool Get(int) const { return true; }
};
using InfoPtr = std::shared_ptr<InfoBool>;
} // namespace INFO
enum ANIMATION_PROCESS
{
  ANIM_PROCESS_NONE,
  ANIM_PROCESS_NORMAL
};
enum ANIMATION_STATE
{
  ANIM_STATE_NONE,
  ANIM_STATE_APPLIED
};
class CAnimation
{
public:
  static CAnimation CreateFader(float, float, unsigned int, unsigned int) { return {}; }
  void QueueAnimation(ANIMATION_PROCESS) {}
  void Animate(unsigned int, bool) {}
  void RenderAnimation(TransformMatrix&) {}
  ANIMATION_PROCESS GetProcess() const { return ANIM_PROCESS_NONE; }
  ANIMATION_STATE GetState() const { return ANIM_STATE_NONE; }
  void ResetAnimation() {}
};

enum RENDER_ORDER
{
  RENDER_ORDER_BACK_TO_FRONT,
  RENDER_ORDER_FRONT_TO_BACK
};
struct CGraphicContext
{
  RENDER_ORDER GetRenderOrder() const { return RENDER_ORDER_BACK_TO_FRONT; }
  TransformMatrix AddTransform(const TransformMatrix& matrix) { return matrix; }
  void SetTransform(const TransformMatrix&) {}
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
