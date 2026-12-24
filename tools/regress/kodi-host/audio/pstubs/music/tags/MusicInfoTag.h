// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: a tag with nothing in it but the place of the song in an album
#include <string>
namespace MUSIC_INFO
{
class CMusicInfoTag
{
public:
  const std::string& GetAlbum() const { return m_album; }
  void SetAlbum(const std::string& album) { m_album = album; }
  int GetDiscNumber() const { return 0; }
  int GetTrackNumber() const { return m_track; }
  void SetTrackNumber(int track) { m_track = track; }
  int GetDuration() const { return 0; }

private:
  std::string m_album;
  int m_track{0};
};
} // namespace MUSIC_INFO
