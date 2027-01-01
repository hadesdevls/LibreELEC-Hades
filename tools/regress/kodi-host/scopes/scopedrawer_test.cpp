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
#include <optional>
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

//! What a window of all the views asks for
Want Views(WaveMode mode = WaveMode::LUMA)
{
  Want want;
  want.mode = mode;
  want.Of(Graph::LIGHT) = {320, 64};
  want.Of(Graph::WAVE) = {320, 100};
  want.Of(Graph::COLOURS) = {200, 200};
  want.Of(Graph::FILM) = {200, 40};
  want.Of(Graph::MARKS) = {WAVE_COLUMNS, 144};
  return want;
}

auto Frame(const CDrawer& drawer, int level, double second = 1.0, unsigned int video = 1)
{
  auto job = std::make_unique<std::pair<Pass, Context>>();
  auto& frame = job->first;
  job->second.recovery = drawer.Recovery();
  job->second.seconds = second;
  job->second.video = video;
  frame.output = ParamsOf(job->second.output, 1, 1, 0.0);
  frame.outputCounts.resize(WORDS);
  AccumulateSample(frame.outputCounts.data(), frame.output, 0, 0, level, level, level);
  return job;
}

//! Hatched somewhere in a dozen columns from this one on, at the middle of the picture
bool Marked(const Mask& marks, int column)
{
  for (int x = column; x < std::min(column + 12, marks.width); ++x)
    if (marks.At(x, marks.height / 2))
      return true;
  return false;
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
  std::vector<uint8_t> reference;
  drawer.Show(Views());
  Await(idle);
  drawer.Take(shown, 0);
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
    c.recovery = drawer.Recovery();
    c.seconds = 100.0 + sample;
    c.video = 7;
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
              shown.samples == 256 * (sample < 4 ? 144 : 108) && !shown.drawn->display.Empty(),
          "the light and the figures on every read");
    if (sample < 0)
      reference = shown.drawn->display.cover;
    Check((shown.drawn->display.cover == reference) == (sample < 4), "the light loses the bars once they are sure");
    Check(drawer.FilmSeen(0).size() == (sample < 4 ? 0u : 1u), "no average with the bars in it in the light of the film");
    if (sample < 4)
    {
      Check(shown.clippingPending && !shown.anyMarks && shown.drawn->marks.Empty() &&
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
                shown.outStats.highPercent == 6.25 && !Marked(shown.drawn->marks, 6) && !Marked(shown.drawn->marks, 128) && Marked(shown.drawn->marks, 252),
            "the highlights of the confirmed picture marked, and not its shadows");
  }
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
template<class Told> void expectWants(CDrawer& drawer, const Told& told)
{
  drawer.Post(Frame(drawer, 690));
  Await(idle);
  told();
  int started = 0;
  for (; drawer.AfarWants() && started < 10; ++started)
    drawer.AfarStarted();
  drawer.Post(Frame(drawer, 691));
  Await(idle);
  const bool before = drawer.AfarWants();
  Check(started == 3 && !before && told() && drawer.AfarWants(), "three on their way at most, until one is taken");
}

void CheckAfar(Service& service, Shown& shown)
{
  CDrawer& drawer = service.drawer;
  Afar afar;
  AfarPicture picture;
  const auto told = [&] { return drawer.TakeAfar(afar, afar.generation); };
  const auto changed = [&] { return drawer.Take(shown, shown.generation); };
  const auto run = [&](int code, bool small)
  {
    auto job = Frame(drawer, code);
    if (small)
      job->first.small[0] = {2, 1, {0xFF000000, 0xFFFFFFFF}};
    job->second.y1 = 138.0f;
    job->second.x2 = 1920.0f;
    job->second.y2 = 942.0f;
    job->second.place = {0.0, 0.125, 1.0, 0.875};
    drawer.Post(std::move(job));
    Await(idle);
  };
  Check(!told(), "nothing made for somebody afar while only the dialog looks");
  drawer.m_for = AFAR;
  changed();
  run(700, false);
  Check(told() && afar.shown.state == State::MEASURED && afar.shown.outStats.maxCode == 700 &&
            !afar.numbers.wave.empty() && !afar.numbers.histogram.empty() && !afar.numbers.chart.empty() &&
            service.drawer.FilmSeen(0).size() == 1 && !afar.shown.drawn,
        "somebody afar gets the numbers of the pass");
  Check(afar.shown.place == std::array<double, 4>{0.0, 0.125, 1.0, 0.875} && afar.shown.videoX1 == 0.0f &&
            afar.shown.videoY1 == 138.0f && afar.shown.videoX2 == 1920.0f && afar.shown.videoY2 == 942.0f,
        "and where the picture is, with its black bars and without them");
  Check(!changed(),
        "nothing drawn for a dialog that is not there");
  Check(!drawer.TakePicture(picture, 0), "no picture where the pass brought none");
  run(700, true);
  Check(told() && drawer.TakePicture(picture, picture.generation) && picture.now.width == 2 &&
            !drawer.TakePicture(picture, picture.generation),
        "the small picture, once");
  const auto limits = [&](bool pending, bool mapped, bool lowLatency)
  {
    auto job = Frame(drawer, CODES - 1);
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
  auto delayed = Frame(drawer, 700);
  drawer.Late(true);
  Check(told() && afar.shown.late && afar.shown.state == State::MEASURED, "late frames are said afar too");
  drawer.Late(false);
  Check(!told() && afar.shown.late, "the browser still has the earlier measurement");
  drawer.Post(std::move(delayed));
  Await(idle);
  Check(told() && afar.shown.late && afar.shown.outStats.maxCode == 700,
        "late readback stays marked in the browser");
  drawer.Post(Frame(drawer, 701));
  Await(idle);
  Check(told() && !afar.shown.late && afar.shown.outStats.maxCode == 701,
        "the first current browser reading clears the warning");
  holdDrawing = true;
  drawer.Post(Frame(drawer, 720));
  Await(drawn);
  service.Unavailable(State::OWN_PLANE, "");
  Check(told() && afar.shown.state == State::OWN_PLANE && afar.numbers.wave.empty() &&
            !drawer.TakePicture(picture, 0),
        "what cannot be measured any more is not shown afar either");
  resumeDrawing.release();
  Await(idle);
  Check(!told() && afar.shown.state == State::OWN_PLANE, "a drawing in progress does not bring it back afar");
  // (3.0.1) as many as whoever looks takes: three on their way at most
  expectWants(drawer, told);
  // ... and the light of each picture, where it is asked for and the curve does not say it
  const auto light = [&](bool asked, bool pending, double seconds)
  {
    auto job = Frame(drawer, 700, seconds);
    job->second.lightAsked = asked;
    job->second.clippingPending = pending;
    drawer.Post(std::move(job));
    Await(idle);
    return service.last.Coded();
  };
  service.last.Clear();
  Check(light(false, false, 10.0).empty(), "the light of a picture: not where nobody asked");
  const auto one = light(true, false, 10.04);
  Check(one.size() == CLastPictures::BYTES && light(true, true, 10.08).size() == 2 * CLastPictures::BYTES &&
            service.last.From() == 10.04,
        "... and one by one where it was, also while the black bars are looked for: they are not the brightest");
  drawer.m_for = DIALOG | AFAR;
  run(740, false);
  Check(told() && changed() && afar.shown.outStats.maxCode == 740 && shown.outStats.maxCode == 740 &&
            !shown.drawn->wave.pixels.empty(),
        "both at once: the numbers and the drawings");
}

struct History
{
  Service service;
  unsigned int video{31};
  Service& Get() { return service; }
  unsigned int VideoNow() const { return video; }
#include <scopehistory.inc>
};

void CheckHistory()
{
  History history;
  Service& service = history.service;
  CDrawer& drawer = service.drawer;
  // Stop one result just before it would take the lock that protects the last pictures.
  std::binary_semaphore counted{0}, resume{0};
  const auto record = drawer.m_light;
  drawer.m_light = [&](double seconds, const CurveLight& light, uint64_t epoch)
  {
    if (seconds == 2.0)
    {
      counted.release();
      Await(resume);
    }
    record(seconds, light, epoch);
  };
  const auto post = [&](double seconds, uint64_t serial)
  {
    auto job = Frame(drawer, 700, seconds, history.video);
    job->second.serial = serial;
    job->second.lightAsked = true;
    job->first.small[0] = {2, 1, {0xFF000000, 0xFFFFFFFF}};
    drawer.Post(std::move(job));
  };
  const auto recent = [&]()
  {
    double from = 0.0;
    std::vector<uint8_t> bytes;
    return history.TakeLastPictures(CLastPictures::SECONDS, from, bytes) ? from : -1.0;
  };
  const auto at = [&](int second)
  {
    const auto film = history.FilmSeen(0);
    return !film.empty() && film.back().at == second && recent() == second;
  };

  Afar figures;
  AfarPicture photo;
  const auto waiting = [&](uint64_t number)
  {
    return drawer.TakeAfar(figures, number, history.video) && !figures.generation &&
           figures.shown.state == State::WAITING && figures.numbers.histogram.empty();
  };
  const auto fresh = [&]()
  {
    return drawer.TakePicture(photo, 0) && history.IsCurrentPicture(photo.origin);
  };
  drawer.m_for = DIALOG | AFAR;
  drawer.Start();
  Await(idle);
  service.Current(history.video, 1, 0);
  Check(waiting(0), "a polling page starts with an explicit wait");
  post(1.0, 1);
  Await(idle);
  Check(at(1), "the first measured picture reaches both histories");
  Check(drawer.TakeAfar(figures, 0, history.video) && figures.shown.state == State::MEASURED &&
            fresh() && photo.generation == figures.generation,
        "the first photo belongs to the current measurement");
  const uint64_t number = figures.generation;
  Check(!drawer.TakeAfar(figures, number, history.video), "no duplicate figures within one playback");
  // Playback can restart before the render thread measures another picture.
  ++history.video;
  Check(waiting(number), "a restart retires the previous graph even if its number was repeated");
  Check(waiting(0), "a new viewer cannot receive figures from the previous playback");
  Check(!history.IsCurrentPicture(photo.origin), "a restart retires the previous photo before the next pass");
  Check(history.FilmSeen(0).empty(), "a restart cannot read the previous film graph");
  Check(recent() < 0.0, "a restart cannot read the previous recent pictures");
  service.Current(history.video, 2, 0);
  post(1.0, 2);
  Await(idle);
  Check(at(1), "the same time in a new playback has its own readings");

  Check(fresh(), "new playback accepts its first photo at the same position");
  post(2.0, 3);
  Await(counted);
  service.Current(history.video, 3, 3);
  resume.release();
  Await(idle);
  Check(recent() < 0.0, "a result counted before a seek cannot refill the cleared list");
  Check(!history.IsCurrentPicture(photo.origin), "a seek retires the previous photo within the same playback");
  service.Current(history.video, 4, 3);
  post(9.0, 4);
  Await(idle);
  Check(at(9), "both histories accept the first picture after the seek");
  Check(fresh(), "the first photo after the seek has the current origin");
  drawer.Stop();
}

//! A film in HDR that goes out as it comes, with and without an advertised peak.
void CheckReach(CDrawer& drawer, Shown& shown)
{
  const auto told = [&](double limit, bool measured, bool restart = true)
  {
    if (restart)
    {
      drawer.Stop();
      drawer.Start();
      Await(idle);
    }
    shown = {};
    auto job = std::make_unique<std::pair<Pass, Context>>();
    auto& [frame, c] = *job;
    c.output.transfer = c.input.transfer = Transfer::PQ;
    c.limitNits = limit;
    c.video = 9;
    c.recovery = drawer.Recovery();
    c.serial = 42;
    frame.output = ParamsOf(c.output, 1, 4, limit);
    frame.outputCounts.resize(WORDS);
    for (int x = 0; x < frame.output.width; ++x)
      for (int y = 0; y < frame.output.height; ++y)
        AccumulateSample(frame.outputCounts.data(), frame.output, x, y, 200 + x * 2, 200 + x * 2, 200 + x * 2);
    frame.hasInput = measured;
    frame.input = frame.output;
    if (measured)
      frame.inputCounts = frame.outputCounts;
    drawer.Post(std::move(job));
    Await(idle);
    Check(drawer.Take(shown, 0) && shown.outStats.peakNits > 500.0 && shown.outStats.peakNits < 700.0, "a scene of 600 cd/m2");
    return shown.verdict;
  };
  Check(told(1000.0, true).told == Told::SAME, "the scene fits below the advertised peak");
  const Verdict beyond = told(250.0, true);
  Check(beyond.told == Told::BEYOND && beyond.from == 250.0,
        "the output has highlights above the advertised peak");
  const Mask& light = shown.drawn->display;
  const auto at = [&](double nits) { return light.At(static_cast<int>(shown.scale.Of(shown.output, nits) * light.width), 0); };
  Check(at(200.0) > 200 && at(450.0) > 0 && at(450.0) < 100, "and drawn faint, as it only goes to it");
  // Reuse the same frame. Time alone cannot retire an old warning while playback is paused.
  Check(told(0.0, true, false).told == Told::SAME, "no peak advertised, no warning about the previous one");
  const Verdict again = told(250.0, true, false);
  Check(again.told == beyond.told && again.from == beyond.from, "the reference returns on the same frame");
  Check(told(1000.0, true, false).told == Told::SAME, "a higher reference also retires the warning");
  Check(told(250.0, false).told == Told::NOTHING, "without the light of the film, nothing said of it");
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
    drawer.Post(Frame(drawer, code));
    Await(idle);
    return changed() && shown.state == State::MEASURED && shown.outStats.maxCode == code;
  };
  auto hold = [&](int code)
  {
    holdDrawing = true;
    drawer.Post(Frame(drawer, code));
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
  Check(run(640) && shown.drawn && shown.drawn->wave.pixels.empty() && shown.drawn->display.Empty() &&
            shown.drawn->marks.Empty(),
        "nothing drawn that no view shows");
  const auto show = [&](const Want& want)
  {
    drawer.Show(want);
    Await(idle);
    return changed();
  };
  const auto film = [&] { return shown.drawn->whole->displayPeak.cover; };
  Check(show(Views()) && shown.drawn->mode == WaveMode::LUMA && !shown.drawn->wave.pixels.empty() &&
            shown.drawn->display.width == 320 && shown.drawn->whole->displayPeak.width == 200,
        "draws a measured pass, at the size that each view has");
  const auto first = film();
  auto delayed = Frame(drawer, 639);
  drawer.Late(true);
  Check(changed() && shown.late && shown.state == State::MEASURED, "late keeps the current plot");
  Check(show(Views(WaveMode::RGB)) && shown.drawn->mode == WaveMode::RGB && shown.late && film() == first,
        "another view of a valid pass keeps the film and lateness");
  drawer.Show(Views(WaveMode::RGB));
  Check(!changed(), "the same view again is no work");
  drawer.Late(false);
  Check(!changed() && shown.late, "recovery alone is not a measurement");
  Want resized = Views();
  resized.Of(Graph::LIGHT) = {336, 64};
  Check(show(resized) && shown.late && shown.drawn->display.width == 336 && film() == first,
        "resizing cannot refresh old marks");
  drawer.Post(std::move(delayed));
  Await(idle);
  Check(changed() && shown.late && shown.outStats.maxCode == 639,
        "a GPU pass from before recovery is still late");
  Check(run(640) && !shown.late, "late indication clears");
  service.contexts[7] = Context{};
  service.taken = 1;
  service.Unavailable(State::OWN_PLANE, "");
  Check(service.contexts.empty(), "no context left for an older GPU result");
  Check(!service.taken, "no picture of before waits to be measured");
  Check(changed() && shown.state == State::OWN_PLANE, "separate plane replaces measured state");
  Check(!shown.drawn && !shown.outStats.valid, "unavailable drops old image and numbers");
  Check(!show(Views(WaveMode::PARADE)) && shown.state == State::OWN_PLANE, "redraw cannot revive a lost plane");
  Check(run(640) && shown.drawn->mode == WaveMode::PARADE && film() == first && drawer.FilmSeen(0).size() == 1,
        "fresh pass recovers in the selected view, and the film seen is kept");
  hold(768);
  service.Unavailable(State::NO_COMPUTE, "link");
  Check(changed() && shown.state == State::NO_COMPUTE && shown.why == "link", "failure during draw");
  release();
  Check(!changed() && shown.state == State::NO_COMPUTE, "in-flight image cannot replace a failure");
  service.Unavailable(State::NO_COMPUTE, "link");
  changed();
  hold(512);
  drawer.Post(Frame(drawer, 300));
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
  drawer.Post(Frame(drawer, 640));
  release();
  Check(changed() && shown.state == State::MEASURED && shown.outStats.maxCode == 640,
        "new pass after invalidation survives the previous draw");
  hold(128);
  Check(!drawer.Behind(), "one that is being drawn: another can be measured");
  drawer.Post(Frame(drawer, 256));
  Check(drawer.Behind(), "... but one that waits says that the drawing is behind");
  drawer.Post(Frame(drawer, 384, 2.0));
  release();
  Check(changed() && shown.outStats.maxCode == 384 && film() != first && drawer.FilmSeen(0).size() == 2 &&
            drawer.FilmSeen(2).size() == 1,
        "newest pass wins and the film grows by the second");
  service.Unavailable(State::STOPPED, "");
  Check(changed() && shown.state == State::STOPPED, "cost limit stops measurement");
  drawer.Redraw();
  Await(idle);
  Check(!changed() && shown.state == State::STOPPED, "redraw cannot override cost stop");
  drawer.Stop();
  drawer.Start();
  Await(idle);
  Check(changed() && shown.generation == 0 && shown.state == State::WAITING, "restart clears state");
  Check(run(640) && drawer.FilmSeen(0).size() == 2, "a window opened again finds what was seen of the film");
  drawer.Post(Frame(drawer, 640, 1.0, 2));
  Await(idle);
  Check(changed() && film() == first && drawer.FilmSeen(0).size() == 1 && shown.seenSeconds == 1,
        "another film starts with nothing seen");
  // (3.0.1) the graph of the whole film is as wide as the screen, and a picture more hardly changes it
  Check(run(512) && film() != first && drawer.FilmSeen(0).size() == 1,
        "as much seen of another film: its own graph, at once");
  const auto at = std::chrono::steady_clock::now();
  const auto serial = [&] { return shown.drawn->whole->serial; };
  const uint64_t before = serial();
  const auto drawnOnce = film();
  drawer.Post(Frame(drawer, 900));
  Await(idle);
  Check(changed() && (std::chrono::steady_clock::now() - at >= std::chrono::milliseconds(250) ||
                      (serial() == before && film() == drawnOnce)),
        "a picture more of the same second: it is not drawn with each");
  std::this_thread::sleep_for(std::chrono::milliseconds(260));
  drawer.Redraw();
  Await(idle);
  Check(changed() && serial() != before && film() != drawnOnce, "... but a few times a second");
  const uint64_t grown = serial();
  std::this_thread::sleep_for(std::chrono::milliseconds(260));
  drawer.Redraw();
  Await(idle);
  Check(changed() && serial() == grown, "... and only where the film has something new");
  Want none = Views();
  none.Of(Graph::FILM) = {};
  Check(show(none) && !shown.drawn->whole, "nothing of it where no view shows it");
  CheckEdges(drawer, shown);
  CheckAfar(service, shown);
  drawer.m_for = DIALOG;
  CheckReach(drawer, shown);
  drawer.Stop();
  CheckHistory();
  std::printf("SCOPEDRAWER %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
