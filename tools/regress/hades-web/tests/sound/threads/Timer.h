// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Kodi's timer for sound_test.cpp: it ends when the test says
#pragma once

#include <chrono>
#include <functional>
#include <utility>

class CTimer
{
public:
  explicit CTimer(std::function<void()> end) : m_end(std::move(end)) { last = this; }
  ~CTimer() { last = nullptr; }
  bool Start(std::chrono::milliseconds length)
  {
    ms = length.count();
    return true;
  }
  bool Restart() { return ms > 0; }
  void Stop(bool) { ms = 0; }
  void End()
  {
    ms = 0;
    m_end();
  }
  long long ms{0};
  static inline CTimer* last{nullptr};

private:
  std::function<void()> m_end;
};
