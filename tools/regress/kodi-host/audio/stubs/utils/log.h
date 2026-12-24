// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests: Kodi's log, to a list that a test may read and, with SHOWLOG, to stderr
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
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
// Stops the thread that logs a line with this text, there and once, for that long: a loaded host may switch a thread out
// anywhere, and a test that needs it at one point has it there each time. And once more, for thenMs, as it
// next reads the host counter (NextTime(), engine_services.cpp): it measures the packet after the one that it logged
struct TestLogStop
{
  static void At(const char* text, double ms, double thenMs = 0) { Ms() = ms, ThenMs() = thenMs, Text() = text; }
  static bool Done() { return !Text(); }
  static void Reached(const std::string& line)
  {
    const char* text = Text();
    if (text && line.find(text) != std::string::npos && Text().compare_exchange_strong(text, nullptr))
    {
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(Ms().load()));
      Next() = ThenMs();
    }
  }
  static void NextTime()
  {
    if (Next() > 0)
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(std::exchange(Next(), 0)));
  }

private:
  static std::atomic<const char*>& Text() { static std::atomic<const char*> t{nullptr}; return t; }
  static std::atomic<double>& Ms() { static std::atomic<double> ms{0}; return ms; }
  static std::atomic<double>& ThenMs() { static std::atomic<double> ms{0}; return ms; }
  static double& Next() { static thread_local double ms = 0; return ms; }
};
class CLog
{
public:
  static void Put(int level, std::string text)
  {
    TestLogStop::Reached(text);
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
