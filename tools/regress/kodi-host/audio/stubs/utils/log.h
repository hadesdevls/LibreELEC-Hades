// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests: Kodi's log, to a list that a test may read and, with SHOWLOG, to stderr
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>
#include <fmt/format.h>
#include <fmt/ranges.h>
#include <fmt/std.h>
enum { LOGDEBUG, LOGINFO, LOGWARNING, LOGERROR, LOGFATAL, LOGNONE };
constexpr unsigned int LOGAUDIO = 1u << 9, LOGAVTIMING = 1u << 10, LOGFFMPEG = 1u << 11, LOGVIDEO = 1u << 12;
// Never destroyed: a worker of the job manager says that it ends after it has left the manager's list, so
// that line can come while the program is ending
inline std::vector<std::pair<int, std::string>>& TestLog() { static auto& l = *new std::vector<std::pair<int, std::string>>; return l; }
inline std::mutex& TestLogLock() { static auto& m = *new std::mutex; return m; }
template<typename T> decltype(auto) TestLogArg(T&& t)
{
  if constexpr (std::is_enum_v<std::decay_t<T>>) return static_cast<int>(t);
  else return std::forward<T>(t);
}
template<typename... Args> std::string TestLogFormat(fmt::string_view f, Args&&... args)
{
  return [&](auto&&... a) { return fmt::vformat(f, fmt::make_format_args(a...)); }(TestLogArg(std::forward<Args>(args))...);
}
class CLog
{
public:
  static void Put(int level, std::string text)
  {
    if (getenv("SHOWLOG")) fprintf(stderr, "LOG%d %s\n", level, text.c_str());
    std::lock_guard<std::mutex> lock(TestLogLock());
    TestLog().emplace_back(level, std::move(text));
  }
  template<typename... Args> static void Log(int level, fmt::string_view f, Args&&... args) { Put(level, TestLogFormat(f, std::forward<Args>(args)...)); }
  template<typename... Args> static void Log(int level, unsigned int, fmt::string_view f, Args&&... args) { Put(level, TestLogFormat(f, std::forward<Args>(args)...)); }
  static bool IsLogLevelLogged(int) { return true; }
  static bool CanLogComponent(unsigned int) { return true; }
  template<typename... Args> static void LogF_(int level, const char* fn, fmt::string_view f, Args&&... args) { Put(level, std::string(fn) + ": " + TestLogFormat(f, std::forward<Args>(args)...)); }
};
#define LogF(level, format, ...) LogF_((level), __FUNCTION__, (format), ##__VA_ARGS__)
