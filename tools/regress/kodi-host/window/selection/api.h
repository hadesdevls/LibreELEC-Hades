// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Host fixture. No player, filesystem access, GUI server, profile files or network.
#include <algorithm>
#include <climits>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <set>
#include <vector>
#include "DirectoryHistory.h"
using std::string;
using std::vector;
using ScraperPtr = int;
enum
{
  GUI_MSG_ITEM_SELECTED = 1,
  GUI_MSG_ITEM_SELECT,
  GUI_MSG_LABEL_RESET,
  GUI_MSG_WINDOW_RESET,
  LOGWARNING,
  LOGDEBUG,
  LOGERROR,
  STARTOFFSET_RESUME = -1
};
struct StringUtils
{
  inline static const string Empty;
  static bool StartsWith(const string& s, const string& prefix) { return s.starts_with(prefix); }
  static void ToLower(string& s)
  {
    for (char& c : s)
      if (c >= 'A' && c <= 'Z')
        c = char(c + 'a' - 'A');
  }
  static string Format(const char*, int a, int b) { return std::to_string(a) + std::to_string(b); }
};
struct URIUtils
{
  static void RemoveSlashAtEnd(string& x)
  {
    if (!x.empty() && x.back() == '/')
      x.pop_back();
  }
  static void AddSlashAtEnd(string& x)
  {
    if (!x.ends_with('/'))
      x += '/';
  }
  static bool PathEquals(string a, string b, bool ignoreSlash = false)
  {
    if (ignoreSlash)
    {
      RemoveSlashAtEnd(a);
      RemoveSlashAtEnd(b);
    }
    return a == b;
  }
  static bool IsProtocol(const string& path, const string& type) { return path.starts_with(type + "://"); }
};
struct CURL
{
  string path;
  explicit CURL(const string& x) : path(x) {}
  bool operator==(const CURL&) const = default;
  bool HasOption(const string& s) const { return path.find("?" + s + "=") != string::npos; }
  string GetRedacted() const { return ""; }
};
struct CLog
{
  template<typename... A>
  static void Log(int, const char*, const A&...)
  {
  }
  template<typename... A>
  static void LogF(int, const char*, const A&...)
  {
    throw std::logic_error("bad result");
  }
};
enum class SourceType
{
  OPTICAL_DISC,
  OTHER
};
struct CVideoInfoTag
{
  string m_strFileNameAndPath;
  int m_iSeason{1}, m_iEpisode{1}, m_iSpecialSortSeason{-1}, m_iSpecialSortEpisode{-1}, watched{};
  int GetPlayCount() const { return watched; }
};
struct CFileItem
{
  string path, label;
  CVideoInfoTag tag;
  int score = 0;
  bool parent = false;
  const string& GetPath() const { return path; }
  const string& GetLabel() const { return label; }
  bool IsParentFolder() const { return parent; }
  bool IsShareOrDrive() const { return false; }
  SourceType GetDriveType() const { return SourceType::OTHER; }
  int origin = 0, end = 0;
  int GetStartOffset() const { return origin; }
  int GetEndOffset() const { return end; }
  bool HasVideoInfoTag() const { return !parent; }
  CVideoInfoTag* GetVideoInfoTag() { return &tag; }
};
using CFileItemPtr = std::shared_ptr<CFileItem>;
struct CFileItemList
{
  string path, content;
  vector<CFileItemPtr> items;
  const string& GetPath() const { return path; }
  const string& GetContent() const { return content; }
  void Remove(int idx) { items.erase(items.begin() + idx); }
  int Size() const { return static_cast<int>(items.size()); }
  int GetObjectCount() const { return Size() - (Size() > 0 && items.front()->IsParentFolder() ? 1 : 0); }
  bool IsEmpty() const { return items.empty(); }
  void Clear() { items.clear(); }
  void SetPath(const string& value) { path = value; }
  CFileItemPtr Get(int idx) const { return idx >= 0 && idx < Size() ? items.at(idx) : nullptr; }
  CFileItemPtr operator[](int idx) const { return Get(idx); }
};
// What an add-on last listed is for the rows of Home, which this test does not have
namespace KODI::HOME
{
inline void Listed(const string&, int)
{
}
} // namespace KODI::HOME
struct CGUIMessage
{
  int action, value;
  CGUIMessage(int key, int, int, int val = 0) : action(key), value(val) {}
  int GetParam1() const { return value; }
};
struct CGUIControl
{
  int GetID() const { return 50; }
};
struct TestGUI
{
  int row = 0, reads = 0, writes = 0;
  TestGUI& GetWindowManager() { return *this; }
  void SendMessage(CGUIMessage& msg, int)
  {
    if (msg.action == GUI_MSG_ITEM_SELECTED)
    {
      ++reads;
      msg.value = row;
    }
    else if (msg.action == GUI_MSG_ITEM_SELECT)
    {
      ++writes;
      row = msg.value;
    }
    else if (msg.action == GUI_MSG_LABEL_RESET)
    {
      row = 0;
    }
    else
      throw std::logic_error("unknown message");
  }
} gui;
struct CServiceBroker
{
  static TestGUI* GetGUI() { return &gui; }
};
struct CGUIViewControl
{
  int m_parentWindow = 10025, m_currentView = 0;
  CGUIControl list;
  vector<CGUIControl*> m_visibleViews{&list};
  CFileItemList* m_fileItems = nullptr;
  int GetSelectedItem(const CGUIControl*) const;
  int GetSelectedItem() const;
  string GetSelectedItemPath() const;
  void SetSelectedItem(int);
  void SetSelectedItem(const string&);
  void Clear();
};
struct CGUIWindow
{
  int previous = 0;
  void SaveControlStates() { previous = gui.row; }
  void RestoreControlStates() { gui.row = previous; }
};
struct CGUIMediaWindow : CGUIWindow
{
  struct Pending
  {
    bool items = false;
    string path;
  };
  std::shared_ptr<Pending> m_videoShare;
  CFileItemList first, second;
  CFileItemList* m_vecItems = &first;
  CFileItemList* m_unfilteredItems = &second;
  CGUIViewControl m_viewControl;
  CDirectoryHistory m_history;
#include "generation.h"
  bool m_listingCancelled = false, active = true;
  int listings = 0, cacheDrops = 0;
  string m_strFilterPath, m_libraryFilterNodePath, m_libraryFilterDbPath;
  std::function<bool(const string&, CFileItemList&)> listing;
  CGUIMediaWindow()
  {
    gui = {};
    m_viewControl.m_fileItems = m_vecItems;
  }
  bool IsActive() const { return active; }
  bool CanContainFilter(const string& s) const { return s.starts_with("videodb://"); }
  static string RemoveParameterFromPath(const string& p, const string&)
  {
    return p.substr(0, p.find("?filter="));
  }
  string GetRootPath() const { return "root://"; }
  void RemoveDiscCache(const string&) { ++cacheDrops; }
  bool GetDirectory(const string& path, CFileItemList& output)
  {
    ++listings;
    return listing(path, output);
  }
  struct Property
  {
    string asString() const { return {}; }
  };
  Property GetProperty(const string&) const { return {}; }
  void OnFilterItems(const string&)
  {
    // Fixture listing order is already sorted. Reset the view as if rebound.
    gui.row = 0;
  }
  void UpdateButtons() {}
  int windowID = 10025;
  int GetID() const { return windowID; }
  bool ResetForProfile(CGUIMessage&);
  void GetDirectoryHistoryString(const CFileItem*, string&) const;
  void SaveSelectedItemInHistory();
  void RestoreSelectedItemFromHistory();
  int GetFirstItemIndex() const;
  void SaveControlStates();
  void RestoreControlStates();
  void ClearFileItems();
  virtual bool Update(const string&, bool = true);
  bool Refresh(bool = false);
};
struct CGUIWindowVideoBase : CGUIMediaWindow
{
  struct Loader
  {
    bool active = false;
    bool IsLoading() const { return active; }
    void StopThread() { active = false; }
    void Load(const CFileItemList&) { active = true; }
  } m_thumbLoader;
  bool m_restartThumbLoader = false;
  enum class ShowInfoResult
  {
    RESULT_ERROR,
    RESULT_OK_NOT_UPDATED,
    RESULT_OK_UPDATED,
    RESULT_OK_ART_UPDATED,
    RESULT_OK_INFO_REFRESHED
  };
  ShowInfoResult nextResult = ShowInfoResult::RESULT_OK_UPDATED;
  bool targeted = false;
  int singleCalls = 0;
  std::function<void()> dialogChange;
  ShowInfoResult ShowInfo(const CFileItemPtr& row, int, CFileItemPtr& out)
  {
    out = row;
    if (dialogChange)
      dialogChange();
    return nextResult;
  }
  bool UpdateMovieListItem(
      const string&, const string&, const CFileItem&, bool, const CVideoInfoTag*)
  {
    ++singleCalls;
    return targeted;
  }
  void StopVideoLoader();
  // No update waits for the loader in these folders.
  void ApplyVideoUpdates() {}
  bool ShowInfoAndRefresh(const CFileItemPtr&, const ScraperPtr&, const string&);
  bool Update(const string&, bool = true) override;
};
enum class NodeType
{
  SEASONS,
  EPISODES,
  MOVIE_ASSETS,
  MOVIE_ASSETS_VERSIONS,
  TITLES
};
enum class SelectFirstUnwatchedItem
{
  NEVER,
  ALWAYS,
  ON_FIRST_ENTRY
};
enum class IncludeAllSeasonsAndSpecials
{
  BOTH,
  ALL_SEASONS,
  SPECIALS,
  NEITHER
};
namespace VIDEO
{
bool IsVideoDb(const CFileItemList& items)
{
  return items.GetPath().starts_with("videodb://");
}
} // namespace VIDEO
struct CVideoDatabaseDirectory
{
  static NodeType GetDirectoryChildType(const string& path)
  {
    if (path.starts_with("videodb://tvshows/titles/8/1/"))
      return NodeType::EPISODES;
    if (path.starts_with("videodb://tvshows/titles/8/"))
      return NodeType::SEASONS;
    if (path.starts_with("videodb://movies/assets/"))
      return NodeType::MOVIE_ASSETS;
    return NodeType::TITLES;
  }
};
struct CGUIWindowVideoNav : CGUIWindowVideoBase
{
  SelectFirstUnwatchedItem preference = SelectFirstUnwatchedItem::NEVER;
  SelectFirstUnwatchedItem GetSettingSelectFirstUnwatchedItem() const { return preference; }
  IncludeAllSeasonsAndSpecials GetSettingIncludeAllSeasonsAndSpecials() const
  {
    return IncludeAllSeasonsAndSpecials::NEITHER;
  }
  int GetFirstSelectedItemIndex() const { return m_vecItems->Size() > 1 ? 1 : 0; }
  int GetFirstUnwatchedItemIndex(bool, bool);
  void SelectDefaultItem();
  bool Update(const string&, bool = true) override;
  void OpenAgain(const string& folder)
  {
    active = true;
    m_vecItems->SetPath(folder);
    Refresh();
    RestoreControlStates();
    SelectDefaultItem();
  }
  void Leave()
  {
    SaveControlStates();
    active = false;
    ClearFileItems();
  }
};
