// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// world.h: what the databases of Kodi under test (databases_gen.py) ask of the rest of it

#pragma once

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <unistd.h>

#define LOGDEBUG 0
#define LOGINFO 1
#define LOGWARNING 2
#define LOGERROR 3
#define LOGFATAL 4
#define LOGDATABASE 0

using CCriticalSection = std::recursive_mutex;

namespace world
{
inline std::vector<std::string> log;
} // namespace world

struct CLog
{
  template<class... Args>
  static void Log(int, std::string_view format, Args&&... args)
  {
    world::log.push_back(std::vformat(format, std::make_format_args(args...)));
  }
  template<class... Args>
  static void LogF(int level, std::string_view format, Args&&... args)
  {
    Log(level, format, args...);
  }
  template<class... Args>
  static void LogFC(int level, int, std::string_view format, Args&&... args)
  {
    Log(level, format, args...);
  }
};

struct StringUtils
{
  static void ToLower(std::string& s) { std::ranges::transform(s, s.begin(), ::tolower); }
  static std::string ToLower(std::string_view text)
  {
    std::string s(text);
    ToLower(s);
    return s;
  }
  static int64_t AlphaNumericCollation(int a, const void* x, int b, const void* y)
  {
    const int c = memcmp(x, y, std::min(a, b));
    return c ? c : a - b;
  }
  template<class... Args>
  static std::string Format(std::string_view format, Args&&... args)
  {
    return std::vformat(format, std::make_format_args(args...));
  }
};

struct URIUtils
{
  static std::string AddFileToFolder(const std::string& folder, const std::string& file) { return folder + file; }
};

namespace KODI::TIME
{
template<class T>
void Sleep(T t)
{
  std::this_thread::sleep_for(t);
}
} // namespace KODI::TIME

#include "databasesettings.inc"
