// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The jobs of Kodi for sound_test.cpp: they wait until the test has them done, but the one that has a thread of its own
#pragma once

#include <deque>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

struct CJob
{
  enum PRIORITY
  {
    PRIORITY_NORMAL,
    PRIORITY_DEDICATED
  };
};

class CJobManager
{
public:
  void Submit(std::function<void()> job, CJob::PRIORITY priority)
  {
    if (priority == CJob::PRIORITY_DEDICATED)
      threads.emplace_back(std::move(job));
    else
      waiting.push_back(std::move(job));
  }
  std::deque<std::function<void()>> waiting;
  std::vector<std::jthread> threads;
};
