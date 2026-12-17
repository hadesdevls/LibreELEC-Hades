// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

class CThread
{
public:
  explicit CThread(const char*) {}
  virtual ~CThread() = default;
  virtual void Process() = 0;

protected:
  void Create()
  {
    m_bStop = false;
    m_thread = std::thread([this] { Process(); });
  }

  void StopThread()
  {
    {
      std::lock_guard lock(m_mutex);
      m_bStop = true;
    }
    m_interrupted.notify_all();
    m_thread.join();
  }

  void Sleep(std::chrono::milliseconds delay)
  {
    std::unique_lock lock(m_mutex);
    m_interrupted.wait_for(lock, delay, [this] { return m_bStop.load(); });
  }

  std::atomic<bool> m_bStop{false};

private:
  std::thread m_thread;
  std::mutex m_mutex;
  std::condition_variable m_interrupted;
};
