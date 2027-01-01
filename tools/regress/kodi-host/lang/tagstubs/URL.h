/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <string>

struct CURL
{
  static std::string GetRedacted(const std::string& path) { return path; }
};
