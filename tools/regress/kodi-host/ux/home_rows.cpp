// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The rows of video add-ons in the sections of Home: what a folder is taken for, the copy of a row, when
// an add-on is asked and what the user sees of it, and the page where the rows are chosen.
#include "home_services.h"

#include <cassert>

namespace
{
Checks kinds, copies, asking, answers, away, focus, chooser, places, first, chosen, shape, own, sections;

using KODI::HOME::Content;
using KODI::HOME::Entry;
using KODI::HOME::Id;
using KODI::HOME::Look;
using KODI::HOME::Titles;

const std::string mix = "plugin://plugin.video.mix/";
const std::string recent = alpha + "?go=recent";
const std::string popular = alpha + "?go=popular";
const std::string series = alpha + "?go=series";
const std::string genres = alpha + "?go=genres";
const std::string best = mix + "?go=best";

CFileItem Film(const std::string& path, const std::string& label, const std::string& type = "movie")
{
  auto item = Item(path, label, type == "tvshow");
  item.GetVideoInfoTag()->m_type = type;
  item.SetArt("poster", "https://example.invalid/" + label + ".jpg");
  if (type != "tvshow")
    item.SetProperty("IsPlayable", true);
  return item;
}
Page Films(const std::string& of, int count, const std::string& type = "movie")
{
  Page page;
  for (int i = 1; i <= count; ++i)
    page.items.push_back(Film(of + "&play=" + std::to_string(i), "Film " + std::to_string(i), type));
  return page;
}
Page Folders(const std::string& of, const Strings& labels)
{
  Page page;
  for (const auto& label : labels)
    page.items.push_back(Item(of + "&in=" + label, label));
  return page;
}
Note Folder(const std::string& url, const std::string& name)
{
  return {Note::Kind::FOLDER, url, {}, name, {}};
}

// The add-ons that are being asked, and nobody left them.
Strings Asking()
{
  Strings urls;
  for (const auto& [url, request] : CDirectoryProvider::asking)
    if (request->wanted && request->state == CPluginRequest::State::LOADING)
      urls.push_back(url);
  return urls;
}
std::shared_ptr<CPluginRequest> RequestOf(const std::string& url)
{
  for (const auto& pending : CDirectoryProvider::asking)
    if (pending.url == url && pending.request->wanted && pending.request->state == CPluginRequest::State::LOADING)
      return pending.request;
  std::fprintf(stderr, "Home: nobody asked for %s\n", url.c_str());
  STOP();
}
void Reply(const std::string& url) { CDirectoryProvider::Reply(url, RequestOf(url)); }

// Home with the skin around its rows: the places are those that there were when its file was loaded, and
// what a state shows or hides is there on the next frame.
// The list of posters that have the words of an episode under them
int Worded(const std::string& section, int slot) { return 100000 + Id(section, slot, 1); }

struct Rows : Home
{
  int loaded{};

  Rows()
  {
    CDirectoryProvider::held = true;
    state.gui.skin->flags["HomeMenuNoVideosButton"] = true;
    Section("movies");
  }
  void Section(const std::string& id)
  {
    auto item = std::make_shared<CFileItem>(id);
    item->SetProperty("id", id);
    menu.items = {item};
  }
  bool Row(const std::string& url, const std::string& name, Where where)
  {
    return Change([&](Config& config) { return KODI::HOME::Put(config, Folder(url, name), where); });
  }
  void Open(const std::string& section = "movies")
  {
    Section(section);
    if (loaded == inits)
      Init(WINDOW_INVALID, WINDOW_INVALID);
    Frame();
    Frame(500ms);
  }
  void Frame(std::chrono::milliseconds time = 20ms)
  {
    if (loaded != inits)
      places.clear();
    for (const char* section : {"first", "movies", "tvshows", "videos", "own1", "own2", "own3"})
    {
      const auto slots = Prop(std::string(section) + ".Slots");
      for (int slot = 1; slot <= (slots.empty() ? 0 : std::stoi(slots)); ++slot)
      {
        const auto state = Prop(std::string(section) + "." + std::to_string(slot) + ".State");
        if (loaded != inits)
          for (int part = 1; part < 4; ++part)
            places.insert(Id(section, slot, part));
        if (loaded != inits)
          places.insert(Worded(section, slot));
        if (!state.empty() && state != "ready" && state != "hidden")
          visible.insert(Id(section, slot, 4));
        else
          visible.erase(Id(section, slot, 4));
      }
    }
    loaded = inits;
    TestClock::Pass(time);
    // The lists that are drawn take what their providers have by themselves, before the window looks at them.
    for (auto& [id, list] : lists)
      list.UpdateListProvider();
    FrameMove();
  }
  std::string States(const std::string& section = "movies")
  {
    std::string all;
    for (int slot = 1; slot <= 12; ++slot)
      if (const auto state = Prop(section + "." + std::to_string(slot) + ".State"); !state.empty())
        all += (all.empty() ? "" : " ") + state;
    return all;
  }
  void Press(int control)
  {
    CGUIMessage msg(GUI_MSG_CLICKED, control, GetID());
    OnMessage(msg);
  }
  Strings Cards(int list)
  {
    Strings labels;
    for (const auto& item : lists[list].items)
      labels.push_back(item->label);
    return labels;
  }
  // Leaves for the player or a folder, and comes back.
  void Trip(int window = WINDOW_FULLSCREEN_VIDEO)
  {
    Leave(window);
    Back();
    Frame();
    Frame(500ms);
  }
};

// What a list is and which of its entries are titles
void Kinds()
{
  const Entry film{false, true, "movie", true, true, false};
  const Entry show{true, false, "tvshow", true, true, false};
  const Entry episode{false, true, "episode", true, false, false};
  const Entry plain{true, false, "", false, false, false}; // "Next page", "Search", a genre
  const auto judge = [](std::vector<Entry> entries, std::string_view listed = "")
  { return KODI::HOME::Judge(listed, entries); };
  const auto is = [](const KODI::HOME::Catalogue& found, Content content, Look look, std::vector<size_t> shown)
  { return found.content == content && found.look == look && found.shown == shown; };

  kinds("films", is(judge({film, film, film}), Content::MOVIES, Look::POSTER, {0, 1, 2}));
  kinds("the next page is no title", is(judge({film, film, plain}), Content::MOVIES, Look::POSTER, {0, 1}));
  kinds("series", is(judge({plain, show, show}), Content::TVSHOWS, Look::POSTER, {1, 2}));
  kinds("episodes have a picture of their own", is(judge({episode, episode}), Content::EPISODES, Look::LANDSCAPE, {0, 1}));
  kinds("series and episodes", judge({show, episode}).content == Content::TVSHOWS);
  kinds("films and series", is(judge({film, show, episode}), Content::MIXED, Look::POSTER, {0, 1, 2}));
  std::vector<Entry> most(18, show);
  most.push_back(film);
  most.push_back(film);
  kinds("two of twenty do not change it", judge(most).content == Content::TVSHOWS);
  most.push_back(film);
  most.push_back(film);
  kinds("four of them do", judge(most).content == Content::MIXED);
  kinds("sets and seasons", judge({{true, false, "set", false, false, false}}).content == Content::MOVIES &&
        judge({{true, false, "season", false, false, false}}).content == Content::TVSHOWS);

  kinds("genres", is(judge({plain, plain, plain}), Content::FOLDERS, Look::TILES, {0, 1, 2}));
  kinds("a few titles on top of a menu", is(judge({film, plain, plain, plain}), Content::FOLDERS, Look::TILES, {1, 2, 3}));
  kinds("nothing", is(judge({}), Content::NOTHING, Look::TILES, {}) &&
        judge({{false, false, "", false, false, false}}).content == Content::NOTHING);
  Entry on = film;
  on.apart = true;
  Entry off = plain;
  off.apart = true;
  kinds("what is kept on top or at the end", is(judge({on, film, film, off}), Content::MOVIES, Look::POSTER, {1, 2}) &&
        is(judge({plain, plain, off}), Content::FOLDERS, Look::TILES, {0, 1}));

  // An add-on that says little
  Entry bare{false, true, "", false, false, false};
  kinds("only that it plays", is(judge({bare, bare, plain}), Content::UNKNOWN, Look::LANDSCAPE, {0, 1}));
  kinds("what the whole list says", is(judge({bare, bare}, "movies"), Content::MOVIES, Look::POSTER, {0, 1}) &&
        judge({bare}, "tvshows").content == Content::TVSHOWS && judge({bare}, "episodes").content == Content::EPISODES &&
        judge({bare}, "files").content == Content::UNKNOWN);
  kinds("the entries know better than the list", judge({show, show}, "movies").content == Content::TVSHOWS);
  bare.poster = true;
  kinds("with posters", is(judge({bare, bare}), Content::UNKNOWN, Look::POSTER, {0, 1}));
  Entry folder{true, false, "", true, false, false}; // it has a year, and does not say what it is
  kinds("folders that are titles", judge({folder, folder, plain}).shown == std::vector<size_t>{0, 1});
  kinds("among titles that say what they are, one that does not", judge({film, film, film, bare}).shown ==
        std::vector<size_t>{0, 1, 2});
  kinds("where most do not say it", judge({film, bare, bare, bare}).shown.size() == 4);

  // A folder of a disk has nothing to move around with
  const auto own = [](std::vector<Entry> entries) { return KODI::HOME::Judge("", entries, true); };
  const Entry file{false, true, "", false, false, false};
  kinds("a folder beside the films of a disk", is(own({film, film, film, plain, file}), Content::MOVIES, Look::POSTER, {0, 1, 2, 3, 4}));
  kinds("more folders than films", is(own({plain, plain, plain, file}), Content::UNKNOWN, Look::LANDSCAPE, {0, 1, 2, 3}));
  kinds("a series beside other folders", is(own({plain, show, plain}), Content::TVSHOWS, Look::POSTER, {0, 1, 2}));
  kinds("nothing but folders", is(own({plain, plain}), Content::FOLDERS, Look::TILES, {0, 1}));
}

void Copies()
{
  auto film = Film(recent + "&play=1", "Film ñ");
  film.SetArt("fanart", "https://example.invalid/fan.jpg");
  film.SetArt("banner", "https://example.invalid/banner.jpg");
  film.SetProperty("Token", "secret");
  auto& tag = *film.GetVideoInfoTag();
  tag.m_strTitle = "Film ñ";
  tag.m_strPlot = std::string(1199, 'x') + "ñ and more";
  tag.m_genre = {"Drama", "Comedy"};
  tag.year = 1999;
  tag.rating.rating = 7.5f;
  tag.seconds = 5400;
  tag.plays = 0;
  tag.resume = {600, 5400};
  auto episode = Film(recent + "&play=2", "Pilot", "episode");
  episode.GetVideoInfoTag()->m_strShowTitle = "Show";
  episode.GetVideoInfoTag()->m_iSeason = 0;
  episode.GetVideoInfoTag()->m_iEpisode = 3;
  auto more = CFileItem(recent, "See all");
  more.SetProperty("node.type", "target_folder");
  const auto share = [](const CFileItem& item) { return std::make_shared<const CFileItem>(item); };
  const Titles titles{Content::MIXED, Look::LANDSCAPE, {share(film), share(episode), share(more)}};

  const auto text = KODI::HOME::PackTitles(titles, recent);
  const auto back = KODI::HOME::UnpackTitles(text, recent);
  copies("what a row shows", back && back->content == Content::MIXED && back->look == Look::LANDSCAPE &&
         back->items.size() == 3);
  const auto& one = *back->items[0];
  const auto& info = *one.GetVideoInfoTag();
  copies("a film", one.path == film.path && one.label == film.label && !one.folder && one.Get("isplayable") == "true" &&
         info.m_type == "movie" && info.m_strTitle == "Film ñ" && info.year == 1999 && info.rating.rating == 7.5f &&
         info.seconds == 5400 && info.m_genre == Strings{"Drama", "Comedy"});
  copies("seen, and how far", info.IsPlayCountSet() && info.plays == 0 && info.resume.timeInSeconds == 600 &&
         info.resume.totalTimeInSeconds == 5400);
  copies("a long text is cut between two letters", info.m_strPlot == std::string(1199, 'x'));
  copies("only the pictures of a card", one.art.size() == 2 && one.HasArt("poster") && one.HasArt("fanart"));
  copies("and nothing else that the add-on wrote", one.Get("token").empty());
  const auto& two = *back->items[1]->GetVideoInfoTag();
  copies("an episode", two.m_strShowTitle == "Show" && two.m_iSeason == 0 && two.m_iEpisode == 3 && !two.IsPlayCountSet());
  copies("the card that opens all of it", back->items[2]->path == recent && back->items[2]->folder &&
         back->items[2]->label == "66014" && back->items[2]->Get("node.type") == "target_folder" &&
         back->items[2]->Get("node.target") == "videos");

  // An address of elsewhere can hold a key, and is not written. Nor taken, whoever wrote it.
  auto direct = film;
  direct.path = "https://example.invalid/film.mkv?key=1";
  copies("an address of elsewhere is not kept", KODI::HOME::PackTitles({Content::MOVIES, Look::POSTER, {share(film), share(direct)}}, recent).empty());
  const auto pack = [&](const std::function<void(CVariant&)>& change)
  {
    CVariant packed;
    CJSONVariantParser::Parse(text, packed);
    change(packed);
    return KODI::HOME::UnpackTitles(Written::Add(packed), recent);
  };
  for (const char* path : {"plugin://plugin.video.mix/?play=1", "RunScript(x)", "/etc/passwd", "", "https://example.invalid/x"})
  {
    const auto read = pack([path](CVariant& packed) { packed["items"][0]["path"] = path; });
    copies("nor read", read && read->items.size() == 2 && read->items[0]->label == "Pilot");
  }
  copies("another version", !pack([](CVariant& packed) { packed["version"] = 2; }));
  copies("no list", !pack([](CVariant& packed) { packed["items"] = "x"; }));
  copies("a kind that does not exist", !pack([](CVariant& packed) { packed["content"] = 99; }) &&
         !pack([](CVariant& packed) { packed["look"] = 3; }) && !pack([](CVariant& packed) { packed["look"] = -1; }));
  copies("more than a row has", !pack([](CVariant& packed)
         {
           for (int i = 0; i < 40; ++i)
             packed["items"].push_back(CVariant(packed["items"][0]));
         }));
  copies("values of another type", pack([](CVariant& packed)
         {
           packed["items"][0]["art"] = 5;
           packed["items"][0]["video"] = "x";
           packed["items"][0]["label"] = CVariant(CVariant::VariantTypeArray);
         })->items.size() == 3);
  copies("no text", !KODI::HOME::UnpackTitles("", recent) && !KODI::HOME::UnpackTitles("{", recent));
  copies("a row that was empty", KODI::HOME::UnpackTitles(KODI::HOME::PackTitles({}, recent), recent)->items.empty());
}

// When an add-on is asked
void WhenAsked()
{
  {
    Rows h;
    Saved() = "v1:r" + Key(alpha) + "s" + Key(folder);
    h.Open();
    h.Frame(10s);
    asking("only what 3.0 had: as before", CDirectoryProvider::asking.empty() && trace.extensions == 0 &&
           trace.files == 0 && jobs.waiting.empty() && h.States().empty() && h.Prop("movies.Count").empty() &&
           h.Prop("Count") == "2");
  }
  {
    Rows h;
    h.Row(popular, "Alpha", Where::MOVIES);
    h.Row(recent, "Alphabet", Where::MOVIES);
    h.Section("home");
    h.Init(WINDOW_INVALID, WINDOW_INVALID);
    asking("a row with the name of its add-on says it once",
           h.Prop("movies.1.Label") == "Alpha" && h.Prop("movies.1.AddOn").empty() &&
           h.Prop("movies.2.Label") == "Alphabet" && h.Prop("movies.2.AddOn") == "Alpha");
  }
  {
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(popular, "Alpha / Popular", Where::MOVIES);
    h.Row(best, "Mix / Best", Where::MOVIES);
    h.Row(series, "Alpha / Series", Where::TVSHOWS);
    h.Section("home");
    h.Init(WINDOW_INVALID, WINDOW_INVALID);
    jobs.Run();
    h.Frame();
    h.Frame(5s);
    asking("Home opens without asking", Asking().empty() && h.States() == "waiting waiting waiting");
    asking("what the skin is told", h.Prop("movies.Count") == "3" && h.Prop("movies.Slots") == "5" &&
           h.Prop("movies.1.Label") == "Recent" && h.Prop("movies.1.AddOn") == "Alpha" &&
           h.Prop("movies.1.Icon") == "special://skin/icon.png" && h.Prop("movies.3.AddOn") == "Mix" &&
           h.Prop("tvshows.1.Label") == "Series" && h.Prop("movies.1.Look") == "poster" && h.Prop("videos.Count").empty());
    h.Section("movies");
    h.Frame();
    h.Frame(300ms);
    asking("nor passing over a section", Asking().empty());
    h.Frame(200ms);
    asking("those of the open section, one for each add-on", Asking() == Strings{recent, best} &&
           h.States() == "loading waiting loading");
    addons.pages[recent] = Films(recent, 3);
    Reply(recent);
    h.Frame();
    asking("then its next one", Asking() == Strings{best, popular} && h.States() == "ready loading loading");
    asking("with the titles, and what opens all of them", h.Cards(Id("movies", 1, 1)) == Strings{"Film 1", "Film 2", "Film 3", "66014"});
    // The words that an add-on asks for, or its keyboard, do not open over Home.
    std::string typed;
    CScriptText::Starting("plugin.video.alpha", RequestOf(popular)->text);
    RequestOf(popular)->text->Started(9);
    asking("nothing opens over Home", CScriptText::Answer("plugin.video.alpha", 9, false, typed) == CScriptText::Reply::DECLINED &&
           CScriptText::IsQuiet("plugin.video.alpha", 9, false));
    const auto left = RequestOf(popular);
    h.Leave(WINDOW_MUSIC_NAV);
    asking("nobody waits once Home is left", !left->wanted && Asking().empty());
    h.Back();
    h.Frame();
    h.Frame(500ms);
    asking("what is there is not asked for again", Asking() == Strings{popular, best} && h.States() == "ready loading loading");
    h.Leave(WINDOW_MUSIC_NAV);
    TestClock::Pass(11min);
    h.Back();
    h.Frame();
    h.Frame(500ms);
    asking("until it is old", Asking() == Strings{recent, best} && h.States() == "ready waiting loading");
  }
  {
    // Two add-ons at a time, and only the rows near the user.
    Rows h;
    state.extensions.Install("plugin.video.third", "Third", "", true, false);
    const std::string third = "plugin://plugin.video.third/?go=x";
    const std::string fourth = "plugin://plugin.video.fourth/?go=x";
    state.extensions.Install("plugin.video.fourth", "Fourth", "", true, false);
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(best, "Mix / Best", Where::MOVIES);
    h.Row(third, "Third / X", Where::MOVIES);
    h.Row(fourth, "Fourth / X", Where::MOVIES);
    h.Open();
    jobs.Run();
    h.Frame();
    asking("two at a time", Asking() == Strings{recent, best});
    addons.pages[recent] = Films(recent, 2);
    addons.pages[best] = Films(best, 2);
    Reply(recent);
    Reply(best);
    h.Frame();
    asking("not those far below", Asking() == Strings{third});
    h.Focus(Id("movies", 2, 1));
    h.Frame();
    asking("until the user comes near", Asking() == Strings{third, fourth});
  }
  {
    // Rows with nothing in them take no place: those after them are the next ones.
    Rows h;
    const Strings all{recent, popular, series, genres, alpha + "?go=five"};
    for (const auto& url : all)
      h.Row(url, "Alpha / " + url, Where::MOVIES);
    h.Open();
    jobs.Run();
    h.Frame();
    addons.pages[recent] = Films(recent, 2);
    Reply(recent);
    h.Frame();
    for (const auto& url : {popular, series})
    {
      addons.pages[url] = {};
      Reply(url);
      h.Frame();
    }
    asking("the next ones that can be seen", Asking() == Strings{genres} && h.States() == "ready hidden hidden loading waiting");
  }
  {
    // Nothing is loaded while a film plays.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    CApplicationPlayer::playing = true;
    h.Open();
    jobs.Run();
    h.Frame(20s);
    asking("not while a film plays", Asking().empty() && h.States() == "waiting");
    CApplicationPlayer::playing = false;
    h.Frame();
    asking("when it is over", Asking() == Strings{recent});
  }
  {
    // The first one waits for the copies, that can say that there is something to show.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Open();
    h.Frame(1s);
    asking("the copies first", Asking().empty() && jobs.waiting.size() == 1);
    jobs.Run();
    h.Frame();
    asking("then the add-on", Asking() == Strings{recent});
  }
}

// What the user sees of an answer
void WhatIsSeen()
{
  const int posters = Id("movies", 1, 1);
  const int button = Id("movies", 1, 4);
  {
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Open();
    jobs.Run();
    h.Frame();
    h.Frame(9s);
    answers("slow", h.States() == "slow" && h.Prop("movies.1.Message") == "66009" && h.Prop("movies.1.Action").empty());
    addons.pages[recent].ok = false;
    Reply(recent);
    h.Frame();
    answers("failed, with a way to try again", h.States() == "failed" && h.Prop("movies.1.Message") == "65950" &&
            h.Prop("movies.1.Action") == "66015");
    h.Frame(10s);
    answers("not asked again at once", Asking().empty());
    h.Frame(6s);
    answers("asked again on its own", Asking() == Strings{recent} && h.States() == "failed");
    Reply(recent);
    h.Frame();
    h.Frame(20s);
    answers("later each time", Asking().empty());
    h.Frame(41s);
    answers("but it is", Asking() == Strings{recent});
    Reply(recent);
    h.Frame();
    h.Press(button);
    answers("the user does not wait", h.States() == "again" && h.Prop("movies.1.Action") == "65951" &&
            h.Prop("movies.1.Message") == "65950");
    addons.pages[recent] = Films(recent, 30);
    h.Frame();
    Reply(recent);
    h.Frame();
    answers("loaded", h.States() == "ready" && h.Prop("movies.1.Message").empty() && h.Prop("movies.1.Action").empty() &&
            h.lists[posters].items.size() == 21);
    h.Press(button);
    answers("nothing behind a button that went", h.States() == "ready" && trace.opened.empty());

    // It is renewed quietly: the same stays as it is, and what is new takes its place.
    const int attached = trace.attached;
    h.Focus(posters);
    h.lists[posters].selected = 4;
    h.Trip();
    answers("asked again after a trip", Asking() == Strings{recent} && h.States() == "ready");
    Reply(recent);
    h.Frame();
    answers("with the menus of the add-on, once", trace.attached == attached + 1 && h.lists[posters].selected == 4);
    addons.pages[recent].items[0].GetVideoInfoTag()->plays = 1;
    h.Trip();
    Reply(recent);
    h.Frame();
    answers("what changed is there", h.lists[posters].items[0]->tag->plays == 1);
    addons.pages[recent].ok = false;
    h.Trip();
    Reply(recent);
    h.Frame();
    answers("an earlier answer is better than none", h.States() == "ready" && h.lists[posters].items.size() == 21);
    addons.pages[recent] = {};
    h.Frame(16s);
    Reply(recent);
    h.Frame();
    answers("nothing at all is believed", h.States() == "empty" && h.lists[posters].items.empty() &&
            h.Prop("movies.1.Message") == "66011" && h.Prop("movies.1.Action") == "66015");
    h.Trip(WINDOW_MUSIC_NAV);
    answers("not after a trip to somewhere else", Asking().empty());
  }
  {
    // Many add-ons say that a list is empty when they could not get it.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    addons.pages[recent] = Films(recent, 2);
    h.Open();
    jobs.Run();
    h.Frame();
    Reply(recent);
    h.Frame();
    TestClock::Pass(11min);
    h.Leave(WINDOW_MUSIC_NAV);
    h.Back();
    h.Frame();
    h.Frame(500ms);
    addons.pages[recent] = {};
    Reply(recent);
    h.Frame();
    answers("empty the first time: what was there stays", h.States() == "ready" && h.lists[posters].items.size() == 3);
    h.Frame(61s);
    Reply(recent);
    h.Frame();
    answers("empty again", h.States() == "empty");
  }
  {
    // Titles with addresses of elsewhere: new ones each time, and no copy of them.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    const auto direct = [](const std::string& key)
    {
      Page page;
      page.items.push_back(Film("https://example.invalid/film.mkv?key=" + key, "Film"));
      return page;
    };
    addons.pages[recent] = direct("old");
    h.Open();
    jobs.Run();
    h.Frame();
    Reply(recent);
    h.Frame();
    addons.pages[recent] = direct("new");
    h.Focus(posters);
    h.Trip();
    Reply(recent);
    h.Frame();
    answers("the addresses that work now", h.lists[posters].items[0]->GetPath().ends_with("key=new"));
  }
  {
    // What the user answered in an add-on is for its rows of the other sections too.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(series, "Alpha / Series", Where::TVSHOWS);
    for (const auto& url : {recent, series})
      addons.pages[url].asks = Page::DIALOG;
    h.Open("tvshows");
    jobs.Run();
    h.Frame();
    Reply(series);
    h.Frame();
    h.Open();
    Reply(recent);
    h.Frame();
    h.Focus(button);
    h.Press(button);
    h.Trip(WINDOW_VIDEO_NAV);
    Reply(recent);
    h.Open("tvshows");
    answers("asked again in the other section", Asking() == Strings{series});
  }
  {
    // A row without titles takes no place next to others.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(popular, "Alpha / Popular", Where::MOVIES);
    h.Open();
    jobs.Run();
    h.Frame();
    Reply(recent);
    h.Frame();
    answers("nothing in it", h.States() == "hidden loading");
    Reply(popular);
    h.Frame();
    answers("nothing in any", h.States() == "empty hidden");
  }
  {
    // One that wants the user: its question comes up in the add-on, when the user goes there.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    addons.pages[recent].asks = Page::DIALOG;
    h.Open();
    jobs.Run();
    h.Frame();
    Reply(recent);
    h.Frame();
    answers("it has a question", h.States() == "calls" && h.Prop("movies.1.Message") == "65952" &&
            h.Prop("movies.1.Action") == "65953" && trace.opened.empty());
    h.Frame(10min);
    answers("and is left in peace", Asking().empty());
    h.Focus(button);
    h.Press(button);
    answers("the add-on opens", WentTo(recent));
    addons.pages[recent] = Films(recent, 2);
    h.Trip(WINDOW_VIDEO_NAV);
    Reply(recent);
    h.Frame();
    answers("and its titles are there on the way back", h.States() == "ready");
  }
  {
    // Genres: all of them, small, and without a card for the rest.
    Rows h;
    h.Row(genres, "Alpha / Genres", Where::MOVIES);
    Strings names;
    for (int i = 0; i < 30; ++i)
      names.push_back("Genre " + std::to_string(i));
    addons.pages[genres] = Folders(genres, names);
    h.Open();
    jobs.Run();
    h.Frame();
    Reply(genres);
    h.Frame();
    answers("genres", h.Prop("movies.1.Look") == "tiles" && h.Cards(Id("movies", 1, 3)) == names &&
            h.lists[posters].items.empty());
  }
  {
    // A poster given as the plain picture of a title shows by its shape.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(best, "Mix / Best", Where::MOVIES);
    for (const auto& url : {recent, best})
    {
      auto item = Item(url + "&play=1", "Old", false);
      item.SetProperty("IsPlayable", true);
      item.SetArt(url == best ? "icon" : "thumb", url + ".jpg");
      addons.pages[url].items = {item, item};
    }
    textures.known = {{recent + ".jpg", {200, 300}}, {best + ".jpg", {300, 200}}};
    h.Open();
    jobs.Run();
    h.Frame();
    Reply(recent);
    Reply(best);
    h.Frame();
    answers("by the shape of the first picture", h.Prop("movies.1.Look") == "poster" && h.Prop("movies.2.Look") == "landscape" &&
            textures.cached == Strings{recent + ".jpg", best + ".jpg"});
  }
  {
    // What was seen in Hades has its marks, whether or not the add-on knows.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    addons.pages[recent] = Films(recent, 3);
    CVideoDatabase::seen = {{recent + "&play=1", 1}, {recent + "&play=2", -30}};
    h.Open();
    jobs.Run();
    h.Frame();
    Reply(recent);
    h.Frame();
    const auto& items = h.lists[posters].items;
    answers("seen, and how far", items[0]->tag->plays == 1 && items[1]->tag->resume.IsPartWay() &&
            !items[2]->tag->IsPlayCountSet());
  }
}

// The copies, and add-ons that go and come back
void Away()
{
  const std::string file = "7:special://profile/hades-home/" + Key(recent) + ".json";
  auto& disk = XFILE::CFile::disk;
  const auto load = [](Rows& h)
  {
    h.Open();
    jobs.Run();
    h.Frame();
  };
  {
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(popular, "Alpha / Popular", Where::MOVIES);
    addons.pages[recent] = Films(recent, 3);
    load(h);
    Reply(recent);
    h.Frame();
    // The job is of the profile that had the row, also where it runs once there is another.
    state.profile.id = 19;
    jobs.Run();
    state.profile.id = 7;
    away("a copy of what is shown", disk.contains(file) && !disk.contains(file + ".new"));

    // Kodi starts again, and the network is not there yet.
    h.Leave(WINDOW_MUSIC_NAV);
    h.Notify(GUI_MSG_WINDOW_RESET);
    away("nothing left of another skin or profile", h.States().empty() && h.Prop("movies.Count").empty() &&
         h.lists[Id("movies", 1, 1)].items.empty() && state.extensions.events.handlers.empty());
    const std::string stranger = "7:special://profile/hades-home/" + Key("gone") + ".json";
    disk[stranger] = "old";
    disk["7:special://profile/hades-home/notes.txt"] = "of somebody else";
    disk["7:special://profile/hades-home/cafe.json"] = "of somebody else";
    addons.pages[recent] = {};
    addons.pages[recent].ok = false;
    load(h);
    away("there at once the next time", h.States() == "ready loading" || h.States() == "ready waiting");
    away("the copies of rows that went", !disk.contains(stranger) && disk.contains(file) &&
         disk.contains("7:special://profile/hades-home/notes.txt") && disk.contains("7:special://profile/hades-home/cafe.json"));
    Reply(recent);
    h.Frame();
    away("and it stays without the net", h.States().starts_with("ready") && h.lists[Id("movies", 1, 1)].items.size() == 4);
    h.Row(recent, "Alpha / Recent", Where::TVSHOWS);
    h.SourcesChanged();
    away("with its titles to another section", h.Prop("tvshows.1.State") == "ready" && h.Prop("movies.1.Label") == "Popular");
  }
  {
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(best, "Mix / Best", Where::MOVIES);
    addons.pages[recent] = Films(recent, 2);
    addons.pages[best] = Films(best, 2);
    load(h);
    Reply(recent);
    Reply(best);
    h.Frame();
    jobs.Run();
    const auto installed = state.extensions.installed;
    std::erase_if(state.extensions.installed, [](const auto& addon) { return addon->ID() == "plugin.video.alpha"; });
    state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.alpha"));
    away("not on the thread of the event", h.Prop("movies.1.Label") == "Recent");
    h.Frame();
    away("an add-on that goes takes its rows", h.Prop("movies.Count") == "1" && h.Prop("movies.1.Label") == "Best" &&
         h.Cards(Id("movies", 1, 1)).size() == 3 && h.lists[Id("movies", 2, 1)].items.empty() &&
         Saved().find(Key(recent)) != std::string::npos && disk.contains(file));
    state.extensions.installed = installed;
    state.extensions.events.Publish(ADDON::AddonEvents::Enabled("plugin.video.mix"));
    h.Frame();
    away("somebody else is back", h.Prop("movies.Count") == "1");
    state.extensions.events.Publish(ADDON::AddonEvents::Enabled("plugin.video.alpha"));
    h.Frame();
    jobs.Run();
    h.Frame();
    away("they come back with it, where they were", h.Prop("movies.Count") == "2" && h.Prop("movies.1.Label") == "Recent" &&
         h.States() == "ready ready");
    const auto copied = trace.attached;
    h.Frame(500ms);
    Reply(recent);
    h.Frame();
    const auto before = trace.attached;
    away("the titles of a copy get the menus of the add-on", before == copied + 1);
    state.extensions.events.Publish(ADDON::AddonEvents::MetadataChanged("plugin.video.alpha"));
    h.Frame();
    away("a visit is no change", Asking().empty() && trace.attached == before);
    state.extensions.events.Publish(ADDON::AddonEvents::ReInstalled("plugin.video.alpha"));
    h.Frame();
    away("an updated one is asked again, with its titles there", Asking() == Strings{recent} && h.States() == "ready ready");
  }
  {
    // All of an add-on that does not answer in its time wait for the same, and all come back at once.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(popular, "Alpha / Popular", Where::MOVIES);
    h.Row(genres, "Alpha / Genres", Where::MOVIES);
    load(h);
    h.Frame(61s);
    h.Frame();
    away("no minute for each", h.States() == "failed failed failed" && Asking().empty());
    h.Press(Id("movies", 2, 4));
    h.Frame();
    away("but the one that the user wants", Asking() == Strings{popular});
    addons.pages[popular] = Films(popular, 2);
    addons.pages[recent] = Films(recent, 2);
    Reply(popular);
    h.Frame();
    away("it is back: the others do not wait", Asking() == Strings{recent} && h.States() == "failed ready failed");
    Reply(recent);
    h.Frame();
    away("one after the other", Asking() == Strings{genres});
  }
  {
    // More rows than the skin file has places for: it is loaded once more, and only then.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    load(h);
    const int inits = h.inits;
    h.Row(popular, "Alpha / Popular", Where::MOVIES);
    h.SourcesChanged();
    h.Frame();
    h.Row(genres, "Alpha / Genres", Where::MOVIES);
    h.SourcesChanged();
    h.Frame();
    away("places to spare", h.inits == inits && h.Prop("movies.Slots") == "3");
    h.Row(best, "Mix / Best", Where::MOVIES);
    h.SourcesChanged();
    h.Frame();
    h.Frame();
    away("loaded again for one more", h.inits == inits + 1 && h.Prop("movies.Slots") == "6");
    h.Row(series, "Alpha / Series", Where::TVSHOWS);
    h.SourcesChanged();
    h.Frame();
    h.Frame();
    away("and for another section", h.inits == inits + 2 && h.Prop("tvshows.Slots") == "3");
    state.profile.video = true;
    h.Frame();
    away("nothing for a locked profile", h.States().empty() && h.Prop("movies.Count").empty() && h.Prop("movies.1.Label").empty());
    state.profile.video = false;
  }
  {
    // An entry of its own in the main menu: with the name of the add-on, that is not said again.
    Rows h;
    h.Row(recent, "Alpha / Recent", Where::OWN);
    h.Row(best, "Mix / Best", Where::OWN);
    h.Row(popular, "Alpha / Popular", Where::OWN);
    h.Init(WINDOW_INVALID, WINDOW_INVALID);
    away("its own entry", h.Prop("own1.Label") == "Alpha" && h.Prop("own1.Path") == alpha && h.Prop("own1.Count") == "2" &&
         h.Prop("own1.2.Label") == "Popular" && h.Prop("own1.1.AddOn").empty() && h.Prop("own2.Label") == "Mix");
    h.Remove(best);
    away("gone with its last row", h.Prop("own2.Label").empty() && h.Prop("own2.Path").empty() && h.Prop("own1.Label") == "Alpha");
    for (const char* name : {"b", "c", "d"})
      state.extensions.Install("plugin.video." + std::string(name), name, "", true, false);
    h.Row("plugin://plugin.video.b/?x", "b / x", Where::OWN);
    h.Row("plugin://plugin.video.c/?x", "c / x", Where::OWN);
    away("three at the most", !h.Row("plugin://plugin.video.d/?x", "d / x", Where::OWN) &&
         h.Row("plugin://plugin.video.b/?y", "b / y", Where::OWN));
  }
}

// The Home service double only keeps an index. Exercise the real container
// refresh and the offset clamp at the start of the next frame as well.
namespace PageEnd
{
struct CGUIListItem
{
  int id;
  bool IsFileItem() const { return true; }
  std::string GetPath() const { return std::to_string(id); }
};
using CFileItem = CGUIListItem;
using Cards = std::vector<std::shared_ptr<CGUIListItem>>;
struct Provider
{
  int size = 15;
  bool Update(bool) { return true; }
  void Fetch(Cards& cards)
  {
    for (int i = 0; i < size; ++i)
      cards.push_back(std::make_shared<CFileItem>(i));
  }
};
struct CGUIBaseContainer
{
  enum { GUICONTAINER_LIST, GUICONTAINER_PANEL } ControlType = GUICONTAINER_LIST;
  Provider provider;
  Provider* m_listProvider = &provider;
  Cards m_items;
  int m_itemsPerPage = 8, offset = 7, cursor = 2, parent = WINDOW_HOME;
  bool focused = true;
  struct Layout { float Size(int) const { return 224; } } layout;
  Layout* m_layout = &layout;
  int m_orientation = 0;
  struct Scroller
  {
    float value = 7 * 224;
    float GetValue() const { return value; }
    void SetValue(float v) { value = v; }
    bool IsScrolling() const { return false; }
  } m_scroller;
  void Reset() { m_items.clear(); }
  void SetPageControlRange() {}
  void SetInvalid() {}
  void UpdateScrollByLetter() {}
  int GetOffset() const { return offset; }
  int GetCursor() const { return cursor; }
  int GetParentID() const { return parent; }
  bool HasFocus() const { return focused; }
  void SetOffset(int i) { offset = i; }
  void SetCursor(int i) { cursor = i; }
  void ScrollToOffset(int i) { offset = i; }
  virtual ~CGUIBaseContainer() = default;
  virtual void ValidateOffset() = 0;
  virtual void SelectItem(int item) = 0;
  virtual unsigned int GetRows() const;
  virtual int CorrectOffset(int offset, int cursor) const;
  bool GetOffsetRange(int& low, int& high) const;
  int GetSelectedItem() const;
  void UpdateListProvider(bool force);
};
struct CGUIListContainer : CGUIBaseContainer
{
  void ValidateOffset() override;
  void SelectItem(int item) override;
};
struct CGUIPanelContainer : CGUIBaseContainer
{
  int m_itemsPerRow = 1;
  CGUIPanelContainer() { ControlType = GUICONTAINER_PANEL; }
  unsigned int GetRows() const override;
  int CorrectOffset(int offset, int cursor) const override;
  void ValidateOffset() override;
  void SelectItem(int item) override;
};

#include "refreshed_row.inc"

template<class Control>
int AfterRefresh(int parent = WINDOW_HOME, bool focused = true)
{
  Control row;
  row.parent = parent;
  row.focused = focused;
  row.provider.Fetch(row.m_items);
  row.provider.size = 11;
  row.UpdateListProvider(false);
  row.ValidateOffset();
  return row.m_items.at(row.GetSelectedItem())->id;
}
} // namespace PageEnd

void RefreshedRows()
{
  focus("a shorter last page in a list", PageEnd::AfterRefresh<PageEnd::CGUIListContainer>() == 9);
  focus("a shorter last page in a panel", PageEnd::AfterRefresh<PageEnd::CGUIPanelContainer>() == 9);
  focus("a row without focus", PageEnd::AfterRefresh<PageEnd::CGUIListContainer>(WINDOW_HOME, false) == 5);
  focus("a panel outside Home", PageEnd::AfterRefresh<PageEnd::CGUIPanelContainer>(WINDOW_VIDEO_NAV) == 5);

  Rows h;
  const int posters = Id("movies", 1, 1);
  const int landscape = Id("movies", 1, 2);
  h.Row(recent, "Alpha / Recent", Where::MOVIES);
  auto& page = addons.pages[recent];
  page = Films(recent, 4);
  h.Open();
  jobs.Run();
  h.Frame();
  Reply(recent);
  h.Frame();
  h.Focus(posters);
  h.lists[posters].selected = 1;
  const auto refresh = [&](std::chrono::minutes later = 0min)
  {
    TestClock::Pass(later);
    h.Trip();
    Reply(recent);
    h.Frame();
    h.Frame();
  };

  page.items.insert(page.items.begin(), Film(recent + "&play=5", "Film 2"));
  refresh();
  focus("same address after an insertion with the same label", h.lists[posters].selected == 2);

  std::swap(page.items[1], page.items[2]);
  for (auto& item : page.items)
    item.GetVideoInfoTag()->m_type = "episode";
  refresh();
  focus("same card in a different control", h.lists[posters].items.empty() &&
        h.focused == landscape && h.lists[landscape].selected == 1);

  page.items.erase(page.items.begin() + 1);
  std::swap(page.items[1], page.items[2]);
  refresh();
  focus("the next surviving title after a deletion", h.lists[landscape].selected == 2);

  h.lists[landscape].selected = 3;
  page.items.pop_back();
  refresh();
  focus("the last title instead of the browse button", h.lists[landscape].selected == 2);

  h.Focus(28101);
  h.lists[landscape].selected = 0;
  page.items.insert(page.items.begin(), Film(recent + "&play=9", "New"));
  page.items.front().GetVideoInfoTag()->m_type = "episode";
  refresh(11min);
  const auto first = h.lists[landscape].items.empty() ? "" : h.lists[landscape].items[0]->GetPath();
  focus("a new one goes first, and nobody chose in the row: it begins with it", first == recent + "&play=9" &&
        h.focused != landscape && h.lists[landscape].selected == 0);
  h.lists[landscape].selected = 2;
  page.items.insert(page.items.begin(), Film(recent + "&play=10", "Newer"));
  page.items.front().GetVideoInfoTag()->m_type = "episode";
  refresh(11min);
  focus("the card that was chosen there stays so", h.lists[landscape].selected == 3);
}

void KeepFocus()
{
  const int button = Id("movies", 1, 4);
  const auto load = [](Rows& h)
  {
    h.Row(recent, "Alpha / Recent", Where::MOVIES);
    h.Row(popular, "Alpha / Popular", Where::MOVIES);
    addons.pages[recent] = Films(recent, 3);
    addons.pages[popular] = Films(popular, 3);
    h.Open();
    jobs.Run();
    h.Frame();
    h.Frame();
  };
  {
    Rows h;
    load(h);
    h.Focus(button);
    Reply(recent);
    h.Frame();
    h.Frame();
    h.Frame();
    focus("from the button to the titles that came", h.focused == Id("movies", 1, 1));
    Reply(popular);
    h.Frame();
    h.Focus(Id("movies", 2, 1));
    h.Remove(popular);
    h.Pass();
    for (int i = 0; i < 6; ++i)
      h.Frame();
    focus("a row that goes: to the nearest one", h.focused == Id("movies", 1, 1));
    h.Remove(recent);
    h.Pass();
    for (int i = 0; i < 6; ++i)
      h.Frame();
    focus("the last one: to the menu", h.focused == 9000);
  }
  {
    // A list that becomes a button in the same row
    Rows h;
    load(h);
    Reply(recent);
    h.Frame();
    h.Frame();
    h.Focus(Id("movies", 1, 1));
    addons.pages[recent] = {};
    addons.pages[popular].ok = false;
    h.Trip();
    Reply(recent);
    h.Frame();
    Reply(popular);
    h.Frame();
    h.Frame(61s);
    Reply(recent);
    h.Frame();
    h.Pass();
    for (int i = 0; i < 6; ++i)
      h.Frame();
    focus("nothing left in it: to the row that has a button", h.focused == Id("movies", 2, 4));
  }
  {
    // The key that the page of the rows starts with, and the menu of a title.
    Rows h;
    load(h);
    h.Focus(button);
    focus("which row it is in", h.IsRowFocused());
    h.Focus(9000);
    focus("or none", !h.IsRowFocused());
  }
}

struct Chooser : CGUIWindowHadesRows
{
  using CGUIWindowHadesRows::OnDeinitWindow;
  using CGUIWindowHadesRows::OnInitWindow;
  Rows& home;
  explicit Chooser(Rows& h) : home(h) { windows.editor = static_cast<CGUIWindowHadesRows*>(this); }

  void Open(const std::string& how = "edit", int from = WINDOW_HOME)
  {
    if (!home.inits)
      home.Init(WINDOW_INVALID, WINDOW_INVALID);
    windows.active = from;
    home.HadesHome(how);
    if (trace.opened.empty() || trace.opened.back().first != WINDOW_HADES_ROWS)
      STOP();
    trace.opened.clear();
    windows.active = WINDOW_HADES_ROWS;
    OnInitWindow();
    focused = ID_LINES;
    FrameMove();
  }
  // Its file is read again, for another shape of the screen: another list
  void Read()
  {
    Unload();
    lists.clear();
    windows.active = WINDOW_HADES_ROWS;
    OnInitWindow();
    FrameMove();
  }
  std::string Get(const std::string& name) { return properties["Hades.Rows." + name]; }
  void Click(int control, std::initializer_list<CGUIDialogSelect::Step> steps = {},
             std::initializer_list<CGUIKeyboardFactory::Step> typed = {})
  {
    dialog.plan = steps;
    CGUIKeyboardFactory::plan = typed;
    CGUIMessage msg(GUI_MSG_CLICKED, control, GetID(), ACTION_SELECT_ITEM);
    OnMessage(msg);
    if (!dialog.plan.empty() || !CGUIKeyboardFactory::plan.empty())
    {
      std::fprintf(stderr, "Home: not asked for: %s\n", dialog.plan.empty() ? "a name" : dialog.plan.front().label.c_str());
      STOP();
    }
  }
  void Select(const std::string& label)
  {
    auto& list = lists[ID_LINES];
    for (size_t i = 0; i < list.items.size(); ++i)
      if (list.items[i]->label == label)
      {
        list.selected = static_cast<int>(i);
        return;
      }
    std::fprintf(stderr, "Home: no line %s in %s: %s\n", label.c_str(), Get("Page").c_str(), StringUtils::Join(Lines(), ", ").c_str());
    STOP();
  }
  void Press(const std::string& label, std::initializer_list<CGUIDialogSelect::Step> steps = {},
             std::initializer_list<CGUIKeyboardFactory::Step> typed = {})
  {
    Select(label);
    Click(ID_LINES, steps, typed);
  }
  // Presses a folder, and its add-on answers.
  void Look(const std::string& label, const std::string& url)
  {
    Press(label);
    ::Reply(url);
    FrameMove();
  }
  bool Key(int action, std::initializer_list<CGUIDialogSelect::Step> steps = {})
  {
    dialog.plan = steps;
    const bool used = OnAction(CAction{action});
    if (!dialog.plan.empty())
      STOP();
    return used;
  }
  const CFileItem& Line(const std::string& label)
  {
    Select(label);
    return *lists[ID_LINES].items[lists[ID_LINES].selected];
  }
  std::string Focused() { return lists[ID_LINES].items[lists[ID_LINES].selected]->label; }
  Strings Lines()
  {
    Strings all;
    for (const auto& item : lists[ID_LINES].items)
    {
      const auto mark = item->Get("Mark");
      all.push_back(std::string(item->GetProperty("Depth").asInteger32() * 2, ' ') +
                    (mark.empty() ? "" : mark == "on" ? "+" : "-") + item->label);
    }
    return all;
  }
};

const std::string films = alpha + "?in=films";
const std::string shows = alpha + "?in=shows";

void AddOnTree()
{
  auto& pages = addons.pages;
  pages[alpha] = Page{{Item(films, "[B]Films[/B]"), Item(shows, "TV"), Item(lookup, "Find"),
                       Item(alpha + "settings", "Settings", false), Item("plugin://plugin.video.mix/x", "Other")}};
  pages[films] = Page{{Item(recent, "Recent"), Item(popular, "Popular"), Item(genres, "Genres")}};
  pages[shows] = Page{{Item(series, "New")}};
  pages[recent] = Films(recent, 3);
  pages[popular] = Films(popular, 3);
  pages[genres] = Folders(genres, {"Drama", "Comedy"});
  pages[series] = Films(series, 3, "tvshow");
  pages[lookup].asks = Page::TEXT;
}

void ReadAgain()
{
  Rows h;
  Chooser p(h);
  AddOnTree();
  p.Open("add");
  // (as it opens: before the page had anything)
  p.OnDeinitWindow(WINDOW_HOME);
  windows.active = WINDOW_HOME;
  h.HadesHome("add");
  p.Read();
  chooser("read as it opens", p.Get("Page") == "addons" && p.Lines().size() == 4 && state.posted.empty());
  p.Press("Alpha");
  ::Reply(alpha);
  p.FrameMove();
  p.Look("Films", films);
  p.Look("Recent", recent);
  const auto lines = p.Lines();
  p.OnDeinitWindow(p.GetID());
  p.Read();
  chooser("read while one chooses: all that was chosen", p.Get("Page") == "folders" && p.Lines() == lines && p.Line("Recent").Get("Mark") == "on" &&
          p.Get("Button") == "190" && Asking().empty() && state.posted.empty());
  p.OnDeinitWindow(WINDOW_VIDEO_NAV);
  p.Read();
  chooser("read on the way back from the add-on", p.Lines() == lines && p.Get("Button") == "190");
  p.OnDeinitWindow(WINDOW_VIDEO_NAV);
  windows.active = WINDOW_VIDEO_NAV;
  CGUIMessage reset(GUI_MSG_NOTIFY_ALL, 0, p.GetID(), GUI_MSG_WINDOW_RESET);
  p.OnMessage(reset);
  p.Read();
  chooser("not after another profile came", p.lists[ID_LINES].items.empty() && state.posted.size() == 1);
  state.posted.clear();
  p.OnDeinitWindow(WINDOW_HOME);
  p.Open("add");
  p.OnDeinitWindow(WINDOW_VIDEO_NAV);
  state.profile.id = 19;
  p.Read();
  chooser("nor for another one", p.lists[ID_LINES].items.empty() && state.posted.size() == 1);
}

// Held on an entry of the main menu, OK opens the page where the rows of its section are chosen.
void Held()
{
  Rows h;
  Chooser p(h);
  AddOnTree();
  h.Row(recent, "Recent", Where::MOVIES);
  h.Row(popular, "Popular", Where::MOVIES);
  h.Row(films, "Films", Where::TVSHOWS);
  h.Row(best, "Mix / Best", Where::OWN);
  h.Open();
  const auto hold = [&](const char* section, int control)
  {
    windows.active = WINDOW_HOME;
    trace.opened.clear();
    h.Section(section);
    h.Focus(control);
    return h.OnAction(CAction{ACTION_CONTEXT_MENU}) && !trace.opened.empty() &&
           trace.opened.back().first == WINDOW_HADES_ROWS;
  };
  const auto stands = [&]
  {
    windows.active = WINDOW_HADES_ROWS;
    p.OnInitWindow();
    const auto& list = p.lists[ID_LINES];
    const std::string label = list.items.empty() ? "" : list.items[list.selected]->GetLabel();
    p.OnDeinitWindow(WINDOW_HOME);
    return label;
  };
  chooser("held on Movies: the page, on its first row", hold("movies", 9000) && stands() == "Recent");
  chooser("held on TV shows: on that of TV shows", hold("tvshows", 9000) && stands() == "Films");
  chooser("held on Videos, without rows: the page all the same", hold("video", 9000));
  chooser("held on an entry of its own, after the others: on its first row", hold("own1", 9000) && stands() == "Best");
  chooser("nothing on an entry that has none", !hold("music", 9000) && trace.opened.empty());
  chooser("nor on a card, which has its own menu", !hold("movies", Id("movies", 1, 1)) && trace.opened.empty());
  g_passwordManager.allowEdit = false;
  chooser("asks for the code of the settings", !hold("movies", 9000) && trace.opened.empty());
  g_passwordManager.allowEdit = true;
}

void Choose()
{
  {
    Rows h;
    Chooser p(h);
    AddOnTree();
    p.Open();
    chooser("nothing chosen yet: the add-ons", p.Get("Page") == "addons" && p.Get("Title") == "67600" && p.Get("Text") == "65960" &&
            p.Lines() == Strings{"Alpha", "Mix", "Alpha / Find", "Alpha / Fire"} && p.Line("Alpha / Find").Get("Section") == "1036");
    p.Press("Alpha");
    chooser("only its first folder is asked", Asking() == Strings{alpha} && p.Get("Page") == "folders" && p.Get("Text") == "65977" &&
            p.Get("Waits") == "yes" && p.Lines().empty());
    TestClock::Pass(9s);
    p.FrameMove();
    chooser("a slow one", p.Get("Text") == "66009");
    ::Reply(alpha);
    p.FrameMove();
    chooser("its folders as it has them", p.Lines() == Strings{"Films", "TV", "Find", "Other", "-65958"} && p.Get("Text") == "65961" &&
            p.Get("Waits").empty() && p.Get("Button").empty() && Asking().empty());
    p.Press("Films");
    chooser("the one that is pressed is asked", Asking() == Strings{films} && p.Line("Films").Get("State") == "waits");
    p.Press("TV");
    p.Press("TV");
    chooser("the next one after it", Asking() == Strings{films} && p.Line("TV").Get("State") == "waits");
    ::Reply(films);
    p.FrameMove();
    p.FrameMove();
    chooser("folders open in their place", p.Lines() == Strings{"Films", "  -65958", "  Recent", "  Popular", "  Genres", "TV", "Find", "Other", "-65958"} &&
            p.Line("Films").Get("Open") == "yes" && Asking() == Strings{shows});
    ::Reply(shows);
    p.FrameMove();
    p.Look("Recent", recent);
    chooser("titles are ticked, and say what they are", p.Line("Recent").Get("Mark") == "on" && p.Line("Recent").label2 == "342" &&
            p.Get("Button") == "190" && p.Focused() == "Recent");
    p.Press("Recent");
    chooser("not wanted after all", p.Line("Recent").Get("Mark") == "off" && p.Get("Button").empty() && Asking().empty());
    p.Press("Recent");
    p.Look("Genres", genres);
    chooser("a folder of folders shows them", p.Lines()[5] == "    -65958" && p.Lines()[6] == "    Drama");
    p.lists[ID_LINES].selected = 5;
    p.Click(ID_LINES);
    p.Look("New", series);
    p.Look("Find", lookup);
    chooser("one that searches", p.Line("Find").Get("Kind") == "search" && p.Line("Find").label2 == "65962" && p.Line("Find").Get("Mark") == "off" &&
            addons.given == Strings{""});
    p.Press("Find");
    p.Press("Films");
    chooser("closed again, without asking", p.Lines() == Strings{"Films", "TV", "  -65958", "  +New", "+Find", "Other", "-65958"} && Asking().empty());

    // Each one goes to its section: the genres next to the films, to theirs.
    p.Click(28301, {{""}});
    chooser("nothing is done without an answer", Saved().empty() && p.Get("Page") == "folders" &&
            dialog.entries == Strings{"65970", "65964, Alpha", "10000 / 66007"} && dialog.heading == "65963");
    state.gui.skin->flags["HomeMenuNoTVShowButton"] = true;
    p.Click(28301, {{"65970"}});
    chooser("each one in its section", Saved() == "v1:m" + Key(recent) + "m" + Key(genres) + "t" + Key(series) + "q" + Key(lookup));
    chooser("an entry of the menu that was hidden", !state.gui.skin->flags["HomeMenuNoTVShowButton"]);
    chooser("and there they are", p.Get("Page") == "rows" && p.Lines() == Strings{"Recent", "Genres", "New", "Find"} &&
            p.Line("Recent").Get("Section") == "342" && p.Line("Genres").Get("Section").empty() && p.Line("New").Get("Section") == "20343" &&
            p.Line("Find").Get("Section") == "137" && trace.notices.back() == "Alpha: 66021");
    jobs.Run();
    p.OnDeinitWindow(WINDOW_HOME);
    h.Back();
    h.Frame();
    jobs.Run();
    h.Frame();
    chooser("Home has what was seen there", h.States() == "ready ready" && h.Prop("movies.2.Look") == "tiles");

    // What is on Home is known without asking for it.
    p.Open("add");
    p.Press("Alpha");
    ::Reply(alpha);
    p.FrameMove();
    p.Look("Films", films);
    chooser("on Home already", p.Lines()[2] == "  +Recent" && p.Line("Recent").Get("Place") == "342" && p.Get("Button").empty());
    const int scripts = trace.scripts;
    p.Press("Recent");
    chooser("taken off without asking", p.Line("Recent").Get("Mark") == "" && p.Get("Button") == "190" && trace.scripts == scripts && Asking().empty());

    // Back with changes
    p.Key(ACTION_NAV_BACK, {{""}});
    chooser("the question again", p.Get("Page") == "folders" && dialog.entries == Strings{"190", "65976"} && dialog.heading == "65975");
    const auto before = Saved();
    p.Key(ACTION_NAV_BACK, {{"65976"}});
    chooser("left as it was", p.Get("Page") == "addons" && Saved() == before);
    p.Press("Alpha");
    ::Reply(alpha);
    p.FrameMove();
    p.Look("Films", films);
    p.Press("Recent");
    p.Key(ACTION_NAV_BACK, {{"190"}});
    chooser("or kept", p.Get("Page") == "rows" && Saved() == "v1:m" + Key(genres) + "t" + Key(series) + "q" + Key(lookup) &&
            trace.notices.back() == "Alpha: 66012");
    p.Key(ACTION_NAV_BACK);
    chooser("back to where it was opened", !p.OnAction(CAction{ACTION_NAV_BACK}));
    p.OnDeinitWindow(WINDOW_HOME);
    chooser("nothing left of it", p.Get("Page") == "rows" && state.posted.empty());
  }
  {
    // One row alone: its place is asked for, with the one that it seems to be for first.
    Rows h;
    Chooser p(h);
    AddOnTree();
    p.Open("edit", WINDOW_SKIN_SETTINGS);
    p.Press("Alpha");
    ::Reply(alpha);
    p.FrameMove();
    p.Look("TV", shows);
    p.Look("New", series);
    p.Click(28301, {{""}});
    chooser("a row alone", dialog.focused == 1 && dialog.entries.front() == "342" && dialog.heading == "New" && Saved().empty());
    p.Click(28301, {{"65964, Alpha"}});
    chooser("in its own entry", Saved() == "v1:o" + Key(series));
    p.OnDeinitWindow(WINDOW_SKIN_SETTINGS);
  }
  {
    // Lists that do not say what they have: one question for all of a folder.
    Rows h;
    Chooser p(h);
    AddOnTree();
    for (const auto& url : {recent, popular})
      for (auto& item : addons.pages[url].items)
      {
        item.GetVideoInfoTag()->m_type.clear();
        item.GetVideoInfoTag()->seconds = 60;
      }
    p.Open();
    p.Press("Alpha");
    ::Reply(alpha);
    p.FrameMove();
    p.Look("Films", films);
    p.Look("Recent", recent);
    p.Look("Popular", popular);
    p.Click(28301, {{"65970"}, {""}});
    chooser("nor half of it", Saved().empty() && dialog.heading == "65968, Films" && dialog.entries == Strings{"342", "20343", "3"});
    p.Click(28301, {{"65970"}, {"20343"}});
    chooser("one question", Saved() == "v1:t" + Key(recent) + "t" + Key(popular));
    p.OnDeinitWindow(WINDOW_HOME);
  }
  {
    Rows h;
    Chooser p(h);
    AddOnTree();
    p.Open();
    p.Press("Alpha");
    ::Reply(alpha);
    p.FrameMove();
    p.Look("Find", lookup);
    p.Press("Find");
    p.Click(28301);
    chooser("a search alone is no row", Saved() == "v1:q" + Key(lookup) && trace.notices.back() == "Alpha: 66022");
    p.OnDeinitWindow(WINDOW_HOME);
  }
  {
    // Genres in a folder that has films and series: of which they are is not known.
    Rows h;
    Chooser p(h);
    AddOnTree();
    addons.pages[popular] = Films(popular, 3, "tvshow");
    p.Open();
    p.Press("Alpha");
    ::Reply(alpha);
    p.FrameMove();
    p.Look("Films", films);
    p.Look("Recent", recent);
    p.Look("Popular", popular);
    p.Look("Genres", genres);
    p.lists[ID_LINES].selected += 1;
    p.Click(ID_LINES);
    p.Click(28301, {{"65970"}, {"3"}});
    chooser("genres of both", dialog.heading == "65968, Films" &&
            Saved() == "v1:m" + Key(recent) + "t" + Key(popular) + "v" + Key(genres));
    p.OnDeinitWindow(WINDOW_HOME);
  }
  {
    // An add-on that fails, or wants the user first.
    Rows h;
    Chooser p(h);
    AddOnTree();
    addons.pages[alpha].ok = false;
    p.Open();
    p.Press("Alpha");
    ::Reply(alpha);
    p.FrameMove();
    // The skin has the button on the next pass, and until then it takes no focus.
    chooser("no answer", p.Get("Text") == "66010" && p.Get("Button") == "66015" && p.focused == ID_LINES);
    p.FrameMove();
    p.visible.insert(28301);
    p.FrameMove();
    chooser("the focus is on what there is to press", p.focused == 28301);
    addons.pages[alpha].asks = Page::DIALOG;
    p.Click(28301);
    ::Reply(alpha);
    p.FrameMove();
    chooser("a question of the add-on", p.Get("Text") == "65952" && p.Get("Button") == "65953" && trace.opened.empty());
    p.Click(28301);
    chooser("is answered in it", WentTo(alpha));
    AddOnTree();
    p.OnDeinitWindow(WINDOW_VIDEO_NAV);
    windows.active = WINDOW_HADES_ROWS;
    p.OnInitWindow();
    p.FrameMove();
    ::Reply(alpha);
    p.FrameMove();
    chooser("and it goes on here", p.Lines().size() == 5);
    addons.pages[films].ok = false;
    p.Look("Films", films);
    chooser("a folder that fails", p.Line("Films").label2 == "66010" && p.Line("Films").Get("Mark").empty());
    addons.pages[films].ok = true;
    p.Look("Films", films);
    chooser("is asked again", p.Line("Films").Get("Open") == "yes");
    trace.opened.clear();
    addons.pages[recent].asks = Page::DIALOG;
    p.Look("Recent", recent);
    p.Press("Recent");
    chooser("one that wants to sign in", p.Line("Recent").label2 == "65952" && WentTo(recent));

    // Somebody else is using Kodi now
    state.profile.id = 19;
    p.FrameMove();
    p.FrameMove();
    chooser("closes with its profile", state.posted == Strings{std::to_string(ACTION_NAV_BACK)});
    state.profile.id = 7;
    p.OnDeinitWindow(WINDOW_HOME);
  }
}

void Places()
{
  Rows h;
  Chooser p(h);
  // What 3.0 had is there, where it was.
  Saved() = "v1:r" + Key(folder) + "s" + Key(another) + "q" + Key(alpha + "gone");
  h.Row(recent, "Alpha / Recent", Where::MOVIES);
  h.Row(popular, "Alpha / Popular", Where::MOVIES);
  h.Row(series, "Alpha / New", Where::TVSHOWS);
  addons.pages[recent] = Films(recent, 2);
  h.Open();
  jobs.Run();
  h.Frame();
  Reply(recent);
  h.Frame();
  h.Focus(Id("movies", 1, 1));
  p.Open();
  places("all of them, by place", p.Lines() == Strings{"Find", "Fire", "Recent", "Popular", "New", "10005"} && p.Get("Text") == "65973" &&
         p.Get("Button") == "65956" && p.Get("Other") == "65957" && p.Line("Find").Get("Section") == "10000" &&
         p.Line("Fire").label2 == "Alpha / 66008" && p.Line("10005").Get("State") == "away");
  p.OnDeinitWindow(WINDOW_HOME);
  h.Back();
  h.Focus(Id("movies", 1, 1));
  p.Open();
  places("on the row that had the focus", p.Focused() == "Recent");

  // Order
  p.Press("Recent", {{"116"}});
  places("being moved", p.Line("Recent").Get("Moving") == "yes" && p.Get("Text") == "65972");
  p.Key(ACTION_MOVE_DOWN);
  places("one down, and kept", p.Lines() == Strings{"Find", "Fire", "Popular", "Recent", "New", "10005"} && p.Focused() == "Recent" &&
         Saved().find(Key(popular)) < Saved().find(Key(recent)));
  const auto order = Saved();
  p.Key(ACTION_MOVE_DOWN);
  places("not into another section", p.Lines()[3] == "Recent" && p.Focused() == "Recent" && Saved() == order);
  p.Key(ACTION_MOVE_UP);
  p.Key(ACTION_NAV_BACK);
  places("left there", p.Get("Text") == "65973" && p.Line("Recent").Get("Moving").empty() && p.Lines()[2] == "Recent");
  // One of the search is beside the first of Movies, and neither has an order of a section to stay in.
  const auto between = Saved();
  p.Press("Fire", {{"116"}});
  p.Key(ACTION_MOVE_DOWN);
  places("nor from the search into Movies", p.Lines()[1] == "Fire" && p.Focused() == "Fire" && Saved() == between);
  p.Key(ACTION_NAV_BACK);
  p.Select("Fire");
  p.Click(ID_LINES, {{"116"}});
  p.Key(ACTION_MOVE_UP);
  p.Key(ACTION_SELECT_ITEM);
  places("shortcuts among the rows of the first page", p.Lines()[0] == "Fire" && p.Get("Page") == "rows");

  // Another place, a name, and off
  p.Press("Popular", {{"65971"}, {"3"}});
  places("in another place", dialog.entries == Strings{"20343", "3", "65964, Alpha", "10000 / 66007", "10000 / 66008"} &&
         p.Line("31148").Get("Section") == "3" && p.Lines()[6] == "136" && p.Lines()[7] == "Popular" &&
         p.Line("Popular").Get("Section").empty());
  p.Press("Popular", {{"118"}}, {{"The best"}});
  places("another name", p.Focused() == "The best" && CGUIKeyboardFactory::shown == 1);
  p.Press("Recent", {{"1210"}});
  places("the next one takes its place", p.Lines() == Strings{"Fire", "Find", "New", "31148", "20094", "136", "The best", "10005"} && p.Focused() == "New");
  p.Press("10005", {{"1210"}});
  places("the last one: the one before", dialog.entries == Strings{"116", "1210"} && p.Focused() == "The best");
  p.Select("The best");
  p.Key(ACTION_CONTEXT_MENU, {{""}});
  places("the same with the key of the menu", dialog.heading == "The best");

  // The search of Hades from its own button
  addons.pages[alpha] = Page{{Item(lookup, "Find")}};
  addons.pages[lookup].asks = Page::TEXT;
  p.Click(28302, {{"Alpha"}, {"Find"}});
  places("a search", p.Lines().back() == "Find" && Saved().ends_with("q" + Key(lookup)));
  p.lists[ID_LINES].selected = static_cast<int>(p.Lines().size()) - 1;
  p.Click(ID_LINES, {{"65971"}, {"10000 / 66008"}});
  places("that can only be opened from elsewhere", dialog.entries == Strings{"10000 / 66008"} && Saved().ends_with("s" + Key(lookup)));

  // A favourite is one folder: only its place is asked.
  p.Click(28301);
  places("the ones on Home are not offered again", p.Lines() == Strings{"Alpha", "Mix"});
  p.Key(ACTION_NAV_BACK);
  p.Press("Find", {{"1210"}});
  p.Click(28301);
  p.Press("Alpha / Find", {{"342"}});
  places("a favourite", p.Get("Page") == "rows" && p.Focused() == "Find" && Saved().ends_with("m" + Key(folder)));
  const auto before = Saved();
  p.Press("Find", {{"1210", [] { Saved() = "v1:s" + Key(alpha); }}});
  places("not over the change of somebody else", Saved() == "v1:s" + Key(alpha) && trace.notices.back() == "Find: 66020" && before != Saved());
  p.OnDeinitWindow(WINDOW_HOME);
}

// The rows of an add-on with an entry of its own go past those of the other one together.
void Groups()
{
  Rows h;
  Chooser p(h);
  h.Row(recent, "Alpha / Recent", Where::OWN);
  h.Row(popular, "Alpha / Popular", Where::OWN);
  h.Row(best, "Mix / Best", Where::OWN);
  p.Open();
  p.Press("Popular", {{"116"}});
  p.Key(ACTION_MOVE_DOWN);
  places("past another add-on, all together", Saved() == "v1:o" + Key(best) + "o" + Key(recent) + "o" + Key(popular) &&
         p.Lines() == Strings{"Best", "Recent", "Popular"} && p.Focused() == "Popular");
  p.Key(ACTION_MOVE_UP);
  p.Key(ACTION_MOVE_UP);
  places("and back", Saved() == "v1:o" + Key(popular) + "o" + Key(recent) + "o" + Key(best));
  p.OnDeinitWindow(WINDOW_HOME);
}
// ---- the first page, with the rows of the library and those of add-ons in one order

const std::string going = "videodb://continuewatching/";
const std::string continues = "66348", newFilms = "20386", newEpisodes = "20387", shortcuts = "67607";

struct FirstPage : Rows
{
  FirstPage()
  {
    state.gui.skin->flags["hades_classic_home"] = false;
    // The add-ons are not in the way of what is looked at here.
    state.favourites.saved.clear();
  }
  // (somebody is there already, except where that is what is looked at)
  void Open(const std::string& section)
  {
    OnAction(CAction{ACTION_MOVE_DOWN});
    Rows::Open(section);
  }
  static std::string& Order() { return state.gui.skin->values["hades.home.first.7"]; }
  static std::string Path(const std::string& row) { return KODI::HOME::LibraryRowPath(row); }
  static void Has(const std::string& row, const Strings& labels, const std::string& why = {})
  {
    auto& list = CDirectoryProvider::library[Path(row)];
    list.clear();
    for (const auto& label : labels)
    {
      auto item = std::make_shared<CFileItem>(Film("videodb://" + row + "/" + label, label));
      if (!why.empty())
        item->SetProperty("Continue.Why", why);
      list.push_back(std::move(item));
    }
  }
  std::string Shows() { return Prop("first.Shows"); }
  // The order that the file of the skin was loaded with
  static const KODI::HOME::Order& Loaded() { return taken; }
  // The names of the rows that are seen, from the top
  std::string Seen()
  {
    std::string all;
    for (int slot = 1; slot <= 20; ++slot)
    {
      const auto row = "first." + std::to_string(slot);
      if (const auto state = Prop(row + ".State"); !state.empty() && state != "hidden")
        all += (all.empty() ? "" : " | ") + Prop(row + ".Label") + (state == "ready" ? "" : " (" + state + ")");
    }
    return all;
  }
  std::string One(int id) { return lists[id].items.empty() ? "" : lists[id].items[0]->label; }
  std::string Hero() { return One(28210); }
  std::string Scene() { return One(28211); }
};

void First()
{
  using KODI::HOME::ReadFirstRows;
  {
    FirstPage h;
    CDirectoryProvider::answers = false;
    h.Open("hades");
    first("nothing is said until the library answers", h.Shows().empty() && h.Seen().empty() && h.Hero().empty());
    CDirectoryProvider::answers = true;
    h.Frame();
    h.Frame();
    first("an empty Home invites", h.Shows() == "nothing" && h.Seen().empty() && h.Hero().empty());
    // Something arrives while it is seen: no other visit is needed.
    h.Has("films", {"Ember", "Halo Bay"});
    h.Frame();
    h.Frame();
    first("and has rows as soon as there is something", h.Shows() == "rows" && h.Seen() == newFilms);
    first("of which it tells the first", h.Hero() == "Ember" && h.Prop("first.Hero") == newFilms);
  }
  {
    FirstPage h;
    h.Has("continue", {"Meridian", "Tides 2x05"}, "resume");
    h.Has("films", {"Ember"});
    h.Has("episodes", {"Pilot"});
    h.Open("hades");
    first("the rows without a choice, in their order", h.Seen() == continues + " | " + newFilms + " | " + newEpisodes);
    first("asked with no other window than Home", CDirectoryProvider::asking.empty());
    const auto& list = h.lists[Id("first", 1, 2)];
    first("cards of the list of the library", list.provider && list.provider->url == going &&
          list.provider->attributes.at("browse") == "auto" && list.provider->attributes.at("target") == "videos");
    first("posters with the whole list at the end", h.lists[Id("first", 2, 1)].provider->attributes.at("browse") == "auto");
    first("what goes on is what it tells", h.Hero() == "Meridian" && h.Scene() == "Meridian");

    h.Focus(Id("first", 1, 2));
    h.lists[Id("first", 1, 2)].selected = 1;
    h.Frame();
    first("the words go with the focus", h.Hero() == "Tides 2x05");
    first("the picture waits", h.Scene() == "Meridian");
    h.Frame(100ms);
    auto& logos = IMAGE_FILES::CTitleLogoImageFileLoader::asked;
    first("while the focus goes on", h.Scene() == "Meridian" && logos.empty());
    h.Frame(200ms);
    first("and changes once it rests", h.Scene() == "Tides 2x05");
    first("with the logotypes beside it made ready", logos == Strings{"Meridian"});
    logos.clear();
    state.gui.skin->flags["hades_text_titles"] = true;
    h.lists[Id("first", 1, 2)].selected = 0;
    h.Frame();
    h.Frame(500ms);
    first("none with the titles written", logos.empty() && h.Scene() == "Meridian");
    h.lists[Id("first", 1, 2)].selected = 1;
    h.Focus(Id("first", 2, 1));
    h.Frame();
    first("another row", h.Hero() == "Ember" && h.Prop("first.Hero") == newFilms);
    h.Focus(9000);
    h.Frame(500ms);
    first("the last one, from the menu", h.Hero() == "Ember" && h.Scene() == "Ember");
    // The row that it told of goes: it is not left with a title that is not there.
    h.Has("films", {});
    h.Frame();
    h.Frame();
    first("a row that is empty now is not seen", h.Seen() == continues + " | " + newEpisodes && h.Hero() == "Tides 2x05");
    // What plays, or what the library learns, changes the cards and not the place.
    h.Focus(Id("first", 3, 2));
    h.Frame(500ms);
    h.Has("episodes", {"Second", "Pilot"});
    h.Frame(500ms);
    first("the new item, not a copy of the old one", h.Hero() == "Pilot");
    h.lists[Id("first", 3, 2)].selected = 0;
    h.Has("episodes", {"Third", "Pilot"});
    h.Frame(500ms);
    first("and what is in its place", h.Hero() == "Third");
  }
  {
    // What goes on changes its order with each video: the last one comes first.
    FirstPage h;
    const int row = Id("first", 1, 2);
    auto& list = h.lists[row];
    h.Has("continue", {"Meridian", "Tides 2x05", "Orbit 1x02"}, "resume");
    h.Open("hades");
    h.Focus(9000);
    h.Frame();
    h.Has("continue", {"Orbit 1x03", "Meridian", "Tides 2x05"}, "next");
    h.Frame();
    first("nobody chose in the row: it begins with what is new in it", list.selected == 0 && h.Hero() == "Orbit 1x03");
    h.Focus(row);
    h.Frame();
    h.Has("continue", {"Tides 2x05", "Orbit 1x03", "Meridian"}, "resume");
    h.Frame();
    first("the card with the focus keeps it", list.selected == 1 && h.Hero() == "Orbit 1x03");
    list.selected = 2;
    h.Frame();
    h.Focus(9000);
    h.Has("continue", {"Orbit 1x03", "Tides 2x05", "Pilot", "Meridian"}, "resume");
    h.Frame();
    first("and the one that was chosen, from the menu", list.selected == 3 && h.Hero() == "Meridian");

    // From the third card: what was seen goes, and what follows it comes first.
    const auto choose = [&](int card)
    {
      h.OnAction(CAction{ACTION_MOVE_DOWN});
      h.Focus(row);
      list.selected = card;
      h.Frame();
    };
    choose(1);
    h.Trip();
    first("back from a video that goes on: on it", list.selected == 1 && h.focused == row);
    // An add-on says what follows after a while, and until then the others are there.
    h.Has("continue", {"Orbit 1x03", "Pilot", "Meridian"}, "resume");
    h.Frame();
    first("back from one seen to its end: on the first", list.selected == 0 && h.Hero() == "Orbit 1x03");
    h.Has("continue", {"Tides 2x06", "Orbit 1x03", "Pilot", "Meridian"}, "next");
    h.Frame();
    first("and on what follows it, once it is known", list.selected == 0 && h.Hero() == "Tides 2x06");
    choose(2);
    h.Trip();
    h.Has("continue", {}, "next");
    h.Frame();
    h.Has("continue", {"Pilot", "Tides 2x06"}, "next");
    h.Frame();
    first("not before there is something there", list.selected == 0 && h.Hero() == "Pilot");
    choose(0);
    h.Trip();
    h.Has("continue", {"Pilot 2", "Tides 2x06", "Meridian"}, "next");
    h.Frame();
    first("back from the first card", list.selected == 0 && h.Hero() == "Pilot 2");
    choose(1);
    h.Has("continue", {"Pilot 2", "Orbit 1x03", "Meridian"}, "next");
    h.Frame();
    first("one taken out with its menu: on the one that has its place", list.selected == 1 && h.Hero() == "Orbit 1x03");
  }
  {
    // Rows of add-ons and of the library in one order, and the shortcuts as buttons
    FirstPage h;
    h.Has("continue", {"Meridian"}, "resume");
    h.Has("films", {"Ember"});
    h.Row(recent, "Alpha / Recent", Where::ROW);
    h.Row(genres, "Alpha / Genres", Where::SHORTCUT);
    addons.pages[recent] = Films(recent, 3);
    h.Open("hades");
    jobs.Run();
    h.Frame();
    first("a row of an add-on after what goes on", h.Seen() == continues + " | Recent (loading) | " + newFilms + " | " + shortcuts);
    first("one that is not seen by who looks at the library", Asking() == Strings{recent});
    Reply(recent);
    h.Frame();
    first("with its titles", h.Seen() == continues + " | Recent | " + newFilms + " | " + shortcuts &&
          h.Cards(Id("first", 2, 1)) == Strings{"Film 1", "Film 2", "Film 3", "66014"});
    first("the shortcuts", h.Cards(Id("first", 5, 3)) == Strings{"Genres"});
    h.Focus(Id("first", 5, 3));
    h.Frame(500ms);
    first("that are of no title", h.Hero() == "Meridian");
    h.Focus(Id("first", 2, 1));
    h.lists[Id("first", 2, 1)].selected = 1;
    h.Frame();
    h.Frame(500ms);
    first("a title of an add-on", h.Hero() == "Film 2" && h.Scene() == "Film 2");
    h.lists[Id("first", 2, 1)].selected = 3;
    h.Frame();
    first("on the button of the whole folder, the last title", h.Hero() == "Film 2");

    h.Order() = "v1:lshortcuts,k" + Key(recent) + ",lgenre:Science%20Fiction,lcontinue";
    h.Has("genre:Science%20Fiction", {"Orbit"});
    h.Trip();
    first("as the user has them", h.Seen() == shortcuts + " | Recent | Science Fiction | " + continues);
    first("Home has places for one more", h.Prop("first.Count") == "4" && std::stoi(h.Prop("first.Slots")) > 4);
    // A profile whose videos are behind a code
    state.profile.video = true;
    h.Trip();
    first("nothing of them behind a code", h.Shows() == "off" && h.Seen().empty() && h.Prop("first.Count").empty());
    state.profile.video = false;
    h.Trip();
    first("and all of it after", h.Shows() == "rows" && !h.Seen().empty());
    state.gui.skin->flags["hades_classic_home"] = true;
    h.Trip();
    first("the page of before has nothing of this", h.Shows().empty() && h.Prop("first.Count").empty() && h.Seen().empty());
  }
  {
    // What goes on takes longer than the rest: the page does not begin with another title meanwhile.
    FirstPage h;
    h.Has("continue", {"Meridian"}, "resume");
    h.Has("films", {"Ember"});
    CDirectoryProvider::late = h.Path("continue");
    h.Open("hades");
    h.Frame();
    first("nothing of the page before its first row", h.Shows().empty() && h.Hero().empty());
    CDirectoryProvider::late.clear();
    h.Frame();
    h.Frame();
    first("which is the one it begins with", h.Shows() == "rows" && h.Hero() == "Meridian");
  }
  {
    // Without a library: the page is there while the add-on answers.
    FirstPage h;
    h.Row(recent, "Alpha / Recent", Where::ROW);
    addons.pages[recent] = Films(recent, 2);
    h.Open("hades");
    jobs.Run();
    h.Frame();
    first("only an add-on, that has not answered", h.Shows() == "rows" && h.Seen() == "Recent (loading)" && h.Hero().empty());
    Reply(recent);
    h.Frame();
    h.Frame();
    first("and once it has", h.Seen() == "Recent" && h.Hero() == "Film 1" && h.Scene() == "Film 1");
  }
  {
    // Kodi starts on this page, and no add-on does with it.
    const std::string season = "plugin://plugin.video.mix/?go=season";
    FirstPage h;
    h.Has("films", {"Ember"});
    h.Row(recent, "Alpha / Recent", Where::ROW);
    h.Row(popular, "Alpha / Popular", Where::MOVIES);
    addons.pages[recent] = Films(recent, 2);
    addons.pages[popular] = Films(popular, 2);
    KODI::HOME::going.finished = {{season + "&play=2", season, "The Lamp", 1, 2}};
    h.Rows::Open("hades");
    jobs.Run();
    h.Frame(3s);
    h.Frame(3s);
    first("no add-on runs because Kodi started", Asking().empty() && h.Seen() == "Recent (waiting) | " + newFilms);
    h.OnAction(CAction{ACTION_MOVE_DOWN});
    h.Frame();
    h.Frame();
    first("until somebody is there", Asking() == Strings{recent, season});
  }
  {
    // Its section, that somebody has to open, is as it was, and so is Home after another window.
    FirstPage h;
    h.Row(recent, "Alpha / Recent", Where::ROW);
    h.Row(popular, "Alpha / Popular", Where::MOVIES);
    h.Rows::Open("movies");
    jobs.Run();
    h.Frame();
    first("a section is opened by somebody", Asking() == Strings{popular});
    h.Section("hades");
    h.Leave(WINDOW_VIDEO_NAV);
    h.Back();
    h.Frame();
    jobs.Run();
    h.Frame(500ms);
    first("and Home is come back to", Asking() == Strings{recent});
  }
  {
    // The next episode of a series of an add-on is looked for in its folder, once, in peace.
    FirstPage h;
    const std::string season = alpha + "?go=season";
    auto page = Films(season, 3, "episode");
    for (int i = 0; i < 3; ++i)
    {
      page.items[i].GetVideoInfoTag()->m_iSeason = 1;
      page.items[i].GetVideoInfoTag()->m_iEpisode = i + 1;
    }
    addons.pages[season] = page;
    KODI::HOME::going.finished = {{season + "&play=2", season, "The Lamp", 1, 2}, {season + "&play=3", season, "The Lamp", 1, 3}};
    h.Has("films", {"Ember"});
    CApplicationPlayer::playing = true;
    h.Open("hades");
    jobs.Run();
    h.Frame(3s);
    h.Frame(3s);
    first("not while something plays", Asking().empty());
    CApplicationPlayer::playing = false;
    h.Frame();
    first("one at a time", Asking() == Strings{season});
    Reply(season);
    h.Frame();
    first("the one that comes after it", KODI::HOME::going.found == Strings{season + "&play=2 > " + season + "&play=3"});
    h.Frame();
    Reply(season);
    h.Frame();
    first("and none after the last", KODI::HOME::going.found.back() == season + "&play=3 > nothing");
    KODI::HOME::going.finished = {{season + "&play=2", season, "The Lamp", 1, 2}};
    h.Frame();
    h.Frame();
    addons.pages[season].ok = false;
    Reply(season);
    h.Frame();
    first("one that could not be asked", KODI::HOME::going.found.back() == season + "&play=2 > not now");
    KODI::HOME::going.finished = {{season + "&play=2", season, "The Lamp", 1, 2}};
    h.Frame();
    h.Frame();
    const auto left = RequestOf(season);
    h.Leave(WINDOW_FULLSCREEN_VIDEO);
    first("left when Home is", !left->wanted);
  }
  {
    // The same folder over the episode that plays: all those of its series, in the order that they have there.
    const std::string season = alpha + "?go=season";
    auto page = Films(season, 7, "episode");
    const char* const shows[] = {"The Lamp", "", "THE LÁMP", "Another", "The Lamp", "The Lamp", "The Lamp"};
    for (int i = 0; i < 7; ++i)
    {
      auto& tag = *page.items[i].GetVideoInfoTag();
      tag.SetShowTitle(shows[i]);
      tag.m_iSeason = 1;
      tag.m_iEpisode = i == 4 ? -1 : 7 - i;
    }
    page.items[5].folder = true; // another season
    page.items[6].path = "/storage/mine";
    addons.pages[season] = page;
    const auto paths = [](const Episodes& list)
    {
      Strings found;
      for (const auto& item : list.Items())
        found.push_back(item->path);
      return found;
    };
    auto list = std::make_unique<Episodes>(Finished{season + "&play=2", season, "The Lamp", 1, 2});
    first("the episodes: none before the folder answers", !list->Ended() && list->Items().empty());
    Reply(season);
    first("the episodes: those of the series, and nothing else",
          list->Ended() && paths(*list) == Strings{season + "&play=1", season + "&play=2", season + "&play=3"});
    list = std::make_unique<Episodes>(Finished{season + "&play=2", season, "", 1, 2});
    Reply(season);
    first("the episodes: all, where the series has no name", paths(*list).size() == 4);
    addons.pages[season].ok = false;
    list = std::make_unique<Episodes>(Finished{season + "&play=2", season, "The Lamp", 1, 2});
    Reply(season);
    first("the episodes: the folder could not be read", list->Ended() && list->Items().empty());
    addons.pages[season].ok = true;
    list = std::make_unique<Episodes>(Finished{season + "&play=2", season, "The Lamp", 1, 2});
    TestClock::Pass(11min);
    first("the episodes: nor waited for for ever", list->Ended() && list->Items().empty());
    list = std::make_unique<Episodes>(Finished{season + "&play=2", season, "The Lamp", 1, 2});
    const auto asked = RequestOf(season);
    list.reset();
    first("the episodes: nobody looks any more", !asked->wanted);
  }
}

// The page where they are chosen
void FirstRowsChosen()
{
  FirstPage h;
  Chooser p(h);
  windows.library = {LIBRARY_HAS_MOVIES, LIBRARY_HAS_TVSHOWS};
  // (without the rows that the sections have by themselves: SectionsChosen())
  state.gui.skin->flags["HomeMenuNoMovieButton"] = state.gui.skin->flags["HomeMenuNoTVShowButton"] = true;
  CVideoDatabase::genres = {"Science Fiction", "Drama"};
  h.Has("films", {"Ember"});
  h.Row(recent, "Alpha / Recent", Where::ROW);
  h.Row(popular, "Alpha / Popular", Where::MOVIES);
  h.Open("hades");
  p.Open();
  chosen("those of the library among those of add-ons", p.Get("Title") == "67600" &&
         p.Lines() == Strings{continues, "Recent", newFilms, newEpisodes, shortcuts, "Popular"} &&
         p.Line(newFilms).Get("Kind") == "library" && p.Line(newFilms).Get("Row") == "films" &&
         p.Line(continues).Get("Section") == "10000" && p.Line("Popular").Get("Section") == "342");
  p.Press(newFilms, {{"116"}});
  p.Key(ACTION_MOVE_UP);
  chosen("one up, past one of an add-on", p.Lines()[1] == newFilms && p.Lines()[2] == "Recent" && p.Focused() == newFilms &&
         h.Order() == "v1:lcontinue,lfilms,k" + Key(recent) + ",lepisodes,lshortcuts");
  p.Key(ACTION_MOVE_UP);
  chosen("to the top", p.Focused() == newFilms && p.Lines()[0] == newFilms);
  const auto top = h.Order();
  p.Key(ACTION_MOVE_UP);
  chosen("and no further", h.Order() == top);
  p.Key(ACTION_SELECT_ITEM);
  p.Press("Recent", {{"116"}});
  p.Key(ACTION_MOVE_DOWN);
  chosen("one of an add-on", p.Lines()[3] == "Recent" && p.Focused() == "Recent");
  p.Key(ACTION_MOVE_DOWN);
  const auto last = h.Order();
  p.Key(ACTION_MOVE_DOWN);
  chosen("not into another section", h.Order() == last && p.Lines()[4] == "Recent" && p.Lines()[5] == "Popular");
  p.Key(ACTION_SELECT_ITEM);

  p.Press(newFilms, {{"1210"}});
  chosen("off", dialog.entries == Strings{"116", "66503", "1210"} && p.Lines()[0] == continues && p.Focused() == continues &&
         h.Order().find("lfilms") == std::string::npos);
  p.Press(continues, {{"67618"}});
  chosen("only with the library", dialog.entries == Strings{"116", "66502", "66501", "67618", "1210"} &&
         state.gui.skin->flags["hades_continue_library_only"] && KODI::HOME::going.renewed == 1);
  KODI::HOME::going.known = true;
  p.Press(continues, {{"67620"}});
  chosen("what is known of add-ons is forgotten", dialog.entries == Strings{"116", "66502", "66501", "67619", "67620", "1210"} &&
         KODI::HOME::going.forgotten == 1);
  p.Press(continues, {{"67619"}});
  chosen("and is there again", !state.gui.skin->flags["hades_continue_library_only"]);

  p.Click(28301);
  chosen("the ones that are not on Home, before the add-ons", p.Get("Page") == "addons" && p.Get("Text") == "67617" &&
         p.Lines() == Strings{newFilms, "67608", "67609", "67610", "67611", "67612", "67616", "Alpha", "Mix"} &&
         p.Line(newFilms).Get("Section") == "14022" && p.Line("Alpha").Get("Section") == "1037");
  p.Press("67608");
  chosen("one more, at the end", p.Get("Page") == "rows" && p.Focused() == "67608" && h.Order().ends_with(",ldolbyvision"));
  p.Click(28301);
  p.Press("67616", {{"Science Fiction"}});
  chosen("a genre", dialog.entries == Strings{"Drama", "Science Fiction"} && p.Focused() == "Science Fiction" &&
         h.Order().ends_with(",lgenre:Science%20Fiction"));
  p.Click(28301);
  p.Press("67616", {{""}});
  chosen("not offered twice", dialog.entries == Strings{"Drama"} && p.Get("Page") == "addons");
  addons.pages[alpha] = Folders(alpha, {"New"});
  p.Look("Alpha", alpha);
  chosen("the add-ons as always", p.Get("Page") == "folders");
  p.Key(ACTION_NAV_BACK);
  p.Key(ACTION_NAV_BACK);
  p.Press(continues, {{"1210"}});
  p.Click(28301);
  p.Press(continues);
  chosen("what goes on comes first", h.Order().starts_with("v1:lcontinue,"));

  // Somebody else changed it meanwhile.
  p.Press("67608", {{"1210", [&] { h.Order() = "v1:lrandom"; }}});
  chosen("not over the change of somebody else", h.Order() == "v1:lrandom" && trace.notices.back() == "67608: 66020");
  p.OnDeinitWindow(WINDOW_HOME);

  // Without a library there is only what does not need one.
  windows.library.clear();
  h.Order() = "v1:";
  Saved().clear();
  p.Open();
  chosen("nothing chosen: what can be", p.Get("Page") == "addons" && p.Lines() == Strings{continues, shortcuts, "Alpha", "Mix"});
  // The most that there can be
  std::string all = "v1:";
  for (int i = 0; i < 20; ++i)
    all += "lgenre:" + std::to_string(i) + ",";
  h.Order() = all;
  p.OnDeinitWindow(WINDOW_HOME);
  p.Open("add");
  p.Press(continues);
  chosen("no more than fit", trace.notices.back() == continues + ": 65969" && h.Order() == all);
  p.OnDeinitWindow(WINDOW_HOME);
}

// How long something stays in "Continue watching", from the menu of its row
void DaysOfRow()
{
  FirstPage h;
  Chooser p(h);
  windows.library = {LIBRARY_HAS_MOVIES};
  h.Has("continue", {"Meridian"}, "resume");
  h.Open("hades");
  jobs.Run();
  h.Frame();
  p.Open();
  h.Leave(WINDOW_HADES_ROWS);
  auto& settings = state.profile.settings;
  p.Press(continues, {{"66501"}, {"66500"}});
  chosen("how long: with the one of now", dialog.heading == "66495" && dialog.entries == Strings{"66497", "66498", "66499", "66500", "20422"} &&
        dialog.focused == 2);
  chosen("a year", settings.days->now == 366 && settings.saved == 366);
  p.Press(continues, {{"66501"}, {""}});
  chosen("left as it was", settings.days->now == 366 && dialog.focused == 3);
  p.OnDeinitWindow(WINDOW_HOME);
}

// The pictures of a row, upright or wide, as the user wants them
void ShapesOfRows()
{
  const std::string pictures = "hades.home.shapes.7";
  FirstPage h;
  Chooser p(h);
  const auto saved = [&]() -> std::string& { return state.gui.skin->values[pictures]; };
  const auto home = [&]
  {
    p.OnDeinitWindow(WINDOW_HOME);
    h.Back();
    for (int i = 0; i < 6; ++i)
    {
      jobs.Run();
      h.Frame();
    }
  };
  const auto edit = [&]
  {
    p.Open();
    h.Leave(WINDOW_HADES_ROWS);
  };
  windows.library = {LIBRARY_HAS_MOVIES, LIBRARY_HAS_TVSHOWS};
  h.Has("continue", {"Meridian", "Tides 2x05"}, "resume");
  h.Has("films", {"Ember"});
  h.Row(recent, "Alpha / Recent", Where::MOVIES);
  h.Row(genres, "Alpha / Genres", Where::MOVIES);
  h.Row(series, "Alpha / Series", Where::ROW);
  addons.pages[recent] = Films(recent, 3);
  addons.pages[genres] = Folders(genres, {"Drama", "War"});
  addons.pages[series] = Films(series, 2);
  for (auto& item : addons.pages[series].items)
    item.GetVideoInfoTag()->m_type = "episode";
  h.Open("hades");
  jobs.Run();
  h.Frame();
  Reply(series);
  h.Frame();
  shape("as they come", h.Prop("first.1.Look") == "landscape" && h.Prop("first.2.Look") == "landscape" && h.Prop("first.3.Look") == "poster" &&
        saved().empty());
  const int words = Worded("first", 1), wide = Id("first", 1, 2);
  h.Focus(wide);
  h.lists[wide].selected = 1;
  h.Frame();
  edit();
  p.Press(continues, {{"66502"}});
  shape("posters, for what goes on", saved() == "v1:pcontinue" && trace.notices.back() == continues + ": 66504");
  home();
  shape("with the words of the episode, in their list", h.Prop("first.1.Look") == "worded" && h.Cards(words).size() == 2 &&
        h.lists[wide].items.empty());
  shape("the focus goes along", h.focused == words && h.IsRowFocused());
  h.lists[words].selected = 1;
  h.Frame();
  shape("it is a row as the others", h.Hero() == "Tides 2x05");
  h.Trip();
  h.Frame();
  h.Frame();
  shape("and the way back is to it", h.focused == words && h.lists[words].selected == 1);
  edit();
  p.Press(continues, {{"66503"}});
  shape("wide again is as it came: nothing is kept of it", saved().empty() && trace.notices.back() == continues + ": 66505");
  home();
  shape("and wide it is", h.Prop("first.1.Look") == "landscape" && h.Cards(wide).size() == 2 && h.lists[words].items.empty() && h.focused == wide);

  edit();
  p.Press(newFilms, {{"66503"}});
  shape("films, wide", saved() == "v1:wfilms");
  p.Press("Series", {{"66502"}});
  shape("episodes of an add-on, as posters", saved() == "v1:wfilms,p" + Key(series));
  p.Press("Recent", {{""}});
  shape("not one that was never seen: nobody knows what it lists", dialog.entries == Strings{"116", "65971", "118", "1210"});
  home();
  shape("each one its own", h.Prop("first.3.Look") == "landscape" && h.Prop("first.2.Look") == "worded" && h.Cards(Worded("first", 2)).size() == 3);
  h.Open("movies");
  jobs.Run();
  h.Frame();
  Reply(recent);
  h.Frame();
  Reply(genres);
  h.Frame();
  edit();
  p.Press("Recent", {{"66503"}});
  shape("once it was", saved() == "v1:wfilms,p" + Key(series) + ",w" + Key(recent) && dialog.entries == Strings{"116", "66503", "65971", "118", "1210"});
  p.Press("Genres", {{""}});
  shape("names of folders have no pictures", dialog.entries == Strings{"116", "65971", "118", "1210"});
  p.Press("Series", {{"66503"}});
  shape("wide, of what an add-on lists, is kept: tomorrow it may list something else", saved() == "v1:wfilms,w" + Key(recent) + ",w" + Key(series));
  p.Press("Recent", {{"1210"}});
  shape("a row that goes takes its own", saved() == "v1:wfilms,w" + Key(series));
  p.Press(newFilms, {{"1210"}});
  shape("one of the library is there when it is back", saved() == "v1:wfilms,w" + Key(series));
  p.Press("Series", {{"66502", [&] { saved() = "v1:plast"; }}});
  shape("not over the change of somebody else", saved() == "v1:plast" && trace.notices.back() == "Series: 66020");
  p.OnDeinitWindow(WINDOW_HOME);
}

const std::string videos = "/storage/videos/";
const std::string disk = "/storage/videos/Films/";
const std::string server = "smb://user:secret@nas/films/";

// The rows of folders of Kodi itself, next to those of add-ons
void OwnRows()
{
  Rows h;
  h.Row(disk, "Films", Where::MOVIES);
  h.Row(server, "NAS", Where::MOVIES);
  h.Row(recent, "Alpha / Recent", Where::MOVIES);
  h.Open();
  jobs.Run();
  h.Frame();
  own("two folders do not wait for each other", Asking() == Strings{disk, server} && h.States() == "loading loading waiting");
  own("what the skin is told", h.Prop("movies.1.Label") == "Films" && h.Prop("movies.1.AddOn").empty() &&
      h.Prop("movies.1.Icon") == "DefaultFolder.png");
  h.Frame(9s);
  own("no add-on is waited for", h.States() == "slow slow waiting" && h.Prop("movies.1.Message") == "1040");
  addons.pages[disk] = Films(disk, 3);
  addons.pages[server].ok = false;
  addons.pages[recent] = Films(recent, 3);
  Reply(disk);
  Reply(server);
  h.Frame();
  Reply(recent);
  h.Frame();
  jobs.Run();
  own("the titles of a folder", h.States() == "ready failed ready" && h.Cards(Id("movies", 1, 1)) == Strings{"Film 1", "Film 2", "Film 3", "66014"});
  own("only what an add-on says is kept on the disk", XFILE::CFile::disk.contains("7:special://profile/hades-home/" + Key(recent) + ".json") &&
      !XFILE::CFile::disk.contains("7:special://profile/hades-home/" + Key(disk) + ".json"));
  const Titles titles{Content::MOVIES, Look::POSTER, {}};
  own("nor read from there", KODI::HOME::UnpackTitles(KODI::HOME::PackTitles(titles, recent), recent) &&
      !KODI::HOME::UnpackTitles(KODI::HOME::PackTitles(titles, disk), disk));
}

// And how one is chosen, from the sources of the profile
void OwnTree()
{
  Rows h;
  Chooser p(h);
  AddOnTree();
  shares.shares = {{videos, false, "Videos"}, {"/storage/locked/", true, "Locked"}};
  state.favourites.Add("The same", videos);
  state.favourites.Add("Films", disk);
  auto& pages = addons.pages;
  pages[videos] = Page{{Item(disk, "Films"), Item(videos + "Shows/", "Shows"), Item(videos + "Old/", "Old"), Item("plugin://plugin.video.alpha/x", "Add-on"),
                        Film(videos + "Series/", "Series", "tvshow"), Movie(videos + "One.mkv", "One")}};
  pages[disk] = Films(disk, 3);
  pages[videos + "Shows/"].ok = false;
  pages[videos + "Old/"] = Page{{Item(videos + "Old/1/", "1"), Movie(videos + "Old/One.mkv", "One")}};
  p.Open();
  own("after the add-ons, before the favourites", p.Lines() == Strings{"Alpha", "Mix", "Videos", "Alpha / Find", "Alpha / Fire", "Films"} &&
      p.Line("Videos").Get("Section") == "744" && p.Line("Videos").Get("Row") == "folder" && p.Line("Alpha").Get("Row").empty() &&
      !p.Line("Videos").HasArt("icon") && p.Line("Alpha").HasArt("icon") && p.Line("Alpha / Find").Get("Section") == "1036" && p.Line("Alpha").Get("Section").empty() &&
      p.Get("Text") == "65961");
  p.Press("Videos");
  own("it is looked into", Asking() == Strings{videos} && p.Get("Title") == "Videos" && p.Get("Text") == "1040");
  ::Reply(videos);
  p.FrameMove();
  own("its folders, and nothing else", p.Lines() == Strings{"-65959", "Films", "Shows", "Old"} && !trace.scripts);
  p.Press("Films");
  TestClock::Pass(9s);
  p.FrameMove();
  own("a slow one", p.Line("Films").label2 == "1040");
  ::Reply(disk);
  p.FrameMove();
  own("titles are ticked", p.Line("Films").Get("Mark") == "on" && p.Line("Films").label2 == "342");
  p.Look("Shows", videos + "Shows/");
  own("one that is not there", p.Line("Shows").label2 == "15012");
  p.Look("Old", videos + "Old/");
  own("folders beside the titles of another", p.Lines() == Strings{"-65959", "+Films", "Shows", "Old", "  -65959", "  1"} && p.Line("Old").Get("Open") == "yes" &&
      p.Line("Old").Get("Mark").empty());
  p.Click(28301, {{"342"}});
  own("where it can go", dialog.entries == Strings{"342", "20343", "3", "10000 / 66007", "10000 / 66008"});
  own("chosen", Saved().find("m" + Key(disk)) != std::string::npos && p.Get("Page") == "rows");
  own("and said where they are from", p.Line("Films").label2 == "744" && p.Line("Films").Get("Row") == "folder" && !trace.scripts);
  p.OnDeinitWindow(WINDOW_HOME);
  p.Open("add");
  own("it is not offered twice", p.Lines() == Strings{"Alpha", "Mix", "Videos", "Alpha / Find", "Alpha / Fire"});
  p.OnDeinitWindow(WINDOW_HOME);
}

std::string& SectionSetting() { return state.gui.skin->values["hades.home.rows.7"]; }

// The setting with the order of the sections by itself
void SectionOrder()
{
  using KODI::HOME::SectionRows;
  const std::string a = Key(recent), b = Key(popular);
  const auto all = [](const SectionRows& rows)
  {
    Strings names;
    for (size_t i = 0; i < rows.Count(); ++i)
      names.push_back(rows[i]);
    return names;
  };
  const Strings usual{"categories", "inprogress", "recentlyadded", "unwatched", "random", "genres", "sets"};
  const auto with = [&usual](size_t at, const Strings& more)
  {
    auto rows = usual;
    rows.insert(rows.begin() + at, more.begin(), more.end());
    return rows;
  };
  sections("without a setting, as they come", all(SectionRows::Read({}, "movies", {a, b})) == with(7, {a, b}));
  sections("of the videos", all(SectionRows::Read({}, "videos", {a})) == Strings{"categories", "sources", "playlists", a});
  sections("as it comes it is not written", SectionRows::Read({}, "movies", {a, b}).Save({}, {a, b}).empty());
  auto rows = SectionRows::Read({}, "movies", {a, b});
  sections("one among them", rows.Swap(6, 7) && rows.Swap(6, 5) && all(rows) ==
           Strings{"categories", "inprogress", "recentlyadded", "unwatched", "random", a, "genres", "sets", b});
  const auto saved = rows.Save({}, {a, b});
  sections("as it is written", saved == "v1:movies=categories,inprogress,recentlyadded,unwatched,random," + a + ",genres,sets," + b);
  sections("and read", all(SectionRows::Read(saved, "movies", {a, b})) == all(rows));
  sections("the others stay as they come", all(SectionRows::Read(saved, "tvshows", {b})) ==
           Strings{"categories", "inprogress", "recentlyaddedepisodes", "unwatched", "genres", "studios", b});
  auto shown = SectionRows::Read(saved, "tvshows", {});
  shown.Swap(0, 1);
  const auto both = shown.Save(saved, {});
  sections("two sections", both == saved + ";tvshows=inprogress,categories,recentlyaddedepisodes,unwatched,genres,studios" &&
           all(SectionRows::Read(both, "movies", {a, b})) == all(rows) && all(SectionRows::Read(both, "tvshows", {})) == all(shown));
  shown.Swap(0, 1);
  sections("back as it came, and gone", shown.Save(both, {}) == saved);
  sections("the order of the setting and not that of the keys", all(SectionRows::Read(saved, "movies", {b, a})) == all(rows));
  const auto fewer = SectionRows::Read(saved, "movies", {b});
  sections("one of the user that is gone", all(fewer) == with(7, {b}) && fewer.Save(saved, {b}).empty());
  const std::string c = Key(series);
  sections("a new one after the last of the user", all(SectionRows::Read("v1:movies=categories," + a + ",inprogress,recentlyadded,unwatched,random,genres,sets",
           "movies", {a, c})) == with(1, {a, c}));
  sections("one of the section that the setting does not know goes after the one before it",
           all(SectionRows::Read("v1:movies=sets," + a + ",inprogress,categories,genres", "movies", {a})) ==
           Strings{"sets", a, "inprogress", "recentlyadded", "unwatched", "random", "categories", "genres"});
  sections("what is twice, and what is nothing", all(SectionRows::Read("v1:movies=inprogress,inprogress,studios,,x y,categories," + b + ",,", "movies", {a})) ==
           Strings{"inprogress", "recentlyadded", "unwatched", "random", "genres", "sets", "categories", a});
  for (const auto& broken : {std::string("v2:movies=sets,categories"), std::string("movies=sets,categories"), std::string("v1:"), std::string("v1:;;movies"),
                             "v1:movies=sets,categories," + std::string(9000, 'x')})
    sections("a setting that says nothing", all(SectionRows::Read(broken, "movies", {a})) == with(7, {a}));
  sections("a name that starts the same", all(SectionRows::Read("v1:xmovies=sets;movies=sets,categories", "movies", {})).front() == "sets" &&
           all(SectionRows::Read("v1:xmovies=sets", "movies", {})) == usual);
  auto still = SectionRows::Read({}, "movies", {});
  sections("nothing to swap", !still.Swap(0, 0) && !still.Swap(0, 7) && !still.Swap(7, 0) && all(still) == usual);
}

// The page where it is chosen
void SectionsChosen()
{
  FirstPage h;
  Chooser p(h);
  auto& flags = state.gui.skin->flags;
  flags["HomeMenuNoVideosButton"] = false;
  windows.library = {LIBRARY_HAS_MOVIES};
  h.Row(recent, "Alpha / Recent", Where::MOVIES);
  h.Row(popular, "Alpha / Popular", Where::MOVIES);
  h.Row(series, "Alpha / New", Where::TVSHOWS);
  h.Open("movies");
  p.Open();
  const Strings first{continues, newFilms, newEpisodes, shortcuts};
  const Strings movies{"31148", "31010", "20386", "31007", "31006", "135", "31075"};
  const auto is = [&](const Strings& section)
  {
    const auto shown = p.Lines();
    return shown.size() == first.size() + section.size() + 4 &&
           std::equal(section.begin(), section.end(), shown.begin() + static_cast<long>(first.size()));
  };
  auto with = movies;
  with.insert(with.end(), {"Recent", "Popular"});
  sections("the rows of a section, and then the user's", is(with));
  const auto line = [&](const std::string& row) -> const CFileItem&
  {
    for (const auto& item : p.lists[ID_LINES].items)
      if (item->Get("Row") == row)
        return *item;
    STOP();
  };
  sections("how they are told", line("movies.categories").Get("Kind") == "library" && line("movies.categories").Get("Section") == "342" &&
           line("movies.sets").Get("Section").empty() && line("movies.sets").label2 == "14022" && p.Line("Recent").Get("Section").empty() &&
           p.Line("New").Get("Section") == "20343" && line("videos.categories").Get("Section") == "3");
  sections("none of a library that has nothing", std::ranges::none_of(p.lists[ID_LINES].items, [](const auto& item)
                                                                       { return item->Get("Row").starts_with("tvshows."); }));
  sections("it is not written for having been looked at", SectionSetting().empty());

  // Up, past those of the section
  const auto pins = Saved();
  p.Press("Recent", {{"116"}});
  for (int i = 0; i < 4; ++i)
    p.Key(ACTION_MOVE_UP);
  sections("the user's under the new ones", is({"31148", "31010", "20386", "Recent", "31007", "31006", "135", "31075", "Popular"}) &&
           p.Focused() == "Recent" && p.Line("Recent").Get("Moving") == "yes");
  const auto order = "v1:movies=categories,inprogress,recentlyadded," + Key(recent) + ",unwatched,random,genres,sets," + Key(popular);
  sections("as it is kept", SectionSetting() == order && Saved() == pins);
  for (int i = 0; i < 4; ++i)
    p.Key(ACTION_MOVE_UP);
  sections("to the top, and no further", is({"Recent", "31148", "31010", "20386", "31007", "31006", "135", "31075", "Popular"}) && p.Focused() == "Recent");
  for (int i = 0; i < 3; ++i)
    p.Key(ACTION_MOVE_DOWN);
  p.Key(ACTION_SELECT_ITEM);
  sections("and back", SectionSetting() == order);

  // One of the section
  p.Press("31075", {{"116"}});
  p.Key(ACTION_MOVE_UP);
  sections("one of the section", dialog.entries == Strings{"116", "1210"} &&
           is({"31148", "31010", "20386", "Recent", "31007", "31006", "31075", "135", "Popular"}));
  p.Key(ACTION_MOVE_DOWN);
  p.Key(ACTION_MOVE_DOWN);
  p.Key(ACTION_MOVE_DOWN);
  const auto last = SectionSetting();
  sections("not into another section", p.Lines()[first.size() + 8] == "31075" && p.Lines()[first.size() + 9] == "New");
  p.Key(ACTION_MOVE_DOWN);
  sections("nothing is written then", SectionSetting() == last);
  p.Key(ACTION_MOVE_UP);
  p.Key(ACTION_NAV_BACK);
  sections("the order of before", SectionSetting() == order);

  // Away with one, which keeps its place
  p.Press("31007", {{"1210"}});
  sections("off Home", flags["home_no_movies_unwatched_widget"] && is({"31148", "31010", "20386", "Recent", "31006", "135", "31075", "Popular"}) &&
           p.Focused() == "31006" && SectionSetting() == order);
  p.Press("Recent", {{"116"}});
  p.Key(ACTION_MOVE_DOWN);
  p.Key(ACTION_SELECT_ITEM);
  sections("past one that is not there", is({"31148", "31010", "20386", "31006", "Recent", "135", "31075", "Popular"}));
  p.Press("Recent", {{"116"}});
  p.Key(ACTION_MOVE_UP);
  p.Key(ACTION_SELECT_ITEM);
  p.Click(28301);
  const auto offers = p.Lines();
  sections("and offered again, after those of the first page", p.Get("Page") == "addons" && p.Get("Text") == "67617" &&
           line("movies.unwatched").Get("Section") == "342" && line("movies.unwatched").Get("Kind") == "library" &&
           std::ranges::count(offers, "31007") == 1 && std::ranges::count(offers, "31006") == 0);
  p.Press("31007");
  sections("where it was", p.Get("Page") == "rows" && !flags["home_no_movies_unwatched_widget"] && p.Focused() == "31007" &&
           is({"31148", "31010", "20386", "Recent", "31007", "31006", "135", "31075", "Popular"}) && SectionSetting() == order);

  // Two of the user, one past the other
  p.Press("Popular", {{"116"}});
  for (int i = 0; i < 5; ++i)
    p.Key(ACTION_MOVE_UP);
  sections("one of the user past another", is({"31148", "31010", "20386", "Popular", "Recent", "31007", "31006", "135", "31075"}) &&
           Saved().find(Key(popular)) < Saved().find(Key(recent)));
  p.Key(ACTION_SELECT_ITEM);
  p.Press("Popular", {{"1210"}});
  sections("one of the user is gone", is({"31148", "31010", "20386", "Recent", "31007", "31006", "135", "31075"}) && p.Focused() == "Recent");
  p.Press("Recent", {{"65971"}, {"20343"}});
  sections("in another section, after the last one of the user", p.Lines().size() == first.size() + 7 + 5 && p.Focused() == "Recent" &&
           p.Lines()[first.size() + 7] == "New" && p.Lines()[first.size() + 8] == "Recent");

  // Those of the videos are always there.
  p.lists[ID_LINES].selected = static_cast<int>(p.Lines().size()) - 1;
  p.Click(ID_LINES, {{"116"}});
  p.Key(ACTION_MOVE_UP);
  sections("one of the videos", dialog.entries == Strings{"116"} && SectionSetting().ends_with("videos=categories,playlists,sources"));
  p.Key(ACTION_MOVE_DOWN);
  p.Key(ACTION_SELECT_ITEM);
  sections("and back", SectionSetting().find("videos") == std::string::npos);
  p.OnDeinitWindow(WINDOW_HOME);

  // Nobody else's change is lost: with the menu open it is read again before the row moves, and with the
  // row moving nothing is written over it.
  p.Open();
  p.Press("31148", {{"116", [] { SectionSetting() = "v1:movies=sets,categories"; }}});
  p.Key(ACTION_MOVE_UP);
  sections("from the order of somebody else", SectionSetting() ==
           "v1:movies=categories,sets,inprogress,recentlyadded,unwatched,random,genres");
  SectionSetting() = "v1:movies=genres,categories";
  p.Key(ACTION_MOVE_DOWN);
  sections("not over the change of somebody else", SectionSetting() == "v1:movies=genres,categories");
  p.Key(ACTION_SELECT_ITEM);
  p.OnDeinitWindow(WINDOW_HOME);

  // The page of before 3.1 has sections too.
  SectionSetting().clear();
  flags["hades_classic_home"] = true;
  Saved().clear();
  p.Open();
  sections("without any of the user", p.Get("Page") == "rows" && p.Lines() == Strings{"31148", "31010", "20386", "31007", "31006", "135", "31075",
                                                                                     "31148", "20094", "136"});
  p.OnDeinitWindow(WINDOW_HOME);
  flags["HomeMenuNoMovieButton"] = true;
  p.Open();
  sections("none of a section that is not in the menu", p.Get("Page") == "addons" &&
           std::ranges::none_of(p.lists[ID_LINES].items, [](const auto& item) { return item->Get("Kind") == "library"; }));
  p.OnDeinitWindow(WINDOW_HOME);
  flags["HomeMenuNoMovieButton"] = false;
  windows.library.clear();
  p.Open();
  sections("without a library there is nothing to put in order", p.Get("Page") == "addons");
  p.OnDeinitWindow(WINDOW_HOME);
}

// And Home with it
void SectionsOnHome()
{
  FirstPage h;
  Chooser p(h);
  auto& flags = state.gui.skin->flags;
  windows.library = {LIBRARY_HAS_MOVIES, LIBRARY_HAS_TVSHOWS};
  h.Row(recent, "Alpha / Recent", Where::MOVIES);
  h.Row(popular, "Alpha / Popular", Where::MOVIES);
  h.Open("movies");
  sections("as it comes the file is not touched", h.Loaded().empty() && h.loads == 1 && h.Prop("movies.Headed").empty());
  h.Trip();
  sections("nor read again", h.loads == 1);

  const auto change = [&](const std::string& setting)
  {
    h.Leave(WINDOW_HADES_ROWS);
    SectionSetting() = setting;
    h.Back();
    h.Frame();
    h.Frame(500ms);
  };
  change("v1:movies=categories," + Key(popular) + ",inprogress," + Key(recent) + ",recentlyadded,unwatched,random,genres,sets");
  // (two places to spare, which go after the last one of the user)
  sections("the file is read again, in that order", h.loads == 2 && h.Loaded() == KODI::HOME::Order{{"movies",
           {"categories", "1", "inprogress", "2", "3", "4", "recentlyadded", "unwatched", "random", "genres", "sets"}}});
  sections("and each row in its place", h.Prop("movies.1.Label") == "Popular" && h.Prop("movies.2.Label") == "Recent" && h.Prop("movies.Headed").empty());
  h.Trip();
  sections("once", h.loads == 2);

  // Two of the user change places: the file is as good as it was.
  change("v1:movies=categories," + Key(recent) + ",inprogress," + Key(popular) + ",recentlyadded,unwatched,random,genres,sets");
  sections("another in the same place", h.loads == 2 && h.Prop("movies.1.Label") == "Recent" && h.Prop("movies.2.Label") == "Popular");

  // The categories have a title where they are not the first.
  change("v1:movies=" + Key(recent) + ",categories,inprogress," + Key(popular) + ",recentlyadded,unwatched,random,genres,sets");
  sections("something before the categories", h.loads == 3 && h.Prop("movies.Headed") == "1" && h.Prop("tvshows.Headed").empty());
  const auto starts = [&]
  {
    h.focused = 9000;
    p.Open();
    const auto& at = *p.lists[ID_LINES].items[p.lists[ID_LINES].selected];
    auto name = at.Get("Row") + "/" + at.label;
    p.OnDeinitWindow(WINDOW_HOME);
    windows.active = WINDOW_HOME;
    return name;
  };
  sections("the page opens at the first row of what the menu is at", starts() == "/Recent");
  change("v1:movies=inprogress,categories,recentlyadded,unwatched,random,genres,sets");
  sections("another of the section", h.Prop("movies.Headed") == "1" && starts() == "movies.inprogress/31010");
  flags["home_no_movies_inprogress_widget"] = true;
  h.Trip(WINDOW_SKIN_SETTINGS);
  sections("one that is not there is before nothing", h.Prop("movies.Headed").empty() && starts() == "movies.categories/31148");
  flags["home_no_movies_inprogress_widget"] = false;

  // One less, on Home itself
  change("v1:movies=categories," + Key(popular) + ",inprogress," + Key(recent) + ",recentlyadded,unwatched,random,genres,sets");
  const int loads = h.loads;
  h.Edit([](Config& config) { config.pins.Remove(config.pins.Find(Key(popular))); return true; });
  h.Frame();
  h.Frame(500ms);
  sections("one less, and the other stays where it was", h.loads == loads + 1 && h.Prop("movies.1.Label") == "Recent" &&
           h.Loaded().at("movies") == Strings{"categories", "inprogress", "1", "2", "3", "4", "recentlyadded", "unwatched", "random", "genres", "sets"});

  change({});
  sections("as it came", h.Loaded().empty() && h.Prop("movies.Headed").empty());

  // Also for somebody with no row of an add-on, and with the page of before 3.1
  Saved().clear();
  flags["hades_classic_home"] = true;
  change("v1:tvshows=studios,categories,inprogress,recentlyaddedepisodes,unwatched,genres");
  sections("without any of the user", h.Loaded() == KODI::HOME::Order{{"tvshows",
           {"studios", "categories", "inprogress", "recentlyaddedepisodes", "unwatched", "genres"}}} && h.Prop("tvshows.Headed") == "1");
  change({});
  sections("and back", h.Loaded().empty() && h.Prop("tvshows.Headed").empty());
  flags["hades_classic_home"] = false;

  // Another profile, whose order is its own
  change("v1:movies=sets,categories,inprogress,recentlyadded,unwatched,random,genres");
  sections("one profile", !h.Loaded().empty());
  h.Leave(WINDOW_SETTINGS_MENU);
  state.profile.id = 19;
  h.Back();
  h.Frame();
  sections("and another", h.Loaded().empty() && h.Prop("movies.Headed").empty());
  state.profile.id = 7;
}
} // namespace

int main()
{
  Kinds();
  Copies();
  WhenAsked();
  WhatIsSeen();
  Away();
  KeepFocus();
  RefreshedRows();
  Choose();
  Held();
  ReadAgain();
  Places();
  Groups();
  First();
  FirstRowsChosen();
  DaysOfRow();
  ShapesOfRows();
  OwnRows();
  OwnTree();
  SectionOrder();
  SectionsChosen();
  SectionsOnHome();
  int failed = 0;
  std::printf("Home row failures:");
  for (const auto& [name, checks] : std::initializer_list<std::pair<const char*, const Checks&>>{
           {"kinds", kinds}, {"copies", copies}, {"asking", asking}, {"answers", answers}, {"away", away},
           {"focus", focus}, {"chooser", chooser}, {"places", places}, {"first", first}, {"chosen", chosen}, {"shape", shape}, {"own", own}, {"sections", sections}})
  {
    std::printf(" %s %d/%d", name, checks.failed, checks.total);
    failed += checks.failed;
  }
  std::printf("\n");
  return failed != 0;
}
