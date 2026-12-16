// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// a stub of utils/StringUtils.h of Kodi for logind_test.cpp: what LogindUPowerSyscall.cpp uses of it
#pragma once
#include <string>
struct StringUtils
{
  static bool StartsWith(const std::string& s, const std::string& start) { return s.rfind(start, 0) == 0; }
};
