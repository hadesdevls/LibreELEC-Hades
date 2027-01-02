// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include "utils/log.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>
class StringUtils
{
public:
  template<typename... Args>
  static std::string Format(fmt::string_view f, Args&&... args)
  {
    return TestLogFormat(f, std::forward<Args>(args)...);
  }
  static bool EqualsNoCase(std::string_view a, std::string_view b)
  {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(),
                      [](char x, char y) { return std::tolower(x) == std::tolower(y); });
  }
  static bool StartsWith(std::string_view a, std::string_view b) { return a.substr(0, b.size()) == b; }
  static bool StartsWithNoCase(std::string_view a, std::string_view b)
  {
    return EqualsNoCase(a.substr(0, b.size()), b);
  }
  static bool EndsWith(std::string_view a, std::string_view b)
  {
    return a.size() >= b.size() && a.substr(a.size() - b.size()) == b;
  }
  static void ToLower(std::string& s)
  {
    for (char& c : s)
      c = std::tolower(c);
  }
  static std::string& Trim(std::string& s) { return s; }
  static std::string Join(const std::vector<std::string>& all, const std::string& between)
  {
    std::string text;
    for (const auto& one : all)
      text += (text.empty() ? "" : between) + one;
    return text;
  }
  template<typename... Args> static std::string FormatV(Args&&...) { return {}; }
};
