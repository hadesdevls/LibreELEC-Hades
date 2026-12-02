// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Stand-ins of what VideoReferenceClock.cpp of Kodi takes from the rest of Kodi, for refclock_test.cpp: a system
// clock that the test moves (TimeUtils), threads, events and critical sections of the standard library, the setting
// "Sync playback to display" on, and a window system that gives the test's own CVideoSync.
#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// --- utils/TimeUtils.h
inline std::atomic<int64_t> g_host{1000000000};
inline int64_t CurrentHostCounter()
{
  return g_host.load();
}
inline int64_t CurrentHostFrequency()
{
  return 1000000000;
}

// --- utils/MathUtils.h
namespace MathUtils
{
inline int round_int(double x)
{
  return static_cast<int>(x >= 0 ? x + 0.5 : x - 0.5);
}
} // namespace MathUtils

// --- utils/log.h
constexpr int LOGDEBUG = 0;
constexpr int LOGINFO = 1;
constexpr int LOGWARNING = 2;
constexpr int LOGERROR = 3;
struct CLog
{
  template<typename... Args>
  static void Log(int, const char* format, Args&&...)
  {
    std::printf("log: %s\n", format);
  }
};

// --- threads
using CCriticalSection = std::recursive_mutex;
class CEvent
{
public:
  void Set()
  {
    std::lock_guard l(m_m);
    m_set = true;
    m_cv.notify_all();
  }
  void Reset()
  {
    std::lock_guard l(m_m);
    m_set = false;
  }
  bool Signaled()
  {
    std::lock_guard l(m_m);
    return m_set;
  }
  template<typename D>
  bool Wait(D d)
  {
    std::unique_lock l(m_m);
    const bool got = m_cv.wait_for(l, d, [this] { return m_set; });
    m_set = false;
    return got;
  }

private:
  std::mutex m_m;
  std::condition_variable m_cv;
  bool m_set = false;
};
class CThread
{
public:
  explicit CThread(const char*) {}
  virtual ~CThread() { StopThread(); }
  void Create()
  {
    m_running = true;
    m_thread = std::thread(
        [this]
        {
          Process();
          m_running = false;
        });
  }
  bool IsRunning() const { return m_running; }
  void StopThread()
  {
    m_bStop = true;
    if (m_thread.joinable())
      m_thread.join();
  }

protected:
  virtual void Process() = 0;
  std::atomic<bool> m_bStop{false};

private:
  std::thread m_thread;
  std::atomic<bool> m_running{false};
};

// --- windowing/VideoSync.h
class CVideoReferenceClock;
class CVideoSync
{
public:
  explicit CVideoSync(CVideoReferenceClock* clock) { m_refClock = clock; }
  virtual ~CVideoSync() = default;
  virtual bool Setup() = 0;
  virtual void Run(CEvent& stop) = 0;
  virtual void Cleanup() = 0;
  virtual float GetFps() = 0;

protected:
  CVideoReferenceClock* m_refClock;
};

// --- settings, the window system and the service broker
struct CSettings
{
  static constexpr const char* SETTING_VIDEOPLAYER_USEDISPLAYASCLOCK = "videoplayer.usedisplayasclock";
  bool GetBool(const std::string&) const { return true; }
};
struct CSettingsComponent
{
  std::shared_ptr<CSettings> GetSettings() const { return std::make_shared<CSettings>(); }
};
inline std::function<std::unique_ptr<CVideoSync>(CVideoReferenceClock*)> g_makeSync;
struct CWinSystemBase
{
  std::unique_ptr<CVideoSync> GetVideoSync(CVideoReferenceClock* clock) { return g_makeSync(clock); }
};
struct CServiceBroker
{
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent()
  {
    return std::make_shared<CSettingsComponent>();
  }
  static CWinSystemBase* GetWinSystem()
  {
    static CWinSystemBase w;
    return &w;
  }
};
