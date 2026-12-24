// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Kodi's log for mvhevc_chain.cpp: the lines are printed, with the time since the start
#pragma once

#include <chrono>
#include <cstdio>
#include <format>
#include <string>

enum
{
  LOGDEBUG,
  LOGINFO,
  LOGWARNING,
  LOGERROR,
  LOGFATAL
};

class CLog
{
public:
  template<typename... Args>
  static void Log(int level, const std::string& format, Args&&... args)
  {
    if (level == LOGDEBUG)
      return;
    static const auto start = std::chrono::steady_clock::now();
    const std::string text = std::vformat(format, std::make_format_args(args...));
    std::printf("%7.3f   log: %s\n",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), text.c_str());
  }
  static bool IsLogLevelLogged(int) { return false; }
};

#define LogF(level, format, ...) Log((level), (std::string("{}: ") + format), __FUNCTION__, ##__VA_ARGS__)
