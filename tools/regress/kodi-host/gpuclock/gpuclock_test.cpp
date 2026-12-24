// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The clock of an AMD GPU raised for a video that does not keep up (videoplayer.hadesgpuclock), on Kodi's own headers:
//   window   GPUClockRaise.h, CPaceWindow: a second of the render queue: pictures skipped while others wait are the
//            drawing's; with an empty queue (a slow decoder), at the start, after a seek or a pause, nothing is said
//   rule     CClockRaise: raised only where the pictures do not keep up and the clock is low; kept only where that is
//            measured to help; undone where it is not, or where more pictures are late than before; once a video
//   step     DVStepDown.h: the fidelity waits while a higher clock may help, goes down with the next window once it
//            does not, never waits longer than its limit, and does as before where nobody asks it to wait
//   others   the same for the levels under menus (DVGuiStep.h, DVGuiLevel.h) and for HDR over the transport of Dolby
//            Vision (HDR10TunnelGuard.h), and none of them, nor any picture more, where no higher clock may help
//   waits    CGPUPowerProfile::Waits(), in real time, with what is taken from a picture that Kodi draws
//            (PictureExtras.h, CMeter): the sharpness stays where the clock was low and a higher one keeps up; on
//            another GPU, with the setting off, or with the clock high already it goes with the picture of before
//   gpu      GPUPowerProfile.h, CGPUPowerProfile with its thread, in real time, on a GPU made of the files that amdgpu
//            has in sysfs (a Radeon 780M: 800 MHz at "auto", 2700 at "high", no power profiles; and one with them):
//            what is written, the record for a Kodi that ends without undoing it, and that everything goes back at
//            the end, at a pause, and where it does not help; nothing written, nor read, for a video that keeps up,
//            with the setting off, on another driver's GPU or over someone else's choice
// Prints FAIL lines and "ALL PASSED: N checks".
#include "cores/VideoPlayer/VideoRenderers/PictureExtras.h"
#include "windowing/gbm/DVConvertStep.h"
#include "windowing/gbm/DVGuiLevel.h"
#include "windowing/gbm/DVGuiStep.h"
#include "windowing/gbm/GPUPowerProfile.h"
#include "windowing/gbm/HDR10TunnelGuard.h"

#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace KODI::WINDOWING::GBM;
using namespace KODI::WINDOWING::GBM::GPUPOWER;
using namespace std::chrono_literals;

static std::mutex countLock;
static int checks = 0, failed = 0;
static void Expect(bool good, const std::string& what)
{
  std::unique_lock lock(countLock);
  ++checks;
  if (!good)
  {
    ++failed;
    std::printf("FAIL %s\n", what.c_str());
  }
}

static void Window()
{
  // 48 pictures a second; every other one skipped, with others waiting
  const auto play = [](CPaceWindow& w, double& now, double seconds, int shown, int skipped, int waiting)
  {
    std::vector<PaceReport> reports;
    for (int i = 0; i < seconds * shown; ++i)
    {
      now += 1.0 / shown;
      if (const auto r = w.Chosen(now, i % 4 == 0 ? 4 * skipped / 4 : skipped, waiting))
        reports.push_back(*r);
    }
    return reports;
  };
  CPaceWindow w;
  double now = 100.0;
  Expect(play(w, now, 1.9, 24, 1, 3).empty(), "window: a report in the first two seconds");
  auto r = play(w, now, 5.0, 24, 1, 3);
  Expect(r.size() >= 4, "window: no report a second");
  for (const auto& x : r)
    Expect(x.behind && x.late > 0.45 && x.late < 0.55 && x.from == PaceReport::From::RENDERER,
           "window: half of the pictures skipped is not behind");
  r = play(w, now, 5.0, 24, 1, 0);
  for (size_t i = 1; i < r.size(); ++i)
    Expect(!r[i].behind, "window: a slow decoder (nothing waits) taken for the drawing");
  r = play(w, now, 5.0, 48, 0, 4);
  for (size_t i = 1; i < r.size(); ++i)
    Expect(!r[i].behind && r[i].late == 0.0, "window: a video that keeps up is behind");
  now += 30.0; // paused
  Expect(play(w, now, 1.9, 24, 1, 3).empty(), "window: a report right after a pause");
  play(w, now, 2.0, 24, 1, 3);
  w.Restart();
  Expect(play(w, now, 1.9, 24, 1, 3).empty(), "window: a report right after a seek");
  // one picture now and then is not falling behind
  CPaceWindow few;
  now = 0.0;
  int behind = 0;
  for (int i = 0; i < 480; ++i)
  {
    now += 1.0 / 48;
    if (const auto x = few.Chosen(now, i % 24 == 0 ? 1 : 0, 3))
      behind += x->behind;
  }
  Expect(behind == 0, "window: two pictures of 48 skipped are behind");
}

using Action = CClockRaise::Action;
static PaceReport R(double late, double gpuMs = 0.0, bool behind = true)
{
  PaceReport r;
  r.behind = behind;
  r.late = late;
  r.gpuMs = gpuMs;
  return r;
}
static PaceReport Bridge(double late, double gpuMs, bool behind, bool lowers, bool lowered = false)
{
  PaceReport r = R(late, gpuMs, behind);
  r.from = PaceReport::From::BRIDGE;
  r.lowers = lowers;
  r.lowered = lowered;
  return r;
}

static void Rule()
{
  // the video of the Radeon 780M: 800 of 2700 MHz
  {
    CClockRaise c;
    Expect(!c.MayHelp(), "rule: the fidelity waits for a clock that nobody has read");
    c.Clock(800, 2700);
    Expect(c.MayHelp(), "rule: a low clock may help");
    Expect(c.Report(R(0.44), 0) == Action::NOTHING, "rule: raised after one second behind");
    Expect(c.Report(R(0.44), 1000) == Action::RAISE, "rule: not raised after two seconds behind at a low clock");
    c.Clock(2700, 2700);
    Expect(c.MayHelp() && c.Trying(), "rule: the fidelity does not wait for the try");
    Expect(c.Report(R(0.44), 2000) == Action::NOTHING && c.Report(R(0.30), 3000) == Action::NOTHING,
           "rule: judged by pictures of before");
    Expect(c.Report(R(0.0, 0, false), 4000) == Action::NOTHING, "rule: judged by one second");
    Expect(c.Report(R(0.0, 0, false), 5000) == Action::KEEP, "rule: what helps is not kept");
    Expect(c.Kept() && !c.MayHelp(), "rule: kept, and nothing more is waited for");
    for (int i = 6; i < 60; ++i)
      Expect(c.Report(R(0.5), i * 1000) == Action::NOTHING && c.Tick(i * 1000) == Action::NOTHING,
             "rule: something is done after it was kept");
  }
  // the clock is not what holds it back
  {
    CClockRaise c;
    c.Clock(2400, 2700);
    Expect(!c.MayHelp(), "rule: the fidelity waits with the clock high already");
    Expect(c.Report(R(0.44), 0) == Action::NOTHING && c.Report(R(0.44), 1000) == Action::NOTHING &&
               c.Report(R(0.44), 2000) == Action::NOTHING,
           "rule: raised with the clock high already");
    c.Clock(std::nullopt, 2700);
    Expect(!c.MayHelp() && c.Report(R(0.44), 3000) == Action::NOTHING, "rule: raised with a clock not known");
    c.Clock(800, std::nullopt);
    Expect(!c.MayHelp() && c.Report(R(0.44), 4000) == Action::NOTHING, "rule: raised with a highest clock not known");
  }
  // from what it was to what it is: whether it stays
  struct Case
  {
    const char* what;
    PaceReport before, after;
    Action want;
  };
  const Case cases[] = {
      {"the same", R(0.44), R(0.44), Action::UNDO},
      {"half of the skipped", R(0.44), R(0.21), Action::KEEP},
      {"a little less", R(0.44), R(0.35), Action::UNDO},
      {"more: the processor is short of the power that the graphics took", R(0.20), R(0.35), Action::UNDO},
      {"faster, with more of them late", R(0.20, 22.0), R(0.40, 9.0), Action::UNDO},
      {"faster, as many late", R(0.44, 22.0), R(0.40, 12.0), Action::KEEP},
      {"hardly faster", R(0.44, 22.0), R(0.40, 20.0), Action::UNDO},
  };
  for (const auto& x : cases)
  {
    CClockRaise c;
    c.Clock(800, 2700);
    c.Report(x.before, 0);
    Expect(c.Report(x.before, 1000) == Action::RAISE, std::string("rule: not raised: ") + x.what);
    c.Report(x.after, 3000);
    c.Report(x.after, 4000);
    Expect(c.Report(x.after, 5000) == x.want, std::string("rule: ") + x.what);
    Expect(!c.MayHelp(), std::string("rule: it is waited for after it was decided: ") + x.what);
    Expect(c.Report(x.before, 6000) == Action::NOTHING && c.Report(x.before, 7000) == Action::NOTHING,
           std::string("rule: tried twice in a video: ") + x.what);
    c.Restart();
    c.Clock(800, 2700);
    c.Report(x.before, 8000);
    Expect(c.Report(x.before, 9000) == Action::RAISE, std::string("rule: not tried in the next video: ") + x.what);
  }
  // the bridge: at the window that would lower the fidelity, or where it is lowered already
  {
    CClockRaise c;
    c.Clock(800, 2700);
    Expect(c.Report(Bridge(0.1, 18.0, true, false), 0) == Action::NOTHING, "rule: raised before the fidelity would go down");
    Expect(c.Report(Bridge(0.5, 22.0, true, true), 2000) == Action::RAISE, "rule: the fidelity goes down first");
    Expect(c.Report(R(0.0, 0, false), 9000) == Action::NOTHING, "rule: judged by another measure");
    c.Report(Bridge(0.0, 9.0, false, false), 5000);
    c.Report(Bridge(0.0, 9.0, false, false), 7000);
    Expect(c.Report(Bridge(0.0, 9.0, false, false), 9000) == Action::KEEP, "rule: the bridge: what helps is not kept");
    CClockRaise d;
    d.Clock(800, 2700);
    Expect(d.Report(Bridge(0.0, 15.0, false, false, true), 0) == Action::RAISE,
           "rule: the fidelity stays lowered at a low clock");
    CClockRaise e;
    e.Clock(800, 2700);
    for (int i = 0; i < 20; ++i)
      Expect(e.Report(Bridge(0.0, 12.0, false, false), i * 2000) == Action::NOTHING,
             "rule: raised for a video that keeps up");
  }
  // nothing comes to judge it by (subtitles all the time): twice, and no more
  {
    CClockRaise c;
    c.Clock(800, 2700);
    int raised = 0, undone = 0;
    bool on = false;
    double since = 0.0;
    for (double now = 0; now < 200000; now += 1000)
    {
      if (!on && c.Report(Bridge(0.5, 22.0, true, true), now) == Action::RAISE)
      {
        ++raised;
        on = true;
        since = now;
      }
      if (c.Tick(now) == Action::UNDO)
      {
        ++undone;
        on = false;
        Expect(now - since >= 12000 && now - since < 14000, "rule: a try of another length");
      }
    }
    Expect(raised == 2 && undone == 2 && !c.MayHelp(),
           "rule: " + std::to_string(raised) + " tries, " + std::to_string(undone) + " undone");
  }
  // refused by the driver; paused while it was tried
  {
    CClockRaise c;
    c.Clock(800, 2700);
    c.Report(Bridge(0.5, 22.0, true, true), 0);
    c.Refused();
    Expect(!c.MayHelp() && c.Report(Bridge(0.5, 22.0, true, true), 1000) == Action::NOTHING, "rule: refused, and tried again");
    CClockRaise d;
    for (int i = 0; i < 5; ++i)
    {
      d.Clock(800, 2700);
      Expect(d.Report(Bridge(0.5, 22.0, true, true), i * 1000) == Action::RAISE, "rule: a pause spends a try");
      d.Stopped();
      Expect(!d.MayHelp(), "rule: waited for while paused");
    }
    // ... and the video still has its two tries
    d.Clock(800, 2700);
    d.Report(Bridge(0.5, 22.0, true, true), 10000);
    Expect(d.Tick(23000) == Action::UNDO && d.MayHelp(), "rule: the pauses spent the tries");
  }
}

static void Step()
{
  constexpr double PERIOD = 1000.0 / 47.952;
  // a GPU whose pictures take 22.3 ms at every level but the lowest
  const auto play = [](CDVConvertStep& step, int windows, double ms, bool hold, std::vector<CDVStepDown::Step>& ended)
  {
    int64_t flip = 1000000000;
    CDVConvertStep::Frame before;
    for (int i = 0; i < windows * 48 + 200 && static_cast<int>(ended.size()) < windows; ++i)
    {
      CDVConvertStep::Frame frame;
      frame.valid = true;
      frame.format = 1ull << 63 | 7;
      frame.ladder = 0xf;
      frame.level = step.Level(frame.format, frame.ladder);
      const bool late = ms > PERIOD;
      flip += static_cast<int64_t>(PERIOD * 1e6 * (late ? 2 : 1));
      step.Committed(frame);
      const auto s = step.Timed(frame, ms, PERIOD, hold);
      step.Flipped(flip, PERIOD);
      if (s.frames)
        ended.push_back(s);
    }
  };
  {
    CDVConvertStep s;
    std::vector<CDVStepDown::Step> e;
    play(s, 1, 22.3, false, e);
    Expect(e.size() == 1 && e[0].behind && !e[0].held && e[0].changed && e[0].to == 1,
           "step: it waits where nobody asks it to");
  }
  {
    CDVConvertStep s;
    std::vector<CDVStepDown::Step> e;
    play(s, 3, 22.3, true, e);
    bool held = e.size() == 3;
    for (const auto& x : e)
      held = held && x.behind && x.held && !x.changed;
    Expect(held && s.Level(1ull << 63 | 7, 0xf) == 0, "step: the fidelity goes down while a higher clock may help");
    e.clear();
    play(s, 1, 22.3, false, e);
    Expect(e.size() == 1 && e[0].changed && e[0].to == 1, "step: it does not go down with the next window");
  }
  {
    CDVConvertStep s;
    std::vector<CDVStepDown::Step> e;
    play(s, 40, 22.3, true, e);
    size_t held = 0;
    while (held < e.size() && e[held].held)
      ++held;
    Expect(held == 16 && e.size() > held && e[held].changed, "step: held for " + std::to_string(held) + " windows");
  }
  {
    CDVConvertStep s;
    std::vector<CDVStepDown::Step> e;
    play(s, 4, 9.0, true, e);
    for (const auto& x : e)
      Expect(!x.behind && !x.held && !x.changed, "step: a video that keeps up is held");
  }
}

static void Others()
{
  using Pace = CDVStepDown::Pace;
  constexpr double PERIOD = 1000.0 / 47.952;
  constexpr uint64_t FORMAT = 1ull << 63 | 7;
  // the frames with menus of a GPU that takes 22.3 ms for them at the level of the others: the windows until they go
  // down, and how many of them it was told to wait in
  const auto levels = [&](auto& step, auto measured, auto changed, int windows, bool hold)
  {
    int ended = 0, held = 0;
    for (int i = 0; i < 200 + 48 * windows && ended < windows; ++i)
    {
      const auto s = measured(step, hold);
      if (s.frames == 0)
        continue;
      ++ended;
      Expect(!s.held || s.behind, "others: held for frames that keep up");
      held += s.held;
      if (changed(s))
        return std::pair(ended, held);
    }
    return std::pair(0, held);
  };
  const auto guiStep = [&](CDVGuiStep& s, bool hold)
  {
    s.Presented(FORMAT, 0, 0xf, s.Level(FORMAT, 0, 0xf, PERIOD), true, Pace::WAITING, PERIOD);
    return s.Measured(FORMAT, 0, 0xf, s.Level(FORMAT, 0, 0xf, PERIOD), 22.3, PERIOD, Pace::WAITING, hold);
  };
  const auto guiLevel = [&](CDVGuiLevel& s, bool hold)
  {
    s.Presented(FORMAT, 0, s.Level(FORMAT, 0, PERIOD), true, Pace::WAITING, PERIOD);
    return s.Measured(FORMAT, 0, s.Level(FORMAT, 0, PERIOD), 2, 22.3, PERIOD, Pace::WAITING, hold);
  };
  const auto stepped = [](const CDVGuiStep::Step& s) { return s.changed; };
  const auto levelled = [](const CDVGuiLevel::Step& s) { return s.change != CDVGuiLevel::Change::NONE; };
  using R2 = std::pair<int, int>;
  {
    CDVGuiStep a, b, c;
    Expect(levels(a, guiStep, stepped, 40, false) == R2(1, 0), "others: menus: the step of before");
    Expect(levels(b, guiStep, stepped, 40, true) == R2(17, 16), "others: menus: the step does not wait, or for ever");
    Expect(levels(c, guiStep, stepped, 3, true) == R2(0, 3) && levels(c, guiStep, stepped, 1, false) == R2(1, 0),
           "others: menus: the step does not go down with the next window");
    CDVGuiLevel d, e, f;
    Expect(levels(d, guiLevel, levelled, 40, false) == R2(1, 0), "others: menus: the level of before");
    Expect(levels(e, guiLevel, levelled, 40, true) == R2(17, 16), "others: menus: the level does not wait, or for ever");
    Expect(levels(f, guiLevel, levelled, 3, true) == R2(0, 3) && levels(f, guiLevel, levelled, 1, false) == R2(1, 0),
           "others: menus: the level does not go down with the next window");
  }
  // HDR over the transport of Dolby Vision: the frame that gives it up
  using Guard = HDR10_TUNNEL::CHdr10TunnelGuard;
  const auto gives = [&](bool help, int frames, double ms, int& holds, int& ended)
  {
    Guard g;
    for (int i = 0; i < frames; ++i)
    {
      const bool trip = g.Frame(ms, PERIOD);
      const bool hold = g.Hold(help);
      holds += hold;
      ended += !hold && g.Ended();
      if (trip && !hold)
        return i + 1;
    }
    return 0;
  };
  int holds = 0, ended = 0;
  const int before = static_cast<int>(Guard::WARMUP + Guard::WINDOW);
  Expect(gives(false, 5000, 19.0, holds, ended) == before && holds == 0 && ended == 0, "others: the tunnel of before");
  Expect(gives(true, 5000, 19.0, holds, ended) == before + 16 * static_cast<int>(Guard::WINDOW) && holds == 16,
         "others: the tunnel does not wait, or for ever: " + std::to_string(holds));
  holds = ended = 0;
  Expect(gives(true, 30 + 90 * 5, 9.0, holds, ended) == 0 && holds == 0 && ended == 5,
         "others: a tunnel that keeps up is held, or says nothing");
}

static void Clocks()
{
  Expect(HighestSclk("0: 800Mhz *\n1: 1100Mhz \n2: 2700Mhz \n") == 2700u, "clock: the highest of three levels");
  Expect(HighestSclk("0: 2700Mhz\n1: 800Mhz *\n") == 2700u, "clock: the highest, first");
  Expect(!HighestSclk(""), "clock: the highest of nothing");
  Expect(!HighestSclk("OD_SCLK:\nnothing\n"), "clock: the highest of no level");
  Expect(MarkedSclk("0: 800Mhz \n1: 1200Mhz *\n2: 2700Mhz \n") == 1200u, "clock: the level marked");
  Expect(MarkedSclk("S: 25Mhz *\n0: 500Mhz \n") == 25u, "clock: the level marked, asleep");
  Expect(!MarkedSclk("0: 800Mhz\n1: 1200Mhz\n"), "clock: no level marked");
  Expect(!MarkedSclk("0: 800 *\n: *\n*\n"), "clock: what is not a level");
}

//! A GPU of amdgpu as its files in sysfs, and how a video goes on it
struct Gpu
{
  std::mutex lock;
  std::map<std::string, std::string> files;
  std::string driver{"amdgpu"};
  bool profiles{false};
  bool helps{true}; //!< a higher clock does make the video keep up
  int reads{0};
  std::vector<std::string> writes, log;

  static constexpr const char* DEVICE = "/sys/devices/pci0000:00/0000:c5:00.0";
  Gpu() { files[Level()] = "auto\n"; }
  static std::string Level() { return std::string(DEVICE) + "/power_dpm_force_performance_level"; }
  static std::string Profile() { return std::string(DEVICE) + "/pp_power_profile_mode"; }
  std::string preference{"0"};

  bool fast{false}; //!< its clock is high already, whoever raised it
  bool High() { return fast || files[Level()] == "high\n" || preference == "5"; }
  Files Calls()
  {
    Files f;
    f.read = [this](const std::string& path) -> std::optional<std::string>
    {
      std::unique_lock l(lock);
      if (path.rfind(DEVICE, 0) == 0)
        ++reads;
      if (path == std::string(DEVICE) + "/pp_dpm_sclk")
        return High() ? "0: 800Mhz \n1: 1100Mhz \n2: 2700Mhz *\n" : "0: 800Mhz *\n1: 1100Mhz \n2: 2700Mhz \n";
      if (path == Profile())
        return profiles ? std::optional<std::string>(preference == "5" ? "0 BOOTUP_DEFAULT:\n5 COMPUTE*:\n"
                                                                       : "0 BOOTUP_DEFAULT*:\n5 COMPUTE:\n")
                        : std::nullopt;
      const auto found = files.find(path);
      return found == files.end() ? std::nullopt : std::optional<std::string>(found->second);
    };
    f.write = [this](const std::string& path, const std::string& value)
    {
      std::unique_lock l(lock);
      writes.push_back(path.substr(path.rfind('/') + 1) + "=" + value);
      if (path == Profile())
        preference = value;
      else
        files[path] = value + "\n";
      return 0;
    };
    f.exists = [this](const std::string& path)
    {
      std::unique_lock l(lock);
      return path == Profile() ? profiles : files.count(path) != 0;
    };
    f.realPath = [](const std::string&) { return std::optional<std::string>(DEVICE); };
    f.linkName = [this](const std::string&) { return std::optional<std::string>(driver); };
    f.replace = [this](const std::string& path, const std::string& text)
    {
      std::unique_lock l(lock);
      files[path] = text;
      return true;
    };
    f.remove = [this](const std::string& path)
    {
      std::unique_lock l(lock);
      files.erase(path);
    };
    return f;
  }
  std::string Writes()
  {
    std::unique_lock l(lock);
    std::string all;
    for (const auto& w : writes)
      all += (all.empty() ? "" : " ") + w;
    return all;
  }
  bool Record()
  {
    std::unique_lock l(lock);
    return files.count("/run/hades-gpu-profile") != 0;
  }
  bool Said(const std::string& text)
  {
    std::unique_lock l(lock);
    for (const auto& line : log)
      if (line.find(text) != std::string::npos)
        return true;
    return false;
  }
};

struct Player
{
  Gpu& gpu;
  Wanted wanted;
  std::unique_ptr<CGPUPowerProfile> power;
  Player(Gpu& g, Wanted w) : gpu(g), wanted(w)
  {
    CGPUPowerProfile::Config config;
    config.files = gpu.Calls();
    config.wanted = [this] { return wanted; };
    config.log = [this](bool, const std::string& line)
    {
      std::unique_lock l(gpu.lock);
      gpu.log.push_back(line);
    };
    config.linger = 600ms;
    config.sample = 100ms;
    power = std::make_unique<CGPUPowerProfile>(std::move(config), 0);
  }
  //! Kodi's own shaders draw a video that falls behind at the low clock (a "second" in 250 ms)
  void Play(double seconds, bool heavy = true)
  {
    for (int i = 0; i < seconds * 4; ++i)
    {
      std::this_thread::sleep_for(250ms);
      bool high;
      {
        std::unique_lock l(gpu.lock);
        high = gpu.High() && gpu.helps;
      }
      const bool behind = heavy && !high;
      power->Pace(R(behind ? 0.44 : 0.0, 0.0, behind));
    }
  }
};

static void OnGpu(const char* name)
{
  const std::string n = name;
  const auto is = [&n](const char* what) { return n == what; };
  Gpu gpu;
  Wanted wanted;
  wanted.raise = true;
  const std::string RAISED = "power_dpm_force_performance_level=high";
  const std::string BACK = RAISED + " power_dpm_force_performance_level=auto";
  if (is("helps"))
  {
    Player p(gpu, wanted);
    p.Play(4.0);
    Expect(gpu.Writes() == RAISED && gpu.Record() && p.power->Raised(), n + ": " + gpu.Writes());
    Expect(gpu.Said("44 % of the pictures skipped") && gpu.Said("at 800 MHz of 2700 MHz") && gpu.Said("raised, it helps"),
           n + ": the log does not say why");
    p.power->VideoEnded();
    std::this_thread::sleep_for(200ms);
    Expect(gpu.Writes() == BACK && !gpu.Record() && !p.power->Raised(), n + ": after the video: " + gpu.Writes());
  }
  else if (is("does not help"))
  {
    gpu.helps = false;
    Player p(gpu, wanted);
    p.Play(6.0);
    Expect(gpu.Writes() == BACK && !gpu.Record() && !p.power->Raised(), n + ": " + gpu.Writes());
    Expect(gpu.Said("raised, it does not help"), n + ": the log does not say it");
  }
  else if (is("paused"))
  {
    Player p(gpu, wanted);
    p.Play(4.0);
    std::this_thread::sleep_for(1000ms);
    Expect(gpu.Writes() == BACK && !gpu.Record(), n + ": the clock stays high: " + gpu.Writes());
    p.Play(1.0);
    Expect(gpu.Writes() == BACK + " " + RAISED, n + ": it goes on: " + gpu.Writes());
    p.power.reset();
    Expect(gpu.Writes() == BACK + " " + BACK && !gpu.Record(), n + ": Kodi ends: " + gpu.Writes());
  }
  else if (is("the next video keeps up"))
  {
    Player p(gpu, wanted);
    p.Play(4.0);
    p.power->VideoEnded();
    std::this_thread::sleep_for(200ms);
    p.Play(2.0, false);
    Expect(gpu.Writes() == BACK, n + ": " + gpu.Writes());
  }
  else if (is("the next video is judged anew"))
  {
    Player p(gpu, wanted);
    p.Play(4.0);
    p.power->VideoEnded();
    std::this_thread::sleep_for(200ms);
    {
      std::unique_lock l(gpu.lock);
      gpu.helps = false;
    }
    p.Play(6.0);
    Expect(gpu.Writes() == BACK + " " + BACK && !p.power->Raised(), n + ": " + gpu.Writes());
  }
  else if (is("keeps up"))
  {
    Player p(gpu, wanted);
    p.Play(4.0, false);
    Expect(gpu.Writes().empty() && gpu.reads == 0 && gpu.log.empty(),
           n + ": " + std::to_string(gpu.reads) + " reads, " + gpu.Writes());
  }
  else if (is("setting off"))
  {
    wanted.raise = false;
    Player p(gpu, wanted);
    // (what goes down with its first window asks before anything was reported: nothing is waited for)
    PaceReport first = R(1.0, 40.0, true);
    first.lowers = true;
    Expect(p.power->Waits(first) == KODI::CLOCK_FIRST::Answer::NO, n + ": the first question waits");
    p.Play(4.0);
    Expect(gpu.Writes().empty() && !p.power->MayHelp(), n + ": " + gpu.Writes());
  }
  else if (is("another driver"))
  {
    gpu.driver = "nvidia";
    Player p(gpu, wanted);
    p.Play(4.0);
    p.power->Drawn(Drawing::NATIVE);
    Expect(gpu.Writes().empty() && !p.power->MayHelp() && gpu.log.empty(), n + ": " + gpu.Writes());
  }
  else if (is("someone else's level"))
  {
    gpu.files[Gpu::Level()] = "low\n";
    Player p(gpu, wanted);
    p.Play(4.0);
    Expect(gpu.Writes().empty() && !p.power->MayHelp(), n + ": " + gpu.Writes());
  }
  else if (is("with profiles"))
  {
    gpu.profiles = true;
    Player p(gpu, wanted);
    p.Play(4.0);
    Expect(gpu.Writes() == "pp_power_profile_mode=0 pp_power_profile_mode=5" && gpu.Record(), n + ": " + gpu.Writes());
    p.power->VideoEnded();
    std::this_thread::sleep_for(200ms);
    Expect(gpu.Writes() == "pp_power_profile_mode=0 pp_power_profile_mode=5 pp_power_profile_mode=0" && !gpu.Record(),
           n + ": after the video: " + gpu.Writes());
  }
  else if (is("profiles turned off by hand"))
  {
    gpu.profiles = true;
    wanted.profile = false;
    Player p(gpu, wanted);
    p.Play(4.0);
    Expect(gpu.Writes().empty(), n + ": " + gpu.Writes());
  }
  else if (is("the bridge"))
  {
    // the bridge draws, and its step-down waits for the clock
    Player p(gpu, wanted);
    bool waited = false, waitedAfter = false;
    for (int i = 0; i < 20; ++i)
    {
      for (int k = 0; k < 10; ++k)
      {
        p.power->Drawn(Drawing::CONVERSION);
        std::this_thread::sleep_for(25ms);
      }
      bool high;
      {
        std::unique_lock l(gpu.lock);
        high = gpu.High();
      }
      const bool may = p.power->MayHelp();
      (i < 6 ? waited : waitedAfter) |= may;
      if (i >= 2)
        p.power->Pace(Bridge(high ? 0.0 : 0.5, high ? 9.0 : 22.3, !high, !high && may));
    }
    Expect(waited, n + ": the fidelity does not wait for the clock");
    Expect(gpu.Writes() == RAISED && p.power->Raised() && !p.power->MayHelp(), n + ": " + gpu.Writes());
    (void)waitedAfter;
    std::this_thread::sleep_for(900ms);
    Expect(gpu.Writes() == BACK && !gpu.Record(), n + ": after its last picture: " + gpu.Writes());
  }
  else if (n.rfind("sharpened", 0) == 0)
  {
    // Kodi's own shaders draw it, with a picture every 5 ms (a refresh): sharpened, they do not do at the low clock
    using KODI::PICTURE_EXTRAS::Extra;
    constexpr double PERIOD = 1000.0 / 47.952;
    if (is("sharpened, the clock does not help"))
      gpu.helps = false;
    if (is("sharpened, the clock is high"))
      gpu.fast = true, gpu.helps = false;
    if (is("sharpened, another driver"))
      gpu.driver = "nvidia";
    if (is("sharpened, setting off"))
      wanted.raise = false;
    Player p(gpu, wanted);
    KODI::PICTURE_EXTRAS::CMeter meter;
    int asked = 0;
    meter.AskBefore(
        [&](const KODI::CHROMA::CStepDown::Window& w, bool down)
        {
          PaceReport r = R(static_cast<double>(w.over) / w.frames, w.averageMs, w.behind);
          r.from = PaceReport::From::EXTRAS;
          r.lowers = down;
          const auto answer = p.power->Waits(r);
          asked += answer == KODI::CLOCK_FIRST::Answer::ASKED;
          return answer;
        });
    meter.Start(KODI::PICTURE_EXTRAS::CMeter::Measure::GPU_TIME);
    meter.Has(false, true);
    int taken = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 1200 && !taken; ++i)
    {
      std::this_thread::sleep_until(start + i * 5ms);
      bool high;
      {
        std::unique_lock l(gpu.lock);
        high = gpu.High() && gpu.helps;
      }
      // (late in one picture of four: the window of before decides, not one alone)
      if (meter.Timed(!high && i % 4 == 0 ? 18.0 : 9.0, PERIOD))
        taken = i + 1;
    }
    const int before = 3 * 48; // the first SKIP pictures, and two windows
    const std::string what = n + ": taken with picture " + std::to_string(taken) + ", asked " + std::to_string(asked) +
                             ", " + gpu.Writes();
    if (is("sharpened"))
    {
      Expect(!taken && gpu.Writes() == RAISED && gpu.Said("raised, it helps") && !p.power->MayHelp(), what);
      p.power->VideoEnded();
      std::this_thread::sleep_for(200ms);
      Expect(gpu.Writes() == BACK && !gpu.Record(), n + ": after the video: " + gpu.Writes());
    }
    else if (is("sharpened, the clock does not help"))
      Expect(taken > before && gpu.Writes() == BACK && gpu.Said("raised, it does not help"), what);
    else if (is("sharpened, the clock is high"))
      Expect(taken >= before && taken < before + 48 && gpu.Writes().empty(), what);
    else
      Expect(taken == before && asked == 0 && gpu.Writes().empty(), what);
  }
  else if (is("ended without undoing it"))
  {
    // the record of a Kodi that was killed: the next one undoes it, before any video
    gpu.files[Gpu::Level()] = "high\n";
    gpu.files["/run/hades-gpu-profile"] = std::string("device=") + Gpu::DEVICE + "\nkind=high\nlevel=auto\n";
    Player p(gpu, wanted);
    std::this_thread::sleep_for(300ms);
    Expect(gpu.Writes() == "power_dpm_force_performance_level=auto" && !gpu.Record(), n + ": " + gpu.Writes());
  }
  else
    Expect(false, n + ": no such case");
}

int main()
{
  Window();
  Rule();
  Step();
  Others();
  Clocks();
  std::vector<std::thread> runs;
  for (const char* name : {"helps", "does not help", "paused", "the next video keeps up",
                           "the next video is judged anew", "keeps up", "setting off",
                           "another driver", "someone else's level", "with profiles", "profiles turned off by hand",
                           "the bridge", "ended without undoing it", "sharpened",
                           "sharpened, the clock does not help", "sharpened, the clock is high",
                           "sharpened, another driver", "sharpened, setting off"})
    runs.emplace_back(OnGpu, name);
  for (auto& run : runs)
    run.join();
  if (failed)
    std::printf("FAILED (%d of %d)\n", failed, checks);
  else
    std::printf("ALL PASSED: %d checks\n", checks);
  return failed ? 1 : 0;
}
