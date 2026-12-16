// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: no file is of an audio CD
class CFileItem;
namespace KODI::MUSIC
{
inline bool IsCDDA(const CFileItem&)
{
  return false;
}
} // namespace KODI::MUSIC
