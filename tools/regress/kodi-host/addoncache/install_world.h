/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */

// What install_test.cpp puts around the installer of the tree under test: folders and files of its
// own in a temporary folder, a database in a file, repositories in memory. Every change of a folder,
// a file or the database is one step, and a test can make any of them fail, or end everything there as
// a crash or a power cut would.
#pragma once
#ifdef NDEBUG
#error This test requires the assertions.
#endif

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <unistd.h>

namespace fs = std::filesystem;

struct Ended
{
};
struct Steps
{
  std::string root;
  int count{0};
  int failAt{0};
  int endAt{0};
  bool power{false}; // it ends because the power does: what isn't synced is lost
  bool ended{false}; // nothing changes any more
  std::set<std::string> dirty; // files whose data isn't on the disk
  std::set<std::string> written; // files whose data is, but not yet where it is
  std::string failed; // the step that has failed
  int profile{0};

  //! \return false if this step fails
  bool Next(const std::string& what)
  {
    if (!ended && ++count == endAt)
    {
      ended = true;
      if (power)
        for (const auto* lost : {&dirty, &written})
          for (const auto& name : *lost)
            if (fs::is_regular_file(name))
              fs::resize_file(name, 0);
    }
    if (ended)
    {
      if (!std::uncaught_exceptions())
        throw Ended{};
      return false;
    }
    if (count == failAt)
    {
      failed = what;
      return false;
    }
    return true;
  }
  void Moved(const std::string& from, const std::string& to)
  {
    for (auto* files : {&dirty, &written})
    {
      std::set<std::string> moved;
      for (const auto& name : *files)
        moved.insert(name.starts_with(from + "/") ? to + name.substr(from.size()) : name);
      *files = std::move(moved);
    }
  }
};
extern Steps steps;

enum
{
  LOGDEBUG,
  LOGINFO,
  LOGWARNING,
  LOGERROR,
  LOGFATAL,
  LOGADDONS
};

struct StringUtils
{
  template<typename... Args>
  static std::string Format(std::string_view text, const Args&... args)
  {
    return std::vformat(text, std::make_format_args(args...));
  }
  static std::string CreateUUID()
  {
    static int serial = 0;
    return std::format("{}-{}", getpid(), ++serial);
  }
  static std::vector<std::string> Split(const std::string& text, const std::string& at)
  {
    std::vector<std::string> parts;
    size_t from = 0;
    for (size_t to; (to = text.find(at, from)) != std::string::npos; from = to + at.size())
      parts.push_back(text.substr(from, to - from));
    parts.push_back(text.substr(from));
    return parts;
  }
  static bool StartsWith(const std::string& text, const std::string& with)
  {
    return text.starts_with(with);
  }
};

struct CLog
{
  inline static bool print = false;
  template<typename... Args>
  static void Log(int, std::string_view text, const Args&... args)
  {
    const auto line = StringUtils::Format(text, args...);
    if (print)
      std::cerr << "      " << line << '\n';
  }
  template<typename... Args>
  static void LogF(int level, std::string_view text, const Args&... args)
  {
    Log(level, text, args...);
  }
  template<typename... Args>
  static void LogFC(int level, int, std::string_view text, const Args&... args)
  {
    Log(level, text, args...);
  }
};

struct CSpecialProtocol
{
  static std::string TranslatePath(const std::string& path)
  {
    const std::string home = "special://home/", database = "special://database/";
    if (path.starts_with(home))
      return steps.root + "/home/" + path.substr(home.size());
    if (path.starts_with(database))
      return std::format("{}/profile{}/{}", steps.root, steps.profile, path.substr(database.size()));
    return path;
  }
  static bool ComparePath(const char*, const char*) { return true; }
};

struct CURL
{
  explicit CURL(std::string path) : text(std::move(path)) {}
  std::string Get() const { return text; }
  std::string text;
};

struct URIUtils
{
  static std::string AddFileToFolder(const std::string& a, const std::string& b)
  {
    return a.ends_with('/') ? a + b : a + "/" + b;
  }
  static void RemoveSlashAtEnd(std::string& path)
  {
    if (path.ends_with('/'))
      path.pop_back();
  }
  static std::string GetFileName(const std::string& path)
  {
    return path.substr(path.rfind('/') + 1);
  }
  static bool IsProtocol(const std::string&, const char*) { return true; }
  static CURL CreateArchivePath(const char*, const CURL& path, const char*) { return path; }
};

struct CFileItem
{
  std::string path;
  bool folder;
  const std::string& GetPath() const { return path; }
  bool IsFolder() const { return folder; }
  void Select(bool) {}
};
struct CFileItemList
{
  std::vector<std::shared_ptr<CFileItem>> items;
  int Size() const { return static_cast<int>(items.size()); }
  auto operator[](int i) const { return items[i]; }
  auto begin() const { return items.begin(); }
  auto end() const { return items.end(); }
  void Clear() { items.clear(); }
};

enum
{
  DIR_FLAG_DEFAULTS = 0,
  DIR_FLAG_NO_FILE_DIRS = 1,
  DIR_FLAG_BYPASS_CACHE = 2
};

namespace XFILE
{
class CFile
{
public:
  static bool Exists(const std::string& path, bool = true)
  {
    return fs::is_regular_file(CSpecialProtocol::TranslatePath(path));
  }
  static bool Delete(const std::string& path)
  {
    const auto name = CSpecialProtocol::TranslatePath(path);
    return steps.Next("delete " + name) && fs::remove(name);
  }
  static bool Rename(const std::string& from, const std::string& to)
  {
    std::error_code error;
    if (!steps.Next("rename " + from + " " + to) || fs::exists(to))
      return false;
    fs::rename(from, to, error);
    if (!error)
      steps.Moved(from, to);
    return !error;
  }
  bool OpenForWrite(const std::string& path, bool)
  {
    m_name = CSpecialProtocol::TranslatePath(path);
    if (!steps.Next("create " + m_name))
      return false;
    std::ofstream(m_name).flush();
    steps.dirty.insert(m_name);
    return true;
  }
  ssize_t Write(const void* data, size_t size)
  {
    // half of it, then the rest
    for (const auto part : {size / 2, size})
    {
      if (!steps.Next("write " + m_name))
        return -1;
      std::ofstream(m_name).write(static_cast<const char*>(data), part);
    }
    return size;
  }
  void Flush()
  {
    if (steps.Next("flush " + m_name))
      steps.dirty.erase(m_name);
  }
  void Close() {}
  ssize_t LoadFile(const std::string& path, std::vector<uint8_t>& buffer)
  {
    std::ifstream in(CSpecialProtocol::TranslatePath(path), std::ios::binary);
    buffer.assign(std::istreambuf_iterator<char>(in), {});
    return buffer.size();
  }

private:
  std::string m_name;
};

struct CDirectory
{
  static bool Exists(const std::string& path, bool = true)
  {
    return fs::is_directory(CSpecialProtocol::TranslatePath(path));
  }
  static bool Create(const std::string& path)
  {
    const auto name = CSpecialProtocol::TranslatePath(path);
    return steps.Next("mkdir " + name) && fs::create_directories(name);
  }
  static bool GetDirectory(const std::string& path, CFileItemList& items, const char*, int)
  {
    const auto name = CSpecialProtocol::TranslatePath(path);
    if (!fs::is_directory(name))
      return false;
    for (const auto& entry : fs::directory_iterator(name))
    {
      const bool folder = entry.is_directory();
      items.items.push_back(std::make_shared<CFileItem>(
          URIUtils::AddFileToFolder(path, entry.path().filename()) + (folder ? "/" : ""), folder));
    }
    std::ranges::sort(items.items, {}, &CFileItem::path);
    return true;
  }
  static bool RemoveRecursive(const std::string& path)
  {
    auto name = CSpecialProtocol::TranslatePath(path);
    URIUtils::RemoveSlashAtEnd(name);
    std::vector<fs::path> all;
    for (const auto& entry : fs::recursive_directory_iterator(name))
      all.push_back(entry.path());
    all.push_back(name);
    std::ranges::sort(all, std::ranges::greater{}, [](const fs::path& p) { return p.string().size(); });
    for (const auto& one : all)
      if (!steps.Next("remove " + one.string()) || !fs::remove(one))
        return false;
    return true;
  }
};
} // namespace XFILE

struct CFileOperationJob
{
  enum Action
  {
    ActionCopy
  };
  CFileOperationJob(Action, const CFileItemList& items, const std::string& to) : m_items(items), m_to(to) {}
  bool DoWork()
  {
    for (const auto& item : m_items)
    {
      std::string from = item->GetPath();
      URIUtils::RemoveSlashAtEnd(from);
      const auto to = m_to + "/" + URIUtils::GetFileName(from);
      if (!steps.Next("unpack " + to))
        return false;
      fs::copy(from, to);
      steps.dirty.insert(to);
    }
    return true;
  }
  const CFileItemList& m_items;
  std::string m_to;
};

namespace ADDON
{
class CAddonVersion
{
public:
  CAddonVersion(int version = 0) : m_version(version) {}
  std::string asString() const { return std::to_string(m_version); }
  auto operator<=>(const CAddonVersion&) const = default;
  int m_version;
};
enum class AddonDisabledReason
{
  NONE = 0,
  USER = 1,
  INCOMPATIBLE = 2
};
enum class AddonType
{
  UNKNOWN,
  REPOSITORY,
  SCRIPT,
  SKIN
};
enum class OnlyEnabled
{
  CHOICE_YES,
  CHOICE_NO
};
enum class DependencyJob
{
  CHOICE_YES,
  CHOICE_NO
};
struct DependencyInfo
{
  std::string id;
  CAddonVersion versionMin, version;
  bool optional;
  DependencyInfo(std::string i, int v, bool o = false)
    : id(std::move(i)), versionMin(v), version(v), optional(o)
  {
  }
};

// What an addon.xml says, in the first file of the folder of the add-on. A second one has its code.
struct Manifest
{
  std::string id;
  int version{0};
  std::vector<DependencyInfo> needs;
  bool binary{false};
};

class IAddon
{
public:
  Manifest m;
  std::string origin;
  const std::string& ID() const { return m.id; }
  const std::string& Name() const { return m.id; }
  const std::string& Origin() const { return origin; }
  CAddonVersion Version() const { return m.version; }
  const std::vector<DependencyInfo>& GetDependencies() const { return m.needs; }
  bool MeetsVersion(const CAddonVersion& low, const CAddonVersion&) const { return !(low > Version()); }
  AddonType MainType() const
  {
    return m.id.starts_with("repository.") ? AddonType::REPOSITORY
           : m.id.starts_with("skin.")     ? AddonType::SKIN
                                           : AddonType::SCRIPT;
  }
  bool HasType(AddonType type) const { return type == AddonType::UNKNOWN || type == MainType(); }
  bool HasMainType(AddonType type) const { return HasType(type); }
  bool IsBinary() const { return m.binary; }
  inline static std::set<std::string> inUse;
  bool IsInUse() const { return inUse.contains(m.id); }
  std::shared_ptr<IAddon> GetRunningInstance() const { return nullptr; }
  void OnPostInstall(bool, bool) {}
};
class CAddonInfo : public IAddon
{
};
class CRepository : public IAddon
{
};
using AddonPtr = std::shared_ptr<IAddon>;
using AddonInfoPtr = std::shared_ptr<CAddonInfo>;
using RepositoryPtr = std::shared_ptr<CRepository>;
using AddonInfoMap = std::map<std::string, AddonInfoPtr, std::less<>>;

struct CAddonBuilder
{
  static AddonPtr Generate(const AddonInfoPtr& info, AddonType type)
  {
    if (!info->HasType(type))
      return nullptr;
    if (info->MainType() != AddonType::REPOSITORY)
      return std::make_shared<IAddon>(*info);
    auto repository = std::make_shared<CRepository>();
    static_cast<IAddon&>(*repository) = *info;
    return repository;
  }
};

struct AddonEvent
{
  std::string what, id;
};
namespace AddonEvents
{
#define EVENT(name) \
  struct name : AddonEvent \
  { \
    explicit name(const std::string& i) : AddonEvent{#name, i} {} \
  }
EVENT(Load);
EVENT(Unload);
EVENT(Enabled);
EVENT(Disabled);
EVENT(ReInstalled);
#undef EVENT
} // namespace AddonEvents
struct Events
{
  std::vector<std::string>& all;
  void HandleEvent(const AddonEvent& event) { all.push_back(event.what + " " + event.id); }
  void Publish(const AddonEvent& event) { HandleEvent(event); }
};

enum
{
  LE_ADDON_ENABLED,
  LE_ADDON_DISABLED
};
inline void LEAddonHook(const AddonPtr&, int)
{
}
void OnPreInstall(const AddonPtr& addon);

struct CAddonManagementEvent
{
  explicit CAddonManagementEvent(auto&&...) {}
};
struct CNotificationEvent
{
  explicit CNotificationEvent(auto&&...) {}
};
enum class EventLevel
{
  Error
};
struct EventLog
{
  void Add(auto&&...) {}
  void AddWithNotification(auto&&...) {}
};

// The table of the installed add-ons. Each change is written at once, and is on the disk then.
class CAddonDatabase
{
public:
  struct Row
  {
    bool enabled;
    int reason;
    std::string origin;
    bool operator==(const Row&) const = default;
  };
  std::map<std::string, Row> rows;
  std::set<std::string> pinned;

  CAddonDatabase() { Read(); }
  static std::string Name() { return CSpecialProtocol::TranslatePath("special://database/addons"); }
  void Read()
  {
    std::ifstream in(Name());
    std::string id;
    Row row;
    while (in >> id >> row.enabled >> row.reason >> row.origin)
    {
      if (id == "pinned")
        pinned.insert(row.origin);
      else
        rows[id] = {row.enabled, row.reason, row.origin == "-" ? "" : row.origin};
    }
  }
  bool Change(const std::string& what, const std::function<void()>& change)
  {
    if (!steps.Next("database: " + what))
      return false;
    change();
    std::ofstream out(Name());
    for (const auto& [id, row] : rows)
      out << id << ' ' << row.enabled << ' ' << row.reason << ' '
          << (row.origin.empty() ? "-" : row.origin) << '\n';
    for (const auto& id : pinned)
      out << "pinned 0 0 " << id << '\n';
    return true;
  }
  bool GetInstallData(const AddonInfoPtr& addon, bool allowMissing = false)
  {
    const auto it = rows.find(addon->ID());
    if (it != rows.end())
      addon->origin = it->second.origin;
    return allowMissing || it != rows.end();
  }
  bool GetDisabled(std::map<std::string, AddonDisabledReason, std::less<>>& disabled)
  {
    for (const auto& [id, row] : rows)
      if (!row.enabled)
        disabled[id] = static_cast<AddonDisabledReason>(row.reason);
    return true;
  }
  bool AddInstalledAddon(const AddonInfoPtr& addon, const std::string& origin, bool& inserted)
  {
    inserted = !rows.contains(addon->ID());
    return !inserted ||
           Change("add " + addon->ID(), [&] { rows[addon->ID()] = {true, 0, origin}; });
  }
  void RemoveInstalledRecord(const std::string& id)
  {
    Change("remove " + id, [&] { rows.erase(id); });
  }
  bool EnableAddon(const std::string& id)
  {
    return Change("enable " + id, [&] { if (rows.contains(id)) rows[id].enabled = true, rows[id].reason = 0; });
  }
  bool DisableAddon(const std::string& id, AddonDisabledReason reason)
  {
    return Change("disable " + id,
                  [&] { if (rows.contains(id)) rows[id].enabled = false, rows[id].reason = int(reason); });
  }
  bool SetOrigin(const std::string& id, const std::string& origin)
  {
    return Change("origin " + id, [&] { rows[id].origin = origin; });
  }
  bool SyncInstalled(const std::set<std::string, std::less<>>& ids, const auto&, const auto&)
  {
    std::map<std::string, Row> now;
    for (const auto& id : ids)
      now[id] = rows.contains(id) ? rows[id] : Row{false, 0, ""};
    if (now == rows)
      return true;
    return Change("sync",
                  [&]
                  {
                    rows = now;
                    std::erase_if(pinned, [&](const auto& id) { return !ids.contains(id); });
                  });
  }
};

struct Rules
{
  void RefreshRulesMap(CAddonDatabase&) {}
};

using VECADDONS = std::vector<AddonPtr>;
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
class CAddonMgr
{
public:
  std::unique_ptr<CAddonDatabase> m_database = std::make_unique<CAddonDatabase>();
  std::unique_ptr<Rules> m_updateRules = std::make_unique<Rules>();
  mutable std::recursive_mutex m_critSection;
  struct Change
  {
    AddonInfoPtr previous;
    bool loaded{false};
    bool inserted{false};
    bool disabled{false};
  };
  AddonInfoMap m_installedAddons;
  std::map<std::string, Change, std::less<>> m_changing;
  uint64_t m_latestScan{0};
  uint64_t m_publishedScan{0};
  std::map<std::string, uint64_t, std::less<>> m_changedThrough;
  std::map<std::string, AddonDisabledReason, std::less<>> m_disabled;
  std::set<std::string, std::less<>> m_systemAddons, m_optionalSystemAddons;
  std::vector<std::string> events;
  Events m_unloadEvents{events}, m_events{events};

  bool FindAddons();
  void FindAddons(AddonInfoMap& result, const std::string& path) const;
  bool RegisterAddon(const std::string&, const std::string&, const CAddonVersion&, AddonPtr*);
  void FinishChange(const std::string&);
  void CancelAddonChange(const std::string&, bool);
  bool UnloadAddon(const std::string&);
  bool LoadAddon(const std::string&, const std::string&, const CAddonVersion&, AddonPtr* = nullptr);
  void RejectAddon(const std::string&);
  void FinishAddonChange(const std::string&);
  AddonInfoPtr GetAddonInfo(const std::string&, AddonType) const;
  bool GetAddon(const std::string&, AddonPtr&, AddonType, OnlyEnabled) const;
  bool GetAddon(const std::string&, AddonPtr&, OnlyEnabled) const;
  bool IsAddonInstalled(const std::string&) const;
  bool IsAddonDisabled(const std::string&) const;
  std::optional<AddonDisabledReason> GetDisabledReason(const std::string&) const;
  bool EnableAddon(const std::string&);
  bool EnableSingle(const std::string&);
  bool DisableAddon(const std::string&, AddonDisabledReason);
  bool UpdateDisabledReason(const std::string&, AddonDisabledReason);
  bool CanAddonBeDisabled(const std::string&);
  bool IsSystemAddon(const std::string&);
  bool IsRequiredSystemAddon(const std::string&);
  bool IsOptionalSystemAddon(const std::string&);
  bool IsCompatible(const std::shared_ptr<const IAddon>&) const;
  bool FindInstallableById(const std::string&, AddonPtr&) const;
  void SortByDependencies(VECADDONS&) const;
  bool SetAddonOrigin(const std::string& id, const std::string& origin, bool)
  {
    m_database->SetOrigin(id, origin);
    if (const auto info = GetAddonInfo(id, AddonType::UNKNOWN))
      m_database->GetInstallData(info);
    return true;
  }
};

enum class AddonRepoUpdateMode
{
  OFFICIAL_ONLY,
  ANY_REPOSITORY
};
struct CAddonSystemSettings
{
  AddonRepoUpdateMode mode{AddonRepoUpdateMode::OFFICIAL_ONLY};
  static CAddonSystemSettings& GetInstance()
  {
    static CAddonSystemSettings settings;
    return settings;
  }
  AddonRepoUpdateMode GetAddonRepoUpdateMode() const { return mode; }
};

// The content of the repositories, and FindDependency() of the tree
class CAddonRepos
{
public:
  using Content = std::map<std::string, AddonPtr, std::less<>>;
  inline static std::map<std::string, std::map<std::string, Manifest>> all;
  static bool IsOfficialRepo(const std::string& id)
  {
    return id == "repository.xbmc.org" || id == "repository.libreelec.tv";
  }
  CAddonRepos();
  bool IsValid() const { return true; }
  bool FindDependency(const std::string&,
                      const std::string&,
                      std::shared_ptr<IAddon>&,
                      std::shared_ptr<CRepository>&) const;
  bool FindDependencyByParentRepo(const std::string&,
                                  const std::string&,
                                  std::shared_ptr<IAddon>&) const;
  bool GetLatestVersionByMap(const std::string&, const Content&, std::shared_ptr<IAddon>&) const;

  Content m_latestOfficialVersions, m_latestPrivateVersions;
  std::map<std::string, Content, std::less<>> m_latestVersionsByRepo;
  const CAddonMgr& m_addonMgr;
};
} // namespace ADDON

struct Strings
{
  std::string Get(int id) const
  {
    return id == 24142 ? "The dependency on {0:s} version {1:s} could not be satisfied."
                       : std::format("#{}", id);
  }
};
struct Resources
{
  Strings strings;
  Strings& GetLocalizeStrings() { return strings; }
};
struct SkinHolder
{
  bool GetSkinInfo() const { return true; }
};
struct JobManager
{
  bool IsRunning() const { return true; }
};
struct CServiceBroker
{
  inline static ADDON::CAddonMgr* manager = nullptr;
  static ADDON::CAddonMgr& GetAddonMgr() { return *manager; }
  static Resources& GetResourcesComponent()
  {
    static Resources resources;
    return resources;
  }
  static ADDON::EventLog* GetEventLog() { return nullptr; }
  static SkinHolder* GetGUI() { return nullptr; }
  static JobManager* GetJobManager()
  {
    static JobManager jobs;
    return &jobs;
  }
};
