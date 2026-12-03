// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: the work of the look after a hot-plug event that can block is done on a thread of its own, and
// the frame that starts it, and each frame after it, never waits for it (HotplugRelink.h: OffFrame).
//
// On an RTX 4080 SUPER with three displays connected, the probe of every output after the display's hot-plug that
// follows each change of mode (nvidia-drm asks each display for its state and EDID again) ran on the thread that
// draws: a gap of about 250 ms about 2 s after each start of Dolby Vision, and a picture skipped as late. The probe now
// runs as the read of the display's SCDC does: started off the frame, its answer taken by a later frame once it is
// there.
//
// g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -I<kodi>/xbmc/windowing/gbm offframe_test.cpp
#include "HotplugRelink.h"

#include <chrono>
#include <cstdio>
#include <future>
#include <optional>
#include <string>
#include <thread>

using namespace HOTPLUG_RELINK;
using Clock = std::chrono::steady_clock;

namespace
{
// (a work that blocks as a probe does, until it is let go: 300 ms after it starts, by a thread of the test, so that a
// frame that waits for it shows as a frame that took 300 ms, and nothing hangs)
constexpr int BLOCK_MS = 300;

int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

int64_t MsSince(Clock::time_point t)
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count();
}

// The answer, frame after frame (a frame every millisecond here), within limitMs
std::optional<int> TakeWithin(OffFrame<int>& work, int64_t& took, int limitMs)
{
  const auto start = Clock::now();
  while (MsSince(start) < limitMs)
  {
    if (auto answer = work.Take(took))
      return answer;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return std::nullopt;
}
} // namespace

int main()
{
  OffFrame<int> work;
  int64_t took = -1;

  Check(!work.InFlight(), "nothing in flight at first");
  Check(!work.Take(took) && took == -1, "nothing in flight: no answer, and nothing measured");

  {
    std::promise<void> release;
    std::shared_future<void> gate = release.get_future().share();
    std::thread letGo(
        [&release]
        {
          std::this_thread::sleep_for(std::chrono::milliseconds(BLOCK_MS));
          release.set_value();
        });

    // the frame that starts it does not wait for it
    const auto started = Clock::now();
    work.Start(
        [gate]
        {
          gate.wait();
          return 42;
        });
    const int64_t startMs = MsSince(started);
    Check(startMs < 50, "the frame that starts the probe waited " + std::to_string(startMs) + " ms for it");
    Check(work.InFlight(), "started: in flight");

    // 100 frames while it blocks: none waits, none has an answer
    const auto frames = Clock::now();
    int answered = 0;
    for (int i = 0; i < 100; ++i)
      if (work.Take(took))
        ++answered;
    const int64_t framesMs = MsSince(frames);
    Check(framesMs < 50, "100 frames while the probe blocks took " + std::to_string(framesMs) +
                             " ms: a frame waited for it");
    Check(answered == 0, "an answer came while the probe blocked: " + std::to_string(answered));
    Check(work.InFlight(), "still in flight while it blocks");

    // its answer, on a later frame once it is there, once
    const std::optional<int> answer = TakeWithin(work, took, 5000);
    Check(answer && *answer == 42, "the answer of the probe is taken once it is there");
    Check(took >= BLOCK_MS - 20, "how long it took is measured from its start: " + std::to_string(took) + " ms");
    Check(!work.InFlight(), "taken: nothing in flight");
    Check(!work.Take(took), "taken once");
    letGo.join();
  }

  // a work that is already done: its answer on the next frame
  {
    work.Start([] { return 7; });
    const std::optional<int> answer = TakeWithin(work, took, 5000);
    Check(answer && *answer == 7, "a second probe, started after the first was taken");
  }

  if (g_failures)
    std::printf("OFFFRAME-TEST: %d checks, %d failed\n", g_checks, g_failures);
  else
    std::printf("OFFFRAME-TEST PASSED: %d checks\n", g_checks);
  return g_failures ? 1 : 0;
}
