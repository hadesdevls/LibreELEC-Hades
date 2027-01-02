/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */

// Use Kodi's load, unload, setting, reload and add-on persistence methods.
// The display, disk, dialog, profiles, settings notifications and timer are
// controlled here. Profile loading and final window selection come from Kodi.
// In particular, special://profile follows the *current*
// profile, while each loaded skin owns its existing preferences.
#include "application/ApplicationSkinHandling.h"

// The equalizer of each account: the profile that is loaded when it starts,
// and what still plays when it stops.
namespace AE::SOUND
{
void EnterProfile();
void LeaveProfile();
} // namespace AE::SOUND

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <iostream>
#include "threads/SingleLock.h"

#include <latch>
#include <thread>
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
  GUI_MSG_LOSTFOCUS, WINDOW_OPTIONS, DIR_FLAG_NO_FILE_DIRS, GUI_MSG_WINDOW_RESET,
  GUI_MSG_UI_READY, WINDOW_SETTINGS_PROFILES, WINDOW_SETTINGS_INTERFACE, WINDOW_SPLASH,
  WINDOW_LOGIN_SCREEN, ACTION_NAV_BACK, ACTION_BUILT_IN_FUNCTION, ACTION_GESTURE_BEGIN,
  ACTION_GESTURE_END, ACTION_GESTURE_ABORT, TMSG_GUI_ACTION, TMSG_LOADPROFILE, ANIM_TYPE_WINDOW_CLOSE
};

struct CLog
{
  static void Log(auto&&...) {}
  static void LogF(auto&&...) {}
};
struct StringUtils
{
  static void ToLower(string& value)
  {
    for (char& c : value)
      if (c >= 'A' && c <= 'Z')
        c += 'a' - 'A';
  }
  static bool EqualsNoCase(string a, string b)
  {
    ToLower(a);
    ToLower(b);
    return a == b;
  }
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
unsigned ready, started, databaseOpened, loaded, mapped;
bool settingsOk, databaseOk, languageOk;
bool allowSettings, openSettings, focusSettings;
function<void()> duringServices, duringClose, duringDelete, duringCleanup;
function<void()> duringActivation, duringTimerStop, duringReinit;
int playerStops{};
vector<string> deletedPaths;
bool deleteFiles, profileWriteOk, settingsWriteOk;
int settingsWrites, serviceStops, configured, readyWrites;
string skinWritten;

string targetSkin;
vector<string> viewed;
map<string, string> disk;
set<string> broken;
set<string> unavailable;
vector<string> announcements;
vector<string> history;
deque<string> queue;
int prompts, errors, starts, saves, pauses, flushes;
int parses, reads;
string fileCharset;
bool nested, video, paused;
int active;
int firstWindow;
bool removeOptions, refuseOptions, saveControl;
enum class Layout { SHARED, ABSENT, HIDDEN };
Layout layout;
function<void()> duringDialog;
} // namespace

struct CSpecialProtocol
{
  static void SetProfilePath(const string& path)
  {
    ++mapped;
    profile = stoi(path);
  }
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
struct CFileItem;
using CFileItemPtr = shared_ptr<CFileItem>;
struct CFileUtils
{
  static void DeleteItem(const CFileItemPtr&);
  static bool Exists(const string& p) { return !p.empty() && !broken.contains(p); }
};
// Model the XML API's distinct outcomes (an error, no root and the wrong
// element). The application, skin and window load paths are Kodi's own.
namespace XFILE
{
enum class FileProperty { CONTENT_CHARSET };
struct CFile
{
  string charset;
  int LoadFile(const string& path, vector<uint8_t>& data)
  {
    ++reads;
    if (path.empty() || broken.contains(path))
      return -1;
    auto found = disk.find(path);
    if (found == disk.end() && !path.ends_with("/Home.xml"))
      return -1;
    const auto body = found != disk.end() ? found->second : "<window/>";
    charset = fileCharset;
    data.assign(body.begin(), body.end());
    return static_cast<int>(data.size());
  }
  string GetProperty(FileProperty) const { return charset; }
};
} // namespace XFILE

struct TiXmlElement
{
  string name, body;
  const char* Value() const { return name.c_str(); }
  TiXmlElement* Clone() const { return new TiXmlElement(*this); }
};
struct CXBMCTinyXML
{
  string content;
  optional<TiXmlElement> root;
  bool error{false};
  CXBMCTinyXML() = default;
  explicit CXBMCTinyXML(const string&) {}
  bool Parse(const string& bytes, const string&)
  {
    ++parses;
    root.reset();
    error = bytes.empty() || bytes == "<window><broken>";
    if (error || bytes == "<!-- comment -->")
      return !error;
    if (bytes == "<button/>")
      root.emplace("button", bytes);
    else if (bytes == "<Window/>")
      root.emplace("Window", bytes);
    else if (bytes.starts_with("<window"))
      root.emplace("window", bytes);
    else
      throw logic_error("unexpected XML sample");
    return true;
  }
  bool Error() const { return error; }
  int ErrorRow() const { return 1; }
  string ErrorDesc() const { return "invalid XML"; }
  const TiXmlElement* RootElement() const { return root ? &*root : nullptr; }
  bool LoadFile(const string& p)
  {
    if (p.ends_with("/guisettings.xml"))
      return false;
    if (!p.ends_with("/settings.xml"))
    {
      XFILE::CFile file;
      vector<uint8_t> bytes;
      return file.LoadFile(p, bytes) > 0 &&
             Parse(string(bytes.begin(), bytes.end()), file.GetProperty(XFILE::FileProperty::CONTENT_CHARSET));
    }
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
// How a file is kept whole has its own test (settings/kept_test.cpp): here it is read and saved.
namespace KODI::UTILS::KEPT
{
enum class State { MISSING, READ, PARTS, LOST };
enum Kind { SETTINGS, ADDON };
State Load(const string& file, Kind, CXBMCTinyXML& doc, const string& = {})
{
  return doc.LoadFile(file) ? State::READ : State::MISSING;
}
bool Save(const string& file, Kind, CXBMCTinyXML& doc)
{
  return doc.SaveFile(file);
}
} // namespace KODI::UTILS::KEPT
namespace KEPT = KODI::UTILS::KEPT;
struct CFileItem
{
  string path;
  CFileItem() = default;
  explicit CFileItem(const string& p) : path(p) {}
  void SetPath(const string& p) { path = p; }
  const string& GetPath() const { return path; }
  void SetFolder(bool) {}
  void Select(bool) {}
  bool IsFolder() const { return true; }
  string GetLabel() const { return "1080i"; }
};
void CFileUtils::DeleteItem(const CFileItemPtr& item)
{
  deletedPaths.push_back(item->path);
  const auto prefix = item->path.substr(1);
  erase_if(disk, [&](const auto& kv) { return kv.first.starts_with(prefix); });
}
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
  static void DeleteDirectoryCache() {}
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
  string Name() const { return name; }
  string Path() const { return name; }
  string Profile() const { return "special://profile/addon_data/" + name + "/"; }
  bool InitSettings(unsigned);
  bool LoadUserSettings(unsigned id = 0);
  bool SaveSettings(unsigned id = 0);
  bool SettingsInitialized(unsigned id) const { return m_settings.contains(id); }
  bool FindInstanceSettings(unsigned id) const { return m_settings.contains(id); }
  virtual bool SettingsLoaded(unsigned) const { return true; }
  bool HasSettingsToSave(unsigned id) const { return !localPreferences.empty() && SettingsLoaded(id); }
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
  bool m_stopped{};
  void Stop();
  struct
  {
    bool running{false};
    bool IsRunning() const { return running; }
    void Restart() {}
    void Stop(bool wait)
    {
      if (wait)
      {
        if (auto callback = exchange(duringTimerStop, {}))
          callback();
        running = false;
      }
    }
    void Start(chrono::milliseconds delay) { running = delay == 500ms; }
  } m_timer;
  explicit CSkinSettingUpdateHandler(CAddon& a) : m_addon(a) {}
  void TriggerSave();
  void OnTimeout();
};
struct CSkinInfo : CAddon
{
  struct PreparedHome;
  unique_ptr<PreparedHome> m_preparedHome;
  bool PrepareHome();
  void DiscardPreparedHome();
  void DetachProfile();
  bool SettingsLoaded(unsigned) const override;
  mutable recursive_mutex m_settingsCritical;
  bool m_profileDetached{false};
  struct TextItem { string& value; };
  struct SwitchItem { bool value; };
  map<int, shared_ptr<TextItem>> m_strings{{0, make_shared<TextItem>(localPreferences)}};
  map<int, shared_ptr<SwitchItem>> m_bools{{1, make_shared<SwitchItem>(true)}};
  map<string, int> m_settings{{"label", 0}, {"enabled", 1}};
  unique_ptr<TiXmlElement> TakePreparedHome(const string&);
  struct TimerManager
  {
    void Stop() {}
  };
  unique_ptr<TimerManager> m_skinTimerManager = make_unique<TimerManager>();
  CSkinSettingUpdateHandler timer{*this};
  CSkinSettingUpdateHandler* m_settingsUpdateHandler{&timer};
  vector<RESOLUTION_INFO> m_resolutions;
  string m_currentAspect;
  ptrdiff_t m_currentResolution{-1};
  explicit CSkinInfo(const string& id) : CAddon(id)
  {
    if (id != "skin.legacy")
      m_resolutions.emplace_back();
  }
  int GetFirstWindow() const { return firstWindow; }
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
  void Unload();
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
  static constexpr auto SETTING_LOCALE_AUDIOLANGUAGE = "locale.language";
  static constexpr auto SETTING_LOCALE_SUBTITLELANGUAGE = "locale.language";
  static constexpr auto SETTING_MASTERLOCK_MAXRETRIES = "lock.max";
  static constexpr auto SETTING_MASTERLOCK_STARTUPLOCK = "lock.start";
  static constexpr auto SETTING_INPUT_ENABLEMOUSE = "input.mouse";
  void Unload() {}
  bool Load()
  {
    if (settingsOk)
      entries.at(SETTING_LOOKANDFEEL_SKIN)->value = targetSkin;
    return settingsOk;
  }
  bool Save()
  {
    ++settingsWrites;
    skinWritten = entries.at(SETTING_LOOKANDFEEL_SKIN)->value;
    return settingsWriteOk;
  }
  void SetLoaded() { ++loaded; }
  void LoadSetting(const TiXmlElement*, const string&) {}
  bool GetBool(const string&) const { return false; }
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
constexpr unsigned MASTER_PROFILE_ID = 0;
enum class LockMode { EVERYONE, NUMERIC };
struct CProfile
{
  int id{-1};
  string folder;
  string getName() const { return "profile" + to_string(id); }
  int getId() const { return id; }
  const string& getDirectory() const { return folder; }
  const string& getLockCode() const { return pin; }
  LockMode getLockMode() const { return pin.empty() ? LockMode::EVERYONE : LockMode::NUMERIC; }
  bool hasDatabases() const { return true; }
  string pin{};
};
static const CProfile EmptyProfile{-1, ""};
constexpr int INVALID_PROFILE_ID = -1;
struct CProfileManager
{
  vector<CProfile> m_profiles{{0, "0"}, {17, "1"}};
  shared_ptr<CSettings> m_settings;
  int m_autoLoginProfile{INVALID_PROFILE_ID};
  unsigned m_currentProfile{0}, m_lastUsedProfile{0};
  bool m_profileLoadedForLogin{}, m_previousProfileLoadedForLogin{};
  mutable CCriticalSection m_critical;
  bool IsMasterProfile() const { return m_currentProfile == 0; }
  void SetCurrentProfileId(unsigned profileId, bool save = true);
  string GetProfileUserDataFolder() const { return GetCurrentProfile().getDirectory(); }
  string GetUserDataFolder() const { return "0"; }
  string GetDatabaseFolder() const;
  const CProfile& GetCurrentProfile() const;
  CProfile* GetProfile(unsigned index);
  int GetProfileIndexById(int id) const;
  size_t GetNumberOfProfiles() const { return m_profiles.size(); }
  bool DeleteProfile(unsigned);
  bool Save() { ++readyWrites; return profileWriteOk; }
  void CreateProfileFolders() {}
  void UpdateCurrentProfileDate() { Save(); }
  void PrepareLoadProfile(unsigned);
  bool IsProfileWindowPending() const;
  bool LoadProfile(unsigned);
  void AbortProfileLoad();
  bool FinalizeLoadProfile(const CProfile& requested);
  bool LoadProfileInternal(unsigned int index);
  bool LoadLoginProfile();
  std::atomic_flag m_profileChange{};
  bool m_profileDataReady{true};
  struct ProfileWindow
  {
    CProfile account;
    bool loginOnly{false};
    bool servicesReady{false};
    std::optional<bool> skinAvailable;
  };
  std::shared_ptr<ProfileWindow> m_pendingWindow;
  void FinishProfileWindow(bool);
  void LoadMasterProfileForLogin();
  void LogOff();
  int GetCurrentProfileId() const { return profile; }
};
struct SettingsComponent
{
  shared_ptr<CSettings> current;
  auto GetSettings() { return current; }
  shared_ptr<CProfileManager> owner;
  auto GetProfileManager() { return owner; }
} settingsComponent;
struct CGUIMessage
{
  int type, id, data, sender;
  CGUIMessage(int event, int source, int control, int value = 0)
    : type(event), id(control), data(value), sender(source) {}
  int GetParam1() const { return data; }
  int GetSenderId() const { return sender; }
  int GetControlId() const { return id; }
};
struct CAction
{
  int id;
  int GetID() const { return id; }
  bool IsGesture() const { return id >= ACTION_GESTURE_BEGIN; }
};
struct ThreadMessage
{
  int dwMessage, param1;
  void* lpVoid;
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
// (3.1) the look of the skin of Hades, which goes with the skin, and its windows on a wide screen (wide_window.cpp)
struct CHadesLook
{
  static inline string worn;
  static inline int themes{};
  static CHadesLook& Get()
  {
    static CHadesLook look;
    return look;
  }
  void Start(const string& skin) { worn = skin; }
  void Stop() { worn.clear(); }
  static bool Active() { return worn == "skin.hades"; }
  static void SettingsChanged() {}
  static void ThemeChanged() { ++themes; }
};
namespace KODI::GUILIB
{
int WideNow() { return 0; }
bool WidenWindow(TiXmlElement&, int, bool) { return false; }
} // namespace KODI::GUILIB
struct CGUIWindow : CGUIControlGroup
{
  int m_wide{0};
  static bool CanBeWide(const string&) { return true; }
  static bool IsDialog() { return false; }
  unique_ptr<TiXmlElement> m_windowXMLRootElement;
  string body;
  struct Property
  {
    string asString() const { return "Home.xml"; }
  };
  Property GetProperty(const string&) { return {}; }
  bool LoadXML(const string&, const string&);
  unique_ptr<TiXmlElement> Prepare(const unique_ptr<TiXmlElement>& root)
  {
    return unique_ptr<TiXmlElement>(root->Clone());
  }
  bool Load(TiXmlElement* root)
  {
    body = root->body;
    return true;
  }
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
  bool CanBeActivated() const
  {
    if (numberId == WINDOW_HOME)
      if (auto callback = exchange(duringActivation, {}))
        callback();
    if (numberId == WINDOW_SETTINGS_INTERFACE)
      return allowSettings;
    return numberId != WINDOW_OPTIONS || !refuseOptions;
  }
  void ResetControlStates() {}
  bool opened{false};
  bool IsWindowOpen() const { return opened; }
  vector<int> GetIDRange() const { return {numberId}; }
  int GetPreviousWindow() const { return WINDOW_INVALID; }
  bool modalTarget{}, running{}, closing{};
  bool IsAnimating(int animation) const { return animation == ANIM_TYPE_WINDOW_CLOSE && closing; }
  int actions{};
  bool IsModalDialog() const { return modalTarget; }
  bool IsDialogRunning() const { return running; }
  bool OnAction(const CAction&) { ++actions; return false; }
  void Close(bool, int = 0, bool = true)
  {
    if (auto fn = exchange(duringClose, {}))
      fn();
    opened = false;
  }
  bool HasSaveLastControl() const { return saveControl; }
  bool OnMessage(CGUIMessage&) override;
};
struct CGUIWindowSplash : CGUIWindow
{
  CGUIWindowSplash() { numberId = WINDOW_SPLASH; }
};
struct CGUIDialogFullScreenInfo {};
struct WindowManager
{
  mutable CGUIWindow surface;
  bool removed{false}, opened{false};
  bool modalHandled{};
  std::atomic<uint64_t> m_inputActivation{1};
  int GetTopmostDialog(bool modal, bool ignoreClosing) const;
  int GetTopmostModalDialog(bool ignoreClosing = false) const;
  mutable bool m_touchGestureActive{}, m_inhibitTouchGestureEvents{};
  std::atomic_bool m_switchingProfile{false};
  map<int, shared_ptr<CGUIWindow>> m_mapWindows;
  vector<shared_ptr<CGUIWindow>> m_activeDialogs, m_deleteWindows;
  int lastSender{-1}, previousCloses{}, dirty{}, prematureHome{};
  bool Add(CGUIWindow*);
  void Remove(int);
  void Delete(int);
  void CreateWindows();
  void BeginProfileSwitch();
  void EndProfileSwitch() { m_switchingProfile = false; }
  bool IsSwitchingProfile() const { return m_switchingProfile; }
  void MarkDirty() { ++dirty; }
  bool OnAction(const CAction&) const;
  bool HandleAction(const CAction&) const;
  void PreviousWindow();
  void DispatchAction(ThreadMessage*);
  void CloseWindowSync(CGUIWindow* target)
  {
    ++previousCloses;
    target->Close(false);
  }
  bool IsNested() const { return nested; }
  int GetActiveWindow() const { return active; }
  CGUIWindow* GetWindow(int w) const
  {
    if (w == WINDOW_SPLASH)
    {
      auto it = m_mapWindows.find(w);
      return it == m_mapWindows.end() ? nullptr : it->second.get();
    }
    if (w == WINDOW_INVALID || (w == WINDOW_OPTIONS && removed))
      return nullptr;
    surface.numberId = w;
    return &surface;
  }
  void ActivateWindow_Internal(int, const vector<string>&, bool, bool);
  void ActivateWindow(int w, const vector<string>& params = {}, bool replace = false, bool force = false)
  {
    if (w == WINDOW_HOME && IsSwitchingProfile())
      ++prematureHome;
    ActivateWindow_Internal(w, params, replace, force);
  }
  void Open(int w, bool replace)
  {
    if (w == WINDOW_SETTINGS_INTERFACE && !openSettings)
    {
      active = w;
      surface.opened = opened = false;
      return;
    }
    auto target = GetWindow(w);
    if (!target || !target->CanBeActivated())
      return;
    if (replace && !m_windowHistory.empty())
      m_windowHistory.pop_back();
    if (w == WINDOW_STARTUP_ANIM)
      ++starts;
    active = w;
    opened = surface.opened = true;
    surface.Build(w);
    if (w == WINDOW_SPLASH)
      opened = surface.opened = false;
    if (w == WINDOW_SETTINGS_INTERFACE && !focusSettings)
      surface.primary.focused = surface.extra.focused = false;
    ProfileOpened(w);
  }
  void SendMessage(CGUIMessage&) {}
  void SendThreadMessage(CGUIMessage& msg)
  {
    if (msg.data == GUI_MSG_UI_READY)
    {
      lastSender = msg.GetSenderId();
      ++ready;
    }
  }
  deque<int> m_windowHistory;
  void ClearWindowHistory() { m_windowHistory.clear(); }
  void ChangeActiveWindow(int w);
  void ProfileOpened(int w);
  void ResetProfileHistory();
  void AddMsgTarget(auto*) {}
  void SetCallback(auto&) {}
  void Add(CGUIDialogFullScreenInfo* info) { delete info; }
  void Initialize() {}
  void DeInitialize()
  {
    opened = surface.opened = false;
    if (removeOptions && active == WINDOW_OPTIONS)
    {
      removed = true;
      active = WINDOW_HOME;
    }
  }
};
struct Manager
{
  void ResetCache() {}
  auto& GetInfoProviders() { return *this; }
  auto& GetGUIControlsInfoProvider() { return *this; }
  auto& GetLibraryInfoProvider() { return *this; }
  void ResetContainerMovingCache() {}
  void ResetLibraryBools() {}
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
  bool ConfirmDelete(const string&)
  {
    if (auto fn = exchange(duringDelete, {}))
      fn();
    return deleteFiles;
  }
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
namespace PLAYLIST
{
enum class Id { TYPE_VIDEO, TYPE_MUSIC, TYPE_NONE };
}
struct Components
{
  void ClearPlaylist(PLAYLIST::Id) {}
  void SetCurrentPlaylist(PLAYLIST::Id) {}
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
  void Clear() {}
  void ClearSubPaths(CURL) {}
} g_directoryCache;
struct CSkinSettings
{
  static auto& GetInstance() { static CSkinSettings s; return s; }
  void MigrateSettings(const auto&) {}
};
struct AddonManager
{
  void ReInit()
  {
    if (auto fn = exchange(duringReinit, {}))
      fn();
  }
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
  enum { Error, Warning };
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
    if (type != TMSG_GUI_DIALOG_YESNO || options.autoclose != 30000)
      throw logic_error("confirmation timeout");
    ++prompts;
    if (auto callback = exchange(duringDialog, {}))
      callback();
    return answer.GetResult();
  }
  void PostMsg(int, int, int, nullptr_t, const string& cmd) { queue.push_back(cmd); }
} messenger;
struct CDatabaseManager
{
  void Deinitialize()
  {
    if (auto fn = exchange(duringCleanup, {}))
      fn();
  }
  bool Initialize() { databaseOpened += databaseOk; return databaseOk; }
  void LocalizationChanged() {}
} databaseManager;
struct ProfileServices
{
  void Stop() {}
  void Deinit() {}
  void SetMouseEnabled(bool) {}
  void LoadKeymaps() {}
  void Start()
  {
    ++started;
    if (auto callback = exchange(duringServices, {}))
      callback();
  }
  void Init() const {}
  void Refresh() {}
  void LocalizationChanged() {}
  void ReInit(const string&) {}
  void NetworkMessage(int, int) {}
  auto& GetServices() { return *this; }
  bool StartEventServer() { return true; }
  static constexpr int SERVICES_UP = 1, SERVICES_DOWN = 0;
} profileServices;
struct Passwords
{
  bool bMasterUser{};
} g_passwordManager;
struct CMusicLibraryQueue
{
  static auto& GetInstance() { static CMusicLibraryQueue q; return q; }
  bool IsScanningLibrary() const { return false; }
  void StopLibraryScanning() {}
  void CancelAllJobs() {}
};
using CVideoLibraryQueue = CMusicLibraryQueue;
struct CPasswordManager
{
  static CPasswordManager& GetInstance() { static CPasswordManager p; return p; }
  void Clear() {}
};
using CGUIInfoManager = Manager;
using CStereoscopicsManager = Manager;
using CContextMenuManager = ProfileServices;
namespace ADDON
{
using CServiceAddonManager = ProfileServices;
using CAddonMgr = AddonManager;
}
namespace PVR { using CPVRManager = ProfileServices; }
using CNetworkBase = ProfileServices;
using CWeatherManager = ProfileServices;
using CFavouritesService = ProfileServices;
namespace PLAYLIST { using CPlayListPlayer = Components; }
struct CServiceBroker
{
  static auto& GetDatabaseManager() { return databaseManager; }
  static auto& GetInputManager() { return profileServices; }
  static auto& GetContextMenuManager() { return profileServices; }
  static auto& GetServiceAddons() { return profileServices; }
  static auto& GetPVRManager() { return profileServices; }
  static auto& GetNetwork() { return profileServices; }
  static auto& GetWeatherManager() { return profileServices; }
  static auto& GetFavouritesService() { return profileServices; }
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
struct CApplicationVolumeHandling
{
  bool IsMuted() const { return false; }
  float GetVolumeRatio() const { return 1; }
  static constexpr float VOLUME_MINIMUM{0};
  void ShowVolumeBar() {}
};
struct CApplication
{
  bool init{false};
  IWindowManagerCallback cb;
  shared_ptr<TestHandling> handling{make_shared<TestHandling>(nullptr, &cb, init)};
  template<class T>
  auto GetComponent()
  {
    if constexpr (is_same_v<T, CApplicationSkinHandling>)
      return handling;
    else
      return make_shared<T>();
  }
  void ConfigureAndEnableAddons() { ++configured; }
  void DoneInitializing() { init = false; }
  template<class T>
  bool EndOfStart(bool guiCreated, bool uiInitializationFinished, T* profileManager);
  bool OnAction(const CAction&);
  void SetLoggingIn(bool);
  bool LoadLanguage(bool);
  void UpdateLibraries() {}
  void StopServiceAddons() { ++serviceStops; }
  void StopPlaying() { ++playerStops; }
};
using CGUIWindowManager = WindowManager;
#include "skin_choice.inc"
namespace AE::SOUND
{
vector<string> equalizer;
void EnterProfile()
{
  equalizer.push_back("enter " + to_string(profile) + (display.wm.IsSwitchingProfile() ? " early" : ""));
}
void LeaveProfile()
{
  equalizer.push_back("leave " + to_string(profile) + (playerStops ? " stopped" : ""));
}
} // namespace AE::SOUND
void WindowManager::ChangeActiveWindow(int w)
{
  ActivateWindow(w, {}, true);
}
void WindowManager::ProfileOpened(int w)
{
  m_windowHistory.emplace_back(w);
  if (w == WINDOW_HOME && settingsComponent.owner && mapped && display.skin)
    viewed.emplace_back(display.skin->localPreferences);
}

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
  settingsComponent.owner = make_shared<CProfileManager>();
  settingsComponent.owner->m_settings = settingsComponent.current;
  duringClose = duringDelete = duringCleanup = {};
  duringActivation = duringTimerStop = duringReinit = {};
  playerStops = 0;
  deletedPaths.clear();
  deleteFiles = false;
  profileWriteOk = settingsWriteOk = true;
  settingsWrites = serviceStops = configured = readyWrites = 0;
  skinWritten.clear();
  g_passwordManager.bMasterUser = true;
  ready = started = databaseOpened = loaded = mapped = 0;
  settingsOk = databaseOk = languageOk = allowSettings = openSettings = true;
  targetSkin = "skin.estuary";
  focusSettings = true;
  duringServices = {};
  display.wm.m_windowHistory.clear();
  display.wm.m_mapWindows.clear();
  display.wm.m_activeDialogs.clear();
  display.wm.m_deleteWindows.clear();
  display.wm.previousCloses = display.wm.dirty = display.wm.prematureHome = 0;
  display.wm.lastSender = -1;
  display.wm.m_switchingProfile = false;
  display.wm.modalHandled = false;
  viewed.clear();
  profile = 0;
  display.skin.reset();
  disk.clear();
  broken.clear();
  unavailable.clear();
  history.clear();
  announcements.clear();
  queue.clear();
  firstWindow = WINDOW_HOME;
  active = WINDOW_HOME;
  display.wm.removed = false;
  removeOptions = refuseOptions = false;
  saveControl = true;
  layout = Layout::SHARED;
  nested = video = paused = false;
  answer = {};
  duringDialog = {};
  prompts = errors = starts = saves = pauses = flushes = 0;
  reads = parses = 0;
  fileCharset.clear();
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
  display.wm.surface.Build(WINDOW_OPTIONS, true);
}

void dispatchOne()
{
  if (queue.empty() || (queue.front() != "ReloadSkin" && queue.front() != "ReloadSkin(confirm)"))
    throw logic_error("expected a pending reload");
  const bool confirm = queue.front() == "ReloadSkin(confirm)";
  queue.pop_front();
  ReloadSkin({confirm ? "confirm" : ""});
}

string openHome(const string& path)
{
  CGUIWindow window;
  window.numberId = WINDOW_HOME;
  string lower = path;
  StringUtils::ToLower(lower);
  return window.LoadXML(path, lower) ? window.body : string{};
}

void checkHome()
{
  start("skin.previous");
  broken.insert("skin.bad/Home.xml");
  active = WINDOW_FULLSCREEN_VIDEO;
  video = true;
  choose("skin.bad");
  drain();
  check("a rejected file does not pause or flush the playing video",
        shows("skin.previous") && !pauses && !flushes && !paused && style() == first);
  check("a rejected file does not reload the active interface",
        history.size() == 1 && !saves && !prompts && errors == 1);

  start("skin.previous");
  answer.confirmed = true;
  disk["skin.bad/Home.xml"] = "<window><broken>";
  active = WINDOW_FULLSCREEN_VIDEO;
  video = true;
  choose("skin.bad");
  drain();
  check("a truncated Home cannot replace a usable skin",
        shows("skin.previous") && !prompts && errors == 1 && style() == first);
  check("a truncated Home cannot pause or flush active video",
        !pauses && !flushes && !paused && active == WINDOW_FULLSCREEN_VIDEO);

  start();
  disk["skin.wrong/Home.xml"] = "<button/>";
  const auto kept = display.skin;
  check("a non-window root is rejected before unload",
        !app->handling->LoadSkin("skin.wrong") && display.skin == kept);
  start();
  disk["skin.empty/Home.xml"] = "";
  check("an empty Home is rejected", !app->handling->LoadSkin("skin.empty"));
  start();
  disk["skin.comment/Home.xml"] = "<!-- comment -->";
  check("a document without a root is rejected", !app->handling->LoadSkin("skin.comment"));

  start("skin.previous");
  disk[key(1, "skin.previous")] = "beta";
  broken.insert("skin.estuary/Home.xml");
  switchProfile(1, "skin.estuary", second);
  drain();
  check("a failed login cannot keep the old profile settings",
        display.skin && display.skin->localPreferences == "beta" && shows("skin.previous"));
  choose("skin.other");
  answer.confirmed = false;
  drain();
  check("the next selection still asks for consent after a failed login",
        shows("skin.previous") && prompts == 1 && !starts);

  start("skin.previous");
  choose("skin.preview");
  duringDialog = [] {
    broken.insert("skin.estuary/Home.xml");
    disk[key(1, "skin.preview")] = "provisional";
    disk[key(1, "skin.previous")] = "new profile";
    switchProfile(1, "skin.estuary", second);
  };
  answer.confirmed = true;
  drain();
  check("failed login during confirmation does not keep the former profile",
        !starts && shows("skin.previous") && display.skin->localPreferences == "new profile");
  start("skin.previous");
  broken.insert("skin.bad/Home.xml");
  disk[key(1, "skin.estuary")] = "beta";
  switchProfile(1, "skin.bad", second);
  drain();
  check("a broken custom skin on login can still fall back to Estuary",
        shows("skin.estuary") && style() == defaults && display.skin->localPreferences == "beta" &&
        !prompts && errors == 1);


  start("skin.previous");
  unavailable.insert("skin.previous");
  unavailable.insert("skin.estuary");
  switchProfile(1, "skin.estuary", second);
  drain();
  check("an unavailable recovery skin is never adopted by another profile",
        selected() == "skin.estuary" && history.size() == 1 && !prompts && errors >= 1);
  choose("skin.other");
  answer.confirmed = true;
  drain();
  check("a user can still confirm a new working skin after both failures",
        shows("skin.other") && prompts == 1 && starts == 1);

  start("skin.previous");
  disk[key(1, "skin.previous")] = "beta";
  broken.insert("skin.estuary/Home.xml");
  auto former = display.skin;
  switchProfile(1, "skin.estuary", second);
  drain();
  former->localPreferences = "old writer";
  former->timer.TriggerSave();
  former->timer.OnTimeout();
  check("a late save after recovery stays within the old profile",
        display.skin && disk[key(1, "skin.previous")] == "beta" &&
        display.skin->localPreferences == "beta" &&
        disk[key(0, "skin.previous")] == "old writer");

  start();
  disk["skin.preview/Home.xml"] = "<Window/>";
  parses = reads = 0;
  check("the case-insensitive window root is accepted",
        app->handling->LoadSkin("skin.preview") && parses == 1);
  auto preview = display.skin;
  check("the first Home uses the checked document once",
        openHome("skin.preview/Home.xml") == "<Window/>" && parses == 1 && reads == 2);
  check("the next independent load parses normally",
        openHome("skin.preview/Home.xml") == "<Window/>" && parses == 2);

  start();
  disk["skin.changed/Home.xml"] = "<window id='1'/>";
  app->handling->LoadSkin("skin.changed");
  disk["skin.changed/Home.xml"] = "<window id='2'/>";
  check("changed bytes of equal length are read at first opening",
        openHome("skin.changed/Home.xml") == "<window id='2'/>");

  start();
  disk["skin.changed/Home.xml"] = "<window id='1'/>";
  app->handling->LoadSkin("skin.changed");
  fileCharset = "changed";
  parses = 0;
  check("a new file charset invalidates a checked document",
        openHome("skin.changed/Home.xml") == "<window id='1'/>" && parses == 1);
  start();
  app->handling->LoadSkin("skin.changed");
  disk["skin.changed/Home.xml"] = "<window><broken>";
  check("a broken replacement is never filled from the previous document",
        openHome("skin.changed/Home.xml").empty());
  start();
  app->handling->LoadSkin("skin.changed");
  disk["skin.changed/Home.xml"] = "<!-- comment -->";
  check("an absent root after the switch fails safely",
        openHome("skin.changed/Home.xml").empty());
  start();
  app->handling->LoadSkin("skin.changed");
  broken.insert("skin.changed/Home.xml");
  check("a removed replacement does not resurrect an earlier Home",
        openHome("skin.changed/Home.xml").empty());

  start();
  disk["skin.resized/Home.xml"] = "<window id='1'/>";
  app->handling->LoadSkin("skin.resized");
  disk["skin.other/Home.xml"] = "<window id='2'/>";
  parses = 0;
  check("a new resolution reads its own file",
        openHome("skin.other/Home.xml") == "<window id='2'/>" && parses == 1);
  start();
  app->handling->LoadSkin("skin.resized");
  parses = 0;
  check("a path change cannot reuse a matching document from another resolution",
        openHome("skin.other/Home.xml") == "<window/>" && parses == 1);

  start();
  broken.insert("skin.lower/Home.xml");
  disk["skin.lower/home.xml"] = "<window id='3'/>";
  check("the legacy lowercase file remains usable",
        app->handling->LoadSkin("skin.lower") &&
        openHome("skin.lower/Home.xml") == "<window id='3'/>");
  start();
  disk["skin.lower/Home.xml"] = "<button/>";
  disk["skin.lower/home.xml"] = "<window/>";
  check("a wrong primary root cannot be hidden by a lowercase file",
        !app->handling->LoadSkin("skin.lower"));

  start();
  choose("skin.preview");
  dispatchOne();
  preview = display.skin;
  drain();
  check("the cancelled instance no longer owns a pending Home",
        shows("skin.estuary") && !preview->TakePreparedHome("skin.preview/Home.xml"));
  start();
  auto prior = display.skin;
  switchProfile(1, "skin.estuary", second);
  drain();
  check("the old profile releases its pending Home even at the same path",
        !prior->TakePreparedHome("skin.estuary/Home.xml"));
  parses = 0;
  check("the new profile uses its own prepared document",
        openHome("skin.estuary/Home.xml") == "<window/>" && !parses);

}

void checkPendingDocuments()
{
  start();
  choose("skin.preview");
  dispatchOne();
  const auto pending = display.skin;
  check("declining a preview drops its Home before the return message",
        pending && !queue.empty() && !pending->TakePreparedHome("skin.preview/Home.xml"));
  drain();

  start("skin.previous");
  const auto prior = display.skin;
  unavailable.insert("skin.previous");
  unavailable.insert("skin.estuary");
  switchProfile(1, "skin.estuary", second);
  drain();
  check("a failed login drops the document even if the old controls are still open",
        prior && !prior->TakePreparedHome("skin.previous/Home.xml") && !starts);

  start("skin.previous");
  choose("skin.preview");
  duringDialog = [] {
    unavailable.insert("skin.previous");
    unavailable.insert("skin.estuary");
    switchProfile(1, "skin.estuary", second);
  };
  answer.confirmed = true;
  drain();
  check("a stale confirmation cannot pass its document into a profile without a usable skin",
        display.skin && !display.skin->TakePreparedHome("skin.preview/Home.xml") &&
        !starts && queue.empty());
}

// (whose key it is, network/hadesweb/InputLevel.h: input_test.cpp has that)
namespace HADESWEB { struct CInputLevel { static void Taken() {} }; }
namespace KODI::SETTINGS { void TellRepaired() {} }
#include "skin_profile.inc"

void checkProfileSession()
{
  start("skin.previous");
  disk[key(1, "skin.previous")] = "beta";
  const auto owner = settingsComponent.owner;
  check("bad index cannot be treated as a new account", !owner->LoadProfile(4) && !profile &&
        !loaded && !databaseOpened && !started && !ready && queue.empty());

  start("skin.previous");
  settingsOk = false;
  check("a path switch without settings is not a completed login",
        !settingsComponent.owner->LoadProfile(1) && profile == 1 && mapped == 1 &&
        !loaded && !databaseOpened && !started && !ready && queue.empty());

  start("skin.previous");
  databaseOk = false;
  check("a path switch without databases is not a completed login",
        !settingsComponent.owner->LoadProfile(1) && profile == 1 && loaded == 1 &&
        !databaseOpened && !started && !ready && queue.empty());

  start("skin.previous");
  languageOk = false;
  settingsComponent.owner->LoadProfile(1);
  check("a missing language does not publish a ready account",
        profile == 1 && loaded == 1 && databaseOpened == 1 && !started && !ready && queue.empty());

  start("skin.previous");
  unavailable.insert("skin.previous");
  broken.insert("skin.estuary/Home.xml");
  disk[key(1, "skin.previous")] = "beta";
  const auto old = display.skin;
  check("this profile has loaded before the queued appearance change",
        settingsComponent.owner->LoadProfile(1) && profile == 1 && mapped == 1 &&
        loaded == 1 && databaseOpened == 1 && started == 1 && queue.size() == 1);
  check("a new account never opens Home with the other user's preferences",
        viewed.empty() && !ready);
  drain();
  check("neither old preferences nor a rejected appearance become active",
        display.skin && display.skin->localPreferences.empty() &&
        selected() == "skin.estuary" && profile == 1 && !starts && errors == 1);
  check("the new account can choose a working appearance",
        active == WINDOW_SETTINGS_INTERFACE && display.wm.opened && ready == 1 && queue.empty());
  old->localPreferences = "after switch";
  old->timer.TriggerSave();
  old->timer.OnTimeout();
  check("updates after failure cannot write into either user's file",
        disk[key(0, "skin.previous")] == "alpha" && disk[key(1, "skin.previous")] == "beta");
  answer.confirmed = true;
  choose("skin.repaired");
  drain();
  check("an explicit replacement still requires confirmation and preserves both files",
        shows("skin.repaired") && prompts == 1 && starts == 1 &&
        disk[key(0, "skin.previous")] == "alpha" && disk[key(1, "skin.previous")] == "beta");

  start("skin.previous");
  unavailable.insert("skin.previous");
  broken.insert("skin.estuary/Home.xml");
  allowSettings = false;
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("a refused settings window returns to the login screen",
        active == WINDOW_LOGIN_SCREEN && display.wm.opened && !starts && !prompts && ready == 1);

  start("skin.previous");
  unavailable.insert("skin.previous");
  broken.insert("skin.estuary/Home.xml");
  openSettings = false;
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("a window id without an open settings window cannot trap the user",
        active == WINDOW_LOGIN_SCREEN && display.wm.opened && !starts && !prompts && ready == 1);

  start("skin.previous");
  disk[key(1, "skin.estuary")] = "beta";
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("a normal login opens Home only for its own account",
        !display.wm.prematureHome &&
        viewed == vector<string>{"beta"} && ready == 1 && !prompts && !starts &&
        shows("skin.estuary") && profile == 1 && !errors && queue.empty());

  start("skin.previous");
  broken.insert("skin.estuary/Home.xml");
  disk[key(1, "skin.previous")] = "beta";
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("the usable fallback opens Home with its own profile values",
        !display.wm.prematureHome &&
        viewed == vector<string>{"beta"} && ready == 1 && !prompts && !starts &&
        shows("skin.previous") && profile == 1 && errors == 1 && queue.empty());

  start("skin.previous");
  targetSkin = "skin.missing";
  unavailable.insert("skin.missing");
  disk[key(1, "skin.estuary")] = "beta";
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("a queued return to the default still opens the correct first window exactly once",
        !display.wm.prematureHome &&
        viewed == vector<string>{"beta"} && ready == 1 && !prompts && !starts &&
        shows("skin.estuary") && profile == 1 && errors == 1 && queue.empty());
}

void checkProfileEdgeCases()
{
  start("skin.previous");
  targetSkin = "skin.estuary";
  disk[key(1, targetSkin)] = "new";
  duringServices = [] { drain(); };
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("an early reload during service startup cannot strand the user on the splash",
        !display.wm.prematureHome &&
        ready == 1 && active == WINDOW_HOME && viewed == vector<string>{"new"});

  start("skin.previous");
  targetSkin = "skin.estuary";
  disk[key(1, targetSkin)] = "new";
  display.wm.m_windowHistory = {WINDOW_OPTIONS, WINDOW_HOME};
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("Back cannot return to the old profile's window history",
        count(display.wm.m_windowHistory.begin(), display.wm.m_windowHistory.end(),
              WINDOW_OPTIONS) == 0);
  check("a splash without the normal active bit cannot open Home twice",
        !display.wm.prematureHome &&
        viewed == vector<string>{"new"} && ready == 1 && active == WINDOW_HOME);

  start("skin.previous");
  unavailable.insert("skin.previous");
  broken.insert("skin.estuary/Home.xml");
  focusSettings = false;
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("a visible interface window without a working control falls back to login",
        active == WINDOW_LOGIN_SCREEN && display.wm.opened && ready == 1);

  start("skin.previous");
  disk[key(1, "skin.estuary")] = "new";
  auto account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  viewed.clear();
  ready = 0;
  account->LoadMasterProfileForLogin();
  display.wm.ActivateWindow(WINDOW_LOGIN_SCREEN);
  drain();
  check("the temporary master never opens Home or settings",
        active == WINDOW_LOGIN_SCREEN && display.wm.opened && viewed.empty() &&
        !profile && ready == 1 && started == 1 && queue.empty());

  start("skin.previous");
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  viewed.clear();
  ready = 0;
  unavailable.insert("skin.estuary");
  account->LoadMasterProfileForLogin();
  display.wm.ActivateWindow(WINDOW_LOGIN_SCREEN);
  drain();
  check("even a failed temporary master load can only open the login window",
        active == WINDOW_LOGIN_SCREEN && display.wm.opened && viewed.empty() &&
        !profile && ready == 1 && started == 1 && queue.empty());

  start("skin.previous");
  account = settingsComponent.owner;
  account->LoadProfile(1);
  disk[key(0, "skin.estuary")] = "master";
  account->LoadProfile(0);
  drain();
  check("a second switch cannot announce the old profile or show its data",
        !profile && ready == 1 && !viewed.empty() &&
        all_of(viewed.begin(), viewed.end(), [](const auto& item) { return item == "master"; }));
}

void checkInputRemoval()
{
  WindowManager windows;
  const int saved = exchange(active, WINDOW_OPTIONS);
  auto add = [&](int id, bool dialog, bool blocksInput)
  {
    auto window = make_shared<CGUIWindow>();
    window->numberId = id;
    window->modalTarget = blocksInput;
    windows.m_mapWindows.emplace(id, window);
    if (dialog)
      windows.m_activeDialogs.emplace_back(window);
  };
  auto remove = [&](int id, bool changed, const char* label)
  {
    const auto before = windows.m_inputActivation.load();
    windows.Remove(id);
    check(label, !windows.m_mapWindows.contains(id) &&
                     windows.m_inputActivation == before + (changed ? 1 : 0));
  };

  add(WINDOW_OPTIONS, false, false);
  add(WINDOW_SETTINGS_PROFILES, true, true);
  add(WINDOW_LOGIN_SCREEN, true, true);
  add(WINDOW_DIALOG_FULLSCREEN_INFO, true, false);
  remove(WINDOW_OPTIONS, false, "removing the covered window keeps dialog input");
  add(WINDOW_OPTIONS, false, false);
  remove(WINDOW_LOGIN_SCREEN, true, "removing the top modal ends its input");
  remove(WINDOW_DIALOG_FULLSCREEN_INFO, false, "removing an overlay keeps modal input");
  remove(WINDOW_SETTINGS_PROFILES, true, "removing the last modal ends its input");
  remove(WINDOW_OPTIONS, true, "removing the active window ends its input");
  active = saved;
}

void checkProfileHandoff()
{
  auto& windows = display.wm;
  const auto startup = [&]
  {
    start("skin.previous");
    windows.CreateWindows();
    windows.ActivateWindow(WINDOW_HOME);
    handleReady(*app, {GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UI_READY});
  };
  startup();
  check("startup really unregisters the splash before a profile switch",
        !windows.GetWindow(WINDOW_SPLASH) && windows.m_deleteWindows.size() == 1);
  // FrameMove drains pending deletions before the next interaction.
  windows.m_deleteWindows.clear();
  windows.ActivateWindow(WINDOW_OPTIONS);
  const auto oldDialog = make_shared<CGUIWindow>();
  oldDialog->opened = true;
  windows.m_activeDialogs.push_back(oldDialog);
  disk[key(1, "skin.estuary")] = "beta";
  bool covered{};
  duringServices = [&]
  {
    covered = windows.IsSwitchingProfile() && windows.GetWindow(WINDOW_SPLASH) &&
              active == WINDOW_SPLASH && !oldDialog->opened;
  };
  settingsComponent.owner->LoadProfile(1);
  check("the old view and dialogs are gone before services call back",
        covered && windows.dirty == 1 && windows.m_windowHistory == deque<int>{WINDOW_SPLASH});
  handleReady(*app, {GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UI_READY});
  check("a late notification cannot retire the switch in progress",
        windows.GetWindow(WINDOW_SPLASH) && windows.m_deleteWindows.empty());
  windows.PreviousWindow();
  check("direct Back cannot close the wait window or show another account",
        !windows.previousCloses && viewed.empty() && active == WINDOW_SPLASH);
  check("window actions and global shortcuts cannot fall through during login",
        windows.OnAction({ACTION_NAV_BACK}) && app->OnAction({ACTION_BUILT_IN_FUNCTION}));
  const auto loginDialog = make_shared<CGUIWindow>();
  loginDialog->numberId = WINDOW_LOGIN_SCREEN;
  loginDialog->modalTarget = true;
  windows.m_activeDialogs.emplace_back(loginDialog);
  windows.modalHandled = true;
  check("a modal dialog can still handle input during startup", windows.OnAction({ACTION_NAV_BACK}));
  windows.modalHandled = false;
  check("a declined modal action cannot escape to a shortcut",
        app->OnAction({ACTION_BUILT_IN_FUNCTION}));
  windows.m_activeDialogs.pop_back();
  windows.ActivateWindow(WINDOW_HOME, {}, false, true);
  windows.ChangeActiveWindow(WINDOW_OPTIONS);
  check("direct activation cannot replace the wait window even when forced",
        viewed.empty() && active == WINDOW_SPLASH && windows.GetWindow(active));
  windows.prematureHome = 0;
  drain();
  check("the skin loader leaves the first window entirely to the profile",
        !windows.prematureHome && active == WINDOW_HOME && ready == 1 &&
        windows.lastSender == WINDOW_SETTINGS_PROFILES);
  handleReady(*app, {GUI_MSG_NOTIFY_ALL, windows.lastSender, 0, GUI_MSG_UI_READY});
  check("readiness removes the temporary splash without reloading the profile twice",
        !windows.IsSwitchingProfile() && !windows.GetWindow(WINDOW_SPLASH) &&
        windows.m_deleteWindows.size() == 1 && history.size() == 2 &&
        viewed == vector<string>{"beta"} && !windows.OnAction({ACTION_NAV_BACK}) &&
        !app->OnAction({ACTION_BUILT_IN_FUNCTION}));
  windows.ChangeActiveWindow(WINDOW_OPTIONS);
  windows.m_windowHistory = {WINDOW_OPTIONS};
  windows.PreviousWindow();
  check("ordinary Back with no previous window can still open Home",
        active == WINDOW_HOME && windows.previousCloses == 1);

  startup();
  disk[key(1, "skin.previous")] = "saved";
  const auto old = display.skin;
  choose("skin.preview");
  nested = true;
  dispatchOne();
  languageOk = false;
  const bool accepted = settingsComponent.owner->LoadProfile(1);
  check("a failed language cancels login with the account picker usable",
        !accepted && !windows.IsSwitchingProfile() && !windows.GetWindow(WINDOW_SPLASH) &&
        active == WINDOW_LOGIN_SCREEN && windows.opened && !ready && !started &&
        !settingsComponent.owner->m_pendingWindow && display.skin->localPreferences.empty());
  nested = false;
  app->handling->ProcessPendingSkinReload();
  queue.push_back("ReloadSkin(confirm)");
  drain();
  windows.m_windowHistory = {active};
  windows.PreviousWindow();
  check("deferred actions cannot revive a failed language or the old Home",
        history.size() == 1 && !prompts && viewed.empty() && !ready &&
        active == WINDOW_LOGIN_SCREEN && windows.opened && !windows.previousCloses);
  old->localPreferences = "late";
  old->timer.TriggerSave();
  old->timer.OnTimeout();
  check("a timer after the language failure cannot save either profile",
        disk[key(0, "skin.previous")] == "alpha" && disk[key(1, "skin.previous")] == "saved");
  languageOk = true;
  disk[key(1, "skin.estuary")] = "beta";
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("a retry can open the selected account with only its own preferences",
        shows("skin.estuary") && viewed == vector<string>{"beta"} &&
        active == WINDOW_HOME && !windows.IsSwitchingProfile() && ready == 1 && !prompts);
  answer.confirmed = true;
  choose("skin.repaired");
  drain();
  check("the next choice still asks before it becomes permanent",
        prompts == 1 && shows("skin.repaired") && starts == 1);

  startup();
  settingsOk = false;
  check("failure before settings load also releases the wait window",
        !settingsComponent.owner->LoadProfile(1) && !windows.IsSwitchingProfile() &&
        active == WINDOW_LOGIN_SCREEN && !windows.GetWindow(WINDOW_SPLASH) &&
        display.skin->localPreferences.empty() && !ready);
  startup();
  databaseOk = false;
  check("failure during database startup also releases the wait window",
        !settingsComponent.owner->LoadProfile(1) && !windows.IsSwitchingProfile() &&
        active == WINDOW_LOGIN_SCREEN && !windows.GetWindow(WINDOW_SPLASH) &&
        display.skin->localPreferences.empty() && !ready);
  startup();
  unavailable.insert("skin.previous");
  broken.insert("skin.estuary/Home.xml");
  settingsComponent.owner->LoadProfile(1);
  drain();
  handleReady(*app, {GUI_MSG_NOTIFY_ALL, windows.lastSender, 0, GUI_MSG_UI_READY});
  check("a failed default does not trigger another failure after readiness",
        errors == 1 && !windows.IsSwitchingProfile() && active == WINDOW_SETTINGS_INTERFACE &&
        windows.opened && !windows.GetWindow(WINDOW_SPLASH) && queue.empty() && !prompts);
}

void checkProfileTarget()
{
  start("skin.previous");
  auto& windows = display.wm;
  const auto send = [&](int destination)
  {
    ThreadMessage message{TMSG_GUI_ACTION, destination, new CAction{ACTION_NAV_BACK}};
    windows.DispatchAction(&message);
  };
  settingsComponent.owner->LoadProfile(1);
  auto& target = windows.surface;
  target.actions = 0;
  target.modalTarget = target.running = false;
  send(WINDOW_HOME);
  check("a targeted action cannot reach the previous profile's Home", !target.actions);
  target.modalTarget = true;
  send(WINDOW_OPTIONS);
  check("a retired dialog cannot receive a targeted action", !target.actions);
  target.running = true;
  target.modalTarget = false;
  target.actions = 0;
  send(WINDOW_OPTIONS);
  check("a running overlay cannot intercept a targeted action during the switch", !target.actions);
  target.modalTarget = true;
  target.actions = 0;
  send(WINDOW_OPTIONS);
  check("a running modal can still receive a targeted action", target.actions == 1);
  target.modalTarget = target.running = false;
  drain();
  target.actions = 0;
  send(WINDOW_HOME);
  check("targeted actions return with the new profile", active == WINDOW_HOME && target.actions == 1);
}

void checkProfileTiming()
{
  start("skin.previous");
  auto& windows = display.wm;
  windows.CreateWindows();
  app->init = true;
  disk[key(1, "skin.estuary")] = "beta";
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("a reload before startup readiness cannot release the old account",
        active == WINDOW_SPLASH && viewed.empty() && !ready && windows.IsSwitchingProfile());
  handleReady(*app, {GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_UI_READY});
  app->handling->ProcessPendingSkinReload();
  check("the profile still opens after startup readiness",
        active == WINDOW_HOME && viewed == vector<string>{"beta"} && ready == 1 &&
        !windows.IsSwitchingProfile());

  struct
  {
    bool UsingLoginScreen() const { return login; }
    bool login;
  } atStart{true};
  start("skin.previous");
  windows.CreateWindows();
  app->init = true;
  active = WINDOW_LOGIN_SCREEN;
  app->EndOfStart(true, false, &atStart);
  check("the login screen of the start does not say that the interface is ready", !ready);
  disk[key(1, "skin.estuary")] = "beta";
  settingsComponent.owner->LoadProfile(1);
  drain();
  app->handling->ProcessPendingSkinReload();
  check("a profile chosen in the login screen of the start opens",
        active == WINDOW_HOME && viewed == vector<string>{"beta"} && ready == 1 &&
        !windows.IsSwitchingProfile());
  start("skin.previous");
  app->init = true;
  atStart.login = false;
  app->EndOfStart(true, false, &atStart);
  check("a start window of the skin still has to end", app->init && !ready);

  start("skin.previous");
  answer.confirmed = true;
  languageOk = false;
  bool failed{};
  duringDialog = [&] { failed = !settingsComponent.owner->LoadProfile(0); };
  choose("skin.preview");
  drain();
  check("a reply to the old preview cannot dismiss login after the same account fails",
        failed && !starts && active == WINDOW_LOGIN_SCREEN && !ready && !windows.IsSwitchingProfile());
}

void checkProfileStartWindow()
{
  start("skin.previous");
  auto& windows = display.wm;
  windows.CreateWindows();
  firstWindow = WINDOW_OPTIONS;
  refuseOptions = true;
  disk[key(1, "skin.estuary")] = "beta";
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("a refused start window leaves Home for the signed-in account",
        active == WINDOW_HOME && viewed == vector<string>{"beta"} && ready == 1);
  start("skin.previous");
  firstWindow = WINDOW_OPTIONS;
  settingsComponent.owner->LoadProfile(1);
  drain();
  check("an available start window is respected without going through Home",
        active == WINDOW_OPTIONS && viewed.empty() && ready == 1);
}

// A video view stops its loader when it closes. Probe the same recursive
// lock from the reader thread before opening a database. The negative
// control reports contention instead of joining a deadlocked thread.
void checkProfileCycle()
{
  auto& windows = display.wm;
  auto wire = [&](const shared_ptr<CProfileManager>& owner, string& folder)
  {
    windows.ChangeActiveWindow(WINDOW_OPTIONS);
    duringClose = [owner, &folder]
    {
      latch armed{1}, read{1};
      thread loader([&]
      {
        armed.count_down();
        read.wait();
        unique_lock lock(owner->m_critical, try_to_lock);
        if (lock.owns_lock())
          folder = owner->GetDatabaseFolder();
      });
      armed.wait();
      read.count_down();
      loader.join();
    };
  };
  start();
  auto account = settingsComponent.owner;
  string folder;
  wire(account, folder);
  const bool changed = account->LoadProfile(1);
  drain();
  check("the closing video loader can open the source profile database",
        changed && folder == "0/Database" && profile == 1 && ready == 1);

  folder.clear();
  wire(account, folder);
  account->LoadMasterProfileForLogin();
  drain();
  check("login releases recursive profile locks for the closing loader",
        folder == "1/Database" && !profile && active == WINDOW_LOGIN_SCREEN && ready == 2);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  folder.clear();
  wire(account, folder);
  deleteFiles = true;
  const bool removed = account->DeleteProfile(1);
  drain();
  check("removing the active account closes the loader before erasing its identity",
        removed && folder == "1/Database" && !profile && account->m_profiles.size() == 1 &&
        deletedPaths == vector<string>{"0/1/"} && settingsWrites == 1);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  folder.clear();
  wire(account, folder);
  {
    unique_lock outer(account->m_critical);
    unique_lock inner(account->m_critical);
    account->LoadProfile(0);
    check("a caller's two outer locks are restored after the window closes",
          account->m_critical.IsLocked() && folder == "1/Database");
  }
  check("the loader can still read after every outer lock leaves", !account->m_critical.IsLocked());
  drain();

  folder.clear();
  wire(account, folder);
  duringCleanup = exchange(duringClose, {});
  account->LoadProfile(1);
  drain();
  check("database cleanup can finish its last read before remapping",
        folder == "0/Database" && profile == 1);

  start();
  account = settingsComponent.owner;
  account->m_profiles.push_back({33, "2"});
  bool accepted = true;
  duringClose = [&] { accepted = account->LoadProfile(2); };
  account->LoadProfile(1);
  drain();
  check("a nested login while the old view closes cannot load another account",
        !accepted && profile == 1 && mapped == 1 && loaded == 1 && started == 1 && ready == 1);

  start();
  account = settingsComponent.owner;
  duringClose = [&] { account->m_profiles[1].id = 33; };
  const bool replaced = account->LoadProfile(1);
  drain();
  check("a replacement at the same index is not the authorized account",
        !replaced && !profile && !loaded && !mapped && !started && !ready &&
        active == WINDOW_LOGIN_SCREEN && !windows.IsSwitchingProfile());

  start();
  account = settingsComponent.owner;
  duringClose = [&] { account->m_profiles[1].folder = "2"; };
  const bool redirected = account->LoadProfile(1);
  drain();
  check("a changed destination directory cancels the authorized switch",
        !redirected && !profile && !mapped && !loaded && active == WINDOW_LOGIN_SCREEN);

  start();
  account = settingsComponent.owner;
  duringClose = [&] { account->m_profiles[1].pin = "new"; };
  const bool relocked = account->LoadProfile(1);
  drain();
  check("a lock change while closing requires identification again",
        !relocked && !profile && !mapped && !loaded && active == WINDOW_LOGIN_SCREEN);

  start();
  account = settingsComponent.owner;
  const auto old = display.skin;
  old->localPreferences = "saving";
  disk[key(1, "skin.estuary")] = "second";
  duringClose = [&] { old->timer.TriggerSave(); old->timer.OnTimeout(); };
  account->LoadProfile(1);
  drain();
  old->localPreferences = "late";
  old->timer.OnTimeout();
  check("the source timer cannot write to the newly activated account",
        disk[key(1, "skin.estuary")] == "second" && profile == 1 &&
        display.skin->localPreferences == "second");
}

void checkProfileRetry()
{
  for (bool settingsFailure : {true, false})
  {
    start();
    auto account = settingsComponent.owner;
    account->LoadProfile(1);
    drain();
    settingsOk = !settingsFailure;
    databaseOk = settingsFailure;
    const bool failed = !account->LoadProfile(0);
    drain();
    const bool retry = account->LoadProfile(0);
    drain();
    check(settingsFailure ? "the master retry must still open settings"
                          : "the master retry must still open databases",
          failed && !retry && active == WINDOW_LOGIN_SCREEN && started == 1 && ready == 1);
    settingsOk = databaseOk = true;
    const auto oldLoaded = loaded;
    const auto oldOpened = databaseOpened;
    const bool valid = account->LoadProfile(0);
    drain();
    check(settingsFailure ? "repaired master settings are read before activation"
                          : "a repaired master database opens before activation",
          valid && loaded == oldLoaded + 1 && databaseOpened == oldOpened + 1 && !profile &&
          started == 2 && ready == 2 && active == WINDOW_HOME);
  }

  start();
  auto account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  settingsOk = false;
  account->LoadMasterProfileForLogin();
  drain();
  settingsOk = true;
  account->LoadMasterProfileForLogin();
  drain();
  check("temporary master login retries its failed settings but cannot open Home",
        !profile && loaded == 2 && databaseOpened == 2 && ready == 2 &&
        active == WINDOW_LOGIN_SCREEN && started == 1 && account->m_lastUsedProfile == 1);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  deleteFiles = true;
  databaseOk = false;
  const bool removed = account->DeleteProfile(1);
  drain();
  check("a failed master switch cannot remove a profile or save its incomplete settings",
        !removed && deletedPaths.empty() && !settingsWrites && account->m_profiles.size() == 2 &&
        active == WINDOW_LOGIN_SCREEN && !account->m_pendingWindow);

  start();
  account = settingsComponent.owner;
  check("an active master profile keeps its fast path", account->LoadProfile(0) &&
        !mapped && !loaded && !databaseOpened);
  drain();
  languageOk = false;
  const bool failedLanguage = !account->LoadProfile(0);
  drain();
  languageOk = true;
  const bool repaired = account->LoadProfile(0);
  drain();
  check("a language retry keeps already initialized databases and can complete",
        failedLanguage && repaired && !loaded && !databaseOpened && active == WINDOW_HOME &&
        started == 2 && ready == 2);
}

void checkProfileMessages()
{
  auto& windows = display.wm;
  start();
  auto account = settingsComponent.owner;
  account->m_profiles.push_back({33, "2"});
  duringClose = [&]
  {
    deliverProfile(33);
    account->LoadMasterProfileForLogin();
  };
  deliverProfile(17);
  drain();
  check("a nested load message cannot stop services or select a different account",
        started == 1 && loaded == 1 && serviceStops == 1 && profile == 1 && ready == 1);

  start();
  account = settingsComponent.owner;
  duringClose = [&]
  {
    queue.push_back("ReloadSkin(confirm)");
    drain();
  };
  account->LoadProfile(1);
  drain();
  check("a reload during window closure cannot confirm the old account",
        history.size() == 2 && !prompts && !starts && ready == 1 && viewed.size() == 1);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  bool waited{};
  duringClose = [&]
  {
    account->FinishProfileWindow(true);
    waited = !ready && windows.IsSwitchingProfile();
  };
  account->LoadProfile(0);
  drain();
  check("a retired pending window cannot open the previous account during closure",
        waited && ready == 1 && !profile && active == WINDOW_HOME);

  start();
  account = settingsComponent.owner;
  duringServices = [&] { deliverProfile(0); };
  account->LoadProfile(1);
  drain();
  check("a nested login cannot interrupt service startup",
        started == 1 && loaded == 1 && serviceStops == 1 && profile == 1 && ready == 1);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  account->m_profiles[1].pin = "changed";
  drain();
  check("a changed PIN before the deferred window opens returns to login",
        active == WINDOW_LOGIN_SCREEN && viewed.empty() && !ready &&
        !account->m_pendingWindow && !windows.IsSwitchingProfile());

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  ready = 0;
  duringClose = [&] { account->m_profiles[1].folder = "3"; };
  const bool canceled = !account->LoadProfile(0);
  drain();
  check("a changed source is not a valid profile to leave",
        canceled && active == WINDOW_LOGIN_SCREEN && !ready && profile == 1);

  start();
  account = settingsComponent.owner;
  duringCleanup = [&] { account->m_profiles[1].id = 39; };
  const bool invalid = !account->LoadProfile(1);
  drain();
  check("a changed target during cleanup cannot inherit the login",
        invalid && !mapped && !ready && !started && active == WINDOW_LOGIN_SCREEN);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  deleteFiles = true;
  duringDelete = [&] { account->m_profiles[1].id = 35; };
  const bool removed = account->DeleteProfile(1);
  drain();
  check("the deletion prompt cannot authorize the replacement of a profile",
        !removed && deletedPaths.empty() && account->m_profiles.size() == 2 && profile == 1);

  start();
  account = settingsComponent.owner;
  account->m_profiles[0].pin = "protected";
  account->LoadProfile(1);
  drain();
  viewed.clear();
  const bool switched = account->DeleteProfile(1);
  drain();
  check("removing a profile cannot open a locked master account",
        switched && !profile && active == WINDOW_LOGIN_SCREEN && viewed.empty() &&
        !settingsWrites && deletedPaths.empty() && !g_passwordManager.bMasterUser);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  account->LoadProfile(0);
  account->LoadMasterProfileForLogin();
  drain();
  check("logging out during a queued master switch cannot open Home",
        !profile && active == WINDOW_LOGIN_SCREEN && ready == 2 && !windows.IsSwitchingProfile());

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  handleReady(*app, {GUI_MSG_NOTIFY_ALL, WINDOW_SETTINGS_PROFILES, 0, GUI_MSG_UI_READY});
  check("a retired user interface message cannot enable add-ons while switching",
        windows.IsSwitchingProfile() && !configured);
  drain();
  handleReady(*app, {GUI_MSG_NOTIFY_ALL, WINDOW_SETTINGS_PROFILES, 0, GUI_MSG_UI_READY});
  check("the current readiness message still enables add-ons once", configured == 1);

  start();
  settingsOk = false;
  account = settingsComponent.owner;
  account->LoadProfile(1);
  handleReady(*app, {GUI_MSG_NOTIFY_ALL, WINDOW_SETTINGS_PROFILES, 0, GUI_MSG_UI_READY});
  check("a stale readiness message cannot configure a failed account",
        active == WINDOW_LOGIN_SCREEN && !configured && !ready &&
        !g_passwordManager.bMasterUser);
}

void checkProfileStorage()
{
  auto& windows = display.wm;
  start();
  auto account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  deleteFiles = true;
  settingsOk = false;
  readyWrites = 0;
  const bool removed = account->DeleteProfile(1);
  drain();
  check("a failed settings load cannot save or erase the account being removed",
        !removed && account->m_profiles.size() == 2 && !settingsWrites && deletedPaths.empty() &&
        active == WINDOW_LOGIN_SCREEN && !readyWrites);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  deleteFiles = true;
  languageOk = false;
  const bool lostLanguage = account->DeleteProfile(1);
  drain();
  check("a language failure cannot commit an active profile deletion",
        !lostLanguage && account->m_profiles.size() == 2 && !settingsWrites && deletedPaths.empty() &&
        active == WINDOW_LOGIN_SCREEN);
  languageOk = true;
  const auto initialized = databaseOpened;
  account->LoadMasterProfileForLogin();
  drain();
  check("temporary login after a language failure reuses the initialized database",
        databaseOpened == initialized && ready == 2 && active == WINDOW_LOGIN_SCREEN);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  deleteFiles = true;
  settingsWriteOk = false;
  const bool saved = account->DeleteProfile(1);
  drain();
  check("failed settings persistence leaves both profiles and their files",
        !saved && account->m_profiles.size() == 2 && settingsWrites == 1 && deletedPaths.empty());

  start();
  account = settingsComponent.owner;
  deleteFiles = true;
  profileWriteOk = false;
  account->m_autoLoginProfile = 1;
  account->m_lastUsedProfile = 1;
  const bool persisted = account->DeleteProfile(1);
  check("a failed profile list write cannot delete files or change account indexes",
        !persisted && account->m_profiles.size() == 2 && deletedPaths.empty() &&
        account->m_autoLoginProfile == 1 && account->m_lastUsedProfile == 1);

  start();
  account = settingsComponent.owner;
  account->m_profiles.push_back({33, "2"});
  account->LoadProfile(2);
  drain();
  account->m_lastUsedProfile = 2;
  account->m_autoLoginProfile = 2;
  const bool shifted = account->DeleteProfile(1);
  check("deleting a preceding profile preserves the current account and its directory",
        shifted && account->m_currentProfile == 1 && account->m_autoLoginProfile == 1 &&
        account->m_lastUsedProfile == 1 && profile == 2 && deletedPaths.empty());

  start();
  account = settingsComponent.owner;
  deleteFiles = true;
  const bool master = account->DeleteProfile(0);
  check("the master itself cannot be removed", !master && deletedPaths.empty() &&
        account->m_profiles.size() == 2);

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  readyWrites = 0;
  databaseOk = false;
  account->LoadMasterProfileForLogin();
  drain();
  queue.push_back("ReloadSkin(confirm)");
  drain();
  check("a failed temporary database load cannot save the mapping or accept a stale reload",
        active == WINDOW_LOGIN_SCREEN && !readyWrites && !prompts && !windows.IsSwitchingProfile());
  databaseOk = true;
  account->LoadMasterProfileForLogin();
  drain();
  check("a database retry restores only temporary login and keeps the last user",
        !profile && active == WINDOW_LOGIN_SCREEN && started == 1 &&
        account->m_lastUsedProfile == 1 && ready == 2);
}

void checkRetiredTimer()
{
  start();
  auto account = settingsComponent.owner;
  disk[key(1, "skin.estuary")] = "retiring";
  account->LoadProfile(1);
  drain();
  const auto old = display.skin;
  old->timer.TriggerSave();
  const bool pending = old->timer.m_timer.running;
  deleteFiles = true;
  const bool removed = account->DeleteProfile(1);
  drain();
  old->timer.TriggerSave();
  old->timer.OnTimeout();
  check("a retired 500 ms save cannot recreate the removed account's directory",
        pending && removed && !old->timer.m_timer.running && !disk.contains(key(1, "skin.estuary")) &&
        disk[key(0, "skin.estuary")] == "alpha" && deletedPaths == vector<string>{"0/1/"});
}


void checkLateMessages()
{
  start();
  auto account = settingsComponent.owner;
  duringReinit = [&] { account->m_profiles[1].pin = "changed"; };
  const bool reinit = account->LoadProfile(1);
  drain();
  check("a new PIN during add-on discovery prevents service startup",
        !reinit && !ready && !started && !account->m_pendingWindow &&
        active == WINDOW_LOGIN_SCREEN && app->handling->ProfileLoadFailed());

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  deleteFiles = true;
  duringServices = [&] { account->m_profiles[0].pin = "changed"; };
  const bool removed = account->DeleteProfile(1);
  drain();
  check("a master lock change during startup cancels removal before saving settings",
        !removed && account->m_profiles.size() == 2 && !settingsWrites && deletedPaths.empty() &&
        active == WINDOW_LOGIN_SCREEN && app->handling->ProfileLoadFailed());

  start();
  account = settingsComponent.owner;
  duringClose = [&] { account->m_profiles[0].id = 43; };
  const bool interrupted = !account->LoadProfile(0);
  drain();
  const bool valid = account->LoadProfile(0);
  drain();
  check("a replaced master cannot reuse its predecessor's database",
        interrupted && valid && loaded == 1 && databaseOpened == 1 && active == WINDOW_HOME &&
        !app->handling->ProfileLoadFailed());

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  account->LoadProfile(0);
  account->m_profiles[0].id = 44;
  drain();
  const bool first = active == WINDOW_LOGIN_SCREEN && app->handling->ProfileLoadFailed();
  const auto opens = databaseOpened;
  account->LoadProfile(0);
  drain();
  check("deferred replacement of the master cannot reuse the old database",
        first && databaseOpened == opens + 1 && active == WINDOW_HOME &&
        !app->handling->ProfileLoadFailed());

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  duringActivation = [&] { deliverProfile(0); };
  drain();
  check("a profile message during deferred activation cannot change the account",
        profile == 1 && loaded == 1 && started == 1 && ready == 1 && active == WINDOW_HOME);

  start();
  account = settingsComponent.owner;
  bool declined{};
  duringClose = [&]
  {
    declined = !account->DeleteProfile(1);
    account->LogOff();
  };
  account->LoadProfile(1);
  drain();
  check("neither sign-out nor deletion can interrupt the closing view",
        declined && profile == 1 && started == 1 && ready == 1 &&
        account->m_profiles.size() == 2 && active == WINDOW_HOME && !playerStops);
  AE::SOUND::equalizer.clear();
  account->LogOff();
  drain();
  // The master's settings are loaded for the login screen. Nobody is in yet.
  check("sign-out stops the sound before its equalizer, and the login screen has none",
        AE::SOUND::equalizer == vector<string>{"leave 1 stopped", "leave 1 stopped"});
  check("sign-out works after the switch and keeps the next login temporary",
        !profile && ready == 2 && started == 1 && playerStops == 1 &&
        account->m_lastUsedProfile == 1 && active == WINDOW_LOGIN_SCREEN);
  AE::SOUND::equalizer.clear();
  account->LoadProfile(1);
  drain();
  check("the equalizer of an account starts once, after its profile is loaded",
        AE::SOUND::equalizer == vector<string>{"leave 0 stopped", "enter 1"});

  start();
  account = settingsComponent.owner;
  account->LoadProfile(1);
  drain();
  const auto retiring = display.skin;
  retiring->timer.TriggerSave();
  bool available{};
  duringTimerStop = [&]
  {
    thread callback([&]
    {
      unique_lock profileLock(account->m_critical, try_to_lock);
      unique_lock handlerLock(retiring->timer.m_critical, try_to_lock);
      unique_lock settingsLock(retiring->m_settingsCritical, try_to_lock);
      available = profileLock && handlerLock && settingsLock && deletedPaths.empty();
    });
    callback.join();
  };
  deleteFiles = true;
  const bool saved = account->DeleteProfile(1);
  drain();
  check("stopping an old timer waits outside all three locks before removing its files",
        saved && available && deletedPaths == vector<string>{"0/1/"});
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

  for (const string id : {"skin.hades", "skin.previous"})
  {
    const bool own = id == "skin.hades";
    start(id);
    ReloadSkin({});
    check(own ? "the look is told of its skin" : "the look is told of another skin", CHadesLook::worn == id && display.skin->ID() == id);
    CHadesLook::themes = 0;
    current()->entries.at(S::SETTING_LOOKANDFEEL_SKINCOLORS)->SetValue("teal");
    check(own ? "another theme of the skin of Hades needs no other window" : "another theme of any other skin loads it again",
          queue.size() == (own ? 0u : 1u) && CHadesLook::themes == (own ? 1 : 0));
    drain();
  }

  start();
  options(Layout::SHARED);
  ReloadSkin({});
  check("the same available control still gets the focus",
        active == WINDOW_OPTIONS && display.wm.opened && display.wm.surface.GetFocusedControlID() == 200);
  start();
  options(Layout::SHARED);
  saveControl = false;
  ReloadSkin({});
  check("an unconditional default still wins",
        active == WINDOW_OPTIONS && display.wm.opened && display.wm.surface.GetFocusedControlID() == 100);

  start();
  options(Layout::ABSENT);
  ReloadSkin({});
  check("a missing control never strips focus from the destination default",
        active == WINDOW_OPTIONS && display.wm.opened && display.wm.surface.GetFocusedControlID() == 100);
  start();
  options(Layout::HIDDEN);
  ReloadSkin({});
  check("a disabled control never strips focus from the destination default",
        active == WINDOW_OPTIONS && display.wm.opened && display.wm.surface.GetFocusedControlID() == 100);
  start();
  options(Layout::ABSENT);
  choose("skin.preview");
  drain();
  check("cancelling an appearance with different controls keeps a usable focus",
        shows("skin.estuary") && prompts == 1 && active == WINDOW_OPTIONS && display.wm.opened &&
        display.wm.surface.GetFocusedControlID() == 100);

  start();
  options(Layout::SHARED);
  removeOptions = true;
  ReloadSkin({});
  check("a vanished custom window opens Home even when history still names Home",
        display.wm.opened && active == WINDOW_HOME && display.wm.surface.GetFocusedControlID() == 100);
  start();
  options(Layout::SHARED);
  refuseOptions = true;
  ReloadSkin({});
  check("an unavailable destination opens Home with its own focus",
        display.wm.opened && active == WINDOW_HOME && display.wm.surface.GetFocusedControlID() == 100);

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
  answer.confirmed = true;
  choose("skin.preview");
  drain();
  check("a skin that was kept is written at once",
        shows("skin.preview") && settingsWrites == 1 && skinWritten == "skin.preview");
  start("skin.previous");
  choose("skin.preview");
  drain();
  check("a skin that was not kept is not written", shows("skin.previous") && !settingsWrites);
  start("skin.previous");
  answer.confirmed = true;
  duringDialog = [] { choose("skin.other"); };
  choose("skin.preview");
  drain();
  check("of two choices only the one that stays is written",
        shows("skin.other") && settingsWrites == 1 && skinWritten == "skin.other");

  start("skin.previous");
  options(Layout::SHARED);
  choose("skin.preview");
  dispatchOne();
  choose("skin.other");
  drain();
  check("a distinct preview before return restores the last accepted appearance and focus",
        shows("skin.previous") && prompts == 2 && !starts && style() == first &&
        display.wm.opened && display.wm.surface.GetFocusedControlID() == 200);
  checkHome();
  checkPendingDocuments();
  checkProfileSession();
  checkProfileEdgeCases();
  checkInputRemoval();
  checkProfileHandoff();
  checkProfileTarget();
  checkProfileTiming();
  checkProfileStartWindow();
  checkProfileCycle();
  checkProfileRetry();
  checkProfileMessages();
  checkProfileStorage();
  checkRetiredTimer();
  checkLateMessages();
  cout << "SKIN CHOICE " << (failures ? "FAILED" : "PASSED") << " (" << failures << " failed)\n";
  return failures ? 1 : 0;
}
