/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "HadesScopesGL.h"
#include "HadesScopesService.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <semaphore>
#include <thread>
#include <utility>

using namespace HADES_SCOPES;
namespace
{
std::binary_semaphore idle{0}, drawn{0}, resumeDrawing{0};
std::atomic<bool> holdDrawing{false};
#include <scopedrawer.inc>

int failures = 0;

void Check(bool ok, const char* name)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", name);
  if (!ok)
    ++failures;
}

void Await(std::binary_semaphore& step)
{
  if (!step.try_acquire_for(std::chrono::seconds(10)))
  {
    std::fprintf(stderr, "Analyzer worker did not reach the next step\n");
    std::abort();
  }
}

auto Frame(int level)
{
  auto job = std::make_unique<std::pair<Pass, Context>>();
  auto& frame = job->first;
  frame.output = ParamsOf(job->second.output, 1, 1, 0.0);
  frame.outputCounts.resize(WORDS);
  AccumulateSample(frame.outputCounts.data(), frame.output, 0, 0, level, level, level);
  return job;
}
} // namespace

int main()
{
  Service service;
  CDrawer& drawer = service.drawer;
  Shown shown;
  auto changed = [&] { return drawer.Take(shown, shown.generation); };
  auto run = [&](int code)
  {
    drawer.Post(Frame(code));
    Await(idle);
    return changed() && shown.state == State::MEASURED && shown.outStats.maxCode == code;
  };
  auto hold = [&](int code)
  {
    holdDrawing = true;
    drawer.Post(Frame(code));
    Await(drawn);
  };
  auto release = [&]
  {
    resumeDrawing.release();
    Await(idle);
  };
  drawer.Start();
  Await(idle);
  Check(!changed(), "starts waiting for the first pass");
  Check(run(640) && shown.mode == WaveMode::LUMA, "draws a measured pass");
  const auto first = shown.history.pixels;
  drawer.Late(true);
  Check(changed() && shown.late && shown.state == State::MEASURED, "late keeps the current plot");
  drawer.m_mode = WaveMode::RGB;
  drawer.Redraw();
  Await(idle);
  Check(changed() && shown.mode == WaveMode::RGB && shown.late && shown.history.pixels == first,
        "redrawing a valid pass keeps history and lateness");
  drawer.Late(false);
  Check(changed() && !shown.late, "late indication clears");
  service.contexts[7] = Context{};
  service.Unavailable(State::OWN_PLANE, "");
  Check(service.contexts.empty(), "no context left for an older GPU result");
  Check(changed() && shown.state == State::OWN_PLANE, "separate plane replaces measured state");
  Check(shown.waveform.pixels.empty() && !shown.outStats.valid, "unavailable drops old image and numbers");
  drawer.m_mode = WaveMode::PARADE;
  drawer.Redraw();
  Await(idle);
  Check(!changed() && shown.state == State::OWN_PLANE, "redraw cannot revive a lost plane");
  Check(run(640) && shown.mode == WaveMode::PARADE && shown.history.pixels == first,
        "fresh pass recovers in the selected mode with fresh history");
  hold(768);
  service.Unavailable(State::NO_COMPUTE, "link");
  Check(changed() && shown.state == State::NO_COMPUTE && shown.why == "link", "failure during draw");
  release();
  Check(!changed() && shown.state == State::NO_COMPUTE, "in-flight image cannot replace a failure");
  service.Unavailable(State::NO_COMPUTE, "link");
  changed();
  hold(512);
  drawer.Post(Frame(300));
  drawer.Redraw();
  service.Unavailable(State::NO_COMPUTE, "link");
  release();
  Check(!changed() && shown.state == State::NO_COMPUTE,
        "same failure invalidates drawing and queued work without another notification");
  service.Unavailable(State::NO_COMPUTE, "init");
  Check(changed() && shown.why == "init", "new failure reason is delivered");
  hold(300);
  service.Unavailable(State::OWN_PLANE, "");
  changed();
  drawer.Post(Frame(640));
  release();
  Check(changed() && shown.state == State::MEASURED && shown.outStats.maxCode == 640 &&
            shown.history.pixels == first, "new pass after invalidation survives the previous draw");
  hold(128);
  drawer.Post(Frame(256));
  drawer.Post(Frame(384));
  release();
  Check(changed() && shown.outStats.maxCode == 384 && shown.history.pixels != first,
        "newest pass wins and history grows within a stream");
  service.Unavailable(State::STOPPED, "");
  Check(changed() && shown.state == State::STOPPED, "cost limit stops measurement");
  drawer.Redraw();
  Await(idle);
  Check(!changed() && shown.state == State::STOPPED, "redraw cannot override cost stop");
  drawer.Stop();
  drawer.Start();
  Await(idle);
  Check(changed() && shown.generation == 0 && shown.state == State::WAITING, "restart clears state");
  Check(run(640) && shown.history.pixels == first, "restart clears history");
  drawer.Stop();
  std::printf("SCOPEDRAWER %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
