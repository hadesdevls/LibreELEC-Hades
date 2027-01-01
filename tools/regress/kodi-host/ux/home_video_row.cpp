// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The worker deliberately finishes after cancellation. No interpreter,
// file system, add-on, service, or GUI is involved in the script host.
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <ranges>
#include <semaphore>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using CCriticalSection = std::recursive_mutex;
enum class SortBy { NONE, LAST_PLAYED, DATE_ADDED, PLAYCOUNT, LAST_USED };
enum class SortOrder { NONE, ASCENDING };
enum SortAttribute { SortAttributeIgnoreFolders = 1, SortAttributeIgnoreArticle = 2 };
struct SortDescription
{
  SortBy sortBy = SortBy::NONE;
  SortOrder sortOrder = SortOrder::ASCENDING;
  int sortAttributes{}, limitStart{}, limitEnd{};
};
namespace SortUtils
{
SortBy SortMethodFromString(const std::string&) { return SortBy::NONE; }
SortOrder SortOrderFromString(const std::string&) { return SortOrder::NONE; }
}
namespace StringUtils
{
bool EqualsNoCase(const std::string& a, const std::string& b) { return a == b; }
bool EndsWith(const std::string& a, const std::string& b) { return a.ends_with(b); }
int Replace(std::string&, std::string_view, std::string_view);
std::string Paramify(std::string);
void Trim(std::string& s)
{
  s.erase(0, s.find_first_not_of(" \t"));
  s.erase(s.find_last_not_of(" \t") + 1);
}
void ToLower(std::string& s)
{
  std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::tolower(c); });
}
std::string Join(const std::vector<std::string>& parts, std::string_view sep)
{
  std::string result;
  for (const auto& part : parts)
  {
    if (!result.empty())
      result += sep;
    result += part;
  }
  return result;
}
std::string Format(std::string_view fmt, const std::string& name, const std::string& params)
{
  assert(fmt == "{}({})");
  return name + '(' + params + ')';
}
}
struct CUtil
{
  static void SplitParams(const std::string&, std::vector<std::string>&);
};
namespace URIUtils
{
bool IsURL(const std::string& url) { return url.find("://") != std::string::npos; }
bool IsDOSPath(const std::string&) { return false; }
bool IsProtocol(const std::string& url, const std::string& type) { return url.starts_with(type + "://"); }
bool IsLibraryContent(const std::string&);
bool HasSlashAtEnd(const std::string& s) { return s.ends_with('/'); }
void AddSlashAtEnd(std::string&);
}

enum class Source { VIDEO, AUDIO, MISSING, DISABLED, WRONG_TYPE, OTHER };
struct Trace
{
  Source source{Source::VIDEO};
  int script{40}, plugin{}, unknown{}, install{}, scripts{}, cache{}, labels{}, thumbs{}, copies{}, batches{};
  bool cancelled{}, success{true}, nothing{};
  int films{}, sorted{}; //!< of a list that says how many of them are for a row
  std::string path;
  std::function<void()> onLookup, onScript, onThumb;
} trace;

enum { LOGDEBUG, LOGERROR, LOGWARNING, DIR_FLAG_DEFAULTS };
struct CLog
{
  template<class... T> static void Log(T...) {}
  template<class... T> static void LogF(T...) {}
};
struct CURL
{
  std::string url;
  const std::string& Get() const { return url; }
  std::string GetWithoutOptions() const { std::abort(); }
  static std::string Decode(const std::string&) { std::abort(); }
  size_t FileStart() const { return url.find('/', url.find("://") + 3) + 1; }
  std::string GetFileName() const
  {
    return url.substr(FileStart(), url.find('?') - FileStart());
  }
  void SetFileName(const std::string& name) { url.replace(FileStart(), GetFileName().size(), name); }
  bool IsProtocol(std::string p) const { return url.starts_with(p + "://"); }
  std::string GetHostName() const
  {
    const auto start = url.find("://") + 3;
    return url.substr(start, url.find_first_of("/?", start) - start);
  }
};
struct CVariant
{
  std::string value;
  const std::string& asString() const { return value; }
  bool asBoolean() const { return value == "true"; }
  int asInteger32() const { return std::stoi(value); }
};
struct Properties
{
  std::map<std::string, CVariant> values;
  bool HasProperty(const std::string& key) const { return values.contains(key); }
  CVariant GetProperty(const std::string& key) const
  {
    return values.contains(key) ? values.at(key) : CVariant{};
  }
  void SetProperty(const std::string& key, const std::string& v) { values[key] = {v}; }
  void ClearProperty(const std::string& key) { values.erase(key); }
};
struct CGUIListItem : Properties
{
  const std::string& GetPath() const;
  void SetLabel(const std::string&) {}
  void SetArt(const std::string&, const std::string&) {}
};
struct MusicTag
{
  const std::string& GetURL() const { std::abort(); }
};
struct CFileItem : CGUIListItem
{
  std::string m_strPath;
  bool folder{}, tagged{}, picture{};
  CFileItem() = default;
  explicit CFileItem(std::string_view path, bool folder = false);
  CFileItem(const CFileItem& other)
    : CGUIListItem(other), m_strPath(other.m_strPath), folder(other.folder),
      tagged(other.tagged), picture(other.picture) { ++trace.copies; }
  void SetPath(const std::string& path) { m_strPath = path; }
  const std::string& GetPath() const { return m_strPath; }
  bool IsPlugin() const { return m_strPath.starts_with("plugin://"); }
  bool IsFolder() const { return folder; }
  void SetFolder(bool f) { folder = f; }
  void FillInMimeType(bool) {}
  bool IsFileFolder() const { return false; }
  bool IsScript() const { return false; }
  bool IsFavourite() const { return false; }
  bool IsAddonsPath() const { return false; }
  bool IsAndroidApp() const { return false; }
  bool IsPicture() const { return picture; }
  bool HasVideoInfoTag() const { return tagged; }
  bool HasMusicInfoTag() const { return false; }
  const CFileItem* GetVideoInfoTag() const { std::abort(); }
  const MusicTag* GetMusicInfoTag() const { std::abort(); }
  CURL GetURL() const { return {m_strPath}; }
  bool IsSamePath(const CFileItem* other) const { return other->m_strPath == m_strPath; }
  std::string m_strFileNameAndPath;
  bool IsPVRChannelGroup() const { return false; }
};
const std::string& CGUIListItem::GetPath() const
{
  return static_cast<const CFileItem*>(this)->GetPath();
}
using CFileItemPtr = std::shared_ptr<CFileItem>;
struct CFileItemList : Properties
{
  std::vector<CFileItemPtr> items;
  void SetPath(const std::string&) {}
  void SetArt(const std::string&, const std::string&) {}
  void SetLabel(const std::string&) {}
  void Add(const CFileItemPtr& item) { items.emplace_back(item); }
  void Clear() { items.clear(); values.clear(); }
  void Sort(SortDescription) { ++trace.sorted; }
  int Size() const { return static_cast<int>(items.size()); }
  bool IsEmpty() const { return items.empty(); }
  CFileItemPtr operator[](int i) { return items.at(i); }
  void Append(const CFileItemList& src) { items.insert(items.end(), src.items.begin(), src.items.end()); }
  void Assign(const CFileItemList& src, bool) { *this = src; }
  void Copy(const CFileItemList& src) { ++trace.batches; *this = src; }
};
struct CGUIStaticItem : CFileItem
{
  explicit CGUIStaticItem(const CFileItem& item) : CFileItem(item) {}
  bool conditional{};
  void SetVisibleCondition(const std::string&, int) { conditional = true; }
  bool HasVisibleCondition() const { return conditional; }
  bool IsVisible() const { return true; }
  bool UpdateVisibility(int) { return false; }
};
using CGUIStaticItemPtr = std::shared_ptr<CGUIStaticItem>;

CFileItem Entry(const std::string& name)
{
  CFileItem item(name);
  for (const char* key : {"node.visible", "node.target", "node.target_url", "node.type"})
    item.SetProperty(key, "other");
  return item;
}
namespace VIDEO { bool IsVideo(const CFileItem&) { return true; } }
namespace MUSIC { bool IsAudio(const CFileItem&) { return false; } }
struct CThumbLoader
{
  void OnLoaderStart() {}
  void LoadItem(CGUIStaticItem*)
  {
    ++trace.thumbs;
    if (trace.onThumb)
      trace.onThumb();
  }
};
using CVideoThumbLoader = CThumbLoader;
using CMusicThumbLoader = CThumbLoader;
using CPictureThumbLoader = CThumbLoader;
using CPVRThumbLoader = CThumbLoader;
using CProgramThumbLoader = CThumbLoader;

namespace ADDON
{
struct Addon
{
  virtual ~Addon() = default;
  const char* Name() const { return "Test"; }
  std::string ID() const { return "plugin.video.test"; }
};
using AddonPtr = std::shared_ptr<Addon>;
struct CPluginSource : Addon
{
  enum class Content { VIDEO, AUDIO };
  bool Provides(Content c) const { return c == Content::VIDEO && trace.source != Source::AUDIO; }
};
enum class AddonType { PLUGIN, UNKNOWN };
enum class OnlyEnabled { CHOICE_YES, CHOICE_NO };
enum class InstallModalPrompt { CHOICE_YES };
struct CAddonInstaller
{
  static CAddonInstaller& GetInstance() { static CAddonInstaller installer; return installer; }
  bool InstallModal(const std::string&, AddonPtr& addon, InstallModalPrompt)
  {
    ++trace.install;
    addon = std::make_shared<Addon>();
    return true;
  }
};
struct Manager
{
  bool GetAddon(const std::string& id, AddonPtr& addon, AddonType type, OnlyEnabled enabled)
  {
    if (type == AddonType::UNKNOWN)
      ++trace.unknown;
    else
      ++trace.plugin;
    if (trace.onLookup)
      trace.onLookup();
    if (id != "plugin.video.test" || trace.source == Source::MISSING ||
        (trace.source == Source::DISABLED && enabled == OnlyEnabled::CHOICE_YES) ||
        (trace.source == Source::OTHER && type == AddonType::PLUGIN))
      return false;
    if (trace.source == Source::WRONG_TYPE)
      addon = std::make_shared<Addon>();
    else
      addon = std::make_shared<CPluginSource>();
    return true;
  }
};
}
using namespace ADDON;

struct CJob
{
  virtual ~CJob() = default;
  virtual const char* GetType() const = 0;
  virtual bool Equals(const CJob*) const = 0;
  virtual bool DoWork() = 0;
  int GetPendingCallbackCount() const { return 1; }
};
struct IJobCallback {};
struct Jobs
{
  std::vector<std::unique_ptr<CJob>> jobs;
  unsigned int cancelled{};
  int removed{};
  unsigned int AddJob(CJob* job, IJobCallback*)
  {
    jobs.emplace_back(job);
    return jobs.size();
  }
  void CancelJob(unsigned int id, const IJobCallback*) { cancelled = id; }
  void RemoveCallback(const IJobCallback*) { ++removed; }
} queue;
struct CSettings { enum { SETTING_FILELISTS_IGNORETHEWHENSORTING }; };
struct ActionTrace
{
  int eval{}, wake{}, calls{}, select{}, play{}, window{};
  std::string action;
  std::vector<std::string> params;
  const CGUIListItem* item{};
  std::vector<std::string> home; //!< what Home itself was asked, one after the other
} action;
// What is on the screen before a click
struct Shown
{
  int active{10000};
  std::string playing, page, use, goesOn; //!< the address of what plays, of what has a page and so on
} shown;
struct CGUIWindow
{
  bool IsMediaWindow() const { return false; }
  int GetID() const { return shown.active; }
};
struct CGUIMediaWindow : CGUIWindow
{
  bool IsSameStartFolder(const std::string&) { std::abort(); }
};
constexpr int WINDOW_INVALID = -1, WINDOW_HADES_PAGE = 10208;
struct CWindowTranslator
{
  static int TranslateWindow(const std::string& s)
  {
    return s == "videos" ? 10025 : s == "music" ? 10502 : s == "hadespage" ? WINDOW_HADES_PAGE : WINDOW_INVALID;
  }
};
struct CApplicationPowerHandling {};
struct CApplicationPlayer {};
struct Application
{
  CFileItem CurrentFileItem() const { return CFileItem{shown.playing}; }
} g_application;
struct CServiceBroker
{
  bool m_playlistAsFolders{};
  CServiceBroker* GetAdvancedSettings() { return this; }
  static CServiceBroker& GetAppComponents() { static CServiceBroker broker; return broker; }
  static CServiceBroker* GetGUI() { return &GetAppComponents(); }
  static CServiceBroker& GetFavouritesService() { return GetAppComponents(); }
  CFileItemPtr ResolveFavourite(const CFileItem&) { std::abort(); }
  template<class T> CServiceBroker* GetComponent() { return this; }
  void WakeUpScreenSaverAndDPMS() { ++action.wake; }
  bool IsPlayingVideo() const { return !shown.playing.empty(); }
  CServiceBroker& GetWindowManager() { return *this; }
  int GetActiveWindow() { return shown.active; }
  CGUIWindow* GetWindow(int) { static CGUIWindow window; return &window; }
  void ActivateWindow(int id, const std::vector<std::string>& params, bool replace)
  {
    assert(!replace);
    action.window = id;
    action.params = params;
  }
  static Manager& GetAddonMgr() { static Manager mgr; return mgr; }
  static Jobs* GetJobManager() { return &queue; }
  static CServiceBroker GetResourcesComponent() { return {}; }
  CServiceBroker GetLocalizeStrings() const { return {}; }
  std::string Get(int) const { return "More"; }
  static CServiceBroker* GetSettingsComponent() { static CServiceBroker settings; return &settings; }
  CServiceBroker* GetSettings() { return this; }
  bool GetBool(int) { return false; }
};

struct IDirectory { virtual ~IDirectory() = default; };
template<class T> struct CRunningScriptsHandler
{
  virtual bool IsCancelled() const = 0;
  virtual void OnScriptStarted(int) = 0;
  virtual std::chrono::seconds GetExitTime() const { return 30s; }
  inline static thread_local T* current{};
  static T* GetScriptFromHandle(int h) { return h == 1 ? current : nullptr; }
  static std::mutex& GetScriptsLock() { static std::mutex mutex; return mutex; }
  bool RunScript(T* dir, const AddonPtr&, const CURL& url, bool)
  {
    ++trace.scripts;
    trace.path = url.Get();
    current = dir;
    OnScriptStarted(++trace.script);
    if (trace.onScript)
      trace.onScript();
    trace.cancelled = IsCancelled();
    current = nullptr;
    // Deliberately allow a late success. The row must discard it.
    return trace.success;
  }
};
#include "ScriptText.cpp"
#include "PluginRequest.h"
#include "plugin.inc"
bool CPluginDirectory::RunScriptWithParams(const CURL& url, bool resume)
{
  action.home.push_back("run " + url.Get() + (resume ? " resume" : ""));
  return true;
}

struct CDirectory
{
  static bool GetDirectory(const std::string& path, CFileItemList& items, const char*, int)
  {
    ++trace.cache;
    trace.path = path;
    if (trace.nothing)
      return true;
    items.Add(std::make_shared<CFileItem>(Entry("standard")));
    items.SetProperty("node.target", "music");
    for (int i = 1; i < trace.films; ++i)
      items.Add(std::make_shared<CFileItem>(Entry(std::to_string(i))));
    if (trace.films)
      items.SetProperty("node.row", "2");
    return true;
  }
};
struct TiXmlElement
{
  std::string path;
  bool NoChildren() const { return false; }
  const char* Attribute(const char*) const { return nullptr; }
  const TiXmlElement* FirstChild() const { return this; }
  std::string ValueStr() const { return path; }
};
namespace KODI::GUILIB::GUIINFO
{
struct CGUIInfoLabel
{
  struct CInfoPortion
  {
    int m_info;
    bool m_escaped;
    std::string m_prefix, m_postfix, m_mapName, m_label;
    CInfoPortion(int, const std::string&, const std::string&, bool = false,
                 const std::string& = "");
    std::string Get() const;
  };
  std::string label;
  void SetLabel(const std::string& value, const char*, int) { ++trace.labels; label = value; }
  std::string GetLabel(int, bool) const { ++trace.labels; return label; }
  unsigned int GetIntValue(int) const { ++trace.labels; return 0; }
};
}
struct IListProvider
{
  explicit IListProvider(int id) : parent(id) {}
  virtual ~IListProvider() = default;
  int parent;
  int GetParentId() const { return parent; }
};
struct ITimerCallback {};
struct CTimer
{
  explicit CTimer(std::function<void()>) { std::abort(); }
  void Start(std::chrono::milliseconds) { std::abort(); }
};
#include "provider.h"
class CDirectoryProvider::CSubscriber
{
public:
  bool IsReadyToUse() const { return true; }
};
auto GetSubscriber(const std::string&, ISubscriberCallback&)
{
  return std::make_unique<CDirectoryProvider::CSubscriber>();
}

namespace PLAYLIST
{
bool IsSmartPlayList(const CFileItem&) { return false; }
bool IsPlayList(const CFileItem&) { return false; }
}
namespace VIDEO
{
bool IsVideoDb(const CFileItem&) { return false; }
namespace UTILS { bool IsItemPlayable(const CFileItem&) { return false; } }
}
namespace MUSIC { bool IsMusicDb(const CFileItem&) { return false; } }
struct CPlayerUtils { static bool IsItemPlayable(const CFileItem&) { return true; } };
namespace KODI::VIDEO::GUILIB
{
struct CVideoSelectActionProcessor
{
  CFileItemPtr item;
  bool ProcessDefaultAction() { ++action.select; return true; }
  // (a film of several versions, too: library/filmversions_gen.py)
  static bool IsFor(const CFileItem& item) { return !item.IsFolder(); }
};
struct CVideoPlayActionProcessor
{
  CFileItemPtr item;
  bool ProcessDefaultAction() { ++action.play; return true; }
};
}
// The pages, the search and "Continue watching" have tests of their own. Here: which of them is asked, and when.
namespace KODI::HOME
{
using Page = std::string;
Page PageOfUrl(const std::string& url) { return url == shown.page ? url : ""; }
bool OpenPage(const Page& page)
{
  if (page.empty())
    return false;
  action.home.push_back("page " + page);
  return true;
}
bool OpenPage(const CFileItem& item) { return OpenPage(PageOfUrl(item.GetPath())); }
bool IsToUse(const CFileItem& item) { return item.GetPath() == shown.use; }
bool Use(const CFileItem& item)
{
  action.home.push_back("use " + item.GetPath());
  return true;
}
bool IsContinue(const CFileItem& item) { return item.GetPath() == shown.goesOn; }
// (HomeNotes.h and HomeFolder.cpp)
bool IsOwnFolder(std::string_view path) { return path.starts_with('/'); }
bool ListFolder(const std::string& path, CFileItemList& items)
{
  trace.path = path;
  if (trace.onScript)
    trace.onScript();
  for (int i = 0; i < trace.films; ++i)
    items.Add(std::make_shared<CFileItem>(Entry(std::to_string(i))));
  return trace.success;
}
void Launched(const CFileItem& item, const std::string& folder)
{
  action.home.push_back("launched " + item.GetPath() + " of " + folder);
}
}
using CGUIInfoLabel = KODI::GUILIB::GUIINFO::CGUIInfoLabel;
#include "actions.inc"

// Stop at the boundary of the window manager or the player. In particular,
// these commands never reach an installed plug-in.
struct CBuiltins
{
  static CBuiltins& GetInstance() { static CBuiltins b; return b; }
  int Execute(const std::string& command, const std::shared_ptr<CGUIListItem>& item = {})
  {
    ++action.calls;
    const CExecString parsed{command};
    action.item = item.get();
    action.action = parsed.GetFunction();
    if (action.action == "activatewindow")
      return ActivateWindow<false>(parsed.GetParams());
    action.params = parsed.GetParams();
    return 0;
  }
};

struct CGUIBuiltinsUtils
{
  static bool ExecuteAction(const CExecString& cmd, const CFileItemPtr& item)
  {
    // GUI_MSG_EXECUTE first passes even a plain string through the label
    // interpreter. Its literal prefix alone suffices to reproduce this case.
    ++action.eval;
    const CGUIInfoLabel::CInfoPortion text{0, cmd.GetExecString(), ""};
    CBuiltins::GetInstance().Execute(text.Get(), item);
    return true;
  }
  static bool ExecutePlayMediaAskResume(const CFileItemPtr& item)
  {
    return ExecuteAction({"PlayMedia", *item, ""}, item);
  }
};

#include "provider.inc"

namespace
{
using Row = CDirectoryProvider;
using Token = std::shared_ptr<CPluginRequest>;
const std::string path = "plugin://plugin.video.test/folder?title=$INFO[Player.Title],A,$VAR[X]";
constexpr int home = 10000;
struct Checks
{
  int failed{}, total{};
  void operator()(const char* label, bool ok)
  {
    ++total;
    if (!ok)
    {
      ++failed;
      std::fprintf(stderr, "Home video row: %s\n", label);
    }
  }
} sources, rows, answers, cancellation, standard, library, clicks, first, own;

CDirectoryJob& Last()
{
  if (queue.jobs.empty())
    std::abort();
  return dynamic_cast<CDirectoryJob&>(*queue.jobs.back());
}
auto Fetch(Row& row)
{
  std::vector<std::shared_ptr<CGUIListItem>> result;
  row.Fetch(result);
  return result;
}

void Access()
{
  for (auto [source, name] : {std::pair{Source::MISSING, "missing"},
                              {Source::DISABLED, "disabled"}, {Source::AUDIO, "audio only"},
                              {Source::OTHER, "other extension"}, {Source::WRONG_TYPE, "wrong type"}})
  {
    trace = {};
    trace.source = source;
    Row row(path, home, std::make_shared<CPluginRequest>(), {});
    row.Update(true);
    auto& job = Last();
    const auto id = queue.jobs.size();
    const bool ok = job.DoWork();
    row.OnJobComplete(id, ok, &job);
    row.Update(false);
    sources(name, !row.IsUpdating() && Fetch(row).empty() && trace.plugin == 1 &&
           !trace.unknown && !trace.install && !trace.cache && !trace.scripts && !trace.thumbs);
  }

  trace = {};
  auto live = std::make_shared<CPluginRequest>();
  CFileItemList items;
  sources("wrong protocol", !CPluginDirectory(live).GetDirectory(CURL{"file:///test"}, items) &&
         !trace.plugin && !trace.install && !trace.scripts);
  trace.onLookup = [&] { live->wanted = false; };
  sources("cancel during lookup", !CPluginDirectory(live).GetDirectory(CURL{path}, items) &&
         trace.plugin == 1 && !trace.scripts && !trace.install);
  trace = {};
  trace.success = false;
  trace.onScript = []
  {
    const auto item = Entry("partial");
    CPluginDirectory::AddItem(1, &item, 1);
  };
  Row row(path, home, std::make_shared<CPluginRequest>(), {});
  row.Update(false);
  Last().DoWork();
  sources("partial failed listing", trace.scripts == 1 && Last().GetItems().empty() && !trace.thumbs);
}

void RowTests()
{
  trace = {};
  const size_t start = queue.jobs.size();
  Row row(path, home, std::make_shared<CPluginRequest>(), {});
  rows("construction is idle", queue.jobs.size() == start && !row.IsUpdating() && !trace.labels);
  row.Update(true);
  row.Update(false);
  const auto first = queue.jobs.size();
  rows("one scheduled lookup", first == start + 1 && row.IsUpdating() &&
       !trace.scripts && !trace.plugin && !trace.labels);

  auto& job = Last();
  bool single = false, batch = false;
  trace.onScript = [&]
  {
    CPluginDirectory::SetProperty(1, "node.target", "music");
    const auto item = Entry("first");
    single = CPluginDirectory::AddItem(1, &item, 16);
    CFileItemList more;
    for (int i = 1; i < 16; ++i)
      more.Add(std::make_shared<CFileItem>(Entry(std::to_string(i))));
    batch = CPluginDirectory::AddItems(1, &more, 16);
  };
  const bool success = job.DoWork();
  rows("literal URL and enabled source", success && trace.scripts == 1 && trace.plugin == 1 &&
       trace.path == path && !trace.labels && !trace.cache && !trace.unknown && !trace.install);
  rows("single and batch", single && batch && trace.batches == 1 && !trace.cancelled);
  rows("bounded artwork", trace.thumbs == 15 && job.GetItems().size() == 16);
  rows("forced target", job.GetTarget() == "videos");
  rows("node actions ignored", !job.GetItems().empty() &&
       std::ranges::all_of(job.GetItems() | std::views::take(15), [](const auto& item)
       {
         return !item->HasProperty("node.target") && !item->HasProperty("node.target_url") &&
                !item->HasProperty("node.type") && !item->HasVisibleCondition();
       }));
  rows("open full folder", job.GetItems().size() == 16 && job.GetItems().back()->GetPath() == path &&
       job.GetItems().back()->GetProperty("node.target").asString() == "videos" &&
       job.GetItems().back()->GetProperty("node.type").asString() == "target_folder");
  row.OnJobComplete(first, success, &job);
  rows("publish only on update", Fetch(row).empty() && row.Update(false) && !row.IsUpdating());
  const auto displayed = Fetch(row);
  rows("ordered results", displayed.size() == 16 && displayed.front()->GetPath() == "first" &&
       displayed[14]->GetPath() == "14" && queue.jobs.size() == first);

  auto clone = row.Clone();
  auto& other = dynamic_cast<Row&>(*clone);
  other.Update(false);
  rows("clone owns another activation", Fetch(other).empty() && queue.jobs.size() == first + 1 &&
       !job.Equals(&Last()) && !Last().Equals(&job));
  row.Reset();
  rows("reset drops visible items", Fetch(row).empty() && !row.IsUpdating());

  auto make = [](Token token)
  {
    return CDirectoryJob(path, "videos", {}, 15, Row::BrowseMode::AUTO, home, token);
  };
  const auto token = std::make_shared<CPluginRequest>();
  auto a = make(token), b = make(token), sameUrl = make(std::make_shared<CPluginRequest>());
  auto regular1 = make({}), regular2 = make({});
  rows("same activation reusable", a.Equals(&b) && b.Equals(&a));
  rows("different activations isolated", !a.Equals(&sameUrl) && !sameUrl.Equals(&a));
  rows("ordinary jobs separate", !regular1.Equals(&a) && !a.Equals(&regular1));
  standard("ordinary jobs reusable", regular1.Equals(&regular2));
}


void Actions()
{
  using Params = std::vector<std::string>;
  trace = {};
  const std::string root = "plugin://plugin.video.test/route?filter=$COMMA&v=R&v=B";
  const Params links{
      "plugin://plugin.video.test/child?facet=red&facet=blue&filter=x,y&(b)=),(",
      R"(plugin://plugin.video.test/alt?label="A, B" (1999)&x=\a\"b\\&x=2)",
      "plugin://plugin.video.test/?caption=$5&k=%24COMMA&k=%22%2c%29",
      "plugin://plugin.video.test/a?title=$COMMA&tag=$RBRACKET&tag=$LBRACKET",
      "plugin://plugin.video.test/b?q=$INFO[ListItem.Title]&q=$VAR[Title]"};
  Row row(root, home, std::make_shared<CPluginRequest>(), {});
  row.Update(false);
  auto& job = Last();
  trace.onScript = [&]
  {
    for (size_t i = 0; i < 16; ++i)
    {
      auto item = Entry(links[i % links.size()]);
      item.SetFolder(true); // The add-on API sets the path independently of the folder flag.
      CPluginDirectory::AddItem(1, &item, 16);
    }
  };
  const bool success = job.DoWork();
  row.OnJobComplete(queue.jobs.size(), success, &job);
  row.Update(false);
  const auto visible = Fetch(row);
  clicks("row and More", success && visible.size() == 16);
  for (size_t i = 0; i < links.size(); ++i)
  {
    action = {};
    clicks("open folder", row.OnClick(visible.at(i)) && action.calls == 1 &&
           action.window == 10025 && action.wake == 1 && action.params == Params{links[i], "return"});
    clicks("no skin evaluation for folder", !action.eval);
  }
  action = {};
  clicks("More without a slash", row.OnClick(visible.at(15)) && !action.eval &&
         action.window == 10025 && action.params == Params{root, "return"});
  clicks("no background refresh on click", trace.scripts == 1 && !trace.cache);

  auto file = std::make_shared<CFileItem>(links[3]);
  file->SetProperty("playlist_type_hint", "1");
  for (bool play : {false, true})
  {
    action = {};
    clicks(play ? "play key" : "default play", (play ? row.OnPlay(file) : row.OnClick(file)) &&
           !action.eval && action.calls == 1 && action.item == file.get() &&
           action.action == "playmedia" && action.params == Params{links[3], "playlist_type_hint=1"});
  }
  action = {};
  clicks("ask to resume a playable folder", row.OnPlay(visible.at(3)) && !action.eval &&
         action.action == "playmedia" && action.params == Params{links[3], "isdir"});
  action = {};
  file->picture = true;
  clicks("picture", row.OnClick(file) && !action.eval && action.action == "showpicture" &&
         action.params == Params{links[3]});
  file->picture = false;
  file->tagged = true;
  action = {};
  clicks("video settings still take precedence", row.OnClick(file) && row.OnPlay(file) &&
         action.select == 1 && action.play == 1 && !action.calls);
  file->tagged = false;

  TiXmlElement element{path};
  Row ordinary(&element, home);
  auto folder = std::make_shared<CFileItem>(links[3]);
  folder->SetFolder(true);
  folder->SetProperty("node.target", "music");
  folder->SetProperty("node.target_url", "plugin://plugin.video.test/set?k=$COMMA");
  action = {};
  standard("normal node and skin evaluation", ordinary.OnClick(folder) && action.eval == 1 &&
           action.window == 10502 && action.wake == 1 &&
           action.params == Params{"plugin://plugin.video.test/set?k=,", "return"});
  action = {};
  standard("normal Play", ordinary.OnPlay(file) && action.eval == 1 && action.calls == 1 &&
           action.item == file.get() && action.action == "playmedia" &&
           action.params == Params{"plugin://plugin.video.test/a?title=,&tag=]&tag=[",
                                   "playlist_type_hint=1"});
  auto local = std::make_shared<CFileItem>("/video/sample.mkv");
  action = {};
  standard("local file", row.OnClick(local) && action.eval == 1 &&
           action.action == "playmedia" && action.params == Params{local->GetPath()});
}

// What Home does with a thing before it is a folder or a video as any other.
void First()
{
  using Said = std::vector<std::string>;
  trace = {};
  const std::string one = "plugin://plugin.video.test/a?title=$COMMA&tag=$LBRACKET", root = "videodb://inprogress/";
  TiXmlElement element{root};
  Row row(&element, home);
  row.Update(true); // (its address is known from here on)
  auto video = std::make_shared<CFileItem>(one);
  video->tagged = true;
  const auto click = [&](bool play)
  {
    action = {};
    return play ? row.OnPlay(video) : row.OnClick(video);
  };
  const Said launched{"launched " + one + " of " + root};

  shown.page = shown.use = one;
  first("a suggestion of the search is used, and nothing else",
        click(false) && action.home == Said{"use " + one} && !action.calls && !action.select);
  shown.use.clear();
  first("the page of a series, and nothing else",
        click(false) && action.home == Said{"page " + one} && !action.calls && !action.select);
  first("the play key plays it", click(true) && action.home == launched && action.play == 1);
  shown = {};
  first("any other is noted with its row, and is as always", click(false) && action.home == launched && action.select == 1);

  for (const bool play : {false, true})
  {
    shown.goesOn = one;
    first("what goes on goes on, without a question",
          click(play) && action.home == launched && !action.select && !action.play && !action.eval &&
              action.action == "playmedia" && action.params == Said{one, "resume"} && action.item == video.get());
    shown.playing = "/another.mkv";
    first("also while another one plays", click(play) && action.action == "playmedia");
    shown.playing = one;
    first("the one that plays is shown, and not begun again",
          click(play) && action.calls == 1 && action.action == "fullscreen");
    shown.playing.clear();
    video->SetProperty("Continue.Runs", "true");
    first("an add-on that plays by itself is only run",
          click(play) && !action.calls && action.home == Said{launched[0], "run " + one});
    video->m_strPath = shown.goesOn = "/video/sample.mkv";
    first("a file is never run", click(play) && action.action == "playmedia");
    video->m_strPath = one;
    video->ClearProperty("Continue.Runs");
  }

  // From one page to the next: the window is open already, and has to come back.
  const auto open = [](const std::string& window, const std::string& url)
  {
    action = {};
    CBuiltins::GetInstance().Execute("ActivateWindow(" + window + "," + url + ",return)", {});
  };
  const std::string series = "videodb://tvshows/titles/3/";
  shown = {};
  shown.active = WINDOW_HADES_PAGE;
  shown.page = series;
  open("hadespage", series);
  first("a page from a page", action.home == Said{"page " + series} && !action.window);
  open("videos", series);
  first("another window from a page", action.home.empty() && action.window == 10025);
  open("hadespage", "videodb://tvshows/");
  first("what is no page leaves the one that is open", action.home.empty() && !action.window);
  shown.active = home;
  open("hadespage", series);
  first("a page from Home opens the window", action.home.empty() && action.window == WINDOW_HADES_PAGE &&
        action.params == Said{series, "return"});
  shown = {};
}

void Answers()
{
  using State = CPluginRequest::State;
  const auto listing = [](std::vector<std::string> names)
  {
    trace.onScript = [names]
    {
      for (const auto& name : names)
      {
        const auto item = Entry(name);
        CPluginDirectory::AddItem(1, &item, 1);
      }
    };
  };
  const auto finish = [](Row& row)
  {
    auto& job = Last();
    row.OnJobComplete(queue.jobs.size(), job.DoWork(), &job);
    row.Update(false);
  };

  trace = {};
  auto request = std::make_shared<CPluginRequest>();
  {
    Row row(path, home, request, {});
    row.Update(false);
    answers("loading", request->state == State::LOADING && request->items.empty());
    listing({"a", "b"});
    finish(row);
    answers("ready with its own copies", request->state == State::READY &&
            request->items.size() == 2 && Fetch(row).size() == 2 &&
            request->items[0].get() != Fetch(row)[0].get());
  }
  answers("the answer outlives the row", request->items.size() == 2 && !request->wanted);
  const auto earlier = request->items;

  // An earlier answer is there at once, and is only replaced by another.
  const auto before = queue.jobs.size();
  {
    Row row(path, home, nullptr, earlier);
    answers("known is updating until fetched", row.IsUpdating());
    answers("known at once", row.Update(false) && Fetch(row).size() == 2 && !row.IsUpdating());
    row.Update(true);
    answers("known asks nothing", queue.jobs.size() == before);
    row.Reset();
    row.Update(false);
    answers("a reset row asks", queue.jobs.size() == before + 1 && Fetch(row).empty());
  }
  for (const bool success : {false, true})
  {
    trace = {};
    request = std::make_shared<CPluginRequest>();
    Row row(path, home, request, earlier);
    answers("known while it is asked", row.Update(false) && Fetch(row).size() == 2 &&
            row.IsUpdating() && request->state == State::LOADING);
    trace.success = success;
    finish(row);
    if (success)
      answers("an empty answer replaces it", request->state == State::EMPTY && Fetch(row).empty());
    else
      answers("a failure keeps it", request->state == State::FAILED && Fetch(row).size() == 2 &&
              !row.IsUpdating());
  }

  // An add-on that runs out of time is not listed, even if it ends well.
  trace = {};
  request = std::make_shared<CPluginRequest>();
  {
    Row row(path, home, request, {});
    row.Update(false);
    trace.onScript = [&]
    {
      request->deadline = CPluginRequest::Clock::now();
      const auto item = Entry("late");
      CPluginDirectory::AddItem(1, &item, 1);
    };
    finish(row);
    answers("time limit", trace.cancelled && request->state == State::FAILED && Fetch(row).empty());
  }
  struct Goodbye : CPluginDirectory
  {
    using CPluginDirectory::CPluginDirectory;
    using CPluginDirectory::GetExitTime;
  };
  answers("short goodbye", Goodbye(request).GetExitTime() == 3s &&
          Goodbye().GetExitTime() == 30s);

  // The words reach the script of this row, once, and never a password field.
  for (const bool hidden : {false, true})
  {
    trace = {};
    request = std::make_shared<CPluginRequest>();
    request->text = std::make_shared<CScriptText>("matrix", 60s, CScriptText::Run::BACKGROUND);
    Row row(path, home, request, {});
    row.Update(false);
    std::string text;
    CScriptText::Reply first{}, second{}, stranger{};
    trace.onScript = [&]
    {
      stranger = CScriptText::Answer("plugin.video.test", trace.script + 1, false, text);
      first = CScriptText::Answer("plugin.video.test", trace.script, hidden, text);
      second = CScriptText::Answer("plugin.video.test", trace.script, false, text);
      for (int i = 0; i < 16; ++i)
      {
        const auto item = Entry(std::to_string(i));
        CPluginDirectory::AddItem(1, &item, 16);
      }
    };
    finish(row);
    answers(hidden ? "nothing for a hidden field" : "words for this script",
            first == (hidden ? CScriptText::Reply::DECLINED : CScriptText::Reply::TEXT) &&
            text == (hidden ? "" : "matrix") && request->text->Asked());
    answers("once, and only this script", second == CScriptText::Reply::DECLINED &&
            stranger == CScriptText::Reply::KEYBOARD);
    answers("no full list without its words", Fetch(row).size() == 15);
    // The script can go on once its folder is done.
    answers("nor a keyboard after its list", CScriptText::Answer("plugin.video.test", trace.script, false,
            text) == CScriptText::Reply::DECLINED);
  }

  // A row of Home has no words, and opens no keyboard. Its folder can still be opened whole, there
  // the user is before the add-on.
  for (const bool given : {false, true})
  {
    trace = {};
    request = std::make_shared<CPluginRequest>();
    if (given)
      request->text = std::make_shared<CScriptText>(std::nullopt, 60s, CScriptText::Run::BACKGROUND);
    Row row(path, home, request, {});
    row.Update(false);
    std::string text;
    CScriptText::Reply first{}, second{};
    trace.onScript = [&]
    {
      first = CScriptText::Answer("plugin.video.test", trace.script, false, text);
      second = CScriptText::Answer("plugin.video.test", trace.script, true, text);
      for (int i = 0; i < 16; ++i)
      {
        const auto item = Entry(std::to_string(i));
        CPluginDirectory::AddItem(1, &item, 16);
      }
    };
    finish(row);
    answers("no keyboard over Home", first == CScriptText::Reply::DECLINED &&
            second == CScriptText::Reply::DECLINED && text.empty());
    answers("the full list of a row of Home", Fetch(row).size() == 16 &&
            Fetch(row).back()->GetPath() == path);
  }
  trace = {};

  // A window that opens the same address gets the words, a row does not.
  trace = {};
  const auto offered = std::make_shared<CScriptText>("matrix", 60s);
  CScriptText::Offer(path, offered);
  CFileItemList items;
  std::string text;
  CScriptText::Reply reply{};
  trace.onScript = [&]
  { reply = CScriptText::Answer("plugin.video.test", trace.script, false, text); };
  CPluginDirectory(std::make_shared<CPluginRequest>()).GetDirectory(CURL{path}, items);
  answers("a row does not take what is for a window", reply == CScriptText::Reply::DECLINED);
  CPluginDirectory().GetDirectory(CURL{path + "&page=2"}, items);
  answers("another address", reply == CScriptText::Reply::KEYBOARD);
  CPluginDirectory().GetDirectory(CURL{path}, items);
  answers("the window that was offered them", reply == CScriptText::Reply::TEXT && text == "matrix");
  reply = {};
  CPluginDirectory().GetDirectory(CURL{path}, items);
  answers("not twice", reply == CScriptText::Reply::KEYBOARD && !CScriptText::Waiting());
}

// A list that says how many of it are for a row: that of what goes on
void LongLists()
{
  // Three ways to the same list: a row, one in another order, and that of an add-on that says so
  const auto job = [](std::string url, SortBy by, Token token = {})
  { return CDirectoryJob(std::move(url), "videos", {by}, 15, Row::BrowseMode::AUTO, home, std::move(token)); };
  trace = {};
  trace.films = 5;
  auto row = job("videodb://continuewatching/", SortBy::NONE);
  first("as many as the list says, and the way to the others", row.DoWork() && row.GetItems().size() == 3 && !trace.sorted &&
      row.GetItems()[1]->GetPath() == "1" && row.GetItems()[2]->GetPath() == "videodb://continuewatching/");
  auto other = job("videodb://continuewatching/", SortBy::DATE_ADDED);
  first("in another order, all of them", other.DoWork() && other.GetItems().size() == 5 && trace.sorted == 1);
  trace.onScript = []
  {
    CPluginDirectory::SetProperty(1, "node.row", "1");
    for (int i = 0; i < 3; ++i)
    {
      const auto item = Entry(std::to_string(i));
      CPluginDirectory::AddItem(1, &item, 3);
    }
  };
  auto addon = job(path, SortBy::NONE, std::make_shared<CPluginRequest>());
  first("an add-on does not say it", addon.DoWork() && addon.GetItems().size() == 3);
  trace = {};
}

// A row of a folder of Kodi itself
void OwnFolder()
{
  using State = CPluginRequest::State;
  const std::string folder = "/storage/videos/";
  const auto finish = [](Row& row)
  {
    auto& job = Last();
    row.OnJobComplete(queue.jobs.size(), job.DoWork(), &job);
    row.Update(false);
  };
  trace = {};
  trace.films = 20;
  auto request = std::make_shared<CPluginRequest>();
  {
    Row row(folder, home, request, {});
    row.Update(false);
    finish(row);
    const auto shown = Fetch(row);
    own("no add-on, script or cache", !trace.plugin && !trace.scripts && !trace.cache && trace.path == folder);
    own("the first ones, and all of it", request->state == State::READY && shown.size() == 16 && shown.front()->GetPath() == "0" &&
        shown.back()->GetPath() == folder && shown.back()->GetProperty("node.target").asString() == "videos");
  }
  for (const bool late : {false, true})
  {
    request = std::make_shared<CPluginRequest>();
    Row row(folder, home, request, {});
    row.Update(false);
    trace.success = late;
    if (late)
      trace.onScript = [&] { request->deadline = CPluginRequest::Clock::now(); };
    finish(row);
    own(late ? "too late" : "one that is not there", request->state == State::FAILED && Fetch(row).empty());
  }
  trace = {};
}

void Cancellation()
{
  trace = {};
  Row row(path, home, std::make_shared<CPluginRequest>(), {});
  row.Update(false);
  auto& queued = Last();
  const auto id = queue.jobs.size();
  row.Reset();
  queued.DoWork();
  cancellation("retired before start", queue.cancelled == id && !trace.plugin &&
               !trace.scripts && !trace.cache && queued.GetItems().empty());

  row.Update(false);
  auto& running = Last();
  std::binary_semaphore started(0), resume(0);
  bool single = true, batch = true;
  int copied = -1, copiedLists = -1;
  trace.onScript = [&]
  {
    const auto item = Entry("late");
    CFileItemList items;
    items.Add(std::make_shared<CFileItem>(item));
    started.release();
    resume.acquire();
    const int before = trace.copies;
    single = CPluginDirectory::AddItem(1, &item, 1);
    copied = trace.copies - before;
    const int beforeList = trace.batches;
    batch = CPluginDirectory::AddItems(1, &items, 1);
    copiedLists = trace.batches - beforeList;
  };
  std::thread worker([&] { running.DoWork(); });
  const bool entered = started.try_acquire_for(5s);
  row.Reset();
  row.Update(false);
  auto& next = Last();
  resume.release();
  worker.join();
  cancellation("reset while worker is blocked", entered && !running.Equals(&next) &&
               !next.Equals(&running) && trace.scripts == 1 && trace.cancelled);
  cancellation("single refused before copy", !single && copied == 0);
  cancellation("batch refused before copy", !batch && copiedLists == 0);
  cancellation("no stale thumbnails", !trace.thumbs && running.GetItems().empty());

  // Finish one listing and retire it while its callback is still pending.
  const auto previousId = queue.jobs.size();
  trace.onScript = []
  {
    const auto item = Entry("previous");
    CPluginDirectory::AddItem(1, &item, 1);
  };
  const bool previous = next.DoWork();
  row.Reset();
  row.Update(false);
  auto& current = Last();
  const auto currentId = queue.jobs.size();
  trace.onScript = []
  {
    const auto item = Entry("current");
    CPluginDirectory::AddItem(1, &item, 1);
  };
  const bool success = current.DoWork();
  row.OnJobComplete(currentId, success, &current);
  row.OnJobComplete(previousId, previous, &next);
  row.Update(false);
  const auto visible = Fetch(row);
  cancellation("old callback after new result", previous && success && currentId != previousId &&
               next.GetItems().size() == 1 && visible.size() == 1 && visible[0]->GetPath() == "current");

  trace = {};
  row.Reset();
  row.Update(false);
  auto& partial = Last();
  trace.onScript = []
  {
    const auto item = Entry("interrupted");
    CPluginDirectory::AddItem(1, &item, 2);
    CPluginDirectory::AddItem(1, &item, 2);
  };
  trace.onThumb = [&] { row.Reset(); };
  cancellation("retire during artwork", !partial.DoWork() && trace.thumbs == 1 &&
               !row.IsUpdating() && Fetch(row).empty());

  trace = {};
  const int count = queue.removed;
  {
    Row leaving(path, home, std::make_shared<CPluginRequest>(), {});
    leaving.Update(false);
  }
  Last().DoWork();
  cancellation("destructor retires work", queue.removed == count + 1 && !trace.scripts);
}

void Legacy()
{
  trace = {};
  TiXmlElement element{path};
  Row ordinary(&element, home);
  ordinary.Update(true);
  auto& job = Last();
  standard("regular provider", job.DoWork() && trace.labels > 0 && trace.cache == 1 &&
           trace.path == path && !trace.scripts && job.GetItems().size() == 1);
  standard("node properties", job.GetTarget() == "music" && !job.GetItems().empty() &&
           job.GetItems()[0]->HasVisibleCondition() && job.GetItems()[0]->HasProperty("node.target"));

  for (Source src : {Source::VIDEO, Source::OTHER, Source::MISSING})
  {
    trace = {};
    trace.source = src;
    CFileItemList items;
    const bool ok = CPluginDirectory().GetDirectory(CURL{path}, items);
    standard("normal lookup, fallback and prompt", ok && trace.plugin == 1 && trace.scripts == 1 &&
             trace.unknown == (src != Source::VIDEO) && trace.install == (src == Source::MISSING));
  }
  trace = {};
  CPluginDirectory ordinaryPlugin;
  trace.onScript = [&] { ordinaryPlugin.CancelDirectory(); };
  CFileItemList items;
  ordinaryPlugin.GetDirectory(CURL{path}, items);
  standard("ordinary cancellation", trace.cancelled && trace.scripts == 1);
}

// What a change of the library does to a row: OnEventPublished() says whether it can leave it as it is.
void Library()
{
  using Topic = Row::Topic;
  auto look = [](Row& row, bool nothing)
  {
    trace = {};
    trace.nothing = nothing;
    row.Update(false);
    auto& job = Last();
    row.OnJobComplete(queue.jobs.size(), job.DoWork(), &job);
    row.Update(false);
  };
  for (const char* url : {"special://skin/playlists/inprogress_movies.xsp", "library://video/inprogressshows.xml/",
                          "videodb://recentlyaddedmovies/", "musicdb://recentlyaddedalbums/"})
  {
    TiXmlElement element{url};
    Row row(&element, home);
    look(row, true);
    library("nothing yet", Fetch(row).empty() && !row.IsUpdating());
    library("an empty row takes a change", !row.OnEventPublished(Topic::VIDEO_LIBRARY) &&
            !row.OnEventPublished(Topic::AUDIO_LIBRARY) && !row.IsUpdating());
    // (what CDirectoryAnnouncer does next, for "OnUpdate" and the end of a scan)
    const auto jobs = queue.jobs.size();
    row.OnEventPublished();
    library("one more look", row.IsUpdating());
    look(row, false);
    library("its first item", queue.jobs.size() == jobs + 1 && Fetch(row).size() == 1);
    library("a row with a film takes what is of video", !row.OnEventPublished(Topic::VIDEO_LIBRARY) &&
            row.OnEventPublished(Topic::AUDIO_LIBRARY));
    row.OnEventPublished();
    look(row, true);
    library("empty again, and it still takes a change", Fetch(row).empty() &&
            !row.OnEventPublished(Topic::VIDEO_LIBRARY));
  }
  // Nothing of the library changes what an add-on, a server or a folder answers: they are not asked again.
  for (const char* url : {"plugin://plugin.video.test/none", "smb://server/films/", "/storage/videos/"})
  {
    TiXmlElement element{url};
    Row row(&element, home);
    look(row, true);
    library("an empty row of another source", Fetch(row).empty() && row.OnEventPublished(Topic::VIDEO_LIBRARY) &&
            row.OnEventPublished(Topic::AUDIO_LIBRARY) && !row.IsUpdating());
  }
}
} // namespace

int main()
{
  Access();
  RowTests();
  Answers();
  OwnFolder();
  LongLists();
  Cancellation();
  Legacy();
  Library();
  Actions();
  First();
  std::printf("Video row failures: sources %d/%d, rows %d/%d, answers %d/%d, cancellation %d/%d, regular %d/%d, "
              "library %d/%d, clicks %d/%d, first %d/%d, own %d/%d\n",
              sources.failed, sources.total, rows.failed, rows.total,
              answers.failed, answers.total, cancellation.failed,
              cancellation.total, standard.failed, standard.total, library.failed, library.total, clicks.failed,
              clicks.total, first.failed, first.total, own.failed, own.total);
  return sources.failed || rows.failed || answers.failed || cancellation.failed || standard.failed || library.failed ||
         clicks.failed || first.failed || own.failed;
}
