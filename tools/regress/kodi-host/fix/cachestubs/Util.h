// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CUtil for the host test of the file cache: what CSimpleFileCache (the cache on disk, not run there) names
#pragma once

#include <string>

class CUtil
{
public:
  static std::string GetNextFilename(const std::string&, int) { return std::string(); }
};
