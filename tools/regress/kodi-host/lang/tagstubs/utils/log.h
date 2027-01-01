/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

constexpr int LOGDEBUG = 0;
constexpr int LOGINFO = 1;
constexpr int LOGWARNING = 2;
constexpr int LOGERROR = 3;
constexpr int LOGFATAL = 4;
constexpr int LOGNONE = 5;

struct CLog
{
  template<typename... Args>
  static void Log(int, const Args&...)
  {
  }
  template<typename... Args>
  static void LogF(int, const Args&...)
  {
  }
};
