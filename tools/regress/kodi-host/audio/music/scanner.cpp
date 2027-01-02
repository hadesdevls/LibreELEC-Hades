/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Kodi's own folder scan (extracted by scanner.py) over a share, a tag reader and a library made here.

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr int LOGDEBUG = 0, LOGWARNING = 1, LOGERROR = 2, SCAN_RESCAN = 1, SCAN_ONLINE = 2;
constexpr int DIR_FLAG_DEFAULTS = 0, DIR_FLAG_NO_FILE_DIRS = 4, DIR_FLAG_NO_FILE_INFO = 16,
              DIR_FLAG_BYPASS_CACHE = 64;
struct CSettings
{
  static constexpr int SETTING_MUSICLIBRARY_ARTWORKLEVEL = 1, MUSICLIBRARY_ARTWORK_LEVEL_NONE = 0;
};
struct Settings
{
  bool m_bMusicLibraryCleanOnUpdate{};
  std::vector<std::string> m_audioExcludeFromScanRegExps;
  Settings* GetSettings() { return this; }
  Settings* GetAdvancedSettings() { return this; }
  Settings& GetLocalizeStrings() { return *this; }
  int GetInt(int) const { return 0; }
  std::string Get(int) { return {}; }
  std::string GetMusicExtensions() { return ".flac"; }
} settings;
struct CServiceBroker
{
  static Settings* GetSettingsComponent() { return &settings; }
  static Settings& GetResourcesComponent() { return settings; }
  static Settings& GetFileExtensionProvider() { return settings; }
};
struct Progress
{
  void SetTitle(const std::string&) {}
  void SetText(const std::string&) {}
  void SetPercentage(float) {}
};
struct CUtil
{
  static bool ExcludeFileOrFolder(const auto&, const auto&, int*) { return false; }
};
struct CURL
{
  static std::string GetRedacted(const std::string&) { return {}; }
};
struct CLog
{
  static void Log(int, const auto&...) {}
  static void LogF(int, const auto&...) {}
};
enum class SortBy
{
  LABEL
};
enum class SortOrder
{
  ASCENDING
};
namespace URIUtils
{
[[maybe_unused]] bool IsMultiPath(const std::string& p)
{
  return p.starts_with("union/");
}
[[maybe_unused]] std::string GetParentPath(std::string p)
{
  if (IsMultiPath(p))
    return "root/"; // that of its first folder
  p.pop_back();
  return p.substr(0, p.rfind('/') + 1);
}
} // namespace URIUtils
namespace StringUtils
{
bool EqualsNoCase(const std::string& a, const std::string& b)
{
  return a == b;
}
} // namespace StringUtils
namespace MUSIC
{
bool IsLyrics(const auto&)
{
  return false;
}
} // namespace MUSIC
namespace PLAYLIST
{
bool IsPlayList(const auto&)
{
  return false;
}
} // namespace PLAYLIST
namespace AudioType
{
enum class Type
{
  Single
};
}

struct CMusicInfoTag
{
  bool loaded{};
  bool cue{};
  bool Loaded() const { return loaded; }
  std::string GetCueSheet() const { return cue ? "embedded" : ""; }
};
struct CFileItemList;
struct CFileItem
{
  std::string path;
  CMusicInfoTag tag;
  bool pending{};
  bool IsFolder() const { return path.ends_with("/"); }
  bool IsParentFolder() const { return false; }
  bool IsPicture() const { return false; }
  const std::string& GetPath() const { return path; }
  CMusicInfoTag* GetMusicInfoTag() { return &tag; }
  bool HasCueDocument() const { return pending; }
  void LoadEmbeddedCue() { pending = true; }
  void LoadTracksFromCueDocument(CFileItemList& out);
};
using CFileItemPtr = std::shared_ptr<CFileItem>;
struct CFileItemList
{
  std::vector<CFileItemPtr> items;
  std::string directory;
  void Sort(SortBy, SortOrder) {}
  void FilterCueItems() {}
  void Clear() { items.clear(); }
  bool IsEmpty() const { return items.empty(); }
  std::string GetPath() const { return directory; }
  void Add(const CFileItemPtr& item) { items.push_back(item); }
  int Size() const { return static_cast<int>(items.size()); }
  CFileItemPtr operator[](int i) const { return items.at(i); }
};
void CFileItem::LoadTracksFromCueDocument(CFileItemList& out)
{
  for (int i = 0; i < 3; ++i)
    out.Add(std::make_shared<CFileItem>(*this));
  pending = false;
}

// The share. An event ("list root/", "exists root/", "read root/a.flac", "album root/a.flac") can change it
struct Folder
{
  std::vector<std::string> entries;
  bool listable{true};
};
struct World
{
  bool online{true}, cached{}, gaveUp{};
  std::map<std::string, Folder> share;
  std::set<std::string> untagged, noMedia;
  std::map<std::string, std::function<void()>> events;
  std::vector<std::string> reads;
  std::atomic_bool* stop{};
  void Event(const std::string& name)
  {
    if (auto e = events.extract(name))
      e.mapped()();
  }
  bool Has(const std::string& p) const { return online && share.contains(p); }
} world;

// (XFILE: the wait for a server that does not answer, and whether it ended without one)
struct CWaitForServer
{
  static bool GaveUp() { return world.gaveUp; }
};
struct CDirectory
{
  static bool Exists(const std::string& p, bool = true)
  {
    world.Event("exists " + p);
    return world.Has(p);
  }
  static bool GetDirectory(const std::string& p, CFileItemList& items, const std::string&, int)
  {
    items.directory = p;
    const bool ok = world.Has(p) && world.share.at(p).listable;
    // a listing that fails can leave some of the entries
    if (world.Has(p))
      for (const auto& entry : world.share.at(p).entries)
      {
        items.Add(std::make_shared<CFileItem>());
        items.items.back()->path = entry;
        items.items.back()->tag = {world.cached, entry.ends_with("disc.flac")};
        if (!ok)
          break;
      }
    world.Event("list " + p);
    return ok;
  }
};
struct IMusicInfoTagLoader
{
  bool Load(const std::string& path, CMusicInfoTag& tag)
  {
    world.reads.push_back(path);
    world.Event("read " + path);
    tag.loaded = world.online && !world.untagged.contains(path);
    return tag.loaded;
  }
};
struct CMusicInfoTagLoaderFactory
{
  static IMusicInfoTagLoader* CreateLoader(const CFileItem&) { return new IMusicInfoTagLoader; }
};

struct CSong
{
  std::string file;
  int plays{};
};
struct CAlbum
{
  std::string strPath, strAlbum;
  int idAlbum{};
  AudioType::Type releaseType{};
  std::vector<CSong> songs;
};
using Songs = std::map<std::string, std::vector<CSong>>;
struct Row
{
  std::string hash;
  std::vector<CSong> songs;
};
std::map<std::string, Row> stored;
struct Library
{
  bool opens{true}, reads{true};
  bool Open() { return opens; }
  void Close() {}
  void UpdateSources() {}
  bool GetPaths(std::set<std::string>& paths)
  {
    for (const auto& [path, row] : stored)
      paths.insert(path);
    return reads;
  }
  int GetSourceFromPath(const std::string& path) { return path.starts_with("unknown/") ? -1 : 1; }
  bool GetPathHash(const std::string& path, std::string& hash)
  {
    const auto row = stored.find(path);
    if (row != stored.end())
      hash = row->second.hash;
    return row != stored.end();
  }
  int AddPath(const std::string& path)
  {
    stored.try_emplace(path);
    return 1;
  }
  void SetPathHash(const std::string& path, const std::string& hash)
  {
    if (!hash.empty() || world.Has(path))
      stored[path].hash = hash;
  }
  bool RemoveSongsFromPath(const std::string& path, Songs& songs)
  {
    const auto row = stored.extract(path);
    if (row)
      for (const auto& song : row.mapped().songs)
        songs[song.file].push_back(song);
    return !songs.empty();
  }
  void AddAlbum(const CAlbum& album, int)
  {
    auto& songs = stored[album.strPath].songs;
    songs.insert(songs.end(), album.songs.begin(), album.songs.end());
    world.Event("album " + album.strAlbum);
  }
};

struct CInfoScanner
{
  enum class ContentFound
  {
    None,
    NewContentFound
  };
  enum class ScanComplete
  {
    Completed,
    Stopped
  };
  enum class InfoRet
  {
    CANCELLED,
    NOT_FOUND,
    ADDED
  };
};
struct CMusicInfoScanner : CInfoScanner
{
#include "members.inc"
  struct
  {
    void StopThread() {}
  } m_fileCountReader;
  Progress* m_handle{};
  std::set<std::string> m_pathsToScan;
  std::set<int> m_albumsAdded;
  int m_scanType{}, m_regexpCache{}, m_flags{}, m_itemCount{}, m_currentItem{}, m_idSourcePath{};
  bool m_bRunning{}, m_needsCleanup{}, m_bClean{}, cleaned{};
  std::atomic_bool m_bStop{};
  Library m_musicDatabase;
  std::pair<ScanComplete, ContentFound> DoScan(const std::string&);
  InfoRet ScanTags(const CFileItemList&, CFileItemList&);
  void Start(const std::string&, int);
  void ProcessPaths();
  void Process()
  {
    if (m_bClean && m_pathsToScan.empty())
      cleaned = true;
    else
      ProcessPaths();
  }
  void ScrapeInfoAddedAlbums() {}
  void RetrieveLocalArt() {}
};
std::string Prettify(const std::string&)
{
  return {};
}
bool HasNoMedia(const std::string& p)
{
  return world.noMedia.contains(p);
}
void OnDirectoryScanned(const std::string&)
{
}
void FindArtForAlbums(const std::vector<CAlbum>&, const std::string&)
{
}
int CountFiles(const CFileItemList& items, bool)
{
  return items.Size();
}
void GetPathHash(const CFileItemList& items, std::string& hash)
{
  for (const auto& item : items.items)
    hash += item->GetPath() + ";";
}
void FileItemsToAlbums(const CFileItemList& items, std::vector<CAlbum>& albums, Songs* old)
{
  for (const auto& item : items.items)
  {
    const auto& path = item->GetPath();
    if (albums.empty() || albums.back().strAlbum != path)
    {
      albums.emplace_back().strAlbum = path;
      albums.back().idAlbum = static_cast<int>(albums.size());
    }
    auto& songs = albums.back().songs;
    const size_t track = songs.size();
    songs.push_back({path, old->contains(path) && track < (*old)[path].size() ? (*old)[path][track].plays : 0});
  }
}

#include "scanner.inc"

int checks{}, failures{};
std::string current;
void Check(bool valid, const char* what)
{
  ++checks;
  if (!valid)
  {
    ++failures;
    std::printf("FAIL %s: %s\n", current.c_str(), what);
  }
}

using Event = std::pair<std::string, std::function<void()>>;
struct Scan
{
  std::string path;
  bool clean{};
  int flags{};
  std::vector<Event> events{};
  bool stopped{}, opens{true}, reads{true};
};
bool Run(const Scan& scan)
{
  CMusicInfoScanner scanner;
  settings.m_bMusicLibraryCleanOnUpdate = scan.clean;
  world.events.clear();
  world.events.insert(scan.events.begin(), scan.events.end());
  world.reads.clear();
  world.stop = &scanner.m_bStop;
  scanner.m_bStop = scan.stopped;
  scanner.m_musicDatabase.opens = scan.opens;
  scanner.m_musicDatabase.reads = scan.reads;
  scanner.Start(scan.path, scan.flags);
  Check(world.events.empty(), "every event happened");
  world.stop = nullptr;
  return scanner.cleaned;
}
void Stop()
{
  *world.stop = true;
}
void Drop()
{
  world.online = false;
}
//! the server of the share does not answer, and the wait for it ended
void GiveUp()
{
  world.online = false;
  world.gaveUp = true;
}

//! songs of a folder and the sum of their play counts; -1 without the folder
std::pair<int, int> Has(const std::string& path)
{
  if (!stored.contains(path))
    return {-1, 0};
  int plays = 0;
  for (const auto& song : stored.at(path).songs)
    plays += song.plays;
  return {static_cast<int>(stored.at(path).songs.size()), plays};
}
const std::string DISC = "root/disc.flac", OTHER = "root/other.flac";
constexpr std::pair ALL{4, 4}; //!< the three tracks of the sheet and the other file, each played once

//! a source with one folder of four songs, each played once, and a new file name order to find
void OneFolder(bool changed = true)
{
  world = {};
  world.share["root/"] = {{DISC, OTHER}};
  stored = {{"root/", {changed ? "old" : DISC + ";" + OTHER + ";", {{DISC, 1}, {DISC, 1}, {DISC, 1}, {OTHER, 1}}}}};
}

void Ordinary()
{
  current = "ordinary scan";
  OneFolder();
  Run({});
  Check(Has("root/") == ALL && world.reads.size() == 2, "a changed folder is read again");
  Run({});
  Check(Has("root/") == ALL && world.reads.empty(), "an unchanged folder is not");
  Run({"", false, SCAN_RESCAN});
  Check(Has("root/") == ALL && world.reads.size() == 2, "unless asked");
  world.share["root/"].entries = {OTHER};
  Run({});
  Check(Has("root/") == std::pair(1, 1), "a removed file goes");
  world.share["root/"].entries.clear();
  Run({});
  Check(Has("root/") == std::pair(0, 0), "and the last one");
  current = "file without tags";
  OneFolder();
  world.untagged = {OTHER};
  Run({});
  Check(Has("root/") == std::pair(3, 3), "the others are added");
  Run({});
  Check(world.reads.empty(), "and the folder is not read every time");
}

void CutShort()
{
  const std::vector<std::pair<std::string, Scan>> stops{
      {"stopped before", {"", false, 0, {}, true}},
      {"stopped at the first file", {"", false, 0, {{"read " + DISC, Stop}}}},
      {"stopped when listed", {"", false, 0, {{"list root/", Stop}}}},
      {"share lost at the first file", {"", false, 0, {{"read " + DISC, Drop}}}},
      {"share lost at the last file", {"", false, 0, {{"read " + OTHER, Drop}}}},
      {"share lost when listed", {"", false, 0, {{"list root/", Drop}}}},
      {"the same with cleaning", {"", true, 0, {{"list root/", Drop}}}},
      {"no answer at the first file", {"", false, 0, {{"read " + DISC, GiveUp}}}},
      {"no answer at the last file", {"", false, 0, {{"read " + OTHER, GiveUp}}}},
      {"no answer when listed, cleaning", {"", true, 0, {{"list root/", GiveUp}}}},
  };
  for (const auto& [name, scan] : stops)
  {
    current = name;
    OneFolder();
    Run(scan);
    Check(Has("root/") == ALL, "the library keeps its songs and play counts");
    world.online = true;
    world.gaveUp = false;
    Run({});
    Check(Has("root/") == ALL && world.reads.size() == 2, "the next scan reads the folder");
    Run({});
    Check(Has("root/") == ALL && world.reads.empty(), "once");
  }
  current = "no answer";
  OneFolder();
  Run({"", false, 0, {{"read " + DISC, GiveUp}}});
  Check(world.reads.size() == 1, "nothing more is asked of the server");
  current = "stopped between two albums";
  OneFolder();
  Run({"", false, 0, {{"album " + DISC, Stop}}});
  Check(Has("root/") == ALL, "a replacement that began is finished");
}

void Offline()
{
  for (bool clean : {false, true})
    for (bool partial : {false, true})
    {
      current = std::string("folder that cannot be listed") + (clean ? ", cleaning" : "") + (partial ? ", partly" : "");
      OneFolder();
      world.share["root/"].listable = false;
      if (!partial)
        world.share["root/"].entries.clear();
      Run({"", clean});
      Check(Has("root/") == ALL, "its songs stay");
      world.share["root/"] = {{DISC, OTHER}};
      Run({"", clean});
      Check(Has("root/") == ALL && world.reads.size() == 2, "and it is read later");
    }
  for (bool clean : {false, true})
  {
    current = clean ? "source offline, cleaning" : "source offline";
    OneFolder(false);
    world.online = false;
    Run({"", clean});
    Check(Has("root/") == ALL, "its songs stay");
  }
}

const std::string CHILD = "root/cd/", SUB = "root/cd/two/";
//! a source whose folder "cd", with another folder in it, was deleted
void Deleted()
{
  world = {};
  world.share["root/"] = {};
  stored = {{"root/", {}}, {CHILD, {"old", {{"a", 1}}}}, {SUB, {"", {{"b", 1}, {"c", 1}}}}};
}
void Cleaning()
{
  constexpr std::pair ONE{1, 1}, TWO{2, 2};
  current = "deleted folder, cleaning";
  Deleted();
  Run({"", true});
  Check(!stored.contains(CHILD) && !stored.contains(SUB) && stored.contains("root/"), "it goes, with what it held");
  current = "deleted folder, no cleaning";
  Deleted();
  Run({"", false});
  Check(Has(CHILD) == ONE && Has(SUB) == TWO, "it stays");
  for (bool clean : {false, true})
  {
    current = clean ? "folder deleted while it is listed, cleaning" : "folder deleted while it is listed";
    Deleted();
    world.share[CHILD] = {{CHILD + "left.flac", CHILD + "more.flac"}, false};
    Run({"", clean, 0, {{"list " + CHILD, [] { world.share.erase(CHILD); }}}});
    Check(clean ? !stored.contains(CHILD) : Has(CHILD) == ONE, "it goes only when cleaning");
  }
  current = "share lost after its first folder";
  Deleted();
  Run({"", true, 0, {{"list root/", Drop}}});
  Check(Has(CHILD) == ONE && Has(SUB) == TWO, "nothing is taken for deleted");
  current = "no answer after its first folder";
  Deleted();
  Run({"", true, 0, {{"list root/", GiveUp}}});
  Check(Has(CHILD) == ONE && Has(SUB) == TWO, "nothing is taken for deleted");
  current = "share lost while a folder is looked for";
  Deleted();
  Run({"", true, 0, {{"exists " + CHILD, Drop}}});
  Check(Has(CHILD) == ONE && Has(SUB) == TWO, "nothing is taken for deleted");
  current = "stopped while a folder is looked for";
  Deleted();
  Run({"", true, 0, {{"exists root/", [] { world.events["exists root/"] = Stop; }}}});
  Check(Has(CHILD) == ONE && Has(SUB) == TWO, "nothing is taken for deleted");
  current = "folder that its parent does not show";
  Deleted();
  world.share[CHILD] = {{}, false};
  Run({"", true});
  Check(Has(CHILD) == ONE, "it stays while it can be reached");
  current = "several folders in one, one of them deleted";
  Deleted();
  stored["union/"] = {"old", {{"d", 1}}};
  Run({"", true});
  Check(Has("union/") == ONE, "it stays");
  current = "deleted folder of a parent without media";
  Deleted();
  world.noMedia = {"root/"};
  Run({"", true});
  Check(Has(CHILD) == ONE, "a parent that was not read says nothing");
}

void FirstScan()
{
  struct First
  {
    const char* name;
    bool online, clean, listed;
    std::vector<Event> events;
    const char* path;
  };
  for (const First& first : std::vector<First>{
           {"first scan with the source offline", false, false, true, {}, "root/"},
           {"the same with cleaning", false, true, true, {}, "root/"},
           {"first scan of a folder that cannot be listed", true, false, false, {}, "root/"},
           {"first scan that loses the share", true, false, true, {{"read " + OTHER, Drop}}, "root/"},
           {"first scan that gives up on its server", true, false, true, {{"read " + DISC, GiveUp}}, "root/"},
           {"the same at its last file", true, false, true, {{"read " + OTHER, GiveUp}}, "root/"},
           {"folder of no source, offline", false, false, true, {}, "unknown/"}})
  {
    current = first.name;
    world = {};
    world.online = first.online;
    world.share["root/"] = {{DISC, OTHER}, first.listed};
    stored.clear();
    Run({first.path, first.clean, 0, first.events});
    world.online = world.share["root/"].listable = true;
    world.gaveUp = false;
    Run({});
    if (first.path == std::string("root/"))
      Check(Has("root/").first == 4, "the next update of the library finds it");
    else
      Check(stored.empty(), "it is not remembered");
  }
  current = "first scan that is stopped";
  world = {};
  world.share["root/"] = {{DISC, OTHER}};
  stored.clear();
  Run({"root/", false, 0, {{"read " + DISC, Stop}}});
  Check(stored.empty(), "it leaves nothing behind");
}

void Unreadable()
{
  for (bool opens : {false, true})
  {
    current = opens ? "folders of the library not read" : "library not opened";
    OneFolder();
    stored.clear();
    Check(!Run({"", true, 0, {}, false, opens, !opens}), "no cleaning follows");
    Check(world.reads.empty(), "no scan either");
  }
  current = "empty library";
  Check(Run({"", true}), "it is cleaned");
}
} // namespace

int main()
{
  Ordinary();
  CutShort();
  Offline();
  Cleaning();
  FirstScan();
  Unreadable();
  std::printf("Music scan failures: %d/%d\n", failures, checks);
  return failures != 0;
}
