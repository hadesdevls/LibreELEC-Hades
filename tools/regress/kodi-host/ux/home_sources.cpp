// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Simulate the surrounding UI services, without loading a skin, add-on or interpreter.
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Strings = std::vector<std::string>;
enum
{
  WINDOW_INVALID = 9999, WINDOW_HOME = 10000, WINDOW_SETTINGS_MENU = 10004, WINDOW_VIDEO_NAV = 10025,
  WINDOW_SKIN_SETTINGS = 10035, WINDOW_MUSIC_NAV = 10502, WINDOW_DIALOG_SELECT = 12000,
  GUI_MSG_NOTIFY_ALL, GUI_MSG_WINDOW_RESET, GUI_MSG_UPDATE_SOURCES, GUI_MSG_REFRESH_THUMBS,
  GUI_MSG_LABEL_RESET, GUI_MSG_SETFOCUS, ACTION_NAV_BACK, ACTION_PREVIOUS_MENU,
  GUI_MSG_WINDOW_INIT, GUI_MSG_FOCUSED, GUI_MSG_ITEM_SELECT, CONTAINER_ISUPDATING,
  INFOFLAG_LISTITEM_ABSOLUTE, WINDOW_PREVIOUS, WINDOW_NEXT, WINDOW_FULLSCREEN_VIDEO,
  Video = 1, Audio = 2, Totals = 4
};

struct Checks
{
  int failed{}, total{};
  void operator()(const char* label, bool ok)
  {
    ++total;
    if (!ok)
    {
      ++failed;
      std::fprintf(stderr, "Home sources: %s\n", label);
    }
  }
} editor, profiles, availability, searches, focus, returns;

struct Trace
{
  int extensions{}, favourites{}, reads{}, writes{}, attached{}, resets{}, focusEvents{};
  Strings matched;
  std::vector<std::pair<int, Strings>> opened;
  bool Quiet() const { return !extensions && !favourites && !attached && opened.empty(); }
} trace;

struct CURL
{
  std::string path;
  std::string Get() const { return path; }
  void SetOptions(const std::string& options) { path = path.substr(0, path.find('?')) + options; }
  std::string Authority() const
  {
    const auto start = path.find("://") + 3;
    return path.substr(start, path.find_first_of("/?", start) - start);
  }
  std::string GetHostName() const
  {
    const auto host = Authority().substr(Authority().rfind('@') + 1);
    return host.substr(0, host.find(':'));
  }
  bool HasPort() const { return Authority().find(':') != std::string::npos; }
  std::string GetDomain() const { return {}; }
  std::string GetUserName() const { return Authority().find('@') == std::string::npos ? "" : "user"; }
  std::string GetPassWord() const { return {}; }
  std::string GetProtocolOptions() const { return path.find('|') == std::string::npos ? "" : "opt"; }
};

namespace StringUtils
{
void ToLower(std::string& s)
{
  for (char& c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}
bool EqualsNoCase(const std::string& a, const std::string& b) { return a == b; }
}

namespace KODI::UTILITY
{
struct CDigest
{
  enum class Type { SHA256 };
  static std::string Calculate(Type, const std::string& path)
  {
    // Opaque identities for the small set of fixtures. Digest correctness is outside this test.
    static std::map<std::string, std::string> ids;
    if (!ids.contains(path))
    {
      if (ids.size() >= 16)
        std::abort();
      ids.emplace(path, std::string(64, "ABCDEF0123456789"[ids.size()]));
    }
    return ids.at(path);
  }
};
}

template<class Event> struct EventsFor
{
  std::map<const void*, std::function<void(const Event&)>> handlers;
  void Subscribe(const void* owner, std::function<void(const Event&)> callback)
  {
    if (!handlers.emplace(owner, std::move(callback)).second)
      std::abort();
  }
  void Unsubscribe(const void* owner)
  {
    if (handlers.erase(owner) != 1)
      std::abort();
  }
  void Publish(const Event& event)
  {
    for (const auto& [owner, callback] : handlers)
      callback(event);
  }
};

namespace ADDON
{
struct AddonEvent
{
  std::string addonId;
  explicit AddonEvent(std::string id) : addonId(std::move(id)) {}
  virtual ~AddonEvent() = default;
};
namespace AddonEvents
{
struct Disabled : AddonEvent { using AddonEvent::AddonEvent; };
struct ReInstalled : AddonEvent { using AddonEvent::AddonEvent; };
struct UnInstalled : AddonEvent { using AddonEvent::AddonEvent; };
struct MetadataChanged : AddonEvent { using AddonEvent::AddonEvent; };
}
struct Addon
{
  virtual ~Addon() = default;
  std::string id, name, icon;
  std::string ID() const { return id; }
  std::string Name() const { return name; }
  std::string Icon() const { return icon; }
};
struct CPluginSource : Addon
{
  enum class Content { VIDEO };
  bool video{}, multiple{};
  bool Provides(Content) const { return video; }
  bool ProvidesSeveral() const { return multiple; }
};
enum class AddonType { PLUGIN };
using VECADDONS = std::vector<std::shared_ptr<Addon>>;
struct Manager
{
  VECADDONS installed;
  EventsFor<AddonEvent> events;
  auto& Events() { return events; }
  bool GetAddons(VECADDONS& sources, AddonType)
  {
    ++trace.extensions;
    sources = installed;
    return true;
  }
  void Install(std::string id, std::string label, std::string icon, bool video, bool multiple)
  {
    auto plugin = std::make_shared<CPluginSource>();
    plugin->id = id;
    plugin->name = label;
    plugin->icon = icon;
    plugin->video = video;
    plugin->multiple = multiple;
    installed.push_back(plugin);
  }
};
struct CSkinInfo
{
  std::string id{"skin.hades"};
  std::map<std::string, std::string> values;
  std::map<int, std::string> names;
  std::string ID() const { return id; }
  int TranslateString(const std::string& name)
  {
    names.emplace(names.size() + 1, name);
    return static_cast<int>(names.size());
  }
  std::string GetString(int id)
  {
    ++trace.reads;
    return values[names.at(id)];
  }
  void SetString(int id, const std::string& value)
  {
    ++trace.writes;
    values[names.at(id)] = value;
  }
};
}

struct CFavouritesURL
{
  enum class Action { ACTIVATE_WINDOW, PLAY_MEDIA, RUN_SCRIPT };
  std::string path;
  bool IsValid() const { return !path.starts_with("invalid:"); }
  Action GetAction() const
  {
    if (path.starts_with("play:"))
      return Action::PLAY_MEDIA;
    return path.starts_with("script:") ? Action::RUN_SCRIPT : Action::ACTIVATE_WINDOW;
  }
  int GetWindowID() const { return path.starts_with("music:") ? WINDOW_MUSIC_NAV : WINDOW_VIDEO_NAV; }
  std::string GetTarget() const { return path.substr(path.find(':') + 1); }
};
struct CGUIListItem { virtual ~CGUIListItem() = default; };
struct CFileItem : CGUIListItem
{
  std::string path, label;
  CFileItem(std::string p, std::string l) : path(std::move(p)), label(std::move(l)) {}
  const std::string& GetPath() const { return path; }
  std::string GetLabel() const { return label; }
};
using CFileItemList = std::vector<std::shared_ptr<CFileItem>>;
struct CFavouritesService
{
  struct FavouritesUpdated {};
  EventsFor<FavouritesUpdated> events;
  CFileItemList saved;
  auto& Events() { return events; }
  void GetAll(CFileItemList& result) { ++trace.favourites; result = saved; }
  void Add(std::string name, std::string path, std::string kind = "folder")
  {
    saved.push_back(std::make_shared<CFileItem>(kind + ":" + path, name));
  }
};

struct Profile
{
  int id{7};
  bool video{}, addons{}, files{};
  bool videoLocked() const { return video; }
  bool addonmanagerLocked() const { return addons; }
  bool filesLocked() const { return files; }
  int getId() const { return id; }
  const Profile& GetCurrentProfile() const { return *this; }
  Profile* GetProfileManager() { return this; }
  struct Database { std::string type; };
  Database m_databaseVideo, m_databaseMusic;
  Profile* GetAdvancedSettings() { return this; }
};
struct Password
{
  bool master{}, allowEdit{true};
  bool IsMasterLockUnlocked(bool prompt) const
  {
    if (prompt)
      std::abort();
    return master;
  }
  bool CheckMenuLock(int id) const { return id == WINDOW_SETTINGS_MENU && allowEdit; }
} g_passwordManager;
struct CMediaSource
{
  std::string folder;
  bool locked;
  const CMediaSource& GetLockInfo() const { return *this; }
  bool IsLocked() const { return locked; }
};
struct CMediaSourceSettings
{
  std::vector<CMediaSource> shares;
  bool available{true};
  static CMediaSourceSettings& GetInstance() { static CMediaSourceSettings settings; return settings; }
  std::vector<CMediaSource>* GetSources(const std::string& type)
  {
    return available && type == "video" ? &shares : nullptr;
  }
};
struct CUtil
{
  static int GetMatchingSource(const std::string& path, std::vector<CMediaSource>& shares, bool&)
  {
    trace.matched.push_back(path);
    const auto it = std::ranges::find(shares, path, &CMediaSource::folder);
    return it == shares.end() ? -1 : static_cast<int>(it - shares.begin());
  }
};

struct CGUIDialogSelect
{
  struct Step
  {
    std::string label;
    std::function<void()> beforeClose{};
  };
  std::deque<Step> plan;
  std::vector<Strings> history;
  Strings entries;
  int selected{-1};
  bool active{};
  void Reset() { entries.clear(); selected = -1; }
  bool IsActive() const { return active; }
  void SetHeading(const std::string&) {}
  void Add(const std::string& text) { entries.push_back(text); }
  void SetSelected(int i) { selected = i; }
  void Open()
  {
    active = true;
    history.push_back(entries);
    if (plan.empty())
      std::abort();
    auto [label, callback] = std::move(plan.front());
    plan.pop_front();
    const auto found = std::ranges::find(entries, label);
    if (label.empty())
      selected = -1;
    else if (found == entries.end())
    {
      std::fprintf(stderr, "Missing dialog option: %s\n", label.c_str());
      std::abort();
    }
    else
      selected = static_cast<int>(found - entries.begin());
    if (callback)
      callback();
    active = false;
  }
  bool IsConfirmed() const { return selected >= 0; }
  int GetSelectedItem() const { return selected; }
};

namespace KODI::GUILIB::GUIINFO
{
struct CGUIInfo
{
  int code, window;
};
}
struct Windows
{
  int previous{WINDOW_INVALID}, next{WINDOW_INVALID};
  bool modal{};
  bool HasModalDialog(bool) const { return modal; }
  auto& GetInfoProviders() { return *this; }
  auto& GetGUIControlsInfoProvider() { return *this; }
  bool GetBool(bool& value, const CGUIListItem*, int context,
               const KODI::GUILIB::GUIINFO::CGUIInfo& info) const
  {
    if ((info.code != WINDOW_PREVIOUS && info.code != WINDOW_NEXT) || context != WINDOW_HOME)
      std::abort();
    value = (info.code == WINDOW_PREVIOUS ? previous : next) == info.window;
    return true;
  }
  int active{WINDOW_HOME};
  bool switching{};
  CGUIDialogSelect dialog;
  template<class T> T* GetWindow(int id) { return id == WINDOW_DIALOG_SELECT ? &dialog : nullptr; }
  int GetActiveWindow() const { return active; }
  bool IsSwitchingProfile() const { return switching; }
  void SwitchToFullScreen() { std::abort(); }
  // This is deliberately the only activation API. No command strings are interpreted.
  void ActivateWindow(int window, const Strings& params) { trace.opened.emplace_back(window, params); }
};
struct CGUIComponent
{
  std::shared_ptr<ADDON::CSkinInfo> skin{std::make_shared<ADDON::CSkinInfo>()};
  Windows windows;
  auto GetSkinInfo() const { return skin; }
  auto& GetWindowManager() { return windows; }
  auto& GetInfoManager() { return windows; }
};
struct CApplicationPlayer
{
  bool IsPlaying() const { return false; }
  bool IsRemotePlaying() const { return false; }
  bool HasAudio() const { return false; }
};
struct Broker
{
  bool processThread{true};
  ADDON::Manager extensions;
  CFavouritesService favourites;
  CGUIComponent gui;
  Profile profile;
  bool IsProcessThread() const { return processThread; }
  template<class T> const T* GetComponent() const { static T component; return &component; }
  const Broker& GetLocalizeStrings() const { return *this; }
  std::string Get(int id) const { return std::to_string(id); }
} state;
struct CServiceBroker
{
  static auto* GetAppMessenger() { return &state; }
  static auto& GetAppComponents() { return state; }
  static auto& GetResourcesComponent() { return state; }
  static auto* GetGUI() { return &state.gui; }
  static auto* GetSettingsComponent() { return &state.profile; }
  static auto& GetAddonMgr() { return state.extensions; }
  static auto& GetFavouritesService() { return state.favourites; }
};

struct CVariant
{
  std::string value;
  const std::string& asString() const { return value; }
};
struct CJob {};
struct CAction
{
  int id;
  int GetID() const { return id; }
  unsigned int GetHoldTime() const { return 0; }
};
struct CGUIMessage
{
  int message, sender, target, first{}, second{};
  int GetMessage() const { return message; }
  int GetControlId() const { return target; }
  int GetSenderId() const { return sender; }
  int GetParam1() const { return first; }
  int GetParam2() const { return second; }
};
struct CDirectoryProvider
{
  std::string url;
  CDirectoryProvider(std::string path, int parent) : url(std::move(path))
  {
    if (parent != WINDOW_HOME)
      std::abort();
    ++trace.attached;
  }
};
struct CGUIControl
{
  int id{};
  bool focusable{};
  virtual ~CGUIControl() = default;
  int GetID() const { return id; }
  virtual bool CanFocus() const { return focusable; }
};
struct CGUIBaseContainer : CGUIControl
{
  std::unique_ptr<CDirectoryProvider> provider;
  bool canFocus{}, updating{};
  int selected{};
  CFileItemList items;
  void SetListProvider(std::unique_ptr<CDirectoryProvider> next)
  {
    provider = std::move(next);
    updating = !!provider;
    canFocus = false;
  }
  bool CanFocus() const override { return canFocus; }
  bool GetCondition(int condition, int) const
  {
    if (condition != CONTAINER_ISUPDATING)
      std::abort();
    return updating;
  }
  int GetSelectedItem() const { return selected; }
  std::shared_ptr<CGUIListItem> GetListItem(int offset, unsigned int flags = 0) const
  {
    const int index = (flags & INFOFLAG_LISTITEM_ABSOLUTE) ? offset : offset + selected;
    return index >= 0 && index < static_cast<int>(items.size()) ? items[index] : nullptr;
  }
  void Fetch(const Strings& paths, bool enable = true)
  {
    if (!provider)
      return;
    items.clear();
    for (const auto& path : paths)
      items.push_back(std::make_shared<CFileItem>(path, "Same title"));
    if (!items.empty())
      selected = std::min(selected, static_cast<int>(items.size()) - 1);
    updating = false;
    canFocus = enable && !items.empty();
  }
  bool OnMessage(const CGUIMessage& message)
  {
    if (message.target != 28113)
      return false;
    if (message.message == GUI_MSG_ITEM_SELECT)
    {
      if (message.first >= 0 && message.first < static_cast<int>(items.size()))
        selected = message.first;
      return true;
    }
    if (provider || message.message != GUI_MSG_LABEL_RESET)
      return false;
    // CGUIBaseContainer::Reset clears the listing but retains the cursor.
    items.clear();
    ++trace.resets;
    return true;
  }
};
struct CGUIListContainer : CGUIBaseContainer {};
struct CGUIWindow
{
  CGUIListContainer row;
  CGUIBaseContainer* source{&row};
  std::map<std::string, std::string> properties;
  std::set<int> visible{28104, 28105, 28112};
  int focused{9000};
  int m_defaultControl{9000};
  bool m_active{true}, clearQueued{};
  CGUIControl previous;
  CGUIControl* GetFocusedControl()
  {
    if (!focused)
      return nullptr;
    if (focused == 28113)
    {
      row.id = focused;
      return &row;
    }
    previous.id = focused;
    previous.focusable = focused == m_defaultControl || visible.contains(focused);
    return &previous;
  }
  virtual bool DeferDefaultFocus(int) { return false; }
  void ApplyFallback()
  {
#include "fallback.inc"
  }
  virtual ~CGUIWindow() = default;
  int m_lastControlID{}, savedIndex{};
  virtual void OnInitWindow()
  {
    row.OnMessage(CGUIMessage{GUI_MSG_ITEM_SELECT, WINDOW_HOME, 28113, savedIndex});
    focused = m_lastControlID ? m_lastControlID : 9000;
  }
  virtual void OnDeinitWindow(int)
  {
    m_lastControlID = focused;
    savedIndex = row.GetSelectedItem();
    focused = 0;
  }
  virtual void OnWindowUnload() {}
  void Unload() { OnWindowUnload(); }
  virtual void FrameMove() {}
  virtual bool OnAction(const CAction&) { return false; }
  virtual bool OnMessage(CGUIMessage& msg)
  {
    if (msg.message == GUI_MSG_WINDOW_INIT)
    {
      OnInitWindow();
      return true;
    }
    if (msg.message == GUI_MSG_SETFOCUS)
    {
      // Home.xml queues its onfocus action when the menu receives focus.
      if (focused != m_defaultControl && msg.target == m_defaultControl && !Prop("Index").empty())
        clearQueued = true;
      CGUIMessage changed(GUI_MSG_FOCUSED, GetID(), msg.target);
      return OnMessage(changed);
    }
    if (msg.message != GUI_MSG_FOCUSED)
      return false;
    focused = msg.target;
    ++trace.focusEvents;
    return true;
  }
  int GetID() const { return WINDOW_HOME; }
  bool IsActive() const { return state.gui.windows.active == GetID(); }
  int GetFocusedControlID() const { return focused; }
  CGUIControl* GetFirstFocusableControl(int id) { return visible.contains(id) ? &row : nullptr; }
  CGUIControl* GetControl(int id) { return id == 28113 ? source : nullptr; }
  void SetProperty(const std::string& key, const std::string& value) { properties[key] = value; }
  CVariant GetProperty(const std::string& key) const
  {
    const auto item = properties.find(key);
    return {item == properties.end() ? "" : item->second};
  }
  std::string Prop(const std::string& key) { return properties["Hades.Home." + key]; }
};
namespace ANNOUNCEMENT
{
enum AnnouncementFlag { AudioLibrary, VideoLibrary };
struct IAnnouncer
{
  virtual void Announce(AnnouncementFlag, const std::string&, const std::string&, const CVariant&) = 0;
};
}
struct IJobCallback { virtual void OnJobComplete(unsigned int, bool, CJob*) = 0; };

#include "HomeSources.cpp"
#include "callbacks.inc"

CGUIWindowHome::CGUIWindowHome() : m_updateRA(0) {}
CGUIWindowHome::~CGUIWindowHome() = default;
void CGUIWindowHome::AddRecentlyAddedJobs(int) {}
void CGUIWindowHome::OnJobComplete(unsigned int, bool, CJob*) {}
void CGUIWindowHome::Announce(ANNOUNCEMENT::AnnouncementFlag, const std::string&,
                            const std::string&, const CVariant&) {}

namespace
{
const std::string alpha = "plugin://plugin.video.alpha/";
const std::string mixed = "plugin://plugin.video.mix/?content_type=video";
const std::string folder = alpha + "find?value=$INFO[Player.Title],A,$VAR[X]";
const std::string another = alpha + "category/fire";
auto& shares = CMediaSourceSettings::GetInstance();
auto& windows = state.gui.windows;
auto& dialog = windows.dialog;

std::string& Saved(int id = 7)
{
  return state.gui.skin->values["hades.home.sources." + std::to_string(id)];
}

bool Opened(const std::string& path, bool search = false)
{
  Strings expected{path, "return"};
  if (search)
    expected.push_back("search");
  return trace.opened.size() == 1 && trace.opened[0].first == WINDOW_VIDEO_NAV &&
         trace.opened[0].second == expected;
}

struct Home : CGUIWindowHome
{
  Home()
  {
    if (!state.extensions.events.handlers.empty() || !state.favourites.events.handlers.empty() ||
        !dialog.plan.empty())
      std::abort();
    trace = {};
    shares = {};
    state = {};
    g_passwordManager = {};
    state.extensions.Install("plugin.video.alpha", "Alpha", "special://skin/icon.png", true, false);
    state.extensions.Install("plugin.video.mix", "Mix", "https://example.invalid/image", true, true);
    state.extensions.Install("plugin.audio", "Audio", "", false, false);
    state.extensions.installed.push_back(std::make_shared<ADDON::Addon>());
    state.favourites.Add("Find", folder);
    state.favourites.Add("Fire", another);
  }
  void Act(std::string_view name, std::initializer_list<CGUIDialogSelect::Step> steps = {})
  {
    dialog.plan = steps;
    HadesHome(name);
    if (!dialog.plan.empty())
      std::abort();
  }
  void Add(const std::string& source, const std::string& mode)
  {
    Act("edit", {{"15019"}, {source}, {mode}});
  }
  void Notify(int action)
  {
    CGUIMessage msg(GUI_MSG_NOTIFY_ALL, 0, GetID(), action);
    OnMessage(msg);
  }
  void Init(int origin, int previous)
  {
    windows.active = WINDOW_HOME;
    windows.previous = previous;
    CGUIMessage msg(GUI_MSG_WINDOW_INIT, 0, 0, origin, WINDOW_HOME);
    OnMessage(msg);
    windows.previous = WINDOW_INVALID;
  }
  void Back() { Init(WINDOW_INVALID, windows.active); }
  void Leave(int next = WINDOW_VIDEO_NAV, bool animated = false)
  {
    windows.next = next;
    OnDeinitWindow(animated ? 0 : next);
    windows.next = WINDOW_INVALID;
    windows.active = next;
  }
  void Pass()
  {
    ApplyFallback();
    FrameMove();
    if (std::exchange(clearQueued, false))
      HadesHome("clear");
  }
  void Focus(int control)
  {
    CGUIMessage msg(GUI_MSG_FOCUSED, GetID(), control);
    OnMessage(msg);
  }
  bool Listing(const std::string& path) const
  {
    return row.provider && row.provider->url == path;
  }
};

void Configure()
{
  Home h;
  auto& favourites = state.favourites;
  favourites.saved.push_back(nullptr);
  favourites.Add("Again", folder);
  favourites.Add("Root", alpha);
  for (const auto* action : {"invalid", "script", "play", "music"})
    favourites.Add("Rejected", alpha + action, action);
  for (const auto* path : {"plugin://plugin.audio/find", "plugin://gone/find", "file:///test",
                           "plugin://user@plugin.video.alpha/f", "plugin://plugin.video.alpha:8/f",
                           "plugin://plugin.video.alpha/f|opt", "plugin://plugin.video.alpha/\r\n"})
    favourites.Add("Rejected", path);
  h.OnInitWindow();
  for (const auto* action : {"next", "previous", "open", "search", "back", "clear", "unknown"})
    h.Act(action);
  editor("unconfigured Home", trace.Quiet() && dialog.history.empty() && h.Prop("Count").empty());

  h.Act("edit", {{""}});
  h.Act("edit", {{"15019"}, {""}});
  editor("eligible folders only", dialog.entries == Strings{"Alpha", "Alpha / Find", "Alpha / Fire", "Mix"});
  h.Act("edit", {{"15019"}, {"Alpha"}, {""}});
  editor("cancel any step", !trace.writes && !trace.attached && trace.opened.empty());
  editor("no root search", dialog.entries == Strings{"111", "535"});
  h.Add("Alpha / Find", "535");
  editor("folder modes", dialog.entries == Strings{"111", "535", "137"});
  h.Add("Mix", "111");
  const auto saved = Pins::Parse(Saved());
  editor("ordered private references", saved && saved->Count() == 2 && (*saved)[0].row &&
         (*saved)[0].key == Key(folder) && (*saved)[1].key == Key(mixed) &&
         Saved().find("plugin") == std::string::npos && Saved().find("Alpha") == std::string::npos);
  editor("wait for user", trace.writes == 2 && !trace.attached && trace.opened.empty() &&
         h.Prop("Count") == "2" && h.Prop("Label").empty());
  h.Act("next");
  editor("folder row", h.Listing(folder) && h.Prop("Type") == "row" &&
         h.Prop("Label") == "Alpha / Find" && h.Prop("Icon") == "special://skin/icon.png");
  h.Act("open");
  editor("literal URL", Opened(folder));
  h.Act("edit", {{"Alpha / Find / 535"}, {"13333"}});
  editor("move down keeps source", h.Prop("Index") == "2" && h.Listing(folder));
  h.Act("edit", {{"Alpha / Find / 535"}, {"13332"}});
  editor("move up keeps source", h.Prop("Index") == "1" && h.Listing(folder));
  h.Act("edit", {{"Alpha / Find / 535"}, {"111"}});
  editor("row to shortcut", !h.row.provider && h.Prop("Type") == "shortcut" && trace.resets == 3);
  h.Act("edit", {{"Alpha / Find / 111"}, {"535"}});
  editor("shortcut to row", h.Listing(folder));
  h.Act("edit", {{"Alpha / Find / 535"}, {"1210"}});
  editor("remove shows neighbor", !h.row.provider && h.Prop("Label") == "Mix" &&
         h.Prop("Icon").empty() && h.Prop("Count") == "1");
  trace.opened.clear();
  h.Act("open");
  editor("multi-content video root", Opened(mixed));
  h.Act("edit", {{"Mix / 111"}, {"1210"}});
  editor("remove last", Saved().empty() && h.Prop("Count").empty() &&
         h.Prop("Label").empty() && h.Prop("Index").empty());
}

void Profiles()
{
  {
    Home h;
    h.OnInitWindow();
    h.Add("Alpha", "535");
    const auto old = Saved();
    h.Act("next");
    h.OnDeinitWindow(WINDOW_SKIN_SETTINGS);
    profiles("retired at exit", !h.row.provider && h.Prop("Label").empty() && h.Prop("Count").empty());
    state.profile.id = 19;
    windows.active = WINDOW_SKIN_SETTINGS;
    h.Act("next");
    h.Add("Alpha / Find", "137");
    profiles("settings editor", !Saved(19).empty() && Saved() == old && Saved(19) != old &&
             h.Prop("Count").empty() && !h.row.provider);
    windows.active = WINDOW_HOME;
    trace = {};
    h.OnInitWindow();
    profiles("new profile lazy", trace.Quiet() && h.Prop("Search") == "1");
    h.Act("next");
    profiles("new profile data", h.Prop("Label") == "Alpha / Find" && !h.row.provider);
    state.profile.id = 7;
    h.Act("open");
    h.FrameMove();
    profiles("old selection withdrawn", trace.opened.empty() && h.Prop("Label").empty() &&
             h.Prop("Icon").empty() && h.Prop("Search").empty());
    h.Notify(GUI_MSG_WINDOW_RESET);
    h.Act("next");
    profiles("original restored", h.Listing(alpha) && h.Prop("Search").empty());
    windows.active = WINDOW_MUSIC_NAV;
    h.Notify(GUI_MSG_WINDOW_RESET);
    profiles("inactive reset", !h.row.provider && h.Prop("Count").empty());
  }
  for (auto close : std::array<std::function<void()>, 6>{
           [] { ++state.profile.id; }, [] { windows.switching = true; },
           [] { windows.active = WINDOW_MUSIC_NAV; }, [] { state.profile.files = true; },
           [] { state.gui.skin = std::make_shared<ADDON::CSkinInfo>(); },
           [] { Saved() = "changed"; }})
  {
    Home h;
    h.OnInitWindow();
    h.Act("edit", {{"15019"}, {"Alpha"}, {"535", close}});
    profiles("modal context changed", !trace.writes && !trace.attached && trace.opened.empty());
  }
  for (auto lock : std::array<std::function<void()>, 5>{
           [] { state.profile.video = true; }, [] { state.profile.files = true; },
           [] { state.profile.addons = true; }, [] { state.gui.skin->id = "skin.estuary"; },
           [] { windows.switching = true; }})
  {
    Home h;
    lock();
    h.OnInitWindow();
    h.Act("edit");
    h.Act("next");
    h.Act("search");
    profiles("inactive or locked", trace.Quiet() && !trace.reads && !trace.writes);
  }
  Home h;
  h.OnInitWindow();
  g_passwordManager.allowEdit = false;
  h.Act("edit");
  state.processThread = false;
  g_passwordManager.allowEdit = true;
  h.Act("edit");
  profiles("settings and thread gates", trace.Quiet() && !trace.writes);
  state.processThread = true;
  h.Add("Alpha", "535");
  h.Act("edit", {{"", [&] { h.HadesHome("next"); }}});
  profiles("one editor at a time", trace.writes == 1 && dialog.history.size() == 4 && !trace.attached);
}

void Availability()
{
  {
    Home h;
    shares.shares.push_back({alpha + "find", true});
    h.OnInitWindow();
    h.Act("edit", {{"15019"}, {""}});
    availability("exact folder lock", dialog.entries == Strings{"Alpha", "Alpha / Fire", "Mix"});
    availability("query excluded", std::ranges::find(trace.matched, alpha + "find") != trace.matched.end() &&
                 std::ranges::none_of(trace.matched, [](const auto& path)
                 {
                   return path.find('?') != std::string::npos;
                 }));
    shares.shares = {{alpha, true}};
    h.Act("edit", {{"15019"}, {""}});
    availability("root lock", dialog.entries == Strings{"Mix"});
    shares.available = false;
    h.Act("edit", {{""}});
    availability("no source list", dialog.entries == Strings{"284"} && !trace.writes);
    g_passwordManager.master = true;
    h.Add("Alpha", "535");
    availability("master access", trace.writes == 1);
  }
  {
    Home h;
    h.OnInitWindow();
    h.Act("edit", {{"15019"}, {"Alpha"}, {"535", [] { state.extensions.installed.clear(); }}});
    availability("removed before add", trace.writes == 0 && Saved().empty());
  }
  {
    Home h;
    h.OnInitWindow();
    h.Act("edit", {{"15019"}, {"Alpha / Find"}, {"137", [] { state.favourites.saved.clear(); }}});
    availability("favourite removed before add", trace.writes == 0 && Saved().empty());
  }
  {
    Home h;
    h.OnInitWindow();
    h.Add("Alpha", "111");
    const auto before = Saved();
    h.Act("edit", {{"Alpha / 111"}, {"535", [] { shares.shares = {{alpha, true}}; }}});
    availability("locked before mode change", trace.writes == 1 && Saved() == before);
  }
  {
    Home h;
    h.OnInitWindow();
    h.Add("Alpha", "535");
    h.Add("Mix", "111");
    state.extensions.installed.erase(state.extensions.installed.begin());
    h.Act("next");
    h.Act("open");
    availability("missing source", !trace.attached && trace.opened.empty() &&
                 h.Prop("Label") == "10005" && h.Prop("Type").empty());
    h.Act("edit", {{"10005 / 535"}, {"13333"}});
    availability("move missing source", dialog.entries == Strings{"13333", "1210"} && h.Prop("Index") == "2");
    h.Act("edit", {{"10005 / 535"}, {"1210"}});
    availability("remove missing source", h.Prop("Label") == "Mix" && h.Prop("Count") == "1");
  }

  Home h;
  h.OnInitWindow();
  h.Add("Alpha / Find", "535");
  for (const auto& publish : std::array<std::function<void()>, 5>{
           [] { state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.alpha")); },
           [] { state.extensions.events.Publish(ADDON::AddonEvents::ReInstalled("plugin.video.alpha")); },
           [] { state.extensions.events.Publish(ADDON::AddonEvents::UnInstalled("plugin.video.alpha")); },
           [] { state.extensions.events.Publish(ADDON::AddonEvents::MetadataChanged("plugin.video.alpha")); },
           [] { state.favourites.events.Publish({}); }})
  {
    h.Act("next");
    state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.mix"));
    h.FrameMove();
    availability("other source ignored", h.Listing(folder));
    publish();
    h.Act("open");
    availability("no inline UI change", h.Listing(folder) && trace.opened.empty());
    h.FrameMove();
    availability("retire on GUI thread", !h.row.provider && h.Prop("Label").empty() &&
                 state.extensions.events.handlers.empty() && state.favourites.events.handlers.empty());
  }
  h.Act("next");
  shares.shares = {{alpha + "find", true}};
  h.Act("open");
  h.Notify(GUI_MSG_UPDATE_SOURCES);
  availability("recheck and retire on lock", trace.opened.empty() && !h.row.provider &&
               h.Prop("Label").empty() && h.Prop("Count") == "1");
}

void Search()
{
  {
    Home h;
    h.OnInitWindow();
    h.Add("Alpha / Find", "111");
    trace = {};
    h.Act("search");
    searches("explicit only", trace.Quiet() && h.Prop("Search").empty());
    h.Act("edit", {{"Alpha / Find / 111"}, {"137"}});
    dialog.history.clear();
    h.Act("search");
    searches("one favourite", Opened(folder, true) && dialog.history.empty() &&
             h.Prop("Search") == "1" && !trace.attached);
    h.Add("Alpha / Fire", "137");
    trace.opened.clear();
    h.Act("search", {{""}});
    searches("chooser cancellation", dialog.entries == Strings{"Alpha / Find", "Alpha / Fire"} &&
             trace.opened.empty());
    h.Act("search", {{"Alpha / Fire"}});
    searches("two favourites", Opened(another, true) && !trace.attached);
    trace.opened.clear();
    h.Act("search", {{"Alpha / Find", [] { state.favourites.saved.clear(); }}});
    searches("withdrawn in chooser", trace.opened.empty());
    h.Act("search", {{""}});
    searches("missing search", dialog.entries == Strings{"10005"} && trace.opened.empty());
  }
  for (auto change : std::array<std::function<void()>, 4>{
           [] { ++state.profile.id; }, [] { Saved().clear(); },
           [] { shares.shares = {{alpha + "find", true}}; },
           [] { state.extensions.installed.clear(); }})
  {
    Home h;
    h.OnInitWindow();
    h.Add("Alpha / Find", "137");
    h.Add("Alpha / Fire", "137");
    h.Act("search", {{"Alpha / Find", change}});
    searches("changed search destination", !trace.attached && trace.opened.empty());
  }
  Home h;
  Saved() = "v1:q" + Key(alpha);
  h.OnInitWindow();
  h.Act("search", {{""}});
  searches("never infer a search URL", dialog.entries == Strings{"10005"} && trace.opened.empty());
}

void RestoreFocus()
{
  Home h;
  h.OnInitWindow();
  h.Add("Alpha", "535");
  h.visible.clear();
  h.Act("next");
  h.FrameMove();
  h.FrameMove();
  focus("wait for visibility", !trace.focusEvents);
  h.visible.insert(28112);
  h.FrameMove();
  focus("source focus", h.focused == 28112 && trace.focusEvents == 1);
  h.focused = 28113;
  h.row.canFocus = true;
  h.FrameMove();
  focus("preserve visible row", h.focused == 28113);
  h.row.canFocus = false;
  h.FrameMove();
  focus("recover lost row", h.focused == 28112);
  h.visible.insert(28105);
  const bool back = h.OnAction(CAction{ACTION_NAV_BACK});
  h.FrameMove();
  focus("back to shortcuts", back && !h.row.provider && h.focused == 28105);
  h.Act("previous");
  h.visible.insert(28104);
  const bool menu = h.OnAction(CAction{ACTION_PREVIOUS_MENU});
  h.FrameMove();
  focus("recent first", menu && h.focused == 28104);
  h.Act("next");
  h.visible.clear();
  h.Act("back");
  h.FrameMove();
  h.FrameMove();
  h.FrameMove();
  focus("fallback to menu", h.focused == 9000);
  h.Act("next");
  h.focused = 123;
  h.Act("clear");
  h.FrameMove();
  focus("clear without stealing focus", h.focused == 123 && !h.row.provider);
  h.Act("next");
  state.favourites.events.Publish({});
  h.FrameMove();
  focus("root ignores favourite changes", h.Listing(alpha));
  ++state.profile.id;
  const bool consumed = h.OnAction(CAction{0});
  focus("discard click during switch", consumed && !h.row.provider && trace.opened.empty());
}
const std::string shelf = "v1:r" + Key(folder);
const std::string first = alpha + "play?item=first";
const std::string second = alpha + "play?item=$VAR[Two],2";
const std::string third = alpha + "play?item=third";

void SelectCard(Home& h, const Strings& paths = {first, second, third})
{
  Saved() = shelf;
  h.OnInitWindow();
  h.Act("next");
  h.FrameMove();
  h.row.Fetch(paths);
  h.row.selected = 1;
  h.Focus(28113);
  trace = {};
}

void SourceTransitions()
{
  for (int from : {28104, 28105})
  {
    for (bool row : {true, false})
    {
      Home h;
      Saved() = row ? shelf : "v1:s" + Key(folder);
      h.OnInitWindow();
      h.Focus(from);
      trace = {};
      h.Act("next");
      h.visible = {28112};
      h.Pass();
      focus("enter section without a menu detour", h.Prop("Index") == "1" &&
            h.focused == 28112 && trace.focusEvents == 1 && h.Listing(folder) == row &&
            trace.attached == static_cast<int>(row) && !trace.resets && trace.opened.empty());
      h.visible = {from};
      h.OnAction(CAction{ACTION_NAV_BACK});
      h.Pass();
      focus("back to the original shelf", h.Prop("Index").empty() && !h.row.provider &&
            h.focused == from);
    }
  }
  {
    Home h;
    SelectCard(h);
    Saved() += "r" + Key(alpha);
    h.Act("next");
    h.Pass();
    focus("switch rows while loading", h.Listing(alpha) && h.focused == 28112 &&
          trace.focusEvents == 1 && trace.attached == 1 && trace.resets == 1);
  }
  {
    Home h;
    SelectCard(h);
    h.row.Fetch({});
    h.Pass();
    focus("empty row retains the source", h.Listing(folder) && h.focused == 28112 &&
          trace.focusEvents == 1 && !trace.resets);
  }
  for (bool ready : {true, false})
  {
    Home h;
    Saved() = shelf;
    h.OnInitWindow();
    h.Focus(28105);
    trace = {};
    h.Act("next");
    h.visible.clear();
    h.Pass();
    h.Pass();
    focus("no intermediate menu on late visibility", !trace.focusEvents && h.Listing(folder));
    if (ready)
      h.visible.insert(28112);
    h.Pass();
    if (ready)
      focus("late source receives focus once", h.Listing(folder) && h.focused == 28112 &&
            trace.focusEvents == 1);
    else
      focus("missing target still falls back", !h.row.provider && h.focused == 9000 &&
            trace.focusEvents == 1 && h.Prop("Index").empty());
  }
  {
    Home h;
    Saved() = shelf;
    h.OnInitWindow();
    h.Focus(28105);
    h.Act("next");
    h.visible = {28112};
    trace = {};
    CGUIMessage menu(GUI_MSG_SETFOCUS, WINDOW_HOME, 9000);
    h.OnMessage(menu);
    h.Pass();
    focus("user can leave a hidden shelf before the next pass",
          h.focused == 9000 && h.Prop("Index").empty() && !h.row.provider);
  }
  for (int chosen : {9000, 28117})
  {
    Home h;
    Saved() = shelf + "r" + Key(alpha);
    h.OnInitWindow();
    h.Act("next");
    h.Pass();
    trace = {};
    h.Act("next");
    h.visible = {28112, 28117};
    CGUIMessage focusNow(GUI_MSG_SETFOCUS, WINDOW_HOME, chosen);
    h.OnMessage(focusNow);
    h.Pass();
    focus("an explicit move wins", h.focused == chosen && trace.focusEvents == 1 &&
          h.Listing(alpha) == (chosen != 9000));
  }
  {
    Home h;
    SelectCard(h);
    h.row.Fetch({});
    h.visible.clear();
    h.Pass();
    focus("no usable source target", h.focused == 9000 && !h.row.provider &&
          h.Prop("Index").empty() && trace.focusEvents == 1);
  }
  {
    Home h;
    h.OnInitWindow();
    h.Focus(28105);
    trace = {};
    h.visible.clear();
    h.Pass();
    focus("normal Home fallback", h.focused == 9000 && trace.focusEvents == 1 && trace.Quiet());
  }
}

void ReturnToSource()
{
  for (const int window : {WINDOW_VIDEO_NAV, WINDOW_FULLSCREEN_VIDEO})
  {
    Home h;
    SelectCard(h);
    h.Leave(window);
    returns("detached while away", !h.row.provider && h.row.items.empty() &&
            h.Prop("Label").empty() && !trace.writes && state.extensions.events.handlers.empty());
    Saved() = "v1:s" + Key(mixed) + "r" + Key(folder);
    h.Back();
    for (int i = 0; i < 20; ++i)
      h.FrameMove();
    returns("back to the same source", h.Listing(folder) && h.Prop("Index") == "2" &&
            h.focused == 28112 && trace.attached == 1);
    h.row.Fetch({third, first, second}, false);
    h.FrameMove();
    returns("wait for skin enable", h.focused == 28112 && !h.row.selected);
    h.row.canFocus = true;
    h.FrameMove();
    returns("same card after reorder", h.focused == 28113 && h.row.selected == 2 &&
            trace.focusEvents == 1 && !trace.writes && trace.opened.empty());
    h.row.selected = 1;
    h.FrameMove();
    returns("consume once", h.row.selected == 1 && trace.focusEvents == 1);
    h.Act("next");
    h.FrameMove();
    returns("next after restore", !h.row.provider && h.Prop("Index").empty());
  }
  for (const int window : {WINDOW_VIDEO_NAV, WINDOW_MUSIC_NAV, WINDOW_INVALID})
  {
    Home h;
    SelectCard(h);
    h.Leave(window, true);
    h.Back();
    h.row.Fetch({second, first});
    h.FrameMove();
    if (window == WINDOW_VIDEO_NAV)
      returns("animated close", h.Listing(folder) && h.focused == 28113 && !h.row.selected);
    else
      returns("unrelated animated destination", !h.row.provider && !trace.attached);
  }
  {
    Home h;
    SelectCard(h);
    h.Leave();
    h.Back();
    h.row.Fetch({third, first, second}, false);
    for (int i = 0; i < 10; ++i)
      h.FrameMove();
    h.row.canFocus = true;
    h.FrameMove();
    returns("late enable cannot steal focus", h.Listing(folder) && h.focused == 28112 &&
            !h.row.selected && !trace.focusEvents);
  }
  {
    Home h;
    SelectCard(h);
    h.Leave();
    CGUIBaseContainer alternate;
    h.source = &alternate;
    h.Back();
    alternate.Fetch({third, second, first});
    h.FrameMove();
    returns("non-list controls", h.focused == 28112 && !alternate.selected && !trace.focusEvents);
    h.Act("clear");
    h.source = &h.row;
  }
  for (auto action : std::array<std::function<void(Home&)>, 12>{
           [](Home& h) { h.Init(WINDOW_VIDEO_NAV, WINDOW_VIDEO_NAV); },
           [](Home& h) { h.Init(WINDOW_INVALID, WINDOW_INVALID); },
           [](Home& h) { h.Init(WINDOW_INVALID, WINDOW_MUSIC_NAV); },
           [](Home& h) { h.OnInitWindow(); },
           [](Home& h) { Saved(19) = Saved(); state.profile.id = 19; h.Back(); },
           [](Home& h) { windows.switching = true; h.Back(); },
           [](Home& h) { state.gui.skin->id = "skin.estuary"; h.Back(); },
           [](Home& h) { state.profile.video = true; h.Back(); },
           [](Home& h) { h.Notify(GUI_MSG_UPDATE_SOURCES); h.Back(); },
           [](Home& h) { h.Notify(GUI_MSG_WINDOW_RESET); h.Back(); },
           [](Home& h) { h.Unload(); h.Back(); },
           [](Home& h) { Saved() = "v1:r" + Key(mixed); h.Back(); }})
  {
    Home h;
    SelectCard(h);
    h.Leave();
    action(h);
    h.FrameMove();
    returns("history, profile, skin and source boundaries", trace.Quiet() &&
            !h.row.provider && h.Prop("Index").empty() && !h.row.selected && h.focused != 28113);
  }
  {
    Home h;
    SelectCard(h);
    h.Leave();
    Saved(19) = Saved();
    state.profile.id = 19;
    h.Back();
    h.Act("next");
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("same IDs in new profile", h.Listing(folder) && !h.row.selected &&
            h.focused == 28112 && trace.attached == 1);
  }
  for (auto change : std::array<std::function<void()>, 4>{
           [] { state.extensions.installed.clear(); }, [] { state.favourites.saved.clear(); },
           [] { shares.shares = {{alpha + "find", true}}; },
           [] { Saved() = "v1:s" + Key(folder); }})
  {
    Home h;
    SelectCard(h);
    h.Leave();
    change();
    h.Back();
    h.FrameMove();
    returns("recheck eligibility", !h.row.provider && !trace.attached && !trace.writes &&
            h.Prop("Index").empty() && h.Prop("Label").empty());
  }
  for (const auto& [before, after] : std::array<std::pair<Strings, Strings>, 5>{
           {{ {first, second}, {first, third} }, { {first, second}, {second, second} },
            { {second, second}, {third, second} }, { {first, ""}, {third, ""} },
            { {first, second}, {} }}})
  {
    Home h;
    SelectCard(h, before);
    h.Leave();
    h.Back();
    h.row.Fetch(after);
    h.FrameMove();
    returns("absent or ambiguous card", h.Listing(folder) && h.focused == 28112 &&
            !h.row.selected && !trace.focusEvents);
  }
  for (auto move : std::array<std::function<void(Home&)>, 5>{
           [](Home& h) { h.Focus(28117); },
           [](Home& h) { h.Focus(28117); h.Focus(28112); },
           [](Home& h) { h.OnAction(CAction{8}); },
           [](Home& h) { h.Act("edit", {{""}}); },
           [](Home& h) { windows.modal = true; h.FrameMove(); windows.modal = false; }})
  {
    Home h;
    SelectCard(h);
    h.Leave();
    h.Back();
    move(h);
    const int owner = h.focused;
    const int prior = trace.focusEvents;
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("late result leaves focus alone", h.Listing(folder) && h.focused == owner &&
            !h.row.selected && trace.focusEvents == prior);
  }
  for (auto cancel : std::array<std::function<void(Home&)>, 5>{
           [](Home& h) { h.Act("clear"); }, [](Home& h) { h.Notify(GUI_MSG_WINDOW_RESET); },
           [](Home& h) { h.OnAction(CAction{ACTION_NAV_BACK}); },
           [](Home&) { state.favourites.events.Publish({}); },
           [](Home&) { state.profile.id = 19; }})
  {
    Home h;
    SelectCard(h);
    h.Leave();
    h.Back();
    cancel(h);
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("cancel pending", !h.row.provider && h.focused != 28113 && h.Prop("Index").empty());
  }
  {
    Home h;
    SelectCard(h);
    h.Act("clear");
    h.Act("next");
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("do not inherit another cursor", h.Listing(folder) && !h.row.selected);
    h.Focus(28112);
    h.Leave();
    h.Back();
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("keep button focus", h.Listing(folder) && h.focused == 28112);
  }
  {
    Home h;
    Saved() = "v1:s" + Key(folder);
    h.OnInitWindow();
    h.Act("next");
    h.FrameMove();
    h.Leave();
    h.Back();
    returns("shortcut remains lazy", !trace.attached && h.Prop("Index") == "1" && h.focused == 28112);
    h.Leave();
    Saved() = shelf;
    h.Back();
    returns("changed mode cannot trigger a listing", !trace.attached && h.Prop("Index").empty());
  }
}
} // namespace

int main()
{
  Configure();
  Profiles();
  Availability();
  Search();
  RestoreFocus();
  SourceTransitions();
  ReturnToSource();
  std::printf("Home source failures: editor %d/%d, profiles %d/%d, availability %d/%d, "
              "search %d/%d, focus %d/%d, return %d/%d\n",
              editor.failed, editor.total, profiles.failed, profiles.total, availability.failed,
              availability.total, searches.failed, searches.total, focus.failed, focus.total,
              returns.failed, returns.total);
  return editor.failed || profiles.failed || availability.failed || searches.failed || focus.failed ||
         returns.failed;
}
