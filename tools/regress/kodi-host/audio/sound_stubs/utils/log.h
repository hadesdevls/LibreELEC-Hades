// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// For sound_copy.cpp: what HadesSound.cpp calls of Kodi
#pragma once
enum
{
  LOGWARNING
};
struct CLog
{
  template<class... Args>
  static void Log(int, const char*, Args&&...)
  {
  }
};
