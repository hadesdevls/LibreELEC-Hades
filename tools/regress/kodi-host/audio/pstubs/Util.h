// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: what PAPlayer uses of CUtil
#include <cstdint>
class CUtil
{
public:
  static double ConvertMilliSecsToSecs(int64_t offset) { return offset / 1000.0; }
};
