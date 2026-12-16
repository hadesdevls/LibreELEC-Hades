/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"

enum
{
  LOGDEBUG,
  LOGINFO,
  LOGWARNING,
  LOGERROR,
  LOGFATAL
};

struct CLog
{
  template<typename... A>
  static void Log(int level, std::string_view format, A&&... args)
  {
    if (level == LOGINFO)
      g_hostInfo.push_back(std::vformat(format, std::make_format_args(args...)));
  }
  template<typename... A>
  static void LogF(int level, std::string_view format, A&&... args)
  {
    Log(level, format, args...);
  }
};
