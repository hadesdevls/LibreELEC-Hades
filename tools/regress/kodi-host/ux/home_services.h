// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The services of Kodi around the add-on folders of Home, for home_sources.cpp and home_rows.cpp:
// everything in memory, without a skin, an add-on or an interpreter. The code under test is included
// here, as home_sources.py leaves it, and each program checks its part.
#pragma once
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
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "Variant.h"

// What no check should do, or what the code under test should not.
#define STOP() (std::fprintf(stderr, "Home: stopped at line %d of %s\n", __LINE__, __FILE__), std::abort())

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
  GUI_MSG_WINDOW_INIT, GUI_MSG_WINDOW_DEINIT, GUI_MSG_FOCUSED, GUI_MSG_ITEM_SELECT, CONTAINER_ISUPDATING,
  INFOFLAG_LISTITEM_ABSOLUTE, WINDOW_PREVIOUS, WINDOW_NEXT, WINDOW_FULLSCREEN_VIDEO,
  WINDOW_HADES_SEARCH, GUI_MSG_CLICKED, WINDOW_HADES_ROWS, GUI_MSG_LABEL_BIND, GUI_MSG_ITEM_SELECTED,
  ACTION_SELECT_ITEM, ACTION_MOUSE_LEFT_CLICK, ACTION_MOVE_UP, ACTION_MOVE_DOWN, ACTION_CONTEXT_MENU,
  WINDOW_HADES_PAGE, WINDOW_VISUALISATION, WINDOW_SETTINGS_SYSTEM, WINDOW_SETTINGS_SERVICE, WINDOW_SETTINGS_MYPVR,
  WINDOW_SETTINGS_PLAYER, WINDOW_SETTINGS_MEDIA, WINDOW_SETTINGS_INTERFACE, WINDOW_SETTINGS_MYGAMES, WINDOW_ADDON_BROWSER,
  TMSG_GUI_ACTION, GUI_MSG_WINDOW_RESIZE, ANIM_TYPE_WINDOW_OPEN, LIBRARY_HAS_MOVIES, LIBRARY_HAS_TVSHOWS,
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
      std::fprintf(stderr, "Home: %s\n", label);
    }
  }
};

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
  void SetOption(const std::string& name, const std::string& value) { path += "?" + name + "=" + value; }
  // enough for the name of a genre
  static std::string Encode(const std::string& text) { return Replaced(text, " ", "%20"); }
  static std::string Decode(const std::string& text) { return Replaced(text, "%20", " "); }
  static std::string Replaced(std::string text, const std::string& from, const std::string& to)
  {
    for (size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size())
      text.replace(at, from.size(), to);
    return text;
  }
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
      STOP();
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
  bool wToUTF8(const std::wstring& wide, std::string& text)
  {
    text.clear();
    for (const auto c : wide)
    {
      const auto code = static_cast<uint32_t>(c);
      if (code < 0x80)
        text += static_cast<char>(code);
      else if (code < 0x800)
        text += {static_cast<char>(0xC0 | code >> 6), static_cast<char>(0x80 | (code & 63))};
      else
        text += {static_cast<char>(0xE0 | code >> 12), static_cast<char>(0x80 | (code >> 6 & 63)), static_cast<char>(0x80 | (code & 63))};
    }
    return true;
  }
} g_charsetConverter;
namespace StringUtils
{
std::string Format(const std::string& text, const std::string& value) { return text + ", " + value; }
void ToLower(std::string& s)
{
  for (char& c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}
bool EqualsNoCase(const std::string& a, const std::string& b)
{
  return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}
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
template<class Parts> std::string Join(const Parts& parts, const std::string& between)
{
  std::string text;
  for (const auto& part : parts)
    text += (text.empty() ? "" : between) + part;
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
      STOP();
  }
  void Unsubscribe(const void* owner)
  {
    if (handlers.erase(owner) != 1)
      STOP();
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
struct Enabled : AddonEvent { using AddonEvent::AddonEvent; };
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
enum class OnlyEnabled { CHOICE_YES };
using VECADDONS = std::vector<std::shared_ptr<Addon>>;
struct Manager
{
  VECADDONS installed;
  EventsFor<AddonEvent> events;
  auto& Events() { return events; }
  Strings off; //!< installed, and disabled
  bool GetAddon(const std::string& id, std::shared_ptr<Addon>& addon, AddonType, OnlyEnabled)
  {
    const auto it = std::ranges::find_if(installed, [&id](const auto& one) { return one->ID() == id; });
    if (it == installed.end() || std::ranges::count(off, id))
      return false;
    addon = *it;
    return true;
  }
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
  bool page{}, rows{true};
  bool HasSkinFile(const std::string& name) const
  {
    return (page && name == "HadesSearch.xml") || (rows && name == "HadesRows.xml");
  }
  // The page of Home of before 3.1, but in the checks of the new one (home_page.cpp).
  std::map<std::string, bool> flags{{"hades_classic_home", true}};
  int TranslateBool(const std::string& name) { return TranslateString(name); }
  bool GetBool(int id) { return flags[names.at(id)]; }
  void SetBool(int id, bool value) { flags[names.at(id)] = value; }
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
struct CBookmark
{
  double timeInSeconds{}, totalTimeInSeconds{};
  bool IsPartWay() const { return timeInSeconds > 0 && totalTimeInSeconds > 0; }
};
inline const std::string MediaTypeEpisode = "episode";
struct CVideoInfoTag
{
  struct Rating { float rating{}; };
  using Resume = CBookmark;
  std::string m_type, m_strTitle, m_strShowTitle, m_strPlot;
  Strings m_genre;
  int m_iSeason{-1}, m_iEpisode{-1}, year{}, seconds{}, plays{-1};
  Rating rating;
  Resume resume;
  bool HasYear() const { return year > 0; }
  int GetYear() const { return year; }
  void SetYear(int value) { year = value; }
  int GetDuration() const { return seconds; }
  void SetDuration(int value) { seconds = value; }
  void SetTitle(std::string text) { m_strTitle = std::move(text); }
  void SetShowTitle(std::string text) { m_strShowTitle = std::move(text); }
  void SetPlot(std::string text) { m_strPlot = std::move(text); }
  void SetGenre(Strings genres) { m_genre = std::move(genres); }
  Rating GetRating() const { return rating; }
  void SetRating(float value) { rating.rating = value; }
  bool IsPlayCountSet() const { return plays >= 0; }
  int GetPlayCount() const { return plays; }
  void SetPlayCount(int count) { plays = count; }
  Resume GetResumePoint() const { return resume; }
  void SetResumePoint(double at, double of, const std::string&) { resume = {at, of}; }
  void SetResumePoint(const Resume& mark) { resume = mark; }
};
struct CGUIListItem
{
  virtual ~CGUIListItem() = default;
  virtual void SetLabel(const std::string&) { STOP(); }
  virtual CVariant GetProperty(const std::string&) const { return {}; }
};
struct CFileItem : CGUIListItem
{
  std::string path, label, label2;
  bool folder{true}, parent{}, top{}, bottom{};
  std::optional<CVideoInfoTag> tag;
  std::map<std::string, std::string> art;
  std::map<std::string, CVariant> properties; //!< by a name in lower case, as Kodi has them
  static std::string Lower(std::string name)
  {
    StringUtils::ToLower(name);
    return name;
  }
  bool IsFolder() const { return folder; }
  void SetFolder(bool is) { folder = is; }
  bool IsPlugin() const { return path.starts_with("plugin://"); }
  bool IsParentFolder() const { return parent; }
  bool SortsOnTop() const { return top; }
  bool SortsOnBottom() const { return bottom; }
  bool HasVideoInfoTag() const { return tag.has_value(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return &*tag; }
  CVideoInfoTag* GetVideoInfoTag()
  {
    if (!tag)
      tag.emplace();
    return &*tag;
  }
  CVariant GetProperty(const std::string& name) const override
  {
    const auto it = properties.find(Lower(name));
    return it == properties.end() ? CVariant{} : it->second;
  }
  void SetProperty(const std::string& name, const CVariant& value) { properties[Lower(name)] = value; }
  bool HasProperty(const std::string& name) const { return properties.contains(Lower(name)); }
  void ClearProperty(const std::string& name) { properties.erase(Lower(name)); }
  std::string Get(const std::string& name) const { return GetProperty(name).asString(); }
  bool live{};
  bool IsLiveTV() const { return live; }
  const std::map<std::string, std::string>& GetArt() const { return art; }
  bool HasArt(const std::string& type) const { return art.contains(type); }
  std::string GetArt(const std::string& type) const { return HasArt(type) ? art.at(type) : ""; }
  void SetArt(const std::string& type, const std::string& image) { art[type] = image; }
  explicit CFileItem(std::string l) : label(std::move(l)) {}
  CFileItem(std::string p, std::string l) : path(std::move(p)), label(std::move(l)) {}
  const std::string& GetPath() const { return path; }
  void SetPath(std::string p) { path = std::move(p); }
  std::string GetLabel() const { return label; }
  void SetLabel(const std::string& text) override { label = text; }
  void SetLabel2(std::string text) { label2 = std::move(text); }
};
enum class SortBy { LABEL };
enum class SortOrder { ASCENDING };
struct CFileItemList : std::vector<std::shared_ptr<CFileItem>>
{
  using vector::vector;
  std::string path, content;
  std::map<std::string, CVariant> properties; //!< of the list itself
  void SetProperty(const std::string& name, const CVariant& value) { properties[name] = value; }
  int Size() const { return static_cast<int>(size()); }
  bool IsEmpty() const { return empty(); }
  void Add(std::shared_ptr<CFileItem> item) { push_back(std::move(item)); }
  void Append(const CFileItemList& others) { insert(end(), others.begin(), others.end()); }
  void ClearItems() { clear(); }
  void Sort(SortBy, SortOrder) { std::ranges::sort(*this, {}, [](const auto& item) { return item->label; }); }
  void SetPath(std::string p) { path = std::move(p); }
  const std::string& GetPath() const { return path; }
  const std::string& GetContent() const { return content; }
};

namespace KODI::VIDEO
{
inline bool IsFilmOfVersions(const CFileItem& item) { return item.Get("Versions") == "yes"; }
} // namespace KODI::VIDEO
#include "HomeNotes.h"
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

// The one setting of Kodi that Home reads, with the values that it is offered with.
struct CSetting
{
  virtual ~CSetting() = default;
};
struct CSettingInt : CSetting
{
  struct Option
  {
    int label, value;
  };
  int now{183};
  int GetValue() const { return now; }
  std::vector<Option> options{{66497, 31}, {66498, 92}, {66499, 183}, {66500, 366}, {20422, 0}};
  const std::vector<Option>& GetTranslatableOptions() const { return options; }
};
struct CSettings
{
  static constexpr const char* SETTING_VIDEOLIBRARY_HADESCONTINUE = "videolibrary.hadescontinue";
  std::shared_ptr<CSettingInt> days{std::make_shared<CSettingInt>()};
  int saved{};
  std::shared_ptr<CSetting> GetSetting(const std::string& id)
  {
    if (id != SETTING_VIDEOLIBRARY_HADESCONTINUE)
      STOP();
    return days;
  }
  int GetInt(const std::string& id) { return std::static_pointer_cast<CSettingInt>(GetSetting(id))->now; }
  bool SetInt(const std::string& id, int value)
  {
    std::static_pointer_cast<CSettingInt>(GetSetting(id))->now = value;
    return true;
  }
  void Save() { saved = days->now; }
};

struct Profile
{
  CSettings settings;
  CSettings* GetSettings() { return &settings; }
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
      STOP();
    return master;
  }
  bool CheckMenuLock(int id) const { return id == WINDOW_SETTINGS_MENU && allowEdit; }
} g_passwordManager;
struct CMediaSource
{
  std::string strPath;
  bool locked;
  std::string strName{};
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
    const auto it = std::ranges::find(shares, path, &CMediaSource::strPath);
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
  int focused{};
  void SetFocusedRow(int i) { focused = i; }
  void Open()
  {
    active = true;
    history.push_back(entries);
    if (plan.empty())
      STOP();
    auto [label, callback] = std::move(plan.front());
    plan.pop_front();
    const auto found = std::ranges::find(entries, label);
    if (label.empty())
      selected = -1;
    else if (found == entries.end())
    {
      std::fprintf(stderr, "Missing dialog option: %s\n", label.c_str());
      STOP();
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
  int side{}, dirty{}, geometryReads{};
  int shape{}; //!< chosen in the settings; side is what it leaves now
  void MarkDirty() { ++dirty; }
  bool HasModalDialog(bool) const { return modal; }
  auto& GetInfoProviders() { return *this; }
  auto& GetGUIControlsInfoProvider() { return *this; }
  auto& GetLibraryInfoProvider() { return *this; }
  std::set<int> library; //!< what the video library has
  bool GetLibraryBool(int what) const { return library.contains(what); }
  bool GetBool(bool& value, const CGUIListItem*, int context,
               const KODI::GUILIB::GUIINFO::CGUIInfo& info) const
  {
    if ((info.code != WINDOW_PREVIOUS && info.code != WINDOW_NEXT) || context != WINDOW_HOME)
      STOP();
    value = (info.code == WINDOW_PREVIOUS ? previous : next) == info.window;
    return true;
  }
  int active{WINDOW_HOME};
  bool switching{};
  CGUIDialogSelect dialog;
  void *home{}, *search{}, *editor{};
  template<class T> T* GetWindow(int id)
  {
    if constexpr (std::is_same_v<T, CGUIDialogSelect>)
      return id == WINDOW_DIALOG_SELECT ? &dialog : nullptr;
    else
      return static_cast<T*>(id == WINDOW_HOME           ? home
                             : id == WINDOW_HADES_SEARCH ? search
                             : id == WINDOW_HADES_ROWS   ? editor
                                                         : nullptr);
  }
  int GetActiveWindow() const { return active; }
  bool IsSwitchingProfile() const { return switching; }
  void SwitchToFullScreen() { STOP(); }
  // This is deliberately the only activation API. No command strings are interpreted.
  void ActivateWindow(int window, const Strings& params = {})
  {
    trace.opened.emplace_back(window, params);
  }
  std::vector<int> posted; //!< the controls whose press waits for its turn
  template<class Message> void SendThreadMessage(const Message& message, int) { posted.push_back(message.sender); }
  template<class Message> void SendThreadMessage(const Message& message) { told.push_back(message.GetParam1()); }
  std::vector<int> told; // to all the windows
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
  inline static bool playing{};
  bool IsPlayingVideo() const { return playing; }
  bool IsPlaying() const { return playing; }
  bool IsRemotePlaying() const { return false; }
  bool HasAudio() const { return false; }
};
// Jobs wait until the check runs them, as they do on another thread.
struct CJob
{
  enum { PRIORITY_NORMAL };
};
struct Jobs
{
  std::vector<std::function<void()>> waiting;
  void Submit(std::function<void()> work, int = 0) { waiting.push_back(std::move(work)); }
  void Run()
  {
    for (const auto& work : std::exchange(waiting, {}))
      work();
  }
} jobs;
struct CTextureDetails
{
  unsigned int width{}, height{};
};
struct Textures
{
  std::map<std::string, CTextureDetails> known;
  Strings cached;
  bool CacheImage(const std::string& image, CTextureDetails& details)
  {
    cached.push_back(image);
    if (known.contains(image))
      details = known[image];
    return known.contains(image);
  }
} textures;
struct CAction
{
  int id;
  int GetID() const { return id; }
  unsigned int GetHoldTime() const { return 0; }
};
struct Broker
{
  Strings posted;
  void PostMsg(int message, int window, int, void* action)
  {
    if (message != TMSG_GUI_ACTION || window != WINDOW_HADES_ROWS)
      STOP();
    const std::unique_ptr<CAction> owned(static_cast<CAction*>(action));
    posted.push_back(std::to_string(owned->GetID()));
  }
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
  static auto* GetJobManager() { return &jobs; }
  static auto* GetTextureCache() { return &textures; }
  static auto* GetSettingsComponent() { return &state.profile; }
  static auto& GetAddonMgr() { return state.extensions; }
  static auto& GetFavouritesService() { return state.favourites; }
};

// What the add-ons do. No Python here: a folder says whether it asks for text, and what follows.
struct Page
{
  enum Asks { NOTHING, TEXT, PASSWORD, DIALOG };
  std::vector<CFileItem> items{};
  Asks asks{NOTHING};
  bool ok{true};
  std::string then{}; //!< opens this folder with the text at its end, instead of listing
  std::function<void()> during{};
  Asks again{NOTHING}; //!< after the first request
  Asks late{NOTHING}; //!< once the folder is done, which a script can outlive
  std::string content{};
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
      if (what == Page::DIALOG)
        return !CScriptText::IsQuiet(id, script, true);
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
      STOP();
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
    if (const auto at = path.find(":special://profile/"); at != std::string::npos && at > 0)
      return path; // CSpecialProtocol::TranslatePath() was given it in its own profile.
    if (!path.starts_with("special://profile/"))
      STOP();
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
enum { DIR_FLAG_BYPASS_CACHE, DIR_FLAG_DEFAULTS };
struct CDirectory
{
  inline static std::set<std::string> made;
  inline static CFileItemList playlists; //!< of videos, of the profile
  static bool Exists(const std::string& path) { return made.contains(path); }
  static bool Create(const std::string& path) { return made.insert(path).second; }
  static bool GetDirectory(const std::string& path, CFileItemList& items, const char*, int)
  {
    if (path == "special://videoplaylists/")
    {
      items = playlists;
      return true;
    }
    for (const auto& [name, text] : CFile::disk)
      if (name.starts_with(path))
        items.push_back(std::make_shared<CFileItem>(name, ""));
    return true;
  }
};
}
struct CSpecialProtocol
{
  static std::string TranslatePath(const std::string& path)
  {
    return std::to_string(state.profile.id) + ":" + path;
  }
};
struct URIUtils
{
  static std::string GetFileName(const std::string& path) { return path.substr(path.rfind('/') + 1); }
  static bool IsLibraryContent(const std::string& path)
  {
    return path.starts_with("library://") || path.starts_with("videodb://");
  }
};
// What a text of these holds is what was written, by its number. JSON itself is not checked here.
struct Written
{
  inline static std::vector<CVariant> all;
  inline static size_t each{}; // how long the text of each video is
  static std::string Add(const CVariant& value)
  {
    const auto it = std::ranges::find(all, value);
    const auto at = it - all.begin();
    if (it == all.end())
      all.push_back(value);
    return "json " + std::to_string(at) + std::string(each ? each * value["videos"].size() : 0, ' ');
  }
};
struct CJSONVariantWriter
{
  static bool Write(const CVariant& value, std::string& text, bool)
  {
    text = Written::Add(value);
    return true;
  }
};
struct CJSONVariantParser
{
  static bool Parse(std::string text, CVariant& value)
  {
    if (text.starts_with('{'))
      text.erase(0, 1);
    if (!text.starts_with("json ") || std::stoul(text.substr(5)) >= Written::all.size())
      return false;
    value = Written::all[std::stoul(text.substr(5))];
    return true;
  }
};
// What was seen, by address: how many times, or how far with a minus sign.
enum class VideoDbContentType { MOVIES };
struct CVideoDatabase
{
  inline static Strings genres;
  bool GetGenresNav(const std::string& path, CFileItemList& items, VideoDbContentType)
  {
    if (path != "videodb://movies/genres/")
      STOP();
    for (const auto& genre : genres)
      items.push_back(std::make_shared<CFileItem>(genre));
    return true;
  }
  inline static std::map<std::string, int> seen;
  bool Open() { return true; }
  // What it says of one address, and what happens meanwhile: it can be on another machine.
  inline static std::map<std::string, CBookmark> marks;
  inline static std::function<void()> meanwhile;
  inline static CFileItemList going; //!< of the library
  bool GetResumeBookMark(const std::string& url, CBookmark& mark)
  {
    if (meanwhile)
      std::exchange(meanwhile, nullptr)();
    if (marks.contains(url))
      mark = marks[url];
    return marks.contains(url);
  }
  int GetPlayCount(const std::string& url) { return seen.contains(url) ? seen[url] : -1; }
  bool GetContinueWatching(CFileItemList& items, size_t, int)
  {
    for (const auto& item : going)
      items.push_back(std::make_shared<CFileItem>(*item));
    return true;
  }
  void GetPlayCounts(const std::string&, CFileItemList& items)
  {
    for (const auto& item : items)
      if (const auto it = seen.find(item->path); it != seen.end())
      {
        if (it->second < 0)
          item->GetVideoInfoTag()->SetResumePoint(-it->second, 100, "");
        else
          item->GetVideoInfoTag()->SetPlayCount(it->second);
      }
  }
};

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
      STOP();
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

struct CGUIMessage
{
  int message, sender, target, first{}, second{};
  void* pointer{};
  int GetMessage() const { return message; }
  int GetControlId() const { return target; }
  int GetSenderId() const { return sender; }
  int GetParam1() const { return first; }
  int GetParam2() const { return second; }
};
using Known = std::vector<std::shared_ptr<const CFileItem>>;
struct TiXmlText
{
  std::string text;
};
struct TiXmlElement
{
  std::string name, text;
  std::map<std::string, std::string> attributes;
  explicit TiXmlElement(std::string n = {}) : name(std::move(n)) {}
  void SetAttribute(const std::string& key, const std::string& value) { attributes[key] = value; }
  void SetAttribute(const std::string& key, int value) { attributes[key] = std::to_string(value); }
  void InsertEndChild(const TiXmlText& child) { text = child.text; }
};
namespace IMAGE_FILES
{
struct CTitleLogoImageFileLoader
{
  inline static std::vector<std::string> asked;
  static std::string Of(const CFileItem& item) { asked.push_back(item.label); return {}; }
};
} // namespace IMAGE_FILES
struct CDirectoryProvider
{
  // The lists of the library, as a skin has them: by their address, once the database answers.
  inline static std::map<std::string, CFileItemList> library;
  inline static bool answers{true};
  inline static std::string late; // but for this one
  std::map<std::string, std::string> attributes;
  CDirectoryProvider(const TiXmlElement* content, int parent) : attributes(content->attributes), url(content->text)
  {
    if ((parent != WINDOW_HOME && parent != WINDOW_HADES_SEARCH) || content->name != "content")
      STOP();
  }
  std::string url;
  std::shared_ptr<CPluginRequest> request;
  Known shown;
  // The folders that are being listed, until the check answers for the add-on. Without a check that
  // does, they are answered at once from the pages of the add-on.
  struct Pending
  {
    std::string url;
    std::shared_ptr<CPluginRequest> request;
  };
  inline static std::vector<Pending> asking;
  inline static bool held{};
  void Update(bool)
  {
    if (held)
      asking.push_back({url, request});
    else
      Reply(url, request);
  }
  // As the job of the real one does it: the choice, the items, and the state at the end.
  static void Reply(const std::string& url, const std::shared_ptr<CPluginRequest>& request)
  {
    CFileItemList items;
    items.path = url;
    items.content = addons.pages[url].content;
    // A folder of Kodi itself runs nothing (HomeFolder.cpp).
    bool listed = addons.pages[url].ok;
    if (!KODI::HOME::IsOwnFolder(url))
      listed = addons.Run(url, request->text, &items);
    else if (listed)
      for (const auto& item : addons.pages[url].items)
        items.push_back(std::make_shared<CFileItem>(item));
    if (!listed || !request->Wanted())
    {
      request->state = CPluginRequest::State::FAILED;
      return;
    }
    request->choose(*request, items);
    for (const auto& item : items)
      request->items.push_back(std::make_shared<CFileItem>(*item));
    if (!request->more.empty())
    {
      auto more = std::make_shared<CFileItem>(url, request->more);
      more->SetProperty("node.type", "target_folder");
      request->items.push_back(std::move(more));
    }
    request->state = request->items.empty() ? CPluginRequest::State::EMPTY : CPluginRequest::State::READY;
  }
  CDirectoryProvider(std::string path, int parent, std::shared_ptr<CPluginRequest> r,
                     const Known& items)
    : url(std::move(path)), request(std::move(r)), shown(items)
  {
    if (parent != WINDOW_HOME && parent != WINDOW_HADES_SEARCH)
      STOP();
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
using CGUIStaticItemPtr = std::shared_ptr<CFileItem>;
struct CStaticListProvider
{
  std::vector<CGUIStaticItemPtr> m_items;
  bool Reorder(std::span<const std::string_view> ids);
};
#include "static_order.inc"

struct CGUIBaseContainer : CGUIControl
{
  std::unique_ptr<CDirectoryProvider> provider;
  bool canFocus{}, updating{};
  int selected{};
  CFileItemList items;
  CStaticListProvider categories;
  int orderUpdates{};
  std::set<std::string> hidden;
  // As it is done each time that a list is drawn
  void UpdateListProvider()
  {
    if (!provider || provider->attributes.empty())
      return;
    updating = !CDirectoryProvider::answers || provider->url == CDirectoryProvider::late;
    if (updating)
      return;
    const auto chosen = Chosen();
    items = CDirectoryProvider::library[provider->url];
    selected = std::max(0, std::min(selected, items.Size() - 1));
    Find(chosen);
    canFocus = !items.empty();
  }
  void UpdateListProvider(bool force)
  {
    if (!force || categories.m_items.empty())
      return;
    items.clear();
    for (const auto& item : categories.m_items)
      if (!hidden.contains(item->Get("id")))
        items.push_back(item);
  }
  void SetStaticItemOrder(std::span<const std::string_view> ids)
  {
    ++orderUpdates;
    if (categories.Reorder(ids))
      UpdateListProvider(true);
  }
  // As a container does: the card that was chosen is so in its new place.
  std::string Chosen() const { return selected >= 0 && selected < static_cast<int>(items.size()) ? items[selected]->GetPath() : ""; }
  void Find(const std::string& chosen)
  {
    for (int i = 0; i < static_cast<int>(items.size()); ++i)
      if (!chosen.empty() && items[i]->GetPath() == chosen)
      {
        selected = i;
        return;
      }
  }
  void SetListProvider(std::unique_ptr<CDirectoryProvider> next)
  {
    provider = std::move(next);
    updating = provider && provider->request;
    canFocus = false;
    if (provider && !provider->shown.empty())
    {
      const auto chosen = Chosen();
      items.clear();
      for (const auto& item : provider->shown)
        items.push_back(std::make_shared<CFileItem>(*item));
      Find(chosen);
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
      STOP();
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
constexpr int ID_LINES = 28300; //!< the list of the page of the rows
// No rendering here. Simulate the current screen and the resolved Home setting.
inline int ShapeOfScreen() { return state.gui.windows.shape; }
inline int SideOfScreen(std::string* label = nullptr)
{
  ++state.gui.windows.geometryReads;
  const int side = state.gui.windows.side;
  if (side && label)
    *label = side == 310 ? "2.35:1" : "2.40:1";
  return side;
}

struct CGUIWindow
{
  bool m_windowLoaded{};
  int m_exclusiveMouseControl{};
  virtual std::unique_ptr<TiXmlElement> Prepare(const std::unique_ptr<TiXmlElement>&)
  {
    return {};
  }
  bool animating{};
  bool IsAnimating(int) const { return animating; }
  void FreeResources(bool force)
  {
    if (!force)
      STOP();
    OnWindowUnload();
    m_windowLoaded = false;
  }
  virtual bool NeedLoad() const { return !m_windowLoaded; }
  int loads{}; //!< how many times the file was read
  // The file of the window, read again when a condition of its includes changed.
  virtual void AllocResources(bool forceLoad = false)
  {
    if (forceLoad || (m_windowLoaded && NeedLoad()))
      FreeResources(true);
    if (m_windowLoaded)
      return;
    ++loads;
    Prepare({});
    m_windowLoaded = true;
  }
  CGUIWindow() { row.id = 28113; unseen.shown = false; }
  virtual int ScopeSide() const { return 0; }
  CGUIWindow(int window, const char*) : CGUIWindow() { id = window; }
  enum { KEEP_IN_MEMORY } m_loadType{};
  int id{WINDOW_HOME};
  std::map<int, CGUIListContainer> lists;
  CGUIListContainer row;
  CGUIListContainer unseen;
  std::set<int> hidden; //!< what can have the focus without being seen, as a skin can say
  CGUIBaseContainer* source{&row};
  CGUIListContainer menu;
  std::set<int> places; //!< the lists that the skin file has for the rows of the sections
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
    if (places.contains(focused))
    {
      lists[focused].id = focused;
      return &lists[focused];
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
  int m_lastControlID{}, savedIndex{}, inits{};
  struct State { int m_id, m_data; };
  std::vector<State> m_controlStates;
  virtual void RestoreControlStates()
  {
    for (const auto& control : m_controlStates)
      menu.OnMessage(CGUIMessage{GUI_MSG_ITEM_SELECT, id, control.m_id, control.m_data});
    row.OnMessage(CGUIMessage{GUI_MSG_ITEM_SELECT, id, 28113, savedIndex});
    focused = m_lastControlID ? m_lastControlID : 9000;
  }
  virtual void OnInitWindow()
  {
    menu.UpdateListProvider(true);
    RestoreControlStates();
  }
  virtual void OnDeinitWindow(int)
  {
    m_controlStates = {{9000, menu.GetSelectedItem()}};
    m_lastControlID = focused;
    savedIndex = row.GetSelectedItem();
    focused = 0;
  }
  virtual void OnWindowUnload() {}
  void Unload() { OnWindowUnload(); }
  virtual void FrameMove() {}
  virtual bool OnAction(const CAction&) { return false; }
  int before{WINDOW_HOME}; //!< the window that it goes back to
  virtual bool OnBack(int)
  {
    OnDeinitWindow(before);
    state.gui.windows.active = before;
    return true;
  }
  virtual bool OnMessage(CGUIMessage& msg)
  {
    if (msg.message == GUI_MSG_ITEM_SELECTED)
    {
      msg.first = lists[msg.target].selected;
      return true;
    }
    if (msg.message == GUI_MSG_LABEL_BIND)
    {
      lists[msg.target].items = *static_cast<CFileItemList*>(msg.pointer);
      lists[msg.target].selected = msg.first;
      return true;
    }
    if (msg.message == GUI_MSG_WINDOW_INIT)
    {
      ++inits;
      AllocResources();
      OnInitWindow();
      return true;
    }
    if (msg.message == GUI_MSG_WINDOW_DEINIT)
    {
      OnDeinitWindow(msg.first);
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
  CGUIControl* GetFirstFocusableControl(int id)
  {
    if (hidden.contains(id))
      return &unseen;
    return visible.contains(id) || (places.contains(id) && lists[id].canFocus) ? &row : nullptr;
  }
  CGUIControl* GetControl(int id)
  {
    if (id == 9000)
      return &menu;
    if ((id > 28200 && id <= 28218) || (id > 28318 && id <= 28322) || places.contains(id))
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
    return item == properties.end() ? CVariant{} : CVariant{item->second};
  }
  std::string Prop(const std::string& key) { return properties["Hades.Home." + key]; }
};
namespace ANNOUNCEMENT
{
enum AnnouncementFlag { AudioLibrary, VideoLibrary, Other };
struct IAnnouncer
{
  virtual ~IAnnouncer() = default;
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
#include "HomeContinue.h"
#ifndef HADES_CONTINUE
// What goes on, which has checks of its own (home_first.py, home_continue.py). Here only that it is asked, and with what.
namespace KODI::HOME
{
struct GoesOn
{
  std::vector<Finished> finished;
  std::vector<std::string> found;
  int forgotten{}, renewed{}, heard{};
  bool known{};
} going;
bool HasFinished() { return !going.finished.empty(); }
std::optional<Finished> NextFinished()
{
  auto first = going.finished.front();
  going.finished.erase(going.finished.begin());
  return first;
}
void FoundNext(const Finished& finished, const std::shared_ptr<const CFileItem>& next)
{
  going.found.push_back(finished.url + " > " + (next ? next->path : "nothing"));
}
void NotFoundNow(const Finished& finished) { going.found.push_back(finished.url + " > not now"); }
void ForgetContinue() { ++going.forgotten; going.known = false; }
void RenewContinue() { ++going.renewed; }
bool KnowsAddons() { return going.known; }
std::shared_ptr<void> ListenForNext() { ++going.heard; return {}; }
} // namespace KODI::HOME
#endif
#include "FoldText.h"
#include "FoldText.cpp"
#include "HomeFind.h"
// What there is here for some words, which has checks of its own (home_find.py). Here the answer is given.
namespace KODI::HOME
{
struct Here
{
  bool library{}, known{true}, phone{true};
  std::vector<std::string> has; //!< the groups with something
  Strings asked, writing;
  int phones{};
} here;
bool HasLibrary() { return here.library; }
std::string FindUrl(std::string_view group, const std::string& words)
{
  return "videodb://search/?for=" + std::string(group) + "&words=" + words;
}
Inquiry::Inquiry(const std::string& words)
  : m_answer(std::make_shared<Arrivals<FindGroup>>()), m_start(TestClock::now())
{
  here.asked.push_back(words);
}
// Each group is found when the check says, in the order of the page
bool Inquiry::Ended() const
{
  for (const auto& group : FIND_GROUPS)
    if (const auto it = std::ranges::find(here.has, group.name); it != here.has.end())
    {
      m_answer->Add(group);
      here.has.erase(it);
    }
  if (here.known)
    m_answer->End();
  return m_answer->Ended();
}
std::optional<std::vector<FindGroup>> Inquiry::Take()
{
  return m_answer->Take(TestClock::now() - m_start < LIMIT);
}
Writing::Writing(const std::string& words) { here.writing.push_back("+" + words); }
Writing::~Writing() { here.writing.push_back("-"); }
bool OpenPhone()
{
  ++here.phones;
  return here.phone;
}
} // namespace KODI::HOME
// A question of yes or no, which is answered by the check
namespace KODI::MESSAGING::HELPERS
{
enum class DialogResponse { CHOICE_CANCELLED, CHOICE_YES, CHOICE_NO };
inline DialogResponse answer{DialogResponse::CHOICE_NO};
inline Strings asked;
inline DialogResponse ShowYesNoDialogText(const CVariant& heading, const CVariant& text)
{
  asked.push_back(heading.asString() + " " + text.asString());
  return answer;
}
} // namespace KODI::MESSAGING::HELPERS
#include "HomeShelves.cpp"
#include "HomeSources.cpp"
#include "HomeEditor.cpp"
#include "GUIWindowHadesSearch.cpp"
#include "GUIWindowHadesRows.cpp"
#include "callbacks.inc"

// The order of the rows that the file of the skin was loaded with
inline KODI::HOME::Order taken;

std::unique_ptr<TiXmlElement> CGUIWindowHome::Prepare(const std::unique_ptr<TiXmlElement>&)
{
  taken = m_shelves.TakeOrder();
  m_scopeAvailable = true;
  m_scopeRequested = ScopeEnabled();
  m_scopeSide = m_scopeRequested ? SideOfScreen() : 0;
  m_shapeSeen = ShapeOfScreen();
  return {};
}

CGUIWindowHome::CGUIWindowHome() : m_updateRA(0) {}
CGUIWindowHome::~CGUIWindowHome() = default;
void CGUIWindowHome::AddRecentlyAddedJobs(int) {}
void CGUIWindowHome::OnJobComplete(unsigned int, bool, CJob*) {}
void CGUIWindowHome::Announce(ANNOUNCEMENT::AnnouncementFlag, const std::string&,
                            const std::string&, const CVariant&) {}


inline const std::string alpha = "plugin://plugin.video.alpha/";
inline const std::string mixed = "plugin://plugin.video.mix/?content_type=video";
inline const std::string folder = alpha + "find?value=$INFO[Player.Title],A,$VAR[X]";
inline const std::string another = alpha + "category/fire";
inline auto& shares = CMediaSourceSettings::GetInstance();
inline auto& windows = state.gui.windows;
inline auto& dialog = windows.dialog;

inline std::string& Saved(int id = 7)
{
  return state.gui.skin->values["hades.home.sources." + std::to_string(id)];
}

inline bool WentTo(const std::string& path, bool search = false)
{
  Strings expected{path, "return"};
  if (search)
    expected.push_back("search");
  return trace.opened.size() == 1 && trace.opened[0].first == WINDOW_VIDEO_NAV &&
         trace.opened[0].second == expected;
}

// Change what the profile chose, as the page of the rows does it.
inline bool Change(const std::function<bool(Config&)>& change)
{
  const auto before = ReadConfig(ActiveProfile());
  auto after = before;
  return before && change(*after) && WriteConfig(ActiveProfile(), *before, *after);
}

struct Home : CGUIWindowHome
{
  Home()
  {
    if (!state.extensions.events.handlers.empty() || !state.favourites.events.handlers.empty() ||
        !dialog.plan.empty())
      STOP();
    if (!CGUIKeyboardFactory::plan.empty())
      STOP();
    trace = {};
    shares = {};
    state = {};
    addons = {};
    jobs = {};
    textures = {};
    opened.reset();
    CVideoDatabase::seen.clear();
    CVideoDatabase::genres.clear();
    CDirectoryProvider::library.clear();
    CDirectoryProvider::answers = true;
    CDirectoryProvider::late.clear();
    IMAGE_FILES::CTitleLogoImageFileLoader::asked.clear();
#ifndef HADES_CONTINUE
    KODI::HOME::going = {};
#endif
    KODI::HOME::here = {};
    CDirectoryProvider::asking.clear();
    CDirectoryProvider::held = CApplicationPlayer::playing = false;
    XFILE::CDirectory::made.clear();
    XFILE::CDirectory::playlists.clear();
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
    {
      std::fprintf(stderr, "Home: nothing asked for: %s\n", dialog.plan.empty() ? CGUIKeyboardFactory::plan.front().text.c_str() : dialog.plan.front().label.c_str());
      STOP();
    }
  }
  bool Edit(const std::function<bool(Config&)>& change)
  {
    const bool changed = Change(change);
    if (changed && windows.active == WINDOW_HOME)
      SourcesChanged();
    return changed;
  }
  bool Add(const std::string& url, Where where)
  {
    return Edit([&](Config& config) { return KODI::HOME::Put(config, {Note::Kind::NAME, url, {}, {}, {}}, where); });
  }
  bool Remove(const std::string& url)
  {
    return Edit([&](Config& config) { return config.pins.Remove(config.pins.Find(Key(url))); });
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

inline const std::string trending = alpha + "list?id=1";
inline const std::string lookup = alpha + "search?type=movie";
inline const std::string entry = alpha + "?mode=new_search";
inline const std::string menu = alpha + "?mode=searches";

inline CFileItem Item(const std::string& path, const std::string& label, bool isFolder = true)
{
  CFileItem item(path, label);
  item.folder = isFolder;
  return item;
}
inline CFileItem Movie(const std::string& path, const std::string& label)
{
  auto item = Item(path, label, false);
  item.GetVideoInfoTag()->m_type = "movie";
  return item;
}

// The video window opens a folder that was asked for, and tells what it lists.
inline void Videos(const std::string& url)
{
  CFileItemList items;
  std::string next;
  if (addons.Run(url, CScriptText::Take(url), &items, &next))
    Listed(url, static_cast<int>(items.size()));
  else if (!next.empty())
    Listed(next, 1);
}
// Opens what Hades asked for last.
inline void Videos()
{
  if (trace.opened.empty() || trace.opened.back().first != WINDOW_VIDEO_NAV)
    STOP();
  windows.active = WINDOW_VIDEO_NAV;
  Videos(trace.opened.back().second.front());
  windows.active = WINDOW_HOME;
}
