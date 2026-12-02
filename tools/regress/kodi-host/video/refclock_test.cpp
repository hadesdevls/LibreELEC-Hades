// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// refclock_test.cpp (1.3, point 40: "Sync playback to display", off by default): VideoReferenceClock.cpp of the tree
// under test, built with the stand-ins of refclock_stub/stubs.h (a system clock that the test moves, a CVideoSync of
// its own whose setups and vblanks the test decides), run on its own thread as in Kodi:
//  - two hours of vblanks of 23.976 Hz at the speed of 24 fps (1.001, as VideoPlayer sets it for a video of 24 fps on
//    a display of 23.976 Hz), and the vblanks stop (the display changes its mode): the time of the clock goes on from
//    where it was, on the system clock, and again when the vblanks are set up anew; before, it went back by what it
//    had gone apart from the system clock (7.2 s)
//  - setups that fail twice and then work: the clock runs from the vblanks again; before, its thread ended at the
//    first failure, and the clock ran from the system clock for good
//  - the vblanks that the clock counts by itself where none came (GetTime()): one each period of the refresh rate as
//    it is (23.976 Hz: 1000 in 1000.5 periods); before, of 24 Hz (1001)
// Prints FAIL lines and "REFCLOCK-TEST PASSED" or "REFCLOCK-TEST FAILED (n)" last.
#include "cores/VideoPlayer/VideoReferenceClock.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <string>
#include <thread>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
  else
    std::printf("ok: %s\n", what.c_str());
}

constexpr double RATE = 24000.0 / 1001.0;
const int64_t PERIOD = static_cast<int64_t>(std::llround(1e9 / RATE));

// What the test asks of the vblanks: the setups to answer, and a run that does what the test says, step by step
std::mutex g_m;
std::condition_variable g_cv;
std::deque<bool> g_setups;
int g_setupCalls = 0;
int g_runs = 0;
bool g_inRun = false;
std::function<void(CVideoReferenceClock*)> g_step; // the step to run in the current run (empty: none)
bool g_endRun = false;

class CTestSync : public CVideoSync
{
public:
  using CVideoSync::CVideoSync;
  bool Setup() override
  {
    std::lock_guard l(g_m);
    ++g_setupCalls;
    g_cv.notify_all();
    if (g_setups.empty())
      return false;
    const bool ok = g_setups.front();
    g_setups.pop_front();
    return ok;
  }
  void Run(CEvent&) override
  {
    std::unique_lock l(g_m);
    ++g_runs;
    g_inRun = true;
    g_cv.notify_all();
    while (true)
    {
      g_cv.wait(l, [] { return g_step || g_endRun; });
      if (g_step)
      {
        auto step = std::move(g_step);
        g_step = nullptr;
        l.unlock();
        step(m_refClock);
        l.lock();
        g_cv.notify_all();
        continue;
      }
      g_endRun = false;
      g_inRun = false;
      g_cv.notify_all();
      return;
    }
  }
  void Cleanup() override {}
  float GetFps() override { return static_cast<float>(RATE); }
};

void Do(std::function<void(CVideoReferenceClock*)> step)
{
  std::unique_lock l(g_m);
  g_step = std::move(step);
  g_cv.notify_all();
  g_cv.wait(l, [] { return !g_step; });
}

template<typename P>
bool WaitFor(P p, int ms = 5000)
{
  std::unique_lock l(g_m);
  return g_cv.wait_for(l, std::chrono::milliseconds(ms), p);
}
} // namespace

int main()
{
  g_makeSync = [](CVideoReferenceClock* c) { return std::make_unique<CTestSync>(c); };
  {
    std::lock_guard l(g_m);
    g_setups = {true, true, false, false, true};
  }
  CVideoReferenceClock clock;
  check(WaitFor([] { return g_inRun; }), "the vblanks are set up and run");

  // Two hours of vblanks at the speed of 24 fps for a video of 23.976
  int64_t before = 0;
  Do(
      [&](CVideoReferenceClock* c)
      {
        c->SetSpeed(1001.0 / 1000.0);
        const int n = static_cast<int>(RATE * 7200.0);
        for (int i = 0; i < n; ++i)
        {
          g_host += PERIOD;
          c->UpdateClock(1, static_cast<uint64_t>(g_host.load()));
        }
        before = c->GetTime();
      });
  const double apart = static_cast<double>(before - g_host.load()) / 1e9;
  std::printf("after two hours the clock is %.3f s ahead of the system clock\n", apart);
  check(apart > 7.0 && apart < 7.4, "the clock went 7.2 s apart from the system clock in two hours (as a run does)");

  // The vblanks stop (a change of mode): the clock from the system clock
  {
    std::lock_guard l(g_m);
    g_endRun = true;
    g_cv.notify_all();
  }
  check(WaitFor([] { return g_runs == 2 && g_inRun; }), "the vblanks are set up again after they stopped");
  // (between the runs the clock ran from the system clock: what it gives now, the vblanks set up again)
  const int64_t again = clock.GetTime();
  std::printf("after the vblanks were set up again: %+.6f s against the time before\n",
              static_cast<double>(again - before) / 1e9);
  check(again >= before && again - before < 2 * PERIOD,
        "the vblanks set up again: the clock goes on from where it was (not back to the system clock)");
  // ... and runs on from there: a second of vblanks is a second of the clock (a clock set back to the system clock
  // and held at the time it gave last would stand still)
  int64_t aSecondLater = 0;
  Do(
      [&](CVideoReferenceClock* c)
      {
        c->SetSpeed(1.0);
        for (int i = 0; i < 24; ++i)
        {
          g_host += PERIOD;
          c->UpdateClock(1, static_cast<uint64_t>(g_host.load()));
        }
        aSecondLater = c->GetTime(false);
      });
  const double ran = static_cast<double>(aSecondLater - again) / 1e9;
  std::printf("24 vblanks after it was set up again, the clock ran %.6f s\n", ran);
  check(ran > 0.99 && ran < 1.01, "the vblanks set up again: the clock runs on (24 vblanks are a second)");

  // The vblanks it counts by itself: 1000.5 periods without a vblank
  int64_t counted = 0;
  Do(
      [&](CVideoReferenceClock* c)
      {
        c->SetSpeed(1.0);
        g_host += PERIOD;
        c->UpdateClock(1, static_cast<uint64_t>(g_host.load()));
        const int64_t t0 = c->GetTime(false);
        g_host += PERIOD * 1000 + PERIOD / 2;
        counted = std::llround(static_cast<double>(c->GetTime(false) - t0) / (1e9 / RATE));
      });
  std::printf("vblanks counted in 1000.5 periods without one: %lld\n", static_cast<long long>(counted));
  check(counted == 1000, "1000 vblanks counted in 1000.5 periods of 23.976 Hz (not 1001: the rate of 24)");

  // Setups that fail twice and then work
  {
    std::lock_guard l(g_m);
    g_endRun = true;
    g_cv.notify_all();
  }
  check(WaitFor([] { return g_runs == 3 && g_inRun; }, 10000),
        "setups that fail twice, then work: the clock runs from the vblanks again");
  std::printf("setups asked: %d, runs: %d\n", g_setupCalls, g_runs);

  // the end, as Kodi's: a stop ends a run and the thread
  {
    std::lock_guard l(g_m);
    g_endRun = true;
    g_setups.clear();
    g_cv.notify_all();
  }
  std::printf("REFCLOCK-TEST %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  std::fflush(stdout);
  return failures ? 1 : 0;
}
