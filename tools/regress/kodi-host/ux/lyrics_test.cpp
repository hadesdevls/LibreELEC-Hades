// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Built by lyrics.py with music/HadesLyrics.* of the source: the files here are a few words.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

int checks = 0, failures = 0;
void check(bool right, const char* said)
{
  ++checks;
  if (!right)
  {
    ++failures;
    std::cout << "FAIL: " << said << '\n';
  }
}

std::map<std::string, std::string> g_files; // the text of a file, and what the tag of a song has
int g_read = 0;
struct CURL { std::string path; explicit CURL(std::string what) : path(std::move(what)) {} };
namespace XFILE
{
struct CFile
{
  static bool Exists(const std::string& path) { return g_files.contains(path); }
  int LoadFile(const CURL& url, std::vector<uint8_t>& data)
  {
    data.assign(g_files[url.path].begin(), g_files[url.path].end());
    return static_cast<int>(data.size());
  }
};
}
namespace URIUtils
{
bool Of(const std::string& path, const char* what) { return path.starts_with(what); }
bool IsMusicDb(const std::string& path) { return Of(path, "musicdb://"); }
bool IsPlugin(const std::string& path) { return Of(path, "plugin://"); }
bool IsPVR(const std::string& path) { return Of(path, "pvr://"); }
bool IsCDDA(const std::string& path) { return Of(path, "cdda://"); }
bool IsInternetStream(const std::string& path) { return Of(path, "http://"); }
std::string ReplaceExtension(const std::string& path, const std::string& other) { return path.substr(0, path.rfind('.')) + other; }
}
struct CCharsetConverter
{
  static void utf16LEtoUTF8(const std::u16string& wide, std::string& text) { text.assign(wide.begin(), wide.end()); }
  static void unknownToUTF8(std::string& text)
  {
    if (const auto at = text.find('\xF1'); at != std::string::npos)
      text.replace(at, 1, "ñ");
  }
};
namespace MUSIC_INFO
{
struct CMusicInfoTag
{
  std::string url, lyrics;
  const std::string& GetURL() const { return url; }
  const std::string& GetLyrics() const { return lyrics; }
};
struct IMusicInfoTagLoader
{
  bool Load(const std::string& path, CMusicInfoTag& tag, void*)
  {
    ++g_read;
    tag.lyrics = g_files["tag of " + path];
    return true;
  }
};
}
struct CFileItem
{
  std::string path;
  std::optional<MUSIC_INFO::CMusicInfoTag> tag;
  bool channel{false};
  int from{0}, to{0};
  CFileItem() = default;
  CFileItem(std::string what, bool) : path(std::move(what)) {}
  bool HasMusicInfoTag() const { return tag.has_value(); }
  const MUSIC_INFO::CMusicInfoTag* GetMusicInfoTag() const { return &*tag; }
  bool HasPVRChannelInfoTag() const { return channel; }
  int GetStartOffset() const { return from; }
  int GetEndOffset() const { return to; }
  const std::string& GetDynPath() const { return path; }
};
namespace MUSIC_INFO { struct CMusicInfoTagLoaderFactory { static IMusicInfoTagLoader* CreateLoader(const CFileItem&) { return new IMusicInfoTagLoader; } }; }
struct CJob { enum Priority { PRIORITY_NORMAL }; };
std::vector<std::function<void()>> g_jobs;
struct Jobs { void Submit(std::function<void()> job, int) { g_jobs.push_back(std::move(job)); } };
struct CServiceBroker { static Jobs* GetJobManager() { static Jobs jobs; return &jobs; } };
#include "HadesLyrics.h"
#include "HadesLyrics.cpp"
using namespace KODI::MUSIC::LYRICS;

using Lines = std::vector<Line>;
bool same(const char* text, const Lines& lines, bool timed)
{
  const Lyrics got = Read(text);
  if (got.lines == lines && got.timed == timed)
    return true;
  for (const auto& line : got.lines)
    std::cout << "  " << line.at << " \"" << line.text << "\"\n";
  return false;
}

// What is asked of a song, before its file was read and after
std::pair<std::string, std::string> asked(const CFileItem& song)
{
  std::string before = Of(song);
  for (auto& job : std::exchange(g_jobs, {}))
    job();
  return {before, Of(song)};
}

CFileItem Song(const std::string& path, const std::string& own = "")
{
  CFileItem song(path, false);
  song.tag = {"", own};
  return song;
}

int main()
{
  check(same("one\ntwo", {{-1, "one"}, {-1, "two"}}, false), "lines");
  check(same("one\r\ntwo\rthree\n", {{-1, "one"}, {-1, "two"}, {-1, "three"}}, false), "of every system");
  check(same("\n\n one \n\n\n\ntwo\n\n", {{-1, "one"}, {-1, ""}, {-1, "two"}}, false), "one blank between verses, none at the ends");
  check(same("", {}, false) && same(" \n\t\n", {}, false), "nothing");
  check(same("[00:01.50]one\n[00:12.345]two\n[1:02]three\n[01:02:50]four\n[01:03.5] five ", {{1500, "one"}, {12345, "two"}, {62000, "three"}, {62500, "four"}, {63500, "five"}}, true), "every way of writing a time");
  check(same("[00:05]b\n[00:01]a\n[00:05]c", {{1000, "a"}, {5000, "b"}, {5000, "c"}}, true), "in the order in which they are sung");
  check(same("[00:10][00:30]chorus\n[00:20]verse", {{10000, "chorus"}, {20000, "verse"}, {30000, "chorus"}}, true), "a chorus that is written once");
  check(same("[ar:Somebody]\n[ti:Song]\n[00:01]a\n[00:02]b", {{1000, "a"}, {2000, "b"}}, true), "who and what are no lines");
  check(same("[offset:+500]\n[00:01]a\n[00:00.2]b", {{0, "b"}, {500, "a"}}, true), "a positive offset is sooner, and never before the start");
  check(same("[offset:-500]\n[00:01]a\n[00:02]b", {{1500, "a"}, {2500, "b"}}, true), "a negative one is later");
  check(same("[offset:-900000000]\n[00:01]a\n[00:02]b", {{61000, "a"}, {62000, "b"}}, true), "a wrong one is not taken whole");
  check(same("[00:01]<00:01.10>a <00:01.90>word <3 <b>\n[00:02]b", {{1000, "a word <3 <b>"}, {2000, "b"}}, true), "the time of each word is no text");
  check(same("[Chorus]\nla\n[Verse: the two]\n[Do:not] sing\n[xx:yes]\n[DJ:yes]\n[lu:no] sing", {{-1, "[Chorus]"}, {-1, "la"}, {-1, "[Verse: the two]"}, {-1, "[Do:not] sing"}, {-1, "[DJ:yes]"}, {-1, "[lu:no] sing"}}, false), "what is in brackets and is no time is text");
  check(same("[00:01]a\nno time\nneither", {{-1, "no time"}, {-1, "neither"}, {-1, "a"}}, false), "one time alone is no timed song");
  check(same("[00:61]a\n[00:0a]b\n[12345:01]c\n[1:2:3:4]d\n[7]e", {{-1, "[00:61]a"}, {-1, "[00:0a]b"}, {-1, "[12345:01]c"}, {-1, "[1:2:3:4]d"}, {-1, "[7]e"}}, false), "what is not a time");
  check(same("[00:01]a\n[00:02]\n[00:03]\n[00:04]b", {{1000, "a"}, {2000, ""}, {4000, "b"}}, true), "a pause keeps its time");
  check(Read(std::string(300 * 1024, 'x')).lines.empty(), "what is too long is no song");
  check(same("[00:01", {{-1, "[00:01"}}, false), "a bracket that does not close");

  const Lyrics song = Read("[00:01]a\n[00:02]b\n[00:03]c");
  check(LineAt(song, 0) == -1 && LineAt(song, 1000) == 0 && LineAt(song, 1999) == 0 && LineAt(song, 2000) == 1 && LineAt(song, 99000) == 2, "the line that is sung");
  check(LineAt(Read("a\nb"), 1000) == -1 && LineAt({}, 1) == -1, "without times none is");

  const auto wide = [](const std::string& text) { return static_cast<float>(text.size()); };
  using Lined = std::vector<Row>;
  check(Rows(Read("one two three\n\nfour"), 8, wide) == Lined{{0, "one two"}, {0, "three"}, {1, ""}, {2, "four"}}, "a long line takes several");
  check(Rows(Read("one two"), 7, wide) == Lined{{0, "one two"}}, "as many words as there is room for");
  check(Rows(Read("extraordinary day"), 5, wide) == Lined{{0, "extraordinary"}, {0, "day"}}, "a word that is longer is left whole");
  check(Rows(Read("a  b   c d"), 4, wide) == Lined{{0, "a b"}, {0, "c d"}}, "more than one space");
  check(Rows({}, 8, wide).empty(), "nothing");
  const Lined verses{{0, "one"}, {1, ""}, {2, ""}, {3, "two"}, {4, ""}};
  check(NextRow(verses, 0, 1) == 3 && NextRow(verses, 3, -1) == 0, "nothing is chosen between two verses");
  check(NextRow(verses, 3, 1) == 3 && NextRow(verses, 0, -1) == 0 && NextRow(verses, 1, -1) == 0 && NextRow({}, 0, 1) == 0, "nor after the last one or before the first");

  g_files = {{"tag of /m/1.flac", "from the tag"}, {"/m/2.lrc", "[00:01]x\n[00:02]y"}, {"tag of /m/2.flac", "of the tag"}, {"/m/3.lrc", "beside"},
             {"/m/4.lrc", "\xEF\xBB\xBFwith its mark"}, {"/m/5.lrc", std::string("\xFF\xFEw\0i\0", 6)}, {"/m/6.lrc", "se\xF1or"}, {"/m/7.lrc", std::string(300 * 1024, 'x')},
             {"tag of http://radio/a.mp3", "no"}, {"tag of /m/8.flac", "of all of them"}};
  check(asked(Song("/m/1.flac")) == std::pair<std::string, std::string>{"", "from the tag"}, "from the file, without anybody waiting");
  const int read = g_read;
  check(asked(Song("/m/1.flac")).first == "from the tag" && g_read == read, "and once");
  check(asked(Song("/m/2.flac")).second.starts_with("[00:01]x"), "those of the file beside it");
  check(asked(Song("/m/3.flac", "of its own")) == std::pair<std::string, std::string>{"of its own", "beside"}, "also over what the player knows");
  check(asked(Song("/m/3b.flac", "of its own")).second == "of its own", "that is what there is where there is no file");
  check(asked(Song("/m/1.flac")).second == "from the tag" && asked(Song("/m/3.flac", "[00:01]p\n[00:02]q")).second.starts_with("[00:01]p"), "but not over the ones that have times");
  check(asked(Song("/m/4.flac")).second == "with its mark" && asked(Song("/m/5.flac")).second == "wi" && asked(Song("/m/6.flac")).second == "señor", "in every way of writing letters");
  check(asked(Song("/m/7.flac")).second.empty(), "what is too long is not lyrics");
  CFileItem known = Song("musicdb://songs/5.flac");
  known.tag->url = "/m/1.flac";
  check(asked(known).second == "from the tag", "one of the library is its file");
  check(asked(Song("http://radio/a.mp3", "its own")) == std::pair<std::string, std::string>{"its own", "its own"} && asked(Song("http://radio/a.mp3")).second.empty(), "of a stream nothing is read again");
  CFileItem part = Song("/m/8.flac");
  part.from = 5;
  check(asked(part).second.empty(), "nor of one song of a disc that is one file");
  part.from = 0;
  part.channel = true;
  check(asked(part).second.empty() && asked(CFileItem("/m/1.flac", false)).second.empty(), "nor of a radio, nor of what is no song");
  Of(Song("/m/2.flac"));
  Of(Song("/m/1.flac"));
  for (const size_t job : {1, 0})
    g_jobs[job]();
  g_jobs.clear();
  check(Of(Song("/m/1.flac")) == "from the tag" && g_jobs.empty(), "the one before, that comes late, is not of this song");
  std::cout << "Lyrics failures: " << failures << '/' << checks << '\n';
  return failures != 0;
}
