// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CThread for the host test of CFileCache with real threads (netcache_test.cpp): Kodi's interface as CFileCache uses
// it, over a std::thread. Create() runs Process() and then OnExit() on a new thread; StopThread() sets m_bStop and,
// when asked to, waits for the thread; IsRunning() is true until OnExit() returned; Join() waits that long at most.
#pragma once

#include "threads/Event.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

class CThread
{
protected:
  explicit CThread(const char*) : m_bStop(false) {}

public:
  virtual ~CThread() { CThread::StopThread(true); }

  void Create(bool = false)
  {
    if (m_thread.joinable())
      m_thread.join();
    m_bStop = false;
    {
      std::unique_lock lock(m_lock);
      m_running = true;
    }
    m_thread = std::thread(
        [this]
        {
          OnStartup();
          Process();
          OnExit();
          std::unique_lock lock(m_lock);
          m_running = false;
          m_ended.notify_all();
        });
  }

  virtual void StopThread(bool bWait = true)
  {
    m_bStop = true;
    if (bWait && m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id())
      m_thread.join();
  }

  bool IsRunning() const
  {
    std::unique_lock lock(m_lock);
    return m_running;
  }

  bool Join(std::chrono::milliseconds duration)
  {
    std::unique_lock lock(m_lock);
    if (!m_ended.wait_for(lock, duration, [this] { return !m_running; }))
      return false;
    lock.unlock();
    if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id())
      m_thread.join();
    return true;
  }

protected:
  virtual void OnStartup() {}
  virtual void OnExit() {}
  virtual void Process() {}

  std::atomic<bool> m_bStop;

private:
  std::thread m_thread;
  mutable std::mutex m_lock;
  std::condition_variable m_ended;
  bool m_running = false;
};
