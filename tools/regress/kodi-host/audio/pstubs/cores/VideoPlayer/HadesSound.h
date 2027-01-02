// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
// Whether somebody looks at the sound, as the tests of the decoder need it (HADES_SOUND measures it in a thread of its own)
#pragma once
#include <atomic>
namespace HADES_SOUND
{
inline std::atomic<bool> g_testLooks{false};
inline bool IsOpen()
{
  return g_testLooks;
}
} // namespace HADES_SOUND
