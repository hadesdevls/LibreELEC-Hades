// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// Jobs run inline unless the test puts the next submission on a worker.
#include <thread>
#include <utility>
class CJob
{
public:
  enum PRIORITY
  {
    PRIORITY_LOW_PAUSABLE = -1,
    PRIORITY_LOW = 0,
    PRIORITY_NORMAL,
    PRIORITY_HIGH,
    PRIORITY_DEDICATED,
  };
};
class CJobManager
{
public:
  inline static thread_local std::jthread* next = nullptr;
  template<typename F>
  bool Submit(F&& work, CJob::PRIORITY = CJob::PRIORITY_LOW)
  {
    auto job = std::forward<F>(work);
    if (auto* thread = std::exchange(next, nullptr))
      *thread = std::jthread(std::move(job));
    else
      job();
    return true;
  }
};
