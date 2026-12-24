// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
#pragma once

enum
{
  LOGINFO
};

struct CLog
{
  template<class... Args>
  static void Log(int, const char*, Args&&...)
  {
  }
};
