// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// world.h: what Kodi's code of the moving photos uses of the rest of Kodi, made here: files on the disk (special:// is a
// folder of the test), items with their properties, the settings, the busy dialog, the player and the library, which
// only count what is asked of them.
#pragma once

#include "threads/CriticalSection.h"
#include "threads/IRunnable.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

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
  static void ToLower(std::string& s)
  {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::tolower(c); });
  }
  static bool EqualsNoCase(std::string a, std::string b) { return ToLower(a), ToLower(b), a == b; }
};
struct URIUtils
{
  static std::string Extension(const std::string& p)
  {
    const size_t dot = p.find_last_of("./");
    return dot == std::string::npos || p[dot] == '/' ? "" : p.substr(dot);
  }
  static bool HasExtension(const std::string& p, std::string list)
  {
    std::string e = Extension(p);
    StringUtils::ToLower(e);
    return !e.empty() && ("|" + list + "|").find("|" + e + "|") != std::string::npos;
  }
  static void RemoveExtension(std::string& p) { p.resize(p.size() - Extension(p).size()); }
  static std::string GetDirectory(const std::string& p) { return p.substr(0, p.rfind('/') + 1); }
  static bool IsInternetStream(const std::string& p) { return p.starts_with("http://") || p.starts_with("https://"); }
};
struct CSpecialProtocol
{
  static inline std::string root;
  static std::string TranslatePath(const std::string& p)
  {
    constexpr std::string_view temp = "special://temp/";
    return p.starts_with(temp) ? root + "/" + p.substr(temp.size()) : p;
  }
};

namespace XFILE
{
enum
{
  DIR_FLAG_DEFAULTS
};
// (reads that count, and the files that cannot be opened)
class CFile
{
public:
  static inline std::vector<std::string> opened;
  static inline std::set<std::string> broken;
  bool Open(const std::string& p)
  {
    opened.push_back(p);
    if (broken.contains(p))
      return false;
    m_f.open(CSpecialProtocol::TranslatePath(p), std::ios::in | std::ios::binary);
    return m_f.is_open();
  }
  bool OpenForWrite(const std::string& p, bool)
  {
    m_f.open(CSpecialProtocol::TranslatePath(p), std::ios::out | std::ios::binary | std::ios::trunc);
    return m_f.is_open();
  }
  int64_t GetLength()
  {
    const auto at = m_f.tellg();
    m_f.seekg(0, std::ios::end);
    const auto end = m_f.tellg();
    m_f.seekg(at);
    return end;
  }
  int64_t Seek(int64_t to)
  {
    m_f.clear();
    m_f.seekg(to);
    return m_f.tellg();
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
  void Close() { m_f.close(); }
  static bool Exists(const std::string& p, bool = true) { return fs::exists(CSpecialProtocol::TranslatePath(p)); }
  static bool Delete(const std::string& p) { return fs::remove(CSpecialProtocol::TranslatePath(p)); }
  static bool Rename(const std::string& a, const std::string& b)
  {
    std::error_code e;
    fs::rename(CSpecialProtocol::TranslatePath(a), CSpecialProtocol::TranslatePath(b), e);
    return !e;
  }

private:
  std::fstream m_f;
};
} // namespace XFILE

struct CVariant
{
  std::string s;
  bool b{false};
  CVariant() = default;
  CVariant(bool v) : b(v) {}
  CVariant(const std::string& v) : s(v) {}
  std::string asString() const { return s; }
  bool asBoolean(bool = false) const { return b; }
};
struct CDateTime
{
  std::string date;
  bool IsValid() const { return !date.empty(); }
  std::string GetAsDBDateTime() const { return date; }
};
struct CBookmark
{
  double timeInSeconds{0}, totalTimeInSeconds{0};
};
struct CVideoInfoTag
{
  int m_iFileId{-1};
};
class CFileItem
{
public:
  CFileItem() = default;
  CFileItem(std::string path, bool folder) : m_path(std::move(path)), m_folder(folder) {}
  const std::string& GetPath() const { return m_path; }
  const std::string& GetDynPath() const { return m_path; }
  std::string GetLabel() const { return m_label; }
  void SetLabel(const std::string& l) { m_label = l; }
  bool IsFolder() const { return m_folder; }
  bool IsPicture() const { return URIUtils::HasExtension(m_path, ".jpg|.jpeg|.heic"); }
  int64_t GetSize() const { return size; }
  const CDateTime& GetDateTime() const { return date; }
  void SetProperty(const std::string& k, const CVariant& v) { m_properties[k] = v; }
  bool HasProperty(const std::string& k) const { return m_properties.contains(k); }
  CVariant GetProperty(const std::string& k) const { return HasProperty(k) ? m_properties.at(k) : CVariant(); }
  CVideoInfoTag* GetVideoInfoTag() { return &m_tag; }
  int64_t size{0};
  CDateTime date;

private:
  std::string m_path, m_label;
  bool m_folder{false};
  std::map<std::string, CVariant> m_properties;
  CVideoInfoTag m_tag;
};
using CFileItemPtr = std::shared_ptr<CFileItem>;
class CFileItemList
{
public:
  void Add(const std::shared_ptr<CFileItem>& i) { m_items.push_back(i); }
  int Size() const { return static_cast<int>(m_items.size()); }
  std::shared_ptr<CFileItem> operator[](int i) const { return m_items.at(i); }
  void Remove(int i) { m_items.erase(m_items.begin() + i); }
  auto begin() const { return m_items.begin(); }
  auto end() const { return m_items.end(); }

private:
  std::vector<std::shared_ptr<CFileItem>> m_items;
};
namespace XFILE
{
struct CDirectory
{
  static bool Create(const std::string& p)
  {
    const std::string real = CSpecialProtocol::TranslatePath(p);
    return fs::exists(real) || fs::create_directories(real.substr(0, real.find_last_not_of('/') + 1));
  }
  static bool Exists(const std::string& p, bool) { return fs::exists(CSpecialProtocol::TranslatePath(p)); }
  static bool RemoveRecursive(const std::string& p) { return fs::remove_all(CSpecialProtocol::TranslatePath(p)) > 0; }
  static bool GetDirectory(const std::string& p, CFileItemList& items, const char*, int)
  {
    for (const auto& e : fs::directory_iterator(CSpecialProtocol::TranslatePath(p)))
      items.Add(std::make_shared<CFileItem>(e.path().string(), e.is_directory()));
    return true;
  }
};
} // namespace XFILE

// ---- of Kodi's own tests (test/TestUtils.h)
inline std::string g_tempfile;
inline XFILE::CFile* XBMC_CREATETEMPFILE(const std::string& extension)
{
  g_tempfile = "special://temp/file" + extension;
  auto* f = new XFILE::CFile;
  f->OpenForWrite(g_tempfile, true);
  return f;
}
inline std::string XBMC_TEMPFILEPATH(XFILE::CFile*) { return g_tempfile; }
inline void XBMC_DELETETEMPFILE(XFILE::CFile* f)
{
  delete f;
  XFILE::CFile::Delete(g_tempfile);
}

struct CSettings
{
  static constexpr const char* SETTING_PICTURES_HADESMOTIONPHOTOS = "pictures.hadesmotionphotos";
  static constexpr const char* SETTING_SLIDESHOW_STAYTIME = "slideshow.staytime";
  static inline bool motion{true};
  bool GetBool(const char*) { return motion; }
  int GetInt(const char*) { return 5; }
};
struct AdvancedSettings
{
  float m_videoIgnorePercentAtEnd{8};
  int m_videoIgnoreSecondsAtStart{180};
};
struct Profile
{
  bool canWriteDatabases() const { return true; }
};
struct ProfileManager
{
  Profile GetCurrentProfile() const { return {}; }
};
struct Settings
{
  std::shared_ptr<CSettings> GetSettings() { return std::make_shared<CSettings>(); }
  std::shared_ptr<AdvancedSettings> GetAdvancedSettings() { return std::make_shared<AdvancedSettings>(); }
  std::shared_ptr<ProfileManager> GetProfileManager() { return std::make_shared<ProfileManager>(); }
};

// ---- the interface: a busy dialog that the user may cancel after some pictures
struct CGUIDialogBusy
{
  static inline int cancelAfter{-1};
  static bool Wait(IRunnable* r, unsigned int, bool)
  {
    if (cancelAfter == 0)
      r->Cancel();
    r->Run();
    return true;
  }
};
struct Messenger
{
  bool IsProcessThread() const { return true; }
};
struct CApplicationStackHelper
{
  std::mutex lock;
  auto Lock() { return std::unique_lock{lock}; }
  uint64_t Generation() const { return 1; }
  bool IsInStack(const CFileItem&) const { return false; }
  bool WasPlayingDiscStack() const { return false; }
  bool UpdateDiscStackAndTimes(const CFileItem&, uint64_t) { return false; }
  void SetStackFileIds(int, uint64_t) { ADD_FAILURE() << "Unexpected stack update"; }
};
struct Components
{
  template<class T>
  std::shared_ptr<T> GetComponent()
  {
    return std::make_shared<T>();
  }
};
namespace PLAYLIST
{
enum class Id { TYPE_NONE };
}
struct PlaylistPlayer
{
  void Reset() {}
  void SetCurrentPlaylist(PLAYLIST::Id) {}
};
struct CServiceBroker
{
  static PlaylistPlayer& GetPlaylistPlayer()
  {
    static PlaylistPlayer player;
    return player;
  }
  static inline bool gui{true};
  static bool GetGUI() { return gui; }
  static Messenger* GetAppMessenger()
  {
    static Messenger m;
    return &m;
  }
  static Settings* GetSettingsComponent()
  {
    static Settings s;
    return &s;
  }
  static Components& GetAppComponents()
  {
    static Components c;
    return c;
  }
};

// a scene that repeats while its picture is set (video/HadesScenes.h)
namespace HADES_SCENES
{
inline bool IsOnlyAScene(const CFileItem& item)
{
  return item.GetProperty("test.scene").asBoolean(false);
}
} // namespace HADES_SCENES

// what "Continue watching" of Home is told
namespace KODI::HOME
{
inline std::vector<std::string> g_leftOff;
inline void LeftOff(const CFileItem& item, const CBookmark&, bool)
{
  g_leftOff.push_back(item.GetPath());
}
inline bool WasLeftAtTheEnd(const CFileItem&, double) { return false; }
} // namespace KODI::HOME

// ---- the player and the library
struct CSaveFileState
{
  static inline std::vector<std::string> kept;
  static void DoWork(CFileItem& item, CBookmark&, bool) { kept.push_back(item.GetPath()); }
};
struct CMediaSettings
{
  static CMediaSettings& GetInstance()
  {
    static CMediaSettings s;
    return s;
  }
  bool DoesMediaStartWindowed() const { return windowed; }
  void SetMediaStartWindowed(bool w) { windowed = w; }
  bool windowed{false};
};
struct Application
{
  std::vector<CFileItem> played;
  bool windowed{false};
  bool opens{true};
  bool cancelled{false};
  bool WasPlaybackCancelled() const { return cancelled; }
  bool PlayFile(const CFileItem& item, const std::string&)
  {
    played.push_back(item);
    windowed = CMediaSettings::GetInstance().DoesMediaStartWindowed();
    return opens;
  }
};
inline Application g_application;
