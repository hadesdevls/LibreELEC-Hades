// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Kodi's log for the host test of the file cache (filecache_test.cpp): the formats of the lines of LOGINFO and above
// are kept for the test to read; nothing is written
#pragma once

#include <string>
#include <vector>

enum
{
  LOGDEBUG,
  LOGINFO,
  LOGWARNING,
  LOGERROR,
  LOGFATAL
};

namespace fmt
{
template<typename T>
const void* ptr(T* p)
{
  return p;
}
} // namespace fmt

struct CLogStub
{
  static std::vector<std::string>& Lines()
  {
    static std::vector<std::string> lines;
    return lines;
  }
};

class CLog
{
public:
  template<typename... Args>
  static void Log(int level, const std::string& format, Args&&...)
  {
    if (level >= LOGINFO)
      CLogStub::Lines().push_back(format);
  }
  static bool IsLogLevelLogged(int) { return false; }
};

#define LogF(level, format, ...) Log((level), ("{}: " format), __FUNCTION__, ##__VA_ARGS__)
