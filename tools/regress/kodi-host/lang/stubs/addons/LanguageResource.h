/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"

namespace ADDON
{
class CLanguageResource
{
public:
  //! no language of the test has a name of the old convention
  static bool FindLegacyLanguage(const std::string&, std::string&) { return false; }
};
} // namespace ADDON
