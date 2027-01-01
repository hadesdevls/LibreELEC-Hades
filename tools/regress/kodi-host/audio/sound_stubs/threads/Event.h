// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// For sound_copy.cpp: what HadesSound.cpp calls of Kodi
#pragma once
#include <chrono>
#include <condition_variable>
#include <mutex>
class CEvent
{
public:
  void Set()
  {
    std::lock_guard lock(m_lock);
    m_set = true;
    m_is.notify_all();
  }
  bool Wait(std::chrono::milliseconds most)
  {
    std::unique_lock lock(m_lock);
    const bool set = m_is.wait_for(lock, most, [this] { return m_set; });
    m_set = false;
    return set;
  }

private:
  std::mutex m_lock;
  std::condition_variable m_is;
  bool m_set{false};
};
