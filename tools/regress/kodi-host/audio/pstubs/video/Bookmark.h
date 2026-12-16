// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: what PAPlayer writes in the bookmark of a file it closes
#include <string>
class CBookmark
{
public:
  double timeInSeconds = 0;
  double totalTimeInSeconds = 0;
  std::string player;
  std::string playerState;
};
