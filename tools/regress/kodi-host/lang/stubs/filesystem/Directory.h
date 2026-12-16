/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"

namespace XFILE
{
class CDirectory
{
public:
  static bool Exists(const std::string& path, bool = true)
  {
    return std::filesystem::is_directory(path);
  }
};
} // namespace XFILE
