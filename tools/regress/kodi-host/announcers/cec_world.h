// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// cec_world.h: what PeripheralCecAdapter.cpp takes of the rest of Kodi, for cec_threads_test.cpp: the settings of the
// adapter, the player, the messages and the texts, as little of each as it uses. The threads, the job manager and the
// announcements are Kodi's own. Every header of Kodi that is not one of those is this file (build.sh).
#pragma once

#include "peripherals/PeripheralTypes.h"
#include "threads/SystemClock.h"
#include "utils/StringUtils.h"
#include "utils/Variant.h"
#include "utils/log.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#define WINDOW_SLIDESHOW 12007
constexpr unsigned int LOGCEC = 1u << 13;
// (newer than the headers of some hosts)
#ifndef CEC_LOG_ADDRS_FL_CONFIG_FAILED
#define CEC_LOG_ADDRS_FL_CONFIG_FAILED (1 << 3)
#endif
typedef enum
{
  STATE_SWITCH_TOGGLE,
  STATE_ACTIVATE_SOURCE,
  STATE_STANDBY
} CecStateChange;

class CJobManager;
namespace ANNOUNCEMENT
{
class CAnnouncementManager;
}
namespace KODI::CEC
{
class ICecInputProvider;
}

//! What the test stops at, and what it counts
struct World
{
  std::mutex lock;
  std::function<void(const std::string&)> onSetting; //!< a setting is read, by its name
  std::function<void()> onOpen; //!< libCEC opens the adapter
  std::function<void()> onInitialise; //!< a libCEC is made
  std::function<void()> onDestroy; //!< a libCEC is taken away
  std::function<void()> onName; //!< a device is asked for its name, the last of what is asked as the connection opens
  std::function<void()> onConfigure; //!< libCEC is given another configuration
  std::atomic<int> made{0}, open{0}, activated{0}, standby{0};
  std::atomic<int> providers{0}; //!< who gives the keys of the remote to Kodi
  std::atomic<bool> activeSource{true};
  std::atomic<bool> activateAtStart{false};
  std::atomic<bool> toldToActivate{false}; //!< libCEC, as it was made last or configured since
  std::atomic<int> configured{0}; //!< how many times it was configured since
  std::atomic<bool> tvOn{true};

  void Call(const std::function<void()> World::* which)
  {
    std::function<void()> call;
    {
      std::lock_guard l(lock);
      call = this->*which;
    }
    if (call)
      call();
  }
  template<typename T>
  void Set(T World::* which, T value)
  {
    std::lock_guard l(lock);
    this->*which = std::move(value);
  }
};
extern World world;

class CDateTimeSpan
{
public:
  CDateTimeSpan(int = 0, int = 0, int = 0, int seconds = 0) : m_seconds(seconds) {}
  bool operator>(const CDateTimeSpan& other) const { return m_seconds > other.m_seconds; }
  double m_seconds;
};
class CDateTime
{
public:
  CDateTime() = default;
  explicit CDateTime(time_t) {}
  static CDateTime GetCurrentDateTime()
  {
    CDateTime now;
    now.m_at = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    now.m_valid = true;
    return now;
  }
  bool IsValid() const { return m_valid; }
  void SetValid(bool valid) { m_valid = valid; }
  std::string GetAsDBDate() const { return "2026-01-01"; }
  CDateTimeSpan operator-(const CDateTime& other) const
  {
    CDateTimeSpan span;
    span.m_seconds = m_at - other.m_at;
    return span;
  }

private:
  double m_at{0};
  bool m_valid{false};
};

struct CGUIUtils
{
  static std::string GetHadesString(int, int) { return "{} {}"; }
};
struct CGUIDialogKaiToast
{
  enum eMessageType { Info, Error };
  static void QueueNotification(eMessageType, const std::string&, const std::string&) {}
};

class CKey
{
public:
  CKey(uint32_t button, unsigned int) : m_button(button) {}
  uint32_t m_button;
};
class CAction
{
public:
  explicit CAction(int) {}
};
struct CGUIWindowSlideShow
{
  bool IsPlaying() const { return false; }
  bool IsPaused() const { return false; }
  bool OnAction(const CAction&) { return true; }
};
struct CGUIWindowManager
{
  int GetActiveWindow() const { return 10000; }
  template<typename T>
  T* GetWindow(int) const { return nullptr; }
};
struct CGUIComponent
{
  CGUIWindowManager& GetWindowManager()
  {
    static CGUIWindowManager manager;
    return manager;
  }
};
struct CApplicationPlayer
{
  bool IsPlaying() const { return false; }
  bool IsPlayingVideo() const { return false; }
  bool IsPlayingAudio() const { return false; }
  bool IsPausedPlayback() const { return false; }
};
struct CApplicationPowerHandling
{
  void WakeUpScreenSaverAndDPMS() {}
};
struct CApplicationVolumeHandling
{
  static constexpr float VOLUME_MAXIMUM{1.0f};
  void SetMute(bool) {}
  void SetVolume(float, bool) {}
};
struct CApplicationComponents
{
  template<typename T>
  std::shared_ptr<T> GetComponent() const { return std::make_shared<T>(); }
};
enum
{
  TMSG_SETLANGUAGE,
  TMSG_SYSTEM_POWERDOWN,
  TMSG_SHUTDOWN,
  TMSG_SUSPEND,
  TMSG_HIBERNATE,
  TMSG_QUIT,
  TMSG_MEDIA_PAUSE,
  TMSG_MEDIA_PAUSE_IF_PLAYING,
  TMSG_MEDIA_STOP
};
enum { EXITCODE_QUIT = 0, EXITCODE_POWERDOWN = 64, EXITCODE_RESTARTAPP = 65, EXITCODE_REBOOT = 66 };
struct CApplicationMessenger
{
  template<typename... Args>
  void PostMsg(Args&&...) {}
  template<typename... Args>
  int SendMsg(Args&&...) { return 0; }
};
struct CLocalizeStrings
{
  std::string Get(int id) const { return std::to_string(id); }
};
struct CResourcesComponent
{
  CLocalizeStrings& GetLocalizeStrings()
  {
    static CLocalizeStrings strings;
    return strings;
  }
};

class CServiceBroker
{
public:
  static std::shared_ptr<ANNOUNCEMENT::CAnnouncementManager>& Announcements()
  {
    static std::shared_ptr<ANNOUNCEMENT::CAnnouncementManager> announcements;
    return announcements;
  }
  static std::shared_ptr<CJobManager>& Jobs()
  {
    static std::shared_ptr<CJobManager> jobs;
    return jobs;
  }
  static std::shared_ptr<ANNOUNCEMENT::CAnnouncementManager> GetAnnouncementManager() { return Announcements(); }
  static std::shared_ptr<CJobManager> GetJobManager() { return Jobs(); }
  static CResourcesComponent& GetResourcesComponent()
  {
    static CResourcesComponent resources;
    return resources;
  }
  static CApplicationComponents& GetAppComponents()
  {
    static CApplicationComponents components;
    return components;
  }
  static CGUIComponent* GetGUI()
  {
    static CGUIComponent gui;
    return &gui;
  }
  static std::shared_ptr<CApplicationMessenger> GetAppMessenger() { return std::make_shared<CApplicationMessenger>(); }
  static CLog GetLogging() { return {}; }
};

class CInputManager
{
public:
  void RegisterCecInputProvider(KODI::CEC::ICecInputProvider* handler)
  {
    std::lock_guard l(m_lock);
    if (std::find(m_handlers.begin(), m_handlers.end(), handler) == m_handlers.end())
      m_handlers.push_back(handler);
    world.providers = static_cast<int>(m_handlers.size());
  }
  void UnregisterCecInputProvider(KODI::CEC::ICecInputProvider* handler)
  {
    std::lock_guard l(m_lock);
    std::erase(m_handlers, handler);
    world.providers = static_cast<int>(m_handlers.size());
  }

private:
  std::mutex m_lock;
  std::vector<KODI::CEC::ICecInputProvider*> m_handlers;
};

namespace PERIPHERALS
{
class CPeripherals
{
public:
  CInputManager& GetInputManager() { return m_input; }

private:
  CInputManager m_input;
};
class CPeripheralBus
{
};
//! The settings of an adapter as peripherals.xml has them, but the ones that the test changes
class CPeripheral
{
public:
  CPeripheral(CPeripherals& manager, const PeripheralScanResult&, CPeripheralBus*) : m_manager(manager) {}
  virtual ~CPeripheral() = default;
  virtual bool InitialiseFeature(const PeripheralFeature) { return true; }
  virtual void OnSettingChanged(const std::string&) {}
  virtual void OnDeviceRemoved() {}
  virtual std::optional<std::pair<int, std::string>> GetSettingsNote() const { return std::nullopt; }
  bool GetSettingBool(const std::string& name) const
  {
    Said(name);
    return name == "enabled" ? m_enabled.load() : name == "standby_tv_on_pc_standby" || (name == "activate_source" && world.activateAtStart);
  }
  int GetSettingInt(const std::string& name) const
  {
    Said(name);
    if (name == "cec_standby_screensaver_mode")
      return 36055; // always
    if (name == "volume_control" || name == "pause_or_stop_playback_on_deactivate")
      return 231; // none
    if (name == "standby_devices")
      return 36037; // the TV
    return 0;
  }
  std::string GetSettingString(const std::string& name) const
  {
    Said(name);
    return name == "device_name" ? "Kodi" : "";
  }
  template<typename T>
  bool SetSetting(const std::string&, T, bool = true) { return false; }
  void SetSettingVisible(const std::string&, bool) {}

  std::atomic<bool> m_enabled{true};

protected:
  static void Said(const std::string& name)
  {
    std::function<void(const std::string&)> call;
    {
      std::lock_guard l(world.lock);
      call = world.onSetting;
    }
    if (call)
      call(name);
  }
  CPeripherals& m_manager;
  std::vector<PeripheralFeature> m_features;
  bool m_bError{false};
  std::string m_strVersionInfo;
};
class CPeripheralHID : public CPeripheral
{
public:
  using CPeripheral::CPeripheral;
};
} // namespace PERIPHERALS
