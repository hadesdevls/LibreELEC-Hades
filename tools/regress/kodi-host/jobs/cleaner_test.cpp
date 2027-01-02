// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// cleaner_test.cpp: the cleaning of the images that nothing uses (xbmc/TextureCache.cpp of the Kodi tree: cleaner_gen.py),
// over its job manager, its queue of jobs and its timer. Two profiles have images of the same names, as they see the same
// films, and a cleaning of the first one is under way when the second one is loaded:
//  - it ends there, and clears nothing of the second one;
//  - who loads the profile waits for one image at most, not for the cleaning;
//  - the second one has its own first cleaning, a minute later, and not in some hours;
//  - the cleaning that somebody asks for in the settings ends too, if a profile is loaded from outside meanwhile;
//  - Kodi ends without waiting for it;
//  - with none of that it goes over all of them, and leaves the ones that are in use again.
// Built with the address and undefined, and with the thread sanitizer.

#include "ServiceBroker.h"
#include "jobs/JobManager.h"
#include "jobs/JobQueue.h"
#include "powermanagement/PowerState.h"
#include "threads/CriticalSection.h"
#include "threads/Timer.h"
#include "utils/log.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace
{
int g_checks = 0, g_failed = 0;

void Check(bool ok, const char* what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what);
    std::fflush(stdout);
  }
}

constexpr int IMAGES = 500;
constexpr auto ONE = 2ms; //!< what it takes to clear one

std::chrono::milliseconds g_minute{20};
std::atomic<int> g_profile{0};
std::atomic<int> g_cleanings[2];
std::mutex g_mutex;
std::set<std::string> g_images[2]; //!< the ones of each profile
std::vector<std::string> g_usedSince;

std::vector<std::string> Names()
{
  std::vector<std::string> all;
  for (int i = 0; i < IMAGES; ++i)
    all.push_back("image://film" + std::to_string(i));
  return all;
}

size_t Left(int profile)
{
  std::lock_guard lock(g_mutex);
  return g_images[profile].size();
}
} // namespace

namespace IMAGE_FILES
{
struct CleanerResult
{
  unsigned int processedCount;
  std::vector<std::string> imagesToClean;
};
class CImageCacheCleaner
{
public:
  static std::unique_ptr<CImageCacheCleaner> Create()
  {
    ++g_cleanings[g_profile];
    return std::make_unique<CImageCacheCleaner>();
  }
  CleanerResult ScanOldestCache(unsigned int) { return {400, Names()}; }
  std::vector<std::string> GetUsedImages(const std::vector<std::string>&)
  {
    std::lock_guard lock(g_mutex);
    return g_usedSince;
  }
};
} // namespace IMAGE_FILES

struct CVariant
{
  explicit CVariant(int) {}
};
struct CGUIDialogProgress
{
  std::function<void()> loop;
  int percentage = 0;
  void SetHeading(const CVariant&) {}
  void SetText(const CVariant&) {}
  void SetPercentage(int p) { percentage = p; }
  int GetPercentage() const { return percentage; }
  void Open() {}
  void ShowProgressBar(bool) {}
  void Progress() {}
  void Close() {}
  bool IsCanceled() const { return false; }
  void ProcessRenderLoop()
  {
    if (loop)
      loop();
  }
};
inline constexpr int WINDOW_DIALOG_PROGRESS = 1;
struct CGUIWindowManager
{
  CGUIDialogProgress progress;
  template<class T>
  T* GetWindow(int)
  {
    return &progress;
  }
};
class CGUIComponent
{
public:
  CGUIWindowManager windows;
  CGUIWindowManager& GetWindowManager() { return windows; }
};
CGUIComponent* CServiceBroker::GetGUI()
{
  static CGUIComponent gui;
  return &gui;
}

struct Database
{
  bool open = false;
  bool IsOpen() const { return open; }
  void Open() { open = true; }
  void Close() { open = false; }
};
struct Caching
{
  void CancelJobs() {}
};

//! The timer of the tree, which also says for how long it was last set
class Timer : public CTimer
{
public:
  using CTimer::CTimer;
  bool Start(std::chrono::milliseconds timeout)
  {
    if (!CTimer::Start(timeout))
      return false;
    set = timeout.count();
    return true;
  }
  bool Stop(bool wait)
  {
    set = 0;
    return CTimer::Stop(wait);
  }
  std::atomic<int64_t> set{0};
};

class CTextureCache : public CJobQueue, public CPowerState
{
public:
  CTextureCache() : CJobQueue(false, 1, CJob::PRIORITY_LOW_PAUSABLE), m_cleanTimer{[this]() { CleanTimer(); }} {}
  void Initialize();
  void Deinitialize();
  bool CleanAllUnusedImages();
  //! How long after the last one the next cleaning is, 0 with none set
  std::chrono::milliseconds NextCleaning() const { return std::chrono::milliseconds(m_cleanTimer.set.load()); }

private:
  void CleanTimer();
  bool ClearUnusedImage(const std::string& image, unsigned int use);
  std::chrono::milliseconds ScanOldestCache(unsigned int use);
  bool CleanAllUnusedImagesJob(CGUIDialogProgress* progress, unsigned int use);
  void ClearCachedImage(const std::string& image)
  {
    std::this_thread::sleep_for(ONE / 2);
    {
      std::lock_guard lock(g_mutex);
      g_images[g_profile].erase(image);
    }
    std::this_thread::sleep_for(ONE / 2);
  }

  std::atomic_flag m_cleaningInProgress;
  CCriticalSection m_cleanSection;
  std::atomic<unsigned int> m_use{0};
  Timer m_cleanTimer;
  CCriticalSection m_databaseSection;
  Database m_database;
  Caching m_cachingQueue;
};

#include "cleaner.inc"

namespace
{
void Fresh()
{
  g_profile = 0;
  g_cleanings[0] = g_cleanings[1] = 0;
  const auto names = Names();
  std::lock_guard lock(g_mutex);
  for (auto& images : g_images)
    images = {names.begin(), names.end()};
}

template<class Until>
bool Wait(Until until, std::chrono::milliseconds most)
{
  for (const auto end = std::chrono::steady_clock::now() + most; !until();)
  {
    if (std::chrono::steady_clock::now() > end)
      return false;
    std::this_thread::sleep_for(1ms);
  }
  return true;
}

//! As CProfileManager does it. \return how many images were cleared while it waited
size_t LoadOther(CTextureCache& cache)
{
  const size_t before = Left(0);
  cache.Deinitialize();
  const size_t waited = before - Left(0);
  g_profile = 1;
  cache.Initialize();
  return waited;
}

bool Started()
{
  return Left(0) < IMAGES - 20;
}
} // namespace

int main()
{
  CServiceBroker::RegisterJobManager(std::make_shared<CJobManager>());

  {
    Fresh();
    CTextureCache cache;
    g_minute = 20ms;
    cache.Initialize();
    Check(Wait(Started, 10s), "a cleaning starts by itself");
    g_minute = 1500ms;
    const size_t waited = LoadOther(cache);
    const size_t left = Left(0);
    Check(left > 0 && waited <= 2, "another profile is loaded: it does not wait for the cleaning");
    std::this_thread::sleep_for(ONE * 30);
    Check(Left(0) == left && Left(1) == IMAGES, "... which ends there, and clears nothing of the other one");
    Check(g_cleanings[1] == 0 && cache.NextCleaning() == g_minute, "... whose first cleaning is a minute after, as ever");
    {
      std::lock_guard lock(g_mutex);
      g_usedSince = {"image://film3", "image://film7"};
    }
    Check(Wait([&] { return cache.NextCleaning() == 16h; }, 25s), "... and the next one is in some hours");
    cache.Deinitialize();
    std::lock_guard lock(g_mutex);
    Check(g_cleanings[1] == 1 && g_images[1] == std::set<std::string>(g_usedSince.begin(), g_usedSince.end()), "... and goes over all of them but the ones that are in use again");
    g_usedSince.clear();
  }
  {
    // (asked for in the settings, with a dialog that runs the interface: a profile may be loaded from a phone)
    Fresh();
    g_minute = 1h;
    CTextureCache cache;
    cache.Initialize();
    auto& progress = CServiceBroker::GetGUI()->windows.progress;
    Check(cache.CleanAllUnusedImages() && Left(0) == 0 && progress.percentage > 90, "asked for: all of them");
    Fresh();
    bool loaded = false;
    progress.loop = [&]
    {
      if (!loaded && Started())
      {
        loaded = true;
        LoadOther(cache);
      }
    };
    Check(!cache.CleanAllUnusedImages() && loaded && Left(0) > 0 && Left(1) == IMAGES, "... and another profile is loaded meanwhile: it ends, and clears nothing of it");
    progress.loop = nullptr;
    cache.Deinitialize();
  }
  {
    Fresh();
    g_minute = 5ms;
    CTextureCache cache;
    cache.Initialize();
    Check(Wait(Started, 10s), "a cleaning is under way,");
    const size_t before = Left(0);
    CServiceBroker::GetJobManager()->CancelJobs();
    Check(Left(0) > 0 && before - Left(0) <= 2, "... and Kodi ends without waiting for it");
    cache.Deinitialize();
  }
  CServiceBroker::UnregisterJobManager();
  std::printf("IMAGE CLEANER %s: %d checks, %d failed\n", g_failed ? "FAILED" : "PASSED", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
