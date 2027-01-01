// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// A film of several versions, listed as the folder of them ("Flatten movie versions" off), is one film (issue 96):
// "Default select action" is for it in the library, on Home and in Favourites, and where it is queued it is queued
// once. The functions are those of the source; what is around them is a stand-in.
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
int checks, failed;
void Check(bool good, const std::string& what)
{
  ++checks;
  if (good)
    return;
  ++failed;
  printf("FAIL: %s\n", what.c_str());
}
} // namespace

// ---- the items
struct CVariant
{
  std::string text;
  bool set{false}, yes{false};
  bool asBoolean(bool otherwise = false) const { return set ? yes : otherwise; }
  std::string asString() const { return text; }
};
struct CBookmark
{
  double timeInSeconds{0};
  bool IsSet() const { return timeInSeconds > 0; }
};
struct CDateTime
{
  int t{0};
  bool IsValid() const { return t > 0; }
  bool operator<(const CDateTime& o) const { return t < o.t; }
};
struct CVideoInfoTag
{
  std::string m_strFileNameAndPath;
  int plays{0};
  CDateTime m_lastPlayed;
  CBookmark bookmark;
  const CBookmark& GetResumePoint() const { return bookmark; }
  bool IsPlayCountSet() const { return true; }
  int GetPlayCount() const { return plays; }
};
struct CURLStub
{
  bool IsPlugin() const { return false; }
};
struct CFileItem
{
  CFileItem() = default;
  CFileItem(const std::string& p, bool f) : path(p), folder(f) {}
  explicit CFileItem(const CVideoInfoTag& t) : path(t.m_strFileNameAndPath), tag(t), hasTag(true) {}
  std::string path;
  bool folder{false};
  CVideoInfoTag tag;
  bool hasTag{false};
  int64_t start{0};
  std::map<std::string, CVariant> properties;

  bool IsFolder() const { return folder; }
  void SetFolder(bool f) { folder = f; }
  const std::string& GetPath() const { return path; }
  void SetPath(const std::string& p) { path = p; }
  CVariant GetProperty(const std::string& n) const
  {
    const auto it = properties.find(n);
    return it == properties.end() ? CVariant{} : it->second;
  }
  bool HasProperty(const std::string& n) const { return properties.contains(n); }
  void SetProperty(const std::string& n, const std::string& v) { properties[n] = {v, true, false}; }
  void SetFlag(const std::string& n) { properties[n] = {"", true, true}; }
  bool HasVideoInfoTag() const { return hasTag; }
  const CVideoInfoTag* GetVideoInfoTag() const { return &tag; }
  int64_t GetStartOffset() const { return start; }
  void SetStartOffset(int64_t s) { start = s; }
  bool IsParentFolder() const { return false; }
  bool CanQueue() const { return true; }
  bool IsRAR() const { return false; }
  bool IsZIP() const { return false; }
  bool IsPlugin() const { return path.starts_with("plugin://"); }
  bool IsScript() const { return false; }
  bool IsPVR() const { return false; }
  bool IsNFO() const { return false; }
  bool IsFavourite() const { return false; }
  bool IsShareOrDrive() const { return false; }
  bool IsLabelPreformatted() const { return true; }
  CURLStub GetDynURL() const { return {}; }
};
using CGUIListItem = CFileItem;
using Item = std::shared_ptr<CFileItem>;
enum class SortBy { NONE, LABEL, DATE, YEAR, EPISODE_NUMBER };
enum class SortOrder { ASCENDING };
struct SortDescription
{
  SortBy sortBy{SortBy::NONE};
  SortOrder sortOrder{SortOrder::ASCENDING};
};
struct CFileItemList
{
  std::vector<Item> items;
  std::string path;
  void Add(const Item& i) { items.push_back(i); }
  void AddFront(const Item& i, int) { items.insert(items.begin(), i); }
  void Remove(CFileItem* p) { std::erase_if(items, [p](const Item& i) { return i.get() == p; }); }
  auto begin() const { return items.begin(); }
  auto end() const { return items.end(); }
  int Size() const { return static_cast<int>(items.size()); }
  Item Get(int i) const { return items[i]; }
  void ClearSortState() {}
  void Sort(const SortDescription&) {}
  std::string GetContent() const { return "movies"; }
  void SetContent(const std::string&) {}
  std::string GetPath() const { return path; }
  bool IsVirtualDirectoryRoot() const { return false; }
  bool IsSourcesPath() const { return false; }
  bool IsLibraryFolder() const { return false; }
  bool IsPlugin() const { return false; }
};

// ---- what is around them
enum class WatchedMode { ALL, UNWATCHED, WATCHED };
static WatchedMode g_watched = WatchedMode::ALL;
struct CMediaSettings
{
  static CMediaSettings& GetInstance()
  {
    static CMediaSettings s;
    return s;
  }
  WatchedMode GetWatchedMode(const std::string&) const { return g_watched; }
};
static std::map<std::string, std::vector<Item>> g_folders;
static int g_asked;
namespace XFILE
{
enum { DIR_FLAG_DEFAULTS };
struct CDirectory
{
  static bool GetDirectory(const std::string& path, CFileItemList& items, const std::string&, int)
  {
    ++g_asked;
    items.path = path;
    for (const auto& i : g_folders[path])
      items.Add(std::make_shared<CFileItem>(*i));
    return true;
  }
};
} // namespace XFILE
enum { WINDOW_VIDEO_NAV = 1, WINDOW_RADIO_RECORDINGS, WINDOW_TV_RECORDINGS };
struct URIUtils
{
  static bool IsPVRRadioRecordingFileOrFolder(const std::string&) { return false; }
  static bool IsPVRTVRecordingFileOrFolder(const std::string&) { return false; }
  static void RemoveSlashAtEnd(std::string& s)
  {
    if (!s.empty() && s.back() == '/')
      s.pop_back();
  }
};
struct StringUtils
{
  static bool EndsWithNoCase(const std::string& s, const std::string& e) { return s.ends_with(e); }
  static bool StartsWith(const std::string& s, const std::string& b) { return s.starts_with(b); }
};
struct LABEL_MASKS
{
  std::string m_strLabelFile, m_strLabel2File, m_strLabelFolder, m_strLabel2Folder;
};
struct CLabelFormatter
{
  CLabelFormatter(const std::string&, const std::string&) {}
  void FormatLabels(CFileItem*) const {}
};
struct CGUIViewState
{
  static CGUIViewState* GetViewState(int, const CFileItemList&) { return new CGUIViewState; }
  void GetSortMethodLabelMasks(LABEL_MASKS&) const {}
  SortDescription GetSortMethod() const { return {}; }
};
static SortDescription GetSortDescription(const CGUIViewState&, const CFileItemList&)
{
  return {};
}
struct CVideoDatabase
{
  bool Open() { return true; }
  std::string GetContentForPath(const std::string&) { return "movies"; }
  void GetPlayCounts(const std::string&, const CFileItemList&) {}
};
struct CUtil
{
  static int64_t ConvertSecsToMilliSecs(double s) { return static_cast<int64_t>(s * 1000); }
};
struct
{
  bool IsItemUnlocked(CFileItem*, const std::string&) { return true; }
} g_passwordManager;
namespace ContentUtils
{
enum class PlayMode { CHECK_AUTO_PLAY_NEXT_ITEM, PLAY_FROM_HERE };
}
struct CSettings
{
  static constexpr auto SETTING_MYVIDEOS_SELECTACTION = "myvideos.selectaction";
  int action{0};
  int saved{0};
  int GetInt(const std::string&) const { return action; }
  void SetInt(const std::string&, int v) { action = v; }
  void Save() { ++saved; }
};
static CSettings g_settings;
struct CServiceBroker
{
  struct Component
  {
    CSettings* GetSettings() { return &g_settings; }
  };
  static Component* GetSettingsComponent()
  {
    static Component c;
    return &c;
  }
  struct Gui
  {
    Gui& GetWindowManager() { return *this; }
    int GetActiveWindow() { return WINDOW_VIDEO_NAV; }
  };
  static Gui* GetGUI()
  {
    static Gui g;
    return &g;
  }
  struct Favourites
  {
    Item ResolveFavourite(const CFileItem& i) { return std::make_shared<CFileItem>(i); }
  };
  static Favourites& GetFavouritesService()
  {
    static Favourites f;
    return f;
  }
};
namespace PLAYLIST
{
static bool IsPlayList(const CFileItem&) { return false; }
}
namespace NETWORK
{
static bool IsInternetStream(const CFileItem&) { return false; }
}

static std::string g_did; //!< what the last click did

namespace KODI::VIDEO
{
#include "classify.inc"
static bool IsVideoDb(const CFileItem& i) { return i.path.starts_with("videodb://"); }
static bool IsVideoDb(const CFileItemList& i) { return i.path.starts_with("videodb://"); }
static bool IsVideo(const CFileItem&) { return true; }
namespace UTILS
{
static bool HasItemVideoDbInformation(const CFileItem&) { return false; }
static std::string GetOpticalMediaPath(const CFileItem&) { return {}; }
} // namespace UTILS
namespace GUILIB
{
enum Action
{
  ACTION_CHOOSE = 0,
  ACTION_PLAY_OR_RESUME = 1,
  ACTION_RESUME = 2,
  ACTION_INFO = 3,
  ACTION_QUEUE = 7,
  ACTION_PLAY = 8,
};
class CVideoSelectActionProcessor
{
public:
  explicit CVideoSelectActionProcessor(const Item& item) : m_item(item) {}
  virtual ~CVideoSelectActionProcessor() = default;
  static bool IsFor(const CFileItem& item);
  bool ProcessDefaultAction() { return Process(GetDefaultAction()); }

protected:
  Action GetDefaultAction();
  bool Process(Action action);
  Item GetItem() const { return m_item; }
  bool Did(const char* what)
  {
    g_did = what;
    return true;
  }
  bool OnPlaySelected() { return Did("play"); }
  bool OnQueueSelected() { return Did("queue"); }
  bool OnInfoSelected() { return Did("info"); }
  bool OnChooseSelected() { return Did("menu"); }

private:
  static Action ActionOfSettings();
  Item m_item;
};
#include "select.inc"
} // namespace GUILIB
} // namespace KODI::VIDEO

namespace VIDEO = KODI::VIDEO;

namespace library
{
struct CVideoSelectActionProcessor : VIDEO::GUILIB::CVideoSelectActionProcessor
{
  template<typename Window>
  CVideoSelectActionProcessor(Window&, const Item& item, int, const std::string&)
    : VIDEO::GUILIB::CVideoSelectActionProcessor(item)
  {
  }
};
struct CGUIMediaWindow
{
  bool OnSelect(int)
  {
    g_did = "open";
    return true;
  }
};
struct CGUIWindowVideoBase : CGUIMediaWindow
{
  std::shared_ptr<CFileItemList> m_vecItems{std::make_shared<CFileItemList>()};
  bool OnSelect(int iItem);
};
#include "library.inc"
} // namespace library

// what else a row of Home has: a card that is used as it is, the page of a series, the one to go on with
namespace KODI::HOME
{
static bool IsToUse(const CFileItem& i) { return i.HasProperty("use"); }
static bool Use(const CFileItem&)
{
  g_did = "use";
  return true;
}
static bool OpenPage(const CFileItem& i)
{
  if (i.HasProperty("page"))
    g_did = "page";
  return i.HasProperty("page");
}
static void Launched(const CFileItem&, const std::string&) {}
static bool IsContinue(const CFileItem& i) { return i.HasProperty("continue"); }
} // namespace KODI::HOME

namespace rows
{
struct CExecString
{
  CExecString(const CFileItem& item, const std::string&) : play(!item.IsFolder()) {}
  bool play;
  std::string GetFunction() const { return play ? "playmedia" : "activatewindow"; }
};
struct CGUIBuiltinsUtils
{
  static bool ExecuteAction(const CExecString&, const Item&)
  {
    g_did = "open";
    return true;
  }
};
struct CDirectoryProvider
{
  std::string m_videoFolder, m_currentUrl;
  bool GoOn(const Item&)
  {
    g_did = "go on";
    return true;
  }
  std::string GetTarget(const CFileItem&) const { return "videos"; }
  bool ExecuteVideoRowAction(const CExecString&, const Item&) { return true; }
  bool OnClick(const std::shared_ptr<CGUIListItem>& item);
};
#include "rows.inc"
} // namespace rows

static bool Favourite(const Item& targetItem)
{
  const bool isPlayMedia = !targetItem->IsFolder();
#include "favourites.inc"
  g_did = "open";
  return true;
}

class CAsyncGetItemsForPlaylist
{
public:
  CAsyncGetItemsForPlaylist(CFileItemList& to, bool resume) : m_resume(resume), m_queuedItems(to) {}
  void GetItemsForPlaylist(const std::shared_ptr<CFileItem>& item);

private:
  const bool m_resume;
  CFileItemList& m_queuedItems;
  const ContentUtils::PlayMode m_mode{ContentUtils::PlayMode::CHECK_AUTO_PLAY_NEXT_ITEM};
};
#include "queue.inc"

// ---- the films
static Item Film(int id, bool versions, int plays = 0)
{
  auto film = std::make_shared<CFileItem>("videodb://movies/titles/" + std::to_string(id), false);
  film->hasTag = true;
  film->tag.m_strFileNameAndPath = "/films/" + std::to_string(id) + ".mkv";
  film->tag.plays = plays;
  if (versions)
  {
    film->path += "/-2/";
    film->folder = true;
    film->SetFlag("IsHybridFolder");
    std::vector<Item> inside;
    for (const char* cut : {"theatrical", "extended"})
    {
      auto version = std::make_shared<CFileItem>(film->path + cut, false);
      version->hasTag = true;
      version->tag.m_strFileNameAndPath = "/films/" + std::to_string(id) + "-" + cut + ".mkv";
      inside.push_back(version);
    }
    inside.push_back(std::make_shared<CFileItem>(film->path + "extras/", true));
    g_folders[film->path] = inside;
    g_folders[film->path + "extras/"] = {std::make_shared<CFileItem>("/films/making-of.mkv", false)};
  }
  return film;
}

static std::string Clicked(int where, const Item& item)
{
  g_did.clear();
  if (where == 0)
  {
    library::CGUIWindowVideoBase window;
    window.m_vecItems->Add(item);
    window.OnSelect(0);
  }
  else if (where == 1)
    rows::CDirectoryProvider{}.OnClick(item);
  else
    Favourite(item);
  return g_did;
}

static std::string Queued(const Item& item, bool resume = false)
{
  CFileItemList to;
  g_asked = 0;
  CAsyncGetItemsForPlaylist(to, resume).GetItemsForPlaylist(item);
  std::string names;
  for (const auto& i : to)
    names += (names.empty() ? "" : " ") + i->GetPath();
  return names;
}

static void TestSelect()
{
  using namespace KODI::VIDEO::GUILIB;
  const char* place[] = {"library", "Home", "Favourites"};
  const struct
  {
    int action;
    const char* file;
    const char* versions;
    const char* name;
  } cases[] = {{ACTION_INFO, "info", "info", "Show information"},
               {ACTION_CHOOSE, "menu", "menu", "Choose"},
               {ACTION_QUEUE, "queue", "queue", "Queue item"},
               {ACTION_PLAY, "play", "open", "Play"},
               {ACTION_RESUME, "play", "open", "an old value"}};
  for (int where = 0; where < 3; ++where)
    for (const auto& [action, file, versions, name] : cases)
    {
      const std::string what = std::string(place[where]) + ", " + name + ": ";
      g_settings = {action};
      Check(Clicked(where, Film(1, false)) == file, what + "a film does " + g_did);
      g_settings = {action};
      Check(Clicked(where, Film(2, true)) == versions, what + "a film of several versions does " + g_did);
      Check(g_settings.action == (action == ACTION_RESUME ? ACTION_PLAY : action), what + "the setting is kept");
      g_settings = {action};
      auto set = std::make_shared<CFileItem>("videodb://movies/sets/4/", true);
      set->hasTag = true;
      Check(Clicked(where, set) == "open", what + "a collection does " + g_did);
    }
}

// what a row of Home does before anything else: none of it asks for "Default select action"
static void TestRows()
{
  for (const char* what : {"use", "page", "go on"})
  {
    const Item item = Film(1, false);
    item->SetFlag(what == std::string("go on") ? "continue" : what);
    g_settings = {KODI::VIDEO::GUILIB::ACTION_INFO};
    Check(Clicked(1, item) == what, std::string("Home, ") + what + ": it does " + g_did);
  }
}

static void TestQueue()
{
  Check(Queued(Film(1, false)) == "/films/1.mkv", "a film is queued");
  Check(Queued(Film(2, true)) == "/films/2.mkv" && !g_asked, "a film of several versions is queued once");

  g_folders["videodb://movies/sets/4/"] = {Film(1, false), Film(2, true), Film(3, true, 1)};
  const auto set = std::make_shared<CFileItem>("videodb://movies/sets/4/", true);
  Check(Queued(set) == "/films/1.mkv /films/2.mkv /films/3.mkv", "a collection: each film once, " + Queued(set));
  g_watched = WatchedMode::UNWATCHED;
  Check(Queued(set) == "/films/1.mkv /films/2.mkv", "those not seen: " + Queued(set));
  g_watched = WatchedMode::WATCHED;
  Check(Queued(set) == "/films/3.mkv", "those seen: " + Queued(set));
  g_watched = WatchedMode::ALL;

  auto halfway = Film(2, true);
  halfway->tag.bookmark.timeInSeconds = 60;
  halfway->tag.m_lastPlayed = {5};
  g_folders["videodb://movies/sets/4/"] = {Film(1, false), halfway};
  CFileItemList to;
  CAsyncGetItemsForPlaylist(to, true).GetItemsForPlaylist(set);
  Check(to.Size() == 2 && to.Get(0)->GetPath() == "/films/2.mkv" && to.Get(0)->GetStartOffset() == 60000,
        "a collection goes on with the film left halfway, where it was");

  // The list of the versions itself, and a folder of files, are what they were
  Check(Queued(std::make_shared<CFileItem>("videodb://movies/titles/2/-2/", true)) ==
            "/films/2-theatrical.mkv /films/2-extended.mkv /films/making-of.mkv",
        "the list of its versions, played from inside");
  g_folders["/films/"] = {std::make_shared<CFileItem>("/films/a.mkv", false),
                          std::make_shared<CFileItem>("/films/sample/", true)};
  g_folders["/films/sample/"] = {std::make_shared<CFileItem>("/films/sample/s.mkv", false)};
  Check(Queued(std::make_shared<CFileItem>("/films/", true)) == "/films/a.mkv", "a folder, without its sample");
}

int main()
{
  TestSelect();
  TestRows();
  TestQueue();
  printf("FILM VERSIONS %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed != 0;
}
