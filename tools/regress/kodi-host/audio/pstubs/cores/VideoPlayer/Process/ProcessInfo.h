// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: the process information that PAPlayer makes, and gives the data cache
class CDataCacheCore;
class CProcessInfo
{
public:
  static CProcessInfo* CreateInstance() { return new CProcessInfo; }
  virtual ~CProcessInfo() = default;
  void SetDataCache(CDataCacheCore*) {}
};
