// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// StringUtils.h: what the CEC adapter, the AirPlay server and the threads take of it (build.sh)
#pragma once

#include "utils/log.h"

#include <cstdarg>
#include <string>
#include <strings.h>

struct StringUtils
{
  template<typename... Args>
  static std::string Format(fmt::string_view f, Args&&... args)
  {
    return TestLogFormat(f, std::forward<Args>(args)...);
  }
  static bool EqualsNoCase(const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) == 0; }
  static bool StartsWithNoCase(const std::string& s, const std::string& start)
  {
    return strncasecmp(s.c_str(), start.c_str(), start.size()) == 0;
  }
  static bool EndsWithNoCase(const std::string& s, const std::string& end)
  {
    return s.size() >= end.size() && EqualsNoCase(s.substr(s.size() - end.size()), end);
  }
  static std::string& Trim(std::string& s)
  {
    s.erase(0, s.find_first_not_of(' '));
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
  }
  static std::string FormatV(const char* format, va_list) { return format; }
  static void ToLower(std::string& s)
  {
    for (char& c : s)
      c = static_cast<char>(tolower(c));
  }
};
