// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CSettings for the host test of CFile::Open (fileopen_test.cpp): the settings of the cache as netstubs gives them
// (a cache of 8 MB in memory, the read factor adaptive, chunks of 128 KiB), and the buffer mode that File.cpp reads for
// a disc or a video (3: no buffer; the test asks for the cache with READ_CACHED)
#pragma once

#include <string>

class CSettings
{
public:
  static constexpr auto SETTING_FILECACHE_BUFFERMODE = "filecache.buffermode";
  static constexpr auto SETTING_FILECACHE_MEMORYSIZE = "filecache.memorysize";
  static constexpr auto SETTING_FILECACHE_READFACTOR = "filecache.readfactor";
  static constexpr auto SETTING_FILECACHE_CHUNKSIZE = "filecache.chunksize";

  int GetInt(const std::string& id) const
  {
    if (id == SETTING_FILECACHE_BUFFERMODE)
      return 3;
    if (id == SETTING_FILECACHE_MEMORYSIZE)
      return 8;
    if (id == SETTING_FILECACHE_READFACTOR)
      return 0;
    if (id == SETTING_FILECACHE_CHUNKSIZE)
      return 128 * 1024;
    return 0;
  }
};
