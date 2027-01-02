// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The first page of Home, the search of Hades and what both keep. The rows of the sections and the page
// where they are chosen are in home_rows.cpp.
#include "home_services.h"

namespace
{
Checks editor, profiles, availability, searches, focus, returns, notes, words, browse, rows, page, recent, place, own;

Checks order;

void MenuOrderAndFocus()
{
  Home h;
  const auto original = MenuOrder{}.Ids();
  auto& bar = h.menu;
  bar.id = 9000;
  for (const auto id : original)
  {
    auto item = std::make_shared<CFileItem>(std::string{id});
    item->SetProperty("id", std::string{id});
    bar.categories.m_items.push_back(item);
  }
  const auto unmodified = bar.categories.m_items;
  const auto current = [&] { return bar.items.at(bar.selected)->Get("id"); };
  const auto select = [&](const auto& id)
  {
    const auto it = std::ranges::find_if(bar.items, [&](const auto& item) { return item->Get("id") == id; });
    if (it == bar.items.end())
      STOP();
    bar.selected = static_cast<int>(it - bar.items.begin());
  };
  auto& setting = state.gui.skin->values["hades.home.order.7"];
  bar.hidden = {"own1", "own2", "own3", "disc", "folder1", "folder2", "folder3", "folder4"};
  h.Init(WINDOW_INVALID, WINDOW_INVALID);
  order("unchanged at startup", current() == "hades" && bar.categories.m_items == unmodified && trace.Quiet());
  auto bad = original;
  bad.back() = bad[1];
  order("a repeated entry changes nothing", !bar.categories.Reorder(bad) && bar.categories.m_items == unmodified);
  bad.pop_back();
  order("a missing entry changes nothing", !bar.categories.Reorder(bad) && bar.categories.m_items == unmodified);
  h.Act("order");
  order("settings only", dialog.history.empty());
  select("tvshows");
  h.Leave(WINDOW_SKIN_SETTINGS);
  g_passwordManager.allowEdit = false;
  h.Act("order");
  g_passwordManager.allowEdit = true;
  order("settings lock", dialog.history.empty());
  h.Act("order", {{""}});
  h.Act("order", {{"342"}, {""}});
  h.Act("order", {{"342"}, {"66025, 20343"}});
  order("cancel and keep the same position", !trace.writes && setting.empty());
  h.Act("order", {{"342"}, {"66027", [] { ++state.profile.id; }}});
  state.profile.id = 7;
  h.Act("order", {{"342"}, {"66027", [] { windows.switching = true; }}});
  windows.switching = false;
  h.Act("order", {{"342"}, {"66027", [] { windows.active = WINDOW_HOME; }}});
  windows.active = WINDOW_SKIN_SETTINGS;
  order("the profile or window changed", !trace.writes && setting.empty());
  h.Act("order", {{"342"}, {"66027", [&] { setting = "changed"; }}});
  order("a concurrent edit wins", !trace.writes && setting == "changed");
  setting.clear();
  h.Act("order", {{"342"}, {"66027"}});
  auto moved = setting;
  h.Back();
  order("the category survives a move", !moved.empty() && bar.selected == 1 && current() == "tvshows" &&
        bar.items.back() == unmodified.at(1) && bar.items.front() == unmodified.front());
  h.Leave(WINDOW_SKIN_SETTINGS);
  h.Back();
  order("an unchanged menu is not sorted again", bar.orderUpdates == 1 && current() == "tvshows");
  h.Leave(WINDOW_SKIN_SETTINGS);
  h.Act("order", {{"66028"}, {"222"}});
  order("cancel reset", setting == moved && trace.writes == 1);
  h.Act("order", {{"66028"}, {"66028"}});
  h.Back();
  order("restore", setting.empty() && current() == "tvshows" && bar.categories.m_items == unmodified);
  h.Leave(WINDOW_SKIN_SETTINGS);
  bar.hidden.insert("movies");
  state.gui.skin->flags["HomeMenuNoMovieButton"] = true;
  h.Act("order", {{"66029, 342"}, {"66027"}});
  h.Back();
  order("keep the hidden entry", bar.selected == 1 && current() == "tvshows" && setting == moved);
  h.Leave(WINDOW_SKIN_SETTINGS);
  bar.hidden.insert("tvshows");
  h.Back();
  order("the selected category was hidden", current() == "music");
  h.Leave(WINDOW_SKIN_SETTINGS);
  bar.hidden.erase("movies");
  bar.hidden.erase("tvshows");
  state.gui.skin->flags["HomeMenuNoMovieButton"] = false;
  h.Back();
  order("show it again without stealing focus", bar.items.back() == unmodified.at(1) && current() == "music");
  h.Leave(WINDOW_SKIN_SETTINGS);
  state.profile.id = 19;
  h.Back();
  order("a separate order and focus per profile", current() == "hades" && bar.categories.m_items == unmodified);
  h.Leave(WINDOW_SKIN_SETTINGS);
  state.profile.id = 7;
  h.Back();
  order("the order survives", bar.items.back() == unmodified.at(1) && setting == moved && Saved().empty() &&
        trace.Quiet());
  h.Leave(WINDOW_SKIN_SETTINGS);
  h.Add(alpha, Where::OWN);
  h.Add(mixed, Where::OWN);
  bar.hidden.erase("own1");
  bar.hidden.erase("own2");
  h.Back();
  select("own2");
  bar.hidden.insert("own2");
  h.Remove(alpha);
  order("the same add-on after reassignment", current() == "own1" && h.Prop("own1.Label") == "Mix" &&
        bar.items.at(bar.selected)->GetLabel() == "Mix");
  bar.hidden.insert("own1");
  h.Remove(mixed);
  order("the last add-on left", current() == "music" && trace.opened.empty());
}

void VideoFolderTabs()
{
  Home h;
  const std::string local{"/media/Downloads, (2026) & more/"};
  const std::string remote{"smb://example.invalid/Foreign films/"};
  const std::string label{"Cine, acción & más"};
  h.menu.id = 9000;
  for (const auto id : MenuOrder{}.Ids())
  {
    auto item = std::make_shared<CFileItem>(std::string{id});
    item->SetProperty("id", std::string{id});
    h.menu.categories.m_items.push_back(item);
  }
  shares.shares = {{local, false, "Downloads"},
                   {remote, false, "NAS"},
                   {"nfs://example.invalid/Concerts/", false, "Concerts"},
                   {"/media/Animation/", false, "Animation"},
                   {"/media/Locked/", true, "Locked"},
                   {"smb://user@example.invalid/Movies/", false, "Credentials"},
                   {"smb://example.invalid/Movies/?query=1", false, "Query"},
                   {"nfs://example.invalid/", false, "Missing share"},
                   {"http://example.invalid/Files/", false, "Web"},
                   {"plugin://plugin.video.alpha/", false, "Add-on"},
                   {"special://profile/", false, "Profile"},
                   {"relative/", false, "Relative"},
                   {"/media/../hidden/", false, "Parent"},
                   {"/media/Control\r/", false, "Control"},
                   {"SCRIPT://script.alpha/", false, "Script"},
                   {"videodb://movies/", false, "Library"},
                   {"multipath://%2fmedia%2fa%2f/smb%3a%2f%2fexample.invalid%2fb%2f/", false, "Two folders"},
                   {"davs://user:word@example.invalid/films/", false, "davs://example.invalid/" + std::string(130, 'b') + "/Films at home/"},
                   {"sftp://example.invalid/x/", false, std::string(119, 'a') + "\u00f1o"},
                   {"upnp://a-server/1/", false, "://"}};
  auto& first = state.gui.skin->values["hades.home.folder1.7"];
  h.Init(WINDOW_INVALID, WINDOW_INVALID);
  h.Act("folders");
  h.Act("folder1");
  order("no folder configured", first.empty() && trace.Quiet() && dialog.history.empty() &&
                                h.Prop("folder1.Label").empty());
  h.Leave(WINDOW_SKIN_SETTINGS);
  g_passwordManager.allowEdit = false;
  h.Act("folders");
  g_passwordManager.allowEdit = true;
  order("folder editor needs the settings lock", !trace.writes && dialog.history.empty());
  h.Act("folders", {{"66031"}, {""}});
  // (a source of the user is theirs to open, whatever kind of server it is on)
  Strings every{"Downloads",     "NAS", "Concerts", "Animation",   "Credentials",   "Query",
                "Missing share", "Web", "Profile",  "Two folders", "Films at home", std::string(119, 'a'), "3"};
  order("video sources only", dialog.history.back() == every);
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"", false}});
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"   "}});
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"[B]Bold[/B]"}});
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"$INFO[Player.Title]"}});
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"One\nTwo"}});
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{std::string(121, 'X')}});
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"Mine", true, [] { ++state.profile.id; }}});
  state.profile.id = 7;
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"Mine", true, [] { shares.shares[0].locked = true; }}});
  shares.shares[0].locked = false;
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"Mine", true, [&] { first = "changed"; }}});
  order("reject invalid names and interrupted selection", !trace.writes && first == "changed");
  first.clear();
  h.Act("folders", {{"66031"}, {"Downloads"}}, {{"  " + label + "  "}});
  order("alias with punctuation and no path", trace.writes == 1 && first == "v1:" + Key(local) + label &&
                                             first.find(local) == std::string::npos);
  h.Act("folders", {{"66031"}, {"NAS"}}, {{label}});
  order("no duplicate names or sources", trace.writes == 1 &&
                                         dialog.history.back() == Strings(every.begin() + 1, every.end()));
  h.Act("folders", {{"66031"}, {"NAS"}}, {{"Foreign films"}});
  h.Act("folders", {{"66031"}, {"Concerts"}}, {{"Music"}});
  h.Act("folders", {{"66031"}, {"Animation"}}, {{"Animation"}});
  h.Act("folders", {{""}});
  order("four named tabs and no empty slot", trace.writes == 4 &&
        dialog.history.back() == Strings{label, "Foreign films", "Music", "Animation"});
  h.Act("folder1");
  h.Back();
  order("Home does not open a source or query an add-on", trace.Quiet() &&
            h.Prop("folder1.Label") == label && h.Prop("folder2.Label") == "Foreign films" &&
            h.Prop("folder3.Label") == "Music" && h.Prop("folder4.Label") == "Animation" &&
            h.Prop("folder1.Path").empty());
  h.Act("folder1");
  order("one literal folder argument and return", WentTo(local));
  trace.opened.clear();
  h.Act("folder2");
  order("network source", WentTo(remote));
  trace.opened.clear();
  h.Act("folder0");
  h.Act("folder5");
  h.Act("folder1,return");
  state.profile.id = 8;
  h.Act("folder1");
  h.Pass();
  order("no stale label or access after profile change", trace.opened.empty() &&
                                                        h.Prop("folder1.Label").empty());
  h.Leave(WINDOW_SKIN_SETTINGS);
  h.Back();
  order("another profile has no folders", h.Prop("folder1.Label").empty());
  h.Leave(WINDOW_SKIN_SETTINGS);
  state.profile.id = 7;
  h.Act("folders", {{label}, {"66035"}}, {{"Downloads"}});
  h.Act("order", {{"Downloads"}, {"66025, 342"}});
  h.Back();
  const auto& setting = state.gui.skin->values["hades.home.order.7"];
  order("renamed and moved before movies", h.Prop("folder1.Label") == "Downloads" &&
        MenuOrder::Read(setting).Ids()[1] == "folder1");
  order("a rename refreshes the visible tab immediately", h.menu.items.at(1)->GetLabel() == "Downloads");
  const auto saved = first;
  first = "v1:" + Key(remote) + "Downloads";
  h.Act("folder1");
  order("a matching label cannot redirect an old tab", trace.opened.empty());
  first = saved;
  shares.shares[0].locked = true;
  h.Act("folder1");
  h.Notify(GUI_MSG_UPDATE_SOURCES);
  order("a newly locked source is not opened or shown", trace.opened.empty() &&
                                                        h.Prop("folder1.Label").empty());
  shares.shares[0].locked = false;
  h.Notify(GUI_MSG_UPDATE_SOURCES);
  order("the same source returns on unlock", h.Prop("folder1.Label") == "Downloads");
  shares.shares[0].strPath = "/media/Other/";
  h.Leave(WINDOW_SKIN_SETTINGS);
  h.Back();
  h.Act("folder1");
  order("no retargeting on source replacement", trace.opened.empty() && h.Prop("folder1.Label").empty());
  h.Leave(WINDOW_SKIN_SETTINGS);
  h.Act("folders", {{"66037"}, {"66036"}, {"222"}});
  order("cancel removal", !first.empty());
  h.Act("folders", {{"66037"}, {"66036"}, {"66036"}});
  h.Act("folders", {{"Foreign films"}, {"66036"}, {"66036"}});
  h.Back();
  order("remove live and missing entries without deleting sources",
        first.empty() && h.Prop("folder1.Label").empty() && h.Prop("folder2.Label").empty() &&
        h.Prop("folder3.Label") == "Music" && shares.shares[1].strPath == remote);

  h.Leave(WINDOW_SKIN_SETTINGS);
  first = "v1:" + Key(remote) + "\nname";
  h.Back();
  h.Act("folder1");
  order("invalid setting does not grant access", trace.opened.empty() && h.Prop("folder1.Label").empty());
  state.profile.files = true;
  h.Act("folder3");
  h.Pass();
  order("profile lock clears all remaining labels", trace.opened.empty() &&
        h.Prop("folder3.Label").empty() && h.Prop("folder4.Label").empty());
}

void Configure()
{
  Home h;
  auto& favourites = state.favourites;
  favourites.saved.push_back(nullptr);
  favourites.Add("Again", folder);
  favourites.Add("Root", alpha);
  for (const auto* action : {"invalid", "script", "play", "music"})
    favourites.Add("Rejected", alpha + action, action);
  for (const auto* path : {"plugin://plugin.audio/find", "plugin://gone/find", "file:///test",
                           "plugin://user@plugin.video.alpha/f", "plugin://plugin.video.alpha:8/f",
                           "plugin://plugin.video.alpha/f|opt", "plugin://plugin.video.alpha/\r\n"})
    favourites.Add("Rejected", path);
  h.OnInitWindow();
  for (const auto* action : {"next", "previous", "open", "back", "clear", "unknown"})
    h.Act(action);
  editor("unconfigured Home", trace.Quiet() && dialog.history.empty() && h.Prop("Count").empty());

  const auto sources = Sources({});
  Strings labels;
  for (const auto& source : sources)
    labels.push_back(source.label);
  editor("eligible folders only", labels == Strings{"Alpha", "Alpha / Find", "Alpha / Fire", "Mix"});
  trace = {};
  h.Add(folder, Where::ROW);
  h.Add(mixed, Where::SHORTCUT);
  const auto saved = Pins::Parse(Saved());
  editor("ordered private references", saved && saved->Count() == 2 &&
         (*saved)[0].where == Where::ROW && (*saved)[0].key == Key(folder) &&
         (*saved)[1].where == Where::SHORTCUT && (*saved)[1].key == Key(mixed) &&
         Saved().find("plugin") == std::string::npos && Saved().find("Alpha") == std::string::npos &&
         XFILE::CFile::disk.empty());
  editor("wait for user", trace.writes == 2 && !trace.attached && trace.opened.empty() &&
         h.Prop("Count") == "2" && h.Prop("Label").empty());
  h.Act("next");
  editor("folder row", h.Listing(folder) && h.Prop("Type") == "row" &&
         h.Prop("Label") == "Alpha / Find" && h.Prop("Icon") == "special://skin/icon.png");
  h.Act("open");
  editor("literal URL", WentTo(folder));
  h.Edit([](Config& config) { return config.pins.Swap(0, 1); });
  editor("what is on screen stays when it is moved", h.Prop("Index") == "2" && h.Listing(folder));
  h.Edit([](Config& config) { return config.pins.Swap(0, 1); });
  editor("and back", h.Prop("Index") == "1" && h.Listing(folder));
  h.Add(folder, Where::SHORTCUT);
  h.Act("clear");
  h.Act("previous");
  editor("row to shortcut", !h.row.provider && h.Prop("Type") == "shortcut" &&
         h.Prop("Label") == "Alpha / Find");
  h.Remove(folder);
  editor("what is on screen is taken off", !h.row.provider && h.Prop("Label").empty() &&
         h.Prop("Index").empty() && h.Prop("Count") == "1");
  h.Act("next");
  trace.opened.clear();
  h.Act("open");
  editor("multi-content video root", WentTo(mixed) && h.Prop("Icon").empty());
  h.Remove(mixed);
  editor("remove last", Saved().empty() && h.Prop("Count").empty() && h.Prop("Label").empty());

  // A folder of a section of Home is not on its first page.
  h.Add(folder, Where::MOVIES);
  editor("not of the first page", h.Prop("Count").empty());
  h.Act("next");
  editor("nor to go to from there", trace.opened.size() == 1 && h.Prop("Index").empty() && !h.row.provider);

  // The page where they are chosen opens from Home and from the settings of the skin.
  trace.opened.clear();
  CGUIWindowHadesRows chooser;
  windows.editor = &chooser;
  h.Act("edit");
  h.Act("add");
  editor("the page of the rows", trace.opened == std::vector<std::pair<int, Strings>>{
         {WINDOW_HADES_ROWS, {}}, {WINDOW_HADES_ROWS, {}}});
  g_passwordManager.allowEdit = false;
  h.Act("edit");
  g_passwordManager.allowEdit = true;
  state.gui.skin->rows = false;
  h.Act("edit");
  state.gui.skin->rows = true;
  editor("not behind the lock of the settings, nor in a skin that has no such page", trace.opened.size() == 2);
}

void Profiles()
{
  {
    Home h;
    h.OnInitWindow();
    h.Add(alpha, Where::ROW);
    const auto old = Saved();
    h.Act("next");
    h.OnDeinitWindow(WINDOW_SKIN_SETTINGS);
    profiles("retired at exit", !h.row.provider && h.Prop("Label").empty() && h.Prop("Count").empty());
    state.profile.id = 19;
    windows.active = WINDOW_SKIN_SETTINGS;
    h.Act("next");
    h.Add(folder, Where::SEARCH);
    profiles("settings editor", !Saved(19).empty() && Saved() == old && Saved(19) != old &&
             h.Prop("Count").empty() && !h.row.provider);
    windows.active = WINDOW_HOME;
    trace = {};
    h.OnInitWindow();
    profiles("new profile lazy", trace.Quiet() && h.Prop("Search") == "1");
    h.Act("next");
    profiles("new profile data", h.Prop("Label") == "Alpha / Find" && !h.row.provider);
    state.profile.id = 7;
    h.Act("open");
    h.FrameMove();
    profiles("old selection withdrawn", trace.opened.empty() && h.Prop("Label").empty() &&
             h.Prop("Icon").empty() && h.Prop("Search").empty());
    h.Notify(GUI_MSG_WINDOW_RESET);
    h.Act("next");
    profiles("original restored", h.Listing(alpha) && h.Prop("Search").empty());
    windows.active = WINDOW_MUSIC_NAV;
    h.Notify(GUI_MSG_WINDOW_RESET);
    profiles("inactive reset", !h.row.provider && h.Prop("Count").empty());
  }
  // A dialog can outlive what it was opened for.
  for (auto close : std::array<std::function<void()>, 6>{
           [] { ++state.profile.id; }, [] { windows.switching = true; },
           [] { windows.active = WINDOW_MUSIC_NAV; }, [] { state.profile.files = true; },
           [] { Saved() = "changed"; }, [] { Saved() = "v1:s" + Key(mixed); }})
  {
    Home h;
    h.OnInitWindow();
    dialog.plan = {{"10000 / 66007", close}};
    TogglePlace(Item(trending, "Trending"), alpha, Place::HOME);
    profiles("modal context changed", !trace.writes && trace.opened.empty() && trace.notices.empty());
  }
  for (auto lock : std::array<std::function<void()>, 5>{
           [] { state.profile.video = true; }, [] { state.profile.files = true; },
           [] { state.profile.addons = true; }, [] { state.gui.skin->id = "skin.estuary"; },
           [] { windows.switching = true; }})
  {
    Home h;
    lock();
    h.OnInitWindow();
    h.Act("edit");
    h.Act("next");
    h.Act("search");
    profiles("inactive or locked", trace.Quiet() && !trace.reads && !trace.writes);
  }
  Home h;
  h.OnInitWindow();
  h.Add(alpha, Where::ROW);
  state.processThread = false;
  h.Act("next");
  profiles("only on the thread of the interface", !trace.attached && h.Prop("Index").empty());
  state.processThread = true;
}

void Availability()
{
  const auto labels = []
  {
    Strings all;
    for (const auto& source : Sources({}))
      all.push_back(source.label);
    return all;
  };
  {
    Home h;
    shares.shares.push_back({alpha + "find", true});
    availability("exact folder lock", labels() == Strings{"Alpha", "Alpha / Fire", "Mix"});
    availability("query excluded", std::ranges::find(trace.matched, alpha + "find") != trace.matched.end() &&
                 std::ranges::none_of(trace.matched, [](const auto& path)
                 {
                   return path.find('?') != std::string::npos;
                 }));
    shares.shares = {{alpha, true}};
    availability("root lock", labels() == Strings{"Mix"});
    shares.available = false;
    availability("no source list", labels().empty());
    g_passwordManager.master = true;
    availability("master access", labels().size() == 4 && h.Add(alpha, Where::ROW));
  }
  {
    // What is chosen can go while its place is asked for.
    Home h;
    h.OnInitWindow();
    dialog.plan = {{"10000 / 66007", [] { state.extensions.installed.clear(); }}};
    TogglePlace(Item(trending, "Trending"), alpha, Place::HOME);
    availability("removed before add", trace.writes == 0 && Saved().empty());
    state.extensions.Install("plugin.video.alpha", "Alpha", "", true, false);
    dialog.plan = {{"10000 / 66007", [] { shares.shares = {{alpha + "list", true}}; }}};
    TogglePlace(Item(trending, "Trending"), alpha, Place::HOME);
    availability("locked before add", trace.writes == 0 && Saved().empty());
  }
  {
    Home h;
    h.OnInitWindow();
    h.Add(alpha, Where::ROW);
    h.Add(mixed, Where::SHORTCUT);
    state.extensions.installed.erase(state.extensions.installed.begin());
    h.Act("next");
    h.Act("open");
    availability("missing source", !trace.attached && trace.opened.empty() &&
                 h.Prop("Label") == "10005" && h.Prop("Type").empty());
    h.Edit([](Config& config) { return config.pins.Swap(0, 1); });
    availability("move missing source", h.Prop("Index") == "2");
    h.Remove(alpha);
    availability("remove missing source", h.Prop("Label").empty() && h.Prop("Count") == "1");
  }

  Home h;
  h.OnInitWindow();
  h.Add(folder, Where::ROW);
  for (const auto& publish : std::array<std::function<void()>, 4>{
           [] { state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.alpha")); },
           [] { state.extensions.events.Publish(ADDON::AddonEvents::ReInstalled("plugin.video.alpha")); },
           [] { state.extensions.events.Publish(ADDON::AddonEvents::UnInstalled("plugin.video.alpha")); },
           [] { state.favourites.events.Publish({}); }})
  {
    h.Act("next");
    state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.mix"));
    // Kodi sends this for each visit to the add-on.
    state.extensions.events.Publish(ADDON::AddonEvents::MetadataChanged("plugin.video.alpha"));
    h.FrameMove();
    availability("other source ignored", h.Listing(folder));
    publish();
    h.Act("open");
    availability("no inline UI change", h.Listing(folder) && trace.opened.empty());
    h.FrameMove();
    availability("retire on GUI thread", !h.row.provider && h.Prop("Label").empty() &&
                 state.extensions.events.handlers.empty() && state.favourites.events.handlers.empty());
  }
  h.Act("next");
  shares.shares = {{alpha + "find", true}};
  h.Act("open");
  h.Notify(GUI_MSG_UPDATE_SOURCES);
  availability("recheck and retire on lock", trace.opened.empty() && !h.row.provider &&
               h.Prop("Label").empty() && h.Prop("Count") == "1");
}

void Search()
{
  {
    Home h;
    h.OnInitWindow();
    h.Add(folder, Where::SHORTCUT);
    trace = {};
    h.Act("search", {{""}});
    searches("nothing to search in, and no page for it", dialog.entries == Strings{"10005"} &&
             trace.opened.empty() && h.Prop("Search").empty());
    h.Add(folder, Where::SEARCH);
    dialog.history.clear();
    h.Act("search", {}, {{"matrix", false}});
    h.Act("search", {}, {{"  "}});
    searches("no words, no search", trace.opened.empty());
    h.Act("search", {}, {{" matrix "}});
    searches("one favourite", WentTo(folder, true) && dialog.history.empty() &&
             h.Prop("Search") == "1" && !trace.attached && !trace.scripts);
    h.Add(another, Where::SEARCH);
    trace.opened.clear();
    h.Act("search", {{""}}, {{"x"}});
    searches("chooser cancellation", dialog.entries == Strings{"Alpha / Find", "Alpha / Fire"} &&
             trace.opened.empty());
    h.Act("search", {{"Alpha / Fire"}}, {{"x"}});
    searches("two favourites", WentTo(another, true) && !trace.attached);
    trace.opened.clear();
    h.Act("search", {{"Alpha / Find", [] { state.favourites.saved.clear(); }}}, {{"x"}});
    searches("withdrawn in chooser", trace.opened.empty());
    h.Act("search", {{""}});
    searches("missing search", dialog.entries == Strings{"10005"} && trace.opened.empty());
  }
  for (auto change : std::array<std::function<void()>, 4>{
           [] { ++state.profile.id; }, [] { Saved().clear(); },
           [] { shares.shares = {{alpha + "find", true}}; },
           [] { state.extensions.installed.clear(); }})
  {
    Home h;
    h.OnInitWindow();
    h.Add(folder, Where::SEARCH);
    h.Add(another, Where::SEARCH);
    h.Act("search", {{"Alpha / Find", change}}, {{"x"}});
    searches("changed search destination", !trace.attached && trace.opened.empty());
  }
  Home h;
  Saved() = "v1:q" + Key(alpha);
  h.OnInitWindow();
  h.Act("search", {{""}});
  searches("never infer a search URL", dialog.entries == Strings{"10005"} && trace.opened.empty());
}

void RestoreFocus()
{
  Home h;
  h.OnInitWindow();
  h.Add(alpha, Where::ROW);
  h.visible.clear();
  h.Act("next");
  h.FrameMove();
  h.FrameMove();
  focus("wait for visibility", !trace.focusEvents);
  h.visible.insert(28112);
  h.FrameMove();
  focus("source focus", h.focused == 28112 && trace.focusEvents == 1);
  h.focused = 28113;
  h.row.canFocus = true;
  h.FrameMove();
  focus("preserve visible row", h.focused == 28113);
  h.row.canFocus = false;
  h.FrameMove();
  focus("recover lost row", h.focused == 28112);
  h.visible.insert(28105);
  const bool back = h.OnAction(CAction{ACTION_NAV_BACK});
  h.FrameMove();
  focus("back to shortcuts", back && !h.row.provider && h.focused == 28105);
  h.Act("previous");
  h.visible.insert(28104);
  const bool menu = h.OnAction(CAction{ACTION_PREVIOUS_MENU});
  h.FrameMove();
  focus("recent first", menu && h.focused == 28104);
  h.Act("next");
  h.visible.clear();
  h.Act("back");
  h.FrameMove();
  h.FrameMove();
  h.FrameMove();
  focus("fallback to menu", h.focused == 9000);
  h.Act("next");
  h.focused = 123;
  h.Act("clear");
  h.FrameMove();
  focus("clear without stealing focus", h.focused == 123 && !h.row.provider);
  h.Act("next");
  state.favourites.events.Publish({});
  h.FrameMove();
  focus("root ignores favourite changes", h.Listing(alpha));
  ++state.profile.id;
  const bool consumed = h.OnAction(CAction{0});
  focus("discard click during switch", consumed && !h.row.provider && trace.opened.empty());
}
const std::string shelf = "v1:r" + Key(folder);
const std::string first = alpha + "play?item=first";
const std::string second = alpha + "play?item=$VAR[Two],2";
const std::string third = alpha + "play?item=third";

void SelectCard(Home& h, const Strings& paths = {first, second, third})
{
  Saved() = shelf;
  h.OnInitWindow();
  h.Act("next");
  h.FrameMove();
  h.row.Fetch(paths);
  h.row.selected = 1;
  h.Focus(28113);
  trace = {};
}

void ResizeHome()
{
  {
    Home h;
    windows.side = 310;
    h.Init(WINDOW_INVALID, WINDOW_INVALID);
    h.Notify(GUI_MSG_WINDOW_RESIZE);
    h.Pass();
    const bool unchanged = h.ScopeSide() == 0 && !windows.dirty && h.inits == 1 &&
                           !windows.geometryReads;
    h.Leave(WINDOW_SKIN_SETTINGS);
    h.Act("scope");
    const bool offered = h.Prop("Scope") == "2.35:1";
    state.gui.skin->flags["hades_scope_home"] = true;
    h.Back();
    const bool enabled = h.ScopeSide() == 310 && windows.dirty == 1;
    h.Leave(WINDOW_SKIN_SETTINGS);
    windows.side = 336;
    h.Notify(GUI_MSG_WINDOW_RESIZE);
    const bool changed = h.Prop("Scope") == "2.40:1";
    state.gui.skin->flags["hades_scope_home"] = false;
    h.Back();
    const bool disabled = h.ScopeSide() == 0 && windows.dirty == 2;
    h.Leave(WINDOW_SKIN_SETTINGS);
    windows.side = 0;
    h.Act("scope");
    focus("opt in, out and show the switch only for supported shapes",
          unchanged && offered && enabled && changed && disabled && h.Prop("Scope").empty() &&
              trace.opened.empty() && !trace.writes);
  }
  {
    // Who chooses a wide shape in the settings is asked whether the menus use all of it.
    using namespace KODI::MESSAGING::HELPERS;
    const auto shape = [](Home& h, int chosen, bool now = true)
    {
      windows.shape = chosen;
      windows.side = !now ? 0 : chosen == 235 ? 310 : chosen == 240 ? 336 : 0;
      h.Notify(GUI_MSG_WINDOW_RESIZE);
      if (!asked.empty()) // not while all the windows are told
        STOP();
      jobs.Run();
      // what it asked, and whether the menus are wide and the windows were told
      auto& wide = state.gui.skin->flags["hades_scope_home"];
      if (std::exchange(windows.told, {}) != (wide ? std::vector<int>{GUI_MSG_WINDOW_RESIZE} : std::vector<int>{}))
        STOP();
      return std::pair(std::exchange(asked, {}), std::exchange(wide, false));
    };
    const auto nothing = std::pair(Strings{}, false);
    const Strings question{"67694 66202"};
    Home h;
    windows.shape = 235;
    h.Init(WINDOW_INVALID, WINDOW_INVALID);
    const bool home = shape(h, 240) == nothing; // from a phone
    h.Leave(WINDOW_SKIN_SETTINGS);
    const bool elsewhere = shape(h, 220) == nothing && shape(h, 240) == nothing;
    h.Back();
    h.Leave(WINDOW_SETTINGS_SYSTEM);
    answer = DialogResponse::CHOICE_NO;
    const bool no = shape(h, 235) == std::pair(question, false);
    // another size, and while the display is calibrated
    const bool again = shape(h, 235) == nothing && shape(h, 235, false) == nothing && shape(h, 235) == nothing;
    const bool none = shape(h, 0) == nothing && shape(h, 185) == nothing;
    answer = DialogResponse::CHOICE_YES;
    const bool yes = shape(h, 240) == std::pair(question, true);
    state.gui.skin->flags["hades_scope_home"] = true;
    windows.side = 310;
    windows.shape = 235;
    h.Notify(GUI_MSG_WINDOW_RESIZE);
    jobs.Run();
    const bool done = asked.empty() && windows.told.empty();
    state.gui.skin->flags["hades_scope_home"] = false;
    state.gui.skin->id = "skin.estuary"; // (whose menus have one shape)
    const bool other = shape(h, 235) == nothing && shape(h, 240) == nothing;
    state.gui.skin->id = "skin.hades";
    Home there; // its shape was there at the start
    windows.shape = 235;
    there.Init(WINDOW_INVALID, WINDOW_INVALID);
    there.Leave(WINDOW_SETTINGS_SYSTEM);
    const bool start = shape(there, 235) == nothing;
    windows.side = windows.shape = 0;
    focus("ask for the menus when a wide shape is chosen",
          home && elsewhere && no && again && none && yes && done && other && start);
  }
  {
    Home h;
    state.gui.skin->flags["hades_scope_home"] = true;
    h.Init(WINDOW_INVALID, WINDOW_INVALID);
    SelectCard(h);
    windows.side = 310;
    h.Notify(GUI_MSG_WINDOW_RESIZE);
    h.Notify(GUI_MSG_WINDOW_RESIZE);
    windows.modal = true;
    h.Pass();
    windows.modal = false;
    h.m_exclusiveMouseControl = 28113;
    h.Pass();
    h.m_exclusiveMouseControl = 0;
    focus("no reload over a modal or drag", h.inits == 1 && !windows.dirty &&
                                           h.Listing(folder) && h.focused == 28113);
    h.Pass();
    focus("one reload with the same source", windows.dirty == 1 && h.inits == 2 &&
                                            h.ScopeSide() == 310 && h.focused == 28112 &&
                                            h.Listing(folder));
    h.row.Fetch({third, first, second});
    h.Pass();
    focus("same card after the layout and list change", h.focused == 28113 &&
                                                       h.row.selected == 2 &&
                                                       trace.opened.empty() && !trace.writes);
    h.Notify(GUI_MSG_WINDOW_RESIZE);
    h.Pass();
    const int reads = windows.geometryReads;
    for (int i = 0; i < 100; ++i)
      h.Pass();
    focus("same shape is not a reload or a poll", h.inits == 2 && windows.dirty == 1 &&
                                                 reads == windows.geometryReads);
    h.Leave();
    windows.side = 336;
    h.Back();
    focus("restore on return at the other width", h.inits == 3 && windows.dirty == 2 &&
                                                 h.Listing(folder) && h.ScopeSide() == 336);
    windows.side = 0;
    h.Notify(GUI_MSG_WINDOW_RESIZE);
    windows.switching = true;
    h.Pass();
    const bool detached = !h.row.provider && h.Prop("Index").empty() && h.inits == 3 &&
                          h.ScopeSide() == 336;
    ++state.profile.id;
    windows.switching = false;
    h.Pass();
    focus("hide the old row immediately, reflow after the switch",
          detached && !h.row.provider && h.Prop("Index").empty() && h.ScopeSide() == 0 &&
              h.inits == 4 && windows.dirty == 3);
  }
}

void SourceTransitions()
{
  for (int from : {28104, 28105})
  {
    for (bool row : {true, false})
    {
      Home h;
      Saved() = row ? shelf : "v1:s" + Key(folder);
      h.OnInitWindow();
      h.Focus(from);
      trace = {};
      h.Act("next");
      h.visible = {28112};
      h.Pass();
      focus("enter section without a menu detour", h.Prop("Index") == "1" &&
            h.focused == 28112 && trace.focusEvents == 1 && h.Listing(folder) == row &&
            trace.attached == static_cast<int>(row) && !trace.resets && trace.opened.empty());
      h.visible = {from};
      h.OnAction(CAction{ACTION_NAV_BACK});
      h.Pass();
      focus("back to the original shelf", h.Prop("Index").empty() && !h.row.provider &&
            h.focused == from);
    }
  }
  {
    Home h;
    SelectCard(h);
    Saved() += "r" + Key(alpha);
    h.Act("next");
    h.Pass();
    focus("switch rows while loading", h.Listing(alpha) && h.focused == 28112 &&
          trace.focusEvents == 1 && trace.attached == 1 && trace.resets == 1);
  }
  {
    Home h;
    SelectCard(h);
    h.row.Fetch({});
    h.Pass();
    focus("empty row retains the source", h.Listing(folder) && h.focused == 28112 &&
          trace.focusEvents == 1 && !trace.resets);
  }
  for (bool ready : {true, false})
  {
    Home h;
    Saved() = shelf;
    h.OnInitWindow();
    h.Focus(28105);
    trace = {};
    h.Act("next");
    h.visible.clear();
    h.Pass();
    h.Pass();
    focus("no intermediate menu on late visibility", !trace.focusEvents && h.Listing(folder));
    if (ready)
      h.visible.insert(28112);
    h.Pass();
    if (ready)
      focus("late source receives focus once", h.Listing(folder) && h.focused == 28112 &&
            trace.focusEvents == 1);
    else
      focus("missing target still falls back", !h.row.provider && h.focused == 9000 &&
            trace.focusEvents == 1 && h.Prop("Index").empty());
  }
  {
    Home h;
    Saved() = shelf;
    h.OnInitWindow();
    h.Focus(28105);
    h.Act("next");
    h.visible = {28112};
    trace = {};
    CGUIMessage menu(GUI_MSG_SETFOCUS, WINDOW_HOME, 9000);
    h.OnMessage(menu);
    h.Pass();
    focus("user can leave a hidden shelf before the next pass",
          h.focused == 9000 && h.Prop("Index").empty() && !h.row.provider);
  }
  for (int chosen : {9000, 28117})
  {
    Home h;
    Saved() = shelf + "r" + Key(alpha);
    h.OnInitWindow();
    h.Act("next");
    h.Pass();
    trace = {};
    h.Act("next");
    h.visible = {28112, 28117};
    CGUIMessage focusNow(GUI_MSG_SETFOCUS, WINDOW_HOME, chosen);
    h.OnMessage(focusNow);
    h.Pass();
    focus("an explicit move wins", h.focused == chosen && trace.focusEvents == 1 &&
          h.Listing(alpha) == (chosen != 9000));
  }
  {
    Home h;
    SelectCard(h);
    h.row.Fetch({});
    h.visible.clear();
    h.Pass();
    focus("no usable source target", h.focused == 9000 && !h.row.provider &&
          h.Prop("Index").empty() && trace.focusEvents == 1);
  }
  {
    Home h;
    h.OnInitWindow();
    h.Focus(28105);
    trace = {};
    h.visible.clear();
    h.Pass();
    focus("normal Home fallback", h.focused == 9000 && trace.focusEvents == 1 && trace.Quiet());
  }
}

void ReturnToSource()
{
  for (const int window : {WINDOW_VIDEO_NAV, WINDOW_FULLSCREEN_VIDEO})
  {
    Home h;
    SelectCard(h);
    h.Leave(window);
    returns("detached while away", !h.row.provider && h.row.items.empty() &&
            h.Prop("Label").empty() && !trace.writes && state.extensions.events.handlers.empty());
    Saved() = "v1:s" + Key(mixed) + "r" + Key(folder);
    h.Back();
    for (int i = 0; i < 20; ++i)
      h.FrameMove();
    returns("back to the same source", h.Listing(folder) && h.Prop("Index") == "2" &&
            h.focused == 28112 && trace.attached == 1);
    h.row.Fetch({third, first, second}, false);
    h.FrameMove();
    returns("wait for skin enable", h.focused == 28112 && !h.row.selected);
    h.row.canFocus = true;
    h.FrameMove();
    returns("same card after reorder", h.focused == 28113 && h.row.selected == 2 &&
            trace.focusEvents == 1 && !trace.writes && trace.opened.empty());
    h.row.selected = 1;
    h.FrameMove();
    returns("consume once", h.row.selected == 1 && trace.focusEvents == 1);
    h.Act("next");
    h.FrameMove();
    returns("next after restore", !h.row.provider && h.Prop("Index").empty());
  }
  for (const int window : {WINDOW_VIDEO_NAV, WINDOW_MUSIC_NAV, WINDOW_INVALID})
  {
    Home h;
    SelectCard(h);
    h.Leave(window, true);
    h.Back();
    h.row.Fetch({second, first});
    h.FrameMove();
    if (window == WINDOW_VIDEO_NAV)
      returns("animated close", h.Listing(folder) && h.focused == 28113 && !h.row.selected);
    else
      returns("unrelated animated destination", !h.row.provider && !trace.attached);
  }
  {
    Home h;
    SelectCard(h);
    h.Leave();
    h.Back();
    h.row.Fetch({third, first, second}, false);
    for (int i = 0; i < 10; ++i)
      h.FrameMove();
    h.row.canFocus = true;
    h.FrameMove();
    returns("late enable cannot steal focus", h.Listing(folder) && h.focused == 28112 &&
            !h.row.selected && !trace.focusEvents);
  }
  {
    Home h;
    SelectCard(h);
    h.Leave();
    CGUIBaseContainer alternate;
    h.source = &alternate;
    h.Back();
    alternate.Fetch({third, second, first});
    h.FrameMove();
    returns("non-list controls", h.focused == 28112 && !alternate.selected && !trace.focusEvents);
    h.Act("clear");
    h.source = &h.row;
  }
  for (auto action : std::array<std::function<void(Home&)>, 12>{
           [](Home& h) { h.Init(WINDOW_VIDEO_NAV, WINDOW_VIDEO_NAV); },
           [](Home& h) { h.Init(WINDOW_INVALID, WINDOW_INVALID); },
           [](Home& h) { h.Init(WINDOW_INVALID, WINDOW_MUSIC_NAV); },
           [](Home& h) { h.OnInitWindow(); },
           [](Home& h) { Saved(19) = Saved(); state.profile.id = 19; h.Back(); },
           [](Home& h) { windows.switching = true; h.Back(); },
           [](Home& h) { state.gui.skin->id = "skin.estuary"; h.Back(); },
           [](Home& h) { state.profile.video = true; h.Back(); },
           [](Home& h) { h.Notify(GUI_MSG_UPDATE_SOURCES); h.Back(); },
           [](Home& h) { h.Notify(GUI_MSG_WINDOW_RESET); h.Back(); },
           [](Home& h) { h.Unload(); h.Back(); },
           [](Home& h) { Saved() = "v1:r" + Key(mixed); h.Back(); }})
  {
    Home h;
    SelectCard(h);
    h.Leave();
    action(h);
    h.FrameMove();
    returns("history, profile, skin and source boundaries", trace.Quiet() &&
            !h.row.provider && h.Prop("Index").empty() && !h.row.selected && h.focused != 28113);
  }
  {
    Home h;
    SelectCard(h);
    h.Leave();
    Saved(19) = Saved();
    state.profile.id = 19;
    h.Back();
    h.Act("next");
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("same IDs in new profile", h.Listing(folder) && !h.row.selected &&
            h.focused == 28112 && trace.attached == 1);
  }
  for (auto change : std::array<std::function<void()>, 4>{
           [] { state.extensions.installed.clear(); }, [] { state.favourites.saved.clear(); },
           [] { shares.shares = {{alpha + "find", true}}; },
           [] { Saved() = "v1:s" + Key(folder); }})
  {
    Home h;
    SelectCard(h);
    h.Leave();
    change();
    h.Back();
    h.FrameMove();
    returns("recheck eligibility", !h.row.provider && !trace.attached && !trace.writes &&
            h.Prop("Index").empty() && h.Prop("Label").empty());
  }
  for (const auto& [before, after] : std::array<std::pair<Strings, Strings>, 5>{
           {{ {first, second}, {first, third} }, { {first, second}, {second, second} },
            { {second, second}, {third, second} }, { {first, ""}, {third, ""} },
            { {first, second}, {} }}})
  {
    Home h;
    SelectCard(h, before);
    h.Leave();
    h.Back();
    h.row.Fetch(after);
    h.FrameMove();
    returns("absent or ambiguous card", h.Listing(folder) && h.focused == 28112 &&
            !h.row.selected && !trace.focusEvents);
  }
  for (auto move : std::array<std::function<void(Home&)>, 5>{
           [](Home& h) { h.Focus(28117); },
           [](Home& h) { h.Focus(28117); h.Focus(28112); },
           [](Home& h) { h.OnAction(CAction{8}); },
           [](Home& h) { h.Act("edit"); },
           [](Home& h) { windows.modal = true; h.FrameMove(); windows.modal = false; }})
  {
    Home h;
    SelectCard(h);
    h.Leave();
    h.Back();
    move(h);
    const int owner = h.focused;
    const int prior = trace.focusEvents;
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("late result leaves focus alone", h.Listing(folder) && h.focused == owner &&
            !h.row.selected && trace.focusEvents == prior);
  }
  for (auto cancel : std::array<std::function<void(Home&)>, 5>{
           [](Home& h) { h.Act("clear"); }, [](Home& h) { h.Notify(GUI_MSG_WINDOW_RESET); },
           [](Home& h) { h.OnAction(CAction{ACTION_NAV_BACK}); },
           [](Home&) { state.favourites.events.Publish({}); },
           [](Home&) { state.profile.id = 19; }})
  {
    Home h;
    SelectCard(h);
    h.Leave();
    h.Back();
    cancel(h);
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("cancel pending", !h.row.provider && h.focused != 28113 && h.Prop("Index").empty());
  }
  {
    Home h;
    SelectCard(h);
    h.Act("clear");
    h.Act("next");
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("do not inherit another cursor", h.Listing(folder) && !h.row.selected);
    h.Focus(28112);
    h.Leave();
    h.Back();
    h.row.Fetch({third, first, second});
    h.FrameMove();
    returns("keep button focus", h.Listing(folder) && h.focused == 28112);
  }
  {
    Home h;
    Saved() = "v1:s" + Key(folder);
    h.OnInitWindow();
    h.Act("next");
    h.FrameMove();
    h.Leave();
    h.Back();
    returns("shortcut remains lazy", !trace.attached && h.Prop("Index") == "1" && h.focused == 28112);
    h.Leave();
    Saved() = shelf;
    h.Back();
    returns("changed mode cannot trigger a listing", !trace.attached && h.Prop("Index").empty());
  }
}

void NoteFile()
{
  const std::string results = alpha + "?mode=list&query=the+matrix&name=Results+for+the+matrix";
  Notes saved;
  notes("folder", saved.Set({Note::Kind::FOLDER, trending, "", "Alpha / 100%\tNew\nÑ", ""}));
  notes("action", saved.Set({Note::Kind::ACTION, entry, menu, "New search", alpha + "q=" + TEXT::BLANK}));
  notes("name", saved.Set({Note::Kind::NAME, folder, "", "Mine", std::string(Note::SAME)}));
  const auto file = saved.Save();
  const auto read = Notes::Parse(file);
  notes("round trip", read.Save() == file && read.All().size() == 3 &&
        read.Find(trending)->name == "Alpha / 100%\tNew\nÑ" && read.Find(entry)->parent == menu &&
        read.Find(entry)->answer == saved.Find(entry)->answer && read.Find(folder)->url == folder);
  notes("one line each", std::ranges::count(file, '\n') == 4);
  notes("no notes, no file", Notes{}.Save().empty() && Notes::Parse("").All().empty());
  for (const auto& bad : Strings{
           "f\tplugin://plugin.video.alpha/\t\tName\t", // cut short
           "f\tRunScript(x)\t\tName\t\n", "f\tfile:///etc\t\tName\t\n",
           "x\t" + trending + "\t\tName\t\n", "f\t" + trending + "\t\tName\n",
           "f\t" + trending + "\t\tName\t\tmore\n", "a\t" + entry + "\t\tName\t\n",
           "a\t" + entry + "\tplugin://plugin.video.mix/\tName\t\n",
           "f\t" + trending + "\t\tName\tplugin://plugin.video.mix/%1A\n",
           "f\t" + trending + "\t\tName\tActivateWindow(Home)\n",
           "f\tplugin://user@plugin.video.alpha/\t\tName\t\n",
           "f\tplugin://plugin.video.alpha/%0A\t\tName\t\n",
           "f\tplugin://plugin.video.alpha/f|opt\t\tName\t\n", "\t\t\t\t\n"})
    notes("a bad line is left out", Notes::Parse(std::string(Notes::HEADER) + bad + "n\t" + folder +
                                                 "\t\tKept\t\n").All().size() ==
          (bad.ends_with('\n') ? 1U : 0U));
  {
    // Any add-on can write in the profile: the size is looked at first, and the file read whole.
    auto& disk = XFILE::CFile::disk;
    std::string& text = disk["7:special://profile/hades-home.txt"];
    text = std::string(Notes::HEADER) + "n\t" + folder + "\t\tKept\t\n";
    text.insert(text.size(), MAX_NOTES_FILE - text.size(), 'x');
    XFILE::CFile::read = 0;
    notes("a file as large as it can be", ReadNotes().All().size() == 1 &&
          XFILE::CFile::read == MAX_NOTES_FILE);
    text += 'x';
    XFILE::CFile::read = 0;
    notes("one that is larger is not read", ReadNotes().All().empty() && !XFILE::CFile::read);
    disk.clear();
    notes("nor one that is not there", ReadNotes().All().empty() && disk.empty());
  }
  notes("another version", Notes::Parse("hades-home 2\nn\t" + folder + "\t\tName\t\n").All().empty());
  std::string many(Notes::HEADER);
  for (int i = 0; i < 100; ++i)
    many += "f\t" + alpha + std::to_string(i) + "\t\tName\t\n";
  notes("no more than there is room for", Notes::Parse(many).All().size() == Notes::MAX_NOTES);
  notes("long", !saved.Set({Note::Kind::FOLDER, alpha + std::string(9000, 'x'), "", "", ""}));
  saved.Keep([](const std::string& url) { return url == entry; });
  notes("forget", saved.All().size() == 1 && saved.Find(entry) && !saved.Find(trending));

  const auto learned = LearnAnswer(entry, menu, results, "The Matrix");
  notes("learned", FillAnswer(learned, "Amélie & Co") ==
        alpha + "?mode=list&query=Am%C3%A9lie%20%26%20Co&name=Results+for+the+matrix");
  notes("inside a longer value", FillAnswer(LearnAnswer(entry, menu, results, "the matrix"), "up") ==
        alpha + "?mode=list&query=up&name=Results%20for%20up");
  notes("not inside a word", FillAnswer(LearnAnswer(entry, menu, alpha + "?q=matrix&id=my_matrix",
                                                    "matrix"), "up") == alpha + "?q=up&id=my_matrix");
  notes("path", FillAnswer(LearnAnswer(entry, menu, alpha + "search/dune%20two/1", "dune two"), "up") ==
        alpha + "search/up/1");
  for (const auto& [address, text] : std::array<std::pair<std::string, std::string>, 8>{
           {{alpha + "?q=up", "up"}, {alpha + "?q=matrixes", "matrix"}, {alpha + "?matrix=1", "matrix"},
            {alpha + "?id=77", "matrix"}, {"plugin://plugin.video.mix/?q=matrix", "matrix"},
            {"plugin://plugin.video.delta/?q=matrix", "matrix"},
            {alpha + "?mode=searches", "searches"}, {alpha + "?q=new_search", "new_search"}}})
    notes("nothing certain", LearnAnswer(entry, menu, address, text).empty());
  notes("a note accepts it", Notes{}.Set({Note::Kind::ACTION, entry, menu, "x", learned}));
  notes("words cannot leave their place", FillAnswer(learned, "x&mode=delete#/../\x1a|\n").find(
            "query=x%26mode%3Ddelete%23%2F..%2F%1A%7C%0A&") != std::string::npos);
}

void Words()
{
  using Reply = CScriptText::Reply;
  std::string text;
  const auto make = [](std::optional<std::string> value = "matrix")
  { return std::make_shared<CScriptText>(std::move(value), 60s); };

  words("nobody waits", !CScriptText::Waiting() &&
        CScriptText::Answer("a", 1, false, text) == Reply::KEYBOARD);
  auto ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  words("strangers", CScriptText::Waiting() && CScriptText::Answer("b", 5, false, text) == Reply::KEYBOARD &&
        CScriptText::Answer("a", 6, false, text) == Reply::KEYBOARD && text.empty());
  words("given", CScriptText::Answer("a", 5, false, text) == Reply::TEXT && text == "matrix" &&
        ticket->Asked());
  words("once", !CScriptText::Waiting() && CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);
  CScriptText::Starting("a", ticket);
  words("not again in another run", !CScriptText::Waiting());

  // An interpreter can be used again, with the same id, for something else.
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  CScriptText::Starting("a", nullptr);
  words("ends with the next run", CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD &&
        !ticket->Asked());
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  CScriptText::Starting("b", nullptr);
  words("not with another add-on", CScriptText::Waiting());
  ticket->End();
  words("ends with its run", CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);

  text.clear();
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  words("never in a hidden field", CScriptText::Answer("a", 5, true, text) == Reply::KEYBOARD &&
        text.empty() && !ticket->Asked() &&
        CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  TestClock::Pass(61s);
  words("time limit", CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD && text.empty());
  ticket = make();
  CScriptText::Starting("a", ticket);
  ticket->Started(-1);
  words("did not start", !CScriptText::Waiting());

  ticket = make(std::nullopt);
  CScriptText::Starting("a", ticket);
  ticket->Started(0);
  words("only find out", !ticket->HasText() && CScriptText::Answer("a", 0, false, text) == Reply::DECLINED &&
        text.empty() && ticket->Asked());
  words("a script that insists", CScriptText::Answer("a", 0, false, text) == Reply::DECLINED &&
        CScriptText::Answer("a", 0, true, text) == Reply::DECLINED);
  ticket->End();
  CScriptText::Starting("a", nullptr);
  words("nothing left of it", !CScriptText::Waiting());

  // Whether a run asked for nothing is only known when it is over, and not where its text was lost.
  for (const int way : {0, 1, 2, 3, 4, 5})
  {
    ticket = make();
    CScriptText::Starting("a", ticket);
    ticket->Started(5);
    const bool before = ticket->NeverAsked();
    if (way == 1)
      CScriptText::Answer("a", 5, false, text);
    else if (way == 2)
      CScriptText::Answer("a", 5, true, text);
    else if (way == 3)
      CScriptText::Starting("a", nullptr);
    else if (way == 4)
      TestClock::Pass(61s);
    if (way == 4)
      CScriptText::Answer("a", 5, false, text);
    else if (way == 5)
      ticket->Leave();
    ticket->End();
    words("never asked", !before && ticket->NeverAsked() == (way == 0));
  }
  CScriptText::Starting("a", nullptr);

  // A run in the background never opens a keyboard, with words or without them.
  const auto quiet = [](std::optional<std::string> value)
  { return std::make_shared<CScriptText>(std::move(value), 60s, CScriptText::Run::BACKGROUND); };
  for (const bool given : {true, false})
  {
    text.clear();
    ticket = quiet(given ? std::optional<std::string>{"matrix"} : std::nullopt);
    CScriptText::Starting("a", ticket);
    ticket->Started(5);
    words("behind the user", CScriptText::Answer("a", 5, false, text) ==
          (given ? Reply::TEXT : Reply::DECLINED) && text == (given ? "matrix" : "") && ticket->Asked());
    text.clear();
    words("nothing more behind the user", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED &&
          CScriptText::Answer("a", 5, true, text) == Reply::DECLINED && text.empty());
    // The user goes to the same add-on meanwhile: that run has its own words and its own keyboard.
    auto window = make("dune");
    CScriptText::Starting("a", window);
    window->Started(6);
    words("two runs at a time", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED &&
          CScriptText::Answer("a", 6, false, text) == Reply::TEXT && text == "dune" &&
          CScriptText::Answer("a", 6, false, text) == Reply::KEYBOARD);
    window->End();
    ticket->End();
    words("gone after both", !CScriptText::Waiting() &&
          CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);
  }
  ticket = quiet("matrix");
  CScriptText::Starting("a", ticket);
  ticket->Started(5);
  words("a password behind the user", CScriptText::Answer("a", 5, true, text) == Reply::DECLINED &&
        !ticket->Asked() && CScriptText::Answer("a", 5, false, text) == Reply::DECLINED);
  TestClock::Pass(61s);
  CScriptText::Starting("b", nullptr);
  words("late behind the user", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED);
  ticket->End();
  words("a script that goes on after its folder", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED);
  CScriptText::Starting("a", nullptr);
  words("until the next run, which can have its id", !CScriptText::Waiting() &&
        CScriptText::Answer("a", 5, false, text) == Reply::KEYBOARD);

  // Nobody wants it any more, before it starts or while it runs.
  for (const bool early : {true, false})
    for (const auto& left : {make(), quiet("matrix")})
    {
      text.clear();
      if (early)
        left->Leave();
      CScriptText::Starting("a", left);
      left->Started(5);
      left->Leave();
      words("left", CScriptText::Answer("a", 5, false, text) == Reply::DECLINED &&
            CScriptText::Answer("a", 5, true, text) == Reply::DECLINED && text.empty());
      left->End();
    }
  CScriptText::Starting("a", nullptr);

  // A script can ask before its id is known here.
  ticket = make();
  CScriptText::Starting("a", ticket);
  Reply reply{};
  std::thread script([&] { reply = CScriptText::Answer("a", 9, false, text); });
  std::this_thread::sleep_for(50ms);
  ticket->Started(9);
  script.join();
  words("asked early", reply == Reply::TEXT && text == "matrix");

  ticket = make();
  CScriptText::Offer("x", ticket);
  words("offered to one address", !CScriptText::Take("y") && CScriptText::Take("x") == ticket &&
        !CScriptText::Take("x"));
  CScriptText::Offer("x", ticket);
  ticket->Leave();
  words("withdrawn", !CScriptText::Take("x"));
  ticket = make();
  CScriptText::Offer("x", ticket);
  TestClock::Pass(61s);
  words("offered too long ago", !CScriptText::Take("x"));
}

// The folders of Kodi itself: a disk, a server, the library and the playlists
void OwnFolders()
{
  using KODI::HOME::CanPlace;
  const std::string disk = "/storage/videos/Films/";
  const std::string server = "smb://user:secret@nas/films/";
  for (const char* path : {"/storage/videos/", "/", "smb://nas/films/", "nfs://nas/films/", "davs://user@nas/x/", "upnp://x/",
                           "special://videoplaylists/", "special://profile/playlists/video/Best.xsp",
                           "videodb://movies/genres/7/", "library://video/movies/", "library://video_flat/x.xml/",
                           "multipath://%2fa%2f/%2fb%2f/", "SMB://nas/films/"})
    own("a folder of Kodi", IsOwnFolder(path));
  for (const char* path : {"", "films", "//nas/films", "://x/", "smb://", "file:///etc", "File:///etc", "plugin://plugin.video.alpha/", "script://x/",
                           "addons://user/", "favourites://", "sources://video/", "musicdb://albums/", "library://music/",
                           "pvr://channels/tv/", "androidapp://sources/apps/", "newtag://movies", "newplaylist://", "newsmartplaylist://",
                           "/storage/../etc/", "/storage/..", "/storage/a\tb/", "/storage/a\nb/", "RunScript(x)"})
    own("none", !IsOwnFolder(path));
  own("one that is too long", !IsOwnFolder("/" + std::string(8192, 'x')) && IsOwnFolder("/" + std::string(8191, 'x')));
  own("each answers for itself", KODI::HOME::Owner(disk) == disk && KODI::HOME::Owner(alpha + "x") == "plugin.video.alpha");

  Notes notes;
  own("its note", notes.Set({Note::Kind::FOLDER, disk, "", "Films", ""}) && notes.Set({Note::Kind::NAME, server, "", "NAS", ""}));
  own("read as written", Notes::Parse(notes.Save()).All().size() == 2 && Notes::Parse(notes.Save()).Find(disk)->name == "Films");
  own("no more than a folder", !notes.Set({Note::Kind::ACTION, disk, disk, "x", ""}) && !notes.Set({Note::Kind::FOLDER, disk, menu, "x", ""}) &&
      !notes.Set({Note::Kind::FOLDER, disk, "", "x", "plugin://plugin.video.alpha/%1A"}));

  own("names", FolderName("smb://nas/films/New ones/") == "New ones" && FolderName("/storage/videos/") == "videos" &&
      FolderName("[B]My[/B] films") == "My films" && FolderName("/") == "3" && FolderName(std::string(300, 'x')).size() <= 120);

  Home h;
  h.OnInitWindow();
  const auto folders = []
  {
    Strings all;
    for (const auto& source : FolderSources())
      all.push_back(source.label + " " + source.url);
    return all;
  };
  own("no folders", folders().empty());
  shares.shares = {{disk, false, "Films"}, {server, false, "smb://nas/films/"}, {"/storage/locked/", true, "Locked"},
                   {"plugin://plugin.video.alpha/", false, "Add-on"}, {"pvr://recordings/", false, "TV"}};
  own("the sources that are not behind a code", folders() == Strings{"Films " + disk, "films " + server});
  XFILE::CDirectory::playlists.push_back(std::make_shared<CFileItem>("special://profile/playlists/video/Best.xsp", "Best"));
  own("and the playlists, where there are any", folders().back() == "136 special://videoplaylists/" && folders().size() == 3);

  // A favourite of one is offered as that of an add-on, and nobody searches in it.
  state.favourites.Add("My films", disk);
  state.favourites.Add("Songs", "/storage/music/", "music");
  state.favourites.Add("Locked", "/storage/locked/");
  Strings labels;
  for (const auto& source : Sources({}))
    if (IsOwnFolder(source.url))
      labels.push_back(source.label + " " + source.icon);
  own("a favourite", labels == Strings{"My films DefaultFolder.png"});
  dialog.plan = {{""}};
  if (const auto config = ReadConfig(7))
    AddSearch(7, *config);
  own("nothing to search in it", std::ranges::find(dialog.entries, "My films") == dialog.entries.end() && !dialog.entries.empty());

  // From the menu of a folder in the Videos window
  auto item = Item(disk, "Films");
  own("it can be placed, and not searched", CanPlace(item, "/storage/videos/", Place::HOME) && !CanPlace(item, "/storage/videos/", Place::SEARCH));
  item.SetProperty("Versions", "yes");
  own("not the versions of a film", !CanPlace(item, "/storage/videos/", Place::HOME));
  item = Item(disk, "Films");
  for (const auto& other : {Item("/storage/locked/", "Locked"), Movie("/storage/videos/One.mkv", "One"), Item("pvr://x/", "TV")})
    own("nor these", !CanPlace(other, "", Place::HOME));
  auto& pages = addons.pages;
  pages[disk].items = {Movie("/storage/videos/Films/One.mkv", "One"), Movie("/storage/videos/Films/Two.mkv", "Two")};
  dialog.plan = {{"342"}};
  TogglePlace(item, "/storage/videos/", Place::HOME);
  own("where it can go", dialog.entries == Strings{"342", "20343", "3", "10000 / 66007", "10000 / 66008"} && dialog.heading == "Films" &&
      dialog.focused == 0);
  own("on Home, and no script runs", IsPlaced(item, Place::HOME) && Saved() == "v1:m" + Key(disk) && h.Prop("movies.1.Label") == "Films" &&
      h.Prop("movies.1.AddOn").empty() && !trace.scripts && trace.notices.back() == "Films: 66021");
  jobs.Run();
  own("nothing of it is written but its address", std::ranges::none_of(XFILE::CFile::disk, [](const auto& file)
      { return file.first.find("hades-home/") != std::string::npos; }));
  const auto config = ReadConfig(7);
  own("no entry of its own in the menu", !KODI::HOME::HasRoom(*config, server, Where::OWN) &&
      KODI::HOME::HasRoom(*config, server, Where::ROW) && KODI::HOME::SearchSources(*config).empty());
  shares.shares = {{disk, true, "Films"}};
  own("behind a code, it is not shown", !std::ranges::any_of(Sources(config->notes), [&](const auto& source) { return source.url == disk; }));
  shares.shares.clear();
  TogglePlace(item, "/storage/videos/", Place::HOME);
  own("and off", Saved().find(Key(disk)) == std::string::npos && !IsPlaced(item, Place::HOME) && trace.notices.back() == "Films: 66012");
}

// The walk through an add-on to what it searches with, and the names that the user gives.
void Folders()
{
  Home h;
  h.OnInitWindow();
  auto& pages = addons.pages;
  const auto walk = [](std::initializer_list<CGUIDialogSelect::Step> steps)
  {
    dialog.plan = steps;
    const auto config = ReadConfig(7);
    const auto changed = AddSearch(7, *config);
    if (!dialog.plan.empty())
      STOP();
    return changed && WriteConfig(7, *config, *changed);
  };
  pages[alpha].items = {Item(menu, "Search"), Item(alpha + "movies", "[B]Mov\nies[/B]"),
                        Item("plugin://plugin.video.alpha/settings", "Settings", false),
                        Item("RunScript(x)", "Command"), Item("plugin://gone/x", "Gone")};
  pages[alpha + "movies"].items = {Item(trending, "Trending"), Movie(alpha + "play?1", "A film")};
  browse("the add-ons, and the favourites", !walk({{""}}) && dialog.heading == "66006" &&
         dialog.entries == Strings{"Alpha", "Alpha / Find", "Alpha / Fire", "Mix"} && !trace.scripts);
  browse("the way back does not ask again", !walk({{"Alpha"}, {"Mov ies"}, {""}, {""}}) && trace.scripts == 2);
  browse("only folders of plug-ins", dialog.entries == Strings{"66004", "Search", "Mov ies", "Settings", "Gone"});
  browse("no sign of something that is set", dialog.focused == 0);

  // A folder of an add-on that is gone cannot be used, whoever lists it.
  browse("only enabled video add-ons", !walk({{"Alpha"}, {"Gone"}, {"66004"}}) && !trace.writes);
  pages[alpha].ok = false;
  browse("failure and retry", !walk({{"Alpha"}, {"66015", [&] { pages[alpha].ok = true; }}, {""}}) &&
         dialog.history[dialog.history.size() - 2] == Strings{"66015"} && dialog.entries.size() > 1);
  CGUIDialogBusy::cancel = true;
  const auto before = dialog.history.size();
  browse("stopped by the user", !walk({{"Alpha"}}) && dialog.history.size() == before + 1);

  // The folder that asks is found by listing it. No words are ever invented for it.
  pages[menu].items = {Item(lookup, "Films"), Item(entry, "New search", false),
                       Movie(alpha + "play?2", "Last film")};
  pages[lookup].asks = Page::TEXT;
  browse("found", walk({{"Alpha"}, {"Search"}, {"Films"}}) && addons.given == Strings{""} &&
         Saved() == "v1:q" + Key(lookup));
  browse("what a search can be", dialog.history.back() == Strings{"66004", "Films", "New search"});
  browse("its address stays out of the skin", XFILE::CFile::disk.size() == 1 &&
         XFILE::CFile::disk.begin()->first == "7:special://profile/hades-home.txt");
  trace.scripts = 0;
  browse("an entry is chosen without running it", walk({{"Alpha"}, {"Search"}, {"New search"}}) &&
         trace.scripts == 2 && trace.actions.empty() && Saved().ends_with("q" + Key(entry)));
  pages[lookup].asks = Page::PASSWORD;
  auto keyboards = std::ranges::count(addons.given, "(keyboard)");
  browse("a password field is not a search", !walk({{"Alpha"}, {"Search"}, {"Films"}, {"66015"}, {""}, {""}, {""}}) &&
         std::ranges::count(addons.given, "(keyboard)") == keyboards + 2);
  pages[lookup].asks = Page::TEXT;

  // Names
  const auto rename = [&h](const std::string& url, const char* shown, CGUIKeyboardFactory::Step typed)
  {
    CGUIKeyboardFactory::plan = {typed};
    return h.Edit(
        [&](Config& config)
        {
          const auto sources = Sources(config.notes);
          const auto changed = Rename(config, *std::ranges::find(sources, url, &Source::url), shown);
          if (changed)
            config = *changed;
          return changed.has_value();
        });
  };
  const auto label = [](const std::string& url)
  {
    const auto sources = Sources(ReadConfig(7)->notes);
    return std::ranges::find(sources, url, &Source::url)->label;
  };
  browse("rename", rename(lookup, "Films", {" [B]Tonight[/B] "}) && label(lookup) == "Tonight");
  browse("the same name is no change", !rename(lookup, "Tonight", {"Tonight"}));
  browse("a folder needs a name", !rename(lookup, "Tonight", {""}) &&
         !rename(lookup, "Tonight", {"x", false}) && label(lookup) == "Tonight");
  h.Add(folder, Where::SHORTCUT);
  browse("a favourite gets its own back", rename(folder, "Find", {"Mine"}) && label(folder) == "Mine" &&
         rename(folder, "Mine", {""}) && label(folder) == "Alpha / Find");

  // The folder chosen stays when a favourite of it comes and goes.
  h.Edit([](Config& config)
         { return KODI::HOME::Put(config, MakeNote(trending, {}, "Trending"), Where::ROW); });
  state.favourites.Add("Trend", trending);
  h.Act("next");
  h.Act("next");
  h.Act("next");
  h.Act("next");
  state.favourites.saved.clear();
  state.favourites.events.Publish({});
  h.FrameMove();
  browse("not tied to a favourite", h.Prop("Label") == "Alpha / Trending" && h.Listing(trending));
  h.Remove(trending);
  browse("forgotten when removed", XFILE::CFile::disk.begin()->second.find("list?id=1") ==
         std::string::npos);
  const auto file = XFILE::CFile::disk;
  const auto setting = Saved();
  XFILE::CFile::full = true;
  dialog.plan = {{"10000 / 66007"}};
  TogglePlace(Item(trending, "Trending"), alpha, Place::HOME);
  browse("a full disk changes nothing", Saved() == setting && XFILE::CFile::disk == file &&
         trace.notices.back() == "257: 66020");
}

void RowStates()
{
  Home h;
  Saved() = "v1:r" + Key(folder) + "r" + Key(another);
  h.OnInitWindow();
  h.FrameMove();
  rows("nothing at the start", trace.Quiet() && h.Prop("State").empty());
  h.Act("next");
  rows("loading", h.Prop("State") == "loading" && h.Prop("Message").empty() && trace.asked == 1);
  TestClock::Pass(9s);
  h.FrameMove();
  rows("slow", h.Prop("State") == "slow" && h.Prop("Message") == "66009" && h.row.provider);
  auto request = h.row.provider->request;
  TestClock::Pass(52s);
  h.FrameMove();
  rows("too slow", h.Prop("State") == "failed" && h.Prop("Message") == "66010" && !request->Wanted());
  h.Act("retry");
  rows("retry", h.Prop("State") == "loading" && trace.asked == 2 && h.Prop("Index") == "1" &&
       h.row.provider->request != request);
  h.row.Fail();
  h.FrameMove();
  rows("failed", h.Prop("State") == "failed");
  h.Act("retry");
  h.row.Fetch({});
  h.FrameMove();
  rows("empty", h.Prop("State") == "empty" && h.Prop("Message") == "66011");
  h.Act("retry");
  h.row.Fetch({first, second});
  h.FrameMove();
  rows("ready", h.Prop("State") == "ready" && h.Prop("Message").empty());

  // The last answer comes back with its row.
  request = h.row.provider->request;
  h.Act("next");
  rows("left without waiting", !request->wanted && h.Listing(another) && h.row.items.empty());
  h.Act("previous");
  rows("recent answer", h.Prop("State") == "ready" && h.row.items.size() == 2 && trace.asked == 5 &&
       !h.row.provider->request);
  TestClock::Pass(11min);
  h.Act("clear");
  h.Act("next");
  rows("old answer while asking", h.Prop("State") == "ready" && h.row.items.size() == 2 &&
       trace.asked == 6 && h.row.provider->request);
  h.row.Fail();
  h.FrameMove();
  rows("old answer without the net", h.Prop("State") == "ready" && h.row.items.size() == 2);
  h.Focus(28113);
  h.row.selected = 1;
  h.Leave();
  h.Back();
  h.FrameMove();
  rows("back at once, and asked again", h.focused == 28113 && h.row.selected == 1 &&
       trace.asked == 7);
  h.row.Fetch({});
  h.FrameMove();
  h.Act("clear");
  h.Act("next");
  rows("an empty answer is not kept", h.row.items.empty() && h.Prop("State") == "loading");
  h.row.Fetch({first});
  h.FrameMove();

  // Not for another profile, a locked one, or after the skin is unloaded.
  for (const auto& change : std::array<std::function<void()>, 3>{
           [&] { Saved(19) = Saved(); state.profile.id = 19; h.OnInitWindow(); state.profile.id = 7; },
           [&] { state.profile.video = true; h.OnInitWindow(); state.profile.video = false; },
           [&] { h.Unload(); }})
  {
    change();
    h.OnInitWindow();
    h.Act("next");
    rows("private to who asked", h.Listing(folder) && h.row.items.empty());
    h.row.Fetch({first});
    h.FrameMove();
  }
  h.Act("clear");
  h.Act("next");
  rows("kept otherwise", h.row.items.size() == 1);
  // A setting that changes how Home is drawn has its file read again, and that asks no add-on.
  const int asked = trace.asked;
  h.AllocResources(true);
  h.OnInitWindow();
  h.Act("next");
  rows("kept when only its file is read again", h.row.items.size() == 1 && trace.asked == asked);
  state.extensions.events.Publish(ADDON::AddonEvents::ReInstalled("plugin.video.alpha"));
  h.FrameMove();
  h.Act("next");
  rows("forgotten with a changed add-on", h.row.items.empty());

  // A row that asks for text, as one placed before could: no keyboard, and it says what to do.
  const auto run = [&h](CFileItemList* items = nullptr)
  {
    CFileItemList none;
    auto& request = *h.row.provider->request;
    const bool ok = addons.Run(h.row.provider->url, request.text, items ? items : &none);
    request.state = !ok ? CPluginRequest::State::FAILED
                        : (items ? CPluginRequest::State::READY : CPluginRequest::State::EMPTY);
    h.FrameMove();
  };
  h.Act("clear");
  h.Act("next");
  auto& page = addons.pages[folder];
  page = {{}, Page::TEXT};
  run();
  rows("a row that asks", h.Prop("State") == "empty" && h.Prop("Message") == "66018" &&
       addons.given == Strings{""});
  page = {};
  page.late = Page::TEXT;
  h.Act("retry");
  rows("asked again", h.Prop("State") == "loading" && h.Prop("Message").empty());
  auto late = h.row.provider->request->text;
  run();
  rows("one that asks once its folder is done", addons.given == Strings{"", ""} && late->Asked() &&
       h.Prop("Message") == "66018");
  page = {{}, Page::PASSWORD};
  page.again = Page::PASSWORD;
  h.Act("retry");
  run();
  rows("one that asks for a password", h.Prop("State") == "failed" && h.Prop("Message") == "66010" &&
       addons.given.size() == 4 && !std::ranges::count(addons.given, "(keyboard)"));
  h.Act("retry");
  late = h.row.provider->request->text;
  CScriptText::Starting("plugin.video.alpha", late);
  late->Started(77);
  h.Act("next");
  std::string typed;
  rows("one that is left while it works", CScriptText::Answer("plugin.video.alpha", 77, false, typed) ==
       CScriptText::Reply::DECLINED);
  late->End();
  h.Act("previous");
  page = {{Item(first, "One")}};
  CFileItemList items;
  h.Act("retry");
  run(&items);
  TestClock::Pass(11min);
  h.Act("clear");
  h.Act("next");
  page = {{}, Page::TEXT};
  run();
  rows("the answer of before stays", h.Prop("State") == "ready" && h.Prop("Message").empty());
  h.Act("clear");
  rows("clean", h.Prop("State").empty() && h.Prop("Message").empty() && h.Prop("Label").empty());
}

// Puts a folder in the search as the editor does.
void SearchIn(const std::string& url, const std::string& parent = "", const std::string& answer = "")
{
  const auto config = ReadConfig(7);
  auto changed = *config;
  if (!changed.notes.Set({parent.empty() ? Note::Kind::FOLDER : Note::Kind::ACTION, url, parent,
                          "Alpha / " + url.substr(url.find('/', 9) + 1), answer}) ||
      !changed.pins.Add({Key(url), Where::SEARCH}) || !WriteConfig(7, *config, changed))
    STOP();
}
std::string Answer(const std::string& url)
{
  const auto config = ReadConfig(7);
  const auto* note = config->notes.Find(url);
  return note ? note->answer : "none";
}

void Answers()
{
  auto& pages = addons.pages;
  {
    // An add-on that asks for the words and lists the results.
    Home h;
    h.OnInitWindow();
    SearchIn(lookup);
    pages[lookup] = {{Movie(first, "The Matrix")}, Page::TEXT};
    h.Act("search", {}, {{"matrix"}});
    searches("the words wait for the add-on", WentTo(lookup, true) && !trace.scripts);
    Videos();
    searches("written for the add-on", addons.given == Strings{"matrix"} &&
             CGUIKeyboardFactory::shown == 1 && Answer(lookup) == "*");
    Videos();
    searches("a refresh asks the user", addons.given.back() == "(keyboard)");
    trace.opened.clear();
    h.Act("search", {}, {{"dune"}});
    Listed("plugin://plugin.video.mix/dune", 3);
    Videos();
    searches("the words of each search", addons.given.back() == "dune" && Answer(lookup) == "*");
  }
  {
    // An add-on that opens the results in a folder of their own.
    Home h;
    h.OnInitWindow();
    SearchIn(lookup);
    pages[lookup] = {{}, Page::TEXT, true, alpha + "?mode=results&q="};
    h.Act("search", {}, {{"matrix"}});
    Videos();
    searches("where the results are", FillAnswer(Answer(lookup), "up") == alpha + "?mode=results&q=up");
    trace.opened.clear();
    h.Act("search", {}, {{"dune 2"}});
    searches("straight to the results", WentTo(alpha + "?mode=results&q=dune%202", true));
  }
  {
    // An entry with no folder: its own folder opens first, then the entry runs once.
    Home h;
    h.OnInitWindow();
    SearchIn(entry, menu);
    pages[menu].items = {Item(entry, "New search", false)};
    pages[entry] = {{}, Page::TEXT, true, alpha + "?mode=results&q="};
    h.Act("search", {}, {{"matrix"}});
    searches("the folder of an entry", WentTo(menu, true) && trace.actions.empty());
    Listed(alpha + "other", 3);
    searches("only in its folder", trace.actions.empty());
    Videos();
    searches("then the entry", trace.actions == Strings{entry} && addons.given == Strings{"matrix"});
    Listed(menu, 1);
    Listed(addons.pages["next"].then, 20);
    searches("learned from it", FillAnswer(Answer(entry), "up") == alpha + "?mode=results&q=up" &&
             trace.actions.size() == 1);
  }
  {
    // A folder that asks for nothing opens, as it always did.
    Home h;
    h.OnInitWindow();
    h.Add(folder, Where::SEARCH);
    pages[folder].items = {Item(alpha + "1", "One")};
    h.Act("search", {}, {{"matrix"}});
    Videos();
    searches("told once", trace.notices == Strings{"Alpha / Find: 66017"} && Answer(folder) == "-");
    trace.opened.clear();
    h.Act("search");
    Videos();
    searches("no words for a folder", WentTo(folder, true) && CGUIKeyboardFactory::shown == 1 &&
             trace.notices.size() == 1);
  }
  for (const int way : {0, 1, 2, 3, 4})
  {
    // The words were lost, so that the folder opened as if it asked for nothing. It is not noted.
    Home h;
    h.OnInitWindow();
    SearchIn(lookup);
    auto& page = pages[lookup];
    page = {{Movie(first, "The Matrix")}, way == 1 ? Page::PASSWORD : Page::TEXT};
    if (way == 0)
      page.during = [] { CScriptText::Starting("plugin.video.alpha", nullptr); };
    else if (way == 2)
      page.during = [] { TestClock::Pass(61s); };
    h.Act("search", {}, {{"matrix"}});
    if (way < 3)
      addons.Run(lookup, CScriptText::Take(lookup), nullptr); // The user typed them there.
    else if (way == 4)
      CScriptText::Starting("plugin.video.alpha", CScriptText::Take(lookup)); // It goes on.
    Listed(lookup, 1);
    searches("not known without its words", Answer(lookup).empty() && trace.notices.empty());
    trace.opened.clear();
    page = {{Movie(first, "The Matrix")}, Page::TEXT};
    h.Act("search", {}, {{"dune"}});
    Videos();
    searches("and learned the next time", addons.given.back() == "dune" && Answer(lookup) == "*");
  }
  for (const int way : {0, 1, 2, 3})
  {
    // What does not belong to the search teaches nothing.
    Home h;
    h.OnInitWindow();
    SearchIn(lookup);
    pages[lookup] = {{}, Page::TEXT, true, alpha + "?mode=results&q="};
    h.Act("search", {}, {{"matrix"}});
    std::string results;
    if (way >= 2)
    {
      // The same words, but not because the add-on asked for them.
      pages[lookup].asks = way == 2 ? Page::NOTHING : Page::PASSWORD;
      pages[lookup].then = alpha + "?q=matrix";
    }
    addons.Run(lookup, CScriptText::Take(lookup), nullptr, &results);
    if (way == 0)
      TestClock::Pass(121s);
    else if (way == 1)
      state.profile.id = 19;
    if (results.empty())
      results = alpha + "?q=matrix";
    Listed(results, 1);
    state.profile.id = 7;
    searches("not from something else", Answer(lookup).empty());
  }
  {
    // A row of Home that is a search asks for the words and goes to that add-on alone.
    Home h;
    h.OnInitWindow();
    SearchIn(entry, menu);
    SearchIn(lookup);
    h.Act("previous");
    h.Act("open", {}, {{"matrix"}});
    searches("from its shortcut", WentTo(lookup, true) && h.Prop("Type") == "shortcut");
  }
}

struct Results : CGUIWindowHadesSearch
{
  using CGUIWindowHadesSearch::OnBack;
  using CGUIWindowHadesSearch::OnDeinitWindow;
  using CGUIWindowHadesSearch::OnInitWindow;
  Results() { windows.search = static_cast<CGUIWindowHadesSearch*>(this); }
  void Open()
  {
    if (trace.opened.empty() || trace.opened.back().first != WINDOW_HADES_SEARCH)
      STOP();
    trace.opened.clear();
    windows.active = WINDOW_HADES_SEARCH;
    OnInitWindow();
    focused = 28200;
    FrameMove();
    Press();
    FrameMove();
  }
  // The first search: the page, and the keyboard over it
  void Search(Home& home, const char* text)
  {
    trace.opened.clear();
    home.Act("search");
    if (CGUIKeyboardFactory::shown || trace.opened.size() != 1)
      STOP();
    CGUIKeyboardFactory::plan = {{text}};
    Open();
  }
  // What was pressed for the user, in its turn
  void Press()
  {
    for (const int control : std::exchange(windows.posted, {}))
      Click(control);
  }
  void Leave(int next)
  {
    OnDeinitWindow(next);
    windows.active = next;
  }
  // Its file is read again: other lists
  void Read()
  {
    Unload();
    lists.clear();
  }
  void Again()
  {
    windows.active = WINDOW_HADES_SEARCH;
    OnInitWindow();
    FrameMove();
  }
  std::string Get(const std::string& name) { return properties["Hades.Search." + name]; }
  void Click(int control)
  {
    CGUIMessage msg(GUI_MSG_CLICKED, control, GetID());
    OnMessage(msg);
  }
  std::string States()
  {
    std::string all;
    for (int i = 1; i <= 6; ++i)
      if (const auto state = Get(std::to_string(i) + ".State"); !state.empty())
        all += (all.empty() ? "" : " ") + state;
    return all;
  }
};

void SearchPage()
{
  const std::string mix = "plugin://plugin.video.mix/find";
  const std::string blank = alpha + "?q=" + TEXT::BLANK;
  {
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup);
    p.Search(h, "matrix");
    page("the first search of the only add-on opens there", WentTo(lookup, true));
  }
  {
    Home h;
    Results p;
    state.gui.skin->page = true;
    state.extensions.Install("plugin.video.third", "Third", "", true, false);
    h.OnInitWindow();
    for (const auto& url : {lookup, mix, std::string("plugin://plugin.video.third/find")})
      SearchIn(url, "", "*");
    p.Search(h, "matrix");
    page("no more than two at once", p.States() == "loading loading waiting");
    p.Leave(WINDOW_HOME);
  }
  {
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup, "", "*");
    trace = {};
    CGUIKeyboardFactory::shown = 0;
    CGUIKeyboardFactory::plan = {{"matrix"}};
    windows.active = WINDOW_HADES_SEARCH;
    p.OnInitWindow();
    page("opened by its name", p.Get("Start") == "1" && p.Get("1.In.Label") == "Alpha / search?type=movie");
    p.FrameMove();
    p.Press();
    p.FrameMove();
    page("asks for the first words by itself", CGUIKeyboardFactory::shown == 1 && p.Get("Text") == "matrix");
    p.Leave(WINDOW_HOME);
    windows.active = WINDOW_HADES_SEARCH;
    p.OnInitWindow();
    p.FrameMove();
    p.Press();
    page("come back to, the last searches", CGUIKeyboardFactory::shown == 1 && p.Get("Last.1") == "matrix");
    p.Leave(WINDOW_HOME);
  }
  {
    // The file of the page is read again, for another shape of the screen: as it opens, while it is there, and on
    // the way back from a film.
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup, "", "*");
    SearchIn(mix, "", "*");
    trace.opened.clear();
    p.Show(7, KODI::HOME::SearchSources(*KODI::HOME::ReadConfig(7)), "matrix");
    p.Read();
    p.Again();
    const auto there = [&] { return p.Get("Text") == "matrix" && p.Get("Count") == "2" && p.States() == "loading loading" &&
                                    p.lists[28201].provider && p.lists[28201].provider->url == lookup && !CGUIKeyboardFactory::shown; };
    CGUIKeyboardFactory::shown = 0;
    page("read as it opens: with its words", there());
    p.focused = 28200;
    p.lists[28201].Fetch({first}, false);
    p.lists[28201].canFocus = true;
    p.FrameMove();
    page("and with the focus on what is found", p.focused == 28201);
    p.OnDeinitWindow(p.GetID());
    p.Read();
    p.Again();
    page("read while it is there: the same words", there() && p.Get("1.Label") == "Alpha / search?type=movie" && !p.lists[28201].canFocus);
    p.Leave(WINDOW_VIDEO_NAV);
    p.Read();
    page("nothing is asked while it is not there", p.States().empty() && p.Get("Text").empty() && p.Get("1.Label").empty());
    p.Again();
    page("read on the way back: the same words", there());
    p.Leave(WINDOW_VIDEO_NAV);
    p.Read();
    CGUIMessage reset(GUI_MSG_NOTIFY_ALL, 0, p.GetID(), GUI_MSG_WINDOW_RESET);
    p.OnMessage(reset);
    p.Again();
    page("not after another profile came", p.Get("Text").empty() && p.States().empty());
    p.Leave(WINDOW_HOME);
  }
  {
    // The address of the results asks for the words again. Here it is a search already.
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup, "", blank);
    SearchIn(mix, "", "*");
    p.Search(h, "matrix");
    addons.pages[alpha + "?q=matrix"] = {{}, Page::TEXT};
    auto& request = *p.lists[28201].provider->request;
    addons.Run(alpha + "?q=matrix", request.text, nullptr);
    request.state = CPluginRequest::State::FAILED;
    p.FrameMove();
    page("results that ask", p.Get("1.State") == "empty" && p.Get("1.Message") == "284" &&
         p.Get("1.Action") == "66013" && addons.given == Strings{""});
    p.Leave(WINDOW_HOME);
  }
  Home h;
  Results p;
  state.gui.skin->page = true;
  h.OnInitWindow();
  SearchIn(lookup, "", "*");
  SearchIn(entry, menu, blank);
  SearchIn(mix, "", "*");
  SearchIn(alpha + "new");
  SearchIn(alpha + "plain", "", "-");
  SearchIn(alpha + "last", "", "*");
  trace = {};
  p.Search(h, "matrix");
  page("one question", CGUIKeyboardFactory::shown == 1 && trace.opened.empty());
  page("two at a time, one for each add-on", p.States() == "loading waiting loading open open waiting" &&
       trace.asked == 2 && p.lists[28201].provider->url == lookup &&
       p.lists[28203].provider->url == mix);
  page("what the page says", p.Get("Text") == "matrix" && p.Get("Count") == "6" &&
       p.Get("1.Label") == "Alpha / search?type=movie" && p.Get("4.Message") == "66016" &&
       p.Get("4.Action") == "66013" && p.Get("5.Message") == "66017" && p.Get("1.Action").empty());
  CScriptText::Starting("plugin.video.alpha", p.lists[28201].provider->request->text);
  p.lists[28201].provider->request->text->Started(3);
  std::string text;
  page("the words of the search", CScriptText::Answer("plugin.video.alpha", 3, false, text) ==
       CScriptText::Reply::TEXT && text == "matrix");
  page("no keyboard over the page", CScriptText::Answer("plugin.video.alpha", 3, false, text) ==
       CScriptText::Reply::DECLINED);
  p.lists[28201].provider->request->text->End();
  p.lists[28201].Fetch({}, false);
  p.FrameMove();
  page("next in turn", p.States() == "empty loading loading open open waiting" &&
       p.lists[28202].provider->url == alpha + "?q=matrix" &&
       !p.lists[28202].provider->request->text->HasText() && p.Get("1.Message") == "284" &&
       p.focused == 28200);
  p.lists[28202].Fetch({first, second}, false);
  p.FrameMove();
  page("wait for the skin to show it", p.focused == 28200 && p.Get("2.Action") == "66014");
  p.lists[28202].canFocus = true;
  p.FrameMove();
  page("focus on the first results", p.focused == 28202);
  // The add-on took the words, so that it is no keyboard that is missing.
  CScriptText::Starting("plugin.video.mix", p.lists[28203].provider->request->text);
  p.lists[28203].provider->request->text->Started(4);
  const bool taken = CScriptText::Answer("plugin.video.mix", 4, false, text) == CScriptText::Reply::TEXT;
  p.lists[28203].provider->request->text->End();
  p.lists[28203].Fail();
  p.FrameMove();
  page("failed", taken && p.Get("3.State") == "failed" && p.Get("3.Message") == "66010" &&
       p.Get("3.Action") == "66015" && p.Get("6.State") == "waiting");
  p.focused = 28223;
  p.Click(28223);
  p.visible = {28200, 28221, 28222, 28203};
  p.previous.shown = false; // The skin has no button for a row that is asked.
  p.FrameMove();
  page("the focus goes to the list of its row", p.focused == 28203);
  p.visible = {28200, 28221, 28222, 28223};
  p.FrameMove();
  page("the focus goes to the button of its row", p.focused == 28223);
  p.previous.shown = true;
  p.group.shown = false; // The same button, in the other shape of the row
  trace.focusEvents = 0;
  p.FrameMove();
  page("the focus stays on the same button", p.focused == 28223 && trace.focusEvents == 1);
  p.visible = {28200, 28221, 28222};
  p.FrameMove();
  page("the focus goes to the words", p.focused == 28200);
  p.group.shown = true;
  CScriptText::Starting("plugin.video.mix", {}); // the run before is over
  page("retry", p.Get("3.State") == "loading" && trace.asked == 4);
  p.lists[28203].Fail();
  p.FrameMove();
  page("a second failure offers the add-on", p.Get("3.Action") == "66013");
  p.OnAction(CAction{1});
  p.focused = 28224;
  p.FrameMove();
  page("started when the user is near", p.Get("6.State") == "loading");

  // To the add-on and back, with everything as it was.
  trace.opened.clear();
  p.Click(28222);
  page("see all goes to the results", WentTo(alpha + "?q=matrix", true));
  p.Leave(WINDOW_VIDEO_NAV);
  state.extensions.events.Publish(ADDON::AddonEvents::MetadataChanged("plugin.video.alpha"));
  const auto asked = trace.asked;
  p.OnInitWindow();
  windows.active = WINDOW_HADES_SEARCH;
  p.FrameMove();
  page("back without asking again", trace.asked == asked && p.lists[28202].items.size() == 2);
  p.lists[28206].Fetch({third});
  p.FrameMove();
  trace.opened.clear();
  p.Click(28224);
  addons.pages[alpha + "new"] = {{Movie(first, "The Matrix")}, Page::TEXT};
  p.Leave(WINDOW_VIDEO_NAV);
  Videos();
  windows.active = WINDOW_HADES_SEARCH;
  p.OnInitWindow();
  p.FrameMove();
  page("learned on the way", addons.given.back() == "matrix" && p.Get("4.State") == "loading");
  trace.opened.clear();
  p.Click(28221);
  page("no results: look in the add-on", WentTo(lookup, true));

  // New words from the page
  CGUIKeyboardFactory::plan = {{"dune"}};
  p.Click(28200);
  p.FrameMove();
  page("other words", p.Get("Text") == "dune" && p.lists[28202].items.empty() &&
       p.focused == 28200 && p.Get("1.State") == "loading");
  p.OnAction(CAction{1});
  p.lists[28201].Fetch({first});
  p.FrameMove();
  page("the focus belongs to the user", p.focused == 28200 && p.Get("1.State") == "ready");
  const auto before = trace.asked;
  state.extensions.events.Publish(ADDON::AddonEvents::ReInstalled("plugin.video.alpha"));
  p.FrameMove();
  page("an updated add-on is asked again", p.Get("1.State") == "loading" && trace.asked == before + 1 &&
       p.lists[28201].provider->url == lookup);
  p.lists[28201].Fetch({first});
  p.FrameMove();
  const auto installed = state.extensions.installed;
  std::erase_if(state.extensions.installed, [](const auto& addon) { return addon->ID() == "plugin.video.mix"; });
  state.extensions.events.Publish(ADDON::AddonEvents::Disabled("plugin.video.mix"));
  p.FrameMove();
  page("an add-on that goes", p.Get("3.State") == "gone" && p.Get("3.Message") == "10005" &&
       !p.lists[28203].provider && p.Get("3.Action").empty());
  p.Click(28223);
  page("nothing to press there", trace.opened.size() == 1);
  p.Click(28221);
  p.Leave(WINDOW_VIDEO_NAV);
  state.extensions.installed = installed;
  p.OnInitWindow();
  windows.active = WINDOW_HADES_SEARCH;
  p.FrameMove();
  page("an add-on that is back", p.Get("3.State") == "loading" && p.Get("1.State") == "ready");

  const auto request = p.lists[28202].provider ? p.lists[28202].provider->request : nullptr;
  p.Leave(WINDOW_HOME);
  page("cleared when left", !p.lists[28201].provider && p.lists[28201].items.empty() &&
       p.States().empty() && p.Get("Text").empty() && p.Get("1.Label").empty() &&
       (!request || !request->wanted) && state.extensions.events.handlers.empty() &&
       !CScriptText::Waiting());
  h.Init(WINDOW_HADES_SEARCH, WINDOW_HADES_SEARCH);
  trace.opened.clear();
  h.Act("search");
  p.Open();
  page("the last searches, the next time", p.Get("Start") == "1" && p.States().empty() &&
       p.Get("Last.1") == "dune" && p.Get("Last.2") == "matrix" && p.Get("Last.3").empty());
  p.Click(28262);
  p.FrameMove();
  page("one of them searched for again", p.Get("Text") == "matrix" && p.Get("Start").empty() &&
       p.Get("1.State") == "loading" && p.focused == 28200);
  state.profile.video = true;
  p.FrameMove();
  page("cleared when locked", !p.lists[28201].provider && p.States().empty() && p.Get("Text").empty());
}

std::shared_ptr<CFileItem> Film(const std::string& path, const char* title) { return std::make_shared<CFileItem>(path, title); }

void WhatIsHere()
{
  const std::string mix = "plugin://plugin.video.mix/find";
  const auto url = [](const char* group, const char* words) { return KODI::HOME::FindUrl(group, words); };
  {
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup, "", "*");
    SearchIn(mix, "", "*");
    auto& here = KODI::HOME::here;
    here.library = true;
    here.known = false;
    here.has = {"settings", "films", "people"};
    h.Act("search");
    CGUIKeyboardFactory::plan = {{"rain"}};
    p.Open();
    p.FrameMove();
    page("nothing yet, that would move later", p.States().empty() && here.asked == Strings{"rain"} && !trace.asked &&
         p.Get("Nothing").empty());
    here.known = true;
    CDirectoryProvider::answers = false;
    p.FrameMove();
    page("what is here goes first, in its order", p.States() == "loading loading loading loading loading" &&
         p.Get("1.Group") == "films" && p.Get("1.Label") == "342" && p.Get("2.Group") == "people" &&
         p.Get("3.Group") == "settings" && p.Get("4.Group").empty() && p.Get("4.Label") == "Alpha / search?type=movie");
    page("each by its address", p.lists[28201].provider->url == url("films", "rain") &&
         p.lists[28203].provider->url == url("settings", "rain") && p.lists[28204].provider->url == lookup);
    auto& library = CDirectoryProvider::library;
    CDirectoryProvider::answers = true;
    library[url("films", "rain")] = {Film(first, "Rain"), Film(second, "After the rain")};
    library[url("people", "rain")] = {Film(third, "Raina")};
    library[url("settings", "rain")] = {Film(third, "Rainbow")};
    p.FrameMove();
    page("the focus on it", p.focused == 28201 && p.Get("1.State") == "ready" && p.Get("1.Action").empty());

    // From one to the next that can be gone to: over a row without cards, and from the button of an add-on to its list
    p.visible = {28200, 28201, 28202, 28203, 28224, 28225, 28205};
    p.hidden = {28222};
    p.lists[28204].Fetch({}, false);
    p.lists[28205].Fetch({third}, false);
    p.FrameMove();
    std::string way;
    const auto go = [&](int action, int steps)
    {
      way.clear();
      for (int i = 0; i < steps; ++i)
      {
        p.OnAction(CAction{action});
        way += " " + std::to_string(p.focused);
      }
    };
    go(ACTION_MOVE_DOWN, 6);
    page("down, over what has nothing", way == " 28202 28203 28224 28225 28205 28205");
    go(ACTION_MOVE_UP, 6);
    page("and up, to the words", way == " 28225 28224 28203 28202 28201 28200");
    trace.opened.clear();
    p.Click(28221);
    page("no button for what is here", trace.opened.empty());
    library[url("people", "rain")].clear();
    library[url("settings", "rain")].clear();
    p.FrameMove();
    page("what went leaves no row", p.Get("2.State") == "none" && p.Get("3.State") == "none" && p.Get("3.Message").empty());

    // To a film and back
    const auto asked = trace.asked;
    p.Leave(WINDOW_VIDEO_NAV);
    p.OnInitWindow();
    windows.active = WINDOW_HADES_SEARCH;
    p.FrameMove();
    page("back without looking again", trace.asked == asked && here.asked.size() == 1 && p.Get("1.State") == "ready");
    // And so from all that a result opens: its page, music, or the window of a setting; and from the add-ons, where
    // the same words are looked for
    for (const int window : {WINDOW_HADES_PAGE, WINDOW_MUSIC_NAV, WINDOW_VISUALISATION, WINDOW_SETTINGS_SYSTEM,
                             WINDOW_SETTINGS_SERVICE, WINDOW_SETTINGS_MYPVR, WINDOW_SETTINGS_PLAYER,
                             WINDOW_SETTINGS_MEDIA, WINDOW_SETTINGS_INTERFACE, WINDOW_SETTINGS_MYGAMES,
                             WINDOW_SKIN_SETTINGS, WINDOW_ADDON_BROWSER})
      for (const bool animated : {false, true})
      {
        windows.next = animated ? window : WINDOW_INVALID; // the end of its animation tells no window
        p.Leave(animated ? 0 : window);
        windows.next = WINDOW_INVALID;
        p.OnInitWindow();
        windows.active = WINDOW_HADES_SEARCH;
        p.FrameMove();
        page("there again, as it was left", trace.asked == asked && here.asked.size() == 1 && p.Get("1.State") == "ready" &&
             p.Get("Text") == "rain");
      }
    p.Leave(WINDOW_SETTINGS_MENU);
    page("nothing left of it", p.Get("1.Group").empty() && p.Get("1.Label").empty() && !p.lists[28201].provider);
  }
  for (const int before : {WINDOW_HOME, WINDOW_VIDEO_NAV, WINDOW_MUSIC_NAV})
  {
    // Going back is no result that was opened, wherever it goes back to
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    auto& here = KODI::HOME::here;
    here.library = here.known = true;
    here.has = {"films"};
    CDirectoryProvider::library[url("films", "rain")] = {Film(first, "Rain")};
    p.Search(h, "rain");
    const bool found = p.Get("1.State") == "ready";
    p.before = before;
    p.OnBack(0);
    page("forgotten once it is left", found && p.Get("Text").empty() && p.States().empty() && !p.lists[28201].provider);
    here.has = {"films"};
    p.Show(7, {}, "rain");
    p.Again();
    p.FrameMove();
    p.Leave(WINDOW_VIDEO_NAV);
    p.Again();
    page("and only that time", p.Get("Text") == "rain" && p.Get("1.State") == "ready");
    p.Leave(WINDOW_HOME);
  }
  {
    // Every kind there is, and as many add-ons as there is room for: the ids of the last ones are of another hundred
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    for (int i = 0; i < 13; ++i)
      SearchIn(alpha + std::to_string(i), "", "*");
    auto& here = KODI::HOME::here;
    here.library = here.known = true;
    Strings groups;
    for (const auto& group : KODI::HOME::FIND_GROUPS)
    {
      here.has.push_back(std::string(group.name));
      groups.push_back(std::string(group.name));
    }
    p.Search(h, "rain");
    Strings got;
    for (size_t i = 1; i <= groups.size(); ++i)
      got.push_back(p.Get(std::to_string(i) + ".Group"));
    page("every kind, in its order", got == groups && groups.size() == 13 && p.Get("14.Group").empty() && p.Get("25.State") == "waiting" &&
         p.Get("26.State").empty());
    p.visible = {28200, 28218, 28319, 28338, 28339, 28340, 28345, 28325};
    p.lists[28218].Fetch({}, false);
    p.focused = 28218;
    std::string way;
    for (const int action : {ACTION_MOVE_DOWN, ACTION_MOVE_DOWN, ACTION_MOVE_DOWN, ACTION_MOVE_DOWN, ACTION_MOVE_DOWN,
                             ACTION_MOVE_UP, ACTION_MOVE_UP, ACTION_MOVE_UP, ACTION_MOVE_UP})
    {
      p.OnAction(CAction{action});
      way += " " + std::to_string(p.focused);
    }
    page("from one hundred to the next, and back", way == " 28339 28319 28340 28345 28325 28345 28340 28319 28339");
    // (one after the other: all of them are of the same add-on)
    for (int list = 28214; list <= 28218; ++list)
    {
      p.lists[list].Fetch({}, false);
      p.FrameMove(); // it has nothing
      p.FrameMove(); // and the next one is asked
    }
    page("the turn of the first of them", p.Get("19.State") == "loading" && p.lists[28319].provider && !p.lists[28219].provider);
    trace.opened.clear();
    p.Click(28338);
    p.Click(28346);
    page("a button of no row", trace.opened.empty());
    p.Leave(WINDOW_HOME);
    page("the last rows, forgotten", p.Get("25.State").empty() && p.Get("25.Label").empty());
  }
  for (const bool addon : {true, false})
  {
    // A library that is far away: what it has in time, and the rest below, when it comes
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    if (addon)
      SearchIn(mix, "", "*");
    auto& here = KODI::HOME::here;
    auto& library = CDirectoryProvider::library;
    library[url("films", "rain")] = {Film(first, "Rain")};
    library[url("people", "rain")] = {Film(second, "Raina")};
    here.library = true;
    here.known = false;
    p.Search(h, "rain");
    page("still looking", p.Get("Looking") == "1" && p.Get("Nothing").empty() && p.States().empty());
    TestClock::Pass(5s);
    p.FrameMove();
    page("no longer than it takes to be tired of it", p.States() == (addon ? "loading" : "") &&
         p.Get("Looking") == (addon ? "" : "1") && p.Get("Nothing").empty());
    here.has = {"films"};
    p.FrameMove();
    const std::string row = addon ? "2" : "1";
    page("below what there was", p.Get(row + ".Group") == "films" && p.Get(row + ".State") == "ready" &&
         p.Get("Looking").empty() && p.Get("1.Label") == (addon ? "Alpha / find" : "342"));
    if (addon)
      p.lists[28201].Fetch({}, false);
    p.FrameMove();
    page("and the focus stays where it was", p.focused == (addon ? 28200 : 28201));
    here.has = {"people"};
    here.known = true;
    p.FrameMove();
    p.FrameMove();
    page("the last of it", p.States() == (addon ? "empty ready ready" : "ready ready") && here.asked.size() == 1);
    p.Leave(WINDOW_HOME);
    page("a slow one, forgotten", p.Get("1.Group").empty() && p.Get("3.State").empty());

    h.Init(WINDOW_HADES_SEARCH, WINDOW_HADES_SEARCH);
    here = {};
    here.library = true;
    here.known = false;
    h.Act("search");
    p.Open();
    p.Click(28261);
    p.FrameMove();
    CGUIKeyboardFactory::plan = {{"dune"}};
    p.Click(28200);
    TestClock::Pass(5s);
    p.FrameMove();
    here.has = {"films"};
    p.FrameMove();
    page("only for the words that are there now", here.asked == Strings{"rain", "dune"} &&
         p.lists[28200 + (addon ? 2 : 1)].provider->url == url("films", "dune"));
    p.Leave(WINDOW_HOME);
  }
  for (const bool addon : {false, true})
  {
    // The only add-on was never searched, or there is none: with a library, the page all the same
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    if (addon)
      SearchIn(lookup);
    KODI::HOME::here.library = true;
    h.Act("search");
    CGUIKeyboardFactory::plan = {{"rain"}};
    p.Open();
    page("the page wherever there is a library", trace.opened.empty() && p.Get("Text") == "rain" &&
         p.Get("Nothing") == (addon ? "" : "1") && p.Get("1.State") == (addon ? "open" : ""));
    if (!addon)
    {
      state.favourites.Add("Look", alpha + "look");
      dialog.plan = {{"Alpha / Look"}};
      p.Click(28271);
      p.FrameMove();
      page("an add-on more, with the same words", p.Get("Text") == "rain" && p.Get("1.Label") == "Alpha / Look" &&
           p.Get("Nothing").empty() && p.Get("Start").empty());
    }
    p.Leave(WINDOW_HOME);
    page("nothing, forgotten", p.Get("Nothing").empty());
  }
  {
    // Without a library or an add-on: the settings, and how to add an add-on, from there
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    h.Act("search");
    CGUIKeyboardFactory::plan = {{"nothing", false}};
    p.Open();
    page("where nothing is chosen yet", p.Get("Start") == "1" && p.Get("Text").empty() && p.Get("1.In.Label").empty());
    const int shown = CGUIKeyboardFactory::shown;
    p.Click(28272);
    p.FrameMove();
    page("the phone, and then the keyboard", KODI::HOME::here.phones == 1 && windows.posted == std::vector{28200});
    CGUIKeyboardFactory::plan = {{"nothing", false}};
    p.Press();
    KODI::HOME::here.phone = false;
    p.Click(28272);
    p.FrameMove();
    page("no keyboard where the phone was not shown", windows.posted.empty() && CGUIKeyboardFactory::shown == shown + 1);
    dialog.plan = {{""}};
    p.Click(28271);
    page("no add-on after all", p.Get("1.In.Label").empty());
    state.favourites.Add("Look", alpha + "look");
    dialog.plan = {{"Alpha / Look"}};
    p.Click(28271);
    page("an add-on more", !p.Get("1.In.Label").empty() && p.Get("Start") == "1" && p.focused == 28200);
    for (const char* name : {"a", "b", "c", "d", "e", "f", "g"})
      SearchIn(alpha + name, "", "*");
    page("the first ones by their names, and how many more", p.Get("More").empty());
    p.Leave(WINDOW_HOME);
    KODI::HOME::here.asked.clear();
    XFILE::CFile::disk["7:special://profile/hades-searches.txt"] = "dune\n";
    windows.active = WINDOW_HOME;
    trace.opened.clear();
    h.Act("search");
    p.Open();
    page("more than it names", p.Get("More") == "2" && p.Get("8.In.Label") == "Alpha / g" && windows.posted.empty());
    p.Leave(WINDOW_HOME);
  }
}

void LastSearches()
{
  const std::string file = "7:special://profile/hades-searches.txt";
  auto& disk = XFILE::CFile::disk;
  const std::string mix = "plugin://plugin.video.mix/find";
  const auto start = [&mix](Home& h)
  {
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup, "", "*");
    SearchIn(mix, "", "*");
    trace = {};
  };
  {
    // Nothing to offer: the keyboard at once, over the page. What is typed is the first of them.
    Home h;
    Results p;
    start(h);
    h.Act("search");
    recent("the page first", CGUIKeyboardFactory::shown == 0);
    p.animating = true;
    windows.active = WINDOW_HADES_SEARCH;
    p.OnInitWindow();
    p.FrameMove();
    recent("the keyboard waits for the page", windows.posted.empty() && p.Get("Start") == "1");
    p.animating = false;
    CGUIKeyboardFactory::plan = {{" The Matrix "}};
    p.Open();
    recent("the keyboard while there are none", CGUIKeyboardFactory::shown == 1 && disk[file] == "The Matrix\n" &&
           KODI::HOME::here.writing == Strings{"+", "-"});
    recent("straight to the results", p.Get("Start").empty() && p.States() == "loading loading");
    p.FrameMove();
    recent("and it is asked for once", windows.posted.empty());
    // The same words in another case are the same search, as they were typed last, and go first.
    for (const char* text : {"dune", "alien", "THE MATRIX", "THE MATRIX"})
    {
      CGUIKeyboardFactory::plan = {{text}};
      p.Click(28200);
    }
    recent("no search twice, the newest first", disk[file] == "THE MATRIX\nalien\ndune\n");
    recent("in any alphabet", (disk[file] = "Pel\u00edcula\n\u0414\u044e\u043d\u0430\nPEL\u00cdCULA\n"
                                            "\u0434\u042e\u043d\u0430\n\u6c99\u4e18\n\u6c99\u4e18\n",
           RecentSearches(7) == Strings{"Pel\u00edcula", "\u0414\u044e\u043d\u0430", "\u6c99\u4e18"}));
    disk[file] = "THE MATRIX\nalien\ndune\n";
    CGUIKeyboardFactory::plan = {{"nothing", false}};
    p.Click(28200);
    recent("a search that was not made", disk[file] == "THE MATRIX\nalien\ndune\n");
    for (const char* text : {"1", "2", "3", "4", "5", "6"})
    {
      CGUIKeyboardFactory::plan = {{text}};
      p.Click(28200);
    }
    recent("eight at the most", disk[file] == "6\n5\n4\n3\n2\n1\nTHE MATRIX\nalien\n");
    // What a list would show in another way than it was typed is searched for, and not kept.
    for (const std::string& text : {std::string("[B]bold[/B]"), std::string("two\nlines"), std::string(121, 'x')})
    {
      CGUIKeyboardFactory::plan = {{text}};
      p.Click(28200);
      recent("not kept", p.Get("Text") == text && disk[file].starts_with("6\n5\n"));
    }
    p.Leave(WINDOW_HOME);
  }
  {
    Home h;
    Results p;
    start(h);
    disk[file] = "matrix\ndune\n";
    const int asked = trace.asked;
    h.Act("search");
    p.Open();
    recent("the page before there are words", CGUIKeyboardFactory::shown == 0 && trace.asked == asked &&
           p.Get("Start") == "1" && p.Get("Last.1") == "matrix" && p.Get("Last.2") == "dune" &&
           p.Get("Last.3").empty() && p.Get("Text").empty() && p.States().empty() && p.focused == 28200);
    recent("where it searches", p.Get("1.In.Label") == "Alpha / search?type=movie" &&
           p.Get("1.In.Icon") == "special://skin/icon.png" && p.Get("2.In.Label") == "Alpha / find" &&
           p.Get("3.In.Label").empty() && p.Get("1.Label").empty());
    p.Click(28263);
    recent("nothing behind an empty place", p.Get("Start") == "1" && trace.opened.empty());
    CGUIKeyboardFactory::plan = {{"nothing", false}};
    p.Click(28200);
    recent("the keyboard closed: as it was", p.Get("Start") == "1" && p.Get("Last.2") == "dune" &&
           p.focused == 28200);
    p.focused = 28262;
    p.Click(28262);
    p.FrameMove();
    recent("searched for again, and first now", p.Get("Text") == "dune" && p.Get("Start").empty() &&
           p.Get("Last.1").empty() && p.Get("1.In.Label").empty() && p.States() == "loading loading" &&
           CGUIKeyboardFactory::shown == 1 && disk[file] == "dune\nmatrix\n" && p.focused == 28200);
    p.Leave(WINDOW_HOME);
    recent("nothing left of it", p.Get("Start").empty() && p.Get("Text").empty());
  }
  {
    // Forgotten: the file goes, and the focus does not stay on a button that went.
    Home h;
    Results p;
    start(h);
    disk[file] = "matrix\ndune\n";
    h.Act("search");
    p.Open();
    p.focused = 28260;
    p.Click(28260);
    recent("forgotten", !disk.contains(file) && p.Get("Start") == "1" && p.Get("Last.1").empty() &&
           p.Get("Last.2").empty() && p.Get("1.In.Label") == "Alpha / search?type=movie" && p.focused == 28200);
    p.Click(28261);
    recent("nothing to search for there", p.Get("Start") == "1");
    CGUIKeyboardFactory::plan = {{"dune"}};
    p.Click(28200);
    recent("and typed again", p.Get("Text") == "dune" && disk[file] == "dune\n");
    p.Leave(WINDOW_HOME);
  }
  {
    // The only add-on was never searched: its results open in it, also from here. Back, the page is there.
    Home h;
    Results p;
    state.gui.skin->page = true;
    h.OnInitWindow();
    SearchIn(lookup);
    disk[file] = "matrix\ndune\n";
    trace = {};
    h.Act("search");
    p.Open();
    trace.opened.clear();
    p.Click(28262);
    recent("in the add-on, the first time", WentTo(lookup, true) && disk[file] == "dune\nmatrix\n");
    addons.pages[lookup] = {{Movie(first, "Dune")}, Page::TEXT};
    p.Leave(WINDOW_VIDEO_NAV);
    Videos();
    recent("the words that were chosen", addons.given == Strings{"dune"});
    windows.active = WINDOW_HADES_SEARCH;
    p.OnInitWindow();
    recent("back on the page", p.Get("Start") == "1" && p.Get("Last.1") == "dune" && p.Get("Last.2") == "matrix");
    trace.opened.clear();
    p.Click(28262);
    p.FrameMove();
    recent("here from then on", p.Get("Text") == "matrix" && p.States() == "loading" && trace.opened.empty());
    p.Leave(WINDOW_HOME);
  }
  {
    // Another profile has its own, and a file that something else wrote gives only plain words.
    Home h;
    Results p;
    start(h);
    disk[file] = "matrix\n";
    state.profile.id = 19;
    recent("of each profile", RecentSearches(19).empty() && RecentSearches(7).empty());
    state.profile.id = 7;
    disk[file] = "a\n\n[B]b[/B]\nA\n c\n" + std::string(300, 'x') + "\nd\r\ne\nf\ng\nh\ni\nj\nk\nl";
    recent("only plain words", RecentSearches(7) == Strings{"a", "e", "f", "g", "h", "i", "j", "k"});
    disk[file] = std::string(17 * 1024, 'x');
    recent("not a large file", RecentSearches(7).empty());
    disk[file] = "matrix\n";
    state.profile.video = true;
    recent("nor for a locked one", RecentSearches(7).empty());
    ForgetSearches(7);
    recent("that takes nothing away either", disk[file] == "matrix\n");
    state.profile.video = false;
    h.Act("search");
    p.Open();
    state.profile.video = true;
    p.FrameMove();
    recent("cleared when locked", p.Get("Start").empty() && p.Get("Last.1").empty() && p.Get("1.In.Label").empty());
  }
  {
    // A full disk: the search goes on, and the file that was there stays whole.
    Home h;
    Results p;
    start(h);
    disk[file] = "matrix\n";
    XFILE::CFile::full = true;
    h.Act("search");
    p.Open();
    CGUIKeyboardFactory::plan = {{"dune"}};
    p.Click(28200);
    recent("a full disk", p.Get("Text") == "dune" && disk[file] == "matrix\n" && trace.notices.empty() &&
           !disk.contains(file + ".new"));
    p.Leave(WINDOW_HOME);
  }
  {
    // A skin that has no page keeps the keyboard.
    Home h;
    Results p;
    start(h);
    state.gui.skin->page = false;
    disk[file] = "matrix\n";
    h.Act("search", {{""}}, {{"dune"}});
    recent("no page, no last searches", CGUIKeyboardFactory::shown == 1);
  }
}

void Menu()
{
  Home h;
  h.OnInitWindow();
  auto& pages = addons.pages;
  const auto item = Item(trending, "Trending");
  auto playable = Item(alpha + "play", "Play", false);
  playable.SetProperty("IsPlayable", true);
  auto up = item;
  up.parent = true;
  place("a folder", CanPlace(item, alpha, Place::HOME) && CanPlace(item, alpha, Place::SEARCH) &&
        !IsPlaced(item, Place::HOME));
  place("an entry only searches", !CanPlace(Item(entry, "New", false), menu, Place::HOME) &&
        CanPlace(Item(entry, "New", false), menu, Place::SEARCH) &&
        !CanPlace(Item(entry, "New", false), "", Place::SEARCH) &&
        !CanPlace(Item(entry, "New", false), "plugin://plugin.video.mix/", Place::SEARCH));
  for (const auto& other : {playable, up, Movie(alpha + "play", "Film"), Item("musicdb://albums/", "Folder"),
                            Item("plugin://plugin.audio/x", "Audio"), Item("plugin://gone/x", "Gone")})
    place("not for others", !CanPlace(other, alpha, Place::HOME) && !CanPlace(other, alpha, Place::SEARCH));
  shares.shares = {{alpha + "list", true}};
  place("not for a locked folder", !CanPlace(item, alpha, Place::HOME));
  shares.shares.clear();
  for (auto lock : std::array<std::function<void()>, 3>{
           [] { state.profile.video = true; }, [] { state.gui.skin->id = "skin.estuary"; },
           [] { windows.switching = true; }})
  {
    const auto before = state;
    lock();
    place("not while locked", !CanPlace(item, alpha, Place::HOME));
    state.profile = before.profile;
    state.gui.skin->id = "skin.hades";
    windows.switching = false;
  }

  dialog.plan = {{""}};
  TogglePlace(item, alpha, Place::HOME);
  place("changed their mind", !trace.writes && trace.notices.empty());
  place("every place of Home", dialog.heading == "Alpha / Trending" && dialog.focused == 2 &&
        dialog.entries == Strings{"342", "20343", "3", "65964, Alpha", "10000 / 66007", "10000 / 66008"});
  dialog.plan = {{"10000 / 66007"}};
  TogglePlace(item, alpha, Place::HOME);
  place("on Home", IsPlaced(item, Place::HOME) && !IsPlaced(item, Place::SEARCH) &&
        trace.notices.back() == "Alpha / Trending: 66021" && h.Prop("Count") == "1" &&
        trace.scripts == 2 && addons.given.empty());
  h.Act("next");
  h.row.Fetch({first, second});
  h.row.selected = 1;
  h.FrameMove();
  dialog.plan = {{"10000 / 66008"}};
  TogglePlace(Item(alpha + "movies", "Movies"), alpha, Place::HOME);
  place("the row on screen stays", h.row.selected == 1 && h.Listing(trending) && h.Prop("Count") == "2");
  TogglePlace(item, alpha, Place::HOME);
  place("off Home", !IsPlaced(item, Place::HOME) && h.Prop("Count") == "1" && !h.row.provider &&
        h.Prop("Index").empty() && trace.notices.back() == "Trending: 66012");

  // The section that its titles are of is the one proposed, and its entry of the menu comes back.
  pages[alpha + "films"].items = {Movie(alpha + "play?1", "One"), Movie(alpha + "play?2", "Two")};
  state.gui.skin->flags["HomeMenuNoMovieButton"] = true;
  dialog.plan = {{"342"}};
  TogglePlace(Item(alpha + "films", "Films"), alpha, Place::HOME);
  place("films go to the films", dialog.focused == 0 && Saved().ends_with("m" + Key(alpha + "films")) &&
        !state.gui.skin->flags["HomeMenuNoMovieButton"] && h.Prop("movies.1.Label") == "Films");
  jobs.Run();
  place("with what was seen in it already", std::ranges::any_of(XFILE::CFile::disk, [](const auto& file)
        { return file.first == "7:special://profile/hades-home/" + Key(alpha + "films") + ".json"; }));
  TogglePlace(Item(alpha + "films", "Films"), alpha, Place::HOME);
  place("and off", h.Prop("movies.1.Label").empty() && Saved() == "v1:s" + Key(alpha + "movies"));

  // Nothing of the add-on opens to look into a folder, and the user can stop waiting for it.
  pages[alpha + "films"].asks = Page::DIALOG;
  dialog.plan = {{""}};
  TogglePlace(Item(alpha + "films", "Films"), alpha, Place::HOME);
  CGUIDialogBusy::cancel = true;
  const auto asked = dialog.history.size();
  TogglePlace(Item(alpha + "films", "Films"), alpha, Place::HOME);
  place("stopped while it is looked into", dialog.history.size() == asked && !IsPlaced(Item(alpha + "films", ""), Place::HOME));

  // A folder that asks what to search has no titles of its own: it is for the search, or to be opened.
  pages[lookup].asks = Page::TEXT;
  auto writes = trace.writes;
  dialog.plan = {{""}};
  TogglePlace(Item(lookup, "Films"), alpha, Place::HOME);
  place("not a row", trace.writes == writes && dialog.entries == Strings{"66002", "10000 / 66008"} &&
        addons.given == Strings{""});
  dialog.plan = {{"10000 / 66008"}};
  TogglePlace(Item(lookup, "Films"), alpha, Place::HOME);
  place("but a shortcut", IsPlaced(Item(lookup, "Films"), Place::HOME) && addons.given.size() == 2);
  TogglePlace(Item(lookup, "Films"), alpha, Place::HOME);
  dialog.plan = {{"66002"}};
  TogglePlace(Item(lookup, "Films"), alpha, Place::HOME);
  place("or the search, from there too", IsPlaced(Item(lookup, "Films"), Place::SEARCH) &&
        trace.notices.back() == "Alpha / Films: 66022");
  TogglePlace(Item(lookup, "Films"), alpha, Place::SEARCH);
  TogglePlace(Item(lookup, "Films"), alpha, Place::SEARCH);
  place("a folder that asks", IsPlaced(Item(lookup, "Films"), Place::SEARCH) &&
        h.Prop("Search") == "1" && trace.notices.back() == "Alpha / Films: 66022");
  pages[menu].items = {Item(entry, "New search", false)};
  dialog.plan = {{"New search"}};
  TogglePlace(Item(menu, "Search"), alpha, Place::SEARCH);
  place("or the entry in it that does", IsPlaced(Item(entry, "", false), Place::SEARCH) &&
        !IsPlaced(Item(menu, ""), Place::SEARCH) && trace.actions.empty());
  TogglePlace(Item(entry, "New search", false), menu, Place::SEARCH);
  TogglePlace(Item(lookup, "Films"), alpha, Place::SEARCH);
  place("no more searches", h.Prop("Search").empty() && Saved() == "v1:s" + Key(alpha + "movies"));
  g_passwordManager.allowEdit = false;
  writes = trace.writes;
  TogglePlace(item, alpha, Place::HOME);
  place("the lock of the settings", trace.writes == writes);
  g_passwordManager.allowEdit = true;

  // No room: first in one section, then anywhere.
  for (size_t i = 0; i < MAX_ROWS; ++i)
  {
    dialog.plan = {{"342"}};
    TogglePlace(Item(alpha + std::to_string(i), "N"), alpha, Place::HOME);
  }
  dialog.plan = {{""}};
  TogglePlace(item, alpha, Place::HOME);
  place("a section that is full is not offered", h.Prop("movies.Count") == "12" &&
        dialog.entries.front() == "20343");
  for (int i = MAX_ROWS; i < 60; ++i)
  {
    dialog.plan = {{"10000 / 66008"}};
    if (ReadPins(7)->Count() == Pins::MAX_PINS)
      dialog.plan = {};
    TogglePlace(Item(alpha + std::to_string(i), "N"), alpha, Place::HOME);
  }
  place("full", ReadPins(7)->Count() == Pins::MAX_PINS && trace.notices.back() == "N: 65969");
  auto setting = Saved();
  auto questions = dialog.history.size();
  auto scripts = trace.scripts;
  dialog.plan = {};
  TogglePlace(Item(alpha + "99", "N"), alpha, Place::HOME);
  TogglePlace(Item(entry, "New search", false), menu, Place::SEARCH);
  place("said before a question", dialog.history.size() == questions && Saved() == setting &&
        trace.scripts == scripts && trace.notices.back() == "New search: 65969");
  TogglePlace(Item(lookup, "Films"), alpha, Place::SEARCH);
  place("or once the add-on told which", Saved() == setting && trace.notices.back() == "Films: 65969");
  // A folder that has a place changes it there.
  const auto last = alpha + "46";
  pages[last].asks = Page::TEXT;
  TogglePlace(Item(last, "N"), alpha, Place::SEARCH);
  place("a place already taken", IsPlaced(Item(last, "N"), Place::SEARCH) &&
        ReadPins(7)->Count() == Pins::MAX_PINS && trace.notices.back() == "Alpha / N: 66022");
  dialog.plan = {{"10000 / 66008"}};
  TogglePlace(Item(last, "N"), alpha, Place::HOME);
  place("and back", Saved() == setting && trace.notices.back() == "Alpha / N: 66021");
}
} // namespace

int main()
{
  MenuOrderAndFocus();
  VideoFolderTabs();
  NoteFile();
  Words();
  Folders();
  OwnFolders();
  RowStates();
  Answers();
  SearchPage();
  WhatIsHere();
  LastSearches();
  Menu();
  Configure();
  Profiles();
  Availability();
  Search();
  RestoreFocus();
  ResizeHome();
  SourceTransitions();
  ReturnToSource();
  int failed = 0;
  std::printf("Home source failures:");
  for (const auto& [name, checks] : std::initializer_list<std::pair<const char*, const Checks&>>{
           {"editor", editor}, {"profiles", profiles}, {"availability", availability},
           {"search", searches}, {"focus", focus}, {"return", returns}, {"notes", notes},
           {"words", words}, {"folders", browse}, {"rows", rows}, {"page", page}, {"recent", recent}, {"menu", place}, {"own", own},
           {"order", order}})
  {
    std::printf(" %s %d/%d", name, checks.failed, checks.total);
    failed += checks.failed;
  }
  std::printf("\n");
  return failed != 0;
}
