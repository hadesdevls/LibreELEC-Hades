// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CSettings for the host test of CFileCache with real threads (netcache_test.cpp): the three settings of the cache,
// set by the test before it opens a file (Settings > Services > Caching: memory in MB, read factor x100, 0 adaptive,
// chunk size in bytes)
#pragma once

#include <atomic>
#include <string>

class CSettings
{
public:
  static constexpr auto SETTING_FILECACHE_MEMORYSIZE = "filecache.memorysize";
  static constexpr auto SETTING_FILECACHE_READFACTOR = "filecache.readfactor";
  static constexpr auto SETTING_FILECACHE_CHUNKSIZE = "filecache.chunksize";

  static std::atomic<int>& MemorySize()
  {
    static std::atomic<int> value{64};
    return value;
  }
  static std::atomic<int>& ReadFactor()
  {
    static std::atomic<int> value{0};
    return value;
  }
  static std::atomic<int>& ChunkSize()
  {
    static std::atomic<int> value{128 * 1024};
    return value;
  }

  int GetInt(const std::string& id) const
  {
    if (id == SETTING_FILECACHE_MEMORYSIZE)
      return MemorySize();
    if (id == SETTING_FILECACHE_READFACTOR)
      return ReadFactor();
    if (id == SETTING_FILECACHE_CHUNKSIZE)
      return ChunkSize();
    return 0;
  }
};
