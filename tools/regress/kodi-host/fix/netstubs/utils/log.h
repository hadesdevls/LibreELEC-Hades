// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Kodi's log for the host test of CFileCache with real threads (netcache_test.cpp): the lines of LOGINFO and above
// (and of LOGDEBUG where CLogStub::Debug() is set) are formatted and kept, with the milliseconds since the start,
// under a lock (the cache thread and the reader both log)
#pragma once

#include <chrono>
#include <format>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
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
  struct Line
  {
    double ms;
    int level;
    std::string text;
  };
  static std::mutex& Lock()
  {
    static std::mutex lock;
    return lock;
  }
  static std::vector<Line>& Lines()
  {
    static std::vector<Line> lines;
    return lines;
  }
  static bool& Debug()
  {
    static bool debug = false;
    return debug;
  }
  static std::chrono::steady_clock::time_point Start()
  {
    static const auto start = std::chrono::steady_clock::now();
    return start;
  }
};

class CLog
{
public:
  template<typename... Args>
  static void Log(int level, const std::string& format, Args&&... args)
  {
    if (level < LOGINFO && !CLogStub::Debug())
      return;
    std::string text;
    try
    {
      auto values = std::make_tuple(std::decay_t<Args>(args)...);
      text = std::apply([&format](auto&... v) { return std::vformat(format, std::make_format_args(v...)); },
                        values);
    }
    catch (...)
    {
      text = format;
    }
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - CLogStub::Start()).count();
    std::unique_lock lock(CLogStub::Lock());
    CLogStub::Lines().push_back({ms, level, std::move(text)});
  }
  static bool IsLogLevelLogged(int) { return false; }
};

#define LogF(level, format, ...) Log((level), ("{}: " format), __FUNCTION__, ##__VA_ARGS__)
