// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What the languages of the build are compiled over in buildlang_test.cpp: real folders, in place of special://xbmc and
// special://home, and the least of the services of Kodi.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
inline fs::path g_root;
inline int g_read = 0; // how many addon.xml were read
inline std::string g_language; // the setting
inline bool g_settings = true; // whether there are settings yet

enum
{
  LOGDEBUG,
  LOGINFO,
  LOGWARNING,
  LOGERROR
};
struct CLog
{
  static void Log(auto&&...) {}
};
struct StringUtils
{
  static bool StartsWith(const std::string& s, const std::string& start) { return s.starts_with(start); }
  static bool EqualsNoCase(std::string a, std::string b)
  {
    for (std::string* s : {&a, &b})
      std::ranges::transform(*s, s->begin(), [](unsigned char c) { return std::tolower(c); });
    return a == b;
  }
};
struct URIUtils
{
  static std::string AddFileToFolder(std::string folder, const std::string& file)
  {
    if (!folder.ends_with('/'))
      folder += '/';
    return folder + file;
  }
  static std::string AddFileToFolder(const std::string& folder, const std::string& a, const std::string& b)
  {
    return AddFileToFolder(AddFileToFolder(folder, a), b);
  }
  static void RemoveSlashAtEnd(std::string& path)
  {
    while (path.ends_with('/'))
      path.pop_back();
  }
  static std::string GetFileName(const std::string& path) { return path.substr(path.rfind('/') + 1); }
};
struct CSpecialProtocol
{
  static std::string TranslatePath(const std::string& path)
  {
    const std::string special = "special://";
    return path.starts_with(special) ? (g_root / path.substr(special.size())).string() : path;
  }
  static bool ComparePath(const std::string& a, const std::string& b) { return a == b; }
};
struct CFileUtils
{
  static bool Exists(const std::string& path) { return fs::is_regular_file(CSpecialProtocol::TranslatePath(path)); }
};
struct CFileItem
{
  std::string path;
  std::string GetPath() const { return path; }
};
struct CFileItemList : std::vector<std::shared_ptr<CFileItem>>
{
};
namespace XFILE
{
constexpr int DIR_FLAG_NO_FILE_DIRS = 1;
struct CDirectory
{
  static bool Exists(const std::string& path) { return fs::is_directory(CSpecialProtocol::TranslatePath(path)); }
  static bool GetDirectory(const std::string& path, CFileItemList& items, const std::string&, int)
  {
    for (const auto& entry : fs::directory_iterator(CSpecialProtocol::TranslatePath(path)))
      items.push_back(std::make_shared<CFileItem>(
          CFileItem{URIUtils::AddFileToFolder(path, entry.path().filename().string()) + (entry.is_directory() ? "/" : "")}));
    return true;
  }
};
} // namespace XFILE

namespace ADDON
{
enum class AddonType
{
  UNKNOWN,
  RESOURCE_LANGUAGE,
  SKIN
};
enum class AddonDisabledReason
{
  USER
};
struct CAddonVersion
{
  int x{0};
  std::string asString() const { return std::to_string(x); }
  auto operator<=>(const CAddonVersion&) const = default;
};
struct CAddonInfo
{
  std::string id;
  int version{0};
  AddonType type{AddonType::UNKNOWN};
  std::string path;
  std::string origin;
  const std::string& ID() const { return id; }
  const std::string& Name() const { return id; }
  CAddonVersion Version() const { return {version}; }
  AddonType MainType() const { return type; }
  AddonType Type() const { return type; }
  bool HasType(AddonType other) const { return type == other; }
};
using IAddon = CAddonInfo;
using AddonInfoPtr = std::shared_ptr<CAddonInfo>;
using AddonPtr = AddonInfoPtr;
using VECADDONS = std::vector<AddonPtr>;
using AddonInfoMap = std::map<std::string, AddonInfoPtr, std::less<>>;
inline constexpr const char* ORIGIN_SYSTEM = "system";
struct CAddonBuilder
{
  static AddonPtr Generate(const AddonInfoPtr& info, AddonType) { return info; }
};
struct CAddonInfoBuilder
{
  static AddonInfoPtr Generate(const std::string& path)
  {
    std::ifstream file(fs::path(CSpecialProtocol::TranslatePath(path)) / "addon.xml");
    if (!file)
      return nullptr;
    ++g_read;
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    const auto field = [&text](const std::string& name)
    {
      const size_t at = text.find(name + "=\"");
      const size_t from = at + name.size() + 2;
      return at == std::string::npos ? std::string{} : text.substr(from, text.find('"', from) - from);
    };
    if (field("id").empty())
      return nullptr;
    return std::make_shared<CAddonInfo>(
        CAddonInfo{field("id"), std::stoi(field("version")),
                   field("type") == "language" ? AddonType::RESOURCE_LANGUAGE : AddonType::SKIN, path, ""});
  }
};
// the repositories, as their answers were kept: nothing where no network has been there
inline std::optional<VECADDONS> g_repository;
struct CAddonRepos
{
  bool IsValid() const { return g_repository.has_value(); }
  void GetLatestAddonVersions(VECADDONS& addons) const { addons = *g_repository; }
};
namespace AddonEvents
{
struct ReInstalled
{
  std::string id;
};
} // namespace AddonEvents
} // namespace ADDON

struct CSettings
{
  static constexpr const char* SETTING_LOCALE_LANGUAGE = "locale.language";
  std::string GetString(const std::string& id) const { return id == SETTING_LOCALE_LANGUAGE ? g_language : "?"; }
};
struct CSettingsComponent
{
  std::shared_ptr<CSettings> GetSettings() const { return std::make_shared<CSettings>(); }
};
namespace ADDON
{
class CAddonMgr;
}
struct CServiceBroker
{
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent()
  {
    return g_settings ? std::make_shared<CSettingsComponent>() : nullptr;
  }
  static ADDON::CAddonMgr& GetAddonMgr();
};
