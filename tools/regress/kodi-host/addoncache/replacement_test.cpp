/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */

// Compile the manager, installer and folder operations from the tree under
// test. Only the surrounding services and the data sources are substitutes.
// A payload number can change even when the version number stays the same.
#ifdef NDEBUG
#error This test requires the fixture assertions.
#endif

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <functional>
#include <iostream>
#include <latch>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>
using namespace std;
using Names = set<string, less<>>;
struct CSpecialProtocol
{
  static string TranslatePath(const string& p) { return p.ends_with("temp/") ? "temp" : "home"; }
  static bool ComparePath(const char*, const char*) { return false; }
};
enum
{
  LOGINFO,
  LOGDEBUG,
  LOGERROR,
  LOGWARNING
};
struct CLog
{
  static void Log(auto&&...) {}
  static void LogF(auto&&...) {}
};
struct CAddonVersion
{
  int x;
  string asString() const { return to_string(x); }
  bool operator==(const CAddonVersion&) const = default;
};
enum class OnlyEnabled
{
  CHOICE_YES,
  CHOICE_NO
};
enum class AddonType
{
  UNKNOWN,
  SKIN,
  REPOSITORY
};
struct UI
{
  bool open = true;
  int loaded = 0;
  string selected = "skin.local";
  bool GetSkinInfo() const { return open; }
} ui;
enum class AddonDisabledReason
{
  USER,
  INCOMPATIBLE
};
enum class CheckIncompatible
{
  CHOICE_YES,
  CHOICE_NO
};
struct Info
{
  string id;
  int version;
  int variant;
  string origin = "local";
  bool busy = false;
  string Path() const { return "home/" + id; }
  const string& ID() const { return id; }
  const string& Name() const { return id; }
  const string& Origin() const { return origin; }
  CAddonVersion Version() const { return {version}; }
  bool HasType(AddonType type) const
  {
    return type == AddonType::UNKNOWN || id.starts_with("skin.");
  }
  AddonType MainType() const { return AddonType::SKIN; }
  bool HasMainType(AddonType) const { return false; }
  bool IsBinary() const { return busy; }
  bool IsInUse() const { return busy || ui.selected == id; }
  void OnPostInstall(bool, bool)
  {
    assert(!ui.open);
    ui.open = true;
    ui.loaded = variant;
  }
  inline static shared_ptr<Info> running;
  shared_ptr<Info> GetRunningInstance() const
  {
    return running && running->id == id ? running : nullptr;
  }
};
using AddonInfoPtr = shared_ptr<Info>;
using AddonPtr = AddonInfoPtr;
using AddonInfoMap = map<string, AddonInfoPtr, less<>>;
using VECADDONS = vector<AddonPtr>;
struct CAddonBuilder
{
  static AddonPtr Generate(AddonInfoPtr p, AddonType) { return p; }
};
namespace ADDON
{
using IAddon = Info;
using CRepository = Info;
void OnPreUnInstall(const AddonPtr&)
{
}
void OnPreInstall(const AddonPtr& a)
{
  if (a->HasType(AddonType::SKIN) && a->IsInUse())
    ui.open = false;
}
} // namespace ADDON
namespace AddonEvents
{
struct UnInstalled
{
  string id;
};
struct Unload
{
  string id;
};
struct Load
{
  string id;
};
struct ReInstalled
{
  string id;
};
} // namespace AddonEvents
struct Events
{
  int unload{}, load{}, installed{}, removed{};
  function<void()> onLoad;
  void Publish(AddonEvents::UnInstalled) { ++removed; }
  void HandleEvent(AddonEvents::Unload) { ++unload; }
  void HandleEvent(AddonEvents::Load)
  {
    ++load;
    if (load == 1 && onLoad)
      onLoad();
  }
  void Publish(AddonEvents::ReInstalled) { ++installed; }
};
// Track removal of the install record even when a later scan adds it back.
struct Database
{
  map<string, string, less<>> origin;
  map<string, AddonDisabledReason, less<>> disabled;
  Names rules;
  int lost{}, added{};
  bool writable = true;
  bool readable = true;
  bool GetDisabled(auto& d)
  {
    if (!readable)
      return false;
    d = disabled;
    return true;
  }
  bool missing = false;
  bool GetInstallData(const AddonInfoPtr& a, bool allowMissing = false)
  {
    if (auto it = origin.find(a->id); it != origin.end())
      a->origin = it->second;
    return !missing && (allowMissing || origin.contains(a->id));
  }
  void RemoveInstalledRecord(const string& id)
  {
    origin.erase(id);
    disabled.erase(id);
  }
  bool AddInstalledAddon(const AddonInfoPtr& a, const string& src, bool& inserted)
  {
    if (!writable)
      return false;
    inserted = origin.emplace(a->id, src).second;
    if (inserted)
      ++added;
    return true;
  }
  bool sync = true;
  bool SyncInstalled(const Names& ids, const Names&, const Names&)
  {
    if (!sync)
      return false;
    for (auto it = origin.begin(); it != origin.end();)
    {
      if (!ids.contains(it->first))
      {
        rules.erase(it->first);
        disabled.erase(it->first);
        ++lost;
        it = origin.erase(it);
      }
      else
        ++it;
    }
    for (const auto& id : ids)
      if (origin.emplace(id, "").second)
      {
        ++added;
        disabled[id] = AddonDisabledReason::USER;
      }
    return true;
  }
};
struct Rules
{
  void RefreshRulesMap(Database&) {}
};
struct Gate
{
  latch ready{1}, release{1};
  void wait()
  {
    ready.count_down();
    release.wait();
  }
};
static thread_local Gate* currentGate;
struct Store
{
  map<string, Info> disk;
  mutex io;
  void put(Info a)
  {
    lock_guard l(io);
    disk[a.id] = a;
  }
  void drop(const string& id)
  {
    lock_guard l(io);
    disk.erase(id);
  }
  void list(AddonInfoMap& result)
  {
    {
      lock_guard l(io);
      for (auto& [id, a] : disk)
        result[id] = make_shared<Info>(a);
    }
    if (currentGate)
      currentGate->wait();
  }
};
// (the languages of the build are in buildlang/buildlang_test.cpp: here it brings none)
namespace BUILD_LANGUAGES
{
inline std::string InUse()
{
  return {};
}
inline std::set<std::string, std::less<>> AddTo(const auto&, const std::string&)
{
  return {};
}
} // namespace BUILD_LANGUAGES
// Method bodies come from AddonManager.cpp.
struct CAddonMgr
{
  Database* m_database;
  Rules rules;
  Rules* m_updateRules = &rules;
  Store& store;
  CAddonMgr(Database& d, Store& s) : m_database(&d), store(s) {}
  mutable recursive_mutex m_critSection;
  AddonInfoMap m_installedAddons;
  struct Change
  {
    AddonInfoPtr previous;
    bool loaded{false};
    bool inserted{false};
    bool disabled{false};
  };
  map<string, Change, less<>> m_changing;
  uint64_t m_latestScan{0};
  uint64_t m_publishedScan{0};
  std::map<std::string, uint64_t, std::less<>> m_changedThrough;
  void FinishChange(const std::string& id);
  void CancelAddonChange(const std::string& id, bool restored);
  void RejectAddon(const std::string& id);
  void FinishAddonChange(const std::string& id);
  map<string, AddonDisabledReason, less<>> m_disabled;
  Names m_systemAddons, m_optionalSystemAddons;
  Events m_unloadEvents, m_events;
  void OnPostUnInstall(const string&);
  void RemoveAllUpdateRulesFromList(const string& id) { m_database->rules.erase(id); }
  bool IsAddonDisabled(const string&) const;
  optional<AddonDisabledReason> GetDisabledReason(const string&) const;
  bool DisableAddon(const string& id, AddonDisabledReason reason)
  {
    m_database->disabled[id] = m_disabled[id] = reason;
    return true;
  }
  bool UpdateDisabledReason(const string& id, AddonDisabledReason reason) { return DisableAddon(id, reason); }
  bool IsAddonDisabledExcept(const string& id, AddonDisabledReason) const
  {
    return IsAddonDisabled(id);
  }
  bool GetAddonsInternal(AddonType, VECADDONS&, OnlyEnabled, CheckIncompatible) const;
  // Nothing needs the add-on of this test. The list ends by itself if it is asked for without end.
  mutable int orphanLists = 0;
  VECADDONS GetOrphanedDependencies() const
  {
    const auto addon = GetAddonInfo("skin.local");
    return ++orphanLists < 10 && addon ? VECADDONS{addon} : VECADDONS{};
  }
  bool IsAddonInstalled(const string&) const;
  bool activate = true;
  int attempts = 0;
  bool EnableAddon(const string& id)
  {
    lock_guard g(m_critSection);
    ++attempts;
    if (!activate)
      return true; // The request was accepted, but the add-on is still disabled.
    m_disabled.erase(id);
    m_database->disabled.erase(id);
    return true;
  }
  bool GetAddon(const string&, AddonPtr&, AddonType, OnlyEnabled) const;
  bool GetAddon(const string&, AddonPtr&, OnlyEnabled) const;
  AddonInfoPtr GetAddonInfo(const string&, AddonType = AddonType::UNKNOWN) const;
  bool FindAddon(const string&, const string&, const CAddonVersion&);
  bool RegisterAddon(const string&, const string&, const CAddonVersion&, AddonPtr*);
  bool FindAddons();
  bool UnloadAddon(const string&);
  bool LoadAddon(const string&, const string&, const CAddonVersion&, AddonPtr* = nullptr);
  void FindAddons(AddonInfoMap& result, const string& path) const
  {
    if (path == "special://home/addons")
      store.list(result);
  }
};
struct Resources
{
  int cleared = 0;
  Resources& GetLocalizeStrings() { return *this; }
  void ClearAddonStrings(const string&) { ++cleared; }
};
struct CServiceBroker
{
  static Resources& GetResourcesComponent()
  {
    static Resources res;
    return res;
  }
  inline static CAddonMgr* mgr;
  static UI* GetGUI() { return &ui; }
  static CAddonMgr& GetAddonMgr() { return *mgr; }
};
// No real package, file, script or service. Stop a directory listing after
// taking a snapshot, or run a second listing between the two renames.
struct FileOperations
{
  string destination = "home/skin.local";
  Info package;
  map<string, Info> staged;
  set<int> fail;
  bool incomplete = false, keepBackup = false;
  int moves = 0, serial = 0;
  function<void()> before, gap, after;
  Store& files() { return CServiceBroker::mgr->store; }
} io;
struct CFile
{
  static bool Rename(const string& from, const string& to)
  {
    if (io.moves == 0 && io.before)
      io.before();
    if (io.fail.contains(++io.moves))
      return false;
    auto& files = io.files();
    if (from == io.destination)
    {
      assert(!io.staged.contains(to));
      io.staged.emplace(to, files.disk.at("skin.local"));
      files.drop("skin.local");
      if (io.moves == 1 && io.gap)
        io.gap();
    }
    else
    {
      assert(to == io.destination && !files.disk.contains("skin.local"));
      files.put(io.staged.at(from));
      io.staged.erase(from);
      if (io.after)
        io.after();
    }
    return true;
  }
};
struct CDirectory
{
  static bool Exists(const string& name)
  {
    return name == io.destination ? io.files().disk.contains("skin.local")
                                  : io.staged.contains(name);
  }
  static bool Create(const string& name) { return io.staged.emplace(name, io.package).second; }
  static bool RemoveRecursive(const string& name)
  {
    assert(name.starts_with("temp/"));
    return !io.keepBackup && io.staged.erase(name) == 1;
  }
};
struct StringUtils
{
  static string CreateUUID() { return to_string(++io.serial); }
};
struct URIUtils
{
  static string AddFileToFolder(const string& a, const string& b) { return a + "/" + b; }
};
bool UnpackArchive(const string&, const string&)
{
  return !io.incomplete;
}

constexpr const char *STAGED = ".new", *PREVIOUS = ".old";
#include <FilesystemInstaller.h>
#include <folders.inc>

// What it writes, and what the next start does with it, is in install_test.cpp
class CAddonInstallJournal
{
public:
  struct Entry
  {
    string id, name;
    bool isInstalled;
  };
  bool Write(const vector<Entry>&, const auto&) { return true; }
  bool Remove() { return true; }
};

struct CAddonInstallJob
{
  AddonPtr m_addon, loaded;
  bool canceled = false;
  explicit CAddonInstallJob(Info wanted) : m_addon(make_shared<Info>(wanted))
  {
    io.package = wanted;
  }
  bool DoWork();
};

struct CAddonUnInstallJob
{
  AddonPtr m_addon;
  bool DoWork();
};

struct CAddonInstaller
{
  bool RemoveDependency(const AddonPtr& orphan) const { return CAddonUnInstallJob{orphan}.DoWork(); }
  std::vector<std::string> RemoveOrphanedDepsRecursively() const;
};
#include <replacement.inc>

bool CAddonInstallJob::DoWork()
{
  ADDON::CAddonInstallTransaction transaction;
  if (!transaction.AddBefore(m_addon, nullptr, "local") || canceled || !transaction.Apply({}))
    return false;
  loaded = transaction.GetItems().front().addon;
  return true;
}

const string A = "skin.local", B = "service.local", C = "other.local";
int ver(const AddonPtr& a)
{
  return a ? a->variant : -1;
}
struct Case
{
  Store store;
  Database db;
  CAddonMgr mgr{db, store};
  Case(bool fresh)
  {
    io = {};
    ui = {};
    ui.open = !fresh;
    if (!fresh)
    {
      store.put({A, 1, 1});
      db.origin[A] = "repository.local";
      db.rules.insert(A);
    }
    store.put({B, 1, 1});
    db.origin[B] = "second";
    store.put({C, 1, 1});
    db.origin[C] = "third";
    db.disabled[C] = AddonDisabledReason::USER;
    CServiceBroker::mgr = &mgr;
    assert(mgr.FindAddons());
    assert(ver(mgr.GetAddonInfo(B)) == 1);
  }
};
enum class Order
{
  Quiet,
  Before,
  During,
  Gap,
  After,
  NewFiles
};
int failures = 0;
void check(const string& name, bool good);
void step(string name, Order when, bool same = false, bool fresh = false, bool cancel = false)
{
  Case s(fresh);
  auto& m = s.mgr;
  auto& disk = s.store;
  auto version = [&](const string& id) { return ver(m.GetAddonInfo(id)); };
  Gate gate;
  thread scan;
  auto begin = [&]
  {
    disk.put({B, 2, 2});
    scan = thread(
        [&]
        {
          currentGate = &gate;
          assert(m.FindAddons());
        });
    gate.ready.wait();
  };
  auto finish = [&]
  {
    gate.release.count_down();
    scan.join();
  };
  if (when == Order::Before || when == Order::After)
    begin();
  int visible = -1;
  Info a{A, same ? 1 : 2, 2, "repository.local"};
  CAddonInstallJob job(a);
  io.before = [&]
  {
    if (when == Order::During)
      begin();
    if (when == Order::Before || when == Order::During)
      finish();
    visible = version(A);
  };
  if (when == Order::Gap)
    io.gap = [&]
    {
      begin();
      finish();
      visible = version(A);
    };
  if (when == Order::NewFiles)
    io.after = [&]
    {
      begin();
      finish();
      visible = version(A);
    };
  if (cancel)
    io.fail.insert(1);
  bool rc = job.DoWork();
  if (when == Order::After)
    finish();
  int expected = cancel ? (fresh ? -1 : 1) : 2;
  int saved = version(A);
  int diskValue = disk.disk.contains(A) ? disk.disk.at(A).variant : -1;
  int chosen = ver(job.loaded);
  bool others =
      version(B) == (when == Order::Quiet ? 1 : 2) && m.IsAddonDisabled(C) && !m.IsAddonDisabled(B);
  bool identity = (!fresh || !cancel)
                      ? s.db.origin.contains(A) && s.db.origin.at(A) == "repository.local"
                      : !s.db.origin.contains(A);
  bool state = identity && !s.db.lost && (!s.db.added || fresh) &&
               (fresh || s.db.rules.contains(A)) && !m.IsAddonDisabled(A);
  int unload = m.m_unloadEvents.unload, load = m.m_unloadEvents.load,
      notified = m.m_events.installed;
  CAddonMgr restart(s.db, disk);
  assert(restart.FindAddons());
  bool events = (!cancel || fresh || (ui.open && ui.loaded == 1)) && unload == (!fresh) &&
                load == (!cancel || !fresh) && notified == (!cancel || !fresh);
  bool good = rc == !cancel && visible == -1 && diskValue == expected && saved == expected &&
              chosen == (cancel ? -1 : 2) && others && state && events &&
              ver(restart.GetAddonInfo(A)) == expected;
  check(name, good && io.staged.empty());
}
void check(const string& name, bool good)
{
  cout << (good ? "ok: " : "FAIL: ") << name << '\n';
  failures += !good;
}
void additional()
{
  {
    Case s(false);
    auto& m = s.mgr;
    Gate gate;
    thread slow(
        [&]
        {
          currentGate = &gate;
          assert(m.FindAddons());
        });
    gate.ready.wait();
    s.store.put({A, 3, 3});
    s.store.put({B, 2, 2});
    assert(m.FindAddons());
    gate.release.count_down();
    slow.join();
    check("newer rescan publishes first",
          ver(m.GetAddonInfo(A)) == 3 && ver(m.GetAddonInfo(B)) == 2);
  }
  {
    Case s(false);
    auto& m = s.mgr;
    Gate g1, g2;
    thread first(
        [&]
        {
          currentGate = &g1;
          assert(m.FindAddons());
        });
    g1.ready.wait();
    assert(m.UnloadAddon(A));
    s.store.drop(A);
    thread second(
        [&]
        {
          currentGate = &g2;
          assert(m.FindAddons());
        });
    g2.ready.wait();
    s.store.put({A, 2, 2});
    assert(m.LoadAddon(A, "repository.local", {2}));
    m.FinishAddonChange(A);
    g1.release.count_down();
    first.join();
    bool ok = ver(m.GetAddonInfo(A)) == 2;
    g2.release.count_down();
    second.join();
    check("both unfinished scans protected",
          ok && ver(m.GetAddonInfo(A)) == 2 && !s.db.lost && s.db.rules.contains(A));
    s.store.put({A, 3, 3});
    assert(m.FindAddons());
    check("next genuine change is visible", ver(m.GetAddonInfo(A)) == 3);
  }
  {
    Case s(false);
    auto& m = s.mgr;
    bool a = m.UnloadAddon(A), b = m.UnloadAddon(A), other = m.UnloadAddon(B);
    s.store.put({B, 2, 2});
    assert(m.LoadAddon(B, "second", {2}));
    m.FinishAddonChange(B);
    assert(m.FindAddons());
    check("only competing changes to the same ID rejected",
          a && !b && other && !m.GetAddonInfo(A) && ver(m.GetAddonInfo(B)) == 2);
    m.CancelAddonChange(A, true);
    check("two independent jobs keep their own version",
          ver(m.GetAddonInfo(A)) == 1 && ver(m.GetAddonInfo(B)) == 2 && m.m_unloadEvents.load == 2);
  }
  {
    Case s(false);
    auto& m = s.mgr;
    CAddonInstallJob job({A, 2, 2});
    io.package.version = 3;
    check("mismatched version restores old selection",
          !job.DoWork() && ver(m.GetAddonInfo(A)) == 1 && s.store.disk.contains(A) &&
              s.store.disk.at(A).variant == 1 && ui.loaded == 1 && m.m_events.installed == 1 &&
              m.m_unloadEvents.load == 1 && m.m_unloadEvents.unload == 1);
    CAddonInstallJob later({A, 2, 2});
    check("retry allowed", later.DoWork() && ver(m.GetAddonInfo(A)) == 2);
  }
  {
    Case s(false);
    auto& m = s.mgr;
    CAddonInstallJob job({A, 2, 2});
    io.fail.insert(1);
    io.before = []
    {
      ui.selected = "skin.alternative";
      ui.open = true;
    };
    check("cancel respects a more recent selection",
          !job.DoWork() && ui.selected == "skin.alternative" && !ui.loaded && ui.open &&
              ver(m.GetAddonInfo(A)) == 1);
  }
  {
    Case s(false);
    auto& m = s.mgr;
    m.GetAddonInfo(B)->busy = true;
    check("binary in use stays loaded",
          !m.UnloadAddon(B) && m.IsAddonInstalled(B) && m.m_changing.empty());
  }
  {
    Case s(false);
    auto& m = s.mgr;
    assert(m.UnloadAddon(A));
    s.store.drop(A);
    m.CancelAddonChange(A, false);
    check("restore failure never claims success",
          !m.GetAddonInfo(A) && !m.m_unloadEvents.load && m.m_changing.empty());
  }
}
void rollback()
{
  {
    Case s(false);
    CAddonInstallJob job({A, 2, 2});
    io.fail = {2};
    check("failed second rename restores old folder",
          !job.DoWork() && s.store.disk.contains(A) && s.store.disk.at(A).variant == 1 &&
              ver(s.mgr.GetAddonInfo(A)) == 1 && ui.loaded == 1 && io.staged.empty());
  }
  {
    Case s(false);
    CAddonInstallJob job({A, 2, 2});
    io.fail = {2, 3};
    check("old files survive a failed restore",
          !job.DoWork() && !s.store.disk.contains(A) && !s.mgr.GetAddonInfo(A) && !ui.loaded &&
              io.staged.size() == 2 && io.staged.contains("temp/1.old") &&
              io.staged.at("temp/1.old").variant == 1 && io.staged.contains("temp/1.new"));
  }
  {
    Case s(false);
    CAddonInstallJob job({A, 2, 2});
    s.db.writable = false;
    check("database refusal rolls back the replacement",
          !job.DoWork() && ver(s.mgr.GetAddonInfo(A)) == 1 && s.store.disk.contains(A) &&
              s.store.disk.at(A).variant == 1 && s.db.rules.contains(A) && ui.loaded == 1);
  }
  {
    Case s(false);
    CAddonInstallJob job({A, 2, 2});
    io.incomplete = true;
    check("incomplete unpack keeps the running skin", !job.DoWork() && ui.open && !ui.loaded &&
                                                          !s.mgr.m_unloadEvents.unload &&
                                                          io.staged.empty());
  }
  {
    Case s(false);
    CAddonInstallJob job({A, 2, 2});
    io.keepBackup = true;
    check("cleanup error keeps the accepted version",
          job.DoWork() && ver(s.mgr.GetAddonInfo(A)) == 2 && s.store.disk.contains(A) &&
              s.store.disk.at(A).variant == 2 && io.staged.size() == 1 &&
              io.staged.contains("temp/1.old") && io.staged.at("temp/1.old").variant == 1);
  }
  {
    Case s(false);
    CAddonInstallJob job({A, 2, 2});
    io.staged.emplace("temp/1.new", Info{B, 4, 4});
    check("existing temporary folder is never ours",
          !job.DoWork() && io.staged.contains("temp/1.new") && io.staged.at("temp/1.new").id == B &&
              ui.open && !s.mgr.m_unloadEvents.unload);
  }
}
void uninstall()
{
  {
    Case s(false);
    auto& m = s.mgr;
    Gate gate;
    thread listing(
        [&]
        {
          currentGate = &gate;
          assert(m.FindAddons());
        });
    gate.ready.wait();
    CAddonUnInstallJob job{m.GetAddonInfo(A)};
    auto& resources = CServiceBroker::GetResourcesComponent();
    int cleared = resources.cleared;
    bool removed = job.DoWork();
    gate.release.count_down();
    listing.join();
    check("a late rescan cannot revive a removed skin",
          removed && !m.GetAddonInfo(A) && !s.store.disk.contains(A) && !s.db.rules.contains(A) &&
              !s.db.origin.contains(A) && m.m_events.removed == 1 &&
              resources.cleared == cleared + 1 && m.m_changing.empty());
    s.store.put({A, 4, 4});
    assert(m.FindAddons());
    check("a new local copy is found after removal", ver(m.GetAddonInfo(A)) == 4);
  }
  {
    Case s(false);
    auto& m = s.mgr;
    CAddonUnInstallJob job{m.GetAddonInfo(A)};
    io.fail.insert(1);
    check("failed uninstall restores the catalog",
          !job.DoWork() && m.m_changing.empty() && m.m_unloadEvents.load == 1 &&
              m.m_events.removed == 0 && s.db.rules.contains(A) && ver(m.GetAddonInfo(A)) == 1);
    check("after a failed uninstall the add-on starts again", m.m_events.installed == 1);
  }
  {
    Case s(false);
    auto& m = s.mgr;
    check("an orphan is removed, and those that only it needed are looked for",
          CAddonInstaller{}.RemoveOrphanedDepsRecursively() == vector<string>{A} && !m.GetAddonInfo(A) &&
              !s.store.disk.contains(A) && m.orphanLists == 2);
  }
  {
    // as when the disk can only be read
    Case s(false);
    auto& m = s.mgr;
    for (int move = 1; move < 100; ++move)
      io.fail.insert(move);
    check("an orphan that can't be removed is not tried for ever",
          CAddonInstaller{}.RemoveOrphanedDepsRecursively().empty() && m.orphanLists == 1 && ver(m.GetAddonInfo(A)) == 1);
  }
}
void activation()
{
  // Something has the library of the add-on loaded before the update, or loads it meanwhile.
  for (const bool before : {true, false})
  {
    Case s(false);
    auto& m = s.mgr;
    const auto old = make_shared<Info>(Info{A, 1, 1});
    const auto listed = [&m]
    {
      VECADDONS all;
      m.GetAddonsInternal(AddonType::UNKNOWN, all, OnlyEnabled::CHOICE_YES,
                          CheckIncompatible::CHOICE_YES);
      const auto it = ranges::find(all, A, &Info::id);
      return it == all.end() ? nullptr : *it;
    };
    CAddonInstallJob job({A, 2, 2});
    if (before)
    {
      Info::running = old;
      assert(listed() == old);
    }
    else
      m.m_unloadEvents.onLoad = [&old] { Info::running = old; };
    const bool result = job.DoWork();
    const string when = before ? "an add-on in use" : "an add-on loaded during its update";
    check(when + " is updated",
          result && m.m_unloadEvents.load == 1 && m.m_unloadEvents.unload == 1 &&
              m.m_events.installed == 1 && ver(m.GetAddonInfo(A)) == 2 && s.store.disk.contains(A) &&
              s.store.disk.at(A).variant == 2 && m.m_changing.empty() && io.staged.empty());
    check(when + ": the installer goes on with the new version",
          job.loaded && job.loaded->version == 2);
    check(when + ": the list has the version installed", listed() && listed()->version == 2);
    AddonPtr used;
    check(when + ": who has it keeps it",
          m.GetAddon(A, used, OnlyEnabled::CHOICE_YES) && used == old);
    Info::running.reset();
    check(when + ": the next use has the new version",
          m.GetAddon(A, used, OnlyEnabled::CHOICE_YES) && used->version == 2);
  }
  {
    Case s(false);
    s.db.sync = false;
    s.store.put({B, 2, 2});
    check("a failed sync cannot publish a changed entry",
          !s.mgr.FindAddons() && ver(s.mgr.GetAddonInfo(B)) == 1 && s.mgr.IsAddonDisabled(C));
  }
  {
    Case s(false);
    s.store.put({"new.local", 1, 1});
    s.db.sync = false;
    check("a rejected catalog write cannot publish a new entry",
          !s.mgr.FindAddons() && !s.mgr.GetAddonInfo("new.local") && s.mgr.IsAddonDisabled(C));
    s.db.sync = true;
    check("a later rescan admits the new entry disabled",
          s.mgr.FindAddons() && s.mgr.GetAddonInfo("new.local") &&
              s.mgr.IsAddonDisabled("new.local") && s.mgr.IsAddonDisabled(C));
  }
  {
    Case s(false);
    s.db.missing = true;
    s.store.put({B, 2, 2});
    check("missing metadata preserves the catalog",
          !s.mgr.FindAddons() && ver(s.mgr.GetAddonInfo(B)) == 1 && s.mgr.IsAddonDisabled(C));
    CAddonInstallJob job({A, 2, 2});
    check("a metadata read error stops the replacement",
          !job.DoWork() && ver(s.mgr.GetAddonInfo(A)) == 1 && s.store.disk.contains(A) &&
              s.store.disk.at(A).variant == 1 && ui.loaded == 1 && s.db.rules.contains(A));
  }
  {
    Case s(true);
    CAddonInstallJob job({A, 2, 2});
    auto& m = s.mgr;
    bool ready = false;
    m.m_unloadEvents.onLoad = [&]
    {
      s.db.disabled[A] = AddonDisabledReason::USER;
      assert(m.FindAddons());
      ready = m.IsAddonDisabled(A) && ver(m.GetAddonInfo(A)) == 2;
    };
    check("failed first activation leaves no install record",
          !job.DoWork() && ready && !m.GetAddonInfo(A) && !m.IsAddonDisabled(A) &&
              !s.store.disk.contains(A) && !s.db.origin.contains(A) && !s.db.disabled.contains(A) &&
              !s.db.lost && m.m_unloadEvents.unload == 1 && m.m_unloadEvents.load == 1 &&
              !m.m_events.installed && m.m_changing.empty() && io.staged.empty());
  }
  for (const bool activate : {false, true})
  {
    Case s(false);
    auto& m = s.mgr;
    s.db.disabled[A] = AddonDisabledReason::USER;
    ui.open = false;
    ui.selected = "skin.other";
    assert(m.FindAddons() && m.IsAddonDisabled(A));
    m.activate = activate;
    CAddonInstallJob job({A, 2, 2});
    bool reserved = false;
    m.m_unloadEvents.onLoad = [&]
    {
      s.store.put({B, 3, 3});
      assert(m.FindAddons());
      reserved = m.m_changing.contains(A) && ver(m.GetAddonInfo(A)) == 2;
    };
    bool result = job.DoWork();
    int expected = activate ? 2 : 1;
    check(activate ? "activation keeps the requested update"
                   : "rejected activation preserves disabled version",
          result == activate && m.attempts == 1 && s.store.disk.contains(A) &&
              s.store.disk.at(A).variant == expected && ver(m.GetAddonInfo(A)) == expected &&
              m.IsAddonDisabled(A) != activate && s.db.disabled.contains(A) != activate &&
              !s.db.lost && s.db.rules.contains(A) && ver(m.GetAddonInfo(B)) == 3 &&
              m.m_unloadEvents.load == (activate ? 1 : 2) &&
              m.m_unloadEvents.unload == (activate ? 1 : 2) && !m.m_events.installed &&
              m.m_changing.empty() && io.staged.empty());
    check(activate ? "load event keeps new entry reserved" : "rejected load keeps entry reserved",
          reserved);
  }
  {
    Case s(false);
    auto& m = s.mgr;
    ui.selected = "skin.other";
    CAddonInstallJob job({A, 2, 2});
    m.m_unloadEvents.onLoad = [&]
    {
      s.db.disabled[A] = AddonDisabledReason::USER;
      assert(m.FindAddons());
    };
    check("a disable during load is respected",
          !job.DoWork() && !m.attempts && m.IsAddonDisabled(A) && s.db.disabled.contains(A) &&
              s.store.disk.contains(A) && s.store.disk.at(A).variant == 1 &&
              ver(m.GetAddonInfo(A)) == 1 && !m.m_events.installed && m.m_changing.empty());
  }
  {
    Case s(false);
    s.db.readable = false;
    CAddonInstallJob job({A, 2, 2});
    check("an unreadable disabled list rejects the swap",
          !job.DoWork() && ver(s.mgr.GetAddonInfo(A)) == 1 && s.mgr.IsAddonDisabled(C) &&
              s.store.disk.contains(A) && s.store.disk.at(A).variant == 1 && ui.loaded == 1);
  }
  {
    Case s(false);
    s.db.readable = false;
    check("an unreadable disabled list cannot enable other entries",
          !s.mgr.FindAddons() && s.mgr.IsAddonDisabled(C));
  }
  {
    Case s(false);
    CAddonInstallJob job({A, 2, 2});
    job.canceled = true;
    check("a cancellation after unpack keeps the running skin",
          !job.DoWork() && ui.open && !s.mgr.m_unloadEvents.unload && !io.moves &&
              io.staged.empty() && ver(s.mgr.GetAddonInfo(A)) == 1);
  }
}
// Kodi starts with what the database can still tell. In a session that already
// has a catalog, a failed scan keeps it.
void startup()
{
  {
    Case s(false);
    s.store.put({"new.local", 1, 1});
    s.db.sync = false;
    CAddonMgr m(s.db, s.store);
    check("a full disk does not stop the start",
          m.FindAddons() && ver(m.GetAddonInfo(A)) == 1 && ver(m.GetAddonInfo(B)) == 1 &&
              m.IsAddonDisabled(C) && m.GetAddonInfo(A)->origin == "repository.local");
    check("an add-on that cannot be recorded waits", !m.GetAddonInfo("new.local"));
    s.store.put({B, 2, 2});
    check("a later failed scan keeps the catalog of the start",
          !m.FindAddons() && ver(m.GetAddonInfo(B)) == 1 && m.IsAddonDisabled(C));
    s.db.sync = true;
    check("the waiting add-on is admitted disabled",
          m.FindAddons() && m.GetAddonInfo("new.local") && m.IsAddonDisabled("new.local") &&
              ver(m.GetAddonInfo(B)) == 2);
  }
  {
    Case s(false);
    s.db.readable = false;
    CAddonMgr m(s.db, s.store);
    m.m_systemAddons = {B};
    check("a start without the disabled list keeps the system add-ons",
          m.FindAddons() && ver(m.GetAddonInfo(B)) == 1 && !m.IsAddonDisabled(B));
    check("an unreadable list enables no other add-on at the start",
          !m.GetAddonInfo(A) && !m.GetAddonInfo(C));
  }
  {
    Case s(false);
    s.db.sync = false;
    s.db.origin.erase(B);
    s.db.origin.erase(A);
    CAddonMgr m(s.db, s.store);
    m.m_systemAddons = {B};
    check("a system add-on starts before it has a record",
          m.FindAddons() && ver(m.GetAddonInfo(B)) == 1 && !m.GetAddonInfo(A) &&
              m.IsAddonDisabled(C));
  }
}
int main()
{
  startup();
  activation();
  uninstall();
  additional();
  rollback();
  step("plain", Order::Quiet);
  step("older scan commits before load", Order::Before);
  step("scan starts and ends during unload", Order::During);
  step("scan between the two renames", Order::Gap);
  step("older scan commits after load", Order::After);
  step("new files before load", Order::NewFiles);
  step("same version, new data", Order::Before, true);
  step("first install with older scan", Order::After, false, true);
  step("first install before load", Order::NewFiles, false, true);
  step("failure before file swap", Order::Quiet, false, false, true);
  step("cancel with concurrent scan", Order::During, false, false, true);
  step("first install interrupted", Order::During, false, true, true);
  cout << "REPLACEMENT " << (failures ? "FAILED" : "PASSED") << " (" << failures << " failed)\n";
  return failures ? 1 : 0;
}
