// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// For sound_copy.cpp: which video plays, as HadesSound.cpp asks it
#pragma once
#include <atomic>
namespace HADES_SCOPES
{
inline std::atomic<unsigned int> g_video{1};
inline unsigned int VideoNow()
{
  return g_video;
}
} // namespace HADES_SCOPES
