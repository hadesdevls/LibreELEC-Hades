// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// renderer_test.cpp: Kodi's player on a UPnP renderer (UPnPPlayer.cpp, UPnPPlayerController.h) and the waits of the
// busy dialog (GUIDialogBusy.cpp) against a renderer made here in the place of Platinum's controller: it answers each
// action from another thread when it wants to, late, with a failure, or never.

#include "UPnPPlayer.h"
#include "UPnPPlayerController.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <map>
#include <set>

using namespace std::chrono_literals;
using namespace UPNP;
using Clock = std::chrono::steady_clock;
using WaitResult = CGUIDialogBusy::WaitResult;

namespace
{
int failed = 0, checks = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  failed += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  std::fflush(stdout);
}
int Ms(Clock::time_point since)
{
  return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count());
}
template<typename F>
bool Until(std::chrono::milliseconds most, F done)
{
  for (const auto start = Clock::now(); Clock::now() - start < most; std::this_thread::sleep_for(5ms))
    if (done())
      return true;
  return done();
}

// ---- the userdata that replies are given to, as CUPnP keeps them: a reply to one that is gone is dropped
std::recursive_mutex usersLock;
std::set<void*> users;

// ---- the renderer
struct Renderer
{
  std::mutex lock;
  std::condition_variable wake;
  std::map<std::string, int> asked; // by action
  std::map<std::string, std::string> how; // of an action: "never", "fail", "unsent"
  std::string state{"STOPPED"}, uri, next, reported;
  int position{0}, length{100};
  bool canQueue{true};
  std::vector<std::function<void()>> kept; // replies that are given when the test says
  std::set<std::string> keep;

  NPT_Result Ask(const std::string& action, void* user, std::function<void(NPT_Result, PLT_MediaControllerDelegate*)> reply)
  {
    std::unique_lock l(lock);
    ++asked[action];
    const std::string answer = how[action];
    if (answer == "unsent")
      return NPT_FAILURE;
    if (answer == "never")
      return NPT_SUCCESS;
    auto give = [user, reply, res = answer == "fail" ? NPT_FAILURE : NPT_SUCCESS]
    {
      std::unique_lock u(usersLock);
      if (users.contains(user))
        reply(res, static_cast<PLT_MediaControllerDelegate*>(user));
    };
    if (keep.contains(action))
      kept.emplace_back(give);
    else
    {
      replies.emplace_back(give);
      wake.notify_all();
    }
    return NPT_SUCCESS;
  }
  int Asked(const std::string& action)
  {
    std::unique_lock l(lock);
    return asked[action];
  }
  template<typename F>
  auto With(F f)
  {
    std::unique_lock l(lock);
    return f(*this);
  }
  Renderer()
    : thread(
          [this]
          {
            std::unique_lock l(lock);
            while (true)
            {
              wake.wait(l, [this] { return over || !replies.empty(); });
              if (over)
                return;
              auto give = std::move(replies.front());
              replies.pop_front();
              l.unlock();
              give();
              l.lock();
            }
          })
  {
  }
  ~Renderer()
  {
    {
      std::unique_lock l(lock);
      over = true;
    }
    wake.notify_all();
    thread.join();
  }

private:
  bool over{false};
  std::deque<std::function<void()>> replies;
  std::thread thread;
};
Renderer* renderer{nullptr};
PLT_DeviceDataReference device;
} // unnamed namespace

void CUPnP::RegisterUserdata(void* ptr)
{
  std::unique_lock u(usersLock);
  users.insert(ptr);
}
void CUPnP::UnregisterUserdata(void* ptr)
{
  std::unique_lock u(usersLock);
  users.erase(ptr);
}
PLT_MediaObject* UPNP::BuildObject(CFileItem& item, NPT_String&, bool, NPT_Reference<CThumbLoader>&, void*, void*, int)
{
  if (item.path.empty())
    return nullptr;
  auto* object = new PLT_MediaItem();
  PLT_MediaItemResource resource;
  resource.m_Uri = ("http://127.0.0.1:1/" + item.path).c_str();
  object->m_Resources.Add(resource);
  return object;
}

// ---- Platinum's controller
PLT_MediaController::PLT_MediaController(PLT_CtrlPointReference&, PLT_MediaControllerDelegate* d) : m_Delegate(d) {}
PLT_MediaController::~PLT_MediaController() = default;
NPT_Result PLT_MediaController::OnDeviceAdded(PLT_DeviceDataReference&) { return NPT_SUCCESS; }
NPT_Result PLT_MediaController::OnDeviceRemoved(PLT_DeviceDataReference&) { return NPT_SUCCESS; }
NPT_Result PLT_MediaController::OnActionResponse(NPT_Result, PLT_ActionReference&, void*) { return NPT_SUCCESS; }
NPT_Result PLT_MediaController::OnEventNotify(PLT_Service*, NPT_List<PLT_StateVariable*>*) { return NPT_SUCCESS; }
NPT_Result PLT_MediaController::GetTransportState(const NPT_String&, NPT_String&) { return NPT_FAILURE; }
NPT_Result PLT_MediaController::GetVolumeState(const NPT_String&, NPT_UInt32&) { return NPT_FAILURE; }
NPT_Result PLT_MediaController::FindMatchingProtocolInfo(NPT_List<NPT_String>&, const char*) { return NPT_SUCCESS; }
NPT_Result PLT_MediaController::GetProtocolInfoSink(const NPT_String&, NPT_List<NPT_String>&) { return NPT_FAILURE; }
NPT_Result PLT_MediaController::FindRenderer(const char*, PLT_DeviceDataReference& found)
{
  found = device;
  return NPT_SUCCESS;
}
NPT_Result PLT_MediaController::FindBestResource(PLT_DeviceDataReference&, PLT_MediaObject&, NPT_Cardinal& index)
{
  index = 0;
  return NPT_SUCCESS;
}
bool PLT_MediaController::CanSetNextAVTransportURI(PLT_DeviceDataReference&) { return renderer->canQueue; }
NPT_Result PLT_MediaController::GetTransportInfo(PLT_DeviceDataReference&, NPT_UInt32, void* user)
{
  return renderer->Ask("GetTransportInfo", user,
                       [](NPT_Result res, PLT_MediaControllerDelegate* to)
                       {
                         PLT_TransportInfo info;
                         info.cur_transport_state = renderer->With([](auto& r) { return r.state; }).c_str();
                         info.cur_transport_status = "OK";
                         to->OnGetTransportInfoResult(res, device, NPT_SUCCEEDED(res) ? &info : nullptr, to);
                       });
}
NPT_Result PLT_MediaController::GetPositionInfo(PLT_DeviceDataReference&, NPT_UInt32, void* user)
{
  return renderer->Ask("GetPositionInfo", user,
                       [](NPT_Result res, PLT_MediaControllerDelegate* to)
                       {
                         PLT_PositionInfo info;
                         renderer->With(
                             [&](auto& r)
                             {
                               info.rel_time = NPT_TimeStamp(static_cast<double>(r.position));
                               info.track_duration = NPT_TimeStamp(static_cast<double>(r.length));
                               info.track_uri = r.reported.c_str();
                               return 0;
                             });
                         to->OnGetPositionInfoResult(res, device, &info, to);
                       });
}
NPT_Result PLT_MediaController::Stop(PLT_DeviceDataReference&, NPT_UInt32, void* user)
{
  return renderer->Ask("Stop", user,
                       [](NPT_Result res, PLT_MediaControllerDelegate* to)
                       {
                         renderer->With([](auto& r) { r.state = "STOPPED"; return 0; });
                         to->OnStopResult(res, device, to);
                       });
}
NPT_Result PLT_MediaController::Play(PLT_DeviceDataReference&, NPT_UInt32, NPT_String, void* user)
{
  return renderer->Ask("Play", user,
                       [](NPT_Result res, PLT_MediaControllerDelegate* to)
                       {
                         renderer->With([](auto& r) { r.state = "PLAYING"; r.reported = r.uri; return 0; });
                         to->OnPlayResult(res, device, to);
                       });
}
NPT_Result PLT_MediaController::Pause(PLT_DeviceDataReference&, NPT_UInt32, void*) { return NPT_SUCCESS; }
NPT_Result PLT_MediaController::Seek(PLT_DeviceDataReference&, NPT_UInt32, NPT_String, NPT_String, void*) { return NPT_SUCCESS; }
NPT_Result PLT_MediaController::SetVolume(PLT_DeviceDataReference&, NPT_UInt32, const char*, int, void*) { return NPT_SUCCESS; }
NPT_Result PLT_MediaController::SetAVTransportURI(PLT_DeviceDataReference&, NPT_UInt32, const char* uri, const char*, void* user)
{
  return renderer->Ask("SetAVTransportURI", user,
                       [to_play = std::string(uri)](NPT_Result res, PLT_MediaControllerDelegate* to)
                       {
                         renderer->With([&](auto& r) { r.uri = to_play; r.position = 0; return 0; });
                         to->OnSetAVTransportURIResult(res, device, to);
                       });
}
NPT_Result PLT_MediaController::SetNextAVTransportURI(PLT_DeviceDataReference&, NPT_UInt32, const char* uri, const char*, void* user)
{
  return renderer->Ask("SetNextAVTransportURI", user,
                       [next = std::string(uri)](NPT_Result res, PLT_MediaControllerDelegate* to)
                       {
                         if (NPT_SUCCEEDED(res))
                           renderer->With([&](auto& r) { r.next = next; return 0; });
                         to->OnSetNextAVTransportURIResult(res, device, to);
                       });
}

namespace
{
struct Kodi : IPlayerCallback
{
  std::mutex lock;
  std::vector<std::string> told;
  void Told(const std::string& what)
  {
    std::unique_lock l(lock);
    told.push_back(what);
  }
  std::string All()
  {
    std::unique_lock l(lock);
    std::string all;
    for (const auto& t : told)
      all += (all.empty() ? "" : " ") + t;
    return all;
  }
  void OnPlayBackEnded() override { Told("ended"); }
  void OnPlayBackStarted(const CFileItem& item) override { Told("started:" + item.path); }
  void OnPlayBackStopped() override { Told("stopped"); }
  void OnQueueNextItem() override { Told("next?"); }
};

void Renderers()
{
  const CPlayerOptions options;
  const auto fresh = [] { delete renderer; renderer = new Renderer; };
  {
    fresh();
    Kodi kodi;
    CUPnPPlayer player(kodi, "one");
    Check(player.OpenFile({"a"}, options) && kodi.All() == "started:a", "a song starts on the renderer");
    const auto start = Clock::now();
    Check(player.CloseFile() && renderer->Asked("Stop") == 1 && Ms(start) < 1000, "closed, the renderer is told to stop");
    player.CloseFile();
    Check(renderer->Asked("Stop") == 1 && kodi.All() == "started:a stopped", "once, and Kodi once that it stopped");
  }
  {
    // (a renderer that takes the request and never answers: 10 s, once)
    fresh();
    Kodi kodi;
    auto player = std::make_unique<CUPnPPlayer>(kodi, "two");
    player->OpenFile({"a"}, options);
    renderer->With([](auto& r) { r.how["Stop"] = "never"; return 0; });
    const auto start = Clock::now();
    const bool closed = player->CloseFile();
    player.reset();
    const int took = Ms(start);
    Check(!closed && renderer->Asked("Stop") == 1 && took > 9000 && took < 14000,
          "a renderer that does not answer is waited for once");
    Check(kodi.All() == "started:a stopped", "and the player closes and says so");
  }
  {
    // the renderer is deaf after it takes the file: an answer has 10 s, not Platinum's 60
    fresh();
    Kodi kodi;
    CUPnPPlayer player(kodi, "three");
    renderer->With([](auto& r) { r.how["SetAVTransportURI"] = "never"; return 0; });
    const auto start = Clock::now();
    const bool opened = player.OpenFile({"a"}, options);
    const int took = Ms(start);
    Check(!opened && took > 9000 && took < 14000, "a file that is not answered for fails at its deadline");
    Check(kodi.All().empty(), "and never starts");
  }
}

void Actions()
{
  // a reply that comes after its action was given up is not taken for that of the next one
  delete renderer;
  renderer = new Renderer;
  auto controller = std::make_unique<CUPnPPlayerController>(CUPnP::GetInstance()->m_MediaController, device);
  CUPnPPlayerController::CAction *stop = nullptr, *play = nullptr;
  renderer->With([](auto& r) { r.keep = {"Stop"}; r.how["Play"] = "never"; return 0; });
  controller->SendStop(stop);
  Check(!controller->WaitForReplyFor(*stop, 20ms), "an action that is not answered is given up");
  controller->SendPlay(play);
  renderer->With([](auto& r) { return r.kept.front(); })();
  Check(!controller->WaitForReplyFor(*play, 50ms) && NPT_FAILED(play->GetStatus()),
        "its late reply does not answer the next one");
  Check(NPT_SUCCEEDED(stop->GetStatus()), "but its own");
  renderer->With([](auto& r) { r.how["Play"] = "unsent"; return 0; });
  Check(NPT_FAILED(controller->SendPlay(play)) && !play && controller->HeldActionCount() == 1,
        "one that is not sent is not kept, nor one that was answered");
}

void Gapless()
{
  const CPlayerOptions options;
  const auto play = [&](const char* what, auto prepare, auto then)
  {
    delete renderer;
    renderer = new Renderer;
    Kodi kodi;
    CUPnPPlayer player(kodi, what);
    renderer->With([&](auto& r) { prepare(r); return 0; });
    player.OpenFile({"a"}, options);
    then(kodi, player);
  };
  const auto at = [](int position) { renderer->With([&](auto& r) { r.position = position; return 0; }); };

  play("gapless", [](auto&) {}, [&](Kodi& kodi, CUPnPPlayer& player)
  {
    at(80);
    std::this_thread::sleep_for(1300ms);
    Check(kodi.All() == "started:a", "20 s before the end of a song nothing is asked for");
    at(91);
    Check(Until(3s, [&] { return kodi.All() == "started:a next?"; }), "10 s before it, the next one is");
    Check(player.QueueNextFile({"b"}) && Until(1s, [] { return renderer->With([](auto& r) { return r.next; }) == "http://127.0.0.1:1/b"; }),
          "and the renderer has it, at Kodi's server");
    renderer->With([](auto& r) { r.reported = "HTTP://127.0.0.1:1/b?x"; r.position = 1; return 0; });
    Check(Until(3s, [&] { return kodi.All() == "started:a next? started:b"; }), "it moves on by itself, and Kodi with it");
    std::this_thread::sleep_for(700ms);
    Check(renderer->Asked("SetAVTransportURI") == 1 && renderer->Asked("Stop") == 0 && kodi.All() == "started:a next? started:b",
          "without a stop between them");
    renderer->With([](auto& r) { r.state = "STOPPED"; return 0; });
    Check(Until(3s, [&] { return kodi.All().ends_with("started:b ended"); }), "and it ends");
  });
  play("refuses", [](auto& r) { r.how["SetNextAVTransportURI"] = "fail"; }, [&](Kodi& kodi, CUPnPPlayer& player)
  {
    at(95);
    Until(3s, [&] { return kodi.All().ends_with("next?"); });
    Check(player.QueueNextFile({"b"}), "a renderer that refuses the next song does not lose it");
    renderer->With([](auto& r) { r.state = "STOPPED"; return 0; });
    Check(Until(3s, [&] { return kodi.All() == "started:a next? ended"; }), "the song ends as before");
  });
  play("not sent", [](auto& r) { r.how["SetNextAVTransportURI"] = "unsent"; }, [&](Kodi&, CUPnPPlayer& player)
  {
    Check(player.QueueNextFile({"b"}), "nor does one that cannot be asked");
    Check(player.QueueNextFile({"a"}) && renderer->Asked("SetNextAVTransportURI") == 1, "the same song again is not queued");
    Check(!player.QueueNextFile({""}), "and what cannot be described is said not to play");
  });
  play("cannot", [](auto& r) { r.canQueue = false; }, [&](Kodi& kodi, CUPnPPlayer&)
  {
    at(95);
    std::this_thread::sleep_for(1300ms);
    Check(kodi.All() == "started:a", "a renderer without a queue is asked for nothing");
  });
}

void Waits()
{
  const auto wait = [](CEvent& event, std::chrono::milliseconds most, unsigned display, bool cancel = true)
  {
    const auto start = Clock::now();
    const WaitResult result = CGUIDialogBusy::WaitOnEventFor(event, most, display, cancel);
    return std::pair(result, Ms(start));
  };
  CEvent never(true), later(true);
  CGUIDialogBusy dialog;
  CGUIDialogBusy::shown = nullptr;
  auto [result, took] = wait(never, 200ms, 20);
  Check(result == WaitResult::TIMED_OUT && took >= 199 && took < 1000, "without a dialog, a wait lasts to its deadline");
  Check(CGUIDialogBusy::WaitOnEvent(never, 20), "and one without a deadline returns after the time of the dialog, as before");
  CGUIDialogBusy::shown = &dialog;
  CGUIDialogBusy::render = [](auto&) { std::this_thread::sleep_for(2ms); };
  std::tie(result, took) = wait(never, 200ms, 20);
  Check(result == WaitResult::TIMED_OUT && took >= 199 && took < 1000 && dialog.opened == 1 && dialog.closed == 1,
        "with it, the dialog shows until the deadline");
  int frames = 0;
  CGUIDialogBusy::render = [&](auto& d) { std::this_thread::sleep_for(2ms); if (++frames == 5) d.m_cancelled = true; };
  std::tie(result, took) = wait(never, 5s, 20);
  Check(result == WaitResult::CANCELLED && took < 1000, "the user ends it before");
  frames = 0;
  CGUIDialogBusy::render = [&](auto&) { std::this_thread::sleep_for(2ms); if (++frames == 5) later.Set(); };
  std::tie(result, took) = wait(later, 5s, 20);
  Check(result == WaitResult::COMPLETED && took < 1000, "and the event");
  CGUIDialogBusy::shown = nullptr;
  CGUIDialogBusy::render = nullptr;
}

// ---- the folder of the playlists, that the UPnP server and the remote access ask for
void Playlists()
{
  using enum KODI::MEDIA::MediaSection;
  const auto in = [](const char* path, auto section) { return CUtil::IsInPlaylistsFolder(path, section); };
  CSettings::playlists = "nfs://nas/lists/";
  Check(in("nfs://nas/lists/video/a.m3u", VIDEO) && in("nfs://nas/lists/music/", MUSIC) && in("nfs://nas/lists/mixed/a.xsp", MUSIC),
        "the playlists are found where the user moved them");
  Check(!in("nfs://nas/lists/video/a.m3u", MUSIC) && !in("nfs://nas/lists/video", FILES), "each in its section");
  Check(!in("special://profile/playlists/video/a.m3u", VIDEO) && !in("nfs://nas/lists/video2/a.m3u", VIDEO) && !in("nfs://nas/", VIDEO),
        "and no other folder is one");
  Check(in("special://musicplaylists/a.xsp", MUSIC) && in("special://videoplaylists", VIDEO) && in("special://MusicPlaylists/", MUSIC),
        "their own address is as before, also without its slash");
  CSettings::playlists = "";
  Check(!in("music/a.m3u", MUSIC) && !in("video", VIDEO) && in("special://videoplaylists/", VIDEO), "no folder set, nothing else is shared");
}
} // unnamed namespace

int main()
{
  PLT_CtrlPointReference point;
  PLT_MediaController controller(point, nullptr);
  CUPnP::GetInstance()->m_MediaController = &controller;
  device = new PLT_DeviceData(NPT_HttpUrl("http://127.0.0.1:1/"), "uuid", NPT_TimeInterval(1000.0));
  Playlists();
  Waits();
  Actions();
  Gapless();
  Renderers();
  delete renderer;
  std::printf(failed ? "FAILED: %d of %d\n" : "ALL PASSED: %d of %d\n", failed ? failed : checks, checks);
  return failed != 0;
}
