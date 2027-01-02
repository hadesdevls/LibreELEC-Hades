// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Continue watching, with the real notes (windows/HomeContinue.cpp): what the player, the add-ons and the user do one after
// another, and what the row says then. Which one goes first, and what comes after an episode, is in home_first.cpp.
#define HADES_CONTINUE
#include "home_services.h"

#include <format>
#include <future>

// What it takes of Kodi besides
namespace StringUtils
{
template<class... Args> std::string Format(const std::string& text, const Args&... args)
{
  if (text.find('{') != std::string::npos)
    return std::vformat(text, std::make_format_args(args...));
  std::string said = text;
  ((said += ", " + std::format("{}", args)), ...);
  return said;
}
bool EndsWithNoCase(const std::string& text, const std::string& end)
{
  return text.size() >= end.size() && EqualsNoCase(text.substr(text.size() - end.size()), end);
}
} // namespace StringUtils
struct CDateTime
{
  inline static std::string now{"2026-12-30 10:00:00"};
  static CDateTime GetCurrentDateTime() { return {}; }
  std::string GetAsDBDateTime() const { return now; }
};
struct Base64
{
  // Hexadecimal is enough here: what matters is that it is undone
  static std::string Decode(const std::string& text)
  {
    std::string plain;
    if (text.find_first_not_of("0123456789abcdef") != std::string::npos)
      return plain;
    for (size_t i = 0; i + 1 < text.size(); i += 2)
      plain += static_cast<char>(std::stoi(text.substr(i, 2), nullptr, 16));
    return plain;
  }
};
struct Announcements
{
  int told{};
  ANNOUNCEMENT::IAnnouncer* listens{};
  void Announce(ANNOUNCEMENT::AnnouncementFlag flag, const std::string& message)
  {
    told += flag == ANNOUNCEMENT::VideoLibrary && message == "OnRefresh";
  }
  void AddAnnouncer(ANNOUNCEMENT::IAnnouncer* who, int flags) { listens = flags == ANNOUNCEMENT::Other ? who : nullptr; }
  void RemoveAnnouncer(ANNOUNCEMENT::IAnnouncer* who) { listens = listens == who ? nullptr : listens; }
} announcements;
struct CGUIMediaWindow
{
  CFileItemList open;
  virtual ~CGUIMediaWindow() = default;
  const CFileItemList& CurrentDirectory() const { return open; }
};
CGUIMediaWindow* media{}; //!< the window that is open, where it is one of folders
struct TheseWindows
{
  int GetActiveWindow() const { return WINDOW_VIDEO_NAV; }
  CGUIMediaWindow* GetWindow(int) const { return media; }
};
struct TheseServices : ::CServiceBroker
{
  struct Interface
  {
    TheseWindows windows;
    auto GetSkinInfo() const { return state.gui.skin; }
    auto& GetWindowManager() { return windows; }
  };
  static auto* GetGUI() { static Interface gui; return &gui; }
  static auto* GetAnnouncementManager() { return &announcements; }
};
using CCriticalSection = std::recursive_mutex;
namespace ADDON { using AddonPtr = std::shared_ptr<Addon>; }
#define CServiceBroker TheseServices
#include "HomeContinue.cpp"
#undef CServiceBroker

namespace
{
const std::string beta = "plugin://plugin.video.mix/";
Checks check;

CFileItem Film(const std::string& url, const std::string& title, int year = 2020)
{
  auto item = Movie(url, title);
  item.GetVideoInfoTag()->SetTitle(title);
  item.GetVideoInfoTag()->SetYear(year);
  return item;
}
CFileItem Episode(const std::string& url, const std::string& series, int season, int number)
{
  auto item = Item(url, "Chapter " + std::to_string(number), false);
  auto& tag = *item.GetVideoInfoTag();
  tag.m_type = "episode";
  tag.SetTitle(item.label);
  tag.SetShowTitle(series);
  tag.m_iSeason = season;
  tag.m_iEpisode = number;
  return item;
}
void At(int minute) { CDateTime::now = std::format("2026-12-30 10:{:02}:00", minute); }
// Kodi keeps how far it was seen by itself, and then says that it stopped.
void Stop(const CFileItem& item, double at, double of = 6000)
{
  CVideoDatabase::seen.erase(item.path);
  CVideoDatabase::marks[item.path] = {at, of};
  LeftOff(item, {at, of}, false);
}
void End(const CFileItem& item, double of = 6000)
{
  CVideoDatabase::marks.erase(item.path);
  ++CVideoDatabase::seen[item.path];
  LeftOff(item, {of, of}, true);
}
//! The row. A place that is not there is a card that says nothing, so that a check fails and the rest goes on.
struct Cards : std::vector<CFileItem>
{
  CFileItem& operator[](size_t place)
  {
    static CFileItem none{"nothing", ""};
    none.GetVideoInfoTag();
    return place < size() ? at(place) : none;
  }
};
Cards List()
{
  CFileItemList items;
  if (!ListContinue(items, 0))
    STOP();
  Cards all;
  for (const auto& item : items)
    all.push_back(*item);
  return all;
}
std::shared_ptr<CFileItem> Left(const std::string& path, const std::string& when)
{
  auto item = std::make_shared<CFileItem>(Film(path, path.substr(path.rfind('/') + 1)));
  item->SetProperty("Continue.Why", "resume");
  item->SetProperty("Continue.When", when);
  item->SetProperty("Continue.Touched", when);
  return item;
}
std::string Row()
{
  std::string row;
  for (const auto& item : List())
    row += (row.empty() ? "" : " | ") + item.path.substr(item.path.rfind('/') + 1) + " " + item.Get("Continue.Why");
  return row;
}
CVariant Next(const std::string& url, const std::string& series, int season, int number, bool packed = false)
{
  CVariant episode(CVariant::VariantTypeObject), told(CVariant::VariantTypeObject);
  episode["title"] = "Told";
  episode["showtitle"] = series;
  episode["season"] = season;
  episode["episode"] = number;
  episode["art"] = CVariant(CVariant::VariantTypeObject);
  episode["art"]["thumb"] = "thumb.jpg";
  told["next_episode"] = episode;
  told["play_url"] = url;
  const std::string text = "{" + Written::Add(told);
  std::string hex;
  if (packed)
    for (const unsigned char c : text)
      hex += std::format("{:02x}", c);
  CVariant data(CVariant::VariantTypeArray);
  data.push_back(packed ? hex : text);
  return data;
}

void Films()
{
  const Home home;
  const auto one = Film(alpha + "one", "One"), two = Film(alpha + "two", "Two");
  At(1);
  Launched(one, alpha + "list");
  Stop(one, 600);
  At(2);
  Stop(two, 5970);
  check("films: the last one first, both half way", Row() == "two resume | one resume");
  auto list = List();
  check("films: what is left of each", list.size() == 2 && list[0].Get("Continue.Text") == "67601, 1" &&
                                           list[1].Get("Continue.Text") == "67602, 1, 30" &&
                                           list[1].Get("Continue.Left") == "67602, 1, 30");
  check("films: its folder goes with it", list[1].Get("Continue.Folder") == alpha + "list" && !list[1].Get("Continue.Folder").empty());
  check("films: they are of the list", IsContinue(list[0]) && !IsContinue(one));
  announcements.told = 0;
  At(3);
  End(two);
  check("films: one that was seen goes, and the lists are told", Row() == "one resume" && announcements.told == 1);
  CVideoDatabase::marks[one.path] = {3000, 6000};
  check("films: how far it is, as Kodi knows it", List()[0].tag->resume.timeInSeconds == 3000);
  CVideoDatabase::marks.clear();
  check("films: its mark was taken away", Row().empty() && !KnowsAddons());
  At(4);
  Stop(one, 600);
  CVideoDatabase::marks.clear();
  CVideoDatabase::seen[one.path] = 1;
  check("films: marked as seen", Row().empty());
  At(5);
  Stop(Film(alpha + "trailer", "Trailer"), 50, 150);
  auto channel = Film(alpha + "live", "Channel");
  channel.live = true;
  Stop(channel, 900);
  Stop(Film("/storage/videos/mine", "Mine"), 900);
  LeftOff(one, {0, 6000}, false);
  check("films: a trailer, a channel, a file and one that did not begin", Row().empty() && !KnowsAddons());
}

void Series()
{
  const Home home;
  const auto first = Episode(alpha + "e1", "Nights", 1, 1), second = Episode(alpha + "e2", "Nights", 1, 2);
  At(1);
  Launched(first, alpha + "season");
  Stop(first, 600);
  check("series: which episode it is", List()[0].Get("Continue.Text") == "1×01    67602, 1, 30");
  At(2);
  Launched(first, alpha + "season");
  End(first);
  check("series: seen, and what comes after is not known", Row().empty() && HasFinished());
  auto finished = NextFinished();
  check("series: where to look for it", finished && finished->url == first.path && finished->folder == alpha + "season" &&
                                            finished->season == 1 && finished->episode == 1);
  auto bare = std::make_shared<CFileItem>(Episode(alpha + "e2", "", -1, 2));
  bare->SetProperty("isplayable", true);
  FoundNext(*finished, bare);
  auto list = List();
  check("series: the next one, with what its folder does not say", Row() == "e2 next" && list[0].tag->m_strShowTitle == "Nights" &&
                                                                       list[0].Get("Continue.Text") == "1×02    67603" && !HasFinished());
  At(3);
  End(second); // by itself after the other: in no window
  finished = NextFinished();
  check("series: its folder is that of the one before", finished && finished->folder == alpha + "season" && finished->episode == 2);
  NotFoundNow(*finished);
  NotFoundNow(*finished);
  check("series: twice that it could not be listed", NextFinished().has_value());
  NotFoundNow(*finished);
  check("series: and no more", !NextFinished() && !HasFinished());
  At(4);
  Launched(second, alpha + "season");
  End(second);
  finished = NextFinished();
  FoundNext(*finished, {});
  check("series: it was the last one", !KnowsAddons() && !HasFinished());

  CVideoDatabase::seen.clear();
  At(5);
  auto pictured = first;
  pictured.SetArt("tvshow.poster", "poster.jpg");
  pictured.SetArt("thumb", "chapter.jpg");
  Launched(pictured, alpha + "season");
  End(pictured);
  FoundNext(*NextFinished(), bare);
  list = List();
  check("series: the pictures of the series, and not those of the other episode",
        list[0].GetArt("tvshow.poster") == "poster.jpg" && list[0].GetArt("thumb").empty());
  auto begun = std::make_shared<CFileItem>(Episode(alpha + "e3", "Nights", 1, 3));
  begun->tag->SetResumePoint(300, 3000, "");
  At(6);
  End(second);
  CVideoDatabase::seen.clear();
  FoundNext(*NextFinished(), begun);
  CVideoDatabase::marks[begun->path] = {300, 3000};
  check("series: the next one was left half way before", Row() == "e3 resume");

  CVideoDatabase::marks.clear();
  CVideoDatabase::seen.clear();
  At(7);
  End(Episode(alpha + "e8", "Nights", 1, 8)); // nor was it known as the next of any
  finished = NextFinished();
  check("series: one that nobody opened, in the folder of the others", finished && finished->folder == alpha + "season" && finished->episode == 8);
}

void Told()
{
  const Home home;
  const auto first = Episode(alpha + "e1", "Nights", 1, 1);
  const auto listener = ListenForNext();
  const auto say = [](const std::string& who, const CVariant& data, const std::string& what = "upnext_data")
  { announcements.listens->Announce(ANNOUNCEMENT::Other, who, what, data); };
  At(1);
  Launched(first, alpha + "season");
  say("plugin.video.alpha.SIGNAL", Next(alpha + "e2", "Nights", 1, 2, true));
  End(first);
  check("told: the next one at once, without a look at its folder", Row() == "e2 next" && !HasFinished() && List()[0].GetArt("thumb") == "thumb.jpg");
  At(2);
  Launched(first, alpha + "season");
  say("plugin.video.mix.SIGNAL", Next(beta + "e7", "Nights", 1, 7));
  say("plugin.video.mix.SIGNAL", Next(alpha + "e7", "Nights", 1, 7));
  End(first);
  check("told: by another add-on, it is nothing", HasFinished());
  At(3);
  Launched(first, alpha + "season");
  say("plugin.video.alpha.SIGNAL", Next(alpha + "x2", "Days", 1, 2));
  End(first);
  check("told: of another series", HasFinished() && Row().empty());
  At(4);
  Launched(first, alpha + "season");
  say("plugin.video.alpha.SIGNAL", Next(alpha + "e2", "Nights", 1, 2));
  Launched(first, alpha + "season");
  End(first);
  check("told: before this one was played", HasFinished() && Row().empty());
  At(5);
  Launched(first, alpha + "season");
  say("plugin.video.alpha.SIGNAL", Next(alpha + "e4", "Nights", 1, 4));
  End(first);
  check("told: not packed", Row() == "e4 next");
  At(6);
  Launched(first, alpha + "season");
  for (const auto& [who, what] : {std::pair{"plugin.video.alpha", "upnext_data"}, {"plugin.video.alpha.SIGNAL", "other"}})
    say(who, Next(alpha + "e2", "Nights", 1, 2), what);
  say("plugin.video.alpha.SIGNAL", CVariant("nothing"));
  End(first);
  check("told: what is not that", HasFinished());
}

void Runs()
{
  const Home home;
  // Its add-on is run, and plays an address of its own
  const auto entry = Film(alpha + "run?id=5", "Run");
  auto played = Film("https://example.invalid/video", "");
  played.SetProperty("Hades.Launch", entry.path);
  At(1);
  Launched(entry, alpha + "list");
  LeftOff(played, {600, 6000}, false);
  check("runs: known by its entry, and Kodi says nothing of it", Row() == "run?id=5 resume" && List()[0].GetProperty("Continue.Runs").asBoolean() &&
                                                                     List()[0].label == "Run");
  CVideoDatabase::seen[entry.path] = 1;
  check("runs: marked as seen", Row().empty());
}

void Meanwhile()
{
  const Home home;
  const auto film = Film(alpha + "film", "Film");
  const auto episode = Episode(alpha + "e1", "Nights", 1, 1);
  At(1);
  Launched(film, alpha + "list");
  Stop(film, 600);
  // Its mark goes away; and while the database says so, the film is played again and stopped later on
  CVideoDatabase::marks.clear();
  bool free = false;
  CVideoDatabase::meanwhile = [&]
  {
    auto other = std::async(std::launch::async, [] { return KnowsAddons(); });
    free = other.wait_for(2s) == std::future_status::ready;
    At(2);
    LeftOff(film, {1200, 6000}, false);
  };
  std::string row;
  auto list = std::async(std::launch::async, [&] { row = Row(); });
  if (list.wait_for(20s) != std::future_status::ready)
    std::exit(1);
  check("meanwhile: nobody waits for the database", free);
  check("meanwhile: what was noted is newer than its answer", row == "film resume");
  CVideoDatabase::marks[film.path] = {1200, 6000};
  check("meanwhile: and stays", Row() == "film resume" && List()[0].tag->resume.timeInSeconds == 1200);
  // In the same second: what was half way is seen to its end
  At(3);
  Launched(episode, alpha + "season");
  Stop(episode, 600);
  CVideoDatabase::marks.erase(film.path);
  CVideoDatabase::seen.clear();
  TakeOut(film);
  At(4);
  Launched(episode, alpha + "season");
  Stop(episode, 700);
  CVideoDatabase::meanwhile = [&] { LeftOff(episode, {6000, 6000}, true); };
  check("meanwhile: seen in the same second", Row().empty() && NextFinished().has_value());
}

void Allowed()
{
  Home home;
  const auto one = Film(alpha + "one", "One"), two = Film(beta + "two", "Two");
  const auto episode = Episode(beta + "e1", "Nights", 1, 1);
  At(1);
  Stop(one, 600);
  At(2);
  Stop(two, 600);
  At(3);
  Launched(episode, beta + "season");
  End(episode);
  check("allowed: all of them", Row() == "two resume | one resume" && NextFinished().has_value());
  state.extensions.off = {"plugin.video.mix"};
  check("allowed: an add-on is off", Row() == "one resume" && !NextFinished());
  state.extensions.off.clear();
  shares.shares = {{}};
  shares.shares[0].strPath = one.path;
  shares.shares[0].locked = true;
  check("allowed: a source is locked", Row() == "two resume");
  g_passwordManager.master = true;
  check("allowed: and opened", Row() == "two resume | one resume");
  g_passwordManager.master = false;
  shares.shares.clear();
  At(4);
  Launched(episode, beta + "season");
  End(episode);
  state.profile.video = true;
  check("allowed: the videos of the profile are locked", Row().empty() && !NextFinished());
  state.profile.video = false;
  state.gui.skin->SetBool(state.gui.skin->TranslateBool("hades_continue_library_only"), true);
  At(5);
  Stop(Film(alpha + "three", "Three"), 600);
  check("allowed: only the library", Row().empty() && !NextFinished());
  state.gui.skin->SetBool(state.gui.skin->TranslateBool("hades_continue_library_only"), false);
  check("allowed: nothing was noted meanwhile", Row() == "two resume | one resume");
  ForgetContinue();
  check("allowed: forgotten", Row().empty() && !KnowsAddons());
}

void Mixed()
{
  const Home home;
  const auto one = Film(alpha + "one", "The Ferry"), two = Film(alpha + "two", "Orbit");
  auto mine = std::make_shared<CFileItem>(Film("/storage/ferry", "The ferry"));
  mine->SetProperty("Continue.Why", "resume");
  mine->SetProperty("Continue.When", "2026-12-30 10:05:00");
  mine->SetProperty("Continue.Touched", "2026-12-30 10:05:00");
  CVideoDatabase::going = {mine};
  At(1);
  Stop(two, 600);
  At(2);
  Stop(one, 600);
  check("mixed: once each title, the last one that was seen", Row() == "ferry resume | two resume");
  check("mixed: without what only served to put them in order", !List()[0].HasProperty("Continue.When") && !List()[0].HasProperty("Continue.Touched"));
  At(6);
  TakeOut(List()[0]);
  check("mixed: taken out, in both places", Row() == "two resume");
  At(7);
  Stop(one, 900);
  check("mixed: until it is seen again", Row() == "one resume | two resume");
  CVideoDatabase::going.clear();
  for (int i = 0; i < 45; ++i)
  {
    At(10 + i);
    Stop(Film(alpha + "n" + std::to_string(i), "Number " + std::to_string(i)), 600);
  }
  check("mixed: all that is kept is in the list", List().size() == 47 && List()[0].path == alpha + "n44");
  check("mixed: and so many kept", Written::all.back()["videos"].size() == 47);
  // Addresses as long as they can be do not fit all: the oldest ones go, and never what was just watched.
  Written::each = 1024 * 1024 / 30;
  At(60);
  Stop(Film(alpha + "last", "The last"), 600);
  check("mixed: what fits of them", Written::all.back()["videos"].size() == 27 && List()[0].path == alpha + "last");
  Written::each = 0;
  for (int i = 0; i < 90; ++i)
  {
    CDateTime::now = std::format("2026-12-30 11:{:02}:{:02}", i / 60, i % 60);
    Stop(Film(alpha + "m" + std::to_string(i), "Further " + std::to_string(i)), 600);
  }
  check("mixed: and no more of them than the list has", Written::all.back()["videos"].size() == MAX_CONTINUE);
  CDateTime::now = "2026-12-30 12:00:00";
  Stop(Film(alpha + "last", "The last"), 600);
  for (size_t i = 0; i < MAX_CONTINUE; ++i)
    CVideoDatabase::going.push_back(Left("/storage/film" + std::to_string(i), "2026-12-29 10:00:00"));
  check("mixed: but not without an end", List().size() == MAX_CONTINUE && List()[0].path == alpha + "last");
}

// What was left long ago stays in the list, and a row says no more than how many of it are of now.
void LongAgo()
{
  const Home home;
  const auto row = []
  {
    CFileItemList items;
    if (!ListContinue(items, 0))
      STOP();
    const auto it = items.properties.find(IN_A_ROW);
    return std::pair(items.size(), it == items.properties.end() ? -1 : it->second.asInteger32());
  };
  CVideoDatabase::going = {Left("/storage/old", "2025-02-01 21:00:00"), Left("/storage/older", "2024-02-01 21:00:00")};
  check("long ago: nothing since", row() == std::pair(size_t{2}, 1));
  CVideoDatabase::going.pop_back();
  check("long ago: the last thing that was watched is never old", row() == std::pair(size_t{1}, -1));
  At(1);
  Stop(Film(alpha + "one", "One"), 600);
  check("long ago: in the list, after those of the row", row() == std::pair(size_t{2}, 1) && Row() == "one resume | old resume");
  TakeOut(List()[0]);
  check("long ago: and back where the others are gone", row() == std::pair(size_t{1}, -1));
  // As long as the user says. Nothing is forgotten: with another answer it is there again.
  CVideoDatabase::going = {Left("/storage/now", "2026-12-30 09:00:00"), Left("/storage/autumn", "2026-10-15 21:00:00"), Left("/storage/old", "2025-02-01 21:00:00")};
  int& days = state.profile.settings.days->now;
  days = 31;
  check("long ago: a month", row() == std::pair(size_t{3}, 1));
  days = 92;
  check("long ago: three", row() == std::pair(size_t{3}, 2));
  days = 0;
  check("long ago: for ever", row() == std::pair(size_t{3}, -1));
  days = 183;
  check("long ago: half a year, as always", row() == std::pair(size_t{3}, 2));
}

void Folders()
{
  const Home home;
  const auto film = Film(alpha + "film", "Film");
  CGUIMediaWindow window;
  window.open.path = alpha + "open";
  media = &window;
  At(1);
  Launched(film);
  Stop(film, 600);
  check("folders: the one of the window that is open", List()[0].Get("Continue.Folder") == alpha + "open");
  window.open.path = beta + "open";
  At(2);
  const auto other = Film(alpha + "other", "Other");
  Launched(other);
  Stop(other, 600);
  auto third = Film(alpha + "third", "Third");
  At(3);
  third.SetProperty("Continue.Folder", alpha + "list");
  Launched(third, beta + "list");
  Stop(third, 600);
  auto list = List();
  check("folders: not one of another add-on", list[1].path == other.path && !list[1].HasProperty("Continue.Folder") &&
                                                  list[0].Get("Continue.Folder") == alpha + "list");
  media = nullptr;
}

// What is asked of the one that plays, for the card of the next episode, the list of them and the remote.
void Playing()
{
  const Home home;
  const auto first = Episode(alpha + "e1", "Nights", 1, 1);
  const auto listener = ListenForNext();
  const auto say = [](const CVariant& data) { announcements.listens->Announce(ANNOUNCEMENT::Other, "plugin.video.alpha.SIGNAL", "upnext_data", data); };
  const auto plain = Item(first.path, "", false); // as a player that says nothing of what it plays
  check("playing: a film and an episode", !IsEpisode(Film(alpha + "film", "Film")) && IsEpisode(first) && !IsEpisode(plain));
  check("playing: its add-on", AddonOf(first) == "plugin.video.alpha" && AddonOf(Film("/storage/mine", "Mine")).empty());
  check("playing: nothing was told, and it was in no folder", !WhatWasTold(first) && !WhereItWas(first));
  At(1);
  Launched(first, alpha + "season");
  check("playing: an episode, by how it was chosen", IsEpisode(plain));
  auto place = WhereItWas(plain);
  check("playing: where it was", place && place->url == first.path && place->folder == alpha + "season" && place->show == "Nights" &&
                                     place->season == 1 && place->episode == 1);
  say(Next(alpha + "x2", "Days", 1, 2));
  check("playing: what was told is of another series", !WhatWasTold(first));
  say(Next(alpha + "e2", "Nights", 1, 2));
  auto next = WhatWasTold(plain);
  check("playing: what its add-on told", next && next->path == alpha + "e2" && next->Get("Continue.Folder") == alpha + "season" &&
                                             !next->GetProperty("Continue.Runs").asBoolean());
  const auto fifth = AnotherOf(plain, [] { auto item = Episode(alpha + "e5", "", -1, 5); item.SetProperty("isplayable", true); return item; }());
  check("playing: another one of its folder", fifth->path == alpha + "e5" && fifth->tag->m_strShowTitle == "Nights" && fifth->tag->m_iSeason == 1 &&
                                                  fifth->Get("Continue.Folder") == alpha + "season" && !fifth->GetProperty("Continue.Runs").asBoolean());
  check("playing: one that its add-on plays by itself", AnotherOf(plain, Episode(alpha + "e6", "", -1, 6))->GetProperty("Continue.Runs").asBoolean());
  check("playing: and what was told is still that", WhatWasTold(first)->path == alpha + "e2");

  // the next one begins, and only then is the one before left
  const auto second = Episode(alpha + "e2", "Nights", 1, 2);
  Launched(second);
  End(first);
  check("playing: the one before ends after the other was chosen", Row() == "e2 next" && !HasFinished());
  CVideoDatabase::marks[alpha + "e2"] = {900, 3000};
  LeftOff(*next, {900, 3000}, false);
  check("playing: and the other is what goes on", Row() == "e2 resume");
  place = WhereItWas(Episode(alpha + "e2", "Nights", 1, 2)); // by itself, as another of that series
  check("playing: the folder of the others of its series", place && place->folder == alpha + "season" && place->episode == 2);
  check("playing: not that of another one", !WhereItWas(Episode(alpha + "d2", "Days", 1, 2)) && !WhereItWas(Episode(beta + "e2", "Nights", 1, 2)));

  At(2);
  CVideoDatabase::marks.clear();
  Launched(second, alpha + "season");
  const auto found = TellNext(second, Episode(alpha + "e3", "", -1, 3));
  check("playing: one that was found is as if it was told", found && found->path == alpha + "e3" && found->Get("Continue.Folder") == alpha + "season");
  End(second);
  check("playing: also when it ends", Row() == "e3 next" && !HasFinished());

  At(3);
  ForgetContinue();
  auto trailer = Film(alpha + "film", "Film");
  trailer.SetProperty(IS_TRAILER, true);
  Stop(trailer, 1200);
  check("playing: a trailer that is long is one too", Row().empty() && !KnowsAddons());
}
} // namespace

int main()
{
  for (const auto run : {Films, Series, Told, Runs, Meanwhile, Allowed, Mixed, LongAgo, Folders, Playing})
  {
    CVideoDatabase::marks.clear();
    CVideoDatabase::going.clear();
    CVideoDatabase::meanwhile = nullptr;
    run();
  }
  std::printf("Continue watching failures: %d/%d\n", check.failed, check.total);
  return check.failed ? 1 : 0;
}
