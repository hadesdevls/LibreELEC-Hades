/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Hades 1.3: the order in which the resources of the display are told of a loss and of its end
// (windowing/gbm/DispResourceList.h). The audio engine registers first and, while it lists its
// outputs, answers a loss only when that is done; the thread that changes the mode waits for it. A
// player told after it ran its clock all that time (issue #33: a picture skipped 0.7 s after the
// first one of a 3D video was shown, after a change of mode that waited 550 ms for the engine).
// Built with the header of a Kodi tree; with the header as it was, the checks of the order fail.

#include "windowing/gbm/DispResourceList.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

using namespace KODI::WINDOWING::GBM;
using Clock = std::chrono::steady_clock;

namespace
{
int g_fail = 0;
void Check(bool ok, const char* what)
{
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok)
    ++g_fail;
}

std::vector<std::string> g_told;

// the player's clock: runs from its start until it is paused, again when it is resumed
struct FakeClock
{
  Clock::time_point runningSince{};
  double ranMs = 0;
  bool paused = false;
  void Start() { runningSince = Clock::now(); }
  void Pause(bool on)
  {
    if (on && !paused)
      ranMs += std::chrono::duration<double, std::milli>(Clock::now() - runningSince).count();
    if (!on && paused)
      runningSince = Clock::now();
    paused = on;
  }
};

struct FakeEngine : IDispResource
{
  int busyMs = 0;
  void OnLostDisplay() override
  {
    g_told.push_back("engine lost");
    // the answer comes once the engine has listed its outputs
    std::this_thread::sleep_for(std::chrono::milliseconds(busyMs));
  }
  void OnResetDisplay() override { g_told.push_back("engine reset"); }
};

struct FakePlayer : IDispResource
{
  FakeClock clock;
  void OnLostDisplay() override
  {
    g_told.push_back("player lost");
    clock.Pause(true);
  }
  void OnResetDisplay() override
  {
    g_told.push_back("player reset");
    clock.Pause(false);
  }
};

struct FakeSync : IDispResource
{
  void OnLostDisplay() override { g_told.push_back("sync lost"); }
  void OnResetDisplay() override { g_told.push_back("sync reset"); }
};
} // namespace

int main()
{
  std::atomic<bool> lost{false};
  CDispResourceList list(lost);
  FakeEngine engine;
  FakePlayer player;
  FakeSync sync;
  engine.busyMs = 300;

  // as Kodi registers them: the engine as Kodi starts, a player as it opens a video, the
  // reference clock's sync while the video plays
  list.Register(&engine);
  list.Register(&player);
  list.Register(&sync);

  // a change of mode while the video plays: the clock has run 0 ms when the loss is told
  player.clock.Start();
  const Clock::time_point lostAt = Clock::now();
  Check(list.TellLost(), "a loss is told");
  const double tellMs = std::chrono::duration<double, std::milli>(Clock::now() - lostAt).count();
  std::printf("     the loss took %.0f ms to tell; the clock ran %.1f ms of it\n", tellMs,
              player.clock.ranMs);
  Check(tellMs >= 290, "the engine held the thread that tells (as an engine that lists its outputs)");
  Check(player.clock.ranMs < 20, "the clock of the player is paused before anything waits");
  Check(g_told == std::vector<std::string>({"sync lost", "player lost", "engine lost"}),
        "a loss is told to the last one registered first");
  Check(!list.TellLost(), "a loss is not told twice");
  Check(g_told.size() == 3, "nobody is told twice");

  g_told.clear();
  list.TellReset();
  Check(g_told == std::vector<std::string>({"engine reset", "player reset", "sync reset"}),
        "its end is told to the first one registered first: the clock resumes after the engine");
  Check(!lost, "the display is back");

  // one that registers during a loss is told of it at once, and of its end with the others
  // (CDispResourceList, as before)
  g_told.clear();
  FakePlayer late;
  engine.busyMs = 0;
  list.TellLost();
  list.Register(&late);
  Check(g_told.back() == "player lost", "one that registers during a loss is told of it");
  g_told.clear();
  list.TellReset();
  Check(g_told.size() == 4 && g_told.back() == "player reset", "... and of its end");

  // one unregistered by a call before it is not told
  list.Unregister(&late);
  list.Unregister(&sync);
  g_told.clear();
  list.TellLost();
  list.TellReset();
  Check(g_told == std::vector<std::string>(
                      {"player lost", "engine lost", "engine reset", "player reset"}),
        "the ones left, in the same pairs");

  std::printf(g_fail ? "FAILED %d\n" : "PASSED\n", g_fail);
  return g_fail ? 1 : 0;
}
