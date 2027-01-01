// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// largetexture_test.cpp: the large images of the GUI (posters, fanart: xbmc/GUILargeTextureManager.cpp of the Kodi
// tree) loaded by the job manager of the tree (xbmc/jobs/JobManager.cpp), with a texture cache of the test's own
// (stubs/TextureCache.h) whose fetches wait until the test lets them go, as a slow server makes them wait:
//  - an image in the cache is shown while as many fetches as may run wait at their source, and no more than that
//    many fetch at once (CJobManager::GetMaxFetchWorkers(), as many as at PRIORITY_NORMAL, where each fetch was done
//    before);
//  - each image is fetched once, and what is shown is what the cache gives, at the size asked for;
//  - an image let go of before its fetch runs, or while its cached copy is looked for, is never fetched;
//  - a cached copy that does not load is loaded once, then fetched, as before;
//  - without the cache, a file on a server waits for a fetch of its own, and a local one loads at once;
//  - fetches are not paused during playback (CJobManager::PauseJobs());
//  - (3.0.1) during playback an image that is taken out of a video (a bookmark, a chapter) waits for the one before
//    it, through the cache always, while other images are fetched beside it: one let go of while it decodes still
//    counts until it ends, one let go of before its turn, or before a worker takes it, is never decoded; with nothing
//    playing, as many at once as other images.
// Built with the sanitizers (address and undefined, and thread in a second build). Prints a line per failed check and
// PASSED or FAILED (n) last.
#include "GUILargeTextureManager.h"
#include "ServiceBroker.h"
#include "TextureCache.h"
#include "guilib/GUIComponent.h"
#include "guilib/Texture.h"
#include "jobs/JobManager.h"
#include "settings/SettingsComponent.h"
#include "windowing/WinSystem.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
  else
    std::printf("ok: %s\n", what.c_str());
}

CGUIComponent* CServiceBroker::GetGUI()
{
  static CGUIComponent gui;
  return &gui;
}
std::shared_ptr<CTextureCache> CServiceBroker::GetTextureCache()
{
  static auto cache = std::make_shared<CTextureCache>();
  return cache;
}
std::shared_ptr<CSettingsComponent> CServiceBroker::GetSettingsComponent()
{
  static auto settings = std::make_shared<CSettingsComponent>();
  return settings;
}
CWinSystemBase* CServiceBroker::GetWinSystem()
{
  static CWinSystemBase winSystem;
  return &winSystem;
}

namespace
{
constexpr unsigned int W = 300, H = 450;
constexpr auto AR = CAspectRatio::KEEP;

// what the cache and the sources do, and what was asked of them
struct World
{
  std::mutex m;
  std::condition_variable cv;
  std::set<std::string> cached; // in the cache
  std::set<std::string> corrupt; // ... whose copy does not load
  std::set<std::string> holdCheck; // looked for in the cache only once checksGo
  bool failFetch = false;
  bool checksGo = false;
  bool sourcesGo = false; // fetches and loads of files on a server wait for this
  std::map<std::string, int> checks, loads, fetches;
  int atSource = 0; // fetches and loads of files on a server running
  int maxAtSource = 0;
  int atVideo = 0; // ... those that decode a video
  int maxAtVideo = 0;
  int timeouts = 0;

  void Reset()
  {
    std::unique_lock lock(m);
    cached.clear();
    corrupt.clear();
    holdCheck.clear();
    failFetch = false;
    checksGo = sourcesGo = false;
    checks.clear();
    loads.clear();
    fetches.clear();
    atSource = maxAtSource = 0;
    atVideo = maxAtVideo = 0;
  }
  // wait for a gate of the test, at most 30 s (a test that forgets one fails, and does not hang)
  void Wait(std::unique_lock<std::mutex>& lock, const bool& gate)
  {
    if (!cv.wait_for(lock, 30s, [&] { return gate; }))
      ++timeouts;
  }
  void Go(bool& gate)
  {
    std::unique_lock lock(m);
    gate = true;
    cv.notify_all();
  }
  int Count(const std::map<std::string, int>& counts, const std::string& key)
  {
    std::unique_lock lock(m);
    const auto it = counts.find(key);
    return it == counts.end() ? 0 : it->second;
  }
  int Get(const int& value)
  {
    std::unique_lock lock(m);
    return value;
  }
};
World world;

std::string CachedPath(const std::string& url)
{
  return "cache/" + url;
}

void Install()
{
  auto cache = CServiceBroker::GetTextureCache();
  cache->check = [](const std::string& url, bool& needsRecaching)
  {
    std::unique_lock lock(world.m);
    ++world.checks[url];
    if (world.holdCheck.contains(url))
      world.Wait(lock, world.checksGo);
    needsRecaching = false;
    return world.cached.contains(url) ? CachedPath(url) : std::string();
  };
  cache->background = [](const std::string&) {};
  cache->cache = [](const std::string& url, std::unique_ptr<CTexture>* texture, unsigned int w, unsigned int h)
  {
    {
      std::unique_lock lock(world.m);
      ++world.fetches[url];
      const int video = url.rfind("image://video@", 0) == 0;
      world.maxAtSource = std::max(world.maxAtSource, ++world.atSource);
      world.maxAtVideo = std::max(world.maxAtVideo, world.atVideo += video);
      world.Wait(lock, world.sourcesGo);
      --world.atSource;
      world.atVideo -= video;
      if (world.failFetch)
        return std::string{};
      world.cached.insert(url);
      world.corrupt.erase(url);
    }
    if (texture)
      *texture = CTexture::LoadFromFile(CachedPath(url), w, h);
    return CachedPath(url);
  };
  CTexture::Loader() = [](const std::string& path, unsigned int w, unsigned int h) -> std::unique_ptr<CTexture>
  {
    std::unique_lock lock(world.m);
    ++world.loads[path];
    if (path.rfind("cache/", 0) == 0)
    {
      if (world.corrupt.contains(path.substr(6)))
        return nullptr;
    }
    else if (path.rfind("http://", 0) == 0)
    {
      // a file on a server, loaded without the cache
      world.maxAtSource = std::max(world.maxAtSource, ++world.atSource);
      world.Wait(lock, world.sourcesGo);
      --world.atSource;
      if (world.failFetch)
        return nullptr;
    }
    return std::make_unique<CTexture>(path, w, h);
  };
}

// 1: shown, 0: still loading, -1: loaded with nothing
int State(CGUILargeTextureManager& manager, const std::string& path)
{
  CTextureArray texture;
  if (!manager.GetImage(path, texture, W, H, AR, false))
    return -1;
  return texture.size() ? 1 : 0;
}
std::string From(CGUILargeTextureManager& manager, const std::string& path)
{
  CTextureArray texture;
  manager.GetImage(path, texture, W, H, AR, false);
  if (!texture.size())
    return "";
  return texture.m_textures[0]->From() + " " + std::to_string(texture.m_width) + "x" +
         std::to_string(texture.m_height);
}
template<typename F>
bool Poll(F f, std::chrono::milliseconds timeout = 20s)
{
  const auto end = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < end)
  {
    if (f())
      return true;
    std::this_thread::sleep_for(5ms);
  }
  return f();
}
void Ask(CGUILargeTextureManager& manager, const std::string& path, bool useCache = true)
{
  CTextureArray texture;
  manager.GetImage(path, texture, W, H, AR, true, useCache);
}
// every image let go of, and nothing of the manager left with the job manager
void Done(CGUILargeTextureManager& manager, const std::vector<std::string>& paths)
{
  world.Go(world.sourcesGo);
  world.Go(world.checksGo);
  CServiceBroker::GetJobManager()->RemoveCallback(&manager);
  for (const auto& p : paths)
    manager.ReleaseImage(p, W, H, AR, true);
  manager.CleanupUnusedImages(true);
}
std::string U(int i)
{
  return "http://slow.test/u" + std::to_string(i) + ".jpg";
}
std::string C(int i)
{
  return "http://slow.test/c" + std::to_string(i) + ".jpg";
}
std::string V(int i)
{
  return "image://video@film.mkv/chapter" + std::to_string(i);
}
} // namespace

int main()
{
  CServiceBroker::RegisterJobManager(std::make_shared<CJobManager>());
  Install();
  // No cache access at all if the item was released before the job started.
  {
    world.Reset();
    world.Go(world.sourcesGo);
    const auto wanted = std::make_shared<std::atomic<bool>>(false);
    const auto job = CImageLoader::VideoJob(V(0), W, H, AR, wanted);
    expect(!job->DoWork() && world.Count(world.checks, V(0)) == 0 &&
               world.Count(world.fetches, V(0)) == 0,
           "already released, no cache lookup or video decode");
  }

  // A video job checks the cache a second time. Drop the last reference during
  // that lookup or a failed read of the cached copy, before decoding the video.
  for (const bool corrupt : {false, true})
  {
    world.Reset();
    world.Go(world.sourcesGo);
    const auto wanted = std::make_shared<std::atomic<bool>>(true);
    auto cache = CServiceBroker::GetTextureCache();
    const auto check = cache->check;
    const auto load = CTexture::Loader();
    if (corrupt)
    {
      world.cached.insert(V(0));
      world.corrupt.insert(V(0));
      CTexture::Loader() = [load, wanted](const std::string& path, unsigned int w, unsigned int h)
      {
        *wanted = false;
        return load(path, w, h);
      };
    }
    else
    {
      cache->check = [check, wanted](const std::string& path, bool& recheck)
      {
        *wanted = false;
        return check(path, recheck);
      };
    }
    const auto job = CImageLoader::VideoJob(V(0), W, H, AR, wanted);
    const bool loaded = job->DoWork();
    cache->check = check;
    CTexture::Loader() = load;
    expect(!*wanted && !loaded && !job->m_texture && world.Count(world.checks, V(0)) == 1 &&
               world.Count(world.loads, CachedPath(V(0))) == (corrupt ? 1 : 0) &&
               world.Count(world.fetches, V(0)) == 0,
           corrupt ? "released during a failed cache read, no video decode"
                   : "released during the last cache lookup, no video decode");
  }
  world.Reset();

  const int limit = static_cast<int>(CJobManager::GetMaxFetchWorkers());
  // the allowance of PRIORITY_NORMAL, where each image was fetched before, measured: more jobs than it may run, until
  // no more start
  {
    std::atomic<int> running{0}, peak{0}, finished{0};
    std::atomic<bool> go{false};
    for (int i = 0; i < 16; ++i)
      CServiceBroker::GetJobManager()->Submit(
          [&]
          {
            const int now = ++running;
            for (int was = peak; now > was && !peak.compare_exchange_weak(was, now);)
              ;
            while (!go)
              std::this_thread::sleep_for(1ms);
            --running;
            ++finished;
          },
          CJob::PRIORITY_NORMAL);
    Poll([&] { return running > 0; }, 5s);
    std::this_thread::sleep_for(500ms);
    const int normal = peak;
    go = true;
    Poll([&] { return finished == 16; });
    expect(limit == normal, "as many fetches at once (" + std::to_string(limit) + ") as jobs at PRIORITY_NORMAL (" +
                                std::to_string(normal) + "), where they were made before");
  }

  // ---- cached images while slow fetches wait at their source; as many fetches at once as before, no more
  {
    world.Reset();
    CGUILargeTextureManager manager;
    std::vector<std::string> all;
    {
      std::unique_lock lock(world.m);
      for (int i = 0; i < 6; ++i)
        world.cached.insert(C(i));
    }
    // (the order of a list whose first images are not cached)
    for (int i = 0; i < 2 * limit; ++i)
      all.push_back(U(i));
    for (int i = 0; i < 6; ++i)
      all.push_back(C(i));
    for (const auto& p : all)
      Ask(manager, p);
    const auto start = std::chrono::steady_clock::now();
    expect(Poll([&] { return world.Get(world.atSource) == limit; }, 5s),
           std::to_string(limit) + " fetches at their source, waiting");
    const bool shown = Poll(
        [&]
        {
          for (int i = 0; i < 6; ++i)
            if (State(manager, C(i)) != 1)
              return false;
          return true;
        },
        5s);
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    expect(shown, "the 6 cached images shown (" + std::to_string(ms) + " ms) while the fetches wait");
    expect(!Poll([&] { return world.Get(world.maxAtSource) > limit; }, 300ms),
           "as many fetches at once as at PRIORITY_NORMAL, no more (" + std::to_string(world.Get(world.maxAtSource)) +
               ")");
    int notYet = 0;
    for (int i = 0; i < 2 * limit; ++i)
      notYet += State(manager, U(i)) == 0;
    expect(notYet == 2 * limit, "the images not cached are not shown before their fetch (" +
                                    std::to_string(notYet) + " of " + std::to_string(2 * limit) + ")");
    world.Go(world.sourcesGo);
    const bool fetched = Poll(
        [&]
        {
          for (int i = 0; i < 2 * limit; ++i)
            if (State(manager, U(i)) != 1)
              return false;
          return true;
        });
    expect(fetched, "every image not cached shown once fetched");
    bool once = true, same = true, looked = true;
    for (int i = 0; i < 2 * limit; ++i)
    {
      once = once && world.Count(world.fetches, U(i)) == 1;
      same = same && From(manager, U(i)) == CachedPath(U(i)) + " 300x450";
    }
    for (int i = 0; i < 6; ++i)
    {
      once = once && world.Count(world.fetches, C(i)) == 0;
      same = same && From(manager, C(i)) == CachedPath(C(i)) + " 300x450";
      looked = looked && world.Count(world.checks, C(i)) == 1 && world.Count(world.loads, CachedPath(C(i))) == 1;
    }
    expect(once, "each image not cached fetched once, and none of the cached ones");
    expect(same, "each image shown as the cache gives it, at the size asked for");
    expect(looked, "each cached image looked for and loaded once");
    expect(world.Get(world.maxAtSource) == limit,
           "never more than " + std::to_string(limit) + " fetches at once (" +
               std::to_string(world.Get(world.maxAtSource)) + ")");
    Done(manager, all);
  }

  // ---- an image let go of while its fetch waits for its turn is never fetched
  {
    world.Reset();
    CGUILargeTextureManager manager;
    std::vector<std::string> all;
    for (int i = 0; i < limit; ++i)
      all.push_back(U(i));
    for (const auto& p : all)
      Ask(manager, p);
    expect(Poll([&] { return world.Get(world.atSource) == limit; }, 5s), "every fetch at its source");
    const std::string x = "http://slow.test/away.jpg";
    Ask(manager, x);
    Poll([&] { return world.Count(world.checks, x) == 1; }, 5s);
    // (the time for its lookup to hand it over to a fetch, which waits for a turn)
    std::this_thread::sleep_for(200ms);
    manager.ReleaseImage(x, W, H, AR, true);
    world.Go(world.sourcesGo);
    Poll(
        [&]
        {
          for (const auto& p : all)
            if (State(manager, p) != 1)
              return false;
          return true;
        });
    std::this_thread::sleep_for(300ms);
    expect(world.Count(world.fetches, x) == 0 && world.Count(world.checks, x) == 1,
           "an image let go of while its fetch waited is not fetched (fetches " +
               std::to_string(world.Count(world.fetches, x)) + ", lookups " +
               std::to_string(world.Count(world.checks, x)) + ")");
    Done(manager, all);
  }

  // ---- an image let go of while its cached copy is looked for is never fetched
  {
    world.Reset();
    CGUILargeTextureManager manager;
    const std::string y = "http://slow.test/scrolled.jpg";
    {
      std::unique_lock lock(world.m);
      world.holdCheck.insert(y);
    }
    Ask(manager, y);
    Poll([&] { return world.Count(world.checks, y) == 1; }, 5s);
    manager.ReleaseImage(y, W, H, AR, true);
    world.Go(world.checksGo);
    world.Go(world.sourcesGo);
    std::this_thread::sleep_for(500ms);
    expect(world.Count(world.fetches, y) == 0,
           "an image let go of during its lookup is not fetched (" + std::to_string(world.Count(world.fetches, y)) +
               ")");
    Done(manager, {});
  }

  // ---- a cached copy that does not load: loaded once, then fetched, as before
  {
    world.Reset();
    CGUILargeTextureManager manager;
    const std::string z = "http://slow.test/spoilt.jpg";
    {
      std::unique_lock lock(world.m);
      world.cached.insert(z);
      world.corrupt.insert(z);
    }
    world.Go(world.sourcesGo);
    Ask(manager, z);
    expect(Poll([&] { return State(manager, z) == 1; }), "an image whose cached copy does not load shown");
    expect(world.Count(world.loads, CachedPath(z)) == 2 && world.Count(world.checks, z) == 1 &&
               world.Count(world.fetches, z) == 1 && From(manager, z) == CachedPath(z) + " 300x450",
           "... its copy loaded once, then fetched once and loaded (loads " +
               std::to_string(world.Count(world.loads, CachedPath(z))) + ", lookups " +
               std::to_string(world.Count(world.checks, z)) + ", fetches " +
               std::to_string(world.Count(world.fetches, z)) + ")");
    Done(manager, {z});
  }

  // ---- without the cache: a file on a server waits for a fetch of its own; a local one loads at once
  {
    world.Reset();
    CGUILargeTextureManager manager;
    std::vector<std::string> all;
    for (int i = 0; i < limit; ++i)
      all.push_back(U(i));
    for (const auto& p : all)
      Ask(manager, p);
    expect(Poll([&] { return world.Get(world.atSource) == limit; }, 5s), "every fetch at its source");
    const std::string remote = "http://slow.test/uncached.jpg", local = "/storage/local.png";
    Ask(manager, remote, false);
    Ask(manager, local, false);
    expect(Poll([&] { return State(manager, local) == 1; }, 5s) && From(manager, local) == local + " 300x450",
           "a local file without the cache shown while the fetches wait");
    std::this_thread::sleep_for(200ms);
    expect(world.Count(world.loads, remote) == 0 && State(manager, remote) == 0,
           "a file on a server without the cache waits for a fetch of its own (" +
               std::to_string(world.Count(world.loads, remote)) + " loads begun)");
    world.Go(world.sourcesGo);
    expect(Poll([&] { return State(manager, remote) == 1; }) && From(manager, remote) == remote + " 300x450" &&
               world.Count(world.loads, remote) == 1 && world.Count(world.fetches, remote) == 0,
           "... then loaded once, from where it is");
    expect(world.Get(world.maxAtSource) == limit, "never more than " + std::to_string(limit) + " at the source (" +
                                                      std::to_string(world.Get(world.maxAtSource)) + ")");
    all.push_back(remote);
    all.push_back(local);
    Done(manager, all);
  }

  // ---- during playback (pausable jobs paused) an image is still fetched
  {
    world.Reset();
    world.Go(world.sourcesGo);
    CGUILargeTextureManager manager;
    CServiceBroker::GetJobManager()->PauseJobs();
    const std::string v = "http://slow.test/osd.jpg";
    Ask(manager, v);
    expect(Poll([&] { return State(manager, v) == 1; }, 5s), "an image fetched while pausable jobs are paused");
    CServiceBroker::GetJobManager()->UnPauseJobs();
    Done(manager, {v});
  }

  // A second view can fill the cache while the first is still fetching the same image.
  // Hold the first fetch until the other decode is available, then let it fail.
  enum class Case { Keep, OtherPath, TooLarge, CenterSource, Released, Uncached, CenterTarget, Scale };
  for (const auto scenario : {Case::Keep, Case::OtherPath, Case::TooLarge, Case::CenterSource,
                              Case::Released, Case::Uncached, Case::CenterTarget, Case::Scale})
  {
    world.Reset();
    CGUILargeTextureManager manager;
    const bool useCache = scenario != Case::Uncached;
    const std::string path = useCache ? "image://emby@sample/" : "http://slow.test/cover.jpg";
    const std::string other = scenario == Case::OtherPath ? "image://emby@another/" : path;
    const unsigned int width = scenario == Case::TooLarge ? W * 2 : W;
    const unsigned int height = scenario == Case::TooLarge ? H * 2 : H;
    const auto first = scenario == Case::CenterTarget ? CAspectRatio::CENTER
                       : scenario == Case::Scale      ? CAspectRatio::SCALE
                                                      : AR;
    const auto aspect = scenario == Case::CenterSource ? CAspectRatio::CENTER
                        : scenario == Case::Scale      ? AR
                                                       : CAspectRatio::SCALE;
    const bool matching = scenario == Case::Keep || scenario == Case::Scale;
    const std::string label = "late artwork " + std::to_string(static_cast<int>(scenario)) + ": ";
    CTextureArray result;
    manager.GetImage(path, result, W, H, first, true, useCache);
    expect(Poll([&] { return world.Get(world.atSource) == 1; }, 5s), label + "first fetch waits");
    {
      std::unique_lock lock(world.m);
      world.cached.insert(other);
      world.failFetch = true;
    }
    CTextureArray ready;
    manager.GetImage(other, ready, width, height, aspect, true);
    expect(Poll([&]
                {
                  return manager.GetImage(other, ready, width, height, aspect, false) &&
                         ready.size() == 1;
                }, 5s),
           label + "second view has pixels");
    const auto* pixels = ready.size() ? ready.m_textures[0].get() : nullptr;
    if (scenario == Case::Released)
      manager.ReleaseImage(other, width, height, aspect, true);
    world.Go(world.sourcesGo);
    bool accepted = false;
    expect(Poll([&]
                {
                  accepted = manager.GetImage(path, result, W, H, first, false, useCache);
                  return !accepted || result.size();
                }, 5s),
           label + "first lookup finished");
    expect(matching ? accepted && result.size() == 1 && result.m_textures[0].get() == pixels
                    : !accepted && !result.size(),
           label + "only live, matching decodes are shared");
    if (scenario != Case::Released)
      manager.ReleaseImage(other, width, height, aspect, true);
    ready.Free();
    if (matching)
    {
      CTextureArray again;
      expect(manager.GetImage(path, again, W, H, first, false) && again.size() == 1 &&
                 again.m_textures[0].get() == pixels && again.m_width == W && again.m_height == H,
             label + "pixels survive the other view closing");
    }
    expect(world.Count(world.fetches, path) == (useCache ? 1 : 0) &&
               world.Count(world.loads, path) == (useCache ? 0 : 1) &&
               world.Count(world.loads, CachedPath(other)) == 1,
           label + "no extra reads");
    manager.ReleaseImage(path, W, H, first, true);
    Done(manager, {});
  }

  // ---- (3.0.1) images out of a video with nothing playing: as many at once as any other image
  {
    world.Reset();
    CGUILargeTextureManager manager;
    std::vector<std::string> all;
    for (int i = 0; i < 2 * limit; ++i)
      all.push_back(V(i));
    for (const auto& p : all)
      Ask(manager, p);
    expect(Poll([&] { return world.Get(world.atVideo) == limit; }, 5s),
           "with nothing playing, " + std::to_string(limit) + " videos decoded at once, as before");
    world.Go(world.sourcesGo);
    expect(Poll(
               [&]
               {
                 for (const auto& p : all)
                   if (State(manager, p) != 1)
                     return false;
                 return true;
               }) &&
               world.Get(world.maxAtVideo) == limit,
           "... and no more, and each one shown");
    Done(manager, all);
  }

  // (from here on something plays)
  CServiceBroker::GetJobManager()->PauseJobs();
  // ---- (3.0.1) images out of a video: one at a time, with the cache and without it, and others beside them
  for (const bool useCache : {true, false})
  {
    const std::string how = useCache ? "" : " (asked for without the cache)";
    world.Reset();
    CGUILargeTextureManager manager;
    std::vector<std::string> all;
    for (int i = 0; i < 2 * limit; ++i)
      all.push_back(V(i));
    for (const auto& p : all)
      Ask(manager, p, useCache);
    expect(Poll([&] { return world.Get(world.atVideo) == 1; }, 5s), "a video being decoded" + how);
    all.push_back(U(0));
    Ask(manager, U(0));
    expect(Poll([&] { return world.Count(world.fetches, U(0)) == 1; }, 5s),
           "an image on a server fetched beside it" + how);
    std::this_thread::sleep_for(300ms);
    expect(world.Get(world.maxAtSource) == 2, "... and nothing else (" + std::to_string(world.Get(world.maxAtSource)) +
                                                  " at once)" + how);
    world.Go(world.sourcesGo);
    const bool shown = Poll(
        [&]
        {
          for (const auto& p : all)
            if (State(manager, p) != 1)
              return false;
          return true;
        });
    bool once = true;
    for (const auto& p : all)
      once = once && world.Count(world.fetches, p) == 1 && From(manager, p) == CachedPath(p) + " 300x450";
    expect(shown && once, "each one shown, decoded once" + how);
    expect(world.Get(world.maxAtVideo) == 1,
           "never two videos decoded at once (" + std::to_string(world.Get(world.maxAtVideo)) + ")" + how);
    Done(manager, all);
  }

  // ---- (3.0.1) a video let go of while it decodes: the next one waits for its end; one let go of before its turn is
  // never decoded
  {
    world.Reset();
    CGUILargeTextureManager manager;
    Ask(manager, V(0));
    Poll([&] { return world.Get(world.atVideo) == 1; }, 5s);
    Ask(manager, V(1));
    Poll([&] { return world.Count(world.checks, V(1)) == 1; }, 5s);
    std::this_thread::sleep_for(200ms);
    manager.ReleaseImage(V(0), W, H, AR, true);
    manager.ReleaseImage(V(1), W, H, AR, true);
    Ask(manager, V(2));
    std::this_thread::sleep_for(400ms);
    expect(world.Count(world.fetches, V(2)) == 0, "a video waits for the end of one let go of while it decoded");
    world.Go(world.sourcesGo);
    expect(Poll([&] { return State(manager, V(2)) == 1; }, 5s), "... and is decoded then");
    expect(world.Count(world.fetches, V(1)) == 0 && world.Get(world.maxAtVideo) == 1,
           "one let go of before its turn is not decoded");
    Done(manager, {V(2)});
  }

  // ---- (3.0.1) a video let go of while it waits for a worker is not decoded, and the next one is
  {
    world.Reset();
    CGUILargeTextureManager manager;
    std::vector<std::string> all;
    for (int i = 0; i < limit; ++i)
      all.push_back(U(i));
    for (const auto& p : all)
      Ask(manager, p);
    Poll([&] { return world.Get(world.atSource) == limit; }, 5s);
    Ask(manager, V(0));
    Poll([&] { return world.Count(world.checks, V(0)) == 1; }, 5s);
    std::this_thread::sleep_for(200ms);
    manager.ReleaseImage(V(0), W, H, AR, true);
    Ask(manager, V(1));
    std::this_thread::sleep_for(200ms);
    world.Go(world.sourcesGo);
    expect(Poll([&] { return State(manager, V(1)) == 1; }, 5s) && world.Count(world.fetches, V(0)) == 0,
           "a video let go of while it waited for a worker is not decoded, and the next one is");
    all.push_back(V(1));
    Done(manager, all);
  }
  CServiceBroker::GetJobManager()->UnPauseJobs();

  expect(world.timeouts == 0, "no fetch or lookup waited for a gate the test never opened (" +
                                  std::to_string(world.timeouts) + ")");
  CServiceBroker::GetJobManager()->CancelJobs();
  CServiceBroker::UnregisterJobManager();
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
