// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include <chrono>
#include <thread>

// Stops this thread once it has read the host counter that many times more, once, for that long
struct HostCounterStop
{
  static void After(int reads, double ms) { s_reads = reads, s_ms = ms; }
  static void Read()
  {
    if (s_reads > 0 && --s_reads == 0)
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(s_ms));
  }

private:
  inline static thread_local int s_reads = 0;
  inline static thread_local double s_ms = 0;
};
