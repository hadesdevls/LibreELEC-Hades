// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: a tag with nothing in it
#include <string>
namespace MUSIC_INFO
{
class CMusicInfoTag
{
public:
  const std::string& GetAlbum() const { return m_album; }
  int GetDiscNumber() const { return 0; }
  int GetTrackNumber() const { return 0; }
  int GetDuration() const { return 0; }

private:
  std::string m_album;
};
} // namespace MUSIC_INFO
