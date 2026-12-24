/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */

// Use Kodi's load, unload, setting, reload and add-on persistence methods.
// The display, disk, dialog, profiles, settings notifications and timer are
// controlled here. In particular, special://profile follows the *current*
// profile, while each loaded skin owns its existing preferences.
#include "application/ApplicationSkinHandling.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <deque>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace std;
using namespace std::chrono_literals;

enum
{
  LOGERROR, LOGINFO, LOGDEBUG, LOGWARNING, LOGFATAL,
  GUI_MSG_SETFOCUS, GUI_MSG_LOAD_SKIN, GUI_MSG_NOTIFY_ALL, GUI_MSG_WINDOW_RESIZE,
  TMSG_EXECUTE_BUILT_IN, WINDOW_FULLSCREEN_VIDEO, WINDOW_FULLSCREEN_GAME, WINDOW_HOME,
  WINDOW_INVALID, WINDOW_SCREENSAVER, WINDOW_DIALOG_FULLSCREEN_INFO, WINDOW_STARTUP_ANIM,
  GUI_MSG_LOSTFOCUS, WINDOW_OPTIONS, DIR_FLAG_NO_FILE_DIRS
};

struct CLog
{
  static void Log(auto&&...) {}
};
struct StringUtils
{
  static bool EqualsNoCase(const string& a, const string& b) { return a == b; }
  static string Format(const string&, unsigned id) { return to_string(id); }
};
namespace URIUtils
{
string AddFileToFolder(const string& base, const string& leaf)
{
  return base + (base.ends_with('/') ? "" : "/") + leaf;
}
string AddFileToFolder(const string& base, const string& folder, const string& leaf)
{
  return AddFileToFolder(AddFileToFolder(base, folder), leaf);
}
string GetDirectory(const string& path) { return path.substr(0, path.rfind('/')); }
void RemoveExtension(string& path) { path = path.substr(0, path.rfind('.')); }
} // namespace URIUtils

namespace
{
int profile;
map<string, string> disk;
set<string> broken;
set<string> unavailable;
vector<string> announcements;
vector<string> history;
deque<string> queue;
int prompts, errors, starts, saves, pauses, flushes;
bool nested, video, paused;
int active;
bool removeOptions, refuseOptions, saveControl;
enum class Layout { SHARED, ABSENT, HIDDEN };
Layout layout;
function<void()> duringDialog;
} // namespace

struct CSpecialProtocol
{
  static string TranslatePath(const string& p)
  {
    if (!p.starts_with("special://profile/"))
      return p;
    return "/" + to_string(profile) + "/" + p.substr(18);
  }
};
struct CFile
{
  static bool Exists(const string& p) { return disk.contains(CSpecialProtocol::TranslatePath(p)); }
};
struct CFileUtils
{
  static bool Exists(const string& p) { return !p.empty() && !broken.contains(p); }
};
struct CXBMCTinyXML
{
  string content;
  bool LoadFile(const string& p)
  {
    content = disk.at(CSpecialProtocol::TranslatePath(p));
    return true;
  }
  bool SaveFile(const string& p)
  {
    ++saves;
    disk[CSpecialProtocol::TranslatePath(p)] = content;
    return true;
  }
};
struct CFileItem
{
  bool IsFolder() const { return true; }
  string GetLabel() const { return "1080i"; }
};
struct CFileItemList
{
  CFileItem item;
  int Size() const { return 1; }
  CFileItem* operator[](int) { return &item; }
};
struct CDirectory
{
  static bool Exists(const string&) { return true; }
  static bool Create(const string&) { return true; }
  static void GetDirectory(const string&, CFileItemList&, const char*, int) {}
};
struct RESOLUTION_INFO
{
  string strId{"16:9"};
};
struct closestRes
{
  explicit closestRes(const RESOLUTION_INFO&) {}
  bool operator()(const RESOLUTION_INFO&, const RESOLUTION_INFO&) const { return false; }
};

using SettingConstPtr = shared_ptr<const CSetting>;
struct StringSettingOption
{
  string label, value;
};
struct CUtil
{
  static void GetSkinThemes(vector<string>& names);
};
namespace ADDON
{
enum class AddonType { SKIN, OTHER };
enum class OnlyEnabled { CHOICE_YES, CHOICE_NO };
using AddonInstanceId = unsigned;
constexpr auto ADDON_SETTINGS_ID = 0u;
struct CAddonSettings
{
  CAddonSettings(auto&&, unsigned) {}
  void SetLoaded() {}
};
struct CSettingsData
{
  shared_ptr<CAddonSettings> m_addonSettings;
  string m_userSettingsPath, m_addonSettingsPath;
  bool m_hasUserSettings{false};
};
struct Info
{
  string Path() const { return "media"; }
};
struct CAddon : enable_shared_from_this<CAddon>
{
  string name;
  string localPreferences;
  AddonType m_type{AddonType::SKIN};
  map<unsigned, CSettingsData> m_settings;
  shared_ptr<Info> m_addonInfo{make_shared<Info>()};
  explicit CAddon(string id) : name(move(id)) {}
  string ID() const { return name; }
  string Path() const { return name; }
  string Profile() const { return "special://profile/addon_data/" + name + "/"; }
  bool InitSettings(unsigned);
  bool LoadUserSettings(unsigned id = 0);
  bool SaveSettings(unsigned id = 0);
  bool SettingsInitialized(unsigned id) const { return m_settings.contains(id); }
  bool FindInstanceSettings(unsigned id) const { return m_settings.contains(id); }
  bool HasSettingsToSave(unsigned) const { return !localPreferences.empty(); }
  auto GetSettings(unsigned id) { return m_settings.at(id).m_addonSettings; }
  bool SettingsFromXML(const CXBMCTinyXML& doc, bool, unsigned)
  {
    localPreferences = doc.content;
    return true;
  }
  bool SettingsToXML(CXBMCTinyXML& doc, unsigned) const
  {
    doc.content = localPreferences;
    return true;
  }
};
using AddonPtr = shared_ptr<CAddon>;

constexpr auto DELAY = 500ms;
struct CSkinSettingUpdateHandler
{
  CAddon& m_addon;
  mutex m_critical;
  struct
  {
    bool running{false};
    bool IsRunning() const { return running; }
    void Restart() {}
    void Start(chrono::milliseconds delay) { running = delay == 500ms; }
  } m_timer;
  explicit CSkinSettingUpdateHandler(CAddon& a) : m_addon(a) {}
  void TriggerSave();
  void OnTimeout();
};
struct CSkinInfo : CAddon
{
  CSkinSettingUpdateHandler timer{*this};
  vector<RESOLUTION_INFO> m_resolutions;
  string m_currentAspect;
  ptrdiff_t m_currentResolution{-1};
  explicit CSkinInfo(const string& id) : CAddon(id)
  {
    if (id != "skin.legacy")
      m_resolutions.emplace_back();
  }
  static void SettingOptionsSkinThemesFiller(const SettingConstPtr&, vector<StringSettingOption>&, string&);
  void LoadResolutions();
  void Start();
  bool HasSkinFile(const string&) const;
  bool TranslateResolution(const string& label, RESOLUTION_INFO&) { return label == "1080i"; }
  string GetSkinPath(const string& file) const
  {
    return m_resolutions.empty() ? "" : name + "/" + file;
  }
  struct VersionInfo
  {
    string asString() const { return "1"; }
  };
  VersionInfo Version() const { return {}; }
  void Unload() {}
  void LoadIncludes() {}
  void LoadTimers() {}
};
} // namespace ADDON

void CUtil::GetSkinThemes(vector<string>& names)
{
  if (history.empty() || history.back() != "skin.preview")
    names = {"curial", "flat", "night"};
}

struct CSetting
{
  string id, value, fallback;
  function<void(const CSetting&)> changed;
  const string& GetId() const { return id; }
  bool IsDefault() const { return value == fallback; }
  void Reset();
};
using SettingPtr = shared_ptr<CSetting>;
struct CSettingString : CSetting
{
  CSettingString(string key, string def)
  {
    id = move(key);
    value = fallback = move(def);
  }
  const string& GetDefault() const { return fallback; }
  const string& GetValue() const { return value; }
  bool SetValue(const string& next)
  {
    if (value != next)
    {
      value = next;
      changed(*this);
    }
    return true;
  }
};
void CSetting::Reset()
{
  static_cast<CSettingString*>(this)->SetValue(fallback);
}
struct CSettings
{
  static constexpr auto SETTING_LOOKANDFEEL_SKIN = "lookandfeel.skin";
  static constexpr auto SETTING_LOOKANDFEEL_SKINTHEME = "lookandfeel.skintheme";
  static constexpr auto SETTING_LOOKANDFEEL_SKINCOLORS = "lookandfeel.skincolors";
  static constexpr auto SETTING_LOOKANDFEEL_FONT = "lookandfeel.font";
  static constexpr auto SETTING_LOOKANDFEEL_SKINZOOM = "lookandfeel.skinzoom";
  static constexpr auto SETTING_LOOKANDFEEL_STARTUPWINDOW = "lookandfeel.startupwindow";
  static constexpr auto SETTING_LOCALE_LANGUAGE = "locale.language";
  map<string, shared_ptr<CSettingString>> entries;
  CSettings()
  {
    for (const auto& [key, value] : map<string,string>{
             {SETTING_LOOKANDFEEL_SKIN, "skin.estuary"}, {SETTING_LOOKANDFEEL_SKINTHEME, "SKINDEFAULT"},
             {SETTING_LOOKANDFEEL_SKINCOLORS, "SKINDEFAULT"}, {SETTING_LOOKANDFEEL_FONT, "Default"},
             {SETTING_LOOKANDFEEL_STARTUPWINDOW, "10000"}, {SETTING_LOCALE_LANGUAGE, "en_gb"}})
    {
      auto item = make_shared<CSettingString>(key, value);
      item->changed = [this](const CSetting& change) { Notify(change); };
      entries.emplace(key, item);
    }
  }
  SettingPtr GetSetting(const string& id) { return entries.at(id); }
  string GetString(const string& id) const { return entries.at(id)->value; }
  int GetInt(const string& id) const { return stoi(GetString(id)); }
  bool SetString(const string& id, const string& val) { return entries.at(id)->SetValue(val); }
  bool SetInt(const string& id, int val) { return SetString(id, to_string(val)); }
  void Notify(const CSetting&);
};
using S = CSettings;
struct CProfileManager
{
  int GetCurrentProfileId() const { return profile; }
};
struct SettingsComponent
{
  shared_ptr<CSettings> current;
  auto GetSettings() { return current; }
  auto GetProfileManager() { return make_shared<CProfileManager>(); }
} settingsComponent;
struct CGUIMessage
{
  int type, id;
  CGUIMessage(int event, int, int control, int = 0) : type(event), id(control) {}
  int GetControlId() const { return id; }
};
struct CGUIControl
{
  int numberId{};
  bool enabled{true}, focused{};
  explicit CGUIControl(int number = 0) : numberId(number) {}
  virtual ~CGUIControl() = default;
  int GetID() const { return numberId; }
  virtual bool CanFocus() const { return enabled; }
  virtual bool OnMessage(CGUIMessage& msg)
  {
    focused = msg.type == GUI_MSG_SETFOCUS && CanFocus();
    return focused;
  }
};
struct CGUIControlGroup : CGUIControl
{
  vector<CGUIControl*> m_children;
  CGUIControl* GetFirstFocusableControl(int id);
  CGUIControl* GetFocusedControl() const
  {
    for (auto child : m_children)
      if (child->focused)
        return child;
    return nullptr;
  }
  CGUIControl* GetControl(int number) const
  {
    for (auto child : m_children)
      if (child->numberId == number)
        return child;
    return nullptr;
  }
};
struct CGUIWindow : CGUIControlGroup
{
  CGUIControl primary{100}, extra{200};
  void Build(int window, bool original = false)
  {
    numberId = window;
    m_children = {&primary};
    if (original || layout != Layout::ABSENT)
      m_children.emplace_back(&extra);
    primary.focused = !original;
    extra.focused = original;
    extra.enabled = original || layout != Layout::HIDDEN;
  }
  int GetFocusedControlID() const
  {
    auto control = GetFocusedControl();
    return control ? control->GetID() : 0;
  }
  bool CanBeActivated() const { return numberId != WINDOW_OPTIONS || !refuseOptions; }
  bool opened{false};
  bool IsWindowOpen() const { return opened; }
  bool HasSaveLastControl() const { return saveControl; }
  bool OnMessage(CGUIMessage&) override;
};
struct CGUIDialogFullScreenInfo {};
struct WindowManager
{
  CGUIWindow window;
  bool removed{false}, opened{false};
  bool IsNested() const { return nested; }
  int GetActiveWindow() const { return active; }
  CGUIWindow* GetWindow(int w)
  {
    if (w == WINDOW_INVALID || (w == WINDOW_OPTIONS && removed))
      return nullptr;
    window.numberId = w;
    return &window;
  }
  void ActivateWindow(int w)
  {
    auto target = GetWindow(w);
    if (!target || !target->CanBeActivated())
      return;
    if (w == WINDOW_STARTUP_ANIM)
      ++starts;
    active = w;
    opened = window.opened = true;
    window.Build(w);
  }
  void SendMessage(CGUIMessage&) {}
  void SendThreadMessage(CGUIMessage&) {}
  void AddMsgTarget(auto*) {}
  void SetCallback(auto&) {}
  void Add(CGUIDialogFullScreenInfo* info) { delete info; }
  void Delete(int) {}
  void Initialize() {}
  void DeInitialize()
  {
    opened = window.opened = false;
    if (removeOptions && active == WINDOW_OPTIONS)
    {
      removed = true;
      active = WINDOW_HOME;
    }
  }
};
struct Manager
{
  void Load() {}
  void Load(const string&) {}
  void Clear() {}
  void Enable(bool) {}
  void Initialize() {}
  void Deinitialize() {}
  void Cleanup() {}
  void CleanupUnusedImages(bool) {}
};
using CTextureCache = Manager;
struct GUIFontManager : Manager
{
  void LoadFonts(const string&) {}
} g_fontManager;
struct CGUIComponent
{
  WindowManager wm;
  Manager m;
  shared_ptr<ADDON::CSkinInfo> skin;
  auto GetSkinInfo() const { return skin; }
  void SetSkinInfo(shared_ptr<ADDON::CSkinInfo> next)
  {
    skin = move(next);
    history.push_back(skin->ID());
  }
  void UnloadSkin() { skin.reset(); }
  WindowManager& GetWindowManager() { return wm; }
  Manager& GetColorManager() { return m; }
  Manager& GetTextureCallbackManager() { return m; }
  Manager& GetStereoscopicsManager() { return m; }
  Manager& GetAudioManager() { return m; }
  Manager& GetTextureManager() { return m; }
  Manager& GetLargeTextureManager() { return m; }
  Manager& GetInfoManager() { return m; }
} display;
struct CApplicationPlayer
{
  bool IsPlayingVideo() const { return video; }
  bool IsPausedPlayback() const { return paused; }
  void Pause() { paused = !paused; ++pauses; }
  void FlushRenderer() { ++flushes; }
};
struct CApplicationPowerHandling
{
  bool IsInScreenSaver() const { return false; }
  void WakeUpScreenSaverAndDPMS() {}
};
struct Components
{
  shared_ptr<CApplicationSkinHandling> GetSkinHandling();
  template<class T>
  auto GetComponent()
  {
    if constexpr (is_same_v<T, CApplicationSkinHandling>)
      return GetSkinHandling();
    else
      return make_shared<T>();
  }
} services;
struct GfxContext : recursive_mutex
{
  void SetMediaDir(const string&) {}
  RESOLUTION_INFO GetResInfo() const { return {}; }
};
struct WinSystem
{
  GfxContext gfx;
  GfxContext& GetGfxContext() { return gfx; }
} win;
struct CURL { explicit CURL(const string&) {} };
struct DirectoryCache
{
  void ClearSubPaths(CURL) {}
} g_directoryCache;
struct CSkinSettings
{
  static auto& GetInstance() { static CSkinSettings s; return s; }
  void MigrateSettings(const auto&) {}
};
struct AddonManager
{
  bool GetAddon(const string& id, ADDON::AddonPtr& result, ADDON::AddonType, ADDON::OnlyEnabled)
  {
    if (unavailable.contains(id))
      return false;
    result = make_shared<ADDON::CSkinInfo>(id);
    return true;
  }
  void ReloadSettings(const string&, unsigned) {}
} addons;
struct Resources
{
  Resources& GetLocalizeStrings() { return *this; }
  string Get(int) const { return {}; }
  void ClearAddonStrings(const string&) {}
  void LoadAddonStrings(const string&, const string&, const string&) {}
} resources;
namespace ANNOUNCEMENT { enum { GUI }; }
struct Announcer
{
  void Announce(int, const string& text) { announcements.push_back(text); }
} announcer;
struct CGUIDialogKaiToast
{
  enum { Error };
  static void QueueNotification(int, const string&, const string&) { ++errors; }
};
struct CVariant { CVariant() = default; CVariant(int) {} CVariant(const char*) {} };
namespace KODI::MESSAGING::HELPERS
{
enum class DialogResponse { CHOICE_CANCELLED, CHOICE_YES, CHOICE_NO, CHOICE_CUSTOM };
struct DialogYesNoMessage
{
  CVariant heading, text, noLabel, yesLabel, customLabel;
  uint32_t autoclose{0};
};
} // namespace KODI::MESSAGING::HELPERS
enum { TMSG_GUI_DIALOG_YESNO };
struct CGUIDialogYesNo
{
  enum DialogResult { DIALOG_RESULT_CANCEL = -1, DIALOG_RESULT_NO, DIALOG_RESULT_YES, DIALOG_RESULT_CUSTOM };
  bool m_bCanceled{}, m_bCustom{}, confirmed{}, expired{}, declined{};
  bool IsConfirmed() const { return confirmed; }
  DialogResult GetResult() const;
} answer;
struct Messenger
{
  int SendMsg(int type, int, int, void* payload)
  {
    const auto& options = *static_cast<KODI::MESSAGING::HELPERS::DialogYesNoMessage*>(payload);
    if (type != TMSG_GUI_DIALOG_YESNO || options.autoclose != 10000)
      throw logic_error("confirmation timeout");
    ++prompts;
    if (auto callback = exchange(duringDialog, {}))
      callback();
    return answer.GetResult();
  }
  void PostMsg(int, int, int, nullptr_t, const string& cmd) { queue.push_back(cmd); }
} messenger;
struct CServiceBroker
{
  static auto GetGUI() { return &display; }
  static auto& GetAddonMgr() { return addons; }
  static auto& GetAppComponents() { return services; }
  static auto GetWinSystem() { return &win; }
  static auto GetSettingsComponent() { return &settingsComponent; }
  static auto GetAnnouncementManager() { return &announcer; }
  static auto& GetResourcesComponent() { return resources; }
  static auto GetTextureCache() { return make_shared<CTextureCache>(); }
  static auto& GetPlaylistPlayer() { return services; }
  static auto GetAppMessenger() { return &messenger; }
};
class IMsgTargetCallback {};
class IWindowManagerCallback {};
bool CApplicationSkinHandling::LoadCustomWindows() { return true; }
struct TestHandling : CApplicationSkinHandling
{
  using CApplicationSkinHandling::CApplicationSkinHandling;
  using CApplicationSkinHandling::ProcessPendingSkinReload;
};
struct CApplication
{
  bool init{false};
  IWindowManagerCallback cb;
  shared_ptr<TestHandling> handling{make_shared<TestHandling>(nullptr, &cb, init)};
  template<class T> auto GetComponent() { return handling; }
  void SetLoggingIn(bool);
};
#include "skin_choice.inc"

namespace
{
unique_ptr<CApplication> app;
auto current() { return settingsComponent.current; }
string selected() { return current()->GetString(S::SETTING_LOOKANDFEEL_SKIN); }
string key(int user, const string& id)
{
  return "/" + to_string(user) + "/addon_data/" + id + "/settings.xml";
}
void choose(const string& id) { current()->SetString(S::SETTING_LOOKANDFEEL_SKIN, id); }
bool shows(const string& id)
{
  return display.skin && display.skin->ID() == id && selected() == id;
}
struct Style
{
  string theme, color, font;
  bool operator==(const Style&) const = default;
};
const Style first{"curial", "maroon", "Arial"};
const Style second{"flat", "teal", "Default"};
const Style defaults{"SKINDEFAULT", "SKINDEFAULT", "Default"};
Style style()
{
  return {current()->GetString(S::SETTING_LOOKANDFEEL_SKINTHEME),
          current()->GetString(S::SETTING_LOOKANDFEEL_SKINCOLORS),
          current()->GetString(S::SETTING_LOOKANDFEEL_FONT)};
}
void readValues(const string& id, const Style& saved)
{
  // No callbacks while CSettingsManager loads a profile.
  auto& entries = current()->entries;
  entries.at(S::SETTING_LOOKANDFEEL_SKIN)->value = id;
  entries.at(S::SETTING_LOOKANDFEEL_SKINTHEME)->value = saved.theme;
  entries.at(S::SETTING_LOOKANDFEEL_SKINCOLORS)->value = saved.color;
  entries.at(S::SETTING_LOOKANDFEEL_FONT)->value = saved.font;
  entries.at(S::SETTING_LOOKANDFEEL_STARTUPWINDOW)->value = "10025";
}
void start(const string& id = "skin.estuary", const Style& saved = first)
{
  app = make_unique<CApplication>();
  settingsComponent.current = make_shared<S>();
  profile = 0;
  display.skin.reset();
  disk.clear();
  broken.clear();
  unavailable.clear();
  history.clear();
  announcements.clear();
  queue.clear();
  active = WINDOW_HOME;
  display.wm.removed = false;
  removeOptions = refuseOptions = false;
  saveControl = true;
  layout = Layout::SHARED;
  nested = video = paused = false;
  answer = {};
  duringDialog = {};
  prompts = errors = starts = saves = pauses = flushes = 0;
  readValues(id, saved);
  disk[key(0, id)] = "alpha";
  if (!app->handling->LoadSkin(id))
    throw logic_error("fixture did not start");
}
void switchProfile(int next, const string& id, const Style& saved)
{
  // CProfileManager::LoadProfile saves the previous skin before the mapping
  // changes. SetLoggingIn then protects the second profile during the reload.
  if (display.skin)
    display.skin->SaveSettings();
  profile = next;
  readValues(id, saved);
  app->SetLoggingIn(true);
  queue.push_back("ReloadSkin");
}
void drain()
{
  for (int steps = 0; !queue.empty(); ++steps)
  {
    if (steps == 8)
      throw logic_error("reload loop");
    const auto msg = queue.front();
    queue.pop_front();
    if (msg != "ReloadSkin" && msg != "ReloadSkin(confirm)")
      throw logic_error("unknown message");
    app->handling->ReloadSkin(msg == "ReloadSkin(confirm)");
  }
}
int total, failures;
void check(const char* label, bool ok)
{
  ++total;
  failures += !ok;
  cout << (ok ? "ok: " : "FAIL: ") << label << '\n';
}
} // namespace

shared_ptr<CApplicationSkinHandling> Components::GetSkinHandling() { return app->handling; }

void CSettings::Notify(const CSetting& change)
{
  app->handling->OnSettingChanged(change);
  // The manager updates dependent options *after* the callback. The preview
  // offers only its own defaults. Retain the real ordering on the way back.
  if (change.GetId() != SETTING_LOOKANDFEEL_SKIN || !display.skin)
    return;
  auto theme = entries.at(SETTING_LOOKANDFEEL_SKINTHEME);
  vector<StringSettingOption> list;
  auto best = theme->GetValue();
  ADDON::CSkinInfo::SettingOptionsSkinThemesFiller(theme, list, best);
  if (best != theme->GetValue())
    theme->SetValue(best);
  if (display.skin->ID() == "skin.preview")
  {
    entries.at(SETTING_LOOKANDFEEL_SKINCOLORS)->Reset();
    entries.at(SETTING_LOOKANDFEEL_FONT)->Reset();
  }
}

void options(Layout next)
{
  active = WINDOW_OPTIONS;
  layout = next;
  display.wm.window.Build(WINDOW_OPTIONS, true);
}

void dispatchOne()
{
  if (queue.empty() || (queue.front() != "ReloadSkin" && queue.front() != "ReloadSkin(confirm)"))
    throw logic_error("expected a pending reload");
  const bool confirm = queue.front() == "ReloadSkin(confirm)";
  queue.pop_front();
  ReloadSkin({confirm ? "confirm" : ""});
}

int main()
{
  start();
  answer.declined = true;
  choose("skin.preview");
  drain();
  check("reject returns to the previous skin", shows("skin.estuary") && prompts == 1 && !starts);
  check("reject restores the theme", style().theme == first.theme);
  check("reject restores the color", style().color == first.color);
  check("reject restores the font", style().font == first.font);
  check("reject restores the settings of that skin", display.skin && display.skin->localPreferences == "alpha");
  check("reject reloads just twice", history == vector<string>{"skin.estuary", "skin.preview", "skin.estuary"});
  check("reject pairs the unload notifications", announcements == vector<string>{
      "OnSkinUnloading", "OnSkinLoaded", "OnSkinUnloading", "OnSkinLoaded"});

  start("skin.previous");
  answer.m_bCanceled = true;
  choose("skin.preview");
  drain();
  check("back keeps a non-default skin and all its overrides",
        shows("skin.previous") && style() == first && prompts == 1 && !starts);

  start("skin.previous", second);
  answer.expired = true;
  choose("skin.preview");
  drain();
  check("timeout keeps overrides without a second prompt",
        shows("skin.previous") && style() == second && prompts == 1 && !starts);

  start();
  answer.confirmed = true;
  disk[key(0, "skin.preview")] = "beta";
  choose("skin.preview");
  drain();
  check("yes selects the preview with its own defaults",
        shows("skin.preview") && style() == defaults && prompts == 1 && starts == 1);
  check("yes keeps the preview settings and original settings separate",
        display.skin && display.skin->localPreferences == "beta" && disk[key(0, "skin.estuary")] == "alpha");
  check("yes leaves the startup preference alone",
        current()->GetInt(S::SETTING_LOOKANDFEEL_STARTUPWINDOW) == 10025);
  check("yes loads exactly one new skin", history.size() == 2);
  current()->SetString(S::SETTING_LOOKANDFEEL_SKINTHEME, "night.xbt");
  drain();
  check("a later theme change still updates its color and font",
        style() == Style{"night.xbt", "night", "night"} && prompts == 1);
  app->handling->ReloadSkin(false);
  check("plain reload preserves explicit values",
        style() == Style{"night.xbt", "night", "night"} && prompts == 1);

  start();
  nested = true;
  answer.expired = true;
  choose("skin.preview");
  drain();
  app->handling->ReloadSkin(false);
  app->handling->ProcessPendingSkinReload();
  check("a nested loop does not destroy the window", display.skin && display.skin->ID() == "skin.estuary" &&
        history.size() == 1 && !prompts);
  nested = false;
  app->handling->ProcessPendingSkinReload();
  drain();
  check("the deferred preview retains the original values", prompts == 1 && shows("skin.estuary") &&
        style() == first);

  start("skin.previous");
  unavailable.insert("skin.missing");
  choose("skin.missing");
  drain();
  check("an unavailable candidate does not select Estuary", shows("skin.previous") && !prompts && errors == 1);
  check("an unavailable candidate keeps the previous values", style() == first);
  check("a failed load tells the listeners", count(announcements.begin(), announcements.end(),
        "OnSkinLoadFailed") == 1);

  start("skin.previous");
  broken.insert("skin.broken/Home.xml");
  video = true;
  active = WINDOW_FULLSCREEN_VIDEO;
  choose("skin.broken");
  drain();
  check("missing Home keeps the interface usable", shows("skin.previous") && !prompts && errors == 1);
  check("missing Home keeps color theme and font", style() == first);
  check("missing Home returns to playing video", !paused && active == WINDOW_FULLSCREEN_VIDEO);
  check("the failed candidate never reached the screen",
        find(history.begin(), history.end(), "skin.broken") == history.end());

  start("skin.previous");
  broken.insert("skin.broken/Home.xml");
  video = true;
  active = WINDOW_FULLSCREEN_VIDEO;
  const bool failed = !app->handling->LoadSkin("skin.broken");
  check("missing Home is detected before touching the player",
        failed && !pauses && !flushes && !paused && active == WINDOW_FULLSCREEN_VIDEO);
  check("missing Home is detected before unloading the previous skin", failed && shows("skin.previous") && !saves);

  start();
  answer.confirmed = true;
  choose("skin.legacy");
  drain();
  check("skins with only a legacy resolution directory load", shows("skin.legacy") && prompts == 1 &&
        display.skin->m_currentResolution == 0);

  start();
  choose("skin.preview");
  choose("skin.estuary");
  drain();
  check("changing back before dispatch keeps the original style", shows("skin.estuary") && style() == first);

  start("skin.previous");
  choose("skin.preview");
  queue.push_front("ReloadSkin");
  drain();
  check("a plain reload ahead of the preview cannot accept it",
        shows("skin.previous") && style() == first && prompts == 1);

  start();
  disk[key(1, "skin.estuary")] = "bravo";
  switchProfile(1, "skin.estuary", second);
  drain();
  check("login loads the second profile intact",
        shows("skin.estuary") && style() == second && display.skin->localPreferences == "bravo" && !prompts);
  answer.m_bCanceled = true;
  choose("skin.preview");
  drain();
  check("back returns to the second profile values", shows("skin.estuary") && style() == second &&
        display.skin->localPreferences == "bravo" && prompts == 1);
  switchProfile(0, "skin.estuary", first);
  drain();
  check("return to the first profile keeps its data", shows("skin.estuary") && style() == first &&
        display.skin->localPreferences == "alpha" && disk[key(1, "skin.estuary")] == "bravo");

  start();
  choose("skin.preview");
  switchProfile(1, "skin.other", second);
  drain();
  check("a pending preview must not ask for a different profile", !prompts && shows("skin.other") &&
        style() == second);

  start();
  disk[key(1, "skin.preview")] = "bravo";
  duringDialog = [] { switchProfile(1, "skin.preview", second); };
  choose("skin.preview");
  drain();
  check("a stale no must not revert the new profile even for the same candidate",
        shows("skin.preview") && style() == second && display.skin->localPreferences == "bravo");

  start();
  answer.confirmed = true;
  duringDialog = [] { switchProfile(1, "skin.other", second); };
  choose("skin.preview");
  drain();
  check("a stale yes must not start another profile", shows("skin.other") && style() == second && !starts);

  start();
  auto previous = display.skin;
  previous->localPreferences = "alpha edited";
  previous->timer.TriggerSave();
  disk[key(1, "skin.estuary")] = "bravo";
  switchProfile(1, "skin.estuary", second);
  check("profile switch has a pending 500 ms save", previous->timer.m_timer.running &&
        disk[key(0, "skin.estuary")] == "alpha edited");
  // Finish the old timer between the profile remap and the message that reloads the skin.
  previous->timer.OnTimeout();
  check("a late skin save cannot overwrite another profile", disk[key(1, "skin.estuary")] == "bravo");
  drain();
  check("the second profile reads its original settings", display.skin && display.skin->localPreferences == "bravo");

  start();
  const Style legacy{"curial.xbt", "maroon", "Arial"};
  start("skin.estuary", legacy);
  answer.m_bCanceled = true;
  choose("skin.preview");
  drain();
  check("legacy theme normalization cannot discard color and font",
        shows("skin.estuary") && style() == legacy && prompts == 1);

  start("skin.previous");
  duringDialog = [] { unavailable.insert("skin.previous"); };
  choose("skin.preview");
  drain();
  check("if the original disappears the default can still load",
        shows("skin.estuary") && style() == defaults && prompts == 1 && errors == 1);

  start("skin.previous");
  unavailable.insert("skin.estuary");
  choose("skin.estuary");
  drain();
  check("a broken default does not replace a working skin",
        shows("skin.previous") && style() == first && prompts == 0 && errors == 1);

  start("skin.previous");
  answer.confirmed = true;
  choose("skin.preview");
  choose("skin.other");
  drain();
  check("only the last queued choice is offered", shows("skin.other") && prompts == 1 &&
        starts == 1 && find(history.begin(), history.end(), "skin.preview") == history.end());

  start("skin.previous");
  app->init = true;
  app->handling->ReloadSkin(true);
  app->init = false;
  check("initialization cannot show a preview", prompts == 0 && history.size() == 1 &&
        style() == first && shows("skin.previous"));

  start();
  auto other = make_shared<ADDON::CAddon>("service.example");
  other->m_type = ADDON::AddonType::OTHER;
  other->InitSettings(0);
  check("other add-ons keep their profile paths", other->m_settings.at(0).m_userSettingsPath ==
        "special://profile/addon_data/service.example/settings.xml");


  start();
  ReloadSkin({"confirm"});
  drain();
  check("explicit no on the same id keeps the settings", shows("skin.estuary") &&
        style() == first && prompts == 1 && !starts && history.size() == 2);
  answer.confirmed = true;
  ReloadSkin({"confirm"});
  drain();
  check("the next explicit yes is independent", shows("skin.estuary") && style() == first &&
        prompts == 2 && starts == 1 && history.size() == 3);

  start();
  nested = true;
  ReloadSkin({"confirm"});
  ReloadSkin({"confirm"});
  ReloadSkin({});
  nested = false;
  app->handling->ProcessPendingSkinReload();
  check("nested explicit requests coalesce without losing confirmation",
        shows("skin.estuary") && style() == first && prompts == 1 && history.size() == 2);

  start("skin.previous");
  choose("skin.preview");
  ReloadSkin({"confirm"});
  drain();
  check("explicit confirm ahead of a pending choice uses its snapshot once",
        shows("skin.previous") && style() == first && prompts == 1 && !starts);

  start("skin.previous");
  readValues("skin.other", defaults);
  ReloadSkin({"confirm"});
  drain();
  check("explicit rejection without a callback restores the active id",
        shows("skin.previous") && prompts == 1 && !starts);

  start("skin.previous");
  choose("skin.preview");
  choose("skin.preview");
  drain();
  check("two equal writes ask once and restore the original preferences",
        shows("skin.previous") && style() == first && prompts == 1 && history.size() == 3);
  answer.confirmed = true;
  choose("skin.preview");
  drain();
  check("a repeated id can be accepted after rejection", shows("skin.preview") &&
        style() == defaults && prompts == 2 && starts == 1);

  start("skin.previous");
  choose("skin.preview");
  choose("skin.other");
  choose("skin.preview");
  drain();
  check("switching twice back to the last id before dispatch keeps the first snapshot",
        shows("skin.previous") && style() == first && prompts == 1 && history.size() == 3);

  start("skin.previous");
  choose("skin.preview");
  switchProfile(1, "skin.preview", second);
  drain();
  check("same target in a new profile is not an outstanding choice",
        shows("skin.preview") && style() == second && !prompts && !starts);
  start("skin.previous");
  choose("skin.preview");
  switchProfile(1, "skin.preview", second);
  answer.confirmed = true;
  ReloadSkin({"confirm"});
  drain();
  check("a queued explicit confirm cannot approve another profile",
        shows("skin.preview") && style() == second && !prompts && !starts);
  start("skin.previous");
  nested = true;
  choose("skin.preview");
  drain();
  ReloadSkin({"confirm"});
  switchProfile(1, "skin.previous", second);
  nested = false;
  drain();
  app->handling->ProcessPendingSkinReload();
  check("a deferred confirm expires on a profile change even after the plain reload",
        shows("skin.previous") && style() == second && !prompts && !starts);

  start("skin.previous");
  duringDialog = [] { broken.insert("skin.previous/Home.xml"); };
  choose("skin.preview");
  drain();
  check("if the previous Home disappears the default loads with its own style",
        shows("skin.estuary") && style() == defaults && prompts == 1 && errors == 1 &&
        display.wm.opened && active == WINDOW_HOME);

  start();
  duringDialog = [] { broken.insert("skin.estuary/Home.xml"); };
  choose("skin.preview");
  drain();
  check("a missing default Home on return leaves a working screen and reports the failure",
        display.skin && display.skin->ID() == "skin.preview" && display.wm.opened &&
        active == WINDOW_HOME && prompts == 1 && errors == 1 && queue.empty());

  start("skin.previous");
  duringDialog = [] {
    broken.insert("skin.previous/Home.xml");
    broken.insert("skin.estuary/Home.xml");
  };
  choose("skin.preview");
  drain();
  check("losing both return paths leaves the visible controls usable and no reload loop",
        display.skin && display.skin->ID() == "skin.preview" && display.wm.opened &&
        active == WINDOW_HOME && prompts == 1 && errors == 2 && queue.empty());

  start();
  options(Layout::SHARED);
  ReloadSkin({});
  check("the same available control still gets the focus",
        active == WINDOW_OPTIONS && display.wm.opened && display.wm.window.GetFocusedControlID() == 200);
  start();
  options(Layout::SHARED);
  saveControl = false;
  ReloadSkin({});
  check("an unconditional default still wins",
        active == WINDOW_OPTIONS && display.wm.opened && display.wm.window.GetFocusedControlID() == 100);

  start();
  options(Layout::ABSENT);
  ReloadSkin({});
  check("a missing control never strips focus from the destination default",
        active == WINDOW_OPTIONS && display.wm.opened && display.wm.window.GetFocusedControlID() == 100);
  start();
  options(Layout::HIDDEN);
  ReloadSkin({});
  check("a disabled control never strips focus from the destination default",
        active == WINDOW_OPTIONS && display.wm.opened && display.wm.window.GetFocusedControlID() == 100);
  start();
  options(Layout::ABSENT);
  choose("skin.preview");
  drain();
  check("cancelling an appearance with different controls keeps a usable focus",
        shows("skin.estuary") && prompts == 1 && active == WINDOW_OPTIONS && display.wm.opened &&
        display.wm.window.GetFocusedControlID() == 100);

  start();
  options(Layout::SHARED);
  removeOptions = true;
  ReloadSkin({});
  check("a vanished custom window opens Home even when history still names Home",
        display.wm.opened && active == WINDOW_HOME && display.wm.window.GetFocusedControlID() == 100);
  start();
  options(Layout::SHARED);
  refuseOptions = true;
  ReloadSkin({});
  check("an unavailable destination opens Home with its own focus",
        display.wm.opened && active == WINDOW_HOME && display.wm.window.GetFocusedControlID() == 100);

  start("skin.previous");
  choose("skin.preview");
  dispatchOne();
  choose("skin.preview");
  drain();
  check("a second preview of the same id before return still needs consent",
        shows("skin.previous") && prompts == 2 && !starts && style() == first);

  start("skin.previous");
  choose("skin.preview");
  dispatchOne();
  answer.confirmed = true;
  choose("skin.preview");
  drain();
  check("a second preview before return uses the accepted skin defaults",
        shows("skin.preview") && prompts == 2 && starts == 1 && style() == defaults);

  start("skin.previous");
  duringDialog = [] { choose("skin.other"); };
  choose("skin.preview");
  drain();
  check("a newer rejected choice does not adopt an unconfirmed preview",
        shows("skin.previous") && prompts == 2 && !starts && style() == first);
  start("skin.previous");
  duringDialog = [] { choose("skin.other"); choose("skin.preview"); };
  choose("skin.preview");
  drain();
  check("returning to the pending id within the dialog still needs consent",
        shows("skin.previous") && prompts == 2 && !starts && style() == first);
  start("skin.previous");
  choose("skin.preview");
  dispatchOne();
  switchProfile(1, "skin.preview", second);
  drain();
  check("a new profile before return is not a second preview",
        shows("skin.preview") && prompts == 1 && !starts && style() == second);

  start("skin.previous");
  options(Layout::SHARED);
  choose("skin.preview");
  dispatchOne();
  choose("skin.other");
  drain();
  check("a distinct preview before return restores the last accepted appearance and focus",
        shows("skin.previous") && prompts == 2 && !starts && style() == first &&
        display.wm.opened && display.wm.window.GetFocusedControlID() == 200);
  cout << "SKIN CHOICE " << (failures ? "FAILED" : "PASSED") << " (" << failures << " failed)\n";
  return failures ? 1 : 0;
}
