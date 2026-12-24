/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Kodi's own steps of a folder that is scanned again (extracted by rescan.py): the old songs are taken out, the new
// ones matched with them and added. Every statement goes to the database behind standard input and output.

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
constexpr int LOGDEBUG = 0, LOGERROR = 1, MediaTypeSong = 0;
constexpr std::string_view VARIOUSARTISTS_MBID = "various";
struct CLog
{
  static void Log(int, const auto&...) {}
  static void LogF(int, const auto&...) {}
};
struct StringUtils
{
  static void ToLower(std::string&) {}
  static bool EqualsNoCase(const std::string& a, const std::string& b) { return a == b; }
  static std::vector<std::string> Split(const std::string& s, const std::string&) { return {s}; }
  static auto SplitMulti(const auto& v, const std::vector<std::vector<std::string_view>>&) { return v; }
  static std::string Trim(const std::string& s) { return s; }
  static int utf8_strlen(const std::string& s) { return static_cast<int>(s.size()); }
  static std::string Join(const std::vector<std::string>& parts, const std::string& by)
  {
    std::string all;
    for (const auto& part : parts)
      all += (all.empty() ? "" : by) + part;
    return all;
  }
};
struct URIUtils
{
  static bool HasSlashAtEnd(const std::string& p) { return p.ends_with("/"); }
  static void AddSlashAtEnd(std::string& p) { p += '/'; }
};
struct Service
{
  std::string m_musicItemSeparator{" / "};
  Service* GetAdvancedSettings() { return this; }
  Service& GetLocalizeStrings() { return *this; }
  std::string Get(int) { return "Various"; }
} service;
struct CServiceBroker
{
  static Service& GetResourcesComponent() { return service; }
  static Service* GetSettingsComponent() { return &service; }
};

struct CMusicInfoTag
{
  int track{};
  std::string album, mbid;
  int GetTrackAndDiscNumber() const { return track; }
  std::string GetMusicBrainzAlbumID() const { return mbid; }
  std::string GetAlbum() const { return album; }
};
struct CFileItem
{
  std::string path;
  CMusicInfoTag tag;
  const std::string& GetPath() const { return path; }
  CMusicInfoTag* GetMusicInfoTag() { return &tag; }
};
struct CFileItemList
{
  std::vector<std::shared_ptr<CFileItem>> items;
  int Size() const { return static_cast<int>(items.size()); }
  const auto& operator[](int i) const { return items.at(i); }
};
struct Credit
{
  explicit Credit(const std::string&, const std::string& = {}) {}
  std::string GetArtist() const { return "Band"; }
  void SetSortName(const std::string&) {}
};
struct CDateTime
{
  std::string text;
  bool IsValid() const { return !text.empty(); }
  std::string GetAsDBDateTime() const { return text; }
};
struct CSong
{
  int iTrack{}, idSong{-1}, iTimesPlayed{}, userrating{};
  float rating{};
  CDateTime dateNew, lastPlayed;
  std::string strFileName, strThumb, strDiscSubtitle, strReleaseDate, strRecordLabel, strAlbumType;
  std::vector<Credit> artistCredits;
  std::vector<std::string> genre, artist{"Band"};
  bool bCompilation{};
  CSong() = default;
  explicit CSong(const CFileItem& item) : iTrack(item.tag.track), strFileName(item.path) {}
  const std::vector<std::string>& GetArtist() const { return artist; }
  const std::vector<std::string>& GetAlbumArtist() const { return artist; }
  void SetAlbumArtist(const std::vector<std::string>& a) { artist = a; }
  std::string GetAlbumArtistSort() const { return "Band"; }
};
struct CAlbum
{
  std::string strMusicBrainzAlbumID, strAlbum, strArtistSort, strReleaseDate, strLabel, strType;
  std::vector<CSong> songs;
  std::vector<Credit> artistCredits;
  std::vector<std::string> genre;
  bool bCompilation{};
  CAlbum() = default;
  explicit CAlbum(const CFileItem& item) : strMusicBrainzAlbumID(item.tag.mbid) {}
};
struct CMusicInfoScanner
{
  static void FileItemsToAlbums(const CFileItemList&, std::vector<CAlbum>&, std::map<std::string, std::vector<CSong>>*);
};

struct Dataset
{
  std::vector<std::string> rows;
  size_t row{};
  int id{};
  std::string Ask(const std::string& sql)
  {
    std::string answer;
    std::cout << sql << std::endl;
    if (!std::getline(std::cin, answer))
      std::exit(3);
    return answer;
  }
  bool query(const std::string& sql)
  {
    rows.resize(std::stoul(Ask(sql)));
    for (auto& r : rows)
      std::getline(std::cin, r);
    row = 0;
    return true;
  }
  void exec(const std::string& sql)
  {
    const std::string answer = Ask(sql);
    if (answer == "error")
      throw 1;
    id = std::stoi(answer);
  }
  int num_rows() const { return static_cast<int>(rows.size()); }
  bool eof() const { return row >= rows.size(); }
  void next() { ++row; }
  void close() {}
  int lastinsertid() const { return id; }
};
[[gnu::format(printf, 1, 2)]] std::string PrepareSQL(const char* format, ...)
{
  char text[1024];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  return text;
}

struct CMusicDatabase
{
  std::unique_ptr<Dataset> m_pDS{std::make_unique<Dataset>()};
  int* m_pDB{&m_pDS->id};
  bool m_sqlite{true};
  std::map<std::string, int, std::less<>> m_genreCache, m_pathCache;
#include "members.inc"
  void SetLibraryLastUpdated() {}
  std::string GetArtForItem(int, int, const char*) { return "art"; }
  void AnnounceRemove(int, int) {}
  CSong GetSongFromDataset()
  {
    CSong song;
    std::istringstream(m_pDS->rows.at(m_pDS->row)) >> song.idSong >> song.strFileName >> song.iTrack >>
        song.iTimesPlayed >> song.rating >> song.userrating >> song.dateNew.text >> song.lastPlayed.text;
    return song;
  }
  void EmptyCache();
  bool RemoveSongsFromPath(const std::string&, std::map<std::string, std::vector<CSong>>&, bool exact = true);
  int Insert(const CSong&, int idAlbum);
};

#include "scanner.inc"

#include "database.inc"

//! the insertion of AddSong(), with the values that this test does not look at
int CMusicDatabase::Insert(const CSong& song, int idAlbum)
{
  struct
  {
    std::string Get() const { return {}; }
  } replayGain;
  const int idSong = song.idSong, iTrack = song.iTrack, iTimesPlayed = song.iTimesPlayed,
            userrating = song.userrating;
  constexpr int idPath = 1, iDuration = 0, iBPM = 0, iBitRate = 0, iSampleRate = 0, iChannels = 0, votes = 0,
                iStartOffset = 0, iEndOffset = 0;
  const float rating = song.rating;
  const CDateTime &dtDateNew = song.dateNew, &dtLastPlayed = song.lastPlayed;
  const std::string artistDisp, strTitle, strRelease, strOriginal, strDiscSubtitle, strFileName = song.strFileName,
                                                                                    strDateMedia,
                                                                                    strMusicBrainzTrackID, artistSort,
                                                                                    strComment, strMood;
  int idNew = -1;
  std::string strSQL;
  try
  {
#include "insert.inc"
  }
  catch (int)
  {
  }
  return idNew;
}
} // namespace

//! rescan <0 for MySQL> <folder> [<file> <track> <album> <MusicBrainz id or ->]..., "--" between folders
int main(int argc, char** argv)
{
  CMusicDatabase database;
  database.m_sqlite = argv[1][0] != '0';
  for (int i = 2; i < argc; ++i)
  {
    if (argv[i] == std::string("commit"))
    {
      database.EmptyCache();
      continue;
    }
    std::map<std::string, std::vector<CSong>> previous;
    std::vector<CAlbum> albums;
    CFileItemList items;
    database.RemoveSongsFromPath(argv[i], previous);
    while (i + 4 < argc && argv[i + 1] != std::string("--"))
    {
      const std::string mbid = argv[i + 4];
      items.items.push_back(std::make_shared<CFileItem>(
          CFileItem{argv[i + 1], {std::stoi(argv[i + 2]), argv[i + 3], mbid == "-" ? "" : mbid}}));
      i += 4;
    }
    ++i;
    CMusicInfoScanner::FileItemsToAlbums(items, albums, &previous);
    for (size_t album = 0; album < albums.size(); ++album)
      for (const auto& song : albums[album].songs)
        database.Insert(song, static_cast<int>(album) + 1);
  }
}
