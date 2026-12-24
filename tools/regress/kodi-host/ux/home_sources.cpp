// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Simulate the surrounding UI services, without loading a skin, add-on or interpreter.
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using Strings = std::vector<std::string>;

// The time of the code under test, which a check can move on.
struct TestClock
{
  using duration = std::chrono::steady_clock::duration;
  using time_point = std::chrono::steady_clock::time_point;
  inline static std::atomic<duration::rep> offset{0};
  static time_point now() { return std::chrono::steady_clock::now() + duration(offset); }
  static void Pass(duration time) { offset += time.count(); }
};
enum
{
  WINDOW_INVALID = 9999, WINDOW_HOME = 10000, WINDOW_SETTINGS_MENU = 10004, WINDOW_VIDEO_NAV = 10025,
  WINDOW_SKIN_SETTINGS = 10035, WINDOW_MUSIC_NAV = 10502, WINDOW_DIALOG_SELECT = 12000,
  GUI_MSG_NOTIFY_ALL, GUI_MSG_WINDOW_RESET, GUI_MSG_UPDATE_SOURCES, GUI_MSG_REFRESH_THUMBS,
  GUI_MSG_LABEL_RESET, GUI_MSG_SETFOCUS, ACTION_NAV_BACK, ACTION_PREVIOUS_MENU,
  GUI_MSG_WINDOW_INIT, GUI_MSG_FOCUSED, GUI_MSG_ITEM_SELECT, CONTAINER_ISUPDATING,
  INFOFLAG_LISTITEM_ABSOLUTE, WINDOW_PREVIOUS, WINDOW_NEXT, WINDOW_FULLSCREEN_VIDEO,
  WINDOW_HADES_SEARCH, GUI_MSG_CLICKED,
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
} editor, profiles, availability, searches, focus, returns, notes, words, browse, rows, page, recent, place;

struct Trace
{
  int extensions{}, favourites{}, reads{}, writes{}, attached{}, asked{}, resets{}, focusEvents{};
  int files{}, scripts{};
  Strings matched;
  std::vector<std::pair<int, Strings>> opened;
  Strings actions, notices;
  bool Quiet() const
  {
    return !extensions && !favourites && !attached && !files && !scripts && opened.empty();
  }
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

struct
{
  // Two bytes at the most, which is what the test has. Others are not converted.
  bool utf8ToW(const std::string& text, std::wstring& wide, bool flip) const
  {
    if (flip)
      std::abort();
    wide.clear();
    for (size_t i = 0; i < text.size(); ++i)
    {
      const auto c = static_cast<unsigned char>(text[i]);
      if (c < 0x80)
        wide += static_cast<wchar_t>(c);
      else if ((c & 0xE0) == 0xC0 && ++i < text.size())
        wide += static_cast<wchar_t>((c & 0x1F) << 6 | (text[i] & 0x3F));
      else
        return false;
    }
    return true;
  }
} g_charsetConverter;
namespace StringUtils
{
template<typename Value>
std::string Format(const std::string& text, const Value& value)
{
  return text + ", " + std::to_string(value);
}
void ToLower(std::string& s)
{
  for (char& c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}
bool EqualsNoCase(const std::string& a, const std::string& b) { return a == b; }
void ToLower(std::wstring& s)
{
  // The capitals of Latin-1 and Cyrillic
  for (wchar_t& c : s)
    if ((c >= L'A' && c <= L'Z') || (c >= 0xC0 && c <= 0xDE) || (c >= 0x410 && c <= 0x42F))
      c += 32;
}
Strings Split(const std::string& text, const std::string& at)
{
  Strings parts;
  for (size_t from = 0, to;; from = to + at.size())
  {
    to = text.find(at, from);
    parts.push_back(text.substr(from, to - from));
    if (to == std::string::npos)
      return parts;
  }
}
std::string Join(const Strings& parts, const std::string& between)
{
  std::string text;
  for (const auto& part : parts)
    text += (&part == parts.data() ? "" : between) + part;
  return text;
}
void Trim(std::string& s)
{
  s.erase(0, std::min(s.find_first_not_of(' '), s.size()));
  s.erase(s.find_last_not_of(' ') + 1);
}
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
      char id[65];
      std::snprintf(id, sizeof(id), "%064zX", 0xABCDEF000 + ids.size());
      ids.emplace(path, id);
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
  bool page{};
  bool HasSkinFile(const std::string& name) const { return page && name == "HadesSearch.xml"; }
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
struct CVariant
{
  std::string value;
  const std::string& asString() const { return value; }
  bool asBoolean() const { return value == "true"; }
};
struct CVideoInfoTag
{
  std::string m_type;
  int duration{};
  int GetDuration() const { return duration; }
};
struct CGUIListItem { virtual ~CGUIListItem() = default; };
struct CFileItem : CGUIListItem
{
  std::string path, label;
  bool folder{true}, playable{}, parent{};
  std::optional<CVideoInfoTag> tag;
  bool IsFolder() const { return folder; }
  bool IsPlugin() const { return path.starts_with("plugin://"); }
  bool IsParentFolder() const { return parent; }
  bool HasVideoInfoTag() const { return tag.has_value(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return &*tag; }
  CVariant GetProperty(const std::string& name) const
  {
    return {playable && name == "isplayable" ? "true" : ""};
  }
  CFileItem(std::string p, std::string l) : path(std::move(p)), label(std::move(l)) {}
  const std::string& GetPath() const { return path; }
  std::string GetLabel() const { return label; }
};
using CFileItemList = std::vector<std::shared_ptr<CFileItem>>;

#include "ScriptText.cpp"
#include "PluginRequest.h"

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
  std::string heading;
  void SetHeading(const std::string& text) { heading = text; }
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
  void *home{}, *search{};
  template<class T> T* GetWindow(int id)
  {
    if constexpr (std::is_same_v<T, CGUIDialogSelect>)
      return id == WINDOW_DIALOG_SELECT ? &dialog : nullptr;
    else
      return static_cast<T*>(id == WINDOW_HOME ? home : (id == WINDOW_HADES_SEARCH ? search : nullptr));
  }
  int GetActiveWindow() const { return active; }
  bool IsSwitchingProfile() const { return switching; }
  void SwitchToFullScreen() { std::abort(); }
  // This is deliberately the only activation API. No command strings are interpreted.
  void ActivateWindow(int window, const Strings& params = {})
  {
    trace.opened.emplace_back(window, params);
  }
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
  // the strings of the skin are kept under its name
  std::string Get(int id) const { return id / 1000 == 31 ? "" : std::to_string(id); }
} state;
struct CGUIUtils
{
  static std::string GetLocalizedString(int id) { return std::to_string(id); }
};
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

// What the add-ons do. No Python here: a folder says whether it asks for text, and what follows.
struct Page
{
  enum Asks { NOTHING, TEXT, PASSWORD };
  std::vector<CFileItem> items{};
  Asks asks{NOTHING};
  bool ok{true};
  std::string then{}; //!< opens this folder with the text at its end, instead of listing
  std::function<void()> during{};
  Asks again{NOTHING}; //!< after the first request
  Asks late{NOTHING}; //!< once the folder is done, which a script can outlive
};
struct Addons
{
  std::map<std::string, Page> pages;
  Strings given;
  int script{};

  bool Run(const std::string& url, const std::shared_ptr<CScriptText>& text, CFileItemList* items,
           std::string* next = nullptr)
  {
    ++trace.scripts;
    const std::string id = CURL{url}.GetHostName();
    const auto& page = pages[url];
    CScriptText::Starting(id, text);
    ++script;
    if (text)
      text->Started(script);
    if (page.during)
      page.during();
    std::string written;
    bool answered = true;
    const auto ask = [&](Page::Asks what, std::string& reply)
    {
      const auto how = CScriptText::Answer(id, script, what == Page::PASSWORD, reply);
      given.push_back(how == CScriptText::Reply::KEYBOARD ? "(keyboard)" : reply);
      return how == CScriptText::Reply::TEXT;
    };
    std::string other;
    if (page.asks != Page::NOTHING)
      answered = ask(page.asks, written);
    if (page.again != Page::NOTHING)
      ask(page.again, other);
    if (text)
      text->End();
    if (page.late != Page::NOTHING)
      ask(page.late, other);
    if (next && answered && !page.then.empty())
      *next = page.then + written;
    if (!page.ok || !answered || !page.then.empty())
      return false;
    if (items)
      for (const auto& item : page.items)
        items->push_back(std::make_shared<CFileItem>(item));
    return true;
  }
} addons;

namespace XFILE
{
struct CPluginDirectory
{
  std::shared_ptr<const CPluginRequest> request;
  explicit CPluginDirectory(std::shared_ptr<const CPluginRequest> r) : request(std::move(r)) {}
  bool GetDirectory(const CURL& url, CFileItemList& items)
  {
    return addons.Run(url.Get(), request->text, &items) && request->Wanted();
  }
  static bool RunScriptWithParams(const CURL& url, bool resume)
  {
    if (resume)
      std::abort();
    trace.actions.push_back(url.Get());
    std::string next;
    addons.Run(url.Get(), CScriptText::Take(url.Get()), nullptr, &next);
    addons.pages["next"].then = next;
    return true;
  }
};

// The files of each profile, in memory.
constexpr unsigned int READ_TRUNCATED = 1;
struct CFile
{
  inline static std::map<std::string, std::string> disk;
  inline static bool full{};
  inline static size_t read{};
  std::string open;
  size_t at{};
  static std::string Real(const std::string& path)
  {
    ++trace.files;
    if (!path.starts_with("special://profile/"))
      std::abort();
    return std::to_string(state.profile.id) + ":" + path;
  }
  static bool Exists(const std::string& path, bool = true) { return disk.contains(Real(path)); }
  static bool Delete(const std::string& path) { return disk.erase(Real(path)) == 1; }
  static bool Rename(const std::string& from, const std::string& to)
  {
    auto file = disk.extract(Real(from));
    if (file.empty())
      return false;
    disk[Real(to)] = file.mapped();
    return true;
  }
  bool Open(const std::string& path, unsigned int)
  {
    open = Real(path);
    at = 0;
    return disk.contains(open);
  }
  int64_t GetLength() const { return disk[open].size(); }
  ssize_t Read(void* data, size_t size)
  {
    // A read gives what it has at hand, which can be less than what was asked for.
    const size_t got = disk[open].copy(static_cast<char*>(data), std::min<size_t>(size, 700), at);
    at += got;
    read += got;
    return got;
  }
  bool OpenForWrite(const std::string& path, bool)
  {
    open = Real(path);
    disk[open].clear();
    return true;
  }
  ssize_t Write(const void* data, size_t size)
  {
    if (full)
      size /= 2;
    disk[open].append(static_cast<const char*>(data), size);
    return size;
  }
  void Flush() {}
  void Close() {}
};
}

struct CGUITextLayout
{
  static void Filter(std::string& text)
  {
    for (const std::string_view tag : {"[B]", "[/B]"})
      for (auto at = text.find(tag); at != std::string::npos; at = text.find(tag))
        text.erase(at, tag.size());
  }
};
struct CGUIDialogKaiToast
{
  enum Type { Info };
  static void QueueNotification(Type, const std::string& title, const std::string& message)
  {
    trace.notices.push_back(title + ": " + message);
  }
};
struct CGUIDialogBusy
{
  inline static bool cancel{};
  static bool WaitDetached(std::function<void(const std::atomic<bool>&)> work, unsigned int, bool)
  {
    const std::atomic<bool> stop{false};
    if (!std::exchange(cancel, false))
      work(stop);
    else
      return false;
    return true;
  }
};
struct CGUIKeyboardFactory
{
  struct Step
  {
    std::string text;
    bool ok{true};
    std::function<void()> beforeClose{};
  };
  inline static std::deque<Step> plan;
  inline static int shown{};
  static bool ShowAndGetInput(std::string& text, const CVariant&, bool, bool hidden = false)
  {
    if (plan.empty() || hidden)
      std::abort();
    ++shown;
    const auto step = std::move(plan.front());
    plan.pop_front();
    if (step.ok)
      text = step.text;
    if (step.beforeClose)
      step.beforeClose();
    return step.ok;
  }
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
using Known = std::vector<std::shared_ptr<const CFileItem>>;
struct CDirectoryProvider
{
  std::string url;
  std::shared_ptr<CPluginRequest> request;
  Known shown;
  CDirectoryProvider(std::string path, int parent, std::shared_ptr<CPluginRequest> r,
                     const Known& items)
    : url(std::move(path)), request(std::move(r)), shown(items)
  {
    if (parent != WINDOW_HOME && parent != WINDOW_HADES_SEARCH)
      std::abort();
    ++trace.attached;
    trace.asked += request != nullptr;
  }
};
struct CGUIControl
{
  int id{};
  bool focusable{}, shown{true};
  CGUIControl* parent{};
  virtual ~CGUIControl() = default;
  bool IsVisible() const { return shown; }
  CGUIControl* GetParentControl() const { return parent; }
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
    updating = provider && provider->request;
    canFocus = false;
    if (provider && !provider->shown.empty())
    {
      items.clear();
      for (const auto& item : provider->shown)
        items.push_back(std::make_shared<CFileItem>(*item));
      canFocus = true;
    }
  }
  void Fail()
  {
    provider->request->state = CPluginRequest::State::FAILED;
    updating = false;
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
    if (auto& request = provider->request)
    {
      request->items.assign(items.begin(), items.end());
      request->state = items.empty() ? CPluginRequest::State::EMPTY : CPluginRequest::State::READY;
    }
    updating = false;
    canFocus = enable && !items.empty();
  }
  bool OnMessage(const CGUIMessage& message)
  {
    if (message.target != id)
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
  CGUIWindow() { row.id = 28113; }
  CGUIWindow(int window, const char*) : CGUIWindow() { id = window; }
  enum { KEEP_IN_MEMORY } m_loadType{};
  int id{WINDOW_HOME};
  std::map<int, CGUIListContainer> lists;
  CGUIListContainer row;
  CGUIBaseContainer* source{&row};
  CGUIWindow(const CGUIWindow&) = delete;
  std::map<std::string, std::string> properties;
  std::set<int> visible{28104, 28105, 28112};
  int focused{9000};
  int m_defaultControl{9000};
  bool m_active{true}, clearQueued{};
  CGUIControl previous, group;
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
    previous.parent = &group;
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
    row.OnMessage(CGUIMessage{GUI_MSG_ITEM_SELECT, id, 28113, savedIndex});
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
  int GetID() const { return id; }
  bool IsActive() const { return state.gui.windows.active == GetID(); }
  int GetFocusedControlID() const { return focused; }
  CGUIControl* GetFirstFocusableControl(int id) { return visible.contains(id) ? &row : nullptr; }
  CGUIControl* GetControl(int id)
  {
    if (id > 28200 && id <= 28212)
    {
      lists[id].id = id;
      return &lists[id];
    }
    return id == 28113 ? source : nullptr;
  }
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

#define SET_CONTROL_FOCUS(control, param) \
  do \
  { \
    CGUIMessage msg(GUI_MSG_SETFOCUS, GetID(), control, param); \
    OnMessage(msg); \
  } while (0)
#include "SmallFile.h"
#include "HomeSources.cpp"
#include "HomeEditor.cpp"
#include "GUIWindowHadesSearch.cpp"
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
    if (!CGUIKeyboardFactory::plan.empty())
      std::abort();
    trace = {};
    shares = {};
    state = {};
    addons = {};
    opened.reset();
    XFILE::CFile::disk.clear();
    XFILE::CFile::full = false;
    CGUIKeyboardFactory::shown = 0;
    windows.home = static_cast<CGUIWindowHome*>(this);
    g_passwordManager = {};
    state.extensions.Install("plugin.video.alpha", "Alpha", "special://skin/icon.png", true, false);
    state.extensions.Install("plugin.video.mix", "Mix", "https://example.invalid/image", true, true);
    state.extensions.Install("plugin.audio", "Audio", "", false, false);
    state.extensions.installed.push_back(std::make_shared<ADDON::Addon>());
    state.favourites.Add("Find", folder);
    state.favourites.Add("Fire", another);
  }
  void Act(std::string_view name, std::initializer_list<CGUIDialogSelect::Step> steps = {},
           std::initializer_list<CGUIKeyboardFactory::Step> typed = {})
  {
    dialog.plan = steps;
    CGUIKeyboardFactory::plan = typed;
    HadesHome(name);
    if (!dialog.plan.empty() || !CGUIKeyboardFactory::plan.empty())
      std::abort();
  }
  void Add(const std::string& source, const std::string& mode)
  {
    const std::string place = mode == "137" ? "66006" : "66005";
    const bool addon = source.find('/') == std::string::npos;
    if (mode == "137")
      Act("edit", {{"15019"}, {place}, {source}});
    else if (addon)
      Act("edit", {{"15019"}, {place}, {source}, {"66004"}, {mode}});
    else
      Act("edit", {{"15019"}, {place}, {source}, {mode}});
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
  editor("it says what it is, in the words of the skin", dialog.heading == "31040");
  h.Act("edit", {{"15019"}, {"66005"}, {""}});
  editor("eligible folders only", dialog.entries == Strings{"Alpha", "Alpha / Find", "Alpha / Fire", "Mix"});
  h.Act("edit", {{"15019"}, {""}});
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {""}});
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {"66004"}, {""}});
  editor("cancel any step", !trace.writes && !trace.attached && trace.opened.empty());
  editor("row first", dialog.entries == Strings{"66007", "66008"});
  h.Add("Alpha / Find", "66007");
  editor("folder modes", dialog.entries == Strings{"66007", "66008"});
  h.Add("Mix", "66008");
  const auto saved = Pins::Parse(Saved());
  editor("ordered private references", saved && saved->Count() == 2 && (*saved)[0].row &&
         (*saved)[0].key == Key(folder) && (*saved)[1].key == Key(mixed) &&
         Saved().find("plugin") == std::string::npos && Saved().find("Alpha") == std::string::npos &&
         XFILE::CFile::disk.empty());
  editor("wait for user", trace.writes == 2 && !trace.attached && trace.opened.empty() &&
         h.Prop("Count") == "2" && h.Prop("Label").empty());
  h.Act("next");
  editor("folder row", h.Listing(folder) && h.Prop("Type") == "row" &&
         h.Prop("Label") == "Alpha / Find" && h.Prop("Icon") == "special://skin/icon.png");
  h.Act("open");
  editor("literal URL", Opened(folder));
  h.Act("edit", {{"Alpha / Find / 66007"}, {"13333"}, {""}});
  editor("move down keeps source", h.Prop("Index") == "2" && h.Listing(folder));
  editor("the editor stays open to move on", dialog.history.back() ==
         Strings{"Mix / 66008", "Alpha / Find / 66007", "15019"});
  h.Act("edit", {{"Alpha / Find / 66007"}, {"13332"}, {""}});
  editor("move up keeps source", h.Prop("Index") == "1" && h.Listing(folder));
  h.Act("edit", {{"Alpha / Find / 66007"}, {"66008"}});
  editor("choices of a folder", dialog.entries ==
         Strings{"66008", "66002", "118", "13333", "1210"});
  editor("row to shortcut", !h.row.provider && h.Prop("Type") == "shortcut" && trace.resets == 3);
  h.Act("edit", {{"Alpha / Find / 66008"}, {"66007"}});
  editor("shortcut to row", h.Listing(folder));
  h.Act("edit", {{"Alpha / Find / 66007"}, {"1210"}});
  editor("remove shows neighbor", !h.row.provider && h.Prop("Label") == "Mix" &&
         h.Prop("Icon").empty() && h.Prop("Count") == "1");
  trace.opened.clear();
  h.Act("open");
  editor("multi-content video root", Opened(mixed));
  h.Act("edit", {{"Mix / 66008"}, {"1210"}});
  editor("no search in the first folder", dialog.entries == Strings{"66007", "118", "1210"});
  editor("remove last", Saved().empty() && h.Prop("Count").empty() &&
         h.Prop("Label").empty() && h.Prop("Index").empty());

  // (3.0) From Home itself: which folder and how it is shown, and there it is.
  const int writes = trace.writes;
  h.Act("add", {{""}});
  editor("from Home, the folders at once", dialog.heading == "1037 / 1036" && trace.writes == writes &&
         dialog.entries == Strings{"Alpha", "Alpha / Find", "Alpha / Fire", "Mix"});
  h.Act("add", {{"Alpha / Find"}, {"66007"}});
  editor("the row added is shown", trace.writes == writes + 1 && h.Listing(folder) && h.Prop("Index") == "1");
  h.Act("add", {{"Mix"}, {"66004"}, {"66008"}});
  editor("and so is the next one", h.Prop("Count") == "2" && h.Prop("Index") == "2" && h.Prop("Label") == "Mix");
  g_passwordManager.allowEdit = false;
  h.Act("add");
  g_passwordManager.allowEdit = true;
  editor("the lock of the settings, from Home", trace.writes == writes + 2);
}

void Profiles()
{
  {
    Home h;
    h.OnInitWindow();
    h.Add("Alpha", "66007");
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
  for (auto close : std::array<std::function<void()>, 7>{
           [] { ++state.profile.id; }, [] { windows.switching = true; },
           [] { windows.active = WINDOW_MUSIC_NAV; }, [] { state.profile.files = true; },
           [] { state.gui.skin = std::make_shared<ADDON::CSkinInfo>(); },
           [] { Saved() = "changed"; }, [] { Saved() = "v1:s" + Key(mixed); }})
  {
    Home h;
    h.OnInitWindow();
    h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {"66004"}, {"66007", close}});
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
  h.Add("Alpha", "66007");
  h.Act("edit", {{"", [&] { h.HadesHome("next"); }}});
  profiles("one editor at a time", trace.writes == 1 && dialog.history.size() == 6 && !trace.attached);
}

void Availability()
{
  {
    Home h;
    shares.shares.push_back({alpha + "find", true});
    h.OnInitWindow();
    h.Act("edit", {{"15019"}, {"66005"}, {""}});
    availability("exact folder lock", dialog.entries == Strings{"Alpha", "Alpha / Fire", "Mix"});
    availability("query excluded", std::ranges::find(trace.matched, alpha + "find") != trace.matched.end() &&
                 std::ranges::none_of(trace.matched, [](const auto& path)
                 {
                   return path.find('?') != std::string::npos;
                 }));
    shares.shares = {{alpha, true}};
    h.Act("edit", {{"15019"}, {"66005"}, {""}});
    availability("root lock", dialog.entries == Strings{"Mix"});
    shares.available = false;
    h.Act("edit", {{""}});
    availability("no source list", dialog.entries == Strings{"284"} && !trace.writes);
    g_passwordManager.master = true;
    h.Add("Alpha", "66007");
    availability("master access", trace.writes == 1);
  }
  {
    Home h;
    h.OnInitWindow();
    h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {"66004"},
                   {"66007", [] { state.extensions.installed.clear(); }}});
    availability("removed before add", trace.writes == 0 && Saved().empty());
  }
  {
    Home h;
    h.OnInitWindow();
    h.Act("edit", {{"15019"}, {"66006"}, {"Alpha / Find", [] { state.favourites.saved.clear(); }}});
    availability("favourite removed before add", trace.writes == 0 && Saved().empty());
  }
  {
    Home h;
    h.OnInitWindow();
    h.Add("Alpha", "66008");
    const auto before = Saved();
    h.Act("edit", {{"Alpha / 66008"}, {"66007", [] { shares.shares = {{alpha, true}}; }}});
    availability("locked before mode change", trace.writes == 1 && Saved() == before);
  }
  {
    Home h;
    h.OnInitWindow();
    h.Add("Alpha", "66007");
    h.Add("Mix", "66008");
    state.extensions.installed.erase(state.extensions.installed.begin());
    h.Act("next");
    h.Act("open");
    availability("missing source", !trace.attached && trace.opened.empty() &&
                 h.Prop("Label") == "10005" && h.Prop("Type").empty());
    h.Act("edit", {{"10005 / 66007"}, {"13333"}, {""}});
    availability("move missing source", h.Prop("Index") == "2");
    h.Act("edit", {{"10005 / 66007"}, {"1210"}});
    availability("only what a missing source allows", dialog.entries == Strings{"13332", "1210"});
    availability("remove missing source", h.Prop("Label") == "Mix" && h.Prop("Count") == "1");
  }

  Home h;
  h.OnInitWindow();
  h.Add("Alpha / Find", "66007");
  for (const auto& publish : std::array<std::function<void()>, 4>{
           [] { state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.alpha")); },
           [] { state.extensions.events.Publish(ADDON::AddonEvents::ReInstalled("plugin.video.alpha")); },
           [] { state.extensions.events.Publish(ADDON::AddonEvents::UnInstalled("plugin.video.alpha")); },
           [] { state.favourites.events.Publish({}); }})
  {
    h.Act("next");
    state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.mix"));
    // Kodi sends this for each visit to the add-on.
    state.extensions.events.Publish(ADDON::AddonEvents::MetadataChanged("plugin.video.alpha"));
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
    h.Add("Alpha / Find", "66008");
    trace = {};
    h.Act("search");
    searches("explicit only", trace.Quiet() && h.Prop("Search").empty());
    h.Act("edit", {{"Alpha / Find / 66008"}, {"66002"}});
    dialog.history.clear();
    h.Act("search", {}, {{"matrix", false}});
    h.Act("search", {}, {{"  "}});
    searches("no words, no search", trace.opened.empty());
    h.Act("search", {}, {{" matrix "}});
    searches("one favourite", Opened(folder, true) && dialog.history.empty() &&
             h.Prop("Search") == "1" && !trace.attached && !trace.scripts);
    h.Add("Alpha / Fire", "137");
    trace.opened.clear();
    h.Act("search", {{""}}, {{"x"}});
    searches("chooser cancellation", dialog.entries == Strings{"Alpha / Find", "Alpha / Fire"} &&
             trace.opened.empty());
    h.Act("search", {{"Alpha / Fire"}}, {{"x"}});
    searches("two favourites", Opened(another, true) && !trace.attached);
    trace.opened.clear();
    h.Act("search", {{"Alpha / Find", [] { state.favourites.saved.clear(); }}}, {{"x"}});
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
    h.Act("search", {{"Alpha / Find", change}}, {{"x"}});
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
  h.Add("Alpha", "66007");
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

const std::string trending = alpha + "list?id=1";
const std::string lookup = alpha + "search?type=movie";
const std::string entry = alpha + "?mode=new_search";
const std::string menu = alpha + "?mode=searches";

CFileItem Item(const std::string& path, const std::string& label, bool isFolder = true)
{
  CFileItem item(path, label);
  item.folder = isFolder;
  return item;
}
CFileItem Movie(const std::string& path, const std::string& label)
{
  auto item = Item(path, label, false);
  item.tag = CVideoInfoTag{"movie"};
  return item;
}

// The video window opens a folder that was asked for, and tells what it lists.
void Videos(const std::string& url)
{
  CFileItemList items;
  std::string next;
  if (addons.Run(url, CScriptText::Take(url), &items, &next))
    Listed(url, static_cast<int>(items.size()));
  else if (!next.empty())
    Listed(next, 1);
}
// Opens what Hades asked for last.
void Videos()
{
  if (trace.opened.empty() || trace.opened.back().first != WINDOW_VIDEO_NAV)
    std::abort();
  windows.active = WINDOW_VIDEO_NAV;
  Videos(trace.opened.back().second.front());
  windows.active = WINDOW_HOME;
}

void NoteFile()
{
  const std::string results = alpha + "?mode=list&query=the+matrix&name=Results+for+the+matrix";
  Notes saved;
  notes("folder", saved.Set({Note::Kind::FOLDER, trending, "", "Alpha / 100%\tNew\nÑ", ""}));
  notes("action", saved.Set({Note::Kind::ACTION, entry, menu, "New search", alpha + "q=" + TEXT::BLANK}));
  notes("name", saved.Set({Note::Kind::NAME, folder, "", "Mine", std::string(Note::SAME)}));
  const auto file = saved.Save();
  const auto read = Notes::Parse(file);
  notes("round trip", read.Save() == file && read.All().size() == 3 &&
        read.Find(trending)->name == "Alpha / 100%\tNew\nÑ" && read.Find(entry)->parent == menu &&
        read.Find(entry)->answer == saved.Find(entry)->answer && read.Find(folder)->url == folder);
  notes("one line each", std::ranges::count(file, '\n') == 4);
  notes("no notes, no file", Notes{}.Save().empty() && Notes::Parse("").All().empty());
  for (const auto& bad : Strings{
           "f\tplugin://plugin.video.alpha/\t\tName\t", // cut short
           "f\tRunScript(x)\t\tName\t\n", "f\tfile:///etc\t\tName\t\n",
           "x\t" + trending + "\t\tName\t\n", "f\t" + trending + "\t\tName\n",
           "f\t" + trending + "\t\tName\t\tmore\n", "a\t" + entry + "\t\tName\t\n",
           "a\t" + entry + "\tplugin://plugin.video.mix/\tName\t\n",
           "f\t" + trending + "\t\tName\tplugin://plugin.video.mix/%1A\n",
           "f\t" + trending + "\t\tName\tActivateWindow(Home)\n",
           "f\tplugin://user@plugin.video.alpha/\t\tName\t\n",
           "f\tplugin://plugin.video.alpha/%0A\t\tName\t\n",
           "f\tplugin://plugin.video.alpha/f|opt\t\tName\t\n", "\t\t\t\t\n"})
    notes("a bad line is left out", Notes::Parse(std::string(Notes::HEADER) + bad + "n\t" + folder +
                                                 "\t\tKept\t\n").All().size() ==
          (bad.ends_with('\n') ? 1U : 0U));
  {
    // Any add-on can write in the profile: the size is looked at first, and the file read whole.
    auto& disk = XFILE::CFile::disk;
    std::string& text = disk["7:special://profile/hades-home.txt"];
    text = std::string(Notes::HEADER) + "n\t" + folder + "\t\tKept\t\n";
    text.insert(text.size(), MAX_NOTES_FILE - text.size(), 'x');
    XFILE::CFile::read = 0;
    notes("a file as large as it can be", ReadNotes().All().size() == 1 &&
          XFILE::CFile::read == MAX_NOTES_FILE);
    text += 'x';
    XFILE::CFile::read = 0;
    notes("one that is larger is not read", ReadNotes().All().empty() && !XFILE::CFile::read);
    disk.clear();
    notes("nor one that is not there", ReadNotes().All().empty() && disk.empty());
  }
  notes("another version", Notes::Parse("hades-home 2\nn\t" + folder + "\t\tName\t\n").All().empty());
  std::string many(Notes::HEADER);
  for (int i = 0; i < 100; ++i)
    many += "f\t" + alpha + std::to_string(i) + "\t\tName\t\n";
  notes("no more than there is room for", Notes::Parse(many).All().size() == Notes::MAX_NOTES);
  notes("long", !saved.Set({Note::Kind::FOLDER, alpha + std::string(9000, 'x'), "", "", ""}));
  saved.Keep([](const std::string& url) { return url == entry; });
  notes("forget", saved.All().size() == 1 && saved.Find(entry) && !saved.Find(trending));

  const auto learned = LearnAnswer(entry, menu, results, "The Matrix");
  notes("learned", FillAnswer(learned, "Amélie & Co") ==
        alpha + "?mode=list&query=Am%C3%A9lie%20%26%20Co&name=Results+for+the+matrix");
  notes("inside a longer value", FillAnswer(LearnAnswer(entry, menu, results, "the matrix"), "up") ==
        alpha + "?mode=list&query=up&name=Results%20for%20up");
  notes("not inside a word", FillAnswer(LearnAnswer(entry, menu, alpha + "?q=matrix&id=my_matrix",
                                                    "matrix"), "up") == alpha + "?q=up&id=my_matrix");
  notes("path", FillAnswer(LearnAnswer(entry, menu, alpha + "search/dune%20two/1", "dune two"), "up") ==
        alpha + "search/up/1");
  for (const auto& [address, text] : std::array<std::pair<std::string, std::string>, 8>{
           {{alpha + "?q=up", "up"}, {alpha + "?q=matrixes", "matrix"}, {alpha + "?matrix=1", "matrix"},
            {alpha + "?id=77", "matrix"}, {"plugin://plugin.video.mix/?q=matrix", "matrix"},
            {"plugin://plugin.video.delta/?q=matrix", "matrix"},
            {alpha + "?mode=searches", "searches"}, {alpha + "?q=new_search", "new_search"}}})
    notes("nothing certain", LearnAnswer(entry, menu, address, text).empty());
  notes("a note accepts it", Notes{}.Set({Note::Kind::ACTION, entry, menu, "x", learned}));
  notes("words cannot leave their place", FillAnswer(learned, "x&mode=delete#/../\x1a|\n").find(
            "query=x%26mode%3Ddelete%23%2F..%2F%1A%7C%0A&") != std::string::npos);
}

void Words()
{
  using Reply = CScriptText::Reply;
  std::string text;
  const auto make = [](std::optional<std::string> value = "matrix")
  { return std::make_shared<CScriptText>(std::move(value), 60s); };

  words("nobody waits", !CScriptText::Waiting() &&
        CScriptText::Answer("a", 1, false, text) == Reply::KEYBOARD);
  auto ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  words("strangers", CScriptText::Waiting() && CScriptText::Answer("b", 5, false, text) == Reply::KEYBOARD &&
        CScriptText::Answer("a", 6, false, text) == Reply::KEYBOARD && text.empty());
  words("given", CScriptText::Answer("a", 5, false, text) == Reply::TEXT && text == "matrix" &&
        ticket->Asked());
  words("once", !CScriptText::Waiting() && CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);
  CScriptText::Starting("a", ticket);
  words("not again in another run", !CScriptText::Waiting());

  // An interpreter can be used again, with the same id, for something else.
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  CScriptText::Starting("a", nullptr);
  words("ends with the next run", CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD &&
        !ticket->Asked());
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  CScriptText::Starting("b", nullptr);
  words("not with another add-on", CScriptText::Waiting());
  ticket->End();
  words("ends with its run", CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);

  text.clear();
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  words("never in a hidden field", CScriptText::Answer("a", 5, true, text) == Reply::KEYBOARD &&
        text.empty() && !ticket->Asked() &&
        CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  TestClock::Pass(61s);
  words("time limit", CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD && text.empty());
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(-1);
  words("did not start", !CScriptText::Waiting());

  ticket = make(std::nullopt);
  CScriptText::Starting("a", ticket);
  ticket->Started(0);
  words("only find out", !ticket->HasText() && CScriptText::Answer("a", 0, false, text) == Reply::DECLINED &&
        text.empty() && ticket->Asked());
  words("a script that insists", CScriptText::Answer("a", 0, false, text) == Reply::DECLINED &&
        CScriptText::Answer("a", 0, true, text) == Reply::DECLINED);
  ticket->End();
  CScriptText::Starting("a", nullptr);
  words("nothing left of it", !CScriptText::Waiting());

  // Whether a run asked for nothing is only known when it is over, and not where its text was lost.
  for (const int way : {0, 1, 2, 3, 4, 5})
  {
    ticket = make();
    CScriptText::Starting("a", ticket);
    ticket->Started(5);
    const bool before = ticket->NeverAsked();
    if (way == 1)
      CScriptText::Answer("a", 5, false, text);
    else if (way == 2)
      CScriptText::Answer("a", 5, true, text);
    else if (way == 3)
      CScriptText::Starting("a", nullptr);
    else if (way == 4)
      TestClock::Pass(61s);
    if (way == 4)
      CScriptText::Answer("a", 5, false, text);
    else if (way == 5)
      ticket->Leave();
    ticket->End();
    words("never asked", !before && ticket->NeverAsked() == (way == 0));
  }
  CScriptText::Starting("a", nullptr);

  // A run in the background never opens a keyboard, with words or without them.
  const auto quiet = [](std::optional<std::string> value)
  { return std::make_shared<CScriptText>(std::move(value), 60s, CScriptText::Run::BACKGROUND); };
  for (const bool given : {true, false})
  {
    text.clear();
    ticket = quiet(given ? std::optional<std::string>{"matrix"} : std::nullopt);
    CScriptText::Starting("a", ticket);
    ticket->Started(5);
    words("behind the user", CScriptText::Answer("a", 5, false, text) ==
          (given ? Reply::TEXT : Reply::DECLINED) && text == (given ? "matrix" : "") && ticket->Asked());
    text.clear();
    words("nothing more behind the user", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED &&
          CScriptText::Answer("a", 5, true, text) == Reply::DECLINED && text.empty());
    // The user goes to the same add-on meanwhile: that run has its own words and its own keyboard.
    auto window = make("dune");
    CScriptText::Starting("a", window);
    window->Started(6);
    words("two runs at a time", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED &&
          CScriptText::Answer("a", 6, false, text) == Reply::TEXT && text == "dune" &&
          CScriptText::Answer("a", 6, false, text) == Reply::KEYBOARD);
    window->End();
    ticket->End();
    words("gone after both", !CScriptText::Waiting() &&
          CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);
  }
  ticket = quiet("matrix");
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  words("a password behind the user", CScriptText::Answer("a", 5, true, text) == Reply::DECLINED &&
        !ticket->Asked() && CScriptText::Answer("a", 5, false, text) == Reply::DECLINED);
  TestClock::Pass(61s);
  CScriptText::Starting("b", nullptr);
  words("late behind the user", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED);
  ticket->End();
  words("a script that goes on after its folder", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED);
  CScriptText::Starting("a", nullptr);
  words("until the next run, which can have its id", !CScriptText::Waiting() &&
        CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);

  // Nobody wants it any more, before it starts or while it runs.
  for (const bool early : {true, false})
    for (const auto& left : {make(), quiet("matrix")})
    {
      text.clear();
      if (early)
        left->Leave();
      CScriptText::Starting("a", left);
      left->Started(5);
      left->Leave();
      words("left", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED &&
            CScriptText::Answer("a", 5, true, text) == Reply::DECLINED && text.empty());
      left->End();
    }
  CScriptText::Starting("a", nullptr);

  // A script can ask before its id is known here.
  ticket = make();
  CScriptText::Starting("a", ticket);
  Reply reply{};
  std::thread script([&] { reply = CScriptText::Answer("a", 9, false, text); });
  std::this_thread::sleep_for(50ms);
  ticket->Started(9);
  script.join();
  words("asked early", reply == Reply::TEXT && text == "matrix");

  ticket = make();
  CScriptText::Offer("x", ticket);
  words("offered to one address", !CScriptText::Take("y") && CScriptText::Take("x") == ticket &&
        !CScriptText::Take("x"));
  CScriptText::Offer("x", ticket);
  ticket->Leave();
  words("withdrawn", !CScriptText::Take("x"));
  ticket = make();
  CScriptText::Offer("x", ticket);
  TestClock::Pass(61s);
  words("offered too long ago", !CScriptText::Take("x"));
}

void Folders()
{
  Home h;
  h.OnInitWindow();
  auto& pages = addons.pages;
  pages[alpha].items = {Item(menu, "Search"), Item(alpha + "movies", "[B]Movies[/B]"),
                        Item("plugin://plugin.video.alpha/settings", "Settings", false),
                        Item("RunScript(x)", "Command"), Item("plugin://gone/x", "Gone")};
  pages[alpha + "movies"].items = {Item(trending, "Trend\ning"), Movie(alpha + "play?1", "A film")};
  pages[trending].items = {Movie(alpha + "play?1", "A film")};
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {"Movies"}, {"Trend ing"}, {"66004"}, {"66007"}});
  browse("only folders of plug-ins", dialog.history[3] ==
         Strings{"66004", "Search", "Movies", "Gone"});
  h.Act("next");
  browse("any folder as a row", h.Listing(trending) && h.Prop("Label") == "Alpha / Trend ing" &&
         h.Prop("Icon") == "special://skin/icon.png" && trace.scripts == 3);
  browse("its address stays out of the skin", Saved() == "v1:r" + Key(trending) &&
         XFILE::CFile::disk.size() == 1 && XFILE::CFile::disk.begin()->first ==
         "7:special://profile/hades-home.txt");

  trace.scripts = 0;
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {"Movies"}, {""}, {""}});
  browse("the way back does not ask again", trace.scripts == 2 && trace.writes == 1);

  // A folder of an add-on that is gone cannot be put on Home, whoever lists it.
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {"Gone"}, {"66004"}, {"66007"}});
  browse("only enabled video add-ons", trace.writes == 1);

  pages[alpha].ok = false;
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"},
                 {"66015", [&] { pages[alpha].ok = true; }}, {""}});
  browse("failure and retry", dialog.history[dialog.history.size() - 2] == Strings{"66015"} &&
         dialog.entries.size() > 1);
  CGUIDialogBusy::cancel = true;
  const auto before = dialog.history.size();
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}});
  browse("stopped by the user", dialog.history.size() == before + 3 && trace.writes == 1);

  // Search: the folder that asks is found by listing it. No words are ever invented for it.
  pages[menu].items = {Item(lookup, "Films"), Item(entry, "New search", false),
                       Movie(alpha + "play?2", "Last film")};
  pages[lookup].asks = Page::TEXT;
  h.Act("edit", {{"15019"}, {"66006"}, {"Alpha"}, {"Search"}, {"Films"}});
  browse("what a search can be", dialog.history.back() == Strings{"66004", "Films", "New search"});
  browse("found", addons.given == Strings{""} && Saved() == "v1:r" + Key(trending) + "q" + Key(lookup));
  trace.scripts = 0;
  h.Act("edit", {{"15019"}, {"66006"}, {"Alpha"}, {"Search"}, {"New search"}});
  browse("an entry is chosen without running it", trace.scripts == 2 && trace.actions.empty() &&
         Saved().ends_with("q" + Key(entry)));
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {"Search"}, {"Films"}, {"66018"}, {""}, {""}});
  browse("a search is no row", trace.writes == 3);
  pages[lookup].asks = Page::PASSWORD;
  h.Act("edit", {{"15019"}, {"66006"}, {"Alpha"}, {"Search"}, {"Films"}, {"66015"}, {""}, {""}, {""}});
  browse("a password field is not a search", addons.given.back() == "(keyboard)" && trace.writes == 3);

  // Nor by the ways that do not walk through the add-on: the editor of what is there already, and a
  // favourite. No keyboard opens to find out. It can be a shortcut, and one that fails now a row.
  pages[lookup].asks = Page::TEXT;
  pages[lookup].again = Page::TEXT;
  auto placed = Saved();
  auto keyboards = std::ranges::count(addons.given, "(keyboard)");
  trace.scripts = 0;
  h.Act("edit", {{"Alpha / Films / 137"}, {"66007"}, {"66018"}});
  browse("a search does not become a row", Saved() == placed && trace.scripts == 1 &&
         dialog.entries == Strings{"66018"});
  h.Act("edit", {{"Alpha / Films / 137"}, {"66008"}});
  browse("a shortcut needs no look at it", Saved() != placed && trace.scripts == 1);
  placed = Saved();
  h.Act("edit", {{"Alpha / Films / 66008"}, {"66007"}, {"66018"}});
  browse("nor does its shortcut", Saved() == placed && trace.scripts == 2);
  h.Act("edit", {{"Alpha / Films / 66008"}, {"66002"}});
  placed = Saved();
  pages[folder].asks = Page::TEXT;
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha / Find"}, {"66007"}, {"66018"}});
  browse("nor a favourite that asks", Saved() == placed && trace.scripts == 3);
  browse("no keyboard to find out", std::ranges::count(addons.given, "(keyboard)") == keyboards);
  CGUIDialogBusy::cancel = true;
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha / Find"}, {"66007"}});
  browse("stopped before it is known", Saved() == placed);
  pages[folder] = {};
  pages[folder].ok = false;
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha / Find"}, {"66007"}});
  browse("a folder that fails now", Saved() == placed + "r" + Key(folder));
  h.Act("edit", {{"Alpha / Find / 66007"}, {"1210"}});
  pages[folder] = {};
  pages[lookup].again = Page::NOTHING;
  trace.writes = 3;

  // Names
  h.Act("edit", {{"Alpha / Trend ing / 66007"}, {"118"}, {""}}, {{" [B]Tonight[/B] "}});
  h.Act("clear");
  h.Act("next");
  browse("rename", h.Prop("Label") == "Tonight" && h.Prop("Index") == "1");
  h.Act("edit", {{"Tonight / 66007"}, {"118"}}, {{""}});
  h.Act("edit", {{"Tonight / 66007"}, {"118"}}, {{"x", false}});
  browse("a folder needs a name", dialog.history.back().front() == "66008");
  h.Add("Alpha / Find", "66008");
  h.Act("edit", {{"Alpha / Find / 66008"}, {"118"}, {""}}, {{"Mine"}});
  h.Act("edit", {{"Mine / 66008"}, {"118"}, {""}}, {{""}});
  browse("a favourite gets its own back", dialog.entries[3] == "Alpha / Find / 66008");

  // The folder chosen stays when a favourite of it comes and goes.
  state.favourites.Add("Trend", trending);
  h.Act("clear");
  h.Act("next");
  state.favourites.saved.clear();
  state.favourites.events.Publish({});
  h.FrameMove();
  browse("not tied to a favourite", h.Prop("Label") == "Tonight" && h.row.provider);
  h.Act("edit", {{"Tonight / 66007"}, {"1210"}});
  browse("forgotten when removed", XFILE::CFile::disk.begin()->second.find("list?id=1") ==
         std::string::npos);
  const auto file = XFILE::CFile::disk;
  const auto setting = Saved();
  XFILE::CFile::full = true;
  h.Act("edit", {{"15019"}, {"66005"}, {"Alpha"}, {"Movies"}, {"Trend ing"}, {"66004"}, {"66007"}});
  browse("a full disk changes nothing", Saved() == setting && XFILE::CFile::disk == file &&
         trace.notices.back() == "257: 66020");
}

void RowStates()
{
  Home h;
  Saved() = "v1:r" + Key(folder) + "r" + Key(another);
  h.OnInitWindow();
  h.FrameMove();
  rows("nothing at the start", trace.Quiet() && h.Prop("State").empty());
  h.Act("next");
  rows("loading", h.Prop("State") == "loading" && h.Prop("Message").empty() && trace.asked == 1);
  TestClock::Pass(9s);
  h.FrameMove();
  rows("slow", h.Prop("State") == "slow" && h.Prop("Message") == "66009" && h.row.provider);
  auto request = h.row.provider->request;
  TestClock::Pass(52s);
  h.FrameMove();
  rows("too slow", h.Prop("State") == "failed" && h.Prop("Message") == "66010" && !request->Wanted());
  h.Act("retry");
  rows("retry", h.Prop("State") == "loading" && trace.asked == 2 && h.Prop("Index") == "1" &&
       h.row.provider->request != request);
  h.row.Fail();
  h.FrameMove();
  rows("failed", h.Prop("State") == "failed");
  h.Act("retry");
  h.row.Fetch({});
  h.FrameMove();
  rows("empty", h.Prop("State") == "empty" && h.Prop("Message") == "66011");
  h.Act("retry");
  h.row.Fetch({first, second});
  h.FrameMove();
  rows("ready", h.Prop("State") == "ready" && h.Prop("Message").empty());

  // The last answer comes back with its row.
  request = h.row.provider->request;
  h.Act("next");
  rows("left without waiting", !request->wanted && h.Listing(another) && h.row.items.empty());
  h.Act("previous");
  rows("recent answer", h.Prop("State") == "ready" && h.row.items.size() == 2 && trace.asked == 5 &&
       !h.row.provider->request);
  TestClock::Pass(11min);
  h.Act("clear");
  h.Act("next");
  rows("old answer while asking", h.Prop("State") == "ready" && h.row.items.size() == 2 &&
       trace.asked == 6 && h.row.provider->request);
  h.row.Fail();
  h.FrameMove();
  rows("old answer without the net", h.Prop("State") == "ready" && h.row.items.size() == 2);
  h.Focus(28113);
  h.row.selected = 1;
  h.Leave();
  h.Back();
  h.FrameMove();
  rows("back at once, and asked again", h.focused == 28113 && h.row.selected == 1 &&
       trace.asked == 7);
  h.row.Fetch({});
  h.FrameMove();
  h.Act("clear");
  h.Act("next");
  rows("an empty answer is not kept", h.row.items.empty() && h.Prop("State") == "loading");
  h.row.Fetch({first});
  h.FrameMove();

  // Not for another profile, a locked one, or after the skin is unloaded.
  for (const auto& change : std::array<std::function<void()>, 3>{
           [&] { Saved(19) = Saved(); state.profile.id = 19; h.OnInitWindow(); state.profile.id = 7; },
           [&] { state.profile.video = true; h.OnInitWindow(); state.profile.video = false; },
           [&] { h.Unload(); }})
  {
    change();
    h.OnInitWindow();
    h.Act("next");
    rows("private to who asked", h.Listing(folder) && h.row.items.empty());
    h.row.Fetch({first});
    h.FrameMove();
  }
  h.Act("clear");
  h.Act("next");
  rows("kept otherwise", h.row.items.size() == 1);
  state.extensions.events.Publish(ADDON::AddonEvents::ReInstalled("plugin.video.alpha"));
  h.FrameMove();
  h.Act("next");
  rows("forgotten with a changed add-on", h.row.items.empty());

  // A row that asks for text, as one placed before could: no keyboard, and it says what to do.
  const auto run = [&h](CFileItemList* items = nullptr)
  {
    CFileItemList none;
    auto& request = *h.row.provider->request;
    const bool ok = addons.Run(h.row.provider->url, request.text, items ? items : &none);
    request.state = !ok ? CPluginRequest::State::FAILED
                        : (items ? CPluginRequest::State::READY : CPluginRequest::State::EMPTY);
    h.FrameMove();
  };
  h.Act("clear");
  h.Act("next");
  auto& page = addons.pages[folder];
  page = {{}, Page::TEXT};
  run();
  rows("a row that asks", h.Prop("State") == "empty" && h.Prop("Message") == "66018" &&
       addons.given == Strings{""});
  page = {};
  page.late = Page::TEXT;
  h.Act("retry");
  rows("asked again", h.Prop("State") == "loading" && h.Prop("Message").empty());
  auto late = h.row.provider->request->text;
  run();
  rows("one that asks once its folder is done", addons.given == Strings{"", ""} && late->Asked() &&
       h.Prop("Message") == "66018");
  page = {{}, Page::PASSWORD};
  page.again = Page::PASSWORD;
  h.Act("retry");
  run();
  rows("one that asks for a password", h.Prop("State") == "failed" && h.Prop("Message") == "66010" &&
       addons.given.size() == 4 && !std::ranges::count(addons.given, "(keyboard)"));
  h.Act("retry");
  late = h.row.provider->request->text;
  CScriptText::Starting("plugin.video.alpha", late);
  late->Started(77);
  h.Act("next");
  std::string typed;
  rows("one that is left while it works", CScriptText::Answer("plugin.video.alpha", 77, false, typed) ==
       CScriptText::Reply::DECLINED);
  late->End();
  h.Act("previous");
  page = {{Item(first, "One")}};
  CFileItemList items;
  h.Act("retry");
  run(&items);
  TestClock::Pass(11min);
  h.Act("clear");
  h.Act("next");
  page = {{}, Page::TEXT};
  run();
  rows("the answer of before stays", h.Prop("State") == "ready" && h.Prop("Message").empty());
  h.Act("clear");
  rows("clean", h.Prop("State").empty() && h.Prop("Message").empty() && h.Prop("Label").empty());
}

// Puts a folder in the search as the editor does.
void SearchIn(const std::string& url, const std::string& parent = "", const std::string& answer = "")
{
  const auto config = ReadConfig(7);
  auto changed = *config;
  if (!changed.notes.Set({parent.empty() ? Note::Kind::FOLDER : Note::Kind::ACTION, url, parent,
                          "Alpha / " + url.substr(url.find('/', 9) + 1), answer}) ||
      !changed.pins.Add({Key(url), false, true}) || !WriteConfig(7, *config, changed))
    std::abort();
}
std::string Answer(const std::string& url)
{
  const auto config = ReadConfig(7);
  const auto* note = config->notes.Find(url);
  return note ? note->answer : "none";
}

void Answers()
{
  auto& pages = addons.pages;
  {
    // An add-on that asks for the words and lists the results.
    Home h;
    h.OnInitWindow();
    SearchIn(lookup);
    pages[lookup] = {{Movie(first, "The Matrix")}, Page::TEXT};
    h.Act("search", {}, {{"matrix"}});
    searches("the words wait for the add-on", Opened(lookup, true) && !trace.scripts);
    Videos();
    searches("written for the add-on", addons.given == Strings{"matrix"} &&
             CGUIKeyboardFactory::shown == 1 && Answer(lookup) == "*");
    Videos();
    searches("a refresh asks the user", addons.given.back() == "(keyboard)");
    trace.opened.clear();
    h.Act("search", {}, {{"dune"}});
    Listed("plugin://plugin.video.mix/dune", 3);
    Videos();
    searches("the words of each search", addons.given.back() == "dune" && Answer(lookup) == "*");
  }
  {
    // An add-on that opens the results in a folder of their own.
    Home h;
    h.OnInitWindow();
    SearchIn(lookup);
    pages[lookup] = {{}, Page::TEXT, true, alpha + "?mode=results&q="};
    h.Act("search", {}, {{"matrix"}});
    Videos();
    searches("where the results are", FillAnswer(Answer(lookup), "up") == alpha + "?mode=results&q=up");
    trace.opened.clear();
    h.Act("search", {}, {{"dune 2"}});
    searches("straight to the results", Opened(alpha + "?mode=results&q=dune%202", true));
  }
  {
    // An entry with no folder: its own folder opens first, then the entry runs once.
    Home h;
    h.OnInitWindow();
    SearchIn(entry, menu);
    pages[menu].items = {Item(entry, "New search", false)};
    pages[entry] = {{}, Page::TEXT, true, alpha + "?mode=results&q="};
    h.Act("search", {}, {{"matrix"}});
    searches("the folder of an entry", Opened(menu, true) && trace.actions.empty());
    Listed(alpha + "other", 3);
    searches("only in its folder", trace.actions.empty());
    Videos();
    searches("then the entry", trace.actions == Strings{entry} && addons.given == Strings{"matrix"});
    Listed(menu, 1);
    Listed(addons.pages["next"].then, 20);
    searches("learned from it", FillAnswer(Answer(entry), "up") == alpha + "?mode=results&q=up" &&
             trace.actions.size() == 1);
  }
  {
    // A folder that asks for nothing opens, as it always did.
    Home h;
    h.OnInitWindow();
    h.Add("Alpha / Find", "137");
    pages[folder].items = {Item(alpha + "1", "One")};
    h.Act("search", {}, {{"matrix"}});
    Videos();
    searches("told once", trace.notices == Strings{"Alpha / Find: 66017"} && Answer(folder) == "-");
    trace.opened.clear();
    h.Act("search");
    Videos();
    searches("no words for a folder", Opened(folder, true) && CGUIKeyboardFactory::shown == 1 &&
             trace.notices.size() == 1);
  }
  for (const int way : {0, 1, 2, 3, 4})
  {
    // The words were lost, so that the folder opened as if it asked for nothing. It is not noted.
    Home h;
    h.OnInitWindow();
    SearchIn(lookup);
    auto& page = pages[lookup];
    page = {{Movie(first, "The Matrix")}, way == 1 ? Page::PASSWORD : Page::TEXT};
    if (way == 0)
      page.during = [] { CScriptText::Starting("plugin.video.alpha", nullptr); };
    else if (way == 2)
      page.during = [] { TestClock::Pass(61s); };
    h.Act("search", {}, {{"matrix"}});
    if (way < 3)
      addons.Run(lookup, CScriptText::Take(lookup), nullptr); // The user typed them there.
    else if (way == 4)
      CScriptText::Starting("plugin.video.alpha", CScriptText::Take(lookup)); // It goes on.
    Listed(lookup, 1);
    searches("not known without its words", Answer(lookup).empty() && trace.notices.empty());
    trace.opened.clear();
    page = {{Movie(first, "The Matrix")}, Page::TEXT};
    h.Act("search", {}, {{"dune"}});
    Videos();
    searches("and learned the next time", addons.given.back() == "dune" && Answer(lookup) == "*");
  }
  for (const int way : {0, 1, 2, 3})
  {
    // What does not belong to the search teaches nothing.
    Home h;
    h.OnInitWindow();
    SearchIn(lookup);
    pages[lookup] = {{}, Page::TEXT, true, alpha + "?mode=results&q="};
    h.Act("search", {}, {{"matrix"}});
    std::string results;
    if (way >= 2)
    {
      // The same words, but not because the add-on asked for them.
      pages[lookup].asks = way == 2 ? Page::NOTHING : Page::PASSWORD;
      pages[lookup].then = alpha + "?q=matrix";
    }
    addons.Run(lookup, CScriptText::Take(lookup), nullptr, &results);
    if (way == 0)
      TestClock::Pass(121s);
    else if (way == 1)
      state.profile.id = 19;
    if (results.empty())
      results = alpha + "?q=matrix";
    Listed(results, 1);
    state.profile.id = 7;
    searches("not from something else", Answer(lookup).empty());
  }
  {
    // A row of Home that is a search asks for the words and goes to that add-on alone.
    Home h;
    h.OnInitWindow();
    SearchIn(entry, menu);
    SearchIn(lookup);
    h.Act("previous");
    h.Act("open", {}, {{"matrix"}});
    searches("from its shortcut", Opened(lookup, true) && h.Prop("Type") == "shortcut");
  }
}

struct Results : CGUIWindowHadesSearch
{
  using CGUIWindowHadesSearch::OnDeinitWindow;
  using CGUIWindowHadesSearch::OnInitWindow;
  Results() { windows.search = static_cast<CGUIWindowHadesSearch*>(this); }
  void Open()
  {
    if (trace.opened.empty() || trace.opened.back().first != WINDOW_HADES_SEARCH)
      std::abort();
    windows.active = WINDOW_HADES_SEARCH;
    OnInitWindow();
    focused = 28200;
    FrameMove();
  }
  void Leave(int next)
  {
    OnDeinitWindow(next);
    windows.active = next;
  }
  std::string Get(const std::string& name) { return properties["Hades.Search." + name]; }
  void Click(int control)
  {
    CGUIMessage msg(GUI_MSG_CLICKED, control, GetID());
    OnMessage(msg);
  }
  std::string States()
  {
    std::string all;
    for (int i = 1; i <= 6; ++i)
      if (const auto state = Get(std::to_string(i) + ".State"); !state.empty())
        all += (all.empty() ? "" : " ") + state;
    return all;
  }
};

void SearchPage()
{
  const std::string mix = "plugin://plugin.video.mix/find";
  const std::string blank = alpha + "?q=" + TEXT::BLANK;
  {
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup);
    h.Act("search", {}, {{"matrix"}});
    page("the first search of the only add-on opens there", Opened(lookup, true));
  }
  {
    Home h;
    Results p;
    state.gui.skin->page = true;
    state.extensions.Install("plugin.video.third", "Third", "", true, false);
    h.OnInitWindow();
    for (const auto& url : {lookup, mix, std::string("plugin://plugin.video.third/find")})
      SearchIn(url, "", "*");
    h.Act("search", {}, {{"matrix"}});
    p.Open();
    page("no more than two at once", p.States() == "loading loading waiting");
    p.Leave(WINDOW_HOME);
  }
  {
    // The address of the results asks for the words again. Here it is a search already.
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup, "", blank);
    SearchIn(mix, "", "*");
    h.Act("search", {}, {{"matrix"}});
    p.Open();
    addons.pages[alpha + "?q=matrix"] = {{}, Page::TEXT};
    auto& request = *p.lists[28201].provider->request;
    addons.Run(alpha + "?q=matrix", request.text, nullptr);
    request.state = CPluginRequest::State::FAILED;
    p.FrameMove();
    page("results that ask", p.Get("1.State") == "empty" && p.Get("1.Message") == "284" &&
         p.Get("1.Action") == "66013" && addons.given == Strings{""});
    p.Leave(WINDOW_HOME);
  }
  Home h;
  Results p;
  state.gui.skin->page = true;
  h.OnInitWindow();
  SearchIn(lookup, "", "*");
  SearchIn(entry, menu, blank);
  SearchIn(mix, "", "*");
  SearchIn(alpha + "new");
  SearchIn(alpha + "plain", "", "-");
  SearchIn(alpha + "last", "", "*");
  trace = {};
  h.Act("search", {}, {{"matrix"}});
  page("one question", CGUIKeyboardFactory::shown == 1 && trace.opened.size() == 1 && !trace.asked);
  p.Open();
  page("two at a time, one for each add-on", p.States() == "loading waiting loading open open waiting" &&
       trace.asked == 2 && p.lists[28201].provider->url == lookup &&
       p.lists[28203].provider->url == mix);
  page("what the page says", p.Get("Text") == "matrix" && p.Get("Count") == "6" &&
       p.Get("1.Label") == "Alpha / search?type=movie" && p.Get("4.Message") == "66016" &&
       p.Get("4.Action") == "66013" && p.Get("5.Message") == "66017" && p.Get("1.Action").empty());
  CScriptText::Starting("plugin.video.alpha", p.lists[28201].provider->request->text);
  p.lists[28201].provider->request->text->Started(3);
  std::string text;
  page("the words of the search", CScriptText::Answer("plugin.video.alpha", 3, false, text) ==
       CScriptText::Reply::TEXT && text == "matrix");
  page("no keyboard over the page", CScriptText::Answer("plugin.video.alpha", 3, false, text) ==
       CScriptText::Reply::DECLINED);
  p.lists[28201].provider->request->text->End();
  p.lists[28201].Fetch({}, false);
  p.FrameMove();
  page("next in turn", p.States() == "empty loading loading open open waiting" &&
       p.lists[28202].provider->url == alpha + "?q=matrix" &&
       !p.lists[28202].provider->request->text->HasText() && p.Get("1.Message") == "284" &&
       p.focused == 28200);
  p.lists[28202].Fetch({first, second}, false);
  p.FrameMove();
  page("wait for the skin to show it", p.focused == 28200 && p.Get("2.Action") == "66014");
  p.lists[28202].canFocus = true;
  p.FrameMove();
  page("focus on the first results", p.focused == 28202);
  // The add-on took the words, so that it is no keyboard that is missing.
  CScriptText::Starting("plugin.video.mix", p.lists[28203].provider->request->text);
  p.lists[28203].provider->request->text->Started(4);
  const bool taken = CScriptText::Answer("plugin.video.mix", 4, false, text) == CScriptText::Reply::TEXT;
  p.lists[28203].provider->request->text->End();
  p.lists[28203].Fail();
  p.FrameMove();
  page("failed", taken && p.Get("3.State") == "failed" && p.Get("3.Message") == "66010" &&
       p.Get("3.Action") == "66015" && p.Get("6.State") == "waiting");
  p.focused = 28223;
  p.Click(28223);
  p.visible = {28200, 28221, 28222, 28203};
  p.previous.shown = false; // The skin has no button for a row that is asked.
  p.FrameMove();
  page("the focus goes to the list of its row", p.focused == 28203);
  p.visible = {28200, 28221, 28222, 28223};
  p.FrameMove();
  page("the focus goes to the button of its row", p.focused == 28223);
  p.previous.shown = true;
  p.group.shown = false; // The same button, in the other shape of the row
  trace.focusEvents = 0;
  p.FrameMove();
  page("the focus stays on the same button", p.focused == 28223 && trace.focusEvents == 1);
  p.visible = {28200, 28221, 28222};
  p.FrameMove();
  page("the focus goes to the words", p.focused == 28200);
  p.group.shown = true;
  CScriptText::Starting("plugin.video.mix", {}); // the run before is over
  page("retry", p.Get("3.State") == "loading" && trace.asked == 4);
  p.lists[28203].Fail();
  p.FrameMove();
  page("a second failure offers the add-on", p.Get("3.Action") == "66013");
  p.OnAction(CAction{1});
  p.focused = 28224;
  p.FrameMove();
  page("started when the user is near", p.Get("6.State") == "loading");

  // To the add-on and back, with everything as it was.
  trace.opened.clear();
  p.Click(28222);
  page("see all goes to the results", Opened(alpha + "?q=matrix", true));
  p.Leave(WINDOW_VIDEO_NAV);
  state.extensions.events.Publish(ADDON::AddonEvents::MetadataChanged("plugin.video.alpha"));
  const auto asked = trace.asked;
  p.OnInitWindow();
  windows.active = WINDOW_HADES_SEARCH;
  p.FrameMove();
  page("back without asking again", trace.asked == asked && p.lists[28202].items.size() == 2);
  p.lists[28206].Fetch({third});
  p.FrameMove();
  trace.opened.clear();
  p.Click(28224);
  addons.pages[alpha + "new"] = {{Movie(first, "The Matrix")}, Page::TEXT};
  p.Leave(WINDOW_VIDEO_NAV);
  Videos();
  windows.active = WINDOW_HADES_SEARCH;
  p.OnInitWindow();
  p.FrameMove();
  page("learned on the way", addons.given.back() == "matrix" && p.Get("4.State") == "loading");
  trace.opened.clear();
  p.Click(28221);
  page("no results: look in the add-on", Opened(lookup, true));

  // New words from the page
  CGUIKeyboardFactory::plan = {{"dune"}};
  p.Click(28200);
  p.FrameMove();
  page("other words", p.Get("Text") == "dune" && p.lists[28202].items.empty() &&
       p.focused == 28200 && p.Get("1.State") == "loading");
  p.OnAction(CAction{1});
  p.lists[28201].Fetch({first});
  p.FrameMove();
  page("the focus belongs to the user", p.focused == 28200 && p.Get("1.State") == "ready");
  const auto before = trace.asked;
  state.extensions.events.Publish(ADDON::AddonEvents::ReInstalled("plugin.video.alpha"));
  p.FrameMove();
  page("an updated add-on is asked again", p.Get("1.State") == "loading" && trace.asked == before + 1 &&
       p.lists[28201].provider->url == lookup);
  p.lists[28201].Fetch({first});
  p.FrameMove();
  const auto installed = state.extensions.installed;
  std::erase_if(state.extensions.installed, [](const auto& addon) { return addon->ID() == "plugin.video.mix"; });
  state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.mix"));
  p.FrameMove();
  page("an add-on that goes", p.Get("3.State") == "gone" && p.Get("3.Message") == "10005" &&
       !p.lists[28203].provider && p.Get("3.Action").empty());
  p.Click(28223);
  page("nothing to press there", trace.opened.size() == 1);
  p.Click(28221);
  p.Leave(WINDOW_VIDEO_NAV);
  state.extensions.installed = installed;
  p.OnInitWindow();
  windows.active = WINDOW_HADES_SEARCH;
  p.FrameMove();
  page("an add-on that is back", p.Get("3.State") == "loading" && p.Get("1.State") == "ready");

  const auto request = p.lists[28202].provider ? p.lists[28202].provider->request : nullptr;
  p.Leave(WINDOW_HOME);
  page("cleared when left", !p.lists[28201].provider && p.lists[28201].items.empty() &&
       p.States().empty() && p.Get("Text").empty() && p.Get("1.Label").empty() &&
       (!request || !request->wanted) && state.extensions.events.handlers.empty() &&
       !CScriptText::Waiting());
  h.Init(WINDOW_HADES_SEARCH, WINDOW_HADES_SEARCH);
  trace.opened.clear();
  h.Act("search");
  p.Open();
  page("the last searches, the next time", p.Get("Start") == "1" && p.States().empty() &&
       p.Get("Last.1") == "dune" && p.Get("Last.2") == "matrix" && p.Get("Last.3").empty());
  p.Click(28262);
  p.FrameMove();
  page("one of them searched for again", p.Get("Text") == "matrix" && p.Get("Start").empty() &&
       p.Get("1.State") == "loading" && p.focused == 28200);
  state.profile.video = true;
  p.FrameMove();
  page("cleared when locked", !p.lists[28201].provider && p.States().empty() && p.Get("Text").empty());
}

void LastSearches()
{
  const std::string file = "7:special://profile/hades-searches.txt";
  auto& disk = XFILE::CFile::disk;
  const std::string mix = "plugin://plugin.video.mix/find";
  const auto start = [&mix](Home& h)
  {
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup, "", "*");
    SearchIn(mix, "", "*");
    trace = {};
  };
  {
    // Nothing to offer: the keyboard at once, as always. What is typed is the first of them.
    Home h;
    Results p;
    start(h);
    h.Act("search", {}, {{" The Matrix "}});
    recent("the keyboard while there are none", CGUIKeyboardFactory::shown == 1 && disk[file] == "The Matrix\n");
    p.Open();
    recent("straight to the results", p.Get("Start").empty() && p.States() == "loading loading");
    // The same words in another case are the same search, as they were typed last, and go first.
    for (const char* text : {"dune", "alien", "THE MATRIX", "THE MATRIX"})
    {
      CGUIKeyboardFactory::plan = {{text}};
      p.Click(28200);
    }
    recent("no search twice, the newest first", disk[file] == "THE MATRIX\nalien\ndune\n");
    recent("in any alphabet", (disk[file] = "Pel\u00edcula\n\u0414\u044e\u043d\u0430\nPEL\u00cdCULA\n"
                                            "\u0434\u042e\u043d\u0430\n\u6c99\u4e18\n\u6c99\u4e18\n",
           RecentSearches(7) == Strings{"Pel\u00edcula", "\u0414\u044e\u043d\u0430", "\u6c99\u4e18"}));
    disk[file] = "THE MATRIX\nalien\ndune\n";
    CGUIKeyboardFactory::plan = {{"nothing", false}};
    p.Click(28200);
    recent("a search that was not made", disk[file] == "THE MATRIX\nalien\ndune\n");
    for (const char* text : {"1", "2", "3", "4", "5", "6"})
    {
      CGUIKeyboardFactory::plan = {{text}};
      p.Click(28200);
    }
    recent("eight at the most", disk[file] == "6\n5\n4\n3\n2\n1\nTHE MATRIX\nalien\n");
    // What a list would show in another way than it was typed is searched for, and not kept.
    for (const std::string& text : {std::string("[B]bold[/B]"), std::string("two\nlines"), std::string(121, 'x')})
    {
      CGUIKeyboardFactory::plan = {{text}};
      p.Click(28200);
      recent("not kept", p.Get("Text") == text && disk[file].starts_with("6\n5\n"));
    }
    p.Leave(WINDOW_HOME);
  }
  {
    Home h;
    Results p;
    start(h);
    disk[file] = "matrix\ndune\n";
    const int asked = trace.asked;
    h.Act("search");
    p.Open();
    recent("the page before there are words", CGUIKeyboardFactory::shown == 0 && trace.asked == asked &&
           p.Get("Start") == "1" && p.Get("Last.1") == "matrix" && p.Get("Last.2") == "dune" &&
           p.Get("Last.3").empty() && p.Get("Text").empty() && p.States().empty() && p.focused == 28200);
    recent("where it searches", p.Get("1.In.Label") == "Alpha / search?type=movie" &&
           p.Get("1.In.Icon") == "special://skin/icon.png" && p.Get("2.In.Label") == "Alpha / find" &&
           p.Get("3.In.Label").empty() && p.Get("1.Label").empty());
    p.Click(28263);
    recent("nothing behind an empty place", p.Get("Start") == "1" && trace.opened.size() == 1);
    CGUIKeyboardFactory::plan = {{"nothing", false}};
    p.Click(28200);
    recent("the keyboard closed: as it was", p.Get("Start") == "1" && p.Get("Last.2") == "dune" &&
           p.focused == 28200);
    p.focused = 28262;
    p.Click(28262);
    p.FrameMove();
    recent("searched for again, and first now", p.Get("Text") == "dune" && p.Get("Start").empty() &&
           p.Get("Last.1").empty() && p.Get("1.In.Label").empty() && p.States() == "loading loading" &&
           CGUIKeyboardFactory::shown == 1 && disk[file] == "dune\nmatrix\n" && p.focused == 28200);
    p.Leave(WINDOW_HOME);
    recent("nothing left of it", p.Get("Start").empty() && p.Get("Text").empty());
  }
  {
    // Forgotten: the file goes, and the focus does not stay on a button that went.
    Home h;
    Results p;
    start(h);
    disk[file] = "matrix\ndune\n";
    h.Act("search");
    p.Open();
    p.focused = 28260;
    p.Click(28260);
    recent("forgotten", !disk.contains(file) && p.Get("Start") == "1" && p.Get("Last.1").empty() &&
           p.Get("Last.2").empty() && p.Get("1.In.Label") == "Alpha / search?type=movie" && p.focused == 28200);
    p.Click(28261);
    recent("nothing to search for there", p.Get("Start") == "1");
    CGUIKeyboardFactory::plan = {{"dune"}};
    p.Click(28200);
    recent("and typed again", p.Get("Text") == "dune" && disk[file] == "dune\n");
    p.Leave(WINDOW_HOME);
  }
  {
    // The only add-on was never searched: its results open in it, also from here. Back, the page is there.
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup);
    disk[file] = "matrix\ndune\n";
    trace = {};
    h.Act("search");
    p.Open();
    trace.opened.clear();
    p.Click(28262);
    recent("in the add-on, the first time", Opened(lookup, true) && disk[file] == "dune\nmatrix\n");
    addons.pages[lookup] = {{Movie(first, "Dune")}, Page::TEXT};
    p.Leave(WINDOW_VIDEO_NAV);
    Videos();
    recent("the words that were chosen", addons.given == Strings{"dune"});
    windows.active = WINDOW_HADES_SEARCH;
    p.OnInitWindow();
    recent("back on the page", p.Get("Start") == "1" && p.Get("Last.1") == "dune" && p.Get("Last.2") == "matrix");
    trace.opened.clear();
    p.Click(28262);
    p.FrameMove();
    recent("here from then on", p.Get("Text") == "matrix" && p.States() == "loading" && trace.opened.empty());
    p.Leave(WINDOW_HOME);
  }
  {
    // Another profile has its own, and a file that something else wrote gives only plain words.
    Home h;
    Results p;
    start(h);
    disk[file] = "matrix\n";
    state.profile.id = 19;
    recent("of each profile", RecentSearches(19).empty() && RecentSearches(7).empty());
    state.profile.id = 7;
    disk[file] = "a\n\n[B]b[/B]\nA\n c\n" + std::string(300, 'x') + "\nd\r\ne\nf\ng\nh\ni\nj\nk\nl";
    recent("only plain words", RecentSearches(7) == Strings{"a", "e", "f", "g", "h", "i", "j", "k"});
    disk[file] = std::string(17 * 1024, 'x');
    recent("not a large file", RecentSearches(7).empty());
    disk[file] = "matrix\n";
    state.profile.video = true;
    recent("nor for a locked one", RecentSearches(7).empty());
    ForgetSearches(7);
    recent("that takes nothing away either", disk[file] == "matrix\n");
    state.profile.video = false;
    h.Act("search");
    p.Open();
    state.profile.video = true;
    p.FrameMove();
    recent("cleared when locked", p.Get("Start").empty() && p.Get("Last.1").empty() && p.Get("1.In.Label").empty());
  }
  {
    // A full disk: the search goes on, and the file that was there stays whole.
    Home h;
    Results p;
    start(h);
    disk[file] = "matrix\n";
    XFILE::CFile::full = true;
    h.Act("search");
    p.Open();
    CGUIKeyboardFactory::plan = {{"dune"}};
    p.Click(28200);
    recent("a full disk", p.Get("Text") == "dune" && disk[file] == "matrix\n" && trace.notices.empty() &&
           !disk.contains(file + ".new"));
    p.Leave(WINDOW_HOME);
  }
  {
    // A skin that has no page keeps the keyboard.
    Home h;
    Results p;
    start(h);
    state.gui.skin->page = false;
    disk[file] = "matrix\n";
    h.Act("search", {{""}}, {{"dune"}});
    recent("no page, no last searches", CGUIKeyboardFactory::shown == 1);
  }
}

void Menu()
{
  Home h;
  h.OnInitWindow();
  auto& pages = addons.pages;
  const auto item = Item(trending, "Trending");
  auto playable = Item(alpha + "play", "Play", false);
  playable.playable = true;
  auto up = item;
  up.parent = true;
  place("a folder", CanPlace(item, alpha, Place::HOME) && CanPlace(item, alpha, Place::SEARCH) &&
        !IsPlaced(item, Place::HOME));
  place("an entry only searches", !CanPlace(Item(entry, "New", false), menu, Place::HOME) &&
        CanPlace(Item(entry, "New", false), menu, Place::SEARCH) &&
        !CanPlace(Item(entry, "New", false), "", Place::SEARCH) &&
        !CanPlace(Item(entry, "New", false), "plugin://plugin.video.mix/", Place::SEARCH));
  for (const auto& other : {playable, up, Movie(alpha + "play", "Film"), Item("/media/x", "Folder"),
                            Item("plugin://plugin.audio/x", "Audio"), Item("plugin://gone/x", "Gone")})
    place("not for others", !CanPlace(other, alpha, Place::HOME) && !CanPlace(other, alpha, Place::SEARCH));
  shares.shares = {{alpha + "list", true}};
  place("not for a locked folder", !CanPlace(item, alpha, Place::HOME));
  shares.shares.clear();
  for (auto lock : std::array<std::function<void()>, 3>{
           [] { state.profile.video = true; }, [] { state.gui.skin->id = "skin.estuary"; },
           [] { windows.switching = true; }})
  {
    const auto before = state;
    lock();
    place("not while locked", !CanPlace(item, alpha, Place::HOME));
    state.profile = before.profile;
    state.gui.skin->id = "skin.hades";
    windows.switching = false;
  }

  dialog.plan = {{""}};
  TogglePlace(item, alpha, Place::HOME);
  place("changed their mind", !trace.writes && trace.notices.empty());
  dialog.plan = {{"66007"}};
  TogglePlace(item, alpha, Place::HOME);
  place("on Home", IsPlaced(item, Place::HOME) && !IsPlaced(item, Place::SEARCH) &&
        trace.notices.back() == "Alpha / Trending: 66021" && h.Prop("Count") == "1" &&
        trace.scripts == 1 && addons.given.empty());
  h.Act("next");
  h.row.Fetch({first, second});
  h.row.selected = 1;
  h.FrameMove();
  dialog.plan = {{"66008"}};
  TogglePlace(Item(alpha + "movies", "Movies"), alpha, Place::HOME);
  place("the row on screen stays", h.row.selected == 1 && h.Listing(trending) && h.Prop("Count") == "2");
  TogglePlace(item, alpha, Place::HOME);
  place("off Home", !IsPlaced(item, Place::HOME) && h.Prop("Count") == "1" && !h.row.provider &&
        h.Prop("Index").empty() && trace.notices.back() == "Trending: 66012");

  // A folder that asks what to search is told so, and does not become a row that says it later.
  pages[lookup].asks = Page::TEXT;
  auto writes = trace.writes;
  dialog.plan = {{"66007"}, {"66018"}};
  TogglePlace(Item(lookup, "Films"), alpha, Place::HOME);
  place("not a row", !IsPlaced(Item(lookup, "Films"), Place::HOME) && trace.writes == writes &&
        dialog.entries == Strings{"66018"} && addons.given == Strings{""});
  dialog.plan = {{"66008"}};
  TogglePlace(Item(lookup, "Films"), alpha, Place::HOME);
  place("but a shortcut", IsPlaced(Item(lookup, "Films"), Place::HOME) && addons.given.size() == 1);
  TogglePlace(Item(lookup, "Films"), alpha, Place::HOME);
  TogglePlace(Item(lookup, "Films"), alpha, Place::SEARCH);
  place("a folder that asks", IsPlaced(Item(lookup, "Films"), Place::SEARCH) &&
        h.Prop("Search") == "1" && trace.notices.back() == "Alpha / Films: 66022");
  pages[menu].items = {Item(entry, "New search", false)};
  dialog.plan = {{"New search"}};
  TogglePlace(Item(menu, "Search"), alpha, Place::SEARCH);
  place("or the entry in it that does", IsPlaced(Item(entry, "", false), Place::SEARCH) &&
        !IsPlaced(Item(menu, ""), Place::SEARCH) && trace.actions.empty());
  TogglePlace(Item(entry, "New search", false), menu, Place::SEARCH);
  TogglePlace(Item(lookup, "Films"), alpha, Place::SEARCH);
  place("no more searches", h.Prop("Search").empty() && Saved() == "v1:s" + Key(alpha + "movies"));
  g_passwordManager.allowEdit = false;
  writes = trace.writes;
  TogglePlace(item, alpha, Place::HOME);
  place("the lock of the settings", trace.writes == writes);
  g_passwordManager.allowEdit = true;
  for (int i = 0; i < 40; ++i)
  {
    dialog.plan = {{"66008"}};
    TogglePlace(Item(alpha + std::to_string(i), "N"), alpha, Place::HOME);
  }
  const std::string room = "66631, 24";
  place("full", ReadPins(7)->Count() == Pins::MAX_PINS && trace.notices.back() == "N: " + room);
  auto setting = Saved();
  auto asked = dialog.history.size();
  dialog.plan = {};
  TogglePlace(Item(alpha + "40", "N"), alpha, Place::HOME);
  TogglePlace(Item(entry, "New search", false), menu, Place::SEARCH);
  place("said before a question", dialog.history.size() == asked && Saved() == setting &&
        trace.notices.back() == "New search: " + room);
  TogglePlace(Item(lookup, "Films"), alpha, Place::SEARCH);
  place("or once the add-on told which", Saved() == setting && trace.notices.back() == "Films: " + room);
  h.Act("edit", {{"15019"}, {room}});
  place("and by the editor", Saved() == setting && h.Prop("Count") == "24" &&
        dialog.history[dialog.history.size() - 2].back() == "15019");
  h.Act("add", {{room}});
  place("and from Home", Saved() == setting);
  // A folder that has a place changes it there.
  const auto last = alpha + "22";
  pages[last].asks = Page::TEXT;
  TogglePlace(Item(last, "N"), alpha, Place::SEARCH);
  place("a place already taken", IsPlaced(Item(last, "N"), Place::SEARCH) &&
        ReadPins(7)->Count() == Pins::MAX_PINS && trace.notices.back() == "Alpha / N: 66022");
  dialog.plan = {{"66008"}};
  TogglePlace(Item(last, "N"), alpha, Place::HOME);
  place("and back", Saved() == setting && trace.notices.back() == "Alpha / N: 66021");
}
} // namespace

int main()
{
  NoteFile();
  Words();
  Folders();
  RowStates();
  Answers();
  SearchPage();
  LastSearches();
  Menu();
  Configure();
  Profiles();
  Availability();
  Search();
  RestoreFocus();
  SourceTransitions();
  ReturnToSource();
  int failed = 0;
  std::printf("Home source failures:");
  for (const auto& [name, checks] : std::initializer_list<std::pair<const char*, const Checks&>>{
           {"editor", editor}, {"profiles", profiles}, {"availability", availability},
           {"search", searches}, {"focus", focus}, {"return", returns}, {"notes", notes},
           {"words", words}, {"folders", browse}, {"rows", rows}, {"page", page}, {"recent", recent}, {"menu", place}})
  {
    std::printf(" %s %d/%d", name, checks.failed, checks.total);
    failed += checks.failed;
  }
  std::printf("\n");
  return failed != 0;
}
