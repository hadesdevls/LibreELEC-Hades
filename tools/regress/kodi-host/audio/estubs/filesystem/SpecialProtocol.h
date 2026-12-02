// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include <string>
class CSpecialProtocol
{
public:
  static std::string TranslatePath(const std::string&) { return "/nonexistent"; }
};
