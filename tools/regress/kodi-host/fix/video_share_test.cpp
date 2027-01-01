/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Return to Videos after full-screen playback. The generator inserts Kodi's
 * code at the marked sections. Simulate the wait and receive one directory
 * at a time. Cancelled work may finish after the browser has moved on.
 */
#include "filesystem/DirectoryHistory.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using std::string;
const string shareRoot = "smb://media/films/";
const string folderPath = shareRoot + "A/";
constexpr int WINDOW_FULLSCREEN_VIDEO = 12005, WINDOW_VIDEO_NAV = 10025, WINDOW_INVALID = -1;
constexpr int GUI_MSG_WINDOW_INIT = 1, GUI_MSG_WINDOW_DEINIT = 2, GUI_MSG_RETURN_TO_VIDEO_SHARE = 3;
constexpr int GUI_MSG_NOTIFY_ALL = 4, GUI_MSG_UPDATE_PATH = 5;
constexpr int GUI_MSG_LIST_MEDIA_DIRECTORY = 6, LOGINFO = 1, LOGERROR = 2;
int checks{}, failed{};
void Check(bool valid, const string& what)
{
  ++checks;
  std::cout << (valid ? "ok: " : "FAIL: ") << checks << " " << what << '\n';
  if (!valid)
    ++failed;
}

struct CLog
{
  template<typename... T>
  static void Log(T...) {}
};
struct CGUIMessage
{
  CGUIMessage(int m, int, int, int64_t a = 0, int64_t b = 0) : msg(m), first(a), second(b) {}
  int msg;
  int64_t first, second;
  string path;
  int GetMessage() const { return msg; }
  int GetParam1() const { return static_cast<int>(first); }
  int64_t GetParam1AsI64() const { return first; }
  int GetParam2() const { return static_cast<int>(second); }
  void SetStringParam(const string& value) { path = value; }
  const string& GetStringParam(int) const { return path; }
};
struct Source
{
  string strPath;
  bool locked{false};
  const Source& GetLockInfo() const { return *this; }
  bool IsLocked() const { return locked; }
};
struct Reply
{
  int error{};
  int ms{};
  bool cancel{};
};
struct Session
{
  std::vector<Source> roots{{shareRoot}};
  std::deque<CGUIMessage> posted;
  std::deque<Reply> replies;
  std::deque<bool> choices;
  std::vector<string> rows{"unrelated", "movie B", "movie A"};
  std::function<void()> during, atPrompt, late;
  int profile{1}, attempts{}, rootsRead{}, direct{}, prompts{}, logins{}, errors{}, cacheLookups{};
  bool failOnUrl{}, active{true}, stopping{}, busy{}, login{}, mismatch{}, substituted{}, ifSlow{true};
  std::map<string, std::vector<string>> disc; // what a listing of over a second left there
  void Run(std::function<void()>& callback)
  {
    if (callback)
      std::exchange(callback, {})();
  }
} session;
struct Clock
{
  static inline std::chrono::milliseconds nowMs{};
  static auto now() { return nowMs; }
};

struct CURL
{
  string path;
  explicit CURL(string value) : path(std::move(value))
  {
    if (session.failOnUrl)
      throw std::logic_error("Unexpected URL parsing");
  }
  bool operator==(const CURL&) const = default;
  string Get() const { return path; }
  string GetRedacted() const { return {}; }
  string GetUserName() const { return path.find('@') != string::npos ? path.substr(6, 1) : ""; }
  string GetDomain() const { return path.ends_with("/domain") ? "D" : ""; }
  string GetPassWord() const { return path.ends_with("/replaced") ? "test" : ""; }
  string GetProtocol() const { return "smb"; }
  string GetHostName() const
  {
    const auto start = path.find('@') == string::npos ? 6u : 8u;
    return path.substr(start, path.find('/', start) - start);
  }
  string GetShareName() const
  {
    const auto slash = path.find('/', 6);
    return slash == string::npos ? "" : path.substr(slash + 1, path.find('/', slash + 1) - slash - 1);
  }
  string GetOptions() const { return path.find('?') != string::npos ? "opt" : ""; }
  string GetProtocolOptions() const { return path.find('|') != string::npos ? "opt" : ""; }
  void SetUserName(const string&) {}
  void SetPassword(const string&) {}
  bool HasOption(const string&) const { return false; }
  bool IsProtocol(const string& protocol) const { return path.starts_with(protocol + "://"); }
};

namespace StringUtils
{
const string Empty;
bool StartsWithNoCase(const string& value, const string& prefix) { return value.starts_with(prefix); }
string ToLower(string value)
{
  for (char& c : value)
    if (c >= 'A' && c <= 'Z')
      c = char(c + 'a' - 'A');
  return value;
}
}
namespace URIUtils
{
string SubstitutePath(const string& value) { return session.substituted ? "" : value; }
bool IsPlugin(const string& value) { return value.starts_with("plugin://"); }
bool IsProtocol(const string& value, const string& type) { return value.starts_with(type + "://"); }
bool PathEquals(const string& a, const string& b, bool = false) { return a == b; }
void AddSlashAtEnd(string& s)
{
  if (!s.empty() && !s.ends_with('/'))
    s.push_back('/');
}
void RemoveSlashAtEnd(string& s)
{
  if (s.ends_with('/'))
    s.pop_back();
}
bool PathHasParent(const string& path, string root)
{
  if (root.empty())
    return false;
  if (path == root)
    return true;
  AddSlashAtEnd(root);
  return path.starts_with(root);
}
} // namespace URIUtils

// @history@

struct CServiceBroker
{
  static CServiceBroker* GetGUI()
  {
    static CServiceBroker instance;
    return &instance;
  }
  static CServiceBroker* GetAppMessenger() { return GetGUI(); }
  static CServiceBroker* GetSettingsComponent() { return GetGUI(); }
  static CServiceBroker& GetResourcesComponent() { return *GetGUI(); }
  CServiceBroker& GetWindowManager() { return *this; }
  CServiceBroker& GetLocalizeStrings() { return *this; }
  string Get(int) { return {}; }
  CServiceBroker* GetProfileManager() { return this; }
  int GetCurrentProfileId() { return session.profile; }
  bool IsProcessThread() { return true; }
  void SendThreadMessage(CGUIMessage msg, int) { session.posted.push_back(std::move(msg)); }
};
struct CMediaSourceSettings
{
  static CMediaSourceSettings& GetInstance()
  {
    static CMediaSourceSettings data;
    return data;
  }
  auto* GetSources(const string& type) { return type == "video" ? &session.roots : nullptr; }
};
struct CPasswordManager
{
  // @revision@
  std::weak_ptr<const SmbVideoAccount> m_videoAccount;
  std::atomic<uint64_t> m_videoRevision{0};
  std::map<string, string> m_temporaryCache, m_permanentCache;
  std::mutex m_critSection;
  bool m_loaded{true};
  static CPasswordManager& GetInstance()
  {
    static CPasswordManager instance;
    return instance;
  }
  string GetLookupPath(const CURL&) const;
  string GetServerLookup(const string&) const;
  void Save() {}
  void Load() {}
  void SaveAuthenticatedURL(const CURL&, bool);
  void Clear();
};
// @account@

struct CGUIDialogYesNo
{
  static bool ShowAndGetInput(int heading, int error, int question, const string&)
  {
    if (heading != 220 || error != 15301 || question != 24080)
      throw std::logic_error("Unexpected question");
    ++session.prompts;
    session.Run(session.atPrompt);
    if (session.choices.empty())
      return false;
    bool answer = session.choices.front();
    session.choices.pop_front();
    return answer;
  }
};
struct CGUIDialogBusy
{
  using Work = std::function<void(const std::atomic<bool>&)>;
  static bool WaitDetached(Work work, int delay, bool allowCancel)
  {
    if (delay != 100 || !allowCancel)
      throw std::logic_error("Uncancellable wait");
    const Reply reply = session.replies.empty() ? Reply{} : session.replies.front();
    Clock::nowMs += std::chrono::milliseconds(reply.ms);
    if (reply.cancel)
    {
      session.late = [work] { work(std::atomic<bool>{true}); };
      return false;
    }
    work(std::atomic<bool>{false});
    session.Run(session.during);
    return true;
  }
};
struct Value
{
  string text;
  bool enabled{};
  Value& operator=(bool b)
  {
    enabled = b;
    return *this;
  }
  const string& asString() const { return text; }
  bool asBoolean() const { return enabled; }
};
struct Requirements
{
  Value type, retry;
  Value& operator[](const string& key) { return key == "type" ? type : retry; }
  const Value& operator[](const string& key) const { return key == "type" ? type : retry; }
};

namespace fmt
{
string runtime(const string& s) { return s; }
string format(const string&, int) { return {}; }
}
struct SMBCCTX
{
};
struct SMBCFILE
{
} opened;
struct Client
{
  template<typename Function>
  void Call(SMBCCTX& context, const Function& call)
  {
    call(&context);
  }
} smb;
SMBCFILE* OpenDir(SMBCCTX*, const char*)
{
  ++session.attempts;
  if (session.attempts > 8)
    throw std::logic_error("Unbounded retry");
  if (session.replies.empty())
    return &opened;
  const int error = session.replies.front().error;
  session.replies.pop_front();
  if (error >= 0)
    errno = error;
  return error ? nullptr : &opened;
}
auto smbc_getFunctionOpendir(SMBCCTX*)
{
  return OpenDir;
}

struct IDirectory
{
  Requirements m_requirements;
  // @retry@
  void SetErrorDialog(int, const char*)
  {
    m_requirements = {};
    m_requirements.type.text = "error";
  }
  void RequireAuthentication(const CURL&)
  {
    m_requirements = {};
    m_requirements.type.text = "authenticate";
  }
  bool ProcessRequirements()
  {
    if (m_requirements.type.text == "authenticate")
    {
      ++session.logins;
      if (std::exchange(session.login, false))
      {
        session.Run(session.atPrompt);
        CPasswordManager::GetInstance().SaveAuthenticatedURL(CURL("smb://a@media/films"), false);
        return true;
      }
    }
    else
      ++session.errors;
    return false;
  }
  int Open(CURL urlIn)
  {
    SMBCCTX context;
    SMBCFILE* dir = nullptr;
    bool guest = true;
    string s;
    constexpr int DIR_FLAG_ALLOW_PROMPT = 4, m_flags = DIR_FLAG_ALLOW_PROMPT;
    errno = ECONNRESET;
    // @error@
    return dir ? 1 : -1;
  }
};

struct CFileItem
{
  explicit CFileItem(string label) : name(std::move(label)) {}
  string name;
  void SetPath(const string&) {}
  void SetFolder(bool) {}
  bool IsParentFolder() const { return name == ".."; }
  void SetIsShareOrDrive(bool) {}
};
using CFileItemPtr = std::shared_ptr<CFileItem>;

struct CFileItemList
{
  string path;
  std::vector<CFileItemPtr> rows;
  explicit CFileItemList(string value = {}) : path(std::move(value)) {}
  const string& GetPath() const { return path; }
  void SetPath(const string& value) { path = value; }
  void Clear() { rows.clear(); }
  void Assign(const CFileItemList& incoming) { *this = incoming; }
  int GetObjectCount() const { return static_cast<int>(rows.size()); }
  void Copy(const CFileItemList& incoming, bool copy = true)
  {
    path = incoming.path;
    if (copy)
      rows = incoming.rows;
  }
  void Append(const CFileItemList& items)
  {
    rows.insert(rows.end(), items.rows.begin(), items.rows.end());
  }
  bool GetFastLookup() const { return false; }
  void SetFastLookup(bool) {}
  void AddFront(CFileItemPtr item, int) { rows.insert(rows.begin(), item); }
  bool IsEmpty() const { return rows.empty(); }
  int Size() const { return static_cast<int>(rows.size()); }
  CFileItemPtr Get(int i) const { return rows.at(i); }
  void Remove(int i) { rows.erase(rows.begin() + i); }
  string GetContent() const { return "videos"; }
  bool CacheToDiscIfSlow() const { return session.ifSlow; }
  bool Load(int)
  {
    ++session.cacheLookups;
    const auto kept = session.disc.find(path);
    if (kept == session.disc.end())
      return false;
    for (const auto& row : kept->second)
      rows.emplace_back(std::make_shared<CFileItem>(row));
    return true;
  }
  bool Save(int)
  {
    auto& kept = session.disc[path];
    kept.clear();
    for (const auto& row : rows)
      kept.push_back(row->name);
    return true;
  }
};

namespace XFILE
{
struct CDirectory
{
  static bool WouldWait(const CURL&) { return session.busy; }
};
struct CVirtualDirectory
{
  enum class ListingResult { LISTED, FAILED, CANCELLED };
  std::shared_ptr<IDirectory> m_pDir;
  auto GetDirImpl() { return m_pDir; }
  void ReleaseDirImpl() { m_pDir.reset(); }
  bool GetDirectory(const CURL& url, CFileItemList& list, bool, bool keep)
  {
    list.path = url.path;
    if (list.path.empty())
    {
      ++session.rootsRead;
      return true;
    }
    if (url.IsProtocol("smb"))
    {
      if (!keep)
        ++session.direct;
      if (!m_pDir)
        m_pDir = std::make_shared<IDirectory>();
      if (m_pDir->Open(url) < 0)
      {
        list.rows.push_back(std::make_shared<CFileItem>("movie partial"));
        return false;
      }
    }
    if (session.mismatch)
      list.path += "other/";
    for (const auto& row : session.rows)
      list.rows.push_back(std::make_shared<CFileItem>(row));
    return true;
  }
  ListingResult GetDirectoryKeepingGuiAlive(const CURL& url, CFileItemList& items,
                                            bool bUseFileDirectories, bool keepImpl)
  {
    if (!url.IsProtocol("smb"))
      return GetDirectory(url, items, bUseFileDirectories, keepImpl) ? ListingResult::LISTED
                                                                    : ListingResult::FAILED;
    // @listing@
  }
};
} // namespace XFILE

// (the rows of Home take what an add-on lists; none is listed here)
namespace KODI::HOME
{
void Listed(const string&, int) {}
} // namespace KODI::HOME

struct Application
{
  bool IsStopping() const { return session.stopping; }
} g_application;
struct CGUIWindow
{
  virtual ~CGUIWindow() = default;
  virtual void OnInitWindow() { session.active = true; }
  virtual void SaveSelectedItemInHistory() {}
  bool OnMessage(CGUIMessage& message)
  {
    if (message.msg == GUI_MSG_WINDOW_INIT)
      OnInitWindow();
    else if (message.msg == GUI_MSG_WINDOW_DEINIT)
    {
      SaveSelectedItemInHistory();
      session.active = false;
    }
    return true;
  }
};
struct View
{
  int selected{1};
  int GetSelectedItem() const { return selected; }
  void SetSelectedItem(int index) { selected = index; }
};
struct CGUIMediaWindow : CGUIWindow
{
  struct VideoShare;
  std::shared_ptr<VideoShare> m_videoShare;
  XFILE::CVirtualDirectory m_rootDir;
  CDirectoryHistory m_history;
  CFileItemList contents{folderPath};
  CFileItemList* m_vecItems{&contents};
  View m_viewControl;
  Value filter{"movie"};
  int id{WINDOW_VIDEO_NAV}, m_iLastControl{};
  bool m_listingCancelled{}, m_backgroundLoad{true}, m_canFilterAdvanced{}, m_listing{};
  std::vector<std::string> m_hideParentOf; // (no skin asks for it here: ux/folder_filter.cpp tries it)
  bool m_isFirstEntry{}, m_skipParentItem{};
  std::vector<string> m_deferredPathUpdates;
  void ResendDeferredPathUpdates();
  unsigned int m_profileGeneration{}, m_itemsProfile{};
  // @opening@
  string m_strFilterPath, m_startDirectory;
  struct Filter { void Reset() {} } m_filter;
  CGUIMediaWindow()
  {
    contents.rows.push_back(std::make_shared<CFileItem>(".."));
    contents.rows.push_back(std::make_shared<CFileItem>("movie A"));
    m_history.AddPath(shareRoot);
    m_history.AddPath(folderPath);
  }
  int GetID() const { return id; }
  bool IsActive() const { return session.active; }
  bool UseFileDirectories() const { return true; }
  const Value& GetProperty(const string&) const { return filter; }
  void SetProperty(const string&, const string& text) { filter.text = text; }
  void RemoveDiscCache(const string& folder) { session.disc.erase(folder); }
  void ClearFileItems() { contents.Clear(); }
  void SetInitialVisibility() {}
  void RestoreControlStates() { RestoreSelectedItemFromHistory(); }
  void SetHistoryForPath(const string& path) { m_history.AddPath(path); }
  string GetRootPath() const { return {}; }
  bool CanContainFilter(const string&) { return false; }
  string RemoveParameterFromPath(const string& path, const string&) const { return path; }
  void UpdateButtons() {}
  int GetFocusedControlID() const { return 0; }
  void GetDirectoryHistoryString(CFileItem* item, string& label) const { label = item->name; }
  void OnFilterItems(const string& text)
  {
    std::erase_if(contents.rows, [&](const auto& row)
      { return row->name != ".." && !row->name.starts_with(text); });
  }
  bool GetDirectoryItems(CURL&, CFileItemList&, bool);
  bool GetDirectory(const string&, CFileItemList&);
  bool Update(const string&, bool = true);
  bool Refresh(bool = false);
  void OnInitWindow() override;
  bool OnMessage(CGUIMessage&);
  void SaveSelectedItemInHistory() override;
  void RestoreSelectedItemFromHistory();
  int GetFirstItemIndex() const;
  void Leave(int next = WINDOW_FULLSCREEN_VIDEO)
  {
    CGUIMessage close(GUI_MSG_WINDOW_DEINIT, 0, 0, next);
    OnMessage(close);
  }
  void Return(int previous = WINDOW_INVALID)
  {
    CGUIMessage open(GUI_MSG_WINDOW_INIT, 0, 0, previous, GetID());
    OnMessage(open);
  }
  void Dispatch()
  {
    while (!session.posted.empty())
    {
      auto message = session.posted.front();
      session.posted.pop_front();
      OnMessage(message);
    }
  }
  bool Restored() const
  {
    return contents.path == folderPath && contents.Size() == 3 &&
           contents.Get(0)->name == ".." && contents.Get(1)->name == "movie B" &&
           contents.Get(2)->name == "movie A" && filter.text == "movie" &&
           m_viewControl.selected == 2 && !m_isFirstEntry && session.rootsRead == 0 &&
           session.cacheLookups == 1 && session.direct == 0;
  }
};
// @browser@

void Cycle(CGUIMediaWindow& window)
{
  window.Leave();
  window.Return();
  window.Dispatch();
}
void Returns()
{
  for (bool busy : {false, true})
  {
    for (int code : {0, ECONNABORTED, ECONNREFUSED, ECONNRESET, ENETDOWN, ENETRESET,
                     ENETUNREACH, ENOTCONN, EHOSTUNREACH, EPIPE, ETIMEDOUT})
    {
      session = {};
      session.busy = busy;
      session.replies = {{code, 99}};
      CGUIMediaWindow window;
      window.Leave();
      window.Return();
      Check(window.contents.IsEmpty() && session.posted.size() == 1 && !session.attempts,
            "release items before returning");
      window.Dispatch();
      Check(window.Restored() && session.attempts == (code ? 2 : 1) && !session.prompts &&
                !session.logins && !session.errors, "return, filter and select after transport error");
      Check(window.m_history.RemoveParentPath() == folderPath &&
                window.m_history.RemoveParentPath() == shareRoot, "one entry and its parent");
    }
  }

  for (int ms : {99, 100, 8000})
    for (bool accept : {false, true})
    {
      session = {};
      session.replies = {{ECONNRESET, ms}, {ECONNRESET, 5}};
      if (ms >= 100)
        session.replies.pop_back();
      session.choices = {accept};
      CGUIMediaWindow window;
      Cycle(window);
      Check(session.attempts == (ms >= 100 ? 1 : 2) + accept && session.prompts == 1 &&
                (accept ? window.Restored() : window.contents.path.empty()),
            "one quick retry and an explicit choice");
    }

  for (int code : {-1, ENOENT, ENOTDIR, ENODEV, EIO, ENOMEM, EACCES, EPERM, EAGAIN, EINVAL, EINVAL + 8192})
  {
    session = {};
    session.replies = {{code}};
    CGUIMediaWindow window;
    Cycle(window);
    const bool auth = code == EACCES || code == EPERM || code == EAGAIN || code == EINVAL ||
                      code == EINVAL + 8192;
    Check(session.attempts == 1 && !session.prompts && session.logins == auth &&
              session.errors == !auth && window.contents.path.empty(), "no retry on other errors");
  }
  session = {};
  session.replies = {{EACCES}};
  session.login = true;
  CGUIMediaWindow window;
  Cycle(window);
  Check(session.attempts == 2 && session.logins == 1 && !session.prompts &&
            window.contents.path == folderPath && window.contents.Size() == 4 &&
            window.filter.text.empty() && window.m_viewControl.selected == 0,
        "new login uses its own listing and selection");
}

void Discard()
{
  for (int cancelAt : {1, 2})
  {
    session = {};
    if (cancelAt == 2)
      session.replies.push_back({ECONNRESET});
    session.replies.push_back({0, 100, true});
    CGUIMediaWindow window;
    Cycle(window);
    Check(session.attempts == cancelAt - 1 && session.late && !session.prompts &&
              window.contents.path.empty(), "Back leaves the pending read");
    session.Run(session.late);
    Check(session.attempts == cancelAt && window.contents.path.empty() && window.contents.IsEmpty(),
          "late result ignored");
  }

  for (int moment : {0, 1, 2})
  {
    for (int reason : {0, 1, 2, 3, 4, 5, 6, 7})
    {
      session = {};
      CGUIMediaWindow window;
      auto change = [&]
      {
        switch (reason)
        {
          case 0: ++session.profile; break;
          case 1: session.roots.clear(); break;
          case 2: session.roots[0].locked = true; break;
          case 3: session.substituted = true; break;
          case 4: CPasswordManager::GetInstance().Clear(); break;
          case 5: CPasswordManager::GetInstance().SaveAuthenticatedURL(CURL("smb://b@media/films"), false); break;
          case 6: session.roots[0].strPath = "smb://media/"; break;
          case 7: session.roots.push_back({folderPath, true}); break;
        }
      };
      window.Leave();
      window.Return();
      if (moment == 0)
        change();
      else if (moment == 1)
        session.during = change;
      else
      {
        session.replies = {{ECONNRESET, 200}};
        session.choices = {true};
        session.atPrompt = change;
      }
      window.Dispatch();
      Check(session.attempts == (moment > 0) && session.prompts == (moment == 2) &&
                window.contents.path.empty() && window.contents.IsEmpty(), "revalidate the destination");
    }
  }

  for (int reason : {0, 1, 2, 3, 4})
  {
    session = {};
    CGUIMediaWindow window;
    session.during = [&]
    {
      switch (reason)
      {
        case 0: window.Leave(WINDOW_INVALID); break;
        case 1: session.stopping = true; break;
        case 2: window.contents.SetPath("elsewhere"); break;
        case 3: session.active = false; break;
        case 4: window.Update("elsewhere"); break;
      }
    };
    Cycle(window);
    Check(!window.m_videoShare && session.attempts == 1 && !session.rootsRead &&
              (reason == 2 || reason == 4 ? window.contents.path == "elsewhere"
                                          : window.contents.IsEmpty()), "a later navigation wins");
  }
  session = {};
  session.mismatch = true;
  CGUIMediaWindow mismatch;
  Cycle(mismatch);
  Check(mismatch.contents.path.empty() && mismatch.contents.IsEmpty(), "wrong folder returned");

  session = {};
  CGUIMediaWindow window;
  window.Leave();
  window.Return();
  auto old = session.posted.at(0);
  window.Leave();
  window.Return();
  window.OnMessage(old);
  Check(!session.attempts && window.m_videoShare, "previous return message ignored");
  session.posted.clear();

  session = {};
  CGUIMediaWindow inactive;
  inactive.Leave();
  inactive.Return();
  session.active = false;
  inactive.Dispatch();
  Check(!inactive.m_videoShare && !session.attempts && !session.rootsRead,
        "release a request before it starts");

  session = {};
  CGUIMediaWindow moved;
  session.during = [&]
  {
    moved.Leave();
    moved.Return();
  };
  Cycle(moved);
  Check(session.attempts == 2 && !session.rootsRead && !moved.m_videoShare &&
            moved.contents.path == folderPath && moved.contents.Size() == 3,
        "a new return supersedes one in flight");
}

void OtherRoutes()
{
  for (const string path : {"movie/", "nfs://media/films/", "https://media/films/", "videodb://movies/",
                            "playlistvideo://", "smb://", "smb://media/", "smb://media/filmset/",
                            "smb://a@media/films/", "smb://media/films/?opt", "smb://media/films/|opt"})
  {
    session = {};
    CGUIMediaWindow window;
    window.contents.path = path;
    session.failOnUrl = !path.starts_with("smb://");
    window.Leave();
    session.failOnUrl = false;
    window.Return();
    window.Dispatch();
    Check(session.posted.empty() && !window.m_videoShare && window.contents.path == path &&
              session.cacheLookups == 1 && window.filter.text.empty(), "other routes unaffected");
  }
  for (int reason : {0, 1, 2, 3})
  {
    session = {};
    CGUIMediaWindow window;
    if (reason == 0)
      window.id = 10001;
    if (reason == 1)
      session.roots.clear();
    window.Leave(reason == 2 ? WINDOW_INVALID : WINDOW_FULLSCREEN_VIDEO);
    window.Return(reason == 3 ? 10000 : WINDOW_INVALID);
    Check(session.posted.empty() && !window.m_videoShare && session.direct == 1,
          "ordinary window activation");
  }
  // An ordinary activation on a busy share must defer the listing only.
  // Closing or navigating elsewhere before delivery must cancel that work.
  for (int action : {0, 1, 2})
  {
    session = {};
    session.busy = true;
    CGUIMediaWindow busy;
    busy.Return(10000);
    if (session.attempts || session.posted.size() != 1 ||
        session.posted.front().msg != GUI_MSG_LIST_MEDIA_DIRECTORY ||
        session.posted.front().first != busy.m_mediaOpening || !busy.m_listingPending)
      throw std::logic_error("Expected one deferred listing");
    if (action == 1)
      busy.Leave(WINDOW_INVALID);
    if (action == 2)
      busy.Update(shareRoot + "B/");
    const bool pending = busy.m_listingPending;
    busy.Dispatch();
    if (pending != (action == 0) || session.attempts != (action != 1) || busy.m_listingPending ||
        (action == 1 && busy.m_mediaOpening != 0) ||
        (action == 2 && busy.contents.GetPath() != shareRoot + "B/"))
      throw std::logic_error("A late listing must not supersede navigation");
  }
  session = {};
  CGUIMediaWindow window;
  session.rows = {"movie B"};
  Cycle(window);
  Check(window.m_viewControl.selected == 1 && window.contents.Size() == 2 &&
            window.contents.Get(1)->name == "movie B", "selection after removal");
  session = {};
  CGUIMediaWindow large;
  session.rows.insert(session.rows.begin(), 10000, "movie another");
  Cycle(large);
  Check(session.attempts == 1 && large.contents.Size() == 10003 &&
            large.m_viewControl.selected == 10002 && !large.m_videoShare, "large folder read once");
}

void Identity()
{
  auto& accounts = CPasswordManager::GetInstance();
  const CURL account("smb://a@media/films/movieA");
  const CURL same("smb://a@media/films/movieB");
  const CURL other("smb://b@media/another/file");
  const CURL alias("smb://a@other/films/movieB");
  const CURL changed("smb://b@media/films/movieB");
  for (int mode : {0, 1, 2, 3, 4, 5, 6, 7, 8})
  {
    accounts.Clear();
    accounts.SaveAuthenticatedURL((mode == 6 || mode == 7) ? other : account, false);
    session = {};
    CGUIMediaWindow window;
    window.Leave();
    switch (mode)
    {
      case 0: accounts.SaveAuthenticatedURL(same, false); break;
      case 1: accounts.SaveAuthenticatedURL(other, false); break;
      case 2: accounts.SaveAuthenticatedURL(alias, false); break;
      case 3: accounts.SaveAuthenticatedURL(changed, false); break;
      case 4: accounts.SaveAuthenticatedURL(CURL("smb://a@media/films/domain"), false); break;
      case 5: accounts.SaveAuthenticatedURL(CURL("smb://a@media/films/replaced"), false); break;
      case 6: accounts.SaveAuthenticatedURL(CURL("smb://b@media/third/file"), false); break;
      case 7: accounts.SaveAuthenticatedURL(CURL("smb://a@media/third/file"), false); break;
      case 8: accounts.SaveAuthenticatedURL(CURL("smb://b@mediaother/films/movieB"), false); break;
    }
    window.Return();
    window.Dispatch();
    if (mode < 3 || mode == 6 || mode == 8)
      Check(window.Restored(), "same login, another folder or another server");
    else
      Check(!session.attempts && window.contents.path.empty(), "changed login");
  }
}

void LeaveDuringDialog()
{
  for (int moment : {0, 1})
  {
    session = {};
    auto& accounts = CPasswordManager::GetInstance();
    accounts.Clear();
    accounts.SaveAuthenticatedURL(CURL("smb://a@media/films"), false);
    CGUIMediaWindow window;
    auto move = [&]
    {
      window.Leave();
      window.Return();
    };
    session.login = true;
    session.replies = {{EACCES}};
    if (moment)
      session.atPrompt = move;
    else
      session.during = move;
    Cycle(window);
    Check(session.logins == moment && session.attempts == 2 && !session.rootsRead &&
              !window.m_videoShare && window.contents.path == folderPath && window.contents.Size() == 3,
          moment ? "later request survives the login dialog" : "later request before the dialog");
  }
}

// A folder that takes over a second to list opens from the listing kept on disc,
// as on every other return to the window. The server is not asked again.
void Kept()
{
  for (bool busy : {false, true})
  {
    session = {};
    session.busy = busy;
    session.disc[folderPath] = session.rows;
    session.replies = {{ECONNRESET, 8000}};
    CGUIMediaWindow window;
    Cycle(window);
    Check(window.Restored() && !session.attempts && !session.prompts &&
              session.disc.contains(folderPath), "listing kept on disc used at once");
    Cycle(window);
    Check(!session.attempts && window.contents.Size() == 3, "and again on the next return");
  }
  for (int ms : {1000, 1001})
  {
    session = {};
    session.replies = {{0, ms}};
    CGUIMediaWindow window;
    Cycle(window);
    Check(window.Restored() && session.disc.contains(folderPath) == (ms > 1000) &&
              (ms <= 1000 || session.disc[folderPath] == session.rows), "a slow listing is kept");
    Cycle(window);
    Check(session.attempts == (ms > 1000 ? 1 : 2) && window.contents.Size() == 3,
          "only a slow folder skips the server");
  }
  session = {};
  session.ifSlow = false;
  session.replies = {{0, 8000}};
  CGUIMediaWindow never;
  Cycle(never);
  Check(never.Restored() && session.disc.empty(), "a listing that refuses the disc is not kept");
  for (int reason : {0, 1})
  {
    session = {};
    session.disc[folderPath] = session.rows;
    CGUIMediaWindow window;
    window.Leave();
    window.Return();
    if (reason == 0)
      ++session.profile;
    else
      session.roots[0].locked = true;
    window.Dispatch();
    Check(!session.attempts && !session.cacheLookups && window.contents.path.empty() &&
              window.contents.IsEmpty(), "kept listing not opened for another profile or a locked source");
  }
}

int main()
{
  Identity();
  Returns();
  Discard();
  OtherRoutes();
  LeaveDuringDialog();
  Kept();
  std::cout << (failed ? "CHECKS FAILED: " : "ALL PASSED: ")
            << checks - failed << " of " << checks << '\n';
  return failed ? 1 : 0;
}
