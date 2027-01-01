// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Built by home_title.py with windows/HomeTitle.* of the source.
#include <format>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

int checks = 0, failures = 0;
const std::string MediaTypeMovie = "movie", MediaTypeTvShow = "tvshow", MediaTypeSeason = "season", MediaTypeEpisode = "episode",
                  MediaTypeMusicVideo = "musicvideo", MediaTypeSong = "song", MediaTypeAlbum = "album";
struct CBookmark
{
  double timeInSeconds{0}, totalTimeInSeconds{0};
  bool IsPartWay() const { return timeInSeconds > 0; }
};
struct CVideoInfoTag
{
  std::string m_type, m_strTitle, m_strShowTitle;
  int m_iSeason{-1}, m_iEpisode{-1}, year{0};
  std::vector<std::string> m_artist;
  CBookmark resume;
  bool HasYear() const { return year > 0; }
  int GetYear() const { return year; }
  CBookmark GetResumePoint() const { return resume; }
};
namespace MUSIC_INFO
{
struct CMusicInfoTag
{
  std::string type, artist, title, album, albumArtist;
  int year{0};
  const std::string& GetType() const { return type; }
  const std::string& GetArtistString() const { return artist; }
  const std::string& GetAlbumArtistString() const { return albumArtist; }
  const std::string& GetTitle() const { return title; }
  const std::string& GetAlbum() const { return album; }
  int GetYear() const { return year; }
};
}
struct CFileItem
{
  std::string label;
  std::map<std::string, std::string> art;
  std::optional<CVideoInfoTag> video;
  std::optional<MUSIC_INFO::CMusicInfoTag> music;
  bool parent{false};
  bool IsParentFolder() const { return parent; }
  bool HasVideoInfoTag() const { return video.has_value(); }
  bool HasMusicInfoTag() const { return music.has_value(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return &*video; }
  const MUSIC_INFO::CMusicInfoTag* GetMusicInfoTag() const { return &*music; }
  std::string GetArt(const std::string& name) const { const auto found = art.find(name); return found == art.end() ? "" : found->second; }
  const std::string& GetLabel() const { return label; }
};
namespace StringUtils
{
template<typename... Args> std::string Format(std::string_view text, Args... args) { return std::vformat(text, std::make_format_args(args...)); }
std::string Join(const std::vector<std::string>& all, const std::string& with)
{
  std::string text;
  for (const auto& one : all)
    text += (text.empty() ? "" : with) + one;
  return text;
}
}
namespace KODI::HOME { std::string TimeLeft(double seconds) { return std::to_string(static_cast<int>(seconds) / 60) + " min left"; } }
#include "HomeTitle.h"
#include "HomeTitle.cpp"

void check(const char* what, const CFileItem& item, const std::string& right)
{
  ++checks;
  const auto said = KODI::HOME::TitleOf(item);
  const std::string got = said.over + "|" + said.title + "|" + said.line + "|" + said.left + "|" + said.picture + "|" + said.shape;
  if (got == right)
    return;
  ++failures;
  std::cout << "FAIL: " << what << ": " << got << ", and not " << right << '\n';
}

CFileItem Video(const CVideoInfoTag& tag, std::map<std::string, std::string> art, const std::string& label = "as in the list")
{
  return {label, std::move(art), tag, {}, false};
}

int main()
{
  using Art = std::map<std::string, std::string>;
  check("a film", Video({"movie", "Ember", "", -1, -1, 2025}, {{"poster", "p"}, {"thumb", "t"}, {"icon", "i"}}), "|Ember|2025||p|poster");
  check("half seen", Video({"movie", "Ember", "", -1, -1, 0, {}, {600, 6000}}, {}), "|Ember||90 min left||");
  check("seen whole, or not begun", Video({"movie", "Ember", "", -1, -1, 0, {}, {0, 6000}}, {}), "|Ember||||");
  check("an episode", Video({"episode", "The Bell", "Orbital", 1, 4, 2021}, {{"thumb", "t"}, {"tvshow.poster", "p"}}), "Orbital|The Bell|1×04||t|still");
  check("an episode without its picture", Video({"episode", "The Bell", "Orbital", 1, 12}, {{"thumb", "DefaultVideo.png"}, {"tvshow.poster", "p"}}), "Orbital|The Bell|1×12||p|poster");
  check("a special, and one without its season", Video({"episode", "Extra", "Orbital", 0, 3}, {}), "Orbital|Extra|0×03|||");
  check("one that has only its number", Video({"episode", "Extra", "Orbital", -1, 3}, {}), "Orbital|Extra|3|||");
  check("one without a number", Video({"episode", "", "Orbital", 1, -1}, {}), "Orbital|as in the list||||");
  check("a season", Video({"season", "", "Orbital", 2}, {{"season.poster", "s"}, {"tvshow.poster", "p"}}, "Season 2"), "Orbital|Season 2|||s|poster");
  check("a series", Video({"tvshow", "Orbital", "Orbital", -1, -1, 2021}, {{"poster", "p"}}), "|Orbital|2021||p|poster");
  check("a collection", Video({"set", "", ""}, {{"set.poster", "p"}}, "The Trilogy"), "|The Trilogy|||p|poster");
  check("a person", Video({"actor", "", ""}, {{"poster", "p"}, {"thumb", "face"}}, "Ana"), "|Ana|||face|square");
  check("a music video", Video({"musicvideo", "Salt", "", -1, -1, 2020, {"Ember Lane", "Nadia"}}, {{"thumb", "t"}}), "Ember Lane, Nadia|Salt|2020||t|still");
  check("a song", {"01. Salt", {{"thumb", "c"}, {"icon", "DefaultAudio.png"}}, {}, MUSIC_INFO::CMusicInfoTag{"song", "Ember Lane", "Salt", "Night Trains", "Several", 2024}}, "Ember Lane|Salt|Night Trains||c|square");
  check("an album", {"x", {{"thumb", "c"}}, {}, MUSIC_INFO::CMusicInfoTag{"album", "Ember Lane", "", "Night Trains", "Several", 2024}}, "Several|Night Trains|2024||c|square");
  check("an album of nobody knows when", {"x", {}, {}, MUSIC_INFO::CMusicInfoTag{"album", "", "", "Night Trains", "Night Trains", 0}}, "|Night Trains||||");
  check("a file", {"holiday.mkv", {{"icon", "DefaultVideo.png"}}, {}, {}}, "|holiday.mkv||||");
  check("an add-on, with its icon", {"Some add-on", {{"icon", "/a/icon.png"}}, {}, {}}, "|Some add-on|||/a/icon.png|square");
  CFileItem back{"..", {{"icon", "x"}}, {}, {}, true};
  check("the line that goes back is of nothing", back, "|||||");
  std::cout << "Title of a menu failures: " << failures << '/' << checks << '\n';
  return failures != 0;
}
