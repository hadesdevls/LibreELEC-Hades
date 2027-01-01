// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Built by other_settings.py with windows/HomeSettings.* and windows/GUIWindowSkinSettings.* of the source.
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

int checks = 0, failures = 0;
void check(bool right, const char* said)
{
  ++checks;
  if (!right)
  {
    ++failures;
    std::cout << "FAIL: " << said << '\n';
  }
}

enum { WINDOW_HOME = 10000, WINDOW_SETTINGS_MENU = 10004, WINDOW_SKIN_SETTINGS = 10035, GUI_MSG_WINDOW_INIT = 1, GUI_MSG_SETFOCUS, TMSG_EXECUTE_BUILT_IN };

// An element with what it has, as the file of the skin is read
struct Element
{
  std::map<std::string, std::string> attributes;
  std::vector<Element> children;
  const Element* next{nullptr};
  const char* Attribute(const char* name) const { const auto it = attributes.find(name); return it == attributes.end() ? nullptr : it->second.c_str(); }
  int IntAttribute(const char* name) const { return Attribute(name) ? std::atoi(Attribute(name)) : 0; }
  const Element* FirstChildElement(const char*) const { return children.empty() ? nullptr : &children[0]; }
  const Element* NextSiblingElement(const char*) const { return next; }
};
std::optional<Element> g_file;
struct CXBMCTinyXML2
{
  bool LoadFile(const std::string& name) { return name == "special://skin/extras/settings.xml" && g_file; }
  const Element* RootElement() { return &*g_file; }
};
struct Strings
{
  std::string Get(int id) const { return id > 0 ? "t" + std::to_string(id) : ""; }
  std::string GetAddonString(const std::string& addon, uint32_t id) const { return addon == "service.libreelec.settings" ? "s" + std::to_string(id) : ""; }
};
struct Resources { const Strings& GetLocalizeStrings() const { static Strings strings; return strings; } };
struct Infos { bool EvaluateBool(const std::string& what, int window) { return window == WINDOW_SKIN_SETTINGS && what != "[hidden]"; } };
struct CVariant
{
  enum { NOTHING, TEXT, NUMBER, ARRAY, OBJECT } type{NOTHING};
  std::string text;
  uint64_t number{0};
  std::vector<CVariant> list;
  std::map<std::string, CVariant> object;
  bool isArray() const { return type == ARRAY; }
  bool isString() const { return type == TEXT; }
  std::string asString() const { return type == TEXT ? text : type == NUMBER ? std::to_string(number) : ""; }
  uint64_t asUnsignedInteger(uint64_t other) const { return type == NUMBER ? number : other; }
  const CVariant& operator[](const std::string& name) const { static CVariant none; const auto it = object.find(name); return it == object.end() ? none : it->second; }
  auto begin_array() const { return list.begin(); }
  auto end_array() const { return list.end(); }
};
CVariant g_told;
struct CJSONVariantParser { static bool Parse(const std::string& text, CVariant& to) { to = g_told; return !text.empty(); } };
std::string g_property;
std::pair<int, std::string> g_opened;
struct CGUIWindow;
struct Windows
{
  CGUIWindow* GetWindow(int) const;
  void ActivateWindow(int id, const std::string& to) { g_opened = {id, to}; }
};
struct Gui { Infos& GetInfoManager() { static Infos infos; return infos; } Windows& GetWindowManager() { static Windows windows; return windows; } };
std::string g_built_in;
struct Messenger { void PostMsg(int, int, int, void*, const std::string& what) { g_built_in = what; } };
struct CServiceBroker
{
  static Resources GetResourcesComponent() { return {}; }
  static Gui* GetGUI() { static Gui gui; return &gui; }
  static Messenger* GetAppMessenger() { static Messenger messenger; return &messenger; }
};
bool g_code = true;
struct { bool CheckMenuLock(int window) { return window == WINDOW_SETTINGS_MENU && g_code; } } g_passwordManager;
namespace StringUtils
{
std::string Said(const std::string& text) { return text; }
std::string Said(std::string_view text) { return std::string(text); }
std::string Said(const char* text) { return text; }
std::string Said(int number) { return std::to_string(number); }
template<typename... Args> std::string Format(std::string text, Args... args)
{
  ((text.replace(text.find("{}"), 2, Said(args))), ...);
  return text;
}
}

struct CGUIMessage
{
  int message, sender, control, first, second;
  std::vector<std::string> texts;
  CGUIMessage(int what, int from, int to, int one = 0, int two = 0) : message(what), sender(from), control(to), first(one), second(two) {}
  int GetMessage() const { return message; }
  size_t GetNumStringParams() const { return texts.size(); }
  std::string GetStringParam(size_t i = 0) const { return i < texts.size() ? texts[i] : ""; }
};
struct CGUIControl
{
  bool visible{true}, can{true};
  CGUIControl* over{nullptr};
  bool CanFocus() const { return can; }
  bool IsVisible() const { return visible; }
  CGUIControl* GetParentControl() const { return over; }
};
struct CGUIWindow
{
  int id;
  std::map<int, CGUIControl*> controls;
  std::string focused;
  CGUIWindow(int number, const std::string&) : id(number) {}
  virtual ~CGUIWindow() = default;
  virtual bool OnMessage(CGUIMessage& message)
  {
    if (message.message == GUI_MSG_SETFOCUS)
      focused += std::to_string(message.control) + (message.first ? "@" + std::to_string(message.first) : "") + " ";
    return true;
  }
  virtual void FrameMove() {}
  int GetID() const { return id; }
  CGUIControl* GetControl(int number) const { const auto it = controls.find(number); return it == controls.end() ? nullptr : it->second; }
  CVariant GetProperty(const std::string& name) const { return {CVariant::TEXT, name == "Hades.LibreELEC.Settings" ? g_property : ""}; }
};
CGUIWindow* Windows::GetWindow(int id) const { static CGUIWindow home(WINDOW_HOME, ""); return id == WINDOW_HOME ? &home : nullptr; }
#include "HomeSettings.h"
#include "HomeSettings.cpp"
#include "GUIWindowSkinSettings.h"
#include "GUIWindowSkinSettings.cpp"
using namespace KODI::HOME;

CVariant Told(std::map<std::string, CVariant> what) { return {CVariant::OBJECT, "", 0, {}, std::move(what)}; }
CVariant N(uint64_t number) { return {CVariant::NUMBER, "", number}; }
CVariant S(const std::string& text) { return {CVariant::TEXT, text}; }

struct Settings : CGUIWindowSkinSettings
{
  void Open(const std::string& to)
  {
    CGUIMessage init(GUI_MSG_WINDOW_INIT, 0, 0);
    if (!to.empty())
      init.texts.push_back(to);
    OnMessage(init);
  }
  std::string After(int frames)
  {
    focused.clear();
    for (; frames; --frames)
      FrameMove();
    return focused;
  }
};

int main()
{
  check(OtherSettings().empty(), "a skin that does not tell its settings, and a system that did not");
  g_file = Element{{{"list", "9000"}}, {{{{"position", "0"}, {"label", "10"}}, {{{{"id", "801"}, {"label", "11"}, {"help", "12"}}}, {{{"id", "802"}, {"label", "13"}, {"visible", "[hidden]"}}}}},
                                       {{{"position", "3"}, {"label", "20"}}, {{{{"id", "811"}, {"label", "21"}, {"visible", "[shown]"}, {"of", "22"}}}, {{{"id", "812"}}}}}}};
  for (auto& page : g_file->children)
    page.children[0].next = &page.children[1];
  g_file->children[0].next = &g_file->children[1];
  auto all = OtherSettings();
  check(all.size() == 2, "those that this PC has, and that have a name");
  check(all[0].at == "skin/9000/0/801" && all[0].label == "t11" && all[0].where == "t20077 / t10" && all[0].help == "t12", "a setting of the skin");
  check(all[1].at == "skin/9000/3/811" && all[1].where == "t20077 / t20 / t22" && all[1].help.empty(), "one that is called as another says of what it is");

  g_property = "told";
  g_told = {CVariant::ARRAY, "", 0, {Told({{"at", S("system/menu/ident/hostname")}, {"name", N(5)}, {"help", N(6)}, {"page", N(7)}, {"group", N(8)}}), Told({{"at", S("bluetooth/menu")}, {"name", S("Its own")}, {"help", N(0)}})}};
  all = OtherSettings();
  check(all.size() == 4 && all[2].at == "system/system/menu/ident/hostname" && all[2].label == "s5" && all[2].help == "s6", "a setting of the system, with the texts of its add-on");
  check(all[2].where == "LibreELEC Hades / s7 / s8" && all[3].where == "LibreELEC Hades" && all[3].label == "Its own" && all[3].help.empty(), "and where it is");
  g_told = Told({{"at", N(1)}});
  g_told.list = {Told({{"name", S("no")}})};
  check(OtherSettings().size() == 2, "what is not a list is nothing");

  check(!OpenOther("videoplayer.adjustrefreshrate") && g_opened.first == 0 && g_built_in.empty(), "a setting of Kodi is not of here");
  check(OpenOther("skin/9000/3/811") && g_opened == std::pair<int, std::string>{WINDOW_SKIN_SETTINGS, "9000/3/811"}, "the window of the skin, on it");
  check(OpenOther("system/services/menu/ssh/sshd") && g_built_in == "RunScript(service.libreelec.settings,open,services/menu/ssh/sshd)", "the window of the system, on it");
  g_built_in.clear();
  g_code = false;
  check(OpenOther("system/services/menu") && g_built_in.empty(), "not without the code of the settings");

  Settings window;
  CGUIControl page, line;
  line.over = &page;
  window.controls = {{811, &line}};
  window.Open("");
  check(window.After(3).empty(), "opened as always");
  window.Open("9000/3/811");
  page.visible = false;
  check(window.After(1) == "9000@4 ", "first its page");
  check(window.After(3).empty(), "nothing in a page that is not seen yet");
  page.visible = true;
  line.can = false;
  check(window.After(2).empty(), "nor what cannot have the focus");
  line.can = true;
  check(window.After(3) == "811 ", "then the line, once");
  window.Open("9000/3/899");
  window.After(1);
  std::this_thread::sleep_for(std::chrono::milliseconds(2100));
  window.After(1);
  window.controls[899] = &line;
  check(window.After(2).empty(), "one that does not come is not waited for");
  window.Open("9000/3/811");
  window.Open("9000/3");
  check(window.After(2).empty(), "another address is not a place, and forgets the one before");
  std::cout << "Settings in the search failures: " << failures << '/' << checks << '\n';
  return failures != 0;
}
