/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */

// Real Kodi dialog methods and TinyXML. Replace the window manager, player,
// settings, temperature requests and the contents of one named include.
#include <tinyxml.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
enum
{
  ACTION_PLAYER_PROCESS_INFO = 1,
  WINDOW_DIALOG_HADES_PLAYER_INFO,
  WINDOW_DIALOG_PLAYER_PROCESS_INFO,
  SYSTEM_CPU_TEMPERATURE,
  SYSTEM_GPU_TEMPERATURE,
  LOGINFO,
  LOGWARNING
};
namespace INFO
{
constexpr int DEFAULT_CONTEXT = 0;
}
struct CSettings
{
  static constexpr int SETTING_VIDEOSCREEN_HADESKODIPLAYERINFO = 1;
  static constexpr int SETTING_VIDEOSCREEN_HADESPLAYERINFOFIRST = 2;
};
struct CLog
{
  template<class... Args>
  static void Log(Args&&...) {}
};
struct StringUtils
{
  static bool EqualsNoCase(std::string_view a, std::string_view b)
  {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
        [](unsigned char l, unsigned char r) { return std::tolower(l) == std::tolower(r); });
  }
};
using Root = std::unique_ptr<TiXmlElement>;
Root Parse(const std::string& xml)
{
  TiXmlDocument doc;
  doc.Parse(xml.c_str());
  if (doc.Error() || !doc.RootElement())
    throw std::runtime_error(doc.ErrorDesc());
  return std::make_unique<TiXmlElement>(*doc.RootElement());
}

Root File(const std::string& path)
{
  TiXmlDocument doc;
  if (!doc.LoadFile(path.c_str()) || !doc.RootElement())
    throw std::runtime_error(path);
  return std::make_unique<TiXmlElement>(*doc.RootElement());
}

struct CAction
{
  int id;
  int GetID() const { return id; }
};
std::string events;
struct CApplicationPlayer
{
  bool video{true};
  bool IsPlayingVideo() const { return video; }
};
struct CGUIDialog;
struct Context
{
  CApplicationPlayer player;
  CGUIDialog* own{nullptr};
  CGUIDialog* hades{nullptr};
  bool first{false};
  const TiXmlElement* included{nullptr};
  bool playing{true};
  bool original{false};
  bool hasOriginal{true};
  unsigned int cpu{0};
  unsigned int gpu{0};
  Context& GetWindowManager() { return *this; }
  Context& GetInfoManager() { return *this; }
  Context* GetSkinInfo() { return this; }
  Context* GetSettings() { return this; }
  std::string GetSkinPath(const std::string& name) const { return name; }
  bool GetBool(int setting) const
  {
    return (setting == CSettings::SETTING_VIDEOSCREEN_HADESKODIPLAYERINFO && original) ||
           (setting == CSettings::SETTING_VIDEOSCREEN_HADESPLAYERINFOFIRST && first);
  }
  template<class T>
  T* GetWindow(int id) const
  {
    return static_cast<T*>(id == WINDOW_DIALOG_HADES_PLAYER_INFO ? hades : own);
  }
  void ActivateWindow(int id) { events += id == WINDOW_DIALOG_HADES_PLAYER_INFO ? 'H' : '?'; }
  void GetLabel(int label, int)
  {
    if (label == SYSTEM_CPU_TEMPERATURE)
      ++cpu;
    if (label == SYSTEM_GPU_TEMPERATURE)
      ++gpu;
  }
  template<class T>
  const T* GetComponent() const { return playing ? &player : nullptr; }
  void ResolveIncludes(TiXmlElement* root, int*)
  {
    auto* controls = root->FirstChildElement("controls");
    if (controls && controls->FirstChildElement("include") && included)
      root->ReplaceChild(controls, *included->FirstChildElement("controls"));
  }
} context;
struct CServiceBroker
{
  static Context* GetGUI() { return &context; }
  static Context* GetSettingsComponent() { return &context; }
  static Context& GetAppComponents() { return context; }
};
namespace XFILE
{
struct CFile
{
  static bool Exists(const std::string& name)
  {
    return name == "DialogPlayerProcessInfoKodi.xml" && context.hasOriginal;
  }
};
}
struct CGUIWindow
{
  int m_xmlIncludeConditions{};
  Root m_windowXMLRootElement;
  Root Prepare(const Root& rootElement);
};
struct CGUIDialog : CGUIWindow
{
  struct Refresh
  {
    void Now() { events += 'R'; }
  } m_refresh;
  struct Property
  {
    std::string value{"DialogPlayerProcessInfo.xml"};
    std::string asString() const { return value; }
  } file;
  bool m_windowLoaded{true};
  bool reloaded{false};
  int loads{0};
  void Close() { events += 'X'; }
  bool OnAction(const CAction&) { events += 'B'; return false; }
  const Property& GetProperty(const char*) { return file; }
  void SetProperty(const char*, const std::string& value) { file.value = value; }
  void AllocResources(bool force) { reloaded = force; }
  bool Load(TiXmlElement* root) { ++loads; return root != nullptr; }
  // A window that opens says its letter, and is on the screen until the call returns.
  char letter{'?'};
  bool loadable{true};
  std::string opened;
  std::function<void()> onScreen;
  virtual ~CGUIDialog() = default;
  bool Initialize() const { return loadable; }
  void Open(bool loop, const std::string& param, const std::atomic<bool>* abandoned)
  {
    Open_Internal(loop, param, abandoned);
  }
  void Open() { Open_Internal(true, "", nullptr); }
  virtual void Open_Internal(bool, const std::string& param, const std::atomic<bool>*)
  {
    events += letter;
    opened = param;
    if (onScreen)
      onScreen();
  }
};
struct CGUIDialogPlayerProcessInfo : CGUIDialog
{
  bool m_showsHades{false};
  bool m_afterHades{false};
  static int WindowOfHades();
  void OpenAfterHades();
  void Open_Internal(bool bProcessRenderLoop,
                     const std::string& param,
                     const std::atomic<bool>* abandoned) override;
  void AllocResources(bool force);
  bool Load(TiXmlElement* root);
  bool OnAction(const CAction& action);
  static void ReadTemperaturesAhead(const TiXmlElement& root);
};
struct CGUIDialogHadesPlayerInfo : CGUIDialog
{
  bool Load(TiXmlElement* root);
  bool OnAction(const CAction& action);
};

#include <panel.inc>

int failures = 0;
void Check(bool ok, const char* message)
{
  failures += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", message);
}

bool Action(CGUIDialogPlayerProcessInfo& dialog, const TiXmlElement& source,
            std::string_view expected, bool info = true)
{
  dialog.m_windowXMLRootElement = std::make_unique<TiXmlElement>(source);
  const int loads = dialog.loads;
  if (!dialog.Load(dialog.Prepare(dialog.m_windowXMLRootElement).get()) || dialog.loads != loads + 1)
    return false;
  events.clear();
  return dialog.OnAction({info ? ACTION_PLAYER_PROCESS_INFO : 0}) == info && events == expected;
}

void Replace(TiXmlElement& root, const std::string& before, const std::string& after)
{
  TiXmlPrinter out;
  root.Accept(&out);
  std::string xml(out.CStr());
  const auto pos = xml.find(before);
  if (pos == std::string::npos)
    throw std::runtime_error(before);
  root = *Parse(xml.replace(pos, before.size(), after));
}

// What the resolver leaves of a card or a row of the panel (Includes_HadesPlayerInfo.xml): the label with its value,
// shown by its condition.
void Resolve(TiXmlElement& root)
{
  const auto escaped = [](const TiXmlElement& call, const char* name)
  {
    for (auto* p = call.FirstChildElement("param"); p; p = p->NextSiblingElement("param"))
    {
      const char* is = p->Attribute("name");
      const char* value = p->Attribute("value");
      if (is && value && std::string_view{is} == name)
        return std::string{value};
    }
    return std::string{};
  };
  const auto add = [](TiXmlElement& to, const char* tag, const std::string& text)
  {
    auto* e = new TiXmlElement(tag);
    e->LinkEndChild(new TiXmlText(text));
    to.LinkEndChild(e);
  };
  for (auto* c = root.FirstChildElement(); c;)
  {
    if (c->ValueStr() != "include" || !c->Attribute("content"))
    {
      Resolve(*c);
      c = c->NextSiblingElement();
      continue;
    }
    std::string value = escaped(*c, "value");
    if (value.empty())
      value = escaped(*c, "line1");
    const std::string visible = escaped(*c, "visible");
    TiXmlElement label("control");
    label.SetAttribute("type", "label");
    add(label, "label", value);
    if (!visible.empty())
      add(label, "visible", visible);
    c = root.ReplaceChild(c, label)->NextSiblingElement();
  }
}

void Navigation(const std::string& root)
{
  CGUIDialogPlayerProcessInfo dialog;
  const std::string skin = root + "/addons/skin.estuary/xml/";
  auto full = File(skin + "DialogPlayerProcessInfo.xml");
  auto original = File(skin + "DialogPlayerProcessInfoKodi.xml");
  auto other = File(root + "/system/hades/DialogHadesPlayerInfo.xml");
  auto indirect = Parse("<window><controls><include>Pages</include></controls></window>");
  auto badge = Parse("<window><controls><control type='label'>"
                     "<label>$INFO[Window(Home).Property(hades.sum.vbadge)]</label>"
                     "</control></controls></window>");

  // R refreshes the display, X closes the skin dialog, H opens Hades, B delegates.
  Check(full->Attribute("hadesplayerinfo") != nullptr, "Estuary says that it has the pages");
  Check(Action(dialog, *full, "RX"), "Estuary closes once");
  // From here on, a copy of its panel in another skin, which does not say it.
  full->RemoveAttribute("hadesplayerinfo");
  Resolve(*full);
  Resolve(*other);
  Check(Action(dialog, *full, "RX"), "a copy of Estuary's panel is told by its pages");
  Check(Action(dialog, *original, "RXH"), "the original Kodi dialog has a second page");
  Check(Action(dialog, *badge, "RXH"), "a badge keeps the second press");
  Check(Action(dialog, *Parse("<window><!-- Property(hades.dv.sent) --></window>"), "RXH"),
        "comments are inert");
  context.included = full.get();
  Check(Action(dialog, *indirect, "RX"), "an imported Estuary panel closes once");
  Check(dialog.m_windowXMLRootElement->FirstChildElement("controls")->FirstChildElement("include"),
        "an include leaves the cached copy intact");
  context.included = other.get();
  Check(Action(dialog, *indirect, "RX"), "imported standalone pages close once");
  context.included = badge.get();
  Check(Action(dialog, *indirect, "RXH"), "changing the include restores the second press");
  context.included = nullptr;
  Check(Action(dialog, *indirect, "RXH"), "an absent include cannot hide the panel");
  Check(Action(dialog, *Parse("<window hadesplayerinfo='full'/>"), "RX"),
        "a custom layout can declare full navigation");
  Check(!dialog.Load(nullptr) && !dialog.m_showsHades, "a failed load clears the previous decision");
  Check(Action(dialog, *Parse("<window hadesplayerinfo='unknown'/>"), "RXH"),
        "an unknown declaration keeps the panel available");
  auto partial = *full;
  partial.SetAttribute("hadesplayerinfo", "partial");
  Check(Action(dialog, partial, "RXH"), "a skin can opt out of legacy detection");
  auto hidden = *full;
  hidden.FirstChildElement("controls")->FirstChildElement("control")->LinkEndChild(
      new TiXmlElement(*Parse("<visible>false</visible>")));
  Check(Action(dialog, hidden, "RXH"), "a hidden panel keeps the second press");
  auto changed = *full;
  Replace(changed, "SetProperty(PlayerInfoDialogFocus,5555,Home)",
          "SetProperty(HadesPlayerInfoPage,5555,Home)");
  Check(Action(dialog, changed, "RXH"), "tabs from different layouts do not combine");
  changed = *full;
  Replace(changed, "<onfocus>SetProperty(PlayerInfoDialogFocus,5556,Home)",
          "<enable>false</enable><onfocus>SetProperty(PlayerInfoDialogFocus,5556,Home)");
  Check(Action(dialog, changed, "RXH"), "the overview needs an enabled tab");
  changed = *full;
  Replace(changed, "<visible>!String.IsEmpty(Window(Home).Property(hades.dv.lvhead))</visible>",
          "<visible>false</visible>");
  Replace(changed, "<visible>String.IsEmpty(Window(Home).Property(hades.dv.lvhead))</visible>",
          "<visible>false</visible>");
  Check(Action(dialog, changed, "RXH"), "the Dolby Vision page needs content");
  context.player.video = false;
  Check(Action(dialog, *badge, "RX"), "audio alone closes the dialog");
  context.player.video = true;
  context.playing = false;
  Check(Action(dialog, *original, "RX"), "playback can stop before the second press");
  context.playing = true;
  Check(Action(dialog, *badge, "RB", false), "other keys reach the base dialog");
  Check(Action(dialog, *full, "RX"), "returning to Estuary restores its own navigation");

  CGUIDialogHadesPlayerInfo standalone;
  events.clear();
  Check(standalone.OnAction({ACTION_PLAYER_PROCESS_INFO}) && events == "RX",
        "the next press closes the standalone dialog");
  events.clear();
  Check(!standalone.OnAction({0}) && events == "RB", "the standalone dialog delegates other keys");
}

void Preference()
{
  CGUIDialogPlayerProcessInfo dialog;
  context.original = true;
  dialog.AllocResources(false);
  Check(dialog.reloaded && dialog.file.value == "DialogPlayerProcessInfoKodi.xml",
        "the preference selects Kodi when the file is present");
  dialog.AllocResources(false);
  Check(!dialog.reloaded, "the same choice avoids another load");
  context.hasOriginal = false;
  dialog.AllocResources(false);
  Check(dialog.reloaded && dialog.file.value == "DialogPlayerProcessInfo.xml",
        "a skin without the alternate file keeps its own dialog");
  context.hasOriginal = true;
  context.original = false;
  dialog.AllocResources(true);
  Check(dialog.reloaded && dialog.file.value == "DialogPlayerProcessInfo.xml",
        "a forced skin reload still reloads");
}

// The pages of Hades with the first press (videoscreen.hadesplayerinfofirst). O and P are the
// windows that open, of the skin and of Hades: the rest is as in Navigation().
void HadesFirst(const std::string& root)
{
  CGUIDialogPlayerProcessInfo own;
  CGUIDialogHadesPlayerInfo hades;
  own.letter = 'O';
  hades.letter = 'P';
  context.own = &own;
  context.hades = &hades;
  auto with = File(root + "/addons/skin.estuary/xml/DialogPlayerProcessInfo.xml");
  auto without = Parse("<window><controls><control type='label'/></controls></window>");
  const auto load = [&](const TiXmlElement& source)
  {
    own.m_windowXMLRootElement = std::make_unique<TiXmlElement>(source);
    own.Load(own.Prepare(own.m_windowXMLRootElement).get());
  };
  const auto opens = [&](std::string_view expected)
  {
    events.clear();
    own.Open(true, "playback", nullptr);
    return events == expected;
  };
  const auto press = [&](CGUIDialog& dialog, std::string_view expected)
  {
    events.clear();
    const bool taken = &dialog == &own ? own.OnAction({ACTION_PLAYER_PROCESS_INFO})
                                       : hades.OnAction({ACTION_PLAYER_PROCESS_INFO});
    return taken && events == expected;
  };

  load(*without);
  Check(opens("O") && own.opened == "playback", "off, the skin's own opens first");
  Check(press(own, "RXH"), "off, the pages of Hades are the second press");
  Check(press(hades, "RX"), "off, the third press closes");
  Check(CGUIDialogPlayerProcessInfo::WindowOfHades() == WINDOW_DIALOG_HADES_PLAYER_INFO,
        "the pages of Hades are in their own window");

  context.first = true;
  own.opened.clear();
  Check(opens("P") && hades.opened == "playback" && own.opened.empty(),
        "on, the pages of Hades open first, on the page asked for");
  bool closes = false;
  own.onScreen = [&]
  {
    closes = events == "RXO" && press(own, "RX");
    events = "RXO";
  };
  Check(press(hades, "RXO") && closes, "on, the skin's own is the second press and the third closes");
  own.onScreen = nullptr;
  Check(opens("P"), "on, the next time starts with the pages of Hades again");
  hades.loadable = false;
  Check(opens("O"), "where the pages of Hades cannot load, the skin's own opens");
  hades.loadable = true;
  own.loadable = false;
  Check(press(hades, "RX"), "a skin's own that cannot load leaves the second press as a close");
  own.loadable = true;
  context.player.video = false;
  Check(opens("O"), "on, music keeps the skin's own");
  context.player.video = true;
  context.playing = false;
  Check(opens("O"), "on, nothing playing keeps the skin's own");
  context.playing = true;

  load(*with);
  Check(opens("O") && press(own, "RX"), "on, a skin that has the pages opens and closes as ever");
  Check(press(hades, "RX"), "on, that skin's pages are not opened twice");
  Check(CGUIDialogPlayerProcessInfo::WindowOfHades() == WINDOW_DIALOG_PLAYER_PROCESS_INFO,
        "a skin that has the pages shows them in its window");
  context.first = false;
  context.own = context.hades = nullptr;
}

void Temperatures()
{
  CGUIDialogPlayerProcessInfo dialog;
  auto labels = Parse("<window><controls><control type='label'>"
                      "<label>$INFO[System.cputEMPERature]$INFO[System.CpuTemperature]</label>"
                      "<onclick condition='!String.IsEmpty(System.GpuTemperature)'>Back</onclick>"
                      "</control></controls></window>");
  context.cpu = context.gpu = 0;
  context.included = labels.get();
  auto raw = Parse("<window><controls><include>Pages</include></controls></window>");
  Check(Action(dialog, *raw, "RXH") && context.cpu == 1 && context.gpu == 1,
        "included text and attributes request each temperature once");
  context.included = nullptr;
  CGUIDialogHadesPlayerInfo standalone;
  context.cpu = context.gpu = 0;
  Check(standalone.Load(labels.get()) && context.cpu == 1 && context.gpu == 1,
        "the standalone dialog also requests both readings once");
  context.cpu = context.gpu = 0;
  auto unused = Parse("<window><!-- System.CPUTemperature --><label>System.GPUTemperatur</label></window>");
  Check(standalone.Load(unused.get()) && !context.cpu && !context.gpu,
        "comments and incomplete names request no readings");
  auto gpu = Parse("<window><label>System.GpuTemperature</label></window>");
  Check(standalone.Load(gpu.get()) && !context.cpu && context.gpu == 1,
        "a GPU reading alone needs no CPU reading");
}
} // namespace

int main(int argc, char** argv)
{
  if (argc != 2)
    return 2;
  Navigation(argv[1]);
  Preference();
  HadesFirst(argv[1]);
  Temperatures();
  std::printf("PANEL %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
