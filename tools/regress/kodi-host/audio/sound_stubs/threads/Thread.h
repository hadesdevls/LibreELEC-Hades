// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// For sound_copy.cpp: what HadesSound.cpp calls of Kodi
#pragma once
#include <atomic>
#include <thread>
enum class ThreadPriority
{
  BELOW_NORMAL
};
class CThread
{
public:
  explicit CThread(const char*) {}
  virtual ~CThread() = default;
  void Create() { m_thread = std::thread([this] { Process(); }); }
  void StopThread()
  {
    m_bStop = true;
    if (m_thread.joinable())
      m_thread.join();
  }
  bool SetPriority(ThreadPriority) { return true; }

  std::atomic<bool> m_bStop{false};

protected:
  virtual void Process() = 0;

private:
  std::thread m_thread;
};
