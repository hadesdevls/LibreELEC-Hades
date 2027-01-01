// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The GUI keeps the timeline of the frame it started to draw, even
// when the player changes the marks or closes the movie in the meantime.
#include "ServiceBroker.h"
#include "cores/DataCacheCore.h"
#include "cores/EpisodeTimeline.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

CDataCacheCore& CServiceBroker::GetDataCacheCore()
{
  static CDataCacheCore cache;
  return cache;
}

int main()
{
  using namespace std::chrono_literals;
  int failed = 0;
  auto check = [&](bool ok, const char* text)
  {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", text);
    failed += !ok;
  };
  auto& cache = CDataCacheCore::GetInstance();
  auto empty = [&]
  {
    return cache.GetEditList()->empty() && cache.GetCuts()->empty() &&
           cache.GetSceneMarkers()->empty() && cache.GetChapters()->empty() &&
           cache.GetBookmarks()->empty();
  };
  check(empty(), "a new cache has no marks");
  cache.SetEditList({{1s, 2s, EDL::Action::MUTE}});
  cache.SetCuts({3s});
  cache.SetSceneMarkers({4s});
  cache.SetChapters({{"Opening", 5}, {"Closing", 6}});
  cache.SetBookmarks({7s});
  const auto edits = cache.GetEditList();
  const auto cuts = cache.GetCuts();
  const auto scenes = cache.GetSceneMarkers();
  const auto chapters = cache.GetChapters();
  const auto bookmarks = cache.GetBookmarks();
  check(edits == cache.GetEditList() && cuts == cache.GetCuts() &&
            scenes == cache.GetSceneMarkers() && chapters == cache.GetChapters() &&
            bookmarks == cache.GetBookmarks(),
        "reading an unchanged frame does not copy the lists");
  cache.SetChapters({{"Opening", 5}, {"Closing", 6}});
  check(cache.GetChapters() == chapters, "republishing the same chapter list does not copy it");
  cache.SetChapters({{"Opening", 5}, {"Closing", 9}});
  const auto moved = cache.GetChapters();
  check(moved != chapters && moved->back().second == 9 && chapters->back().second == 6,
        "a new chapter time makes a new frame even at the same count");
  cache.SetChapters({{"Opening", 5}, {"Credits", 9}});
  check(cache.GetChapters() != moved && cache.GetChapters()->back().first == "Credits" &&
            moved->back().first == "Closing",
        "renaming a chapter makes a new frame even at the same time");
  std::thread update([&]
  {
    cache.SetChapters({{"Only", 70}});
    cache.SetSceneMarkers({11s, 12s});
  });
  update.join();
  const auto changed = cache.GetChapters();
  check(changed->size() == 1 && changed->front().first == "Only" && changed->front().second == 70,
        "the new frame sees the new chapter");
  check(cache.GetSceneMarkers()->size() == 2 && cache.GetSceneMarkers()->back() == 12s,
        "the new frame sees the new scenes");
  check(edits == cache.GetEditList() && cuts == cache.GetCuts() && bookmarks == cache.GetBookmarks(),
        "changing a chapter and two scenes leaves the other lists alone");

  std::thread close([&] { cache.Reset(); });
  close.join();
  check(empty(), "no marks carry over after a reset");
  check(chapters->size() == 2 && chapters->front().first == "Opening" &&
            chapters->back().first == "Closing" && chapters->back().second == 6,
        "the earlier frame still has both chapters");
  check(edits->size() == 1 && edits->front().start == 1s && edits->front().end == 2s &&
            edits->front().action == EDL::Action::MUTE,
        "the edit keeps its action and times");
  check(cuts->size() == 1 && cuts->front() == 3s, "the cut keeps its position");
  check(scenes->size() == 1 && scenes->front() == 4s, "the old scene keeps its position");
  check(bookmarks->size() == 1 && bookmarks->front() == 7s, "the bookmark keeps its position");

  // Two files can have the same edits. Each reader keeps the coordinates
  // of its own file, even if the player changes files at a cut boundary.
  using Clock = EDL::EpisodeTimeline;
  const std::vector<EDL::Edit> edition{{0ms, 10500ms}, {12400ms, 13900ms}, {18s, 20s}};
  cache.SetEditList(edition, std::make_shared<const Clock>(72, 20s, edition));
  const auto first = cache.GetEpisodeTimeline();
  check(first && first == cache.GetEpisodeTimeline() && first->Matches(72) &&
            first->InFile(1900ms) == 13900ms,
        "the saved episode mark uses the first retained frame after the cut");
  std::thread replace([&]
  {
    cache.SetEditList(edition, std::make_shared<const Clock>(73, 20s, edition));
  });
  replace.join();
  const std::weak_ptr<const Clock> second = cache.GetEpisodeTimeline();
  {
    const auto current = second.lock();
    check(current && current->Matches(73) && !current->Matches(72) &&
              current->Seek(13000ms) == 13900ms && current->InPlayer(13900ms) == 1900ms,
          "identical cuts on a new file replace the episode timeline");
  }
  cache.SetEditList(edition);
  check(!cache.GetEpisodeTimeline() && second.expired() &&
            cache.GetEditList()->size() == edition.size(),
        "ordinary edits release the previous episode timeline even when the edits match");

  const std::vector<EDL::Edit> uncut;
  cache.SetEditList(uncut, std::make_shared<const Clock>(74, 20s, uncut));
  auto last = cache.GetEpisodeTimeline();
  const std::weak_ptr<const Clock> released = last;
  check(last && last->Matches(74) && cache.GetEditList()->empty(),
        "an uncut episode can still have its own timeline");
  std::thread resetEpisode([&] { cache.Reset(); });
  resetEpisode.join();
  check(!cache.GetEpisodeTimeline(), "reset clears the current episode timeline");
  check(first && first->Matches(72) && first->Seek(20s) == 17999ms && last &&
            last->Matches(74) && last->InFile(1900ms) == 1900ms,
        "readers keep the edited and uncut coordinates after reset");
  last.reset();
  check(released.expired(), "the last reader releases the timeline after reset");

  std::printf("TIMELINE-LISTS %s\n", failed ? "FAILED" : "PASSED");
  return failed ? 1 : 0;
}
