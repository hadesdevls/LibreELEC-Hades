// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// projector_control_cli: the control of the projector (xbmc/network/ProjectorControl.cpp, as it is, with what
// projector_control_stub.py writes in the place of Kodi) driven by projector_control_test.py: this thread is that of the
// application, and does what ApplicationMessageHandling.cpp does with the messages of the power.
//
// usage: projector_control_cli <folder of its file> <op>...
//   set=ID=VALUE (without "videoscreen.hadesprojector"), start, stop, for=SECONDS, play=0|1, feed=KIND (sdr, hdr10; told
//   again from then on), shape=RATIO (a picture presented, the same), stereo=none|sbs|tab (3D that the display is told
//   nothing of, the same), can (whether it can be switched to 3D), crash (this ends here, as it is), goes=off|suspend, answer=1|-1|0, woke, restarts, look=0|1 (from then on
//   each second), ask=ITEM:VALUE, askmemory=N, test (that of the connection, from the settings)
// Prints "CAN no|yes|unknown", LOG (DEBUG where only its debug level has it), NOTICE, QUESTION lines as they come, "WENT <what> <seconds since goes=>", "SLOW <call> <ms>" for a call
// that took this thread more than 100 ms, and "STOPPED <ms>".
#include "ProjectorControl.h"
#include "ProjectorDialog.h"
#include "ProjectorFeed.h"
#include "kodi_stub.h"

#include <cstdlib>
#include <optional>

using namespace PROJECTOR;
using Clock = std::chrono::steady_clock;

StubWorld& World()
{
  static StubWorld one;
  return one;
}

// (ProjectorDialog.cpp is not built here)
namespace PROJECTOR
{
std::string ItemText(Item item)
{
  return IdOf(item);
}
std::string ValueText(const Value& value)
{
  return value.code;
}
void ShowProjectorControls()
{
}
} // namespace PROJECTOR

namespace
{
double Seconds()
{
  return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
}
template<typename F>
auto Quick(const char* what, F call)
{
  struct Timed
  {
    const char* what;
    double from = Seconds();
    ~Timed()
    {
      if (const double ms = (Seconds() - from) * 1000.0; ms > 100.0)
        World().Say(std::string("SLOW ") + what + " " + std::to_string(ms));
    }
  } timed{what};
  return call();
}

std::string g_kind;
bool g_look = false;
double g_shape = 0.0;
UntoldStereo g_stereo = UntoldStereo::NONE;
double g_lookedAt = 0.0;
double g_goesAt = 0.0;

void OnMessage(uint32_t message, void* payload)
{
  if (message == TMSG_CALLBACK)
  {
    const auto* call = static_cast<KODI::MESSAGING::ThreadMessageCallback*>(payload);
    call->callback(call->userptr);
    return;
  }
  if (Quick("HoldPower", [&] { return HoldPower(static_cast<int>(message)); }))
    return;
  World().Say(std::string("WENT ") + (message == TMSG_POWERDOWN ? "off " : "suspend ") + std::to_string(Seconds() - g_goesAt));
}

void For(double seconds)
{
  const double until = Seconds() + seconds;
  while (Seconds() < until)
  {
    std::pair<uint32_t, void*> message{0, nullptr};
    {
      std::unique_lock l(World().lock);
      World().posted.wait_for(l, std::chrono::milliseconds(50), [] { return !World().messages.empty(); });
      if (!World().messages.empty())
      {
        message = World().messages.front();
        World().messages.pop_front();
      }
    }
    if (message.first)
      OnMessage(message.first, message.second);
    if (!g_kind.empty())
    {
      FeedSignal(g_kind, g_kind, g_stereo != UntoldStereo::NONE, "3840x2160@24");
      FeedUntoldStereo(g_stereo);
    }
    if (g_shape > 0.0)
      FeedPicture(g_shape, 1600, 0, nullptr, true);
    if (g_look && Seconds() - g_lookedAt > 1.0)
    {
      g_lookedAt = Seconds();
      Quick("LookAtIt", [] { return LookAtIt(); });
    }
  }
}
} // namespace

int main(int argc, char** argv)
{
  World().folder = argv[1];
  World().settings = CSettings::Defaults();
  auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  std::optional<CProjectorControl> control;
  for (int i = 2; i < argc; i++)
  {
    const std::string a = argv[i];
    const std::string v = a.substr(a.find('=') + 1);
    const auto is = [&a](const char* op) { return a.rfind(op, 0) == 0; };
    if (is("set="))
      settings->SetString("videoscreen.hadesprojector" + v.substr(0, v.find('=')), v.substr(v.find('=') + 1));
    else if (a == "start")
      control.emplace();
    else if (a == "stop")
    {
      const double from = Seconds();
      control.reset();
      World().Say("STOPPED " + std::to_string((Seconds() - from) * 1000.0));
    }
    else if (is("for="))
      For(std::atof(v.c_str()));
    else if (is("play="))
      World().playing = v == "1";
    else if (is("feed="))
      g_kind = v;
    else if (is("shape="))
      g_shape = std::atof(v.c_str());
    else if (is("stereo="))
      g_stereo = v == "sbs" ? UntoldStereo::SIDE_BY_SIDE : v == "tab" ? UntoldStereo::TOP_AND_BOTTOM : UntoldStereo::NONE;
    else if (a == "can")
    {
      const CanStereo can = Quick("CanSwitchToStereo", [] { return CanSwitchToStereo(); });
      World().Say(can == CanStereo::YES ? "CAN yes" : can == CanStereo::NO ? "CAN no" : "CAN unknown");
    }
    else if (a == "crash")
      std::_Exit(0);
    else if (is("goes="))
    {
      g_goesAt = Seconds();
      CServiceBroker::GetAppMessenger()->PostMsg(v == "off" ? TMSG_POWERDOWN : TMSG_SUSPEND);
    }
    else if (is("answer="))
      World().answer = std::atoi(v.c_str());
    else if (a == "woke")
      Quick("PcWoke", [] { PcWoke(); });
    else if (a == "restarts")
      Quick("PcRestarts", [] { PcRestarts(); });
    else if (is("look="))
      g_look = v == "1";
    else if (is("ask="))
    {
      Ask ask;
      ask.what = Ask::What::SET;
      ask.item = *ItemOf(v.substr(0, v.find(':')));
      ask.value = v.substr(v.find(':') + 1);
      World().Say(Quick("Request", [&] { return Request(ask); }) == Outcome::WAITS ? "ASKED waits" : "ASKED no");
    }
    else if (a == "test")
    {
      auto& callback = *settings->GetSettingsManager()->callback;
      callback.OnSettingAction(std::make_shared<CSetting>("videoscreen.hadesprojectortest"));
    }
    else if (is("askmemory="))
    {
      Ask ask;
      ask.what = Ask::What::MEMORY;
      ask.number = std::atoi(v.c_str());
      World().Say(Quick("Request", [&] { return Request(ask); }) == Outcome::WAITS ? "ASKED waits" : "ASKED no");
    }
    else
    {
      std::fprintf(stderr, "unknown op %s\n", a.c_str());
      return 2;
    }
  }
  control.reset();
  return 0;
}
