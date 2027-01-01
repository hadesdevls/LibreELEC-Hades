// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// For sound_copy.cpp: what HadesSound.cpp calls of Kodi
#pragma once
#include <cstdint>
class CDataCacheCore
{
public:
  int64_t GetPlayTime() const { return time; }
  int64_t time{0}; // Of the film, in ms.
};
inline CDataCacheCore g_data;
