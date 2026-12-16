// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CAdvancedSettings for the host test of CFileCache with real threads (netcache_test.cpp): the timeouts that
// CFileCache::FinishClosing() reads
#pragma once

class CAdvancedSettings
{
public:
  int m_sambaclienttimeout = 30;
  int m_nfsTimeout = 30;
};
