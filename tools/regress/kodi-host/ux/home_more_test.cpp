// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Built by home_more.py with windows/HomeMore.* of the source: the library here is a few titles.
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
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

const std::string MediaTypeMovie = "movie", MediaTypeTvShow = "tvshow", MediaTypeSeason = "season", MediaTypeEpisode = "episode";
struct Actor { std::string strName; };
struct SetInfo
{
  int id{-1};
  std::string name;
  int GetID() const { return id; }
  std::string GetTitle() const { return name; }
};
struct CVideoInfoTag
{
  std::string m_type, m_strTitle, m_strShowTitle;
  int m_iDbId{-1}, m_iIdShow{-1}, year{0};
  SetInfo m_set;
  std::vector<Actor> m_cast;
  std::vector<std::string> m_director, m_genre, m_tags;
  bool HasYear() const { return year > 0; }
  int GetYear() const { return year; }
};
struct CFileItem
{
  std::optional<CVideoInfoTag> tag;
  std::map<std::string, std::string> properties;
  bool HasVideoInfoTag() const { return tag.has_value(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return &*tag; }
  void SetProperty(const std::string& name, const std::string& value) { properties[name] = value; }
};
struct CFileItemList
{
  std::vector<std::shared_ptr<CFileItem>> all;
  std::string content;
  void Add(std::shared_ptr<CFileItem> item) { all.push_back(std::move(item)); }
  int Size() const { return static_cast<int>(all.size()); }
  auto begin() const { return all.begin(); }
  auto end() const { return all.end(); }
  void SetContent(const std::string& what) { content = what; }
  const std::string& GetContent() const { return content; }
};
namespace StringUtils
{
std::string Format(std::string text, const std::string& name) { return text.replace(text.find("{0:s}"), 5, name); }
bool EqualsNoCase(const std::string& a, const std::string& b)
{
  return std::ranges::equal(a, b, [](char x, char y) { return std::tolower(x) == std::tolower(y); });
}
}
struct Strings
{
  std::string Get(int id) const { return id == 67615 ? "with {0:s}" : id == 67668 ? "from {0:s}" : "alike " + std::to_string(id); }
};
struct Resources { const Strings& GetLocalizeStrings() const { static Strings strings; return strings; } };
struct CJob { enum Priority { PRIORITY_NORMAL }; };
std::vector<std::function<void()>> g_jobs;
struct Jobs { void Submit(std::function<void()> job, int) { g_jobs.push_back(std::move(job)); } };
struct CServiceBroker
{
  static Resources GetResourcesComponent() { return {}; }
  static Jobs* GetJobManager() { static Jobs jobs; return &jobs; }
};
int g_loaded = 0;
struct CVideoThumbLoader { void LoadItem(CFileItem*) { ++g_loaded; } };

bool g_locked = false;
int g_opened = 0;
namespace KODI::HOME { bool VideosLocked() { return g_locked; } struct About; }

// #1 to #3 are a collection; #1, #4 and #5 have an actor, #1 and #4 a director, #6 is alike
std::shared_ptr<CFileItem> Film(int id, const std::string& type = "movie")
{
  auto item = std::make_shared<CFileItem>();
  item->tag.emplace();
  item->tag->m_type = type;
  item->tag->m_iDbId = id;
  item->tag->m_strTitle = "Film " + std::to_string(id);
  item->tag->year = 2000 + id;
  return item;
}
struct CVideoDatabase
{
  static inline std::vector<std::string> asked;
  bool Open() { ++g_opened; return true; }
  bool GetOthers(const std::vector<std::string>& people, const std::string&, int, std::map<std::string, int, std::less<>>& others)
  {
    asked = people;
    others = {{"Ana", 2}, {"Bruno", 1}, {"Dora", 9}};
    return true;
  }
  int GetSetByName(const std::string& name) { return name == "Trilogy" ? 7 : -1; }
  void Fill(CFileItemList& items, std::initializer_list<int> ids)
  {
    for (const int id : ids)
      items.Add(Film(id));
    items.Add(Film(1, "tvshow"));
    items.SetContent("movies");
  }
  bool GetFilmsOf(int set, CFileItemList& items) { if (set == 7) Fill(items, {1, 2, 3}); return true; }
  bool GetPerson(const std::string& name, CFileItemList& items)
  {
    if (name == "Ana") Fill(items, {1, 4, 5});
    if (name == "Dora") for (int i = 1; i < 60; ++i) items.Add(Film(i));
    return true;
  }
  bool GetAlike(const KODI::HOME::About&, CFileItemList& items, size_t) { Fill(items, {4, 6}); return true; }
};
#include "HomeMore.h"
#include "HomeMore.cpp"
using namespace KODI::HOME;

std::string Ids(const MoreRow& row)
{
  std::string ids;
  for (const auto& item : row.items->all)
    ids += (item->tag->m_type == "movie" ? "" : "s") + std::to_string(item->tag->m_iDbId) + " ";
  return ids;
}

int main(int count, char**)
{
  if (count > 1)
  {
    std::cout << OthersQuery({1, 2, 3}, "movie", 1) << '\n' << GenresQuery("movie", 1, {5, 6}) << '\n'
              << GenresQuery("tvshow", 1, {5}) << '\n' << SharedQuery("tag", "movie", {1, 2}) << '\n';
    return 0;
  }
  const std::map<std::string, int, std::less<>> others{{"a", 1}, {"b", 6}, {"c", 4}, {"z", 9}};
  check(Foremost({"a", "c", "b"}, others) == "c", "of those with enough others, the first billed");
  check(Foremost({"a", "x"}, others) == "a", "one other is enough where nobody has more");
  check(Foremost({"b", "a"}, others, "b") == "a", "who directed it has a row already");
  check(Foremost({"x", "y"}, others).empty() && Foremost({}, others).empty(), "nobody with others: no row");
  check(Foremost({"1", "2", "3", "4", "5", "6", "7", "8", "z"}, others).empty(), "not who is hardly in it");

  const auto like = [](int genres, int of, int tags = 0, int people = 0, int year = 0) { return Likeness({1, genres, of, tags, people, year}, 3, 4, 2000); };
  check(like(0, 3, 4, 3, 2000) == 0, "without a genre in common, nothing");
  check(like(3, 3) > like(2, 3) && like(2, 2) > like(2, 6), "the more genres in common of all that they have, the more alike");
  check(like(1, 4) == 0 && like(1, 1) > 0, "one genre of many says little");
  check(like(1, 4, 2) > 0, "but not where they are about the same");
  check(like(1, 4, 1) == 0 && like(3, 3, 1) == like(3, 3), "one word in common is no matter");
  check(like(3, 3, 0, 2) > like(3, 3, 0, 1) && like(3, 3, 0, 9) == like(3, 3, 0, 3), "who is in both, up to a few");
  check(like(3, 3, 0, 0, 2001) > like(3, 3, 0, 0, 2015) && like(3, 3, 0, 0, 1900) == like(3, 3), "the nearer in time, a little");
  check(Likeness({1, 3, 3, 0, 0, 5}, 3, 0, 0) == Likeness({1, 3, 3, 0, 0, 0}, 3, 0, 0), "without its year, none counts");
  check(MostAlike({{1, 1, 3}, {2, 3, 3}, {3, 0, 1}, {4, 2, 3}}, 3, 0, 0, 9) == std::vector<int>{2, 4}, "the most alike first");
  check(MostAlike({{1, 2, 3}, {2, 3, 3}, {4, 2, 3}}, 3, 0, 0, 1) == std::vector<int>{2}, "and no more than asked for");
  check(InSql({4, 5}) == " IN (4,5)", "a list of numbers");

  CFileItem film;
  check(AboutItem(film).type.empty(), "what has no information");
  film.tag = CVideoInfoTag{"movie", "Film 1", "", 1, -1, 2001, {7, "Trilogy"}, {{"Bruno"}, {"Ana"}, {"Caro"}}, {"Dora", "Bruno"}, {"Drama"}, {"sea"}};
  const About one = AboutItem(film);
  check(one.type == "movie" && one.id == 1 && one.set == 7 && one.setName == "Trilogy" && one.title == "Film 1" && one.year == 2001 && one.alike, "a film");
  check(one.cast == std::vector<std::string>{"Bruno", "Ana", "Caro"} && one.directors.size() == 2 && one.genres.size() == 1 && one.tags.size() == 1, "and who is in it");
  CFileItem episode;
  episode.tag = CVideoInfoTag{"episode", "The Bell", "Orbital", 55, 9, 2020};
  const About series = AboutItem(episode);
  check(series.type == "tvshow" && series.id == 9 && series.title == "Orbital" && series.year == 0 && !series.alike, "an episode is of its series");
  episode.tag->m_type = "season";
  check(AboutItem(episode).type == "tvshow" && AboutItem(episode).id == 9, "a season too");
  episode.tag->m_type = "musicvideo";
  check(AboutItem(episode).type.empty(), "a music video has none of this");

  const More more = FindMore(one);
  check(CVideoDatabase::asked == std::vector<std::string>{"Bruno", "Ana", "Caro", "Dora", "Bruno"}, "everybody is counted at once");
  check(more.rows.size() == MORE_ROWS && more.others.at("Ana") == 2, "every row in its place, and how many others with each");
  check(more.rows[0].heading == "Trilogy" && Ids(more.rows[0]) == "2 3 s1 ", "the rest of its collection, without itself");
  check(more.rows[1].heading == "with Ana" && Ids(more.rows[1]) == "4 5 ", "more with who is in it, without what was shown");
  check(more.rows[2].heading == "from Dora" && more.rows[2].items->Size() == 30, "more from who directed it, thirty at most");
  check(more.rows[3].heading == "alike 67688" && Ids(more.rows[3]).empty(), "alike: nothing that the rows above do not have");
  check(more.rows[0].items->content == "movies" && more.rows[0].items->all[0]->properties["More.Heading"] == "Trilogy", "each card knows its row");
  check(g_loaded > 4, "with their pictures");

  About apart{"movie", -1, -1, "Trilogy", "FILM 2", 2002};
  check(Ids(FindMore(apart).rows[0]) == "1 3 s1 ", "one of an add-on is known by its title, its year and its collection");
  apart.year = 1950;
  check(Ids(FindMore(apart).rows[0]) == "1 2 3 s1 ", "another with the same title is another");
  check(Ids(FindMore({"tvshow", 1}).rows[3]) == "4 6 ", "the series 1 is not the film 1");
  About part{"tvshow", 9};
  part.alike = false;
  check(!FindMore(part).rows[3].items->Size(), "nothing alike is looked for from an episode");
  About both{"movie", 9, -1, "", "x", 0, {"Dora"}, {"Dora"}};
  check(FindMore(both).rows[1].heading == "with " && !FindMore(both).rows[1].items->Size(), "who directs and acts has one row");
  g_locked = true;
  const int opened = g_opened;
  check(FindMore(one).rows.empty() && g_opened == opened, "nothing of a library that is locked");
  g_locked = false;
  check(FindMore({}).rows.empty(), "nor of what is no film and no series");

  CMoreOf asked;
  check(!asked.Take(), "nothing was asked");
  asked.Ask(film);
  check(g_jobs.size() == 1 && !asked.Take(), "nobody waits for it");
  g_jobs[0]();
  const auto found = asked.Take();
  check(found && found->rows.size() == 4 && !asked.Take(), "it is given once");
  asked.Ask(film);
  asked.Forget();
  const int before = g_opened;
  g_jobs[1]();
  check(g_opened == before && !asked.Take(), "what nobody waits for any more is not looked for");
  asked.Ask(film);
  g_jobs[2]();
  g_jobs.clear();
  asked.Ask(episode);
  check(!asked.Take() && g_jobs.empty(), "another title: the answer of the one before is not for it");
  std::cout << "Page of a title failures: " << failures << '/' << checks << '\n';
  return failures != 0;
}
