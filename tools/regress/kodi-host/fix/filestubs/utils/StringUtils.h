// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// StringUtils for the host test of CFile::Open (fileopen_test.cpp): what File.cpp and commons/Exception.h name of it
#pragma once

#include <cstdarg>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

class StringUtils
{
public:
  static bool StartsWith(std::string_view str, std::string_view start) { return str.starts_with(start); }
  static void Tokenize(std::string_view input, std::vector<std::string>& tokens, std::string_view delimiters)
  {
    tokens.clear();
    std::size_t at = 0;
    while (at < input.size())
    {
      const std::size_t end = input.find_first_of(delimiters, at);
      const std::size_t stop = end == std::string_view::npos ? input.size() : end;
      if (stop > at)
        tokens.emplace_back(input.substr(at, stop - at));
      at = stop + 1;
    }
  }
  static std::string FormatV(const char* fmt, va_list args)
  {
    char text[512];
    std::vsnprintf(text, sizeof(text), fmt, args);
    return text;
  }
};
