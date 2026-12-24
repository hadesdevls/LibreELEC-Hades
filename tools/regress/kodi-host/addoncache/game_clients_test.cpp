/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */

// The cache of the game clients (BinaryAddonCache.cpp) and the list of the installed add-ons it is
// filled from (CAddonMgr::GetAddonsInternal()), both compiled from the tree under test, while a
// client is updated: idle, being played, and after the game.
#include <algorithm>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

using CCriticalSection = std::recursive_mutex;

namespace ADDON
{
enum class AddonType
{
  UNKNOWN,
  GAMEDLL,
  SHADERDLL
};
enum class OnlyEnabled
{
  CHOICE_YES,
  CHOICE_NO
};
enum class CheckIncompatible
{
  CHOICE_YES,
  CHOICE_NO
};
enum class AddonDisabledReason
{
  INCOMPATIBLE
};

struct CAddonInfo
{
  std::string id;
  AddonType type;
  int version;
  const std::string& ID() const { return id; }
  AddonType MainType() const { return type; }
  bool HasType(AddonType wanted) const { return wanted == type; }
};
using AddonInfoPtr = std::shared_ptr<CAddonInfo>;

class IAddon
{
public:
  explicit IAddon(AddonInfoPtr info) : m_info(std::move(info)) {}
  virtual ~IAddon() = default;
  const std::string& ID() const { return m_info->id; }
  AddonType Type() const { return m_info->type; }
  int Version() const { return m_info->version; }
  virtual std::shared_ptr<IAddon> GetRunningInstance() const { return {}; }

private:
  AddonInfoPtr m_info;
};
using AddonPtr = std::shared_ptr<IAddon>;
using VECADDONS = std::vector<AddonPtr>;

struct AddonEvent
{
  std::string addonId;
  explicit AddonEvent(std::string id) : addonId(std::move(id)) {}
  virtual ~AddonEvent() = default;
};
namespace AddonEvents
{
struct Enabled : AddonEvent
{
  using AddonEvent::AddonEvent;
};
struct Disabled : AddonEvent
{
  using AddonEvent::AddonEvent;
};
struct ReInstalled : AddonEvent
{
  using AddonEvent::AddonEvent;
};
struct UnInstalled : AddonEvent
{
  using AddonEvent::AddonEvent;
};
} // namespace AddonEvents

struct EventSource
{
  std::function<void(const AddonEvent&)> handler;
  void Subscribe(const void*, std::function<void(const AddonEvent&)> f) { handler = std::move(f); }
  void Unsubscribe(const void*) { handler = nullptr; }
};

class CAddonMgr
{
public:
  EventSource& Events() { return m_events; }
  bool HasType(const std::string& id, AddonType type) const
  {
    const auto it = m_installedAddons.find(id);
    return it != m_installedAddons.end() && it->second->HasType(type);
  }
  bool IsAddonDisabled(const std::string& id) const { return m_disabled.contains(id); }
  bool IsAddonDisabledExcept(const std::string& id, AddonDisabledReason) const
  {
    return IsAddonDisabled(id);
  }
  bool GetInstalledAddons(VECADDONS& addons, AddonType type) const
  {
    return GetAddonsInternal(type, addons, OnlyEnabled::CHOICE_NO, CheckIncompatible::CHOICE_NO);
  }
  bool GetAddonsInternal(AddonType type,
                         VECADDONS& addons,
                         OnlyEnabled onlyEnabled,
                         CheckIncompatible checkIncompatible) const;

  mutable CCriticalSection m_critSection;
  std::map<std::string, AddonInfoPtr, std::less<>> m_installedAddons;
  std::set<std::string, std::less<>> m_disabled;
  EventSource m_events;
};
} // namespace ADDON

#include <cache_h.inc>

struct CServiceBroker
{
  inline static ADDON::CAddonMgr manager;
  inline static ADDON::CBinaryAddonCache cache;
  static ADDON::CAddonMgr& GetAddonMgr() { return manager; }
};

namespace KODI::GAME
{
class CGameClient : public ADDON::IAddon
{
public:
  using IAddon::IAddon;
  ADDON::AddonPtr GetRunningInstance() const override
  {
    return CServiceBroker::cache.GetAddonInstance(ID(), Type());
  }
  bool IsPlaying() const { return playing; }
  bool playing{false};
};
} // namespace KODI::GAME

namespace ADDON
{
struct CAddonBuilder
{
  static AddonPtr Generate(const AddonInfoPtr& info, AddonType)
  {
    if (info->type == AddonType::GAMEDLL)
      return std::make_shared<KODI::GAME::CGameClient>(info);
    return std::make_shared<IAddon>(info);
  }
};
} // namespace ADDON

#include <cache.inc>

using namespace ADDON;

namespace
{
int failures = 0;
void check(const std::string& name, bool good)
{
  std::cout << (good ? "ok: " : "FAIL: ") << name << '\n';
  failures += !good;
}

const std::string NES = "game.nes", SNES = "game.snes", SHADERS = "game.shaders";

void install(const std::string& id, AddonType type, int version)
{
  CServiceBroker::manager.m_installedAddons[id] =
      std::make_shared<CAddonInfo>(CAddonInfo{id, type, version});
}
template<typename Event>
void tell(const std::string& id)
{
  CServiceBroker::manager.m_events.handler(Event(id));
}
AddonPtr cached(const std::string& id, AddonType type = AddonType::GAMEDLL)
{
  return CServiceBroker::cache.GetAddonInstance(id, type);
}
int version(const AddonPtr& addon)
{
  return addon ? addon->Version() : -1;
}
void play(const AddonPtr& addon, bool playing)
{
  std::static_pointer_cast<KODI::GAME::CGameClient>(addon)->playing = playing;
}
} // namespace

int main()
{
  auto& manager = CServiceBroker::manager;
  install(NES, AddonType::GAMEDLL, 1);
  install(SNES, AddonType::GAMEDLL, 1);
  install(SHADERS, AddonType::SHADERDLL, 1);
  CServiceBroker::cache.Init();

  const AddonPtr nes = cached(NES), snes = cached(SNES);
  check("one client is kept for each game add-on", version(nes) == 1 && version(snes) == 1);
  tell<AddonEvents::Enabled>(NES);
  check("a client is the same one while its version is", cached(NES) == nes);

  install(NES, AddonType::GAMEDLL, 2);
  tell<AddonEvents::ReInstalled>(NES);
  check("an idle client is replaced by its update", version(cached(NES)) == 2);
  check("the others stay", cached(SNES) == snes);
  VECADDONS clients;
  CServiceBroker::cache.GetAddons(clients, AddonType::GAMEDLL);
  check("the list of clients has the update",
        clients.size() == 2 && std::ranges::count_if(clients, [](const AddonPtr& client)
                                                     { return client->Version() == 2; }) == 1);

  play(snes, true);
  install(SNES, AddonType::GAMEDLL, 2);
  tell<AddonEvents::ReInstalled>(SNES);
  check("the client being played stays during its update", cached(SNES) == snes);
  VECADDONS installed;
  manager.GetInstalledAddons(installed, AddonType::GAMEDLL);
  check("its update is what is installed",
        std::ranges::all_of(installed, [](const AddonPtr& addon) { return addon->Version() == 2; }));
  tell<AddonEvents::Disabled>(NES);
  check("it stays while other add-ons change", cached(SNES) == snes);
  play(snes, false);
  tell<AddonEvents::Enabled>(NES);
  check("after the game its update takes its place", version(cached(SNES)) == 2);

  install(SHADERS, AddonType::SHADERDLL, 2);
  tell<AddonEvents::ReInstalled>(SHADERS);
  check("the shader add-ons are updated too", version(cached(SHADERS, AddonType::SHADERDLL)) == 2);

  manager.m_installedAddons.erase(NES);
  tell<AddonEvents::UnInstalled>(NES);
  check("a client that is uninstalled goes", !cached(NES) && cached(SNES));

  std::cout << "GAMECLIENTS " << (failures ? "FAILED" : "PASSED") << " (" << failures
            << " failed)\n";
  return failures ? 1 : 0;
}
