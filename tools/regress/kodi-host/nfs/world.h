// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// world.h: what Kodi's NFS client uses of the rest of Kodi, made here: the settings, the log, the jobs (each on a
// thread of its own), the names of hosts, the URL of a share and the list of a folder.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>

using DWORD = uint32_t;

// ---- the log: what is said at warning and above is kept
enum
{
  LOGDEBUG,
  LOGINFO,
  LOGWARNING,
  LOGERROR,
  LOGFATAL
};
class CLog
{
public:
  static inline std::mutex lock;
  static inline std::vector<std::string> said;
  static inline int least{LOGWARNING};
  static std::string Text(const std::string& v) { return v; }
  static std::string Text(const char* v) { return v; }
  template<typename T>
    requires std::is_arithmetic_v<T>
  static std::string Text(T v)
  {
    return std::to_string(v);
  }
  template<typename... A>
  static void Log(int level, const std::string& format, A&&... args)
  {
    if (level < least)
      return;
    std::vector<std::string> values{Text(args)...};
    std::string text;
    size_t next = 0;
    for (size_t i = 0; i < format.size(); ++i)
    {
      if (format[i] != '{')
      {
        text += format[i];
        continue;
      }
      i = format.find('}', i);
      text += next < values.size() ? values[next++] : "?";
    }
    std::lock_guard guard(lock);
    said.push_back(text);
  }
  static bool Said(const std::string& part)
  {
    std::lock_guard guard(lock);
    return std::ranges::any_of(said, [&part](const auto& s) { return s.find(part) != s.npos; });
  }
};
#define LogF(level, ...) Log(level, __VA_ARGS__)

// ---- settings
class CAdvancedSettings
{
public:
  uint32_t m_nfsTimeout{30};
  int m_nfsRetries{-1};
  unsigned int m_nfsMaxConnections{4};
};
class CSettings
{
public:
  int version{3};
  int chunk{128};
  int GetInt(const std::string& id) const { return id == "nfs.version" ? version : chunk; }
};
class CSettingsComponent
{
public:
  std::shared_ptr<CAdvancedSettings> advanced{std::make_shared<CAdvancedSettings>()};
  std::shared_ptr<CSettings> settings{std::make_shared<CSettings>()};
  std::shared_ptr<CAdvancedSettings> GetAdvancedSettings() const { return advanced; }
  std::shared_ptr<CSettings> GetSettings() const { return settings; }
};

// ---- the databases: SQLite in memory, with the tables that are asked
extern "C"
{
  int sqlite3_open(const char*, void**);
  int sqlite3_exec(void*, const char*, int (*)(void*, int, char**, char**), void*, char**);
  char* sqlite3_mprintf(const char*, ...);
  void sqlite3_free(void*);
}
class CDatabase
{
public:
  virtual ~CDatabase() = default;
  static inline bool canOpen{true};
  virtual void* Handle() const = 0;
  bool Open() { return canOpen; }
  template<typename... A>
  std::string PrepareSQL(std::string sql, A... args) const
  {
    for (size_t at = 0; (at = sql.find("%s", at)) != sql.npos;)
      sql[at + 1] = 'q'; // as CDatabase does
    char* out = sqlite3_mprintf(sql.c_str(), args...);
    const std::string prepared(out);
    sqlite3_free(out);
    return prepared;
  }
  int GetSingleValueInt(const std::string& query) const
  {
    int value = 0;
    if (sqlite3_exec(
            Handle(), query.c_str(),
            [](void* to, int, char** columns, char**)
            {
              *static_cast<int*>(to) = std::atoi(columns[0]);
              return 0;
            },
            &value, nullptr) != 0)
      CLog::Log(LOGFATAL, "SQL that fails: {}", query);
    return value;
  }
  static void* New(const char* tables)
  {
    void* db = nullptr;
    sqlite3_open(":memory:", &db);
    sqlite3_exec(db, tables, nullptr, nullptr, nullptr);
    return db;
  }
};
class CVideoDatabase : public CDatabase
{
public:
  void* Handle() const override
  {
    static void* db = New("CREATE TABLE path (idPath integer primary key, strPath text);"
                          "CREATE TABLE files (idFile integer primary key, idPath integer, strFilename text)");
    return db;
  }
};
class CMusicDatabase : public CDatabase
{
public:
  void* Handle() const override
  {
    static void* db = New("CREATE TABLE path (idPath integer primary key, strPath text);"
                          "CREATE TABLE song (idSong integer primary key, idPath integer, strFileName text)");
    return db;
  }
};
class CViewDatabase : public CDatabase
{
public:
  void* Handle() const override
  {
    static void* db = New("CREATE TABLE view (idView integer primary key, window integer, path text)");
    return db;
  }
};

// ---- jobs
class CJob
{
public:
  enum PRIORITY
  {
    PRIORITY_LOW,
    PRIORITY_NORMAL,
    PRIORITY_DEDICATED
  };
  virtual ~CJob() = default;
  virtual bool DoWork() = 0;
  virtual const char* GetType() const { return ""; }
};
class IJobCallback;
class CJobManager
{
public:
  std::atomic<int> running{0};
  void Submit(std::function<void()> work, CJob::PRIORITY = CJob::PRIORITY_LOW)
  {
    ++running;
    std::thread(
        [this, work = std::move(work)]() mutable
        {
          work();
          work = nullptr;
          --running;
        })
        .detach();
  }
  void AddJob(CJob* job, IJobCallback*, CJob::PRIORITY = CJob::PRIORITY_LOW)
  {
    Submit([job = std::shared_ptr<CJob>(job)] { job->DoWork(); });
  }
};

class CDNSNameCache
{
public:
  bool Lookup(const std::string& host, std::string& ip)
  {
    ip = host == "nas" ? "127.0.0.1" : host;
    return true;
  }
};

class CServiceBroker
{
public:
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent()
  {
    static auto settings = std::make_shared<CSettingsComponent>();
    return settings;
  }
  static std::shared_ptr<CJobManager> GetJobManager()
  {
    static auto jobs = std::make_shared<CJobManager>();
    return jobs;
  }
  static std::shared_ptr<CDNSNameCache> GetDNSNameCache()
  {
    static auto names = std::make_shared<CDNSNameCache>();
    return names;
  }
};

// ---- text and URLs
class StringUtils
{
public:
  static std::string ToLower(std::string s)
  {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
  }
  static bool EqualsNoCase(const std::string& a, const std::string& b)
  {
    return ToLower(a) == ToLower(b);
  }
  static bool EndsWith(const std::string& s, const std::string& end) { return s.ends_with(end); }
  static bool StartsWith(const std::string& s, const std::string& start)
  {
    return s.starts_with(start);
  }
  template<typename... A>
  static std::string Format(std::format_string<A...> format, A&&... args)
  {
    return std::format(format, std::forward<A>(args)...);
  }
};
class URIUtils
{
public:
  static void AddSlashAtEnd(std::string& s)
  {
    if (!s.ends_with('/'))
      s += '/';
  }
  static void RemoveSlashAtEnd(std::string& s)
  {
    while (s.ends_with('/') && !s.ends_with("://"))
      s.pop_back();
  }
  static bool PathHasParent(std::string path, std::string parent, bool = false)
  {
    AddSlashAtEnd(parent);
    AddSlashAtEnd(path);
    return path.starts_with(parent);
  }
};

class CURL
{
public:
  CURL() = default;
  explicit CURL(const std::string& url)
  {
    const size_t p = url.find("://");
    if (p == url.npos)
      return;
    protocol = url.substr(0, p);
    const size_t s = url.find('/', p + 3);
    host = url.substr(p + 3, s == url.npos ? url.npos : s - p - 3);
    if (const size_t c = host.find(':'); c != host.npos)
    {
      port = std::stoi(host.substr(c + 1));
      host.resize(c);
    }
    if (s != url.npos)
      file = url.substr(s + 1);
  }
  void Reset() { *this = CURL(); }
  void SetPort(int p) { port = p; }
  void SetProtocol(const std::string& p) { protocol = p; }
  void SetHostName(const std::string& h) { host = h; }
  void SetFileName(const std::string& f) { file = f.starts_with('/') ? f.substr(1) : f; }
  const std::string& GetHostName() const { return host; }
  const std::string& GetFileName() const { return file; }
  std::string GetShareName() const { return file.substr(0, file.find('/')); }
  std::string Get() const
  {
    return protocol + "://" + host + (port ? ":" + std::to_string(port) : "") + "/" + file;
  }

private:
  std::string protocol, host, file;
  int port{0};
};

class CVariant
{
public:
  CVariant() = default;
  template<typename T>
  CVariant(const T&)
  {
  }
  CVariant& operator[](const std::string&) { return *this; }
  const CVariant& operator[](const std::string&) const { return *this; }
  void clear() {}
  bool empty() const { return true; }
  std::string asString() const { return ""; }
  bool asBoolean() const { return false; }
  bool operator==(const char*) const { return false; }
};

// ---- the list of a folder
namespace KODI::TIME
{
struct FileTime
{
  DWORD lowDateTime{0};
  DWORD highDateTime{0};
};
inline int FileTimeToLocalFileTime(const FileTime* from, FileTime* to)
{
  *to = *from;
  return 1;
}
} // namespace KODI::TIME
class CFileItem
{
public:
  explicit CFileItem(const std::string& l) : label(l) {}
  void SetPath(std::string p) { path = std::move(p); }
  void SetDateTime(const KODI::TIME::FileTime&) {}
  void SetDateTime(int) {}
  void SetFolder(bool f) { folder = f; }
  void SetSize(int64_t s) { size = s; }
  template<typename T>
  void SetProperty(const std::string& name, const T& value)
  {
    if constexpr (std::is_convertible_v<T, std::string>)
      texts[name] = value;
    else
      numbers[name] = value;
  }
  std::string label, path;
  bool folder{false};
  int64_t size{0};
  std::map<std::string, int64_t> numbers;
  std::map<std::string, std::string> texts;
};
class CFileItemList
{
public:
  std::vector<std::shared_ptr<CFileItem>> items;
  void AddItems(std::vector<std::shared_ptr<CFileItem>> more)
  {
    items.insert(items.end(), more.begin(), more.end());
  }
};
#ifndef __stat64
#define __stat64 stat64
#endif
