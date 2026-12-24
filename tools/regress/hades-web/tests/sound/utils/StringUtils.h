// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
#pragma once

#include <string>
#include <strings.h>

struct StringUtils
{
  static bool EqualsNoCase(const std::string& a, const std::string& b) { return a.size() == b.size() && strcasecmp(a.c_str(), b.c_str()) == 0; }
};
