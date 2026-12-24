/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Kodi's own reader and filter of cue sheets (extracted by cue_sheet.py) over a folder that keeps or ignores the case
// of its names, as ext4 and SMB do.

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace
{
constexpr int LOGWARNING = 0, LOGERROR = 1, DIR_FLAG_DEFAULTS = 0;
struct CLog
{
  static void Log(int, const auto&...) {}
};
struct CURL
{
  static std::string GetRedacted(const std::string&) { return {}; }
};
struct Converter
{
  void unknownToUTF8(std::string&) {}
} g_charsetConverter;
struct ReplayGain
{
  struct Info
  {
    void SetGain(const std::string&) {}
    void SetPeak(const std::string&) {}
  };
};
struct CServiceBroker
{
  std::string GetMusicExtensions() { return ".flac|.ape|.cue|.m3u"; }
  static CServiceBroker GetFileExtensionProvider() { return {}; }
};
struct StringUtils
{
  static void TrimLeft(std::string& s) { s.erase(0, s.find_first_not_of(" \t\n\r")); }
  static void Trim(std::string& s)
  {
    TrimLeft(s);
    s.erase(s.find_last_not_of(" \t\n\r") + 1);
  }
  static bool isasciidigit(char c) { return c >= '0' && c <= '9'; }
  static int CompareNoCase(std::string_view a, std::string_view b)
  {
    const auto lower = [](unsigned char c) { return std::tolower(c); };
    return std::ranges::equal(a, b, {}, lower, lower) ? 0 : 1;
  }
  static bool EqualsNoCase(std::string_view a, std::string_view b) { return !CompareNoCase(a, b); }
  static bool StartsWithNoCase(std::string_view s, std::string_view p) { return EqualsNoCase(s.substr(0, p.size()), p); }
  static std::vector<std::string> Split(const std::string& s, const std::string& by)
  {
    std::vector<std::string> parts;
    for (const auto part : std::views::split(s, by))
      parts.emplace_back(part.begin(), part.end());
    return parts;
  }
};
struct URIUtils
{
  static std::string GetDirectory(const std::string& s) { return s.substr(0, s.find_last_of("/\\") + 1); }
  static std::string GetFileName(const std::string& s) { return s.substr(s.find_last_of("/\\") + 1); }
  static std::string AddFileToFolder(const std::string& folder, const std::string& file) { return folder + file; }
  static void RemoveExtension(std::string& s) { s.resize(std::min(s.rfind('.'), s.size())); }
  static std::string ReplaceExtension(std::string s, const std::string& extension)
  {
    RemoveExtension(s);
    return s + extension;
  }
};

//! the folder
bool ignoresCase;
std::vector<std::string> names;
std::string sheet;
int lookups;

struct CFile
{
  static bool Exists(const std::string& path)
  {
    ++lookups;
    return std::ranges::any_of(names, [&path](const auto& name)
                               { return name == path || (ignoresCase && StringUtils::EqualsNoCase(name, path)); });
  }
};
class CueReader;
struct CFileItem;
struct CFileItemList;
struct CSong;
struct CMusicInfoTag;

#include "document.inc"

struct FileReader : BufferReader
{
  explicit FileReader(const std::string&) : BufferReader(sheet) {}
};
struct CFileItem
{
  std::string path;
  bool folder{};
  std::shared_ptr<CCueDocument> document;
  CFileItem(std::string p, bool isFolder) : path(std::move(p)), folder(isFolder) {}
  bool IsFolder() const { return folder; }
  const std::string& GetPath() const { return path; }
  bool IsPath(const std::string& p) const { return p == path; }
  void SetCueDocument(const std::shared_ptr<CCueDocument>& d) { document = d; }
};
namespace MUSIC
{
bool IsCUESheet(const CFileItem& item)
{
  return item.path.ends_with(".cue");
}
bool IsAudio(const CFileItem& item)
{
  return item.path.ends_with(".flac") || item.path.ends_with(".ape");
}
} // namespace MUSIC
namespace PLAYLIST
{
bool IsPlayList(const CFileItem& item)
{
  return item.path.ends_with(".m3u");
}
} // namespace PLAYLIST
struct CFileItemList
{
  std::recursive_mutex m_lock;
  std::vector<std::shared_ptr<CFileItem>> m_items;
  auto begin() { return m_items.begin(); }
  auto end() { return m_items.end(); }
  bool Contains(const std::string& path) const
  {
    return std::ranges::any_of(m_items, [&path](const auto& item) { return item->path == path; });
  }
  void FilterCueItems();
};
struct CDirectory
{
  static bool GetDirectory(const std::string&, CFileItemList& items, const std::string&, int)
  {
    ++lookups;
    for (const auto& name : names)
      items.m_items.push_back(std::make_shared<CFileItem>(name, name.ends_with("/")));
    return true;
  }
};

#include "filter.inc"

struct Case
{
  const char* name;
  std::vector<std::string> files; //!< the FILE of each track of the sheet
  std::vector<std::string> listing;
  std::vector<int> tracks; //!< what each file of the listing becomes: its tracks, or 0 for the file itself
  int access{0}; //!< questions to the share
  const char* path{"music/album.cue"};
};
} // namespace

int main()
{
  const std::vector<Case> cases{
      {"same name", {"disc.flac", "disc.flac"}, {"music/disc.flac"}, {2}},
      {"name in other capitals", {"Disc.FLAC", "Disc.FLAC"}, {"music/disc.flac"}, {2}},
      {"extension in other capitals", {"disc.FLAC"}, {"music/disc.flac"}, {1}},
      {"name with a number sign", {"No. #5.FLAC"}, {"music/No. #5.flac"}, {1}},
      {"path of the computer that made it", {"V:\\Old\\Disc.flac"}, {"music/disc.flac"}, {1}},
      {"one file for each track", {"a.flac", "B.flac"}, {"music/a.flac", "music/b.flac"}, {1, 1}},
      {"two files of several tracks", {"a.flac", "a.flac", "b.flac"}, {"music/a.flac", "music/B.flac"}, {2, 1}},
      {"one file written in two ways", {"A.flac", "a.flac", "a.flac"}, {"music/a.flac"}, {3}},
      {"files after another one", {"b.flac"}, {"music/a.flac", "music/b.flac"}, {0, 1}},
      {"folder with the name of the file", {"disc.flac"}, {"music/disc.flac/", "music/Disc.flac"}, {0, 1}},
      {"file that is gone", {"no.flac"}, {"music/other.flac"}, {0}, 1},
      {"sheet of a converted file", {"disc.wav", "disc.wav"}, {"music/disc.flac"}, {2}, 1, "music/disc.cue"},
      {"the same in other capitals", {"disc.wav"}, {"music/Disc.flac"}, {1}, 1, "music/disc.cue"},
      {"its second extension", {"disc.wav"}, {"music/disc.ape"}, {1}, 1, "music/disc.cue"},
      {"sheet named after the file", {"no.wav"}, {"music/disc.flac"}, {1}, 1, "music/disc.flac.cue"},
      {"playlist beside the sheet", {"no.wav"}, {"music/disc.m3u"}, {0}, 1, "music/disc.cue"},
      {"named file that is not listed", {"disc.wav"}, {"music/disc.wav", "music/disc.flac"}, {-2, 0}, 1, "music/disc.cue"},
      // names that only differ in their case, which a share that ignores it cannot have
      {"the exact one of two", {"disc.flac"}, {"music/DISC.flac", "music/disc.flac"}, {0, 1}},
      {"each one of two", {"disc.flac", "DISC.flac"}, {"music/disc.flac", "music/DISC.flac"}, {1, 1}},
      {"neither of two", {"Disc.flac"}, {"music/disc.flac", "music/DISC.flac"}, {0, 0}, 1},
      {"two that the sheet names", {"Disc.flac"}, {"music/disc.flac", "music/DISC.flac"}, {1, 0}, 1, "music/disc.cue"},
  };
  int checks = 0, failures = 0;
  for (const bool smb : {false, true})
    for (const auto& test : cases)
    {
      const std::set<std::string> unique = [&test]
      {
        std::set<std::string> all;
        for (auto name : test.listing)
        {
          std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
          all.insert(name);
        }
        return all;
      }();
      if (smb && unique.size() != test.listing.size())
        continue;
      ignoresCase = smb;
      names = test.listing;
      sheet = "TITLE \"Record\"\n";
      for (size_t i = 0; i < test.files.size(); ++i)
      {
        if (!i || test.files[i] != test.files[i - 1])
          sheet += "FILE \"" + test.files[i] + "\" WAVE\n";
        sheet += "TRACK 0" + std::to_string(i + 1) + " AUDIO\nINDEX 01 0" + std::to_string(i) + ":00:00\n";
      }
      CFileItemList list;
      list.m_items.push_back(std::make_shared<CFileItem>(test.path, false));
      for (size_t i = 0; i < names.size(); ++i)
        if (test.tracks[i] != -2) // left out of the listing, for example by its extension
          list.m_items.push_back(std::make_shared<CFileItem>(names[i], names[i].ends_with("/")));
      lookups = 0;
      list.FilterCueItems();
      std::vector<int> tracks;
      for (const auto& item : list.m_items)
        tracks.push_back(!item->document ? 0
                                         : std::ranges::count(item->document->m_tracks, item->path,
                                                              &CCueDocument::CCueTrack::strFile));
      auto expected = test.tracks;
      std::erase(expected, -2);
      // a sheet that names no track of its file leaves the file out of the list
      const bool lost = std::ranges::any_of(list.m_items, [](const auto& item)
                                            { return item->document && !std::ranges::count(item->document->m_tracks,
                                                       item->path, &CCueDocument::CCueTrack::strFile); });
      ++checks;
      if (tracks != expected || lost || lookups != test.access)
      {
        ++failures;
        std::printf("FAIL %s%s:%s", test.name, smb ? ", SMB" : "", lost ? " file lost," : "");
        for (const int n : tracks)
          std::printf(" %d", n);
        std::printf(" tracks, %d questions\n", lookups);
      }
    }
  std::printf("Cue sheet failures: %d/%d\n", failures, checks);
  return failures != 0;
}
