// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// What PTSTracker.cpp uses of the log, for framerate48_test.cpp: nothing written
#pragma once

enum
{
  LOGDEBUG = 0
};
struct CLog
{
  template<typename... Args>
  static void Log(int, Args&&...)
  {
  }
};
