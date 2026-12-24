/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
// logaddress_test.cpp <Kodi tree> <packages of LibreELEC>: what Kodi's log writes of an address (utils/LogAddress.h), wherever a line has it, and
// CHttpSourceMemory::ShortForLog(). The server, the names of the files and of the arguments are written; a key isn't,
// nor the value of an argument with the name of a secret, a user or a password. First the lines of the forms that
// addresses have (temporary links, signed ones, add-ons, disc images, playlists), all with invented data; then keys
// made at random in every place of an address where one can be, the short ones too (3.0: five to twelve letters and
// digits, in the path of a server that is not on the network of the house); then names, that stay: how many of the
// folders of the two trees are taken for a short key is counted as well. One line per check,
// "ok: <check>" or "FAIL: <check>: <why>", then "ALL PASSED: <n> of <n>" or "FAILED (<n>)".
#include "filesystem/HttpSourceMemory.h"
#include "utils/LogPrivacy.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <random>
#include <set>
#include <string>
#include <utility>

namespace LP = KODI::UTILS::LOG_PRIVACY;

namespace
{
int checks = 0;
int failed = 0;

void Check(const std::string& name, bool ok, const std::string& why)
{
  ++checks;
  failed += !ok;
  std::printf("%s: %s%s%s\n", ok ? "ok" : "FAIL", name.c_str(), ok ? "" : ": ", ok ? "" : why.c_str());
}

std::string Replace(std::string text, const std::string& what, const std::string& with)
{
  for (std::size_t at = 0; (at = text.find(what, at)) != std::string::npos; at += with.size())
    text.replace(at, what.size(), with);
  return text;
}
} // namespace

int main(int argc, char* argv[])
{
  if (argc != 3)
    return 2;
  // ---- a line, and the one that is written
  const std::pair<const char*, std::pair<const char*, const char*>> lines[] = {
      {"a link of a file host",
       {"Opening <https://a12.host.example/d/QX7RT2KLM9ZPA/The.Film.1999.2160p.UHD.BluRay.x265-GROUP.mkv> now",
        "Opening <https://a12.host.example/d/***/The.Film.1999.2160p.UHD.BluRay.x265-GROUP.mkv> now"}},
      {"a link that is only its key", {"https://host.example/d/QX7RT2KLM9ZPA", "https://host.example/d/***"}},
      {"a key with an extension",
       {"https://host.example/9f86d081884c7d659a2feaa0c55ad015.mkv", "https://host.example/***.mkv"}},
      {"the settings of an account in the path",
       {"https://list.example/x/3f2b8c1e-5d4a-4c3b-9a2f-1e2d3c4b5a69/eyJpIjoiYWJjMTIzIn0.QmFzZTY0/stream/movie/"
        "tt0123456.json",
        "https://list.example/x/***/***/stream/movie/tt0123456.json"}},
      {"an address signed for a while",
       {"https://bucket.s3.example/v/film.mp4?X-Amz-Algorithm=AWS4-HMAC-SHA256&X-Amz-Credential=AKIAEXAMPLE%2F20240115"
        "%2Fus-east-1&X-Amz-Expires=3600&X-Amz-Security-Token=FwoGZXIvYXdz&X-Amz-Signature=5d41402abc4b2a76b9719d91",
        "https://bucket.s3.example/v/film.mp4?X-Amz-Algorithm=AWS4-HMAC-SHA256&X-Amz-Credential=***"
        "&X-Amz-Expires=3600&X-Amz-Security-Token=***&X-Amz-Signature=***"}},
      {"arguments with the name of a secret, whatever they hold",
       {"https://api.example/3/search?api_key=short&query=the%20film&year=1999&token=word&accessKey=a&pass=b#sid=c",
        "https://api.example/3/search?api_key=***&query=the%20film&year=1999&token=***&accessKey=***&pass=***"}},
      {"a user and a password, also those of a server of files",
       {"ftp://john:hunter2@nas.lan/a.mkv smb://john:p@ss@nas/Films/a1b2c3d4e5f6a7b8c9.mkv dav://john@h.example/a",
        "ftp://USERNAME:PASSWORD@nas.lan/a.mkv smb://USERNAME:PASSWORD@nas/Films/a1b2c3d4e5f6a7b8c9.mkv "
        "dav://USERNAME@h.example/a"}},
      {"one that Kodi has taken them out of", {"smb://USERNAME:PASSWORD@nas/a", "smb://USERNAME:PASSWORD@nas/a"}},
      {"the options of Kodi and the headers sent",
       {"https://h.example/a.mkv|User-Agent=Mozilla%2F5.0&Authorization=Bearer%20abc&seekable=0&X-Foo=1",
        "https://h.example/a.mkv|User-Agent=Mozilla%2F5.0&Authorization=***&seekable=0&X-Foo=***"}},
      {"an address as the server of another one",
       {"udf://http%3a%2f%2fh.example%2fdl%2fQX7RT2KLM9ZPA%2fA%2520Film.iso/BDMV/index.bdmv",
        "udf://http%3a%2f%2fh.example%2fdl%2f***%2fA%2520Film.iso/BDMV/index.bdmv"}},
      {"and that one inside a third",
       {"bluray://udf%3a%2f%2fhttps%253a%252f%252fh.example%252fdl%252fQX7RT2KLM9ZPA%252fFilm.iso%252f/BDMV/00800.mpls",
        "bluray://udf%3a%2f%2fhttps%253a%252f%252fh.example%252fdl%252f***%252fFilm.iso%252f/BDMV/00800.mpls"}},
      {"an address as an argument of an add-on",
       {"plugin://plugin.video.any/?mode=play&url=https%3A%2F%2Fh.example%2Fd%2FQX7RT2KLM9ZPA%2FFilm.mkv&title=A Film"
        "&token=s3cr3t next",
        "plugin://plugin.video.any/?mode=play&url=https%3a%2f%2fh.example%2fd%2f***%2fFilm.mkv&title=A Film"
        "&token=*** next"}},
      {"an address with a space in it",
       {"https://h.example/dl/QX7RT2KLM9ZPA/A Film (2024).mkv?token=abc|Cookie=a%3db",
        "https://h.example/dl/***/A Film (2024).mkv?token=***|Cookie=***"}},
      {"an address in a text of JSON",
       {R"({"file":"https:\/\/h.example\/dl\/QX7RT2KLM9ZPA\/Film.mkv","x":1,"y":"https://h.example/QX7RT2KLM9ZPA"})",
        R"({"file":"https:\/\/h.example\/dl\/***\/Film.mkv","x":1,"y":"https://h.example/***"})"}},
      {"an address between quotes",
       {"{'url': 'https://h.example/dl/QX7RT2KLM9ZPA', 'b': 'c'}", "{'url': 'https://h.example/dl/***', 'b': 'c'}"}},
      {"both parts of a film in two",
       {"stack://https://h.example/QX7RT2KLM9ZPA/cd1.avi , https://h.example/ZX7RT2KLM9ZPA/cd2.avi",
        "stack://https://h.example/***/cd1.avi , https://h.example/***/cd2.avi"}},
      {"an address behind another one",
       {"https://proxy.example/https://joe:pw1@h.example/dl/QX7RT2KLM9ZPA",
        "https://proxy.example/https://USERNAME:PASSWORD@h.example/dl/***"}},
      {"an address behind one of another kind",
       {"cache://a/https://h.example/dl/QX7RT2KLM9ZPA", "cache://a/https://h.example/dl/***"}},
      {"the picture of a video, as Kodi names it",
       {"image://video@%2fstorage%2fvideos%2fa.mkv/ "
        "image://https%3a%2f%2fi.example%2fw500%2f8Gxv8gSFCU0XGDykEGv7z.jpg/",
        "image://video@%2fstorage%2fvideos%2fa.mkv/ image://https%3a%2f%2fi.example%2fw500%2f***.jpg/"}},
  };
  for (const auto& [name, line] : lines)
    Check(name, LP::TextForLog(line.first) == line.second, LP::TextForLog(line.first));

  Check("the request of a link, as libcurl and FFmpeg log it",
        LP::HttpLineForLog("GET /d/QX7RT2KLM9ZPA/Film.mkv?t=abc HTTP/1.1") == "GET /d/***/Film.mkv?... HTTP/1.1",
        LP::HttpLineForLog("GET /d/QX7RT2KLM9ZPA/Film.mkv?t=abc HTTP/1.1"));

  // ---- the short form
  const std::pair<const char*, const char*> shorts[] = {
      {"https://h.example/dl/QX7RT2KLM9ZPA/A%20Film.mkv?token=a", "https://h.example/.../A%20Film.mkv"},
      {"https://joe:pw@h.example/d/QX7RT2KLM9ZPA", "https://h.example/.../***"},
      {"https://h.example/QX7RT2KLM9ZPA", "https://h.example/***"},
      {"https://h.example/v/9f86d081884c7d659a2feaa0c55ad015.iso|Cookie=a", "https://h.example/.../***.iso"},
      {"udf://https%3a%2f%2fh.example%2fdl%2fQX7RT2KLM9ZPA%2fFilm.iso/BDMV/index.bdmv",
       "udf://https%3a%2f%2fh.example%2fdl%2f***%2fFilm.iso/.../index.bdmv"},
      {"http://h.example/films/Film.iso", "http://h.example/.../Film.iso"},
      {"https://h.example", "https://h.example"}};
  for (const auto& [address, expected] : shorts)
  {
    const std::string got = XFILE::CHttpSourceMemory::ShortForLog(address);
    Check(std::string("short: ") + expected, got == expected, got);
  }

  // ---- a key at random, in each place where an address has one
  const std::string digits = "0123456789", small = "abcdefghijklmnopqrstuvwxyz";
  const std::string capitals = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  std::mt19937 random(2026);
  const auto make = [&random](const std::string& letters, int size)
  {
    std::string key;
    for (int i = 0; i < size; ++i)
      key += letters[random() % letters.size()];
    return key;
  };
  for (const char* place : {"https://h.example/d/{}", "https://h.example/d/{}/Film.mkv", "https://h.example/d/{}.mkv",
                            "https://h.example/a?id={}&b=c", "https://h.example/a?key={}", "https://h.example/a?{}",
                            "udf://https%3a%2f%2fh.example%2f{}%2fFilm.iso/a",
                            "bluray://udf%3a%2f%2fhttps%253a%252f%252fh.example%252f{}%252fFilm.iso%252f/a",
                            "plugin://plugin.video.any/play/{}?a=b",
                            "plugin://plugin.video.any/?a=b&url=https%3a%2f%2fh.example%2f{}",
                            "stack://https://h.example/a/1.avi , https://h.example/{}/2.avi", "'https://h.example/{}'",
                            R"({"a":"https:\/\/h.example\/{}"})", "https://{}:{}@h.example/", "ftp://a:{}@h.example/",
                            "https://h.example/a|X-Any={}", "https://h.example/A Film.mkv?token={}",
                            "url=https%3A%2F%2Fh.example%2F{}&b=c", "https://h.example/#access_token={}"})
  {
    int seen = 0;
    std::string one;
    for (int i = 0; i < 400; ++i)
    {
      const std::string key = i % 4 == 0   ? make(capitals + digits, 13)
                              : i % 4 == 1 ? make("0123456789abcdef", 32)
                              : i % 4 == 2 ? make(capitals + small + digits + "-_", 43)
                                           : make(small + digits, 26);
      const std::string line = LP::TextForLog(Replace(place, "{}", key));
      for (std::size_t at = 0; at + 9 <= key.size(); ++at)
      {
        if (line.find(key.substr(at, 9)) == std::string::npos)
          continue;
        ++seen;
        one = line;
        break;
      }
    }
    // letters at random are a word once in some hundred times
    Check(std::string("no key in ") + place, seen <= 4, std::to_string(seen) + " of 400: " + one);
  }

  // ---- a short key, in the places of a link where one is, and among the names of folders: how many of a thousand are
  // written, for what the short links and the hosts of files use
  const auto written_whole = [&](const std::string& letters, int size, const std::string& place)
  {
    int whole = 0;
    for (int i = 0; i < 10000; ++i)
    {
      const std::string key = make(letters, size);
      const bool digitsOnly = key.find_first_not_of(digits) == std::string::npos;
      whole += !digitsOnly && LP::TextForLog(Replace(place, "{}", key)).find("/" + key) != std::string::npos;
    }
    return whole / 10;
  };
  struct Short
  {
    const char* what;
    const std::string letters;
    int size, whereKeysAre, amongNames;
  };
  for (const auto& [what, letters, size, whereKeysAre, amongNames] :
       {Short{"six letters and digits of a link", capitals + small + digits, 6, 30, 60},
        Short{"seven letters and digits of a short link", capitals + small + digits, 7, 15, 25},
        Short{"eight small letters and digits", small + digits, 8, 8, 20},
        Short{"twelve small letters and digits", small + digits, 12, 2, 3},
        Short{"ten letters", capitals + small, 10, 12, 18}, Short{"eight small letters", small, 8, 60, 110}})
  {
    for (const auto& [place, limit] : {std::pair{"https://h.example/{}", whereKeysAre},
                                       std::pair{"https://h.example/d/{}/Film.mkv", whereKeysAre},
                                       std::pair{"see 'https://h.example:8443/a/b/{}?c=d'", amongNames}})
    {
      const int whole = written_whole(letters, size, place);
      Check(std::string(what) + " in " + place, whole <= limit,
            std::to_string(whole) + " of 1000 written, more than " + std::to_string(limit));
    }
  }
  Check("a short key in the short form of an address",
        XFILE::CHttpSourceMemory::ShortForLog("https://h.example/aB3dX9k") == "https://h.example/***" &&
            XFILE::CHttpSourceMemory::ShortForLog("https://h.example/d/k7qzt2pw") == "https://h.example/.../***",
        XFILE::CHttpSourceMemory::ShortForLog("https://h.example/d/k7qzt2pw"));

  // the network of the house: names of folders, as before
  for (const char* server : {"192.168.1.5", "10.0.0.2:8080", "172.16.0.1", "172.31.9.9", "127.0.0.1:9090", "nas",
                             "nas:5000", "media.lan", "tv.local", "[fe80::1]:8080", "[fd12::5]", "localhost"})
  {
    const std::string line = std::string("http://") + server + "/d/bzip2";
    Check(std::string("the folders of ") + server, LP::TextForLog(line) == line, LP::TextForLog(line));
  }
  for (const char* server : {"172.15.0.1", "172.32.0.1", "193.168.1.5", "11.0.0.2", "a.example.lan.example",
                             "[2001:db8::1]:8080"})
  {
    const std::string line = LP::TextForLog(std::string("http://") + server + "/d/bzip2");
    Check(std::string("a link of ") + server, line == std::string("http://") + server + "/d/***", line);
  }
  Check("the pages of an add-on",
        LP::TextForLog("plugin://plugin.video.any/bzip2") == "plugin://plugin.video.any/bzip2",
        LP::TextForLog("plugin://plugin.video.any/bzip2"));

  // ---- what isn't a key stays: what the addresses of services are made of, by itself and among others
  std::string changed;
  for (const char* name :
       {"search", "movie", "tvshows", "playlists", "manifest", "stream", "status", "health", "webdav", "jsonrpc",
        "login", "device", "catalog", "library", "artwork", "thumbnails", "backdrops", "subtitles", "configure",
        "settings", "resolve", "playback", "unrestrict", "instantAvailability", "transcode", "videoplayback", "master",
        "sessions", "progressive", "downloads", "torrents", "magnets", "usenet", "trending", "popular", "collection",
        "watchlist", "ratings", "seasons", "episodes", "albums", "gallery", "channels", "guide", "timeshift", "catchup",
        "recordings", "dashboard", "xmltv", "releases", "repository", "addons", "matrix", "nexus", "omega", "piers",
        "libreelec", "github", "hadesdevls", "LibreELEC-Hades", "Generic", "getPlaybackInfo", "netflix",
        "fanart", "opensubtitles", "youtube", "images", "posters", "English", "Peliculas", "Deutsch", "Serien",
        "remux", "BluRay", "webdl", "dolbyvision", "atmos", "truehd", "S01E02", "hdr10plus", "1920x1080", "1080p60",
        "2160p", "en-US", "tt0111161", "tt15398776", "tmdb-603"})
  {
    for (const char* place : {"https://h.example/{}", "https://h.example/api/{}/list"})
    {
      const std::string line = Replace(place, "{}", name);
      if (LP::TextForLog(line) != line)
        changed += line + " -> " + LP::TextForLog(line) + "\n";
    }
  }
  for (const char* name : {"season01", "Season12", "part2", "disc1", "x265", "h264", "w500", "w1280", "x86_64", "api2",
                           "seg00012", "chunk12", "60fps", "fmp4", "20241105"})
  {
    const std::string line = std::string("https://h.example/api/") + name + "/list";
    if (LP::TextForLog(line) != line)
      changed += line + " -> " + LP::TextForLog(line) + "\n";
  }
  Check("the words of the addresses of services", changed.empty(), changed);
  // ... and the folders of two trees of sources, which nobody chose to be easy to read
  for (const auto& [folder, limit] :
       {std::pair{std::filesystem::path(argv[1]) / "xbmc", 60}, std::pair{std::filesystem::path(argv[2]), 110}})
  {
    std::set<std::string> names;
    for (auto it = std::filesystem::recursive_directory_iterator(folder);
         it != std::filesystem::recursive_directory_iterator(); ++it)
      if (it->is_directory())
        names.insert(it->path().filename().string());
    int hidden = 0;
    std::string some;
    for (const std::string& name : names)
    {
      const std::string line = "https://h.example/a/" + name + "/b";
      if (LP::TextForLog(line) == line)
        continue;
      ++hidden;
      if (some.size() < 300)
        some += " " + name;
    }
    Check("of a thousand folders of " + folder.filename().string() + ", " + std::to_string(limit) +
              " at most are taken for a key",
          names.size() > 200 && hidden * 1000 <= limit * static_cast<int>(names.size()),
          std::to_string(hidden) + " of " + std::to_string(names.size()) + ":" + some);
    std::printf("(%d of %zu folders of %s left out:%s)\n", hidden, names.size(), folder.filename().c_str(), some.c_str());
  }

  changed.clear();
  for (const char* line :
       {"special://home/addons/temp/3f2b8c1e-5d4a-4c3b-9a2f-1e2d3c4b5a69.new/addon.xml",
        "https://mirrors.example/addons/piers/plugin.video.any/plugin.video.any-7.0.9.2+matrix.1.zip",
        "https://addons.example/13.0/Generic/x86_64/addons.xml.gz?sha256", "https://hls.example/live/master.m3u8",
        "https://hls.example/live/1080p60/seg-00012.ts", "https://h.example/x/1700000000/chunk_12.m4s",
        "https://h.example/S01E01E02.mkv https://h.example/1x02.mkv https://h.example/00800.m2ts",
        "https://h.example/[Group]%20Show%20-%2001%20(1080p)%20[A1B2C3D4].mkv",
        "https://h.example/%D0%A1%D1%82%D0%B0%D0%BB%D0%BA%D0%B5%D1%80.mkv https://h.example/Сталкер.1979.mkv",
        "https://h.example/Show.S01E02.1080p.WEB-DL.DDP5.1.Atmos.DV.HDR10Plus.H.265-Group.mkv",
        "nfs://192.168.1.2/export/Films/Film.mkv upnp://3f2b8c1e-5d4a-4c3b-9a2f-1e2d3c4b5a69/0/12/",
        "videodb://movies/titles/12?xsp={\"rules\":1} pvr://channels/tv/All http://[fe80::1]:8080/jsonrpc",
        "Did 12 things; a=b & c=d (key=5) ratio=2:1 :// ://a %3a%2f%2f http:// x://", "a line\nand another", ""})
  {
    if (LP::TextForLog(line) != line)
      changed += std::string(line) + " -> " + LP::TextForLog(line) + "\n";
  }
  Check("the names of files, repositories and channels, and a line without addresses", changed.empty(), changed);

  // ---- anything at all, and an address inside itself many times
  std::string deep = "https://h.example/QX7RT2KLM9ZPA/Film.mkv";
  for (int i = 0; i < 12; ++i)
    deep = "a://" + Replace(Replace(Replace(deep, "%", "%25"), ":", "%3a"), "/", "%2f");
  Check("an address too deep in others is not written", LP::TextForLog(deep).find("Film") == std::string::npos,
        LP::TextForLog(deep));
  std::string behind;
  for (int i = 0; i < 200000; ++i)
    behind += "a://b/";
  Check("so many that they would take all the stack", LP::TextForLog(behind).size() < 200, "");
  std::size_t written = 0;
  for (int i = 0; i < 20000; ++i)
  {
    static const char* const pieces[] = {"://", "%3a%2f%2f", ":\\/\\/", "http", "stack", "image", "@",    "/",
                                         "?",   "&",         "=",       "|",    "%",     "'",     "\"",   " ",
                                         "\\",  "#",         "a",       "%2",   ".mkv",  "\xc3"};
    std::string line;
    for (unsigned int j = random() % 16; j > 0; --j)
      line += pieces[random() % std::size(pieces)];
    written += LP::TextForLog(line).size() + XFILE::CHttpSourceMemory::ShortForLog(line).size() +
               LP::HttpLineForLog(line).size();
  }
  Check("a line of pieces of addresses in any order", written > 0, "");

  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  return failed ? 1 : 0;
}
