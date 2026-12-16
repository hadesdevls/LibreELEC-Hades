// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: a job runs at once, on the thread that gives it, and is then freed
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
  template<typename F>
  bool Submit(F&& work, CJob::PRIORITY = CJob::PRIORITY_LOW)
  {
    auto job = std::forward<F>(work);
    job();
    return true;
  }
};
