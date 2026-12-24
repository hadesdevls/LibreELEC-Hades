// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Which view a folder opens with and which of its items is selected: the code of CGUIViewControl, CGUIMediaWindow and
// CGUIWindowVideoNav (views_gen.py) with the skin that asks for it and with one that doesn't, as Estuary.

#include <algorithm>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

enum VIEW_TYPE
{
  VIEW_TYPE_NONE = 0,
  VIEW_TYPE_LIST,
  VIEW_TYPE_ICON,
  VIEW_TYPE_BIG_LIST,
  VIEW_TYPE_BIG_ICON,
  VIEW_TYPE_WIDE,
  VIEW_TYPE_BIG_WIDE,
  VIEW_TYPE_WRAP,
  VIEW_TYPE_BIG_WRAP,
  VIEW_TYPE_INFO,
  VIEW_TYPE_BIG_INFO
};
enum
{
  GUI_MSG_LABEL_RESET,
  GUI_MSG_SETFOCUS
};

struct CGUIMessage
{
  CGUIMessage(int, int, int, int = 0, int = 0) {}
};

struct Condition
{
  std::function<bool()> met;
  bool Get(int) const { return met(); }
};

class CGUIControl
{
public:
  virtual ~CGUIControl() = default;
  explicit CGUIControl(int id) : m_id(id) {}
  int GetID() const { return m_id; }
  void SetVisible(bool visible) { m_visible = visible; }
  bool HasFocus() const { return false; }
  void OnMessage(CGUIMessage&) {}
  int m_id;
  bool m_visible{false};
};

class IGUIContainer : public CGUIControl
{
public:
  IGUIContainer(int id, VIEW_TYPE type, std::function<bool()> wanted = {})
    : CGUIControl(id), m_type(type), m_wanted(wanted ? std::make_shared<Condition>(wanted) : nullptr)
  {
  }
  VIEW_TYPE GetType() const { return m_type; }
  std::string GetLabel() const { return {}; }
  const std::shared_ptr<Condition>& GetDefaultCondition() const { return m_wanted; }
  VIEW_TYPE m_type;
  std::shared_ptr<Condition> m_wanted;
};

struct Manager
{
  void SendMessage(CGUIMessage&, int) {}
};
struct Gui
{
  Manager manager;
  Manager& GetWindowManager() { return manager; }
};
struct CServiceBroker
{
  static Gui* GetGUI()
  {
    static Gui gui;
    return &gui;
  }
};

class CGUIViewControl
{
public:
  using ciViews = std::vector<CGUIControl*>::const_iterator;
  void SetCurrentView(int viewMode, bool bRefresh = false);
  int GetView(VIEW_TYPE type, int id) const;
  int GetDefaultView() const;
  void UpdateViewVisibility()
  {
    m_visibleViews.clear();
    for (auto* view : m_allViews)
      if (!m_hidden.contains(view->GetID()))
        m_visibleViews.push_back(view);
  }
  void UpdateContents(const CGUIControl*, int) {}
  void UpdateViewAsControl(const std::string&) {}
  int GetSelectedItem(const CGUIControl*) const { return m_item; }
  int GetSelectedItem() const { return m_item; }
  void SetSelectedItem(int item) { m_item = item; }
  int Shown() const { return m_visibleViews.at(m_currentView)->GetID(); }

  std::vector<CGUIControl*> m_allViews, m_visibleViews;
  std::map<int, bool> m_hidden;
  int m_currentView{-1};
  int m_parentWindow{10025};
  int m_item{0};
};

struct CFileItem
{
  std::string path;
  bool parent{false};
  bool IsParentFolder() const { return parent; }
};
using CFileItemPtr = std::shared_ptr<CFileItem>;

struct CFileItemList
{
  std::string path;
  std::vector<CFileItemPtr> items;
  std::string GetPath() const { return path; }
  int Size() const { return static_cast<int>(items.size()); }
  CFileItemPtr Get(int i) const { return items.at(i); }
};

struct History
{
  std::map<std::string, std::pair<std::string, int>> items;
  std::string GetSelectedItem(const std::string& path) const
  {
    const auto it = items.find(path);
    return it == items.end() ? "" : it->second.first;
  }
  int GetSelectedItemIndex(const std::string& path) const
  {
    const auto it = items.find(path);
    return it == items.end() ? -1 : it->second.second;
  }
};

class CGUIMediaWindow
{
public:
  void RestoreSelectedItemFromHistory();
  int GetFirstItemIndex() const;
  void GetDirectoryHistoryString(const CFileItem* item, std::string& history) const { history = item->path; }
  std::unique_ptr<CFileItemList> m_vecItems = std::make_unique<CFileItemList>();
  CGUIViewControl m_viewControl;
  History m_history;
  bool m_skipParentItem{false};
  bool m_isFirstEntry{false};
};

enum class NodeType
{
  NONE,
  SEASONS,
  EPISODES,
  MOVIE_ASSETS,
  MOVIE_ASSETS_VERSIONS,
  TITLE_MOVIES
};
enum class SelectFirstUnwatchedItem
{
  NEVER,
  ON_FIRST_ENTRY,
  ALWAYS
};
enum class IncludeAllSeasonsAndSpecials
{
  NEITHER,
  BOTH,
  ALL_SEASONS,
  SPECIALS
};
namespace VIDEO
{
bool IsVideoDb(const CFileItemList& items)
{
  return items.path.starts_with("videodb://");
}
} // namespace VIDEO
NodeType node = NodeType::TITLE_MOVIES;
struct CVideoDatabaseDirectory
{
  static NodeType GetDirectoryChildType(const std::string&) { return node; }
};

class CGUIWindowVideoNav : public CGUIMediaWindow
{
public:
  void SelectDefaultItem();
  SelectFirstUnwatchedItem GetSettingSelectFirstUnwatchedItem() const { return m_unwatched; }
  IncludeAllSeasonsAndSpecials GetSettingIncludeAllSeasonsAndSpecials() const
  {
    return IncludeAllSeasonsAndSpecials::NEITHER;
  }
  int GetFirstUnwatchedItemIndex(bool, bool) const { return m_firstUnwatched; }
  int GetFirstSelectedItemIndex() const { return m_firstAsset; }
  SelectFirstUnwatchedItem m_unwatched{SelectFirstUnwatchedItem::NEVER};
  int m_firstUnwatched{0};
  int m_firstAsset{0};
};

#include "views.inc"

namespace
{
int failures = 0;
int checks = 0;

void Check(bool good, const std::string& what)
{
  ++checks;
  failures += !good;
  std::cout << (good ? "ok: " : "FAIL: ") << what << '\n';
}

void Views()
{
  std::string content;
  const auto covers = [&] { return content == "movies" || content == "tvshows"; };
  IGUIContainer list(50, VIEW_TYPE_LIST), poster(51, VIEW_TYPE_WRAP), wall(500, VIEW_TYPE_ICON, covers),
      photos(53, VIEW_TYPE_WIDE, [&] { return content == "movies" || content == "images"; });
  const auto open = [&](CGUIViewControl& views, const std::string& what, VIEW_TYPE type, int id)
  {
    content = what;
    views.SetCurrentView((static_cast<int>(type) << 16) | id);
    return views.Shown();
  };
  {
    CGUIViewControl views;
    views.m_allViews = {&list, &poster, &wall, &photos};
    Check(open(views, "movies", VIEW_TYPE_LIST, 0) == 500, "nobody has chosen: the view that the skin wants");
    Check(open(views, "movies", VIEW_TYPE_NONE, 0) == 500, "also where Kodi asks for any view");
    Check(open(views, "files", VIEW_TYPE_LIST, 0) == 50, "another content: the first list, as always");
    Check(open(views, "images", VIEW_TYPE_LIST, 0) == 53, "each content has its own");
    Check(open(views, "movies", VIEW_TYPE_LIST, 50) == 50 && open(views, "movies", VIEW_TYPE_WRAP, 51) == 51,
          "the view that a person has chosen stays");
    Check(open(views, "movies", VIEW_TYPE_LIST, 77) == 50, "one that is gone gives its type, not the default");
    views.m_hidden = {{500, true}};
    Check(open(views, "movies", VIEW_TYPE_LIST, 0) == 53, "a view that isn't there can't be the default");
    views.m_hidden = {{500, true}, {53, true}};
    Check(open(views, "movies", VIEW_TYPE_LIST, 0) == 50, "and with none of them, the list");
    Check(list.m_visible && !poster.m_visible, "only the view that is shown is visible");
  }
  {
    IGUIContainer icons(52, VIEW_TYPE_ICON);
    CGUIViewControl views;
    views.m_allViews = {&poster, &icons, &list};
    Check(open(views, "movies", VIEW_TYPE_LIST, 0) == 50 && open(views, "movies", VIEW_TYPE_NONE, 0) == 51 &&
              open(views, "movies", VIEW_TYPE_BIG_ICON, 0) == 52,
          "a skin that says nothing opens what it opened");
  }
}

void Items()
{
  const auto item = [](const std::string& path, bool parent = false)
  { return std::make_shared<CFileItem>(path, parent); };
  const auto enter = [&](bool skip, std::vector<CFileItemPtr> items, const std::string& selected = "", int index = -1)
  {
    CGUIMediaWindow window;
    window.m_skipParentItem = skip;
    window.m_vecItems->path = "/films/";
    window.m_vecItems->items = std::move(items);
    window.m_viewControl.m_item = 7;
    if (index >= 0)
      window.m_history.items["/films/"] = {selected, index};
    window.RestoreSelectedItemFromHistory();
    return window.m_viewControl.m_item;
  };
  const std::vector<CFileItemPtr> films{item("/", true), item("/films/a/"), item("/films/b/")};
  Check(enter(true, films) == 1, "a folder opens on its first real item");
  Check(enter(false, films) == 0, "in a skin that doesn't ask, on its first one");
  Check(enter(true, {item("/films/a/"), item("/films/b/")}) == 0, "without a way back, on the first one");
  Check(enter(true, {item("/", true)}) == 0, "an empty folder, on the way back");
  Check(enter(true, {}) == 0, "and one without anything, on nothing");
  Check(enter(true, films, "/films/b/", 2) == 2, "what was selected in it is selected again");
  Check(enter(true, films, "/", 0) == 0, "also the way back");
  Check(enter(true, films, "/films/gone/", 2) == 2, "what is gone leaves its place selected");
  // the parent of a folder opened by itself: its way back is where one was, a folder of this list
  const std::vector<CFileItemPtr> above{item("/films/b/", true), item("/films/a/"), item("/films/b/")};
  Check(enter(true, above, "/films/b/", 0) == 2, "the folder that one comes from, not the way back to it");
  Check(enter(false, above, "/films/b/", 0) == 0, "for a skin that asks: any other, as always");
}

void Episodes()
{
  const auto enter = [](bool skip, NodeType type, SelectFirstUnwatchedItem setting, int unwatched, int before = -1)
  {
    CGUIWindowVideoNav window;
    node = type;
    window.m_skipParentItem = skip;
    window.m_unwatched = setting;
    window.m_firstUnwatched = unwatched;
    window.m_firstAsset = 2;
    window.m_vecItems->path = "videodb://tvshows/titles/1/1/";
    window.m_vecItems->items = {std::make_shared<CFileItem>("videodb://tvshows/titles/1/", true)};
    for (int i = 1; i <= 4; ++i)
      window.m_vecItems->items.push_back(
          std::make_shared<CFileItem>("videodb://tvshows/titles/1/1/" + std::to_string(i)));
    if (before >= 0)
      window.m_history.items[window.m_vecItems->path] = {window.m_vecItems->items[before]->path, before};
    window.RestoreSelectedItemFromHistory();
    window.SelectDefaultItem();
    return window.m_viewControl.m_item;
  };
  using enum SelectFirstUnwatchedItem;
  for (const bool skip : {true, false})
  {
    const std::string skin = skip ? "" : ", in Estuary";
    const int first = skip ? 1 : 0;
    Check(enter(skip, NodeType::EPISODES, ON_FIRST_ENTRY, 3) == 3, "the first unwatched episode is selected" + skin);
    Check(enter(skip, NodeType::SEASONS, ON_FIRST_ENTRY, 2) == 2, "and the first season" + skin);
    Check(enter(skip, NodeType::EPISODES, ON_FIRST_ENTRY, 3, 2) == 2, "not on the way back to another one" + skin);
    Check(enter(skip, NodeType::EPISODES, ALWAYS, 3, 2) == 3, "unless it is always wanted" + skin);
    Check(enter(skip, NodeType::EPISODES, ALWAYS, 0) == first, "all of them seen: as any other folder" + skin);
    Check(enter(skip, NodeType::EPISODES, NEVER, 3) == first, "where it is not wanted, too" + skin);
    Check(enter(skip, NodeType::MOVIE_ASSETS_VERSIONS, NEVER, 0) == 2, "the version that is chosen" + skin);
    Check(enter(skip, NodeType::MOVIE_ASSETS_VERSIONS, NEVER, 0, 3) == 3, "or the one that was selected" + skin);
  }
}
} // namespace

int main()
{
  Views();
  Items();
  Episodes();
  if (failures)
    std::cout << "NOT ALL PASSED: " << failures << " of " << checks << " failed\n";
  else
    std::cout << "ALL PASSED: " << checks << " of " << checks << '\n';
  return failures ? 1 : 0;
}
