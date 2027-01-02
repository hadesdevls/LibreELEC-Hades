// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// world.h: what the files of Kodi under test (kept_gen.py) ask of the rest of it: a user's folder on the disk of the test,
// and another computer (smb://) that is a map

#pragma once

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <strings.h>
#include <sys/types.h>

#define LOGDEBUG 0
#define LOGINFO 1
#define LOGWARNING 2
#define LOGERROR 3

namespace world
{
extern std::string folder; //!< special://masterprofile/
extern std::map<std::string, std::string> elsewhere; //!< the files of the other computer
extern std::vector<std::string> log;
extern int opened; //!< the files that were written through CFile
} // namespace world

struct CLog
{
  template<class... Args>
  static void Log(int, std::string_view format, Args&&... args)
  {
    world::log.push_back(std::vformat(format, std::make_format_args(args...)));
  }
  template<class... Args>
  static void LogF(int level, std::string_view format, Args&&... args)
  {
    Log(level, format, args...);
  }
};

struct StringUtils
{
  static bool EqualsNoCase(const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) == 0; }
  static int CompareNoCase(const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()); }
  static void ToLower(std::string& s) { std::ranges::transform(s, s.begin(), ::tolower); }
  static void ToUpper(std::string& s) { std::ranges::transform(s, s.begin(), ::toupper); }
  static std::vector<std::string> Split(const std::string&, const std::string&) { return {}; }
  template<class... Args>
  static std::string Format(std::string_view format, Args&&... args)
  {
    return std::vformat(format, std::make_format_args(args...));
  }
};

class CURL
{
public:
  explicit CURL(std::string path) : m_path(std::move(path)) {}
  std::string Get() const { return m_path; }
  static std::string GetRedacted(const std::string& path) { return path; }
  static std::string Decode(const std::string& path) { return path; }

private:
  std::string m_path;
};

struct URIUtils
{
  static std::string SubstitutePath(const std::string& path) { return path; }
  static std::string AddFileToFolder(const std::string& folder, const std::string& file)
  {
    return folder + (folder.ends_with('/') ? "" : "/") + file;
  }
};

struct CSpecialProtocol
{
  static std::string TranslatePath(const std::string& path)
  {
    const std::string master = "special://masterprofile/";
    return path.starts_with(master) ? world::folder + "/" + path.substr(master.size()) : path;
  }
  static void SetProfilePath(const std::string&) {}
};

class CDirectoryCache
{
public:
  void AddFile(const CURL&) {}
};
inline CDirectoryCache g_directoryCache;

namespace XFILE
{
class CFile
{
public:
  static bool Exists(const std::string& path) { return world::elsewhere.contains(path); }
  static bool Delete(const std::string& path)
  {
    world::elsewhere.erase(path);
    return remove(CSpecialProtocol::TranslatePath(path).c_str()) == 0;
  }
  ssize_t LoadFile(const std::string& path, std::vector<uint8_t>& all)
  {
    const auto it = world::elsewhere.find(path);
    if (it == world::elsewhere.end())
      return 0;
    all.assign(it->second.begin(), it->second.end());
    return static_cast<ssize_t>(all.size());
  }
  bool OpenForWrite(const std::string& path, bool)
  {
    ++world::opened;
    m_path = path;
    world::elsewhere[path].clear();
    return true;
  }
  ssize_t Write(const void* text, size_t size)
  {
    world::elsewhere[m_path].append(static_cast<const char*>(text), size);
    return static_cast<ssize_t>(size);
  }
  void Flush() {}
  enum class Property
  {
    CONTENT_CHARSET
  };
  std::string GetProperty(int) const { return {}; }

private:
  std::string m_path;
};
struct FileProperty
{
  static constexpr int CONTENT_CHARSET = 0;
};
struct CDirectory
{
  static bool Exists(const std::string&) { return true; }
};
} // namespace XFILE

//! (the one that the two documents look for: an entity of XML)
class CRegExp
{
public:
  enum Mode
  {
    asciiOnly
  };
  CRegExp(bool, Mode, const char*) {}
  int RegFind(const std::string& text, size_t at, int)
  {
    for (const std::string_view one : {"&amp;", "&lt;", "&gt;", "&quot;", "&apos;", "&#"})
      if (std::string_view(text).substr(at).starts_with(one))
        return 0;
    return -1;
  }
};
struct CCharsetDetection
{
  static bool DetectXmlEncoding(const std::string&, std::string& found)
  {
    found = "UTF-8";
    return true;
  }
};
struct CUtf8Utils
{
  static bool isValidUtf8(const std::string&) { return true; }
};
struct CCharsetConverter
{
  bool ToUtf8(const std::string&, const std::string& from, std::string& to, bool)
  {
    to = from;
    return true;
  }
};
inline CCharsetConverter g_charsetConverter;
struct CLangInfo
{
  std::string GetGuiCharSet() const { return "UTF-8"; }
};
inline CLangInfo g_langInfo;

inline constexpr int TIME_FORMAT_GUESS = 0;
class CDateTime
{
public:
  static CDateTime GetCurrentDateTime() { return {}; }
  std::string GetAsLocalizedDate(bool) const { return "1/1/2027"; }
  std::string GetAsLocalizedTime(int) const { return "12:00"; }
  std::string GetAsDBDate() const { return {}; }
  std::string GetAsDBDateTime() const { return {}; }
  void SetFromDBDate(const std::string&) {}
  void SetFromDBDateTime(const std::string&) {}
  void Reset() {}
  bool IsValid() const { return true; }
};
