/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  The page of a series, of a person and of a collection (windows/HomePages.*, windows/GUIWindowHadesPage.*), with a
 *  small library in memory and lists that answer when the check says so.
 */

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

struct TestClock
{
  using duration = std::chrono::milliseconds;
  using rep = duration::rep;
  using period = duration::period;
  using time_point = std::chrono::time_point<TestClock>;
  static constexpr bool is_steady = true;
  inline static time_point at{std::chrono::hours(1)};
  static time_point now() { return at; }
};

// What Kodi has, as much as the page asks of it
namespace StringUtils
{
template<class... A>
std::string Format(std::string text, const A&... values)
{
  const auto put = [&text](const auto& value)
  {
    std::string word;
    if constexpr (std::is_integral_v<std::decay_t<decltype(value)>>)
      word = std::to_string(value);
    else
      word = value;
    const size_t at = text.find('{');
    const size_t end = text.find('}', at);
    if (text.substr(at, end - at) == "{:02" && word.size() == 1)
      word.insert(0, "0");
    text.replace(at, end + 1 - at, word);
  };
  (put(values), ...);
  return text;
}
inline std::string Join(const std::vector<std::string>& words, const std::string& between)
{
  std::string all;
  for (size_t i = 0; i < words.size(); ++i)
    all += (i ? between : "") + words[i];
  return all;
}
} // namespace StringUtils

struct CVariant
{
  std::string text;
  CVariant() = default;
  CVariant(const char* value) : text(value) {}
  CVariant(std::string value) : text(std::move(value)) {}
  CVariant(int value) : text(std::to_string(value)) {}
  const std::string& asString() const { return text; }
  int asInteger32() const { return std::atoi(text.c_str()); }
};

struct CURL
{
  std::string start;
  std::vector<std::pair<std::string, std::string>> options;
  static std::string Encode(const std::string& text)
  {
    std::string all;
    for (const unsigned char c : text)
      if (std::isalnum(c))
        all += static_cast<char>(c);
      else
        all += std::string("%") + "0123456789abcdef"[c >> 4] + "0123456789abcdef"[c & 15];
    return all;
  }
  static std::string Decode(const std::string& text)
  {
    std::string all;
    for (size_t i = 0; i < text.size(); ++i)
      if (text[i] == '%')
        all += static_cast<char>(std::stoi(text.substr(i + 1, 2), nullptr, 16)), i += 2;
      else
        all += text[i];
    return all;
  }
  explicit CURL(const std::string& url) : start(url.substr(0, url.find('?')))
  {
    std::string rest = url.size() > start.size() ? url.substr(start.size() + 1) : "";
    while (!rest.empty())
    {
      const std::string one = rest.substr(0, rest.find('&'));
      options.emplace_back(one.substr(0, one.find('=')), Decode(one.substr(one.find('=') + 1)));
      rest.erase(0, one.size() + 1);
    }
  }
  std::string GetOption(const std::string& name) const
  {
    for (const auto& [key, value] : options)
      if (key == name)
        return value;
    return {};
  }
  void SetOption(const std::string& name, const std::string& value) { options.emplace_back(name, value); }
  std::string Get() const
  {
    std::string url = start;
    for (size_t i = 0; i < options.size(); ++i)
      url += (i ? "&" : "?") + options[i].first + "=" + Encode(options[i].second);
    return url;
  }
};

const std::string MediaTypeTvShow = "tvshow";
const std::string MediaTypeVideoCollection = "set";
const std::string MediaTypeEpisode = "episode";
const std::string MediaTypeMovie = "movie";

struct Bookmark
{
  bool half{};
  bool IsPartWay() const { return half; }
};
struct Date
{
  std::string when;
  bool IsValid() const { return !when.empty(); }
  std::string GetAsDBDateTime() const { return when; }
};
struct CVideoInfoTag
{
  int m_iDbId{-1}, m_iSeason{-1}, m_iEpisode{-1}, plays{}, year{};
  std::string m_type, m_strTitle;
  std::vector<std::string> m_genre;
  Bookmark resume;
  Date m_lastPlayed;
  int GetPlayCount() const { return plays; }
  const Bookmark& GetResumePoint() const { return resume; }
  bool HasYear() const { return year > 0; }
  int GetYear() const { return year; }
  void SetTitle(const std::string& title) { m_strTitle = title; }
};

constexpr int STARTOFFSET_RESUME = -1;
struct CFileItem
{
  std::string path, label;
  bool folder{};
  int offset{};
  std::optional<CVideoInfoTag> tag;
  std::map<std::string, std::string> art, properties;
  CFileItem() = default;
  explicit CFileItem(std::string text) : label(std::move(text)) {}
  bool IsFolder() const { return folder; }
  void SetFolder(bool is) { folder = is; }
  const std::string& GetPath() const { return path; }
  void SetPath(const std::string& to) { path = to; }
  const std::string& GetLabel() const { return label; }
  void SetLabel(const std::string& to) { label = to; }
  bool HasVideoInfoTag() const { return tag.has_value(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return &*tag; }
  CVideoInfoTag* GetVideoInfoTag()
  {
    if (!tag)
      tag.emplace();
    return &*tag;
  }
  CVariant GetProperty(const std::string& name) const { return properties.contains(name) ? properties.at(name) : ""; }
  void SetProperty(const std::string& name, const CVariant& value) { properties[name] = value.text; }
  std::string GetArt(const std::string& type) const { return art.contains(type) ? art.at(type) : ""; }
  void SetArt(const std::string& type, const std::string& picture) { art[type] = picture; }
  void SetStartOffset(int to) { offset = to; }
};
using ItemPtr = std::shared_ptr<CFileItem>;

enum class SortBy { EPISODE_NUMBER };
enum class SortOrder { ASCENDING };
struct SortDescription {};
struct CFileItemList : CFileItem
{
  std::vector<ItemPtr> all;
  std::string content;
  auto begin() const { return all.begin(); }
  auto end() const { return all.end(); }
  int Size() const { return static_cast<int>(all.size()); }
  bool IsEmpty() const { return all.empty(); }
  void Add(ItemPtr item) { all.push_back(std::move(item)); }
  void ClearItems() { all.clear(); }
  void Assign(const CFileItemList& other) { *this = other; }
  const ItemPtr& operator[](int i) const { return all.at(i); }
  void SetContent(const std::string& to) { content = to; }
  const std::string& GetContent() const { return content; }
  void Sort(SortBy, SortOrder)
  { std::ranges::stable_sort(all, {}, [](const ItemPtr& item) { return item->GetVideoInfoTag()->m_iEpisode; }); }
};

struct URIUtils
{
  static bool IsVideoDb(const std::string& path) { return path.starts_with("videodb://"); }
};

// The texts: their number, and what is put in them
struct CLocalizeStrings
{
  std::string Get(int id) const
  {
    return id == 67674 || id == 67675 || id == 67676 || id == 67677 || id == 67680 ? "[" + std::to_string(id) + " {}]"
                                                                                    : "[" + std::to_string(id) + "]";
  }
};
struct CResourcesComponent
{
  CLocalizeStrings GetLocalizeStrings() const { return {}; }
};

struct CSkinInfo
{
  bool has{true}, plain{};
  bool HasSkinFile(const std::string& file) const { return has && file == "HadesPage.xml"; }
  int TranslateBool(const std::string& name) const { return name == "hades_plain_lists" ? 1 : 0; }
  bool GetBool(int which) const { return which == 1 && plain; }
};

struct State
{
  int profile{7};
  bool locked{};
  std::shared_ptr<CSkinInfo> skin{std::make_shared<CSkinInfo>()};
  std::vector<std::string> did; //!< what the window asked for, one after the other
} state;

#include "HomeNext.h"

// A library of two series, a collection and somebody
struct CVideoDatabase
{
  enum class Named { FILMS, SERIES, EPISODES };
  struct Video
  {
    int id, of, season, episode, plays;
    bool half{};
    std::string when{};
  };
  inline static std::vector<Video> episodes, films;
  inline static std::vector<std::pair<int, int>> genres;
  inline static bool open{true}, fails{};
  static ItemPtr Make(const Video& video, const std::string& type)
  {
    auto item = std::make_shared<CFileItem>(type + std::to_string(video.id));
    item->path = "videodb://" + type + "/" + std::to_string(video.id);
    auto& tag = *item->GetVideoInfoTag();
    tag.m_iDbId = video.id;
    tag.m_iSeason = video.season;
    tag.m_iEpisode = video.episode;
    tag.plays = video.plays;
    tag.resume.half = video.half;
    tag.m_lastPlayed.when = video.when;
    tag.m_type = type;
    tag.m_strTitle = item->label;
    return item;
  }
  static auto Of(const std::vector<Video>& all, int id)
  { return all | std::views::filter([id](const Video& video) { return video.of == id; }); }
  bool Open() { return open; }
  bool GetTvShowInfo(const std::string&, CVideoInfoTag& tag, int id, CFileItem* item, int)
  {
    std::set<int> seasons;
    int count = 0;
    int seen = 0;
    for (const auto& video : Of(episodes, id))
      if (seasons.insert(video.season), ++count; video.plays)
        ++seen;
    tag.m_iDbId = id;
    tag.m_type = MediaTypeTvShow;
    tag.m_strTitle = "Series";
    tag.year = 2024;
    tag.m_genre = {"Drama", "Mystery", "Crime"};
    item->SetProperty("totalseasons", static_cast<int>(seasons.size()));
    item->SetProperty("totalepisodes", count);
    item->SetProperty("watchedepisodes", seen);
    return count > 0;
  }
  bool GetSeen(int id, std::vector<KODI::HOME::Seen>& all)
  {
    for (const auto& video : Of(episodes, id))
      all.push_back({video.id, id, video.season, video.episode, video.plays > 0, video.half, video.when, ""});
    return !fails;
  }
  bool GetNamed(Named what, const std::vector<int>& ids, CFileItemList& items, int)
  {
    for (const int id : ids)
      if (what == Named::EPISODES)
        items.Add(Make(*std::ranges::find(episodes, id, &Video::id), MediaTypeEpisode));
      else
        items.Add(Make({id, 0, -1, -1, 0}, MediaTypeTvShow));
    return true;
  }
  bool GetSeasonsNav(const std::string&, CFileItemList& items, int, int, int, int, int id, bool)
  {
    std::map<int, int> left;
    for (const auto& video : Of(episodes, id))
      left[video.season] += video.plays ? 0 : 1;
    for (const auto& [season, unseen] : left)
    {
      const auto item = Make({season, id, season, -1, 0}, "season");
      item->SetProperty("unwatchedepisodes", unseen);
      items.Add(item);
    }
    return true;
  }
  bool GetEpisodesNav(const std::string& folder, CFileItemList& items, int, int, int, int, int id, int season,
                      const SortDescription&, int)
  {
    if (folder != "videodb://tvshows/titles/" + std::to_string(id) + "/" + std::to_string(season) + "/")
      return false;
    for (const auto& video : Of(episodes, id))
      if (video.season == season)
        items.Add(Make(video, MediaTypeEpisode));
    return true;
  }
  bool GetPeopleOf(int, const std::string&, size_t, CFileItemList& items);
  bool GetGenresOfSeries(std::vector<std::pair<int, int>>& all) { all = genres; return true; }
  bool GetFilmsOf(int id, CFileItemList& items, int)
  {
    for (const auto& video : Of(films, id))
      items.Add(Make(video, "movie"));
    return true;
  }
  bool GetSetInfo(int id, CVideoInfoTag& tag, CFileItem* item)
  {
    tag.m_iDbId = id;
    item->GetVideoInfoTag()->m_type = MediaTypeVideoCollection;
    return !Of(films, id).empty();
  }
  std::string GetPosterOf(int idSet);
  std::string GetArtForItem(int id, const std::string& type, const std::string& art)
  { return type + std::to_string(id) + "-" + art + ".jpg"; }
  bool GetPerson(const std::string& name, CFileItemList& items, int)
  {
    items.SetContent("movies");
    items.SetArt("thumb", name == "Ana" ? "ana.jpg" : "");
    if (name == "Ana")
      for (const auto& video : films)
        items.Add(Make(video, "movie"));
    return !fails;
  }
};

namespace KODI::HOME
{
bool VideosLocked() { return state.locked; }
int ActiveProfile() { return state.profile; }
} // namespace KODI::HOME

// The interface
enum
{
  GUI_MSG_WINDOW_INIT = 1, GUI_MSG_CLICKED, GUI_MSG_NOTIFY_ALL, GUI_MSG_WINDOW_RESET, GUI_MSG_LABEL_RESET,
  GUI_MSG_LABEL_BIND, GUI_MSG_ITEM_SELECT, GUI_MSG_SETFOCUS, GUI_MSG_PLAY_TRAILER,
  WINDOW_HADES_PAGE = 10208, WINDOW_VIDEO_NAV = 10025,
  ACTION_MOVE_LEFT = 1, ACTION_MOVE_RIGHT, ACTION_MOVE_UP, ACTION_MOVE_DOWN, ACTION_PAGE_UP, ACTION_PAGE_DOWN,
  ACTION_SELECT_ITEM, REMOTE_0 = 58, REMOTE_9 = 67,
  CONTAINER_NUM_ALL_ITEMS = 1, CONTAINER_ISUPDATING, INFOFLAG_LISTITEM_ABSOLUTE = 1
};
struct CAction
{
  int id;
  explicit CAction(int what) : id(what) {}
  int GetID() const { return id; }
};
struct CGUIMessage
{
  int message, sender, control, one, two;
  CFileItemList* list;
  std::vector<std::string> words;
  std::shared_ptr<CFileItem> item;
  CGUIMessage(int what, int from, int to, int first = 0, int second = 0, CFileItemList* items = nullptr)
    : message(what), sender(from), control(to), one(first), two(second), list(items) {}
  CGUIMessage(int what, int from, int to, int first, int second, const std::shared_ptr<CFileItem>& one)
    : CGUIMessage(what, from, to, first, second) { item = one; }
  int GetMessage() const { return message; }
  int GetSenderId() const { return sender; }
  int GetParam1() const { return one; }
  size_t GetNumStringParams() const { return words.size(); }
  const std::string& GetStringParam(size_t i) const { return words[i]; }
};
struct IListProvider {};
struct CGUIControl
{
  virtual ~CGUIControl() = default;
  bool focus{};
  bool seen{true};
  bool HasFocus() const { return focus; }
};
struct CGUIBaseContainer : CGUIControl
{
  std::string url;
  bool waits{};
  int selected{}, looks{};
  std::vector<ItemPtr> items;
  void SetListProvider(std::unique_ptr<IListProvider>) { url.clear(); waits = false; }
  void UpdateListProvider() { ++looks; }
  ItemPtr GetListItem(int i, int) const { return i >= 0 && i < static_cast<int>(items.size()) ? items[i] : nullptr; }
  bool GetCondition(int, int) const { return waits; }
  std::string GetLabel(int) const { return std::to_string(items.size()); }
  int GetSelectedItem() const { return selected; }
  bool OnAction(const CAction& action)
  {
    state.did.push_back("select " + items.at(selected)->label + " " + items[selected]->GetProperty("Continue.Why").asString());
    return action.id == ACTION_SELECT_ITEM;
  }
  bool OnMessage(CGUIMessage& message)
  {
    if (message.message == GUI_MSG_LABEL_RESET)
      items.clear();
    else if (message.message == GUI_MSG_LABEL_BIND)
      items = message.list->all, selected = 0;
    else if (message.message == GUI_MSG_ITEM_SELECT)
      selected = message.one;
    return true;
  }
};
struct CGUIWindow
{
  enum { KEEP_IN_MEMORY };
  int id, m_loadType{}, m_lastControlID{}, focused{};
  bool active{}, m_closing{};
  std::map<int, std::shared_ptr<CGUIControl>> controls;
  std::map<std::string, std::string> properties;
  CGUIWindow(int number, const char*) : id(number) {}
  virtual ~CGUIWindow() = default;
  int GetID() const { return id; }
  bool IsActive() const { return active; }
  CGUIControl* GetControl(int which) { return controls.contains(which) ? controls[which].get() : nullptr; }
  int GetFocusedControlID() const { return focused; }
  CGUIControl* GetFirstFocusableControl(int which)
  {
    auto* control = GetControl(which);
    return control && control->seen ? control : nullptr;
  }
  void SetProperty(const std::string& name, const CVariant& value) { properties[name] = value.text; }
  CVariant GetProperty(const std::string& name) const { return properties.contains(name) ? properties.at(name) : ""; }
  void Focus(int which)
  {
    if (!GetFirstFocusableControl(which))
      which = 0; // as Kodi, which then has nothing in focus
    for (auto& [number, control] : controls)
      control->focus = number == which;
    focused = which;
  }
  std::function<void()> see; //!< what the skin shows of it now
  bool reads{}; //!< its file has to be read again, as after the screen got another shape
  void Read()
  {
    OnWindowUnload();
    for (auto& [number, control] : controls)
      if (dynamic_cast<CGUIBaseContainer*>(control.get()))
        control = std::make_shared<CGUIBaseContainer>();
      else
        control = std::make_shared<CGUIControl>();
  }
  virtual void OnInitWindow()
  {
    active = true;
    if (see)
      see();
    Focus(m_lastControlID);
  }
  virtual bool OnBack(int) { active = false; return true; }
  virtual bool OnAction(const CAction&) { return true; }
  virtual void FrameMove() {}
  virtual void OnWindowUnload() {}
  virtual bool OnMessage(CGUIMessage& message)
  {
    if (message.message == GUI_MSG_WINDOW_INIT)
    {
      if (std::exchange(reads, false))
        Read();
      OnInitWindow();
    }
    else if (message.message == GUI_MSG_SETFOCUS)
      Focus(message.control);
    else if (message.message == GUI_MSG_ITEM_SELECT)
      static_cast<CGUIBaseContainer*>(GetControl(message.control))->OnMessage(message);
    else
      return false;
    return true;
  }
};
#define SET_CONTROL_FOCUS(which, item) \
  do \
  { \
    CGUIMessage focusing(GUI_MSG_SETFOCUS, GetID(), which, item); \
    OnMessage(focusing); \
  } while (0)

struct CGUIDialogVideoInfo
{
  static void ShowFor(const CFileItem& item) { state.did.push_back("information " + item.label); }
};
namespace KODI::PLAYLIST { enum class Id { TYPE_VIDEO }; }
struct CPlayListPlayer
{
  CFileItemList list;
  void ClearPlaylist(KODI::PLAYLIST::Id) { list.ClearItems(); }
  void Reset() {}
  void Add(KODI::PLAYLIST::Id, const CFileItemList& items) { list = items; }
  void SetCurrentPlaylist(KODI::PLAYLIST::Id) {}
  void Play(int first, const std::string&)
  {
    std::string said = "play";
    for (const auto& item : list)
      said += " " + item->label;
    state.did.push_back(said + " from " + list[first]->label + (list[first]->offset ? " resumed" : ""));
  }
};

namespace KODI::HOME
{
using Clock = TestClock;
struct Config {};
std::optional<Config> ReadConfig(int) { return Config{}; }
std::vector<int> SearchSources(const Config&) { return {}; }
void Search(int, const std::vector<int>&, const std::string& words) { state.did.push_back("search " + words); }
void StartLibrary(CGUIBaseContainer& list, int, const std::string& url, unsigned int, bool)
{
  list.url = url;
  list.waits = true;
}
} // namespace KODI::HOME

constexpr int VideoDbDetailsNone = 0;
#include "poster.inc"
#include "HomePages.h"
#include "GUIWindowHadesPage.h"

struct CGUIWindowManager
{
  CGUIWindowHadesPage page;
  template<class T>
  T* GetWindow(int) { return &page; }
  void ActivateWindow(int id, const std::vector<std::string>& words = {})
  {
    state.did.push_back("window " + std::to_string(id) + (words.empty() ? "" : " " + words[0]));
    page.active = false;
    if (id != WINDOW_HADES_PAGE)
      return;
    CGUIMessage init(GUI_MSG_WINDOW_INIT, 0, id);
    init.words = words;
    page.OnMessage(init);
  }
  void SendThreadMessage(CGUIMessage& message)
  {
    state.did.push_back((message.message == GUI_MSG_PLAY_TRAILER ? "trailer of " : "message ") + message.item->label);
  }
  void PreviousWindow()
  {
    state.did.push_back("previous");
    page.active = false;
  }
};
struct CGUIComponent
{
  CGUIWindowManager manager;
  CGUIWindowManager& GetWindowManager() { return manager; }
  std::shared_ptr<CSkinInfo> GetSkinInfo() const { return state.skin; }
};
struct CServiceBroker
{
  static CGUIComponent* GetGUI()
  {
    static CGUIComponent gui;
    return &gui;
  }
  static CResourcesComponent GetResourcesComponent() { return {}; }
  static CPlayListPlayer& GetPlaylistPlayer()
  {
    static CPlayListPlayer player;
    return player;
  }
};

#include "HomePages.cpp"
#include "GUIWindowHadesPage.cpp"

// Whoever takes part in a series, as the database tells it
bool CVideoDatabase::GetPeopleOf(int, const std::string&, size_t, CFileItemList& items)
{
  for (const std::string name : {"Ana", "Zoë & Co"})
  {
    auto person = std::make_shared<CFileItem>(name);
    person->folder = true;
    person->GetVideoInfoTag()->m_type = "actor";
    person->path = PageUrl({PageOf::PERSON, 5, name, {}}, "works");
    person->art["thumb"] = "face.jpg";
    items.Add(person);
  }
  return true;
}

namespace
{
int checks = 0;
int failures = 0;
void check(const std::string& what, bool right)
{
  ++checks;
  if (!right)
    ++failures, std::printf("Page: %s\n", what.c_str());
}

using Strings = std::vector<std::string>;
auto& page = CServiceBroker::GetGUI()->GetWindowManager().page;

CGUIBaseContainer& On(int id) { return *static_cast<CGUIBaseContainer*>(page.controls.at(id).get()); }
std::string Is(const std::string& name) { return page.properties["Hades.Page." + name]; }
Strings Labels(int id)
{
  Strings all;
  for (const auto& item : On(id).items)
    all.push_back(item->label);
  return all;
}
std::string Chosen(int id) { return On(id).items.empty() ? "" : On(id).items.at(On(id).selected)->label; }

//! What the skin shows: the button of this page, and the lists that have something. Known once a frame, after the page
//! did its own.
void See()
{
  const std::string of = Is("Of");
  for (auto& [id, control] : page.controls)
    if (const auto* list = dynamic_cast<CGUIBaseContainer*>(control.get()))
      control->seen = !list->items.empty();
    else
      control->seen = !of.empty() && (id == 28314) == (of == "person");
}
void Frame(int times = 1)
{
  while (times--)
    page.FrameMove(), See();
}
//! What was asked of the library comes, of one list or of all
void Answer(int only = 0)
{
  for (auto& [id, control] : page.controls)
    if (auto* asked = dynamic_cast<CGUIBaseContainer*>(control.get()); asked && asked->waits && (!only || only == id))
    {
      auto& list = *asked;
      const CURL url(list.url);
      CFileItemList items;
      const bool read = ListPage(PageOfUrl(list.url), url.GetOption("list"), std::atoi(url.GetOption("season").c_str()), items, 0);
      list.items = read ? items.all : std::vector<ItemPtr>{};
      list.selected = std::min(list.selected, std::max(items.Size() - 1, 0));
      list.waits = false;
    }
}
void Settle()
{
  for (int i = 0; i < 4; ++i)
    Frame(), Answer();
  Frame(2);
}
void Press(int id)
{
  CGUIMessage click(GUI_MSG_CLICKED, id, page.id);
  page.OnMessage(click);
}
void Move(int list, int to)
{
  page.Focus(list);
  page.OnAction(CAction(ACTION_MOVE_RIGHT));
  On(list).selected = to;
}
std::string Did()
{
  std::string all;
  for (const auto& one : std::exchange(state.did, {}))
    all += (all.empty() ? "" : ", ") + one;
  return all;
}

CFileItem Folder(const std::string& path, const std::string& type, int id, const std::string& label = "It")
{
  CFileItem item(label);
  item.path = path;
  item.folder = true;
  item.GetVideoInfoTag()->m_type = type;
  item.GetVideoInfoTag()->m_iDbId = id;
  return item;
}
const CFileItem SERIES = Folder("videodb://tvshows/titles/3/", MediaTypeTvShow, 3, "Series");
const CFileItem SHORT = Folder("videodb://recentlywatchedtvshows/4/", MediaTypeTvShow, 4, "Short");
const CFileItem SAGA = Folder("videodb://movies/sets/9/", MediaTypeVideoCollection, 9, "Saga");
const Page ANA{PageOf::PERSON, 0, "Ana", "face.jpg"};

void Library()
{
  auto& all = CVideoDatabase::episodes;
  all = {{100, 3, 0, 1, 0}};
  for (int episode = 1; episode <= 3; ++episode)
    all.push_back({10 + episode, 3, 1, episode, 1, false, "2026-12-0" + std::to_string(episode)});
  for (int episode = 45; episode >= 1; --episode) // as they came, not as they are numbered
    all.push_back({200 + episode, 3, 2, episode, 0});
  all.push_back({41, 4, 1, 1, 0});
  CVideoDatabase::films = {{31, 9, -1, -1, 1, false, "2026-12-01"}, {32, 9, -1, -1, 0, true, "2026-12-02"}, {33, 9, -1, -1, 0}, {34, 8, -1, -1, 0}};
  CVideoDatabase::genres = {{3, 1}, {3, 2}, {4, 1}, {4, 2}, {5, 1}, {5, 2}, {5, 3}, {5, 4}, {6, 9}, {7, 1}};
}

void Start()
{
  state = {};
  CVideoDatabase::fails = false;
  Library();
  page.active = false;
  for (const int id : {28300, 28301, 28320, 28325, 28330, 28340, 28350, 28360})
    page.controls[id] = std::make_shared<CGUIBaseContainer>();
  for (const int id : {28311, 28313, 28314, 28315})
    page.controls[id] = std::make_shared<CGUIControl>();
  page.see = See;
  // Nothing is left of the one before
  page.Clear();
  page.m_before.clear();
  page.m_from.reset();
  page.m_follow = false;
}

void Numbers()
{
  using Is = std::optional<Going>;
  const auto begin = [](std::vector<Seen> videos)
  {
    const Is going = Beginning(videos);
    return going ? std::to_string(going->id) + "rnfsa"[static_cast<int>(going->why)] : "";
  };
  const Seen special{9, 1, 0, 1, false, false, "", ""};
  const Seen one{1, 1, 1, 1, false, false, "", ""};
  const Seen two{2, 1, 1, 2, false, false, "", ""};
  const auto seen = [](Seen video, const std::string& when = "2026-12-01 10:00:00")
  {
    video.seen = true;
    video.played = when;
    return video;
  };
  check("begin: nothing", begin({}).empty());
  check("begin: the first of all, and not a special", begin({special, two, one}) == "1s");
  check("begin: only specials", begin({special}) == "9s");
  check("begin: the next", begin({special, two, seen(one)}) == "2n");
  check("begin: one that was left out", begin({one, seen(two)}) == "1n");
  check("begin: all of it again, whatever the specials", begin({special, seen(two), seen(one)}) == "1a");
  Seen half = two;
  half.partWay = true;
  half.played = "2026-12-02 10:00:00";
  check("begin: where it was left", begin({special, seen(one), half}) == "2r");

  const std::vector<std::pair<int, int>> genres{{3, 1}, {3, 2}, {4, 1}, {4, 2}, {5, 1}, {5, 2}, {5, 3}, {5, 4}, {6, 9}, {7, 1}, {8, 1}};
  check("alike: the nearest first, and the later one of two", Alike(3, genres, 9) == std::vector{4, 8, 7, 5});
  check("alike: as many as asked", Alike(3, genres, 2) == std::vector{4, 8});
  check("alike: one without genres", Alike(1, genres, 9).empty());
  using Pairs = std::vector<std::pair<size_t, size_t>>;
  check("stretches: a short one", Stretches(20, 20).empty() && Stretches(0, 20).empty());
  check("stretches: up to the last", Stretches(41, 20) == Pairs{{0, 19}, {20, 39}, {40, 40}} && Stretches(40, 20) == Pairs{{0, 19}, {20, 39}});
}

void Addresses()
{
  const auto of = [](const std::string& url)
  {
    const Page is = PageOfUrl(url);
    return std::to_string(static_cast<int>(is.of)) + ":" + std::to_string(is.id) + ":" + is.name;
  };
  check("address: a series", of("videodb://tvshows/titles/3/") == "1:3:" && of("videodb://tvshows/titles/3/?tvshowid=3") == "1:3:");
  check("address: a season or an episode is no series", of("videodb://tvshows/titles/3/2/") == "0:0:" && of("videodb://tvshows/titles/3") == "0:0:");
  check("address: a collection", of("videodb://movies/sets/4/?setid=4") == "3:4:");
  check("address: anything else", of("videodb://movies/titles/4/") == "0:0:" && of("plugin://plugin.video.a/") == "0:0:" && of("") == "0:0:" && of("videodb://tvshows/titles/") == "0:0:");
  const Page zoe{PageOf::PERSON, 5, "Zoë & Co=1", {}};
  check("address: there and back", PageOfUrl(PageUrl(zoe, "works")) == zoe && PageOfUrl(PageUrl({PageOf::SERIES, 3}, "episodes", 2)) == Page{PageOf::SERIES, 3} && CURL(PageUrl({PageOf::SERIES, 3}, "episodes", 2)).GetOption("season") == "2");
  check("address: broken", of("videodb://page/?of=nobody&id=3") == "0:0:" && of("videodb://page/?id=3") == "0:0:" && of("videodb://page/?of=person&id=3") == "0:0:" && of("videodb://page/?of=series&id=0") == "0:0:");
  check("the folder of Kodi", PageFolder({PageOf::SERIES, 3}) == "videodb://tvshows/titles/3/" && PageFolder({PageOf::COLLECTION, 4}) == "videodb://movies/sets/4/" && PageFolder(ANA).empty());

  check("item: a series, wherever it is", PageOfItem(SHORT) == Page{PageOf::SERIES, 4});
  check("item: a collection", PageOfItem(SAGA) == Page{PageOf::COLLECTION, 9} && PageOfItem(SAGA).name == "Saga");
  auto person = Folder(PageUrl(ANA, "works"), "actor", 5);
  person.art["thumb"] = "x.jpg";
  check("item: somebody of a list of these", PageOfItem(person) == ANA && PageOfItem(person).picture == "x.jpg");
  person.path = "videodb://movies/actors/5/";
  check("item: somebody of a list of Kodi", PageOfItem(person).of == PageOf::NOTHING);
  auto film = SERIES;
  film.folder = false;
  auto files = SERIES;
  files.path = "/storage/tvshows/Series/";
  auto season = Folder("videodb://tvshows/titles/3/2/", "season", 8);
  auto bare = SERIES;
  bare.tag.reset();
  check("item: what is no page", !OpenPage(film) && !OpenPage(files) && !OpenPage(season) && !OpenPage(bare) && Did().empty());
}

void Opening()
{
  Start();
  state.skin->plain = true;
  check("open: who wants the folders of before", !OpenPage(SERIES));
  state.skin->plain = false;
  state.skin->has = false;
  check("open: a skin without it", !OpenPage(SERIES));
  state.skin->has = true;
  state.profile = -1;
  check("open: while a profile is locked", !OpenPage(SERIES) && Did().empty());
  state.profile = 7;
  check("open: here", OpenPage(SERIES) && Did() == "window 10208" && page.active && Is("Of") == "series" && Is("Name") == "Series" && Is("State") == "loading");
  check("open: the focus is on the button at once", page.focused == 28311);
  Settle();
  check("series: what it is", On(28300).items.at(0)->GetProperty("Page.Line").text == "2024    3 [36905]    Drama, Mystery" && On(28300).items[0]->GetProperty("Page.Left").text == "[67677 46]");
  check("series: what to watch now", On(28301).items.at(0)->GetProperty("Page.Play").text == "[67674 2×01]");
  check("series: the specials go last", Labels(28320) == Strings{"season1", "season2", "season0"} && On(28320).items[0]->GetProperty("Page.Left").text == "[16102]" && On(28320).items[1]->GetProperty("Page.Left").text == "[67677 45]");
  check("series: at the season and episode of now", Chosen(28320) == "season2" && Chosen(28330) == "episode201" && Is("State") == "ready");
  check("series: in their order", On(28330).items.at(4)->tag->m_iEpisode == 5 && On(28330).items.size() == 45);
  check("series: who is in it, and others like it", Labels(28340) == Strings{"Ana", "Zoë & Co"} && Labels(28350) == Strings{"tvshow4", "tvshow7", "tvshow5"});
  check("series: stretches", Labels(28325) == Strings{"1–20", "21–40", "41–45"});
  page.OnAction(CAction(ACTION_MOVE_DOWN));
  check("open: again is the same one", OpenPage(SERIES) && page.m_before.empty());

  Start();
  CVideoDatabase::episodes.clear();
  OpenPage(SERIES);
  Settle();
  check("series: gone from the library", Did() == "window 10208, previous");
  Start();
  OpenPage(SHORT);
  Settle();
  check("series: a short one", On(28325).items.empty() && On(28300).items.at(0)->GetProperty("Page.Line").text == "2024    1 [20453]    Drama, Mystery" && On(28301).items.at(0)->GetProperty("Page.Play").text == "[67675 1×01]");
  Start();
  state.locked = true;
  OpenPage(SERIES);
  Settle();
  check("series: the videos are locked", Labels(28330).empty() && Did() == "window 10208, previous");
}

void Seasons()
{
  Start();
  OpenPage(SERIES);
  Settle();
  Did();
  Move(28320, 0);
  Frame();
  const std::string before = On(28330).url;
  TestClock::at += std::chrono::milliseconds(200);
  Frame();
  check("season: one that is only passed by", On(28330).url == before);
  On(28320).selected = 1;
  Frame();
  TestClock::at += std::chrono::milliseconds(200);
  Frame();
  check("season: back to the same", On(28330).url == before);
  On(28320).selected = 0;
  Frame();
  TestClock::at += std::chrono::milliseconds(260);
  Frame();
  check("season: the one that stays is asked", CURL(On(28330).url).GetOption("season") == "1" && On(28330).waits);
  Settle();
  check("season: all seen, from its first", Chosen(28330) == "episode11" && Labels(28325).empty() && page.focused == 28320);
  Move(28320, 1);
  Frame();
  TestClock::at += std::chrono::milliseconds(260);
  Settle();
  check("season: at the one to watch", Chosen(28330) == "episode201" && Labels(28325).size() == 3);

  // The stretches and the episodes go together, whichever leads.
  Move(28330, 25);
  Frame();
  TestClock::at += std::chrono::milliseconds(900);
  Frame(2);
  check("stretch: of the episode, which stays", On(28325).selected == 1 && On(28330).selected == 25);
  Move(28325, 2);
  Frame();
  check("stretch: its first episode", On(28330).selected == 40 && On(28325).selected == 2);

  const auto digit = [](int which) { return page.OnAction(CAction(REMOTE_0 + which)); };
  page.Focus(28330);
  digit(3);
  digit(7);
  check("typed: the episode of that number", Chosen(28330) == "episode237" && Is("Typed") == "37");
  TestClock::at += std::chrono::milliseconds(1600);
  Frame();
  check("typed: it goes away", Is("Typed").empty());
  digit(5);
  check("typed: the next one begins again", Chosen(28330) == "episode205" && Is("Typed") == "5");
  TestClock::at += std::chrono::milliseconds(1600);
  Frame();
  page.Focus(28311);
  digit(9);
  check("typed: only among the episodes", Chosen(28330) == "episode205");

  // One was left half way in the second season, and one of the first was never seen.
  Start();
  const auto of = [](int id) -> auto& { return *std::ranges::find(CVideoDatabase::episodes, id, &CVideoDatabase::Video::id); };
  of(205).half = true;
  of(205).when = "2026-12-20";
  of(12).plays = 0;
  OpenPage(SERIES);
  Frame();
  Answer(28320);
  Frame(2);
  check("season: not before it is known which", On(28330).url.empty());
  Settle();
  check("season: at the one that was left", Chosen(28320) == "season2" && Chosen(28330) == "episode205");
  Move(28320, 0);
  Frame();
  TestClock::at += std::chrono::milliseconds(260);
  Settle();
  check("season: another one, at its first that was not seen", Chosen(28330) == "episode12");

  // Each season is shown again at the episode that the user left it at.
  const auto to = [](int season)
  {
    Move(28320, season);
    Frame();
    TestClock::at += std::chrono::milliseconds(260);
    Settle();
  };
  Start();
  OpenPage(SERIES);
  Settle();
  Move(28330, 30);
  to(0);
  check("left: another season, at its own", Chosen(28330) == "episode11");
  Move(28330, 2);
  to(1);
  check("left: the one before, where the user was", Chosen(28330) == "episode231" && On(28325).selected == 1);
  to(0);
  check("left: and the other one", Chosen(28330) == "episode13");
  to(1);
  to(0);
  check("left: seen without moving, still there", Chosen(28330) == "episode13");
  to(1);
  Move(28320, 0);
  Frame();
  TestClock::at += std::chrono::milliseconds(260);
  Frame();
  check("left: its episodes are not there yet", On(28330).waits);
  Move(28320, 1);
  Frame();
  TestClock::at += std::chrono::milliseconds(260);
  Settle();
  to(0);
  check("left: gone on before they came, still there", Chosen(28330) == "episode13");
  Move(28330, 0);
  to(1);
  to(0);
  check("left: moved back to its first", Chosen(28330) == "episode11");
  to(2);
  check("left: the specials, at their own", Chosen(28330) == "episode100");

  // It comes along to somebody's page and back, and it is of this series alone.
  to(0);
  OpenPage(ANA);
  Settle();
  page.OnBack(0);
  Settle();
  check("left: back from somebody, the season that is shown", Chosen(28320) == "season1" && Chosen(28330) == "episode11");
  to(1);
  check("left: back from somebody, the others", Chosen(28330) == "episode231");
  to(0);
  check("left: back from somebody, that one once more", Chosen(28330) == "episode11");
  page.OnBack(0);
  OpenPage(SERIES);
  Settle();
  check("left: opened again, at the one to watch", Chosen(28330) == "episode201");
  to(0);
  to(1);
  check("left: and nothing of before", Chosen(28330) == "episode201");

  // An episode that is gone is not looked for, and one that nobody went to is no place to stay at.
  Move(28330, 30);
  to(0);
  std::erase_if(CVideoDatabase::episodes, [](const auto& video) { return video.id == 231; });
  to(1);
  check("left: at one that is gone", Chosen(28330) == "episode201");
  to(0);
  of(201).plays = 1;
  On(28301).waits = true;
  Settle();
  to(1);
  check("left: where nobody moved, what is to be watched by now", Chosen(28330) == "episode202");

  // What was just watched goes before all that.
  Start();
  OpenPage(SERIES);
  Settle();
  Move(28330, 30);
  to(0);
  page.active = false;
  of(201).plays = 1;
  of(201).when = "2026-12-30";
  CGUIMessage init(GUI_MSG_WINDOW_INIT, 0, page.id);
  page.OnMessage(init);
  On(28301).waits = true;
  Settle();
  check("left: after a video, at the next one", Chosen(28320) == "season2" && Chosen(28330) == "episode202");
  to(0);
  to(1);
  check("left: and it stays so", Chosen(28330) == "episode202");

  // The file of the window is read again.
  Move(28330, 30);
  to(0);
  Move(28330, 1);
  page.reads = true;
  page.OnMessage(init);
  Settle();
  check("left: read again, the season that is shown", Chosen(28320) == "season1" && Chosen(28330) == "episode12");
  to(1);
  check("left: read again, the others", Chosen(28330) == "episode231");
  to(0);
  check("left: read again, that one once more", Chosen(28330) == "episode12");
}

void Playing()
{
  Start();
  OpenPage(SERIES);
  Settle();
  Did();
  Press(28311);
  check("watch: goes on by itself", Did() == "select episode201 next");
  // It is watched, and the library tells.
  page.active = false;
  page.m_lastControlID = 28311;
  std::ranges::find(CVideoDatabase::episodes, 201, &CVideoDatabase::Video::id)->plays = 1;
  std::ranges::find(CVideoDatabase::episodes, 201, &CVideoDatabase::Video::id)->when = "2026-12-30";
  CGUIMessage init(GUI_MSG_WINDOW_INIT, 0, page.id);
  page.OnMessage(init);
  On(28301).waits = On(28330).waits = true;
  Settle();
  check("back from it: at the next one", Chosen(28330) == "episode202" && On(28301).items.at(0)->tag->m_iDbId == 202);
  Move(28330, 30);
  std::ranges::find(CVideoDatabase::episodes, 202, &CVideoDatabase::Video::id)->plays = 1;
  On(28301).waits = true;
  Settle();
  check("a change while one looks does not move it", On(28330).selected == 30);
  page.active = false;
  page.OnMessage(init);
  Settle();
  Move(28330, 20);
  std::ranges::find(CVideoDatabase::episodes, 203, &CVideoDatabase::Video::id)->plays = 1;
  On(28301).waits = true;
  Settle();
  check("back from nothing: nor after one moved", On(28330).selected == 20);

  Start();
  CVideoDatabase::episodes = {{41, 4, 1, 1, 1, false, "2026-12-01"}, {42, 4, 1, 2, 0, true, "2026-12-02"}, {43, 4, 1, 3, 0}};
  OpenPage(SHORT);
  Settle();
  Did();
  Press(28313);
  check("the season: all of it, from the one that was left", Did() == "play episode41 episode42 episode43 from episode42 resumed");
  for (auto& video : CVideoDatabase::episodes)
    video.plays = 1, video.half = false;
  On(28330).waits = true;
  Answer();
  Press(28313);
  check("the season: seen, from its first", Did() == "play episode41 episode42 episode43 from episode41");
  Press(28315);
  check("as a list", Did() == "window 10025 videodb://tvshows/titles/4/");
  page.active = true;
  Press(28316);
  check("the information", Did() == "information Series");
  page.focused = 28312;
  Press(28317);
  Settle();
  check("the trailer: that of the series, and then to watch it", Did() == "trailer of Series" && page.focused == 28311);
}

void People()
{
  Start();
  OpenPage(SAGA);
  check("collection: the button first", page.focused == 28311 && Is("Of") == "collection");
  Settle();
  check("collection: in its order, with what is left", Labels(28360) == Strings{"movie31", "movie32", "movie33"} && On(28300).items.at(0)->GetProperty("Page.Line").text == "[67680 3]" && On(28300).items[0]->GetProperty("Page.Left").text == "[67677 2]");
  check("collection: a picture until it has its own", On(28300).items.at(0)->GetArt("poster") == "movie31-poster.jpg");
  check("collection: what to watch", On(28301).items.at(0)->label == "movie32" && On(28301).items[0]->GetProperty("Continue.Why").text == "resume" && On(28301).items[0]->GetProperty("Page.Play").text == "[67674 movie32]");
  Did();
  Press(28313);
  check("collection: in order", Did() == "play movie31 movie32 movie33 from movie32 resumed");

  Start();
  OpenPage(ANA);
  check("person: the search has the focus until there is something", page.focused == 28314 && Is("Picture") == "face.jpg");
  Settle();
  check("person: what there is", Labels(28360).size() == 4 && page.focused == 28360 && Is("State") == "ready" && On(28300).items.at(0)->GetArt("thumb") == "ana.jpg" && On(28300).items[0]->GetProperty("Page.Left").text == "[67677 3]");
  Did();
  Press(28314);
  check("person: more of them", Did() == "search Ana");
  Start();
  OpenPage(Page{PageOf::PERSON, 0, "Nobody", {}});
  Settle();
  check("person: what there is not is not waited for", page.m_focus == 0);
  check("person: nothing here", Is("State") == "empty" && page.focused == 28314 && page.active && !On(28300).items.at(0)->properties.contains("Page.Line") && !On(28300).items[0]->properties.contains("Page.Left"));
  Start();
  OpenPage(ANA);
  Frame();
  page.OnAction(CAction(ACTION_MOVE_UP));
  Settle();
  check("person: who moved is let alone", page.focused == 28314);
}

void Back()
{
  Start();
  OpenPage(SERIES);
  Settle();
  Move(28330, 7);
  Move(28340, 1);
  Did();
  check("on: from a series to somebody", OpenPage(*On(28340).items.at(1)) && Is("Of") == "person" && Is("Name") == "Zoë & Co" && Did().empty());
  Frame(2);
  check("on: at its button while it is read", page.focused == 28314);
  Settle();
  page.OnAction(CAction(ACTION_MOVE_LEFT));
  OpenPage(SAGA);
  Settle();
  Move(28360, 2);
  const auto from = std::make_shared<CFileItem>("A film");
  OpenPage(ANA, from);
  Settle();
  check("on: and on", page.m_before.size() == 3 && Labels(28360).size() == 4 && page.focused == 28360);
  page.OnBack(0);
  check("back: where the information was open, it opens", Did() == "information A film" && Is("Of") == "collection");
  Settle();
  check("back: to the one it was at", page.focused == 28360 && Chosen(28360) == "movie33");
  page.OnBack(0);
  Settle();
  page.OnBack(0);
  Settle();
  check("back: to the series and its face", page.focused == 28340 && Is("Of") == "series" && On(28340).selected == 1);
  check("back: at its season and episode", Chosen(28320) == "season2" && Chosen(28330) == "episode208");
  page.OnBack(0);
  check("back: and out", !page.active && Did().empty());

  Start();
  OpenPage(ANA, from);
  Did();
  page.OnBack(0);
  check("back: to the information it came from", !page.active && Did() == "information A film");

  Start();
  for (int i = 1; i <= 20; ++i)
    OpenPage(Page{PageOf::PERSON, 0, "P" + std::to_string(i), {}});
  check("back: not for ever", page.m_before.size() == 16 && page.m_before.front().page.name == "P4");
}

// The file of the window is read again when it is opened, or while it is
void Shapes()
{
  auto& manager = CServiceBroker::GetGUI()->GetWindowManager();
  CGUIMessage init(GUI_MSG_WINDOW_INIT, 0, page.id);
  const auto again = [&]
  {
    page.reads = true;
    page.OnMessage(init);
    Settle();
  };
  Start();
  OpenPage(SERIES);
  Settle();
  Did();
  page.active = false;
  page.reads = true;
  manager.ActivateWindow(WINDOW_HADES_PAGE, {"videodb://movies/sets/9/"});
  Settle();
  check("shape: by its address", Did() == "window 10208 videodb://movies/sets/9/" && page.active && Is("Of") == "collection" && Labels(28360).size() == 3 &&
        page.focused == 28311);
  page.active = false;
  page.reads = true;
  OpenPage(SERIES);
  Settle();
  check("shape: from an item", Did() == "window 10208" && page.active && Is("Of") == "series" && Chosen(28330) == "episode201" && page.focused == 28311);

  // While it is open: the same place
  Move(28330, 7);
  again();
  check("shape: at the same episode", page.active && Chosen(28320) == "season2" && Chosen(28330) == "episode208" && page.focused == 28330 && Did().empty());
  Move(28320, 0);
  TestClock::at += std::chrono::milliseconds(10);
  Frame();
  TestClock::at += std::chrono::milliseconds(300);
  Settle();
  On(28330).selected = 2;
  again();
  check("shape: at the same season", Chosen(28320) == "season1" && Chosen(28330) == "episode13" && page.focused == 28320 && Labels(28330).size() == 3);
  Move(28340, 1);
  again();
  check("shape: at the same face", page.focused == 28340 && Chosen(28340) == "Zoë & Co");
  OpenPage(*On(28340).items.at(0));
  page.reads = true;
  page.OnMessage(init);
  Settle();
  check("shape: what was still coming", Is("Of") == "person" && page.focused == 28360 && page.m_before.size() == 1);
  page.OnBack(0);
  Settle();
  check("shape: and the way back", Is("Of") == "series" && page.focused == 28340);

  // Back from a film, that is where one can have changed it
  const auto of = [](int id) -> auto& { return *std::ranges::find(CVideoDatabase::episodes, id, &CVideoDatabase::Video::id); };
  Start();
  OpenPage(SERIES);
  Settle();
  Move(28330, 0);
  page.active = false;
  of(201).plays = 1;
  of(201).when = "2026-12-30";
  again();
  check("shape: back from an episode, at the next one", Chosen(28330) == "episode202");
  Move(28330, 30);
  page.active = false;
  again();
  check("shape: back from nothing, where one was", Chosen(28330) == "episode231");
  Move(28330, 1);
  page.active = false;
  of(202).plays = 1;
  of(202).when = "2026-12-31";
  again();
  check("shape: back from one that the user went to, at the next one", Chosen(28330) == "episode203");

  page.active = false;
  Did();
  state.profile = 8;
  again();
  check("shape: not for another profile", Is("Of").empty() && Labels(28330).empty() && !page.active);
  Start();
  OpenPage(SERIES);
  page.active = false;
  page.Read();
  CGUIMessage reset(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_WINDOW_RESET);
  page.OnMessage(reset);
  check("shape: gone with the profile", page.m_page.of == PageOf::NOTHING && !page.m_again && page.m_profile == -1);
}

void Others()
{
  Start();
  OpenPage(SERIES);
  Settle();
  Did();
  page.active = false;
  state.profile = 8;
  CGUIMessage init(GUI_MSG_WINDOW_INIT, 0, page.id);
  page.OnMessage(init);
  Frame();
  check("another profile: nothing of the one before", Labels(28330).empty() && Is("Name").empty() && Did() == "previous");

  Start();
  CServiceBroker::GetGUI()->GetWindowManager().ActivateWindow(WINDOW_HADES_PAGE, {"videodb://movies/sets/9/"});
  Settle();
  check("by its address, as a skin does", Is("Of") == "collection" && Labels(28360).size() == 3);
  Did();
  page.active = false;
  CServiceBroker::GetGUI()->GetWindowManager().ActivateWindow(WINDOW_HADES_PAGE, {"videodb://movies/sets/9/"});
  check("by its address again: from its beginning", Labels(28360).empty() && Is("State") == "loading");
  Settle();
  Did();
  page.active = false;
  CServiceBroker::GetGUI()->GetWindowManager().ActivateWindow(WINDOW_HADES_PAGE, {"videodb://movies/titles/4/"});
  Frame();
  check("an address that has no page: not the one before", Labels(28360).empty() && Is("Name").empty() && Did().ends_with("previous"));
  CServiceBroker::GetGUI()->GetWindowManager().ActivateWindow(WINDOW_HADES_PAGE, {"videodb://movies/sets/9/"});
  Settle();
  page.active = false;
  CGUIMessage reset(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_WINDOW_RESET);
  page.OnMessage(reset);
  check("the skin goes: so does what it had", Labels(28360).empty() && page.m_page.of == PageOf::NOTHING);

  Start();
  CVideoDatabase::fails = true;
  OpenPage(SERIES);
  Settle();
  check("what to watch is not known: the seasons still are", Labels(28320).size() == 3 && Chosen(28320) == "season1" && Chosen(28330) == "episode11");
  Press(28311);
  check("and the button does nothing", Did() == "window 10208");
}
} // namespace

int main()
{
  for (const auto run : {Numbers, Addresses, Opening, Seasons, Playing, People, Back, Shapes, Others})
    run();
  std::printf("Page failures: %d/%d\n", failures, checks);
  return failures ? 1 : 0;
}
