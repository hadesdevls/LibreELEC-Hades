// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// extras_world.h: what Kodi's code of the extras of a disc uses of the rest of Kodi, made here: files on the disk
// (special:// is a folder of the test), addresses, an item, and jobs, each in a thread of its own.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <sys/types.h>

namespace fs = std::filesystem;
enum
{
  LOGDEBUG,
  LOGINFO,
  LOGERROR
};
struct CLog
{
  static void Log(int, const auto&...) {}
  static void LogF(int, const auto&...) {}
};
struct StringUtils
{
  static std::string Format(std::string_view f, const auto&... a)
  {
    return std::vformat(f, std::make_format_args(a...));
  }
};
class CURL
{
public:
  void SetProtocol(const std::string&) {}
  void SetHostName(const std::string& h) { m_host = h; }
  const std::string& GetHostName() const { return m_host; }

private:
  std::string m_host;
};
struct URIUtils
{
  static std::string AddFileToFolder(const std::string& folder, const std::string& file)
  {
    return folder.ends_with('/') ? folder + file : folder + "/" + file;
  }
  static std::string AddFileToFolder(const std::string& folder, const std::string& below, const std::string& file)
  {
    return AddFileToFolder(AddFileToFolder(folder, below), file);
  }
  static bool IsDiscImage(const std::string& p) { return p.ends_with(".iso"); }
  static bool IsPlugin(const std::string& p) { return p.starts_with("plugin://"); }
  static bool IsRemote(const std::string& p) { return p.starts_with("smb://") || p.starts_with("https://"); }
  static bool IsOnLAN(const std::string& p) { return p.starts_with("smb://"); }
};
struct CSpecialProtocol
{
  static std::string TranslatePath(const std::string& p)
  {
    constexpr std::string_view temp = "special://temp/";
    return p.starts_with(temp) ? fs::temp_directory_path().string() + "/" + p.substr(temp.size()) : p;
  }
};
namespace XFILE
{
class CFile
{
public:
  bool Open(const std::string& p)
  {
    m_f.open(p, std::ios::in | std::ios::binary);
    return m_f.is_open();
  }
  bool OpenForWrite(const std::string& p, bool)
  {
    m_f.open(p, std::ios::out | std::ios::binary | std::ios::trunc);
    return m_f.is_open();
  }
  int64_t GetLength()
  {
    m_f.seekg(0, std::ios::end);
    const auto end = m_f.tellg();
    m_f.seekg(0);
    return end;
  }
  ssize_t Read(void* b, size_t n)
  {
    m_f.read(static_cast<char*>(b), static_cast<std::streamsize>(n));
    return m_f.gcount();
  }
  ssize_t Write(const void* b, size_t n)
  {
    m_f.write(static_cast<const char*>(b), static_cast<std::streamsize>(n));
    return m_f ? static_cast<ssize_t>(n) : -1;
  }
  ssize_t LoadFile(const std::string& p, std::vector<uint8_t>& bytes)
  {
    std::ifstream f(p, std::ios::binary);
    bytes.assign(std::istreambuf_iterator<char>(f), {});
    return static_cast<ssize_t>(bytes.size());
  }
  void Close() { m_f.close(); }
  static bool Exists(const std::string& p, bool = true) { return fs::exists(p); }

private:
  std::fstream m_f;
};
struct CDirectory
{
  static bool Create(const std::string& p)
  {
    const std::string bare = p.substr(0, p.find_last_not_of('/') + 1);
    return fs::is_directory(bare) || fs::create_directory(bare);
  }
  static bool RemoveRecursive(const std::string& p) { return fs::remove_all(p) > 0; }
};
} // namespace XFILE

struct CDateTime
{
  std::string GetAsDBDateTime() const { return {}; }
};
class CFileItem
{
public:
  CFileItem(std::string path, bool) : m_path(std::move(path)) {}
  const std::string& GetPath() const { return m_path; }
  const std::string& GetDynPath() const { return m_path; }
  int64_t GetSize() const { return m_size; }
  void SetSize(int64_t size) { m_size = size; }
  CDateTime GetDateTime() const { return {}; }

private:
  std::string m_path;
  int64_t m_size{0};
};
struct CJob
{
  enum PRIORITY
  {
    PRIORITY_DEDICATED
  };
};
class CJobManager
{
public:
  void Submit(std::function<void()> f, CJob::PRIORITY) { m_threads.emplace_back(std::move(f)); }
  void CancelJobs() { m_threads.clear(); }

private:
  std::vector<std::jthread> m_threads;
};
struct CServiceBroker
{
  static inline std::shared_ptr<CJobManager> jobs;
  static std::shared_ptr<CJobManager> GetJobManager() { return jobs; }
  static void RegisterJobManager(const std::shared_ptr<CJobManager>& j) { jobs = j; }
  static void UnregisterJobManager() { jobs.reset(); }
};
namespace UTILS::DISCS
{
inline bool IsBlurayDiscImage(const std::string&)
{
  return false;
}
} // namespace UTILS::DISCS
