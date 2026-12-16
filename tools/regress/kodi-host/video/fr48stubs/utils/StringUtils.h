// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// What PTSTracker.cpp uses of StringUtils, for framerate48_test.cpp
#pragma once

#include <cstdio>
#include <cstring>
#include <string>

struct StringUtils
{
  template<typename... Args>
  static std::string Format(const char*, Args&&...)
  {
    return std::string();
  }
  static std::string& Trim(std::string& s) { return s; }
};
