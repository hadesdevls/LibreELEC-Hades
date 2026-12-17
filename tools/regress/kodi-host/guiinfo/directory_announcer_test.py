#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise Kodi's four directory subscribers against synchronous event sources."""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(sys.argv[1]) / "xbmc"
base = root / "guilib/listproviders"
src = (base / "DirectoryProvider.cpp").read_text()
header = (base / "DirectoryProvider.h").read_text()

# The dynamic type of a listener must be the same when it registers, when
# it receives an event, and when it leaves. Capture that change without
# relying on the timing of the announcement thread or calling a dead object.
code = r"""
#include "interfaces/IAnnouncer.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <typeindex>
#include <utility>
using CCriticalSection = std::recursive_mutex;
struct CVariant
{
  bool transaction = false;
  bool isMember(const char*) const { return transaction; }
  const CVariant& operator[](const char*) const { return *this; }
  bool asBoolean() const { return transaction; }
};
struct Manager
{
  ANNOUNCEMENT::IAnnouncer* listener{};
  std::type_index registered{typeid(void)};
  int changes{}, calls{}, removed{};
  void AddAnnouncer(ANNOUNCEMENT::IAnnouncer* p, int mask)
  {
    using namespace ANNOUNCEMENT;
    assert(!listener && mask == (VideoLibrary | AudioLibrary | Player | GUI));
    listener = p;
    registered = typeid(*p);
  }
  void Send(ANNOUNCEMENT::AnnouncementFlag flag, const char* name, bool writing = false)
  {
    assert(listener);
    changes += registered != typeid(*listener);
    listener->Announce(flag, "test", name, CVariant{writing});
    ++calls;
  }
  void RemoveAnnouncer(ANNOUNCEMENT::IAnnouncer* p)
  {
    assert(p == listener);
    changes += registered != typeid(*p);
    listener = nullptr;
    ++removed;
  }
};
template<class T> struct Source
{
  std::function<void(const T&)> handler;
  const void* owner{};
  template<class A> void Subscribe(A* obj, std::function<void(const T&)> fn)
  {
    assert(!owner);
    owner = obj;
    handler = std::move(fn);
  }
  template<class A> void Unsubscribe(A* obj)
  {
    assert(owner == obj);
    owner = nullptr;
    handler = {};
  }
  Source& Events() { return *this; }
  bool IsStarted() const { return false; }
  void Emit(const T& e) { assert(handler); handler(e); }
};
namespace ADDON
{
struct AddonEvent { virtual ~AddonEvent() = default; };
namespace AddonEvents
{
struct Enabled : AddonEvent {};
struct Disabled : AddonEvent {};
struct ReInstalled : AddonEvent {};
struct UnInstalled : AddonEvent {};
struct MetadataChanged : AddonEvent {};
struct AutoUpdateStateChanged : AddonEvent {};
}
struct CRepositoryUpdater { struct RepositoryUpdated {}; };
}
namespace PVR
{
enum class PVREvent { ManagerStarting, ManagerStarted, ManagerStopping, ManagerStopped,
                      RecordingsInvalidated, TimersInvalidated, ChannelGroupsInvalidated,
                      SavedSearchesInvalidated, ClientsInvalidated, ClientsPrioritiesInvalidated };
}
struct CFavouritesService { struct FavouritesUpdated {}; };
struct CServiceBroker
{
  static inline Manager manager;
  static inline Source<ADDON::AddonEvent> addons;
  static inline Source<ADDON::CRepositoryUpdater::RepositoryUpdated> repo;
  static inline Source<CFavouritesService::FavouritesUpdated> favourites;
  static inline Source<PVR::PVREvent> pvr;
  static Manager* GetAnnouncementManager() { return &manager; }
  static auto& GetAddonMgr() { return addons; }
  static auto& GetRepositoryUpdater() { return repo; }
  static auto& GetFavouritesService() { return favourites; }
  static auto& GetPVRManager() { return pvr; }
};
namespace URIUtils
{
bool IsProtocol(const std::string& uri, const std::string& protocol)
{
  return uri.starts_with(protocol + "://");
}
}
"""
start = header.index("class ISubscriberCallback")
code += header[start:header.index("\n};", start) + 3] + "\n"
code += "struct CDirectoryProvider : ISubscriberCallback { class CSubscriber; };\n"
start = src.index("using namespace PVR;")
subscriber = src[start:src.index("class CDirectoryJob", start)]
# Kodi declares the sender even though the directory ignores it.
code += subscriber.replace("const std::string& sender,", "const std::string& /*sender*/,") + "\n}\n"
code += r"""
struct Callback : ISubscriberCallback
{
  int events = 0;
  Topic last{};
  bool OnEventPublished(Topic topic) override { ++events; last = topic; return true; }
};
int main()
{
  using B = CServiceBroker;
  using Topic = Callback::Topic;
  auto& manager = B::manager;
  for (const std::string url : {"addons://", "favourites://", "pvr://", "videodb://"})
  {
    Callback cb;
    auto subscriber = GetSubscriber(url, cb);
    manager.Send(ANNOUNCEMENT::GUI, "OnUpdate", true);
    assert(!cb.events);
    manager.Send(ANNOUNCEMENT::GUI, "OnUpdate");
    assert(cb.events == 1 && cb.last == Topic::UNSPECIFIED);
    manager.Send(ANNOUNCEMENT::Player, "OnResume");
    assert(cb.events == 2 && cb.last == Topic::PLAYER);
    manager.Send(ANNOUNCEMENT::VideoLibrary, "OnUpdate");
    assert(cb.events == 3 && cb.last == Topic::VIDEO_LIBRARY);
    manager.Send(ANNOUNCEMENT::AudioLibrary, "OnUpdate");
    assert(cb.events == 4 && cb.last == Topic::AUDIO_LIBRARY);
    if (url == "addons://")
    {
      B::addons.Emit(ADDON::AddonEvents::Enabled{});
      B::addons.Emit(ADDON::AddonEvents::Disabled{});
      B::addons.Emit(ADDON::AddonEvents::ReInstalled{});
      B::addons.Emit(ADDON::AddonEvents::UnInstalled{});
      B::addons.Emit(ADDON::AddonEvents::MetadataChanged{});
      B::addons.Emit(ADDON::AddonEvents::AutoUpdateStateChanged{});
      B::repo.Emit({});
      assert(cb.events == 11);
    }
    else if (url == "favourites://")
    {
      B::favourites.Emit({});
      assert(cb.events == 5);
    }
    else if (url == "pvr://")
    {
      using enum PVR::PVREvent;
      assert(!subscriber->IsReadyToUse());
      B::pvr.Emit(ManagerStarting);
      B::pvr.Emit(RecordingsInvalidated);
      assert(cb.events == 4);
      B::pvr.Emit(ManagerStarted);
      assert(subscriber->IsReadyToUse());
      for (auto ev : {RecordingsInvalidated, TimersInvalidated, ChannelGroupsInvalidated,
                      SavedSearchesInvalidated, ClientsInvalidated, ClientsPrioritiesInvalidated})
        B::pvr.Emit(ev);
      assert(cb.events == 11);
      B::pvr.Emit(ManagerStopping);
      B::pvr.Emit(ManagerStopped);
      assert(!subscriber->IsReadyToUse() && cb.events == 11);
    }
    else
      assert(subscriber->IsReadyToUse());
    subscriber.reset();
    assert(!manager.listener && !B::addons.handler && !B::repo.handler &&
           !B::favourites.handler && !B::pvr.handler);
  }
  assert(manager.removed == 4 && manager.calls == 20);
  std::printf("Directory subscribers: 4 removed, 20 announcements, %d type changes\n", manager.changes);
  return manager.changes != 0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / "directory_announcer"
    subprocess.run(["g++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror", "-I", root,
                    "-x", "c++", "-", "-o", exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True, timeout=10)
