/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "HadesScopesBars.h"
#include "HadesScopesFrames.h"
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

// Feed the real worker the same scene before, during and after the edge checks.
// A late result and every redraw use the decision for the measured pass.
void CheckEdges(CDrawer& drawer, Shown& shown)
{
  namespace BARS = KODI::SUBTITLES::BARS;
  constexpr int height = 2160;
  constexpr int bars = 276;
  const BARS::Rect full{0, 0, 3840, height};
  std::vector<uint8_t> rows(height / 2 * BARS::BANDS * 4);
  for (int y = bars / 2; y < (height - bars) / 2; ++y)
    for (int i = 2; i < BARS::BANDS; ++i)
      rows[(y * BARS::BANDS + i) * 4] = 128;
  const auto top = BARS::Analyse(rows.data(), height / 2, 2, height, 0, true);
  const auto bottom = BARS::Analyse(rows.data(), height / 2, 2, height, 0);
  BARS::CBarsHysteresis upper, lower;
  BARS::EdgeCheck edges;
  std::vector<uint32_t> reference;
  Afar afar; // (the history as somebody afar has it: a point of before)
  drawer.m_for = DIALOG | AFAR;
  for (int sample = -1; sample <= 4; ++sample)
  {
    if (sample >= 0)
    {
      edges.Read(&top, bottom);
      upper.Measured(top, sample * 0.5);
      lower.Measured(bottom, sample * 0.5);
    }
    auto job = std::make_unique<std::pair<Pass, Context>>();
    auto& c = job->second;
    c.clippingPending = edges.Pending(upper.Now(), lower.Now(), full, full, full);
    c.y2 = height;
    auto& p = job->first.output;
    p = ParamsOf(c.output, 1, 144, 0.0);
    ClipPicture(p, c.y1, c.y2, full, full, upper.Now(), lower.Now());
    auto& counts = job->first.outputCounts;
    counts.resize(WORDS);
    for (int y = 0; y < p.height; ++y)
      for (int x = 0; x < p.width; ++x)
      {
        const int code = y < 18 || y >= 126 || x < p.width / 8 ? p.lowCode
                         : x >= p.width * 15 / 16              ? p.highCode
                                                               : 512;
        AccumulateSample(counts.data(), p, x, y, code, code, code);
      }
    drawer.Post(std::move(job));
    Await(idle);
    Check(drawer.Take(shown, shown.generation) && shown.outStats.valid &&
              shown.samples == 256 * (sample < 4 ? 144 : 108) && !shown.histogram.pixels.empty(),
          "histogram and statistics on every read");
    if (sample < 0)
      reference = shown.histogram.pixels;
    Check((shown.histogram.pixels == reference) == (sample < 4), "the histogram loses the bars once they are sure");
    Check(drawer.TakeAfar(afar, afar.generation) && afar.history.size() == (sample < 4 ? 1u : 2u),
          "no average with the bars in it in the history");
    if (sample < 4)
    {
      Check(shown.clippingPending && !shown.anyMarks && shown.marks.pixels.empty() &&
                shown.outStats.lowPercent == 34.375,
            "withhold the provisional percentages and stripes");
      drawer.Redraw();
      Await(idle);
      Check(drawer.Take(shown, shown.generation) && shown.clippingPending && !shown.anyMarks,
            "redraw keeps the original edge decision");
    }
    else
      Check(!shown.clippingPending && shown.anyMarks && shown.videoY1 == bars &&
                shown.videoY2 == height - bars && shown.outStats.lowPercent == 12.5 &&
                shown.outStats.highPercent == 6.25 && shown.marks.Get(3, 36) == 0x902060FF &&
                shown.marks.Get(64, 0) == 0 && shown.marks.Get(127, 36) == 0x90FF2020,
            "real shadows and highlights in the confirmed picture");
  }
  drawer.m_for = DIALOG;
  const BARS::Rect zoomed{0, bars, 3840, height - bars};
  const BARS::Rect enlarged{0, -500, 3840, 2660};
  Check(!edges.Pending({}, {}, zoomed, full, full) &&
            !edges.Pending({}, {}, full, enlarged, full),
        "crop and display zoom both exclude the candidate edges");
  Check(edges.Pending({}, {}, {0, bars - 1, 3840, height - bars}, full, full),
        "one visible source row still matters");
  BARS::Measure dark{height, height, height, false, false};
  edges.Read(&dark, dark);
  Check(!edges.Pending({}, {}, full, full, full), "a fade alone is not a reason to withhold clipping");
  edges.Read(&top, dark);
  Check(edges.Pending({}, {}, full, full, full) &&
            !edges.Pending(upper.Now(), {}, full, full, full), "only a top edge");
  edges.Read(nullptr, bottom);
  Check(edges.Pending({}, {}, full, full, full) &&
            !edges.Pending({}, lower.Now(), full, full, full), "only a bottom edge");
  const BARS::Measure small{height, 20, 20, true, false};
  edges.Read(&small, small);
  Check(!edges.Pending({}, {}, full, full, full), "ignore borders below the detector threshold");
  edges = {};
  Check(!edges.Pending(upper.Now(), lower.Now(), full, full, full), "known active area on the first pass");
  float a = 0.0f, b = height;
  Params zoom = ParamsOf({}, 1, 144, 0.0);
  ClipPicture(zoom, a, b, {0, bars, 3840, height - bars}, full, upper.Now(), lower.Now());
  Check(zoom.clipFirst == 0 && zoom.clipEnd == zoom.height && a == 0 && b == height,
        "zoom has already taken both bars out");
}

// (3.0) Somebody afar looks: numbers for them, and nothing drawn for a dialog that is not there
void CheckAfar(Service& service, Shown& shown)
{
  CDrawer& drawer = service.drawer;
  Afar afar;
  AfarPicture picture;
  const auto told = [&] { return drawer.TakeAfar(afar, afar.generation); };
  const auto changed = [&] { return drawer.Take(shown, shown.generation); };
  const auto run = [&](int code, bool small)
  {
    auto job = Frame(code);
    if (small)
      job->first.small[0] = {2, 1, {0xFF000000, 0xFFFFFFFF}};
    job->second.y1 = 138.0f;
    job->second.x2 = 1920.0f;
    job->second.y2 = 942.0f;
    job->second.place = {0.0, 0.125, 1.0, 0.875};
    drawer.Post(std::move(job));
    Await(idle);
  };
  told(); // (what the pictures of before made)
  run(500, false);
  Check(!told(), "nothing made for somebody afar while only the dialog looks");
  drawer.m_for = AFAR;
  changed();
  run(700, false);
  Check(told() && afar.shown.state == State::MEASURED && afar.shown.outStats.maxCode == 700 &&
            !afar.numbers.wave.empty() && !afar.numbers.histogram.empty() && !afar.numbers.chart.empty() &&
            !afar.history.empty(),
        "somebody afar gets the numbers of the pass");
  Check(afar.shown.place == std::array<double, 4>{0.0, 0.125, 1.0, 0.875} && afar.shown.videoX1 == 0.0f &&
            afar.shown.videoY1 == 138.0f && afar.shown.videoX2 == 1920.0f && afar.shown.videoY2 == 942.0f,
        "and where the picture is, with its black bars and without them");
  Check(!changed() && afar.shown.histogram.pixels.empty() && afar.shown.waveform.pixels.empty(),
        "nothing drawn for a dialog that is not there");
  Check(!drawer.TakePicture(picture, 0), "no picture where the pass brought none");
  run(700, true);
  Check(told() && drawer.TakePicture(picture, picture.generation) && picture.now.width == 2 &&
            !drawer.TakePicture(picture, picture.generation),
        "the small picture, once");
  const auto limits = [&](bool pending, bool mapped, bool lowLatency)
  {
    auto job = Frame(CODES - 1);
    job->first.small[0] = {2, 1, {0xFF000000, 0xFFFFFFFF}};
    job->second.clippingPending = pending;
    job->second.displayMaps = mapped;
    job->second.lowLatency = lowLatency;
    drawer.Post(std::move(job));
    Await(idle);
    told();
    drawer.TakePicture(picture, picture.generation);
    return picture.clipped;
  };
  Check(limits(false, false, false).size() == CLIP_COLUMNS * CLIP_ROWS / 4 && picture.clipped.front() >> 6 == static_cast<int>(Clipped::HIGH) &&
            picture.generation == afar.generation && picture.rows == std::array{0.0f, 1.0f},
        "where the small picture is at its limit, under the number of what was measured in it");
  Check(limits(true, false, false).empty(), "and nothing of it while the black bars are looked for");
  Check(limits(false, true, false).empty() && !limits(false, true, true).empty(),
        "nor where the display maps the picture; but in Low-Latency, that Hades maps");
  drawer.Late(true);
  Check(told() && afar.shown.late && afar.shown.state == State::MEASURED, "late frames are said afar too");
  drawer.Late(false);
  told();
  holdDrawing = true;
  drawer.Post(Frame(720));
  Await(drawn);
  service.Unavailable(State::OWN_PLANE, "");
  Check(told() && afar.shown.state == State::OWN_PLANE && afar.numbers.wave.empty() &&
            !drawer.TakePicture(picture, 0),
        "what cannot be measured any more is not shown afar either");
  resumeDrawing.release();
  Await(idle);
  Check(!told() && afar.shown.state == State::OWN_PLANE, "a drawing in progress does not bring it back afar");
  drawer.m_for = DIALOG | AFAR;
  run(740, false);
  Check(told() && changed() && afar.shown.outStats.maxCode == 740 && shown.outStats.maxCode == 740 &&
            !shown.waveform.pixels.empty(),
        "both at once: the numbers and the drawings");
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
  drawer.m_for = DIALOG;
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
  CheckEdges(drawer, shown);
  CheckAfar(service, shown);
  drawer.Stop();
  std::printf("SCOPEDRAWER %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
