// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// A folder of Kodi itself as a row of Home (windows/HomeFolder.cpp): what is asked of the disk, of the library and of the
// view of the Videos window, and what each entry is in the end. All of them are in memory here.
#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

using Strings = std::vector<std::string>;
Strings calls; // what was asked of Kodi, in its order
constexpr int WINDOW_VIDEO_NAV = 10025;
const std::string MediaTypeMovie = "movie", MediaTypeTvShow = "tvshow";
enum class SortBy { NONE, LABEL, DATE };
enum class SortOrder { ASCENDING, DESCENDING };
struct SortDescription { SortBy sortBy{SortBy::DATE}; int sortAttributes{3}; };

struct Tag
{
  int m_iDbId{-1};
  std::string m_type, m_strFileNameAndPath;
};
struct CFileItem
{
  std::string path, label;
  bool folder{}, parent{}, formatted{};
  Tag tag;
  bool tagged{};
  const std::string& GetPath() const { return path; }
  void SetPath(const std::string& p) { path = p; }
  bool IsFolder() const { return folder; }
  void SetFolder(bool f) { folder = f; }
  bool IsParentFolder() const { return parent; }
  bool IsLabelPreformatted() const { return formatted; }
  Tag* GetVideoInfoTag() { tagged = true; return &tag; }
};
struct CFileItemList : std::vector<std::shared_ptr<CFileItem>>
{
  std::string content;
  SortBy sorted{SortBy::LABEL};
  int Size() const { return static_cast<int>(size()); }
  void Remove(int i) { erase(begin() + i); }
  const std::string& GetContent() const { return content; }
  void Stack() { calls.push_back("stack"); }
  SortBy GetSortMethod() const { return sorted; }
  void ClearSortState() { sorted = SortBy::NONE; }
  void Sort(SortBy by, SortOrder order, int attributes)
  {
    if (by == SortBy::DATE && order == SortOrder::DESCENDING && attributes == 3 && sorted == SortBy::NONE)
      calls.push_back("sort");
  }
};

// What there is, for each check
struct
{
  bool there{true}, stacks{true}, open{true}, view{true}, shows{}, scraper{true};
  CFileItemList items;
} now;
namespace XFILE
{
enum { DIR_FLAG_DEFAULTS, DIR_FLAG_BYPASS_CACHE };
struct CDirectory
{
  static bool GetDirectory(const std::string& path, CFileItemList& items, const std::string& mask, int flags)
  {
    calls.push_back(path + " " + mask + (flags == DIR_FLAG_BYPASS_CACHE ? " fresh" : ""));
    items = now.items;
    return now.there;
  }
};
} // namespace XFILE
struct CSettings
{
  enum { SETTING_MYVIDEOS_STACKVIDEOS };
  bool GetBool(int) const { return now.stacks; }
};
struct CServiceBroker
{
  Strings m_videoExcludeFromListingRegExps{"sample"};
  static CServiceBroker& GetFileExtensionProvider() { static CServiceBroker broker; return broker; }
  std::string GetVideoExtensions() const { return ".mkv"; }
  static CServiceBroker* GetSettingsComponent() { return &GetFileExtensionProvider(); }
  CServiceBroker* GetAdvancedSettings() { return this; }
  CSettings* GetSettings() { static CSettings settings; return &settings; }
};
struct CUtil
{
  static bool ExcludeFileOrFolder(const std::string& path, const Strings& words, void*)
  {
    return std::ranges::any_of(words, [&](const auto& word) { return path.find(word) != std::string::npos; });
  }
};
namespace ADDON
{
enum class ContentType { MOVIES, TVSHOWS };
struct Scraper { ContentType Content() const { return now.shows ? ContentType::TVSHOWS : ContentType::MOVIES; } };
} // namespace ADDON
struct CVideoDatabase
{
  bool Open() const { return now.open; }
  std::shared_ptr<ADDON::Scraper> GetScraperForPath(const std::string&) const
  {
    return now.scraper ? std::make_shared<ADDON::Scraper>() : nullptr;
  }
};
struct CGUIWindowVideoBase
{
  static void LoadVideoInfo(CFileItemList&, CVideoDatabase&) { calls.push_back("info"); }

protected:
  static bool StackingAvailable(const CFileItemList&) { return true; }
};
struct LABEL_MASKS { std::string m_strLabelFile, m_strLabel2File, m_strLabelFolder, m_strLabel2Folder; };
struct CLabelFormatter
{
  std::string mask;
  CLabelFormatter(const std::string& a, const std::string&) : mask(a) {}
  void FormatLabels(CFileItem* item) const { item->label = mask + item->label; }
};
struct CGUIViewState
{
  static CGUIViewState* GetViewState(int window, const CFileItemList&)
  {
    return now.view && window == WINDOW_VIDEO_NAV ? new CGUIViewState : nullptr;
  }
  void GetSortMethodLabelMasks(LABEL_MASKS& masks) const { masks = {"file ", "", "folder ", ""}; }
  SortDescription GetSortMethod() const { return {}; }
  SortOrder GetSortOrder() const { return SortOrder::DESCENDING; }
};

#include "folder.inc"

namespace
{
int bad, total;
void Is(const char* what, bool ok)
{
  ++total;
  if (!ok)
    ++bad, std::fprintf(stderr, "Folder of Home: %s\n", what);
}
const std::string videos = "/storage/videos/";
std::shared_ptr<CFileItem> Entry(const std::string& name, bool folder = false)
{
  auto item = std::make_shared<CFileItem>();
  item->path = videos + name + (folder ? "/" : "");
  item->label = name;
  item->folder = folder;
  return item;
}
struct Listed
{
  bool ok;
  CFileItemList items;
};
Listed List(std::vector<std::shared_ptr<CFileItem>> entries, const std::string& content = "")
{
  now.items.assign(entries.begin(), entries.end());
  now.items.content = content;
  now.items.sorted = SortBy::LABEL;
  calls.clear();
  Listed listed;
  listed.ok = KODI::HOME::ListFolder(videos, listed.items);
  return listed;
}
Strings Labels(const CFileItemList& items)
{
  Strings all;
  for (const auto& item : items)
    all.push_back(item->label);
  return all;
}
} // namespace

int main()
{
  auto up = Entry("..", true);
  up->parent = true;
  auto ready = Entry("Ready.mkv");
  ready->formatted = true;
  auto listed = List({up, Entry("One.mkv"), Entry("One-sample.mkv"), Entry("More", true), ready});
  Is("what the Videos window shows", listed.ok && Labels(listed.items) == Strings{"file One.mkv", "folder More", "Ready.mkv"});
  Is("what is there now, with what the library knows, in the order of the window",
     calls == Strings{videos + " .mkv fresh", "stack", "info", "sort"});
  Is("a folder has its pictures looked for", listed.items[1]->tagged && !listed.items[0]->tagged && listed.items[1]->folder &&
     listed.items[1]->path == videos + "More/");

  now.shows = true;
  List({Entry("One.mkv")});
  Is("episodes are not stacked", calls == Strings{videos + " .mkv fresh", "info", "sort"});
  now.scraper = false;
  List({Entry("One.mkv")});
  Is("nobody said what there is", calls == Strings{videos + " .mkv fresh", "stack", "info", "sort"});
  now.shows = now.stacks = false;
  now.scraper = true;
  List({Entry("One.mkv")});
  Is("stacking is off", calls == Strings{videos + " .mkv fresh", "info", "sort"});
  now.stacks = true;
  List({Entry("One.mkv")}, "movies");
  Is("a list of the library has all of it", calls == Strings{videos + " .mkv fresh", "sort"});
  now.open = false;
  Is("without the library", List({Entry("One.mkv")}).ok && calls == Strings{videos + " .mkv fresh", "sort"});
  now.open = true;
  now.view = false;
  Is("without a view", List({Entry("One.mkv")}).items[0]->label == "One.mkv");
  now.view = true;
  now.there = false;
  Is("a folder that is not there", !List({}).ok && calls.size() == 1);
  now.there = true;

  // What the library knows in a folder of its own
  const auto known = [](const std::string& type, int id, const std::string& file)
  {
    auto item = Entry("Known", true);
    item->tag = {id, type, file};
    return List({item}).items[0];
  };
  const std::string file = videos + "Known/film.mkv";
  Is("the film", known("movie", 7, file)->path == file && !known("movie", 7, file)->folder);
  Is("the series", known("tvshow", 7, "")->path == "videodb://tvshows/titles/7/" && known("tvshow", 7, "")->folder);
  Is("a film that is not in the library", known("movie", -1, file)->path == videos + "Known/" && known("movie", -1, file)->folder);
  Is("one that has no file", known("movie", 7, "")->folder && known("movie", 7, "")->path == videos + "Known/");
  Is("a season", known("season", 7, file)->path == videos + "Known/" && known("season", 7, file)->folder);

  std::printf("Folder of Home failures: %d/%d\n", bad, total);
  return bad != 0;
}
