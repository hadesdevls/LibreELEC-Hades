// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Independent folder data is rebuilt on each query. No row survives by pointer.
namespace
{
const string MOVIES = "videodb://movies/titles/";
const string EPISODES = "videodb://tvshows/titles/8/1/";
const string SEASONS = "videodb://tvshows/titles/8/";
const string ASSETS = "videodb://movies/assets/";
const string OTHER = "videodb://movies/genres/5/";
using Nav = CGUIWindowVideoNav;
using Outcome = CGUIWindowVideoBase::ShowInfoResult;
using Mode = SelectFirstUnwatchedItem;
struct Library
{
  Nav nav;
  string folder;
  vector<int> order;
  bool fail = false;
  explicit Library(string location = MOVIES, vector<int> ids = {12, 41, 53, 83})
    : folder(std::move(location)),
      order(std::move(ids))
  {
    nav.listing = [this](const string& query, CFileItemList& out)
    {
      if (fail && query != nav.GetRootPath())
        return false;
      CFileItemList fresh;
      fresh.SetPath(query);
      auto parent = std::make_shared<CFileItem>();
      parent->parent = true;
      parent->path = query + "parent/";
      fresh.items.push_back(parent);
      int rating = 10;
      for (int id : order)
      {
        auto item = std::make_shared<CFileItem>();
        item->path = query + std::to_string(id) + "/";
        item->label = "Same title";
        item->tag.m_strFileNameAndPath =
            query == EPISODES ? "single.episode.file" : std::to_string(id) + ".mkv";
        item->tag.m_iSeason = query == SEASONS ? id : 1;
        item->tag.m_iEpisode = id;
        item->tag.watched = id == 12;
        item->score = rating--;
        fresh.items.push_back(item);
      }
      out = std::move(fresh);
      return true;
    };
    nav.OpenAgain(folder);
  }
  void select(int position) { nav.m_viewControl.SetSelectedItem(position); }
  bool show()
  {
    int i = nav.m_viewControl.GetSelectedItem();
    auto copy = std::make_shared<CFileItem>(*nav.first.Get(i));
    const auto path = copy->path;
    return nav.ShowInfoAndRefresh(copy, 0, path);
  }
  bool at(int id) const
  {
    return nav.m_viewControl.GetSelectedItemPath() == folder + std::to_string(id) + "/";
  }
};
struct Results
{
  std::set<string> labels;
  int ok = 0, bad = 0;
  void expect(bool value, const string& label, const Library& test)
  {
    if (!labels.insert(label).second || label.empty())
      throw std::logic_error("duplicate or empty test label");
    if (value)
      ++ok;
    else
      ++bad;
    std::cout << (value ? "ok: " : "FAIL: ") << label << '\n';
    if (!value)
      std::cout << "  row=" << gui.row << " queries=" << test.nav.listings << '\n';
  }
};
} // namespace
int main()
{
  Results r;
  {
    Library t;
    t.select(2);
    t.order = {41, 12, 53, 83};
    gui.reads = gui.writes = 0;
    bool changed = t.show();
    std::cout << "COUNT rating reads=" << gui.reads << " writes=" << gui.writes << "\n";
    r.expect(changed && t.at(41) && gui.row == 1, "rated-title-moved", t);
    r.expect(t.nav.listings == 2 && t.nav.cacheDrops == 1 && !t.nav.singleCalls, "one-full-query",
             t);
  }
  {
    Library t;
    t.select(1);
    t.order = {41, 53, 83, 12};
    t.nav.nextResult = Outcome::RESULT_OK_INFO_REFRESHED;
    bool changed = t.show();
    r.expect(changed && t.at(12) && gui.row == 4 && t.nav.singleCalls == 1, "metadata-moved", t);
  }
  {
    Library t;
    t.select(3);
    t.nav.nextResult = Outcome::RESULT_OK_ART_UPDATED;
    t.nav.targeted = true;
    r.expect(t.show() && t.at(53) && t.nav.singleCalls == 1 && t.nav.listings == 1, "targeted-art",
             t);
    t.nav.targeted = false;
    t.order = {53, 12, 41, 83};
    r.expect(t.show() && t.at(53) && t.nav.singleCalls == 2 && t.nav.listings == 2, "fallback-art",
             t);
  }
  {
    Library t;
    t.select(2);
    t.nav.nextResult = Outcome::RESULT_OK_NOT_UPDATED;
    r.expect(t.show() && t.at(41) && t.nav.listings == 1, "no-change", t);
    t.nav.nextResult = Outcome::RESULT_ERROR;
    r.expect(!t.show() && t.at(41) && t.nav.listings == 1, "info-failed", t);
    t.nav.active = false;
    t.nav.nextResult = Outcome::RESULT_OK_UPDATED;
    r.expect(t.show() && t.at(41) && t.nav.listings == 1, "inactive-window", t);
  }
  {
    Library t;
    t.select(4);
    t.order = {41, 12};
    r.expect(t.show() && t.at(12) && gui.row == 2, "removed-tail-clamped", t);
  }
  {
    Library t;
    t.select(2);
    t.order = {83, 12, 53};
    r.expect(t.show() && t.at(12) && gui.row == 2, "removed-middle-fallback", t);
  }
  {
    // A skin that draws no row for the folder above (<views hideparent="movies">)
    Library t;
    t.nav.m_hideParentOf = {"tvshows", "movies"};
    t.select(2);
    r.expect(t.show() && t.at(41) && t.nav.first.Get(0)->IsParentFolder(), "folder-above-of-other-lists",
             t);
    const auto listed = t.nav.listing;
    t.nav.listing = [listed](const string& query, CFileItemList& out)
    {
      const bool good = listed(query, out);
      out.content = "movies";
      return good;
    };
    r.expect(t.show() && t.at(41) && gui.row == 1 && !t.nav.first.Get(0)->IsParentFolder() &&
                 t.nav.first.Size() == 4,
             "no-folder-above-in-a-list-with-covers", t);
    t.order = {83, 41, 12, 53};
    r.expect(t.show() && t.at(41) && gui.row == 1, "moved-title-without-the-folder-above", t);
  }
  {
    Library t;
    t.select(3);
    t.fail = true;
    r.expect(t.show() && t.nav.first.path == t.nav.GetRootPath() && gui.row == 0,
             "fallback-directory", t);
  }
  {
    Library t;
    t.select(2);
    t.nav.Leave();
    t.order = {41, 53, 83, 12};
    t.nav.OpenAgain(MOVIES);
    r.expect(t.at(41) && gui.row == 1, "return-after-playback", t);
  }
  {
    Library t;
    t.select(2);
    t.nav.Leave();
    t.order = {41, 53, 83, 12};
    t.nav.m_history.ClearPathHistory();
    t.nav.OpenAgain(MOVIES);
    r.expect(t.at(41) && gui.row == 1, "same-profile-return", t);
  }
  for (auto pref : {Mode::NEVER, Mode::ALWAYS, Mode::ON_FIRST_ENTRY})
  {
    string key = pref == Mode::NEVER ? "never" : pref == Mode::ALWAYS ? "always" : "first";
    Library t(EPISODES);
    t.nav.preference = pref;
    t.select(3);
    t.order = {53, 12, 41, 83};
    r.expect(t.show() && t.at(53) && gui.row == 1, "episode-rated-" + key, t);
    t.select(1);
    t.nav.Leave();
    t.order = {41, 53, 83, 12};
    t.nav.OpenAgain(EPISODES);
    r.expect(t.at(pref == Mode::ALWAYS ? 41 : 53), "episode-reentry-" + key, t);
  }
  {
    Library t(EPISODES);
    t.nav.preference = Mode::ALWAYS;
    t.select(3);
    // Old slot 3 now holds the first unwatched episode. It is not the edited item.
    t.order = {53, 12, 41, 83};
    r.expect(t.show() && t.at(53), "unwatched-slot-collision", t);
  }
  {
    Library t(SEASONS);
    t.nav.preference = Mode::ALWAYS;
    t.select(3);
    t.order = {12, 41, 53, 83};
    r.expect(t.show() && t.at(53), "season-unchanged-on-info", t);
    t.nav.Leave();
    t.nav.OpenAgain(SEASONS);
    r.expect(t.at(41), "season-default-on-entry", t);
  }
  {
    Library t(ASSETS);
    t.select(3);
    t.order = {12, 53, 41, 83};
    r.expect(t.show() && t.at(53), "asset-moved", t);
  }
  {
    Library t;
    t.select(3);
    t.nav.Leave();
    t.nav.m_history.SetSelectedItem(OTHER + "41", OTHER, 2);
    t.nav.m_history.AddPath(OTHER);
    CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
    r.expect(t.nav.ResetForProfile(reset) && t.nav.first.path == "?", "reset-accepted", t);
    r.expect(t.nav.m_history.GetSelectedItem(MOVIES).empty() &&
                 t.nav.m_history.GetSelectedItemIndex(MOVIES) == -1,
             "fresh-profile-selection", t);
    r.expect(t.nav.m_history.GetSelectedItem(OTHER).empty() && !t.nav.m_history.IsInHistory(OTHER),
             "fresh-profile-history", t);
    t.nav.previous = 0;
    t.nav.m_history.ClearPathHistory();
    t.order = {53, 41, 83, 12};
    t.nav.OpenAgain(MOVIES);
    r.expect(gui.row == 0, "new-profile-same-path", t);
    t.select(2);
    t.nav.Leave();
    t.order = {83, 12, 41, 53};
    t.nav.OpenAgain(MOVIES);
    r.expect(t.at(41), "new-profile-owns-history", t);
  }
  {
    Library t;
    t.select(4);
    t.nav.Leave();
    CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
    t.nav.ResetForProfile(reset);
    t.nav.previous = 0;
    t.order = {71, 72};
    t.nav.OpenAgain(MOVIES);
    r.expect(gui.row == 0, "new-profile-no-ordinal", t);
  }
  {
    Library t;
    t.select(3);
    t.nav.Leave();
    CGUIMessage other(0, 0, 0, 0);
    r.expect(!t.nav.ResetForProfile(other) && !t.nav.m_history.GetSelectedItem(MOVIES).empty(),
             "unrelated-notification", t);
  }

  {
    Library t("/media/Video/");
    t.select(2);
    t.nav.first.items[1]->path = t.folder + "Case.mkv";
    t.nav.first.items[2]->path = t.folder + "case.mkv";
    const auto list = t.nav.listing;
    t.nav.listing = [&](const string& q, CFileItemList& result)
    {
      if (!list(q, result))
        return false;
      result.items[1]->path = t.folder + "Case.mkv";
      result.items[2]->path = t.folder + "case.mkv";
      return true;
    };
    r.expect(t.show() && gui.row == 2 &&
                 t.nav.m_viewControl.GetSelectedItemPath() == t.folder + "case.mkv",
             "case-sensitive-files", t);
  }
  {
    Library t("playlistvideo://", {12, 41, 12, 83});
    t.nav.windowID = 10028;
    t.select(3);
    r.expect(t.show() && t.at(12) && gui.row == 3, "playlist-duplicate", t);
  }
  {
    Library t;
    t.select(2);
    t.order = {53, 41, 83, 12};
    const auto list = t.nav.listing;
    t.nav.listing = [&](const string& q, CFileItemList& result)
    {
      CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
      t.nav.ResetForProfile(reset);
      t.nav.previous = 0;
      return list(q, result);
    };
    r.expect(t.show() && gui.row == 0, "profile-changed-during-refresh", t);
  }
  {
    Library t;
    t.select(2);
    t.order = {53, 41, 83, 12};
    const auto list = t.nav.listing;
    t.nav.listing = [&](const string&, CFileItemList& result) { return list(OTHER, result); };
    r.expect(t.show() && gui.row == 0 && t.nav.first.path == OTHER, "folder-changed-during-refresh",
             t);
  }
  {
    Library t;
    t.select(2);
    t.nav.first.items[2]->path = t.folder + "41/?filter=old";
    t.order = {53, 83, 12, 41};
    r.expect(t.show() && gui.row == 4 && t.at(41), "history-filter-normalization", t);
  }
  {
    Library t(EPISODES);
    t.nav.preference = Mode::ON_FIRST_ENTRY;
    t.select(1);
    t.order = {83, 12, 41, 53};
    r.expect(t.show() && gui.row == 2 && t.at(12), "first-entry-rating-reorder", t);
  }
  {
    Library t;
    t.select(2);
    t.order = {};
    r.expect(t.show() && gui.row == 0 && t.nav.first.Size() == 1, "last-item-removed", t);
  }

  {
    Library t("/media/playlist/", {12, 41, 12, 83});
    t.select(3);
    r.expect(t.show() && t.at(12) && gui.row == 3, "repeated-file-in-browser", t);
  }
  {
    Library t;
    t.select(2);
    t.order = {41, 12, 53, 83};
    const auto list = t.nav.listing;
    t.nav.m_history.SetSelectedItem(OTHER + "12", OTHER, 1);
    t.nav.listing = [&](const string&, CFileItemList& out)
    {
      if (!list(OTHER, out))
        return false;
      out.items[1]->path = MOVIES + "41/";
      return true;
    };
    r.expect(t.show() && t.nav.first.path == OTHER && gui.row == 2, "same-title-in-another-window",
             t);
  }
  {
    Library t;
    t.select(2);
    t.order = {12, 41, 53, 83};
    const auto list = t.nav.listing;
    t.nav.listing = [&](const string& query, CFileItemList& out)
    {
      t.nav.active = false;
      return list(query, out);
    };
    gui.writes = 0;
    r.expect(t.show() && gui.writes == 1, "inactive-after-refresh", t);
  }
  {
    Library t;
    t.select(3);
    t.nav.first.items[3]->path = t.folder + "53/?filter=old";
    t.order = {12, 41, 83, 53};
    r.expect(t.show() && t.at(53) && gui.row == 4, "changed-folder-url", t);
  }
  {
    Library t(EPISODES);
    t.nav.preference = Mode::ALWAYS;
    t.select(4);
    t.order = {83, 41, 12, 53};
    r.expect(t.show() && gui.row == 1 && t.at(83), "editing-precedes-first-unwatched", t);
  }
  {
    Library t;
    t.select(1);
    t.nav.Leave();
    CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
    t.nav.ResetForProfile(reset);
    t.nav.previous = 0;
    t.nav.m_history.ClearPathHistory();
    t.order = {71, 72, 73, 12};
    t.nav.OpenAgain(MOVIES);
    r.expect(gui.row == 0, "clear-ids-across-accounts", t);
  }
  {
    Library t;
    t.select(2);
    t.order = {53, 41, 83, 12};
    const auto list = t.nav.listing;
    t.nav.listing = [&](const string& q, CFileItemList& result)
    {
      CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
      t.nav.ResetForProfile(reset);
      t.nav.previous = 0;
      // Simulate a new selection in another session while the query is outstanding.
      t.nav.m_history.SetSelectedItem(q + "83", q, 2);
      return list(q, result);
    };
    r.expect(t.show() && gui.row == 3 && t.at(83), "another-session-at-same-slot", t);
  }
  {
    Library t("/media/playlist/", {12, 41, 41, 83});
    t.select(3);
    const auto list = t.nav.listing;
    t.nav.first.items[2]->origin = 0;
    t.nav.first.items[2]->end = 120;
    t.nav.first.items[3]->origin = 120;
    t.nav.first.items[3]->end = 240;
    t.nav.listing = [&](const string& q, CFileItemList& result)
    {
      if (!list(q, result))
        return false;
      result.items[2]->origin = 120;
      result.items[2]->end = 240;
      result.items[3]->origin = 0;
      result.items[3]->end = 120;
      return true;
    };
    r.expect(t.show() && gui.row == 2 && t.nav.first.items[gui.row]->origin == 120,
             "same-file-different-segment", t);
  }
  {
    Library t(EPISODES);
    t.nav.preference = Mode::ALWAYS;
    t.select(4);
    t.order = {41, 12, 53, 83};
    const auto list = t.nav.listing;
    t.nav.listing = [&](const string& q, CFileItemList& result)
    {
      CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
      t.nav.ResetForProfile(reset);
      // The next profile has the same episode ID but prefers its first unwatched episode.
      t.nav.m_history.SetSelectedItem(q + "83", q, 4);
      return list(q, result);
    };
    r.expect(t.show() && gui.row == 1 && t.at(41), "same-key-new-profile", t);
  }
  {
    Library t;
    t.select(3);
    t.nav.nextResult = Outcome::RESULT_OK_ART_UPDATED;
    t.nav.targeted = true;
    t.nav.dialogChange = [&]()
    {
      CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
      t.nav.ResetForProfile(reset);
      t.nav.OpenAgain(MOVIES);
    };
    r.expect(t.show() && t.nav.singleCalls == 0 && t.nav.listings == 2, "dialog-profile-replaced",
             t);
    r.expect(gui.row == 0 && t.nav.m_history.GetSelectedItem(MOVIES).empty(),
             "no-old-row-after-reopen", t);
    t.select(1);
    t.nav.Leave();
    t.order = {83, 53, 41, 12};
    t.nav.OpenAgain(MOVIES);
    r.expect(gui.row == 4 && t.at(12), "new-profile-may-navigate", t);
  }
  {
    Library t;
    t.select(2);
    t.nav.dialogChange = [&]()
    {
      CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
      t.nav.ResetForProfile(reset);
      t.nav.OpenAgain(MOVIES);
    };
    r.expect(t.show() && t.nav.listings == 2 && t.nav.cacheDrops == 0, "no-foreign-reload", t);
  }
  {
    Library t;
    t.select(4);
    t.nav.m_videoShare = std::make_shared<CGUIMediaWindow::Pending>();
    t.nav.m_videoShare->path = MOVIES;
    t.nav.m_mediaOpening = 17;
    t.nav.m_listingPending = true;
    CGUIMessage reset(GUI_MSG_WINDOW_RESET, 0, 0, GUI_MSG_WINDOW_RESET);
    t.nav.ResetForProfile(reset);
    r.expect(!t.nav.m_videoShare && !t.nav.m_mediaOpening && !t.nav.m_listingPending,
             "forget-pending-folder-on-profile-change", t);
  }
  {
    Library t;
    t.select(3);
    t.order = {53, 41, 83, 12};
    const auto list = t.nav.listing;
    t.nav.listing = [&](const string& q, CFileItemList& result)
    {
      // A second navigation saved another title in the same profile.
      t.nav.m_history.SetSelectedItem(q + "83", q, 2);
      return list(q, result);
    };
    r.expect(t.show() && gui.row == 3 && t.at(83), "selection-changed-during-query", t);
  }
  if (r.labels.size() != 55)
    throw std::logic_error("unexpected number of selection checks");
  std::cout << "LIBRARY SELECTION " << (r.bad ? "FAILED" : "PASSED") << " (" << r.bad
            << " failed)\n";
  return r.bad ? 1 : 0;
}
