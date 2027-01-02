// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The versions and the extras of a movie that is not in the library (issue 57): the window of its information opens for
// a movie of an add-on too, and asking there for its versions ended Kodi. They are asked for only of a video of the
// library, the user is told where there are none, and the window of the versions always has a selected item, with an
// empty list and with one that the movie is not in. The functions are those of the source; the rest is a stand-in.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace
{
int checks, failed;
void Check(bool good, const char* what)
{
  ++checks;
  failed += good ? 0 : 1;
  printf("%s: %s\n", good ? "ok" : "FAIL", what);
}
} // namespace

struct CVideoInfoTag
{
  int m_iDbId{-1};
};
struct CFileItem
{
  CFileItem() = default;
  explicit CFileItem(int id) : video(true) { tag.m_iDbId = id; }
  bool video{false};
  CVideoInfoTag tag;
  bool HasVideoInfoTag() const { return video; }
  // (as Kodi's: asked for, it is there)
  CVideoInfoTag* GetVideoInfoTag()
  {
    video = true;
    return &tag;
  }
};
struct CFileItemList : std::vector<std::shared_ptr<CFileItem>>
{
  bool IsEmpty() const { return empty(); }
  std::shared_ptr<CFileItem> Get(int i) const { return at(i); }
};

int told, opened;
struct CLog
{
  template<typename... A>
  static void LogF(int, const char*, A&&...)
  {
  }
};
constexpr int LOGINFO = 1, LOGERROR = 2;
struct Strings
{
  std::string Get(int id) const { return std::to_string(id); }
};
struct Resources
{
  Strings GetLocalizeStrings() const { return {}; }
};
struct CGUIDialogKaiToast
{
  enum Kind
  {
    Info
  };
  static void QueueNotification(Kind, const std::string& heading, const std::string& text)
  {
    told = std::stoi(heading);
    Check(text == "10005", "the user is told that they are not available");
  }
};
enum
{
  WINDOW_DIALOG_MANAGE_VIDEO_VERSIONS,
  WINDOW_DIALOG_MANAGE_VIDEO_EXTRAS
};

struct CGUIDialogVideoManager
{
  virtual ~CGUIDialogVideoManager() = default;
  static bool IsManageable(const std::shared_ptr<CFileItem>& item, int heading);
  void SetSelectedVideoAsset(const std::shared_ptr<CFileItem>& asset);
  void UpdateControls() { ++updated; }
  void SetVideoAsset(const std::shared_ptr<CFileItem>&) {}
  void Open() { ++opened; }
  bool HasUpdatedItems() const { return true; }

  int updated{0};
  std::unique_ptr<CFileItemList> m_videoAssetsList{std::make_unique<CFileItemList>()};
  std::shared_ptr<CFileItem> m_selectedVideoAsset;
};
struct CGUIDialogVideoManagerVersions : CGUIDialogVideoManager
{
  static bool ManageVideoVersions(const std::shared_ptr<CFileItem>& item);
};
struct CGUIDialogVideoManagerExtras : CGUIDialogVideoManager
{
  static bool ManageVideoExtras(const std::shared_ptr<CFileItem>& item);
};
struct Windows
{
  template<typename T>
  T* GetWindow(int) const
  {
    static T window;
    return &window;
  }
};
struct Gui
{
  Windows GetWindowManager() const { return {}; }
};
struct CServiceBroker
{
  static Resources GetResourcesComponent() { return {}; }
  static Gui* GetGUI()
  {
    static Gui gui;
    return &gui;
  }
};

#include "assets.inc"

int main()
{
  const auto inLibrary = std::make_shared<CFileItem>(7);
  const auto ofAnAddon = std::make_shared<CFileItem>(-1);
  const auto noVideo = std::make_shared<CFileItem>();
  using Ask = bool (*)(const std::shared_ptr<CFileItem>&);
  const Ask asks[] = {CGUIDialogVideoManagerVersions::ManageVideoVersions, CGUIDialogVideoManagerExtras::ManageVideoExtras};
  const int headings[] = {40210, 40211};
  for (int i = 0; i < 2; ++i)
  {
    told = opened = 0;
    Check(asks[i](inLibrary) && opened == 1 && told == 0, "a movie of the library: its window opens");
    for (const auto& item : {ofAnAddon, noVideo, std::shared_ptr<CFileItem>{}})
    {
      told = opened = 0;
      Check(!asks[i](item) && opened == 0, "one that is not in the library: no window");
      Check(told == headings[i], "... and it is said of what was asked for");
    }
  }

  CGUIDialogVideoManager window;
  window.SetSelectedVideoAsset(std::make_shared<CFileItem>());
  Check(window.m_selectedVideoAsset != nullptr, "an empty list: an item is selected");
  Check(window.m_selectedVideoAsset && window.m_selectedVideoAsset->GetVideoInfoTag()->m_iDbId == -1, "... of no id");
  Check(window.updated == 1, "... and the buttons are as it says");
  window.m_videoAssetsList->push_back(std::make_shared<CFileItem>(3));
  window.m_videoAssetsList->push_back(std::make_shared<CFileItem>(7));
  window.m_selectedVideoAsset = nullptr;
  window.SetSelectedVideoAsset(ofAnAddon);
  Check(window.m_selectedVideoAsset == window.m_videoAssetsList->Get(0), "one that is not in the list: the first of it");
  window.SetSelectedVideoAsset(inLibrary);
  Check(window.m_selectedVideoAsset == window.m_videoAssetsList->Get(1), "one that is: that one");
  printf("ASSETS %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
