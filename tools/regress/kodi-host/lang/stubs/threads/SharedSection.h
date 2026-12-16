/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"

#include <mutex>

//! Kodi's shared section takes std::unique_lock and std::shared_lock, and its owner may take it
//! again (CLocalizeStrings::Load() holds it while it calls Clear()); the test has one thread
class CSharedSection
{
public:
  void lock() { m_mutex.lock(); }
  bool try_lock() { return m_mutex.try_lock(); }
  void unlock() { m_mutex.unlock(); }
  void lock_shared() { m_mutex.lock(); }
  bool try_lock_shared() { return m_mutex.try_lock(); }
  void unlock_shared() { m_mutex.unlock(); }

private:
  std::recursive_mutex m_mutex;
};
