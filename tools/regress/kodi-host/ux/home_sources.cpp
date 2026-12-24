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
  WINDOW_HOME = 10000, WINDOW_SETTINGS_MENU = 10004, WINDOW_VIDEO_NAV = 10025,
  WINDOW_SKIN_SETTINGS = 10035, WINDOW_MUSIC_NAV = 10502, WINDOW_DIALOG_SELECT = 12000,
  GUI_MSG_NOTIFY_ALL, GUI_MSG_WINDOW_RESET, GUI_MSG_UPDATE_SOURCES, GUI_MSG_REFRESH_THUMBS,
  GUI_MSG_LABEL_RESET, GUI_MSG_SETFOCUS, ACTION_NAV_BACK, ACTION_PREVIOUS_MENU,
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
} editor, profiles, availability, searches, focus;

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
struct CFileItem
{
  std::string path, label;
  std::string GetPath() const { return path; }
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

struct Windows
{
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

struct CVariant {};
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
struct CGUIControl { virtual ~CGUIControl() = default; };
struct CGUIBaseContainer : CGUIControl
{
  std::unique_ptr<CDirectoryProvider> provider;
  bool canFocus{};
  void SetListProvider(std::unique_ptr<CDirectoryProvider> next) { provider = std::move(next); }
  bool CanFocus() const { return canFocus; }
  bool OnMessage(const CGUIMessage& message)
  {
    if (provider || message.message != GUI_MSG_LABEL_RESET || message.target != 28113)
      return false;
    ++trace.resets;
    return true;
  }
};
struct CGUIWindow
{
  CGUIBaseContainer row;
  std::map<std::string, std::string> properties;
  std::set<int> visible{28104, 28105, 28112};
  int focused{9000};
  virtual ~CGUIWindow() = default;
  virtual void OnInitWindow() {}
  virtual void OnDeinitWindow(int) {}
  virtual void FrameMove() {}
  virtual bool OnAction(const CAction&) { return false; }
  virtual bool OnMessage(CGUIMessage& msg)
  {
    if (msg.message != GUI_MSG_SETFOCUS)
      return false;
    focused = msg.target;
    ++trace.focusEvents;
    return true;
  }
  int GetID() const { return WINDOW_HOME; }
  bool IsActive() const { return state.gui.windows.active == GetID(); }
  int GetFocusedControlID() const { return focused; }
  CGUIControl* GetFirstFocusableControl(int id) { return visible.contains(id) ? &row : nullptr; }
  CGUIControl* GetControl(int id) { return id == 28113 ? &row : nullptr; }
  void SetProperty(const std::string& key, const std::string& value) { properties[key] = value; }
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

bool Opened(const std::string& path)
{
  return trace.opened.size() == 1 && trace.opened[0].first == WINDOW_VIDEO_NAV &&
         trace.opened[0].second == Strings{path, "return"};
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
    searches("one favourite", Opened(folder) && dialog.history.empty() &&
             h.Prop("Search") == "1" && !trace.attached);
    h.Add("Alpha / Fire", "137");
    trace.opened.clear();
    h.Act("search", {{""}});
    searches("chooser cancellation", dialog.entries == Strings{"Alpha / Find", "Alpha / Fire"} &&
             trace.opened.empty());
    h.Act("search", {{"Alpha / Fire"}});
    searches("two favourites", Opened(another) && !trace.attached);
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
} // namespace

int main()
{
  Configure();
  Profiles();
  Availability();
  Search();
  RestoreFocus();
  std::printf("Home source failures: editor %d/%d, profiles %d/%d, availability %d/%d, "
              "search %d/%d, focus %d/%d\n",
              editor.failed, editor.total, profiles.failed, profiles.total, availability.failed,
              availability.total, searches.failed, searches.total, focus.failed, focus.total);
  return editor.failed || profiles.failed || availability.failed || searches.failed || focus.failed;
}
