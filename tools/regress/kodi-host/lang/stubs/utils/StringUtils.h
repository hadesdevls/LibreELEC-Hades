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
  static void ToLower(std::string& str) noexcept
  {
    std::ranges::transform(str, str.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  }
};
