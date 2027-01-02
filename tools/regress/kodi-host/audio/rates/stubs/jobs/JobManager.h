// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
#pragma once
#include <functional>
class CJob
{
public:
  enum PRIORITY
  {
    PRIORITY_LOW,
    PRIORITY_DEDICATED,
  };
};
// Keeps what it is given, for the test to run it
class CJobManager
{
public:
  void Submit(std::function<void()> f, CJob::PRIORITY)
  {
    ++submitted;
    job = std::move(f);
  }
  std::function<void()> job;
  int submitted{0};
};
