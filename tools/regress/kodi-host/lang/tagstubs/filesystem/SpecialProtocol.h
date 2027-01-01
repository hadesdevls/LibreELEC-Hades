/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <string>

//! the one file that is asked for: system/language-subtag-registry.txt, where the test was told it is
extern std::string g_registry;
struct CSpecialProtocol
{
  static std::string TranslatePath(const std::string&) { return g_registry; }
};
