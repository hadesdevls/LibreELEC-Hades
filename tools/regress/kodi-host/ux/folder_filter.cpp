// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Drive Kodi's folder filtering and Back navigation without loading a provider.

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

using std::string;
using std::string_view;

// Only string options are expected. Fail on any request for files or services.
struct CVariant
{
  string value;
  bool empty() const { return value.empty(); }
  const string& asString() const { return value; }
  void operator=(const string& s) { value = s; }
  template<class T> requires std::is_arithmetic_v<T>
  void operator=(T) { std::abort(); }
};

#include "URL.h"
#include "filesystem/DirectoryHistory.h"

constexpr int LOGWARNING = 1;
struct CLog
{
  template<class... A>
  static void Log(A&&...) { std::abort(); }
};
constexpr int WINDOW_INVALID = -1, GUI_MSG_WINDOW_INIT = 1, GUI_MSG_RETURN_TO_VIDEO_SHARE = 2;
constexpr int GUI_MSG_LIST_MEDIA_DIRECTORY = 3, ACTION_NAV_BACK = 92, ACTION_PREVIOUS_MENU = 10;
constexpr int WINDOW_HOME = 10000, WINDOW_VIDEO_NAV = 10025, WINDOW_HADES_SEARCH = 10196;
struct CGUIMessage
{
  int type;
  int64_t first;
  int second;
  std::vector<string> args;
  CGUIMessage(int msg, int, int, int64_t from, int to = 0) : type(msg), first(from), second(to) {}
  int GetMessage() const { return type; }
  int GetParam1() const { return static_cast<int>(first); }
  int64_t GetParam1AsI64() const { return first; }
  int GetParam2() const { return second; }
  int GetNumStringParams() const { return static_cast<int>(args.size()); }
  const string& GetStringParam(int i) const
  {
    static const string empty;
    return i >= 0 && i < GetNumStringParams() ? args.at(i) : empty;
  }
};
struct CGUIWindow
{
  int exits{}, inits{};
  bool active{true};
  bool IsActive() const { return active; }
  bool OnBack(int) { ++exits; return true; }
  void OnInitWindow() { ++inits; }
};
struct App { bool stopping{}; bool IsStopping() const { return stopping; } } g_application;
std::optional<CGUIMessage> queued;
struct CServiceBroker
{
  static CServiceBroker* GetGUI() { static CServiceBroker gui; return &gui; }
  CServiceBroker& GetWindowManager() { return *this; }
  void SendThreadMessage(const CGUIMessage& msg, int)
  {
    assert(!queued && msg.GetMessage() == GUI_MSG_LIST_MEDIA_DIRECTORY &&
           msg.GetParam1AsI64() != 0 && msg.GetParam2() == 0 && msg.args.empty());
    queued = msg;
  }
  static bool IsAddonInterfaceUp() { return false; }
  static CServiceBroker GetFileExtensionProvider() { std::abort(); }
  bool EncodedHostName(const string&) { std::abort(); }
  static CServiceBroker GetResourcesComponent() { std::abort(); }
  CServiceBroker GetLocalizeStrings() { std::abort(); }
  string Get(int) { std::abort(); }
};
namespace XFILE
{
struct CDirectory { static bool WouldWait(const CURL&) { return false; } };
struct CFile
{
  static bool FileExists(const string&) { std::abort(); }
};
}
struct CGUIDialogKaiToast
{
  enum { Info };
  static void QueueNotification(int, const string&, const string&) { std::abort(); }
};
struct StringUtils
{
#include "strings.inc"
  static std::vector<string> Split(string_view, string_view, unsigned = 0);
  static bool IsNaturalNumber(string_view) noexcept;
  static size_t FindWords(string_view, string_view) noexcept;
  // Labels used by this fixture are ASCII.
  static int IsUTF8Letter(string_view::const_iterator it, string_view::const_iterator end)
  {
    return it != end && isasciiletter(*it) ? 1 : 0;
  }
  static void WordToDigits(string&) { std::abort(); }
  static void ToLower(string& s) { std::ranges::transform(s, s.begin(), ToLowerAscii); }
  static void TrimLeft(string& s) { s.erase(0, s.find_first_not_of(" \t")); }
  static void Trim(string& s)
  {
    TrimLeft(s);
    s.erase(s.find_last_not_of(" \t") + 1);
  }
  static bool StartsWithNoCase(string_view s, string_view prefix)
  {
    return s.size() >= prefix.size() &&
           std::ranges::equal(s.substr(0, prefix.size()), prefix, {}, ToLowerAscii, ToLowerAscii);
  }
  static bool StartsWith(string_view s, string_view prefix) { return s.starts_with(prefix); }
  static bool EqualsNoCase(string_view a, string_view b)
  {
    return a.size() == b.size() && StartsWithNoCase(a, b);
  }
  static bool EndsWith(string_view s, string_view suffix) { return s.ends_with(suffix); }
  static void Replace(string& s, char a, char b) { std::ranges::replace(s, a, b); }
  static string Format(string_view format, const string& a, const string& b)
  {
    assert(format == "{}/{}");
    return a + '/' + b;
  }
  static string Format(string_view, int) { std::abort(); }
};
struct CUtil
{
  static string ValidatePath(string, bool = false);
};
struct URIUtils
{
#include "encoding.inc"
  static string URLDecode(string_view);
  static string URLEncode(string_view, string_view = RFC1738);
  static bool IsURL(string_view);
  static bool IsDOSPath(const string&);
  static bool IsAbsolutePOSIXPath(const string&);
  static bool IsPVRGuideItem(const string&) { return false; }
  static bool IsVideoDb(const string&);
  static bool IsPlugin(const string&);
  static bool IsRemote(const string&) { return false; }
  static bool IsProtocol(const string&, const string&);
  static bool HasSlashAtEnd(string_view, bool = false);
  static void RemoveSlashAtEnd(string&);
  static bool PathEquals(string, string, bool = false, bool = false);
};

#include "url.inc"

struct CFileItem
{
  explicit CFileItem(string label) : name(std::move(label)) {}
  const CURL& GetURL() const;
  const CURL& GetCachedURL(CURL&, std::atomic_bool&, const string&) const;
  bool IsPlugin() const;
  void SetPath(string);
  const string& GetPath() const { return m_strPath; }
  const string& GetLabel() const { return name; }
  bool IsParentFolder() const { return name == ".."; }
  bool IsFolder() const { return folder; }
  void SetFolder(bool value) { folder = value; }
  void SetIsShareOrDrive(bool) {}
  string name, m_strPath;
  bool folder{false};
  mutable std::mutex m_urlMutex;
  mutable CURL m_urlPath;
  mutable std::atomic_bool m_urlPathValid{false};
};
using CFileItemPtr = std::shared_ptr<CFileItem>;
constexpr auto PROPERTY_PATH_DB = "path.db";

struct CFileItemList
{
  explicit CFileItemList(string url = {}) : path(std::move(url)) {}
  void Copy(const CFileItemList& list, bool copy)
  {
    assert(!copy);
    path = list.path;
    db = list.db;
  }
  // Append in Kodi shares the items with the unfiltered list.
  void Append(const CFileItemList& list)
  {
    rows.insert(rows.end(), list.rows.begin(), list.rows.end());
  }
  void Add(CFileItemPtr item) { rows.push_back(std::move(item)); }
  void AddFront(CFileItemPtr item, int pos) { rows.insert(rows.begin() + pos, std::move(item)); }
  CFileItemPtr Get(int i) const { return rows.at(i); }
  CFileItemPtr operator[](int i) const { return Get(i); }
  const string& GetPath() const { return path; }
  void SetPath(const string& s) { path = s; }
  void RemoveDiscCache(int) { ++discards; }
  int discards{};
  bool HasProperty(const string&) const { return !db.empty(); }
  CVariant GetProperty(const string&) const { return {db}; }
  int Size() const { return static_cast<int>(rows.size()); }
  int GetObjectCount() const { return Size() - (!IsEmpty() && Get(0)->IsParentFolder()); }
  bool IsVirtualDirectoryRoot() const { return path.empty(); }
  bool IsEmpty() const { return rows.empty(); }
  void ClearItems() { rows.clear(); }
  void ClearSortState() {}
  string path, db;
  std::vector<CFileItemPtr> rows;
};
struct CGUIViewControl
{
  void Clear() { selected = -1; }
  void SetItems(CFileItemList& items) { m_fileItems = &items; }
  void SetSelectedItem(const string&);
  void SetSelectedItem(int i) { selected = i; }
  int GetSelectedItem() const { return before; }
  int before{0}, selected{-1};
  CFileItemList* m_fileItems{nullptr};
};

struct CGUIMediaWindow : CGUIWindow
{
  bool Init(const CGUIMessage&);
  bool OnBack(int);
  void OnInitWindow();
  string GetStartFolder(const string&);
  void SetHistoryForPath(const string&) { ++resets; }
  int GetID() const { return WINDOW_VIDEO_NAV; }
  bool WaitForNetwork() { std::abort(); }
  int visibility{}, restores{};
  bool closeOnUpdate{};
  void SetInitialVisibility() { ++visibility; }
  void RestoreControlStates() { ++restores; }
#include "opening.inc"
  struct Share { int id{}; };
  std::optional<Share> m_videoShare;
  string m_startDirectory, m_libraryFilterNodePath, m_libraryFilterDbPath;
  bool m_backgroundLoad{};
  int resets{};
  virtual ~CGUIMediaWindow() = default;
  virtual bool CanContainFilter(const string&) const = 0;
  void UpdateFilterPath(const string&, const CFileItemList&, bool);
  bool GetFilteredItems(const string&, CFileItemList&);
  void OnFilterItems(const string&);
  bool GoParentFolder();
  bool Refresh(bool clear = false);
  void RemoveDiscCache(const string&) { std::abort(); }
  string GetRootPath() const { return {}; }
  void SetProperty(const string& key, const string& value)
  {
    assert(key == "filter");
    text = value;
  }
  void GetGroupedItems(CFileItemList&) {}
  void FormatAndSort(CFileItemList&) {}
  // A simulated playlist query returns all rows and the chosen database filter path.
  bool GetAdvanceFilteredItems(CFileItemList& items)
  {
    assert(!dbResult.empty());
    items.db = dbResult;
    return true;
  }
  // Supply the requested directory in memory, keeping Kodi's filter and history order.
  bool Update(const string& path, bool updateFilterPath)
  {
    opened.push_back(path);
    if (closeOnUpdate)
      active = false;
    m_vecItems->path = path;
    UpdateFilterPath(path, *m_vecItems, updateFilterPath);
    m_history.AddPath(path, m_strFilterPath);
    return true;
  }
  CFileItemPtr Add(const string& name, const string& url, bool folder = true)
  {
    auto item = std::make_shared<CFileItem>(name);
    item->SetFolder(folder);
    item->SetPath(url);
    m_unfilteredItems->Add(item);
    return item;
  }
  struct Filter
  {
    bool LoadFromJson(const string& s) { return !(value = s).empty(); }
    void Reset() { value.clear(); }
    bool IsEmpty() const { return value.empty(); }
    string value;
  } m_filter;
  CFileItemList items, original;
  CFileItemList *m_vecItems{&items}, *m_unfilteredItems{&original};
  CDirectoryHistory m_history;
  CGUIViewControl m_viewControl;
  bool m_canFilterAdvanced{false}, m_listingCancelled{false};
  string m_strFilterPath, text, dbResult;
  std::vector<string> opened;
};
struct CGUIWindowVideoBase : CGUIMediaWindow
{
  bool CanContainFilter(const string&) const override;
};
struct CGUIWindowMusicBase : CGUIMediaWindow
{
  bool CanContainFilter(const string&) const override;
};

#include "media.inc"

int checks{}, errors{};
void Check(bool ok, const string& label, const string& actual = {})
{
  ++checks;
  if (!ok)
  {
    ++errors;
    std::cout << "FAIL " << label << " got [" << actual << "]\n";
  }
}

const string root = "plugin://plugin.video.example/";
const string own = root + "one/?filter=mine";
const string repeated = root + "two/?facet=red&facet=green";
const string literal = "PLuGin://plugin.video.example/find/?z=$INFO[Player.Title],A&empty=&q=a+b%2FC";

void Listing(const string& path)
{
  CGUIWindowVideoBase w;
  w.Update(path, true);
  auto first = w.Add("Blue", own);
  auto second = w.Add("Blue Sky", repeated);
  auto third = w.Add("Blue Moon", literal);
  auto video = w.Add("Green", own, false);
  auto library = w.Add("Blue Star", "videodb://movies/titles/?filter=local");
  for (const string text : {"", " Blue", "missing", ""})
  {
    const string step = path + " [" + text + "]";
    w.OnFilterItems(text);
    Check(first->GetPath() == own, step + " provider filter", first->GetPath());
    Check(second->GetPath() == repeated, step + " repeated key", second->GetPath());
    Check(third->GetPath() == literal, step + " literal bytes", third->GetPath());
    Check(video->GetPath() == own, step + " non-folder", video->GetPath());
    Check(library->GetPath() == "videodb://movies/titles/?filter=local",
          step + " library link", library->GetPath());
    Check(w.text == text && w.opened.size() == 1, step + " no extra open");
    if (text == "missing")
      Check(w.items.Size() == 1 && w.items[0]->IsParentFolder(), step + " parent fallback");
    else
      Check(w.items.Size() == (text.empty() ? 5 : 4) && w.items[0] == first &&
                w.items[1] == second && w.items[2] == third && w.m_viewControl.selected == 0,
            step + " text filter and selection");
  }
}

template<class Window>
void Library(const string& db)
{
  Window w;
  w.Update(db, true);
  Check(w.CanContainFilter(db) && !w.CanContainFilter(own), db + " filter ownership");
  w.m_canFilterAdvanced = true;
  const string child = db + "1/";
  auto target = w.Add("Album", child + "?id=3");
  auto provider = w.Add("Provider", own);
  const string movie = child + "?filter=original";
  auto file = w.Add("Track", movie, false);
  for (int selected : {1, 0})
  {
    w.m_viewControl.before = selected;
    for (bool apply : {true, false})
    {
      const string step = db + (apply ? " set " : " clear ") + std::to_string(selected);
      w.dbResult = db + (apply ? "?filter=%7b%7d" : "");
      w.OnFilterItems("");
      Check(target->GetPath() == child + (apply ? "?filter=%7b%7d&id=3" : "?id=3"),
            step + " database folder", target->GetPath());
      Check(provider->GetPath() == own, step + " provider filter", provider->GetPath());
      Check(file->GetPath() == movie, step + " non-folder", file->GetPath());
      Check(w.m_viewControl.selected == selected, step + " selection",
            std::to_string(w.m_viewControl.selected));
    }
  }
}

template<class Window>
void Back(const string& parent, const string& child, bool database, bool clearFirst)
{
  Window w;
  w.Add("Item", own, false);
  w.items.Append(w.original);
  w.Update(parent, true);
  w.Update(child, true);
  if (database)
  {
    w.m_strFilterPath = child + "?filter=%7b%7d";
    w.m_history.AddPath(child, w.m_strFilterPath);
  }
  w.opened.clear();
  const string step = child + " Back to " + parent;
  if (clearFirst)
  {
    Check(w.GoParentFolder() && w.opened == std::vector<string>{child} &&
              w.m_strFilterPath == child,
          step + " clear local filter first", w.items.path);
    w.opened.clear();
  }
  Check(w.GoParentFolder() && w.opened == std::vector<string>{parent} &&
            w.m_strFilterPath == parent && w.items.path == parent,
        step + " return", w.items.path);
}

void Deliver(CGUIMediaWindow& window)
{
  assert(queued);
  const CGUIMessage event = *queued;
  queued.reset();
  const int inits = window.inits, visibility = window.visibility, restores = window.restores;
  const auto reads = window.opened.size();
  assert(window.m_listingPending && event.GetParam1AsI64() == window.m_mediaOpening);
  auto stale = event;
  stale.first += int64_t{1} << 32;
  assert(window.Init(stale) && window.m_listingPending && !queued && window.opened.size() == reads);
  assert(window.Init(event) && !queued && !window.m_listingPending);
  assert(window.Init(event) && !queued && window.opened.size() == reads + 1);
  assert(window.inits == inits && window.visibility == visibility + 2 &&
         window.restores == restores + 1);
}

void Activate(CGUIMediaWindow& window, const string& path)
{
  CGUIMessage message{GUI_MSG_WINDOW_INIT, 0, 0, 10000, window.GetID()};
  message.args = {path, "return"};
  assert(window.Init(message));
  Deliver(window);
}

void Routes(const string& start, const string& child)
{
  CGUIWindowVideoBase w;
  w.Add("Item", own, false);
  w.items.Append(w.original);
  const string label = start + " to " + child;
  Activate(w, start);
  Check(w.m_startDirectory == start && w.opened == std::vector<string>{start},
        label + " initial visit", w.items.path);
  w.Update(child, true);
  w.opened.clear();
  Check(w.OnBack(ACTION_NAV_BACK) && !w.exits && w.opened == std::vector<string>{start} &&
            w.items.path == start,
        label + " Back opens parent", w.items.path);
  w.opened.clear();
  Check(w.OnBack(ACTION_NAV_BACK) && w.exits == 1 && w.opened.empty(),
        label + " Back leaves start");

  CGUIWindowVideoBase again;
  Activate(again, start);
  again.opened.clear();
  Activate(again, child);
  Check(again.items.discards == 2 && again.m_startDirectory == child &&
            again.opened == std::vector<string>{child},
        label + " switch from Home", again.items.path);

  CGUIWindowVideoBase refresh;
  Activate(refresh, start);
  refresh.Update(child, true);
  refresh.OnInitWindow();
  Deliver(refresh);
  Check(refresh.m_startDirectory == start && refresh.resets == 1,
        label + " keep start on refresh", refresh.m_startDirectory);
}

void HomeSearch()
{
  const string search = root + "find?field=x&field=y&filter=mine";
  const string child = root + "results?q=last";
  const string other = "plugin://plugin.video.alternative/find/";
  for (int origin : {WINDOW_HOME, WINDOW_HADES_SEARCH})
  for (bool normal : {false, true})
  {
    CGUIWindowVideoBase w;
    auto open = [&](const string& path)
    {
      CGUIMessage request{GUI_MSG_WINDOW_INIT, 0, 0, origin, w.GetID()};
      request.args = {path, "return"};
      if (!normal)
        request.args.push_back("search");
      w.opened.clear();
      w.exits = 0;
      assert(w.Init(request));
      Deliver(w);
      w.Add("Item", own, false);
      w.items.Append(w.original);
    };
    auto leave = [&]
    {
      // Deactivation clears the listings and filter but keeps the path.
      w.items.ClearItems();
      w.original.ClearItems();
      w.m_strFilterPath.clear();
    };

    open(search);
    Check(w.m_startDirectory == search && w.opened == std::vector<string>{search},
          "open chosen folder", w.items.path);
    w.Update(child, true);
    w.opened.clear();
    Check(w.OnBack(ACTION_PREVIOUS_MENU) && w.exits == 1 && w.opened.empty() &&
              w.items.path == child,
          "leave child directly for Home", w.items.path);
    leave();
    open(search);
    if (normal)
    {
      Check(w.opened == std::vector<string>{child} && w.items.discards == 1,
            "ordinary shortcut resumes child", w.items.path);
      w.opened.clear();
      Check(w.OnBack(ACTION_NAV_BACK) && !w.exits && w.opened == std::vector<string>{search},
            "Back from resumed child", w.items.path);
    }
    else
    {
      Check(w.opened == std::vector<string>{search} && w.m_strFilterPath == search &&
                w.items.discards == 2 && w.resets == 2,
            "repeat search opens favourite once", w.items.path);
    }
    w.opened.clear();
    Check(w.OnBack(ACTION_NAV_BACK) && w.exits == 1 && w.opened.empty(),
          "Back from favourite returns to Home", w.items.path);
    leave();
    open(search);
    Check(w.opened == std::vector<string>{search} && w.items.discards == (normal ? 1 : 3),
          "only an explicit search discards the cached listing", w.items.path);
    w.Update(child, true);
    Check(w.OnBack(ACTION_PREVIOUS_MENU) && w.exits == 1, "leave before switching source");
    leave();
    open(other);
    Check(w.opened == std::vector<string>{other} && w.m_startDirectory == other &&
              w.m_strFilterPath == other,
          "switch to another provider", w.items.path);
    w.opened.clear();
    Check(w.OnBack(ACTION_NAV_BACK) && w.exits == 1 && w.opened.empty(),
          "Back from another provider", w.items.path);
  }
}

template<class Window>
void Deferred()
{
  for (int action : {0, 1, 2, 3})
  {
    Window w;
    w.items.SetPath(own);
    w.OnInitWindow();
    assert(queued && w.inits == 1);
    const auto old = *queued;
    queued.reset();
    if (action == 0)
    {
      w.items.SetPath(repeated);
      w.OnInitWindow();
      assert(queued && w.m_mediaOpening != old.GetParam1AsI64());
      assert(w.Init(old) && w.m_listingPending && w.opened.empty());
      Deliver(w);
      assert(w.inits == 2 && w.opened == std::vector<string>{repeated});
      continue;
    }
    w.active = action != 1;
    g_application.stopping = action == 2;
    w.closeOnUpdate = action == 3;
    assert(w.Init(old) && !w.m_listingPending && !queued);
    assert(w.inits == 1 && w.opened.size() == (action == 3) && !w.visibility && !w.restores);
    g_application.stopping = false;
  }
}

void Navigation()
{
  const string bare = root + "route?tag=a&tag=b";
  const string slash = root + "route/?tag=a&tag=b";
  Routes(bare, slash);
  Routes(slash, bare);
  Routes(root + "?url=item/", root + "?url=item");
  Routes(root + "feed.xml", own);
  Routes(root + "browse?name=feed.xml/", repeated);
  Routes("PLuGin://plugin.video.example/feed.xml/", root);

  // Check the two channels separately: the folder and the original options.
  const string options = R"route(?title=$COMMA,"(A)"&tag=a&tag=b&filter=%2c%28%29)route";
  CURL address(root + "route" + options);
  Check(address.GetOptions() == options, "unchanged plug-in query", address.GetOptions());
  address.SetOptions("");
  Check(address.Get() == root + "route", "unchanged plug-in route", address.Get());

  // The window must still resume a previous child of the same start folder.
  CGUIWindowVideoBase same;
  Activate(same, bare);
  same.Update(slash, true);
  same.opened.clear();
  Activate(same, bare);
  Check(same.items.discards == 1 && same.opened == std::vector<string>{slash} &&
            same.m_startDirectory == bare,
        "same plug-in start keeps current child", same.items.path);

  // Library nodes still disappear from history. A slash is optional on
  // regular folders, including when the starting folder is reactivated.
  for (const string intermediate : {"library://video/test.xml", "library://video/test.xml/",
                                    "videodb://movies/titles"})
  {
    CGUIWindowVideoBase library;
    library.Add("Item", own, false);
    library.items.Append(library.original);
    library.Update(root, true);
    library.Update(intermediate, true);
    library.Update("videodb://movies/titles/", true);
    library.opened.clear();
    Check(library.GoParentFolder() && library.opened == std::vector<string>{root},
          "skip expanded node or duplicate " + intermediate, library.items.path);
  }
  CGUIWindowVideoBase folders;
  folders.m_startDirectory = "videodb://movies/titles/";
  folders.Update("videodb://movies/titles", true);
  Check(folders.OnBack(ACTION_NAV_BACK) && folders.exits == 1 && folders.opened.size() == 1,
        "ordinary slash still leaves start");
}

int main()
{
  Listing(root);
  Listing(root + "?filter=parent");
  const string videos = "videodb://movies/titles/";
  const string music = "musicdb://albums/";
  Library<CGUIWindowVideoBase>(videos);
  Library<CGUIWindowMusicBase>(music);
  Back<CGUIWindowVideoBase>(root, own, false, false);
  Back<CGUIWindowVideoBase>(root, repeated, false, false);
  Back<CGUIWindowVideoBase>(own, root + "two/?filter=other", false, false);
  Back<CGUIWindowVideoBase>(root, videos, true, true);
  Back<CGUIWindowVideoBase>(own, videos, true, true);
  Back<CGUIWindowMusicBase>("musicdb://artists/", music, true, true);
  Back<CGUIWindowMusicBase>("plugin://plugin.audio.example/", own, false, false);
  Deferred<CGUIWindowVideoBase>();
  Deferred<CGUIWindowMusicBase>();
  Navigation();
  HomeSearch();
  std::cout << "Checks " << checks << ", failures " << errors << '\n';
  return errors || checks != 171;
}
