// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// world.h: what the files of Kodi under test (outside_gen.py) ask of the rest of it: a few settings, one of which takes
// away a text that the interface is reading, a skin with its settings, and a list of profiles

#pragma once

#include "LockMode.h"
#include "messaging/ApplicationMessenger.h"
#include "messaging/IMessageTarget.h"
#include "profiles/Profile.h"
#include "threads/CriticalSection.h"
#include "threads/Event.h"
#include "threads/SingleLock.h"
#include "threads/Thread.h"
#include "utils/Variant.h"
#include "utils/log.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <strings.h>

// ---------------------------------------------------------------------------------- the application
struct CWinSystemBase
{
  CCriticalSection gfx;
  CCriticalSection& GetGfxContext() { return gfx; }
};

class CGUIMessage
{
};

namespace world
{
//! What the interface reads as it draws, without a lock: the texts of the language, and what the skin has set
struct Interface
{
  std::string language{"the texts of the first language"};
  std::string skin{"what the skin has set"};
  std::thread::id last; //!< the thread of the last change
  int changes = 0;
};
inline Interface gui;
inline std::function<void()> changing; //!< what happens while a setting changes
inline std::function<void()> asking; //!< what happens while a code is asked for
} // namespace world

// ---------------------------------------------------------------------------------- the settings
enum class SettingType
{
  Unknown,
  Boolean,
  Integer,
  Number,
  String,
  Action,
  List
};

class CSetting
{
public:
  CSetting(std::string id, SettingType type) : m_id(std::move(id)), m_type(type) {}
  virtual ~CSetting() = default;
  const std::string& GetId() const { return m_id; }
  SettingType GetType() const { return m_type; }
  bool IsVisible() const { return true; }
  virtual void Reset() { Changed("as it was at first"); }

protected:
  //! As CLangInfo::OnSettingChanged()
  bool Changed(const std::string& to)
  {
    world::gui.language = m_id + ": " + to + std::string(64, '.');
    world::gui.last = std::this_thread::get_id();
    ++world::gui.changes;
    if (world::changing)
      world::changing();
    return to != "refused";
  }

private:
  std::string m_id;
  SettingType m_type;
};
using SettingPtr = std::shared_ptr<CSetting>;

struct CSettingBool : CSetting
{
  using CSetting::CSetting;
  bool SetValue(bool value) { return Changed(value ? "true" : "false"); }
};
struct CSettingInt : CSetting
{
  using CSetting::CSetting;
  bool SetValue(int value) { return Changed(std::to_string(value)); }
};
struct CSettingNumber : CSetting
{
  using CSetting::CSetting;
  bool SetValue(double value) { return Changed(std::to_string(value)); }
};
struct CSettingString : CSetting
{
  using CSetting::CSetting;
  bool SetValue(const std::string& value) { return Changed(value); }
};
struct CSettingList : CSetting
{
  using CSetting::CSetting;
  bool Put(size_t values) { return Changed(std::to_string(values) + " values"); }
};

struct CSettings
{
  static constexpr const char* SETTING_LOOKANDFEEL_SKIN = "lookandfeel.skin";
  std::map<std::string, SettingPtr> all;
  SettingPtr GetSetting(const std::string& id) const
  {
    const auto it = all.find(id);
    return it == all.end() ? nullptr : it->second;
  }
  bool SetList(const std::string& id, const std::vector<CVariant>& values)
  {
    return std::static_pointer_cast<CSettingList>(GetSetting(id))->Put(values.size());
  }
  std::string GetString(const std::string&) const { return "skin.hades"; }
};

namespace ADDON
{
struct CSkinSetting
{
  virtual ~CSkinSetting() = default;
  virtual std::string GetType() const = 0;
  std::string name;
};
struct CSkinSettingBool : CSkinSetting
{
  std::string GetType() const override { return "bool"; }
  bool value = false;
};
struct CSkinSettingString : CSkinSetting
{
  std::string GetType() const override { return "string"; }
  std::string value;
};
using CSkinSettingPtr = std::shared_ptr<CSkinSetting>;
} // namespace ADDON

//! (those of a skin go with it, when another one is loaded)
struct CSkinSettings
{
  std::set<ADDON::CSkinSettingPtr> all;
  static CSkinSettings& GetInstance()
  {
    static CSkinSettings one;
    return one;
  }
  std::set<ADDON::CSkinSettingPtr> GetSettings() const { return all; }
  ADDON::CSkinSettingPtr GetSetting(const std::string& id)
  {
    const auto it = std::ranges::find(all, id, [](const auto& one) { return one->name; });
    return it == all.end() ? nullptr : *it;
  }
};

// ---------------------------------------------------------------------------------- the profiles
class CDateTime
{
public:
  static CDateTime GetCurrentDateTime() { return {}; }
  std::string GetAsLocalizedDate(bool) const { return "1/1/2027"; }
  std::string GetAsLocalizedTime(int) const { return "12:00"; }
};
inline constexpr int TIME_FORMAT_GUESS = 0;

struct StringUtils
{
  static bool EqualsNoCase(const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) == 0; }
};

class CProfileManager
{
public:
  const CProfile& GetMasterProfile() const;
  const CProfile& GetCurrentProfile() const;
  const CProfile* GetProfile(unsigned int index) const;
  CProfile* GetProfile(unsigned int index);
  int GetProfileIndex(const std::string& name) const;
  size_t GetNumberOfProfiles() const { return m_profiles.size(); }
  int GetProfileIndexById(int id) const;
  std::vector<CProfile> CopyProfiles(unsigned int* current = nullptr) const;
  bool UpdateProfile(const CProfile& profile);
  void Save() const { ++saved; }
  void LoadProfile(unsigned int index)
  {
    std::unique_lock lock(m_critical);
    loaded.push_back(m_profiles.at(index).getName());
  }

  mutable std::atomic<int> saved{0};
  std::vector<std::string> loaded;
  std::vector<CProfile> m_profiles;
  unsigned int m_currentProfile = 0;
  mutable CCriticalSection m_critical;
};

struct CSettingsComponent
{
  std::shared_ptr<CSettings> settings = std::make_shared<CSettings>();
  std::shared_ptr<CProfileManager> profiles = std::make_shared<CProfileManager>();
  std::shared_ptr<CSettings> GetSettings() { return settings; }
  std::shared_ptr<CProfileManager> GetProfileManager() { return profiles; }
};

struct CGUIPassword
{
  bool IsProfileLockUnlocked(int, bool& canceled, bool)
  {
    canceled = false;
    if (world::asking)
      world::asking();
    return true;
  }
};
inline CGUIPassword g_passwordManager;

class CServiceBroker
{
public:
  static inline std::shared_ptr<KODI::MESSAGING::CApplicationMessenger> messenger;
  static inline CWinSystemBase windows;
  static inline CSettingsComponent component;
  static std::shared_ptr<KODI::MESSAGING::CApplicationMessenger> GetAppMessenger() { return messenger; }
  static CWinSystemBase* GetWinSystem() { return &windows; }
  static CSettingsComponent* GetSettingsComponent() { return &component; }
};

// ---------------------------------------------------------------------------------- JSON-RPC
namespace KODI::UTILITY
{
struct CDigest
{
  enum class Type
  {
    MD5
  };
  static std::string Calculate(Type, const std::string& text) { return "md5 of " + text; }
};
} // namespace KODI::UTILITY

struct CFileItem
{
  explicit CFileItem(std::string label) : m_label(std::move(label)) {}
  void SetArt(const std::string&, const std::string& path) { m_thumb = path; }
  std::string m_label, m_thumb;
};
using CFileItemPtr = std::shared_ptr<CFileItem>;
struct CFileItemList
{
  void Add(const CFileItemPtr& item) { items.push_back(item); }
  std::vector<CFileItemPtr> items;
};

namespace JSONRPC
{
enum JSONRPC_STATUS
{
  OK = 0,
  ACK = -1,
  InvalidParams = -32602,
  FailedToExecute = -32100
};
class ITransportLayer;
class IClient;

struct CSettingsOperations
{
  static JSONRPC_STATUS SetSettingValue(const std::string&, ITransportLayer*, IClient*, const CVariant&, CVariant&);
  static JSONRPC_STATUS ResetSettingValue(const std::string&, ITransportLayer*, IClient*, const CVariant&, CVariant&);
  static JSONRPC_STATUS GetSkinSettings(const std::string&, ITransportLayer*, IClient*, const CVariant&, CVariant&);
  static JSONRPC_STATUS GetSkinSettingValue(const std::string&, ITransportLayer*, IClient*, const CVariant&, CVariant&);
  static JSONRPC_STATUS SetSkinSettingValue(const std::string&, ITransportLayer*, IClient*, const CVariant&, CVariant&);
};
struct CProfilesOperations
{
  static JSONRPC_STATUS GetProfiles(const std::string&, ITransportLayer*, IClient*, const CVariant&, CVariant&);
  static JSONRPC_STATUS GetCurrentProfile(const std::string&, ITransportLayer*, IClient*, const CVariant&, CVariant&);
  static JSONRPC_STATUS LoadProfile(const std::string&, ITransportLayer*, IClient*, const CVariant&, CVariant&);
  static void HandleFileItemList(const char*, bool, const char* name, CFileItemList& items, const CVariant&, CVariant& result)
  {
    result[name] = CVariant(CVariant::VariantTypeArray);
    for (const auto& item : items.items)
    {
      CVariant one(CVariant::VariantTypeObject);
      one["label"] = item->m_label;
      result[name].push_back(one);
    }
  }
};
} // namespace JSONRPC

//! What the application does with the message of a profile (ApplicationMessageHandling.cpp)
void HandleLoadProfile(const KODI::MESSAGING::ThreadMessage* pMsg);
