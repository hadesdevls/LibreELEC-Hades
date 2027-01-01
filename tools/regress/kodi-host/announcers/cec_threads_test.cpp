// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// cec_threads_test.cpp: the threads of the CEC adapter (PeripheralCecAdapter.cpp) with Kodi's announcements and job
// manager, and a libCEC made here: its connection reopened, or the adapter taken away, while an announcement is being
// handled, while the connection opens, and while it is reopened already; and its settings changed at any time.
// (built with -fno-access-control: the reopening and the list of who is announced to are private)
#include "cec_world.h"

#include "PeripheralCecAdapter.h"
#include "input/cec/ICecInputProvider.h"
#include "interfaces/AnnouncementManager.h"
#include "jobs/JobManager.h"
#include "silent_cec.h"
#include "cases.h"

#include <memory>

using namespace ANNOUNCEMENT;
using namespace PERIPHERALS;

World world;

namespace
{
struct FakeCec : CEC::SilentCec
{
  explicit FakeCec(CEC::libcec_configuration* configuration)
    : callbacks(*configuration->callbacks), param(configuration->callbackParam)
  {
    ++alive;
  }
  ~FakeCec() override { --alive; }
  bool Open(const char*, uint32_t) override
  {
    world.Call(&World::onOpen);
    ++world.open;
    return true;
  }
  bool SetActiveSource(CEC::cec_device_type) override
  {
    ++world.activated;
    return true;
  }
  bool StandbyDevices(CEC::cec_logical_address) override
  {
    ++world.standby;
    return true;
  }
  bool SetConfiguration(const CEC::libcec_configuration* configuration) override
  {
    world.Call(&World::onConfigure);
    world.toldToActivate = configuration->bActivateSource == 1;
    ++world.configured;
    return true;
  }
  std::string GetDeviceOSDName(CEC::cec_logical_address) override
  {
    world.Call(&World::onName);
    return "TV";
  }
  bool IsLibCECActiveSource() override { return world.activeSource; }
  CEC::cec_power_status GetDevicePowerStatus(CEC::cec_logical_address) override
  {
    return world.tvOn ? CEC::CEC_POWER_STATUS_ON : CEC::CEC_POWER_STATUS_STANDBY;
  }
  std::string VersionToString(uint32_t) override { return "7.1.1"; }

  void ConnectionLost() { callbacks.alert(param, CEC::CEC_ALERT_CONNECTION_LOST, {}); }

  static inline std::atomic<int> alive{0};
  CEC::ICECCallbacks callbacks;
  void* param;
};
} // unnamed namespace

extern "C" CEC::ICECAdapter* CECInitialise(CEC::libcec_configuration* configuration)
{
  ++world.made;
  world.Call(&World::onInitialise);
  world.toldToActivate = configuration->bActivateSource == 1;
  configuration->serverVersion = LIBCEC_VERSION_TO_UINT(7, 1, 1);
  return new FakeCec(configuration);
}
extern "C" void CECDestroy(CEC::ICECAdapter* instance)
{
  world.Call(&World::onDestroy);
  delete instance;
}
extern "C" void CECSetTakesNoTvInput(CEC::ICECAdapter*, bool) {}

namespace
{
struct Listener : IAnnouncer
{
  std::atomic<int> heard{0};
  void Announce(AnnouncementFlag, const std::string&, const std::string&, const CVariant&) override { ++heard; }
};

struct Kodi
{
  std::shared_ptr<CAnnouncementManager> announcements{std::make_shared<CAnnouncementManager>()};
  std::shared_ptr<CJobManager> jobs{std::make_shared<CJobManager>()};
  CPeripherals peripherals;
  Listener listener;
  std::unique_ptr<CPeripheralCecAdapter> adapter;

  Kodi()
  {
    CServiceBroker::Announcements() = announcements;
    CServiceBroker::Jobs() = jobs;
    announcements->Start();
    PeripheralScanResult found;
    found.m_strLocation = "/dev/ttyACM0"; // (an adapter that the kernel has no CEC of)
    adapter = std::make_unique<CPeripheralCecAdapter>(peripherals, found, nullptr);
  }
  void Start(bool ready = true)
  {
    adapter->InitialiseFeature(FEATURE_CEC);
    if (ready)
      Check(Ready(), "the adapter is opened");
  }
  bool Ready()
  {
    return Until([this] { return Listens() && adapter->m_bIsReady; });
  }
  //! Whether the adapter is in the list of who is announced to (by where it is: it may be gone)
  bool Listens(const void* who = nullptr)
  {
    std::unique_lock l(announcements->m_announcersCritSection);
    if (!who)
      who = static_cast<IAnnouncer*>(adapter.get());
    for (const auto& [announcer, flags] : announcements->m_announcers)
      if (announcer == who)
        return true;
    return false;
  }
  FakeCec& Cec() { return *static_cast<FakeCec*>(adapter->m_cecAdapter); }
  void Say(AnnouncementFlag flag, const std::string& what, const CVariant& data = {}) { announcements->Announce(flag, what, data); }
  //! Whether what is announced still reaches those that listen, the adapter among them if it is there
  bool Heard()
  {
    announcements->AddAnnouncer(&listener);
    const int before = listener.heard;
    Say(Player, "OnStop");
    const bool heard = Until([&] { return listener.heard > before; });
    announcements->RemoveAnnouncer(&listener);
    return heard;
  }
};

//! The announcement of the screensaver, held where it reads a setting: the adapter handles it, without its lock
void HoldAnnouncement(Kodi& kodi, Gate& gate)
{
  world.Set(&World::onSetting, std::function<void(const std::string&)>(
                                   [&gate](const std::string& name)
                                   {
                                     if (name == "cec_standby_screensaver_mode")
                                       gate.Pass();
                                   }));
  kodi.Say(GUI, "OnScreensaverActivated");
  Check(gate.Came(), "an announcement is being handled");
}
} // unnamed namespace

int main()
{
  Case("reopened while it handles an announcement",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         HoldAnnouncement(kodi, gate);
         {
           Doing reopening([&] { kodi.adapter->ReopenConnection(false); });
           Check(Until([&] { return !kodi.Listens(); }), "the reopening waits for its end");
           gate.Open();
           Check(reopening.Ended(), "both end");
         }
         Check(kodi.Ready() && world.made == 2, "the connection is open again, once");
         Check(kodi.Heard(), "and what is announced goes on");
         {
           Doing key([&] { kodi.adapter->GetCecKey(); });
           Check(key.Ended(), "and the keys of the remote are asked for");
         }
         kodi.adapter.reset();
         Check(FakeCec::alive == 0, "no libCEC is left");
       });
  Case("taken away while it handles an announcement",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         HoldAnnouncement(kodi, gate);
         {
           Doing leaving([&] { kodi.adapter.reset(); });
           Check(Until([&] { return kodi.announcements->m_announcers.empty(); }), "it waits for its end");
           gate.Open();
           Check(leaving.Ended(), "both end");
         }
         Check(kodi.Heard(), "and what is announced goes on");
         Check(FakeCec::alive == 0 && world.providers == 0, "nothing of it is left");
       });
  Case("taken away while its connection opens",
       []
       {
         Kodi kodi;
         Gate gate;
         world.Set(&World::onOpen, std::function<void()>([&gate] { gate.Pass(); }));
         kodi.Start(false);
         Check(gate.Came(), "libCEC opens it");
         const void* where = static_cast<IAnnouncer*>(kodi.adapter.get());
         CPeripheralCecAdapter* adapter = kodi.adapter.get();
         {
           Doing leaving([&] { kodi.adapter.reset(); });
           Check(Until([&] { return adapter->m_bStop.load(); }), "it is told to stop");
           std::this_thread::sleep_for(50ms);
           gate.Open();
           Check(leaving.Ended(), "it ends once libCEC answers");
         }
         Check(!kodi.Listens(where), "it does not listen when it is gone");
         Check(kodi.Heard(), "and what is announced goes on");
       });
  Case("reopened while its connection opens",
       []
       {
         Kodi kodi;
         Gate gate;
         std::atomic<bool> listened{false};
         world.Set(&World::onOpen, std::function<void()>([&gate] { gate.Pass(); }));
         world.Set(&World::onDestroy, std::function<void()>([&] { listened = listened || kodi.Listens(); }));
         kodi.Start(false);
         Check(gate.Came(), "libCEC opens it");
         {
           Doing reopening([&] { kodi.adapter->ReopenConnection(false); });
           Check(Until([&] { return kodi.adapter->m_bStop.load(); }), "it is told to stop");
           std::this_thread::sleep_for(50ms);
           gate.Open();
           Check(reopening.Ended(), "it is reopened once libCEC answers");
         }
         Check(kodi.Ready() && world.made == 2, "the connection is open again");
         Check(world.standby == 0, "and the TV was not put on standby for it");
         Check(!listened, "nothing was announced to it without a libCEC");
         world.Set(&World::onDestroy, {});
       });
  Case("asleep and awake",
       []
       {
         Kodi kodi;
         kodi.Start();
         kodi.Say(System, "OnSleep");
         Check(Until([&] { return !kodi.adapter->IsRunning(); }) && world.standby == 1, "the TV goes to standby with it");
         kodi.Say(System, "OnWake");
         Check(Until([] { return world.made == 2; }) && kodi.Ready(), "the connection is open again after it");
         Check(kodi.Heard(), "and it listens");
         kodi.Say(System, "OnQuit", []{ CVariant data; data["exitcode"] = 0; return data; }());
         Check(Until([&] { return !kodi.adapter->IsRunning() && !kodi.Listens(); }), "and at the end of Kodi it stops");
         Check(world.standby == 2, "with the TV");
       });
  // Who switches the TV to Kodi after a sleep is the setting, as at the start: libCEC is told it as it is made, and
  // asked for it once the connection is open
  for (const bool asked : {true, false})
    for (const bool before : {true, false})
      Case((std::string("the input of the TV after a sleep, ") + (asked ? "with" : "without") + " the setting, and Kodi " +
            (before ? "on it" : "not on it") + " before").c_str(),
           [&]
           {
             world.activateAtStart = asked;
             world.activeSource = before;
             Kodi kodi;
             kodi.Start();
             Check(world.activated == asked && world.toldToActivate == asked, "at the start");
             kodi.Say(System, "OnSleep");
             Check(Until([&] { return !kodi.adapter->IsRunning(); }), "asleep");
             world.toldToActivate = !asked;
             kodi.Say(System, "OnWake");
             Check(Until([] { return world.made == 2; }) && kodi.Ready(), "awake");
             std::this_thread::sleep_for(200ms); // (several turns of the thread of the adapter)
             Check(world.toldToActivate == asked, "libCEC is told the same");
             Check(world.activated == (asked ? 2 : 0), asked ? "the TV comes to Kodi" : "the TV stays where it is");
           });
  Case("one thread that asks the TV for each connection",
       []
       {
         Kodi kodi;
         kodi.Start();
         const auto Asking = [&] { return std::weak_ptr<CPeripheralCecAdapterUpdateThread>(kodi.adapter->m_queryThread); };
         const auto first = Asking();
         Check(!first.expired() && first.lock()->IsRunning(), "there is one");
         kodi.adapter->ReopenConnection(false);
         Check(kodi.Ready() && first.expired(), "it goes when the connection is reopened");
         const auto second = Asking();
         kodi.adapter->m_enabled = false;
         kodi.adapter->OnSettingChanged("enabled");
         kodi.adapter->m_enabled = true;
         kodi.adapter->OnSettingChanged("enabled");
         Check(Until([&] { return world.open == 3; }) && Until([&] { return second.expired(); }), "and when it is turned off and on");
         Check(kodi.Ready() && Asking().lock()->IsRunning(), "with another one in its place");
         const auto third = Asking();
         kodi.adapter.reset();
         Check(third.expired(), "and the last one goes with the adapter");
       });
  Case("a connection lost that is said three times",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         // (the first reopening is held before the libCEC that said it is gone)
         world.Set(&World::onDestroy, std::function<void()>([&gate] { gate.Pass(); }));
         kodi.Cec().ConnectionLost();
         Check(gate.Came(), "it is reopened in a job");
         kodi.Cec().ConnectionLost();
         kodi.Cec().ConnectionLost();
         std::this_thread::sleep_for(100ms);
         world.Set(&World::onDestroy, {});
         gate.Open();
         Check(Until([] { return world.made == 2; }) && kodi.Ready(), "the connection is open again");
         std::this_thread::sleep_for(300ms);
         Check(world.made == 2 && FakeCec::alive == 1, "once for the three");
         kodi.Cec().ConnectionLost();
         Check(Until([] { return world.made == 3; }) && kodi.Ready(), "and again when the new one is lost");
       });
  Case("lost while it is reopened after a sleep",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         world.Set(&World::onInitialise, std::function<void()>([&gate] { gate.Pass(); }));
         kodi.Say(System, "OnWake");
         Check(gate.Came(), "it is reopened by the announcement");
         {
           // (what the job of a lost connection does)
           Doing lost([&] { kodi.adapter->ReopenConnection(false); });
           Check(lost.Ended(), "who comes to reopen it meanwhile has nothing to do, and does not wait");
           world.Set(&World::onInitialise, {});
           gate.Open();
         }
         Check(kodi.Ready() && kodi.Heard(), "it is open again, and what is announced goes on");
         std::this_thread::sleep_for(200ms);
         Check(world.made == 2 && FakeCec::alive == 1, "reopened once");
         kodi.adapter->ReopenConnection(true);
         Check(Until([] { return world.made == 3; }) && kodi.Ready(), "and the next time as ever");
       });
  Case("taken away while it is reopened after a sleep",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         world.Set(&World::onInitialise, std::function<void()>([&gate] { gate.Pass(); }));
         kodi.Say(System, "OnWake");
         Check(gate.Came(), "it is reopened by the announcement");
         const void* where = static_cast<IAnnouncer*>(kodi.adapter.get());
         {
           Doing leaving([&] { kodi.adapter.reset(); });
           std::this_thread::sleep_for(200ms);
           gate.Open();
           Check(leaving.Ended(), "it goes once that ends");
         }
         Check(!kodi.Listens(where) && kodi.Heard(), "it does not listen when it is gone");
         Check(FakeCec::alive == 0 && world.providers == 0, "nothing of it is left");
       });
  Case("taken away while a job reopens it",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         world.Set(&World::onInitialise, std::function<void()>([&gate] { gate.Pass(); }));
         kodi.Cec().ConnectionLost();
         Check(gate.Came(), "it is reopened in a job");
         const void* where = static_cast<IAnnouncer*>(kodi.adapter.get());
         {
           Doing leaving([&] { kodi.adapter.reset(); });
           std::this_thread::sleep_for(200ms);
           gate.Open();
           Check(leaving.Ended(), "it goes once that ends");
         }
         Check(Until([&] { return kodi.jobs->m_processing.empty(); }), "so does the job");
         Check(!kodi.Listens(where) && kodi.Heard(), "it does not listen when it is gone");
         Check(FakeCec::alive == 0 && world.providers == 0, "nothing of it is left");
       });
  Case("a setting changed while a job reopens it",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         world.Set(&World::onInitialise, std::function<void()>([&gate] { gate.Pass(); }));
         kodi.Cec().ConnectionLost();
         Check(gate.Came(), "it is reopened in a job, with the settings as they were");
         world.activateAtStart = true;
         {
           Doing change([&] { kodi.adapter->OnSettingChanged("activate_source"); });
           std::this_thread::sleep_for(100ms);
           world.Set(&World::onInitialise, {});
           gate.Open();
           Check(change.Ended(), "the change does not wait for it");
         }
         Check(Until([] { return world.activated > 0; }) && kodi.Ready(), "it is open with the new one");
         Check(world.made == 3 && FakeCec::alive == 1, "with one libCEC");
         kodi.adapter->OnSettingChanged("activate_source");
         kodi.adapter->m_enabled = false;
         kodi.adapter->OnSettingChanged("enabled");
         Check(Until([&] { return !kodi.adapter->IsRunning(); }), "and the next changes as ever");
       });
  Case("taken away before the job that reopens it",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         constexpr int WORKERS = 16; // (more than the job manager runs at once)
         std::atomic<int> over{0};
         for (int i = 0; i < WORKERS; ++i)
           kodi.jobs->AddJob(new CLambdaJob<std::function<void()>>([&] { gate.Pass(); ++over; }), nullptr, CJob::PRIORITY_HIGH);
         Check(gate.Came(3), "every worker is busy");
         kodi.Cec().ConnectionLost();
         {
           Doing leaving([&] { kodi.adapter.reset(); });
           Check(leaving.Ended(), "it goes at once");
         }
         gate.Open();
         Check(Until([&] { return over == WORKERS && kodi.jobs->m_processing.empty(); }), "the jobs end");
         Check(world.made == 1 && FakeCec::alive == 0, "and nothing was reopened");
       });
  // What a setting says last is what libCEC has in the end, once, whatever it was doing when it changed
  Case("a setting changed while the TV is asked who it is, as the connection opens",
       []
       {
         Kodi kodi;
         Gate gate;
         world.Set(&World::onName, std::function<void()>([&gate] { gate.Pass(); }));
         kodi.Start(false);
         Check(gate.Came(), "the TV is asked");
         world.activateAtStart = true;
         kodi.adapter->OnSettingChanged("activate_source");
         world.Set(&World::onName, {});
         gate.Open();
         Check(Until([] { return world.configured == 1 && world.toldToActivate; }), "libCEC has it once the TV answers");
         world.activateAtStart = false;
         kodi.adapter->OnSettingChanged("activate_source");
         Check(Until([] { return world.configured == 2; }), "and the next one");
         std::this_thread::sleep_for(700ms); // (a turn of the thread that asks the TV)
         Check(world.configured == 2 && !world.toldToActivate, "and not the one before after it");
       });
  Case("a setting changed twice while libCEC is given it",
       []
       {
         Kodi kodi;
         kodi.Start();
         Gate gate;
         world.Set(&World::onConfigure, std::function<void()>([&gate] { gate.Pass(); }));
         kodi.adapter->OnSettingChanged("activate_source");
         Check(gate.Came(), "libCEC is given it");
         kodi.adapter->OnSettingChanged("activate_source");
         world.activateAtStart = true;
         kodi.adapter->OnSettingChanged("activate_source");
         world.Set(&World::onConfigure, {});
         gate.Open();
         Check(Until([] { return world.configured == 2 && world.toldToActivate; }), "and then the last one");
         std::this_thread::sleep_for(700ms);
         Check(world.configured == 2 && world.toldToActivate, "and nothing after it");
       });
  Case("a setting changed while the TV is waited for",
       []
       {
         world.activateAtStart = true;
         world.tvOn = false;
         Kodi kodi;
         kodi.Start(false);
         Check(Until([] { return world.activated == 1; }), "the TV is told to come on");
         world.activateAtStart = false;
         kodi.adapter->OnSettingChanged("activate_source");
         std::this_thread::sleep_for(300ms);
         Check(kodi.adapter->m_queryThread->IsRunning() && !kodi.adapter->m_bIsReady, "it is still waited for");
         world.tvOn = true;
         Check(kodi.Ready(), "and it is ready once it is on");
         Check(Until([] { return world.configured == 1 && !world.toldToActivate; }), "with the setting as it is now");
       });
  return Result("CEC THREADS");
}
