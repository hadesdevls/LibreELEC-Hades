// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What a phone is told of a video that nobody has watched, beside what the lists of the TV show of it: unwatched.py cuts
// both out of Kodi's source. No path or name of these is of anything that exists.
#include "LibraryPage.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

const std::string MediaTypeMovie = "movie", MediaTypeEpisode = "episode", MediaTypeTvShow = "tvshow",
                  MediaTypeVideoCollection = "set";

struct CVideoInfoTag
{
  std::string m_type, m_strPlot, m_strPlotOutline;
  int m_iDbId{-1}, plays{0};
  int GetPlayCount() const { return plays; }
};

struct CFileItem
{
  CVideoInfoTag tag;
  std::map<std::string, std::string> art;
  bool HasVideoInfoTag() const { return !tag.m_type.empty(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return &tag; }
  std::string GetPath() const { return "/of/the/file"; }
  std::string GetArt(const std::string& kind) const
  {
    const auto it = art.find(kind);
    return it == art.end() ? "" : it->second;
  }
  bool HasArt(const std::string& kind) const { return !GetArt(kind).empty(); }
  std::string GetThumbHideIfUnwatched(const CFileItem* item) const;
};

// ---- Kodi, around them
struct CSetting
{
  virtual ~CSetting() = default;
};
struct CSettingList : CSetting
{
  std::vector<int> values;
};
std::shared_ptr<CSettingList> g_setting;
struct CSettingUtils
{
  static bool FindIntInList(const std::shared_ptr<const CSettingList>& list, int value)
  {
    return std::ranges::find(list->values, value) != list->values.end();
  }
};
struct CSettings
{
  static constexpr const char* SETTING_VIDEOLIBRARY_SHOWUNWATCHEDPLOTS = "videolibrary.showunwatchedplots";
  static constexpr int VIDEOLIBRARY_PLOTS_SHOW_UNWATCHED_MOVIES = 0;
  static constexpr int VIDEOLIBRARY_PLOTS_SHOW_UNWATCHED_TVSHOWEPISODES = 1;
  static constexpr int VIDEOLIBRARY_THUMB_SHOW_UNWATCHED_EPISODE = 2;
  std::shared_ptr<CSetting> GetSetting(const std::string& id) const
  {
    return id == SETTING_VIDEOLIBRARY_SHOWUNWATCHEDPLOTS ? g_setting : nullptr;
  }
};
struct Strings
{
  std::string Get(int id) const { return "text " + std::to_string(id); }
};
struct Services
{
  CSettings settings;
  Strings strings;
  const CSettings* GetSettings() const { return &settings; }
  const Strings& GetLocalizeStrings() const { return strings; }
} g_services;
struct CServiceBroker
{
  static Services* GetSettingsComponent() { return &g_services; }
  static Services& GetResourcesComponent() { return g_services; }
};
namespace StringUtils
{
bool StartsWith(const std::string& text, const char* begin) { return text.rfind(begin, 0) == 0; }
std::string Format(const char*, const std::string& type, int id) { return type + "/" + std::to_string(id); }
} // namespace StringUtils
std::string Text(int id) { return Strings().Get(id); }
std::string Story(const std::string& text) { return text; }

#include "rule.inc"
using HADESWEB::LibraryPage;
#include "phone.inc"
#include "tv.inc"

int main()
{
  int checks = 0, failures = 0;
  const auto check = [&](const std::string& what, const std::string& got, const std::string& expected)
  {
    ++checks;
    if (got != expected && ++failures)
      std::printf("%s: \"%s\", not \"%s\"\n", what.c_str(), got.c_str(), expected.c_str());
  };
  const auto yes = [](bool is) { return std::string(is ? "yes" : "no"); };
  const CFileItem all{{"", "It ends well.", "", 7},
                      {{"thumb", "still"}, {"icon", "still"}, {"tvshow.landscape", "series wide"}, {"tvshow.fanart", "series behind"},
                       {"fanart", "series behind"}, {"tvshow.poster", "series"}, {"season.poster", "season"}}};

  // Every choice of that setting, with everything that it is about, watched or not: as the TV
  for (int chosen = -1; chosen < 8; ++chosen)
  {
    g_setting = chosen < 0 ? nullptr : std::make_shared<CSettingList>();
    for (int i = 0; chosen >= 0 && i < 3; ++i)
      if (chosen & 1 << i)
        g_setting->values.push_back(i);
    for (const std::string type : {"movie", "episode", "tvshow", "season", "set", "musicvideo", "video"})
      for (const int plays : {0, 1, 3})
      {
        CFileItem item = all;
        item.tag.m_type = type;
        item.tag.plays = plays;
        const std::string name = type + ", played " + std::to_string(plays) + ", choice " + std::to_string(chosen) + ": ";
        check(name + "its story", Plot(item.tag), TvPlot(&item.tag));
        check(name + "its own picture", yes(Art(item, type == "episode") != "still" && item.GetArt("thumb") == "still"),
              yes(type != "episode" || item.GetThumbHideIfUnwatched(&item) != "still"));
        check(name + "found by its story", yes(!keptBack(LibraryPage::PLOT, item)), yes(TvPlot(&item.tag) == "It ends well."));
        check(name + "found by its name", yes(!keptBack(LibraryPage::MOVIE, item)), "yes");
      }
  }

  // What is shown in its place, standing and lying down
  CFileItem episode = all;
  episode.tag.m_type = "episode";
  g_setting = std::make_shared<CSettingList>();
  check("standing", Art(episode, false), "series");
  check("lying down", Art(episode, true), "series wide");
  episode.art.erase("tvshow.landscape");
  check("with no other that lies down", Art(episode, true), "series behind");
  episode.art = {{"thumb", "still"}, {"fanart", "behind"}, {"landscape", "still"}};
  check("one of an add-on", Art(episode, true) + ", " + Art(episode, false), "behind, behind");
  episode.art = {{"thumb", "still"}, {"fanart", "still"}, {"poster", "still"}};
  check("the same one by another name", Art(episode, true) + Art(episode, false), "");
  episode.art = {{"icon", "still"}, {"fanart", "still"}, {"tvshow.poster", "series"}};
  check("or only as an icon", Art(episode, true) + ", " + Art(episode, false), "series, series");
  episode.art = {{"thumb", "still"}, {"tvshow.poster", "DefaultTVShows.png"}};
  check("nothing else, nothing", Art(episode, true) + Art(episode, false), "");
  episode.tag.plays = 1;
  check("once it has been watched", Art(episode, true) + ", " + Art(episode, false), "still, still");

  // A list of the library has no pictures: the name of what a phone keeps says which one it is
  episode.art.clear();
  check("the name, watched", PictureName(episode), "episode/7");
  episode.tag.plays = 0;
  check("and before", PictureName(episode), "episode/7/later");
  episode.tag.m_iDbId = -1;
  check("one that is not in the library has none", PictureName(episode), "");

  // A film has its poster in any case, and a story that is not there is not kept back
  CFileItem film{{"movie", "", "It ends badly.", 3}, {{"poster", "film"}, {"thumb", "film"}}};
  check("the poster of a film", Art(film, false) + ", " + Art(film, true), "film, film");
  check("only a short story", Plot(film.tag), "text 20370");
  film.tag.m_strPlotOutline.clear();
  check("no story at all", Plot(film.tag), "");

  std::printf("Unwatched failures: %d/%d\n", failures, checks);
  return failures != 0;
}
