// SPDX-License-Identifier: GPL-2.0-or-later
// The real readers, writers and tag slots with stand-in metadata objects.
// Force both first callers to finish construction in reverse order.

#include "utils/Artwork.h"

#include <any>
#include <atomic>
#include <deque>
#include <iostream>
#include <latch>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

struct CArchive
{
  bool writing{true};
  std::deque<std::any> fields;
  bool IsStoring() const { return writing; }
  template<typename T>
  void operator<<(T value)
  {
    fields.emplace_back(std::move(value));
  }
  template<typename T>
  void operator>>(T& value)
  {
    value = std::any_cast<T>(fields.front());
    fields.pop_front();
  }
};

struct CGUIListItem
{
  using GUIIconOverlay = int;
  using CVariant = bool;
  std::map<std::string, bool> m_mapProperties;
  bool m_bIsFolder{false}, m_bSelected{false};
  int m_currentItem{1}, m_overlayIcon{0};
  std::string m_strLabel, m_strLabel2, m_sortLabel;
  void FreeMemory() {}
  CGUIListItem& operator=(const CGUIListItem& item);
  void Archive(CArchive& ar);
#include "art.inc"
  // Layout updates must be able to read artwork immediately.
  void SetInvalid() { (void)GetArt("thumb"); }
  void SetProperty(const std::string&, bool) {}
};
#include "images.inc"

struct Race
{
  std::latch entered{1};
  std::latch published{1};
};

struct Tag
{
  static inline thread_local Race* wait = nullptr;
  int value{0};
  Tag()
  {
    if (wait)
    {
      wait->entered.count_down();
      wait->published.wait();
    }
    value = 123;
  }
};
struct CVideoInfoTag : Tag {};
struct CPictureInfoTag : Tag {};
namespace MUSIC_INFO
{
struct CMusicInfoTag : Tag {};
}
namespace KODI::GAME
{
struct CGameInfoTag : Tag {};
}
using KODI::GAME::CGameInfoTag;
struct Recording : CVideoInfoTag {};

struct CFileItem
{
  ~CFileItem();
  std::shared_ptr<Recording> m_pvrRecordingInfoTag;
#include "tag.inc"
  void Copy(const CFileItem& item);
};
#include "tags.inc"

void CFileItem::Copy(const CFileItem& item)
{
#include "copy.inc"
}

template<typename Getter>
bool CheckTag(Getter get)
{
  Race race;
  CFileItem item;
  if (get(std::as_const(item)))
    return false;

  decltype(get(item)) slow = nullptr;
  std::thread first([&]()
  {
    Tag::wait = &race;
    slow = get(item);
  });
  race.entered.wait();
  auto* fast = get(item);
  const auto* visible = get(std::as_const(item));
  race.published.count_down();
  first.join();
  if (slow != fast || visible != fast || fast != get(std::as_const(item)) || fast->value != 123)
    return false;

  CFileItem copy;
  copy.Copy(item);
  auto* duplicate = get(copy);
  fast->value = 456;
  if (duplicate == fast || duplicate->value != 123)
    return false;
  copy.Copy(item);
  if (duplicate != get(copy) || duplicate->value != 456)
    return false;
  copy.Copy(CFileItem{});
  return !get(std::as_const(copy));
}

int main()
{
  int failures = 0;
  const auto check = [&](bool pass, const char* name)
  {
    std::cout << (pass ? "ok " : "FAIL ") << name << std::endl;
    failures += !pass;
  };

  check(CheckTag([](auto& item) { return item.GetMusicInfoTag(); }), "music tag");
  check(CheckTag([](auto& item) { return item.GetVideoInfoTag(); }), "video tag");
  check(CheckTag([](auto& item) { return item.GetPictureInfoTag(); }), "picture tag");
  check(CheckTag([](auto& item) { return item.GetGameInfoTag(); }), "game tag");
  CFileItem pvr;
  pvr.m_pvrRecordingInfoTag = std::make_shared<Recording>();
  check(pvr.HasVideoInfoTag() && pvr.GetVideoInfoTag() == pvr.m_pvrRecordingInfoTag.get() &&
            std::as_const(pvr).GetVideoInfoTag() == pvr.GetVideoInfoTag(),
        "recording remains the authoritative video tag");

  CGUIListItem item;
  item.SetArt("poster", "old");
  item.SetArtFallback("thumb", "poster");
  const auto& snapshot = item.GetArt();
  item.SetArt("poster", "picked");
  check(snapshot.at("poster") == "old", "snapshot survives an edit");
  check(item.GetArt("thumb") == "picked", "fallback follows the latest poster");
  const auto& self = item;
  item = self;
  CGUIListItem copy;
  copy = item;
  item.ClearArt();
  check(copy.GetArt("thumb") == "picked", "self-assignment and independent copy with fallbacks");
  CArchive ar;
  copy.Archive(ar);
  ar.writing = false;
  CGUIListItem restored;
  restored.Archive(ar);
  check(ar.fields.empty() && restored.GetArt("thumb") == "picked", "artwork archive round trip");
  item.SetArt("poster", "other");
  check(!item.HasArt("thumb"), "a clear removes fallbacks");
  item.ClearArt();
  if (failures)
    return 1;

  // Read two URLs at once while the loader replaces both together. A reader
  // must see either pair in full. Each operation here runs on the real maps.
  std::latch start{2};
  std::atomic<bool> consistent{true};
  std::thread loader([&]()
  {
    start.arrive_and_wait();
    for (int i = 0; i < 4096; ++i)
    {
      const std::string name = std::to_string(i);
      item.SetArtFallback("thumb", "season.poster");
      item.AppendArt({{"poster", name}, {"fanart", name}}, "season");
    }
  });
  start.arrive_and_wait();
  for (int i = 0; i < 4096; ++i)
  {
    const auto images = item.GetArt();
    if (!images.empty() && (images.size() != 2 || images.at("season.fanart") != images.at("season.poster")))
      consistent = false;
    (void)item.GetArt("thumb");
  }
  loader.join();
  check(consistent && item.GetArt("thumb") == "4095", "4096 concurrent reads and artwork batches");
  if (!failures)
    std::cout << "ITEM PUBLICATION PASSED\n";
  return failures ? 1 : 0;
}
