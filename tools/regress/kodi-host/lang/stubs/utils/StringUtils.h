/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"

class StringUtils
{
public:
  inline static const std::string Empty{};
  static bool EqualsNoCase(const std::string& a, const std::string& b)
  {
    return strcasecmp(a.c_str(), b.c_str()) == 0;
  }
  [[nodiscard]] static std::string ToLower(std::string_view str)
  {
    std::string s(str);
    ToLower(s);
    return s;
  }
  static std::vector<std::string> Split(const std::string& input, char delimiter)
  {
    std::vector<std::string> parts{""};
    for (const char c : input)
    {
      if (c == delimiter)
        parts.emplace_back();
      else
        parts.back() += c;
    }
    return parts;
  }
  static int64_t AlphaNumericCompare(std::wstring_view left, std::wstring_view right)
  {
    return left.compare(right);
  }
  static void ToLower(std::string& str) noexcept
  {
    std::ranges::transform(str, str.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  }
};
