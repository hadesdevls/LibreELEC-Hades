/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "HadesScopesFrames.h"
#include "HadesScopesGL.h"
#include "HadesScopesService.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <semaphore>
#include <thread>
#include <utility>

using namespace HADES_SCOPES;

class CBaseRenderer
{
public:
  int calls = 0;
  uint64_t number = 0, through = 0;
  double time = 0;
};

namespace HADES_SCOPES
{
std::atomic<bool> g_active{false};

void TapOutput(CBaseRenderer& mock, uint64_t serial, uint64_t boundary, double seconds)
{
  ++mock.calls;
  mock.number = serial;
  mock.through = boundary;
  mock.time = seconds;
}
} // namespace HADES_SCOPES

namespace
{
std::binary_semaphore idle{0}, drawn{0}, resumeDrawing{0};
std::atomic<bool> holdDrawing{false};
#include <scopedrawer.inc>

struct Manager
{
  static constexpr double DVD_NOPTS_VALUE = 0xFFF0000000000000;
  static constexpr int DVD_TIME_BASE = 1000000;
  struct SPresent
  {
    uint64_t serial;
    double pts;
  };
  SPresent m_Queue[2]{{11, 0.0}, {91, 1250000.0}};
  int m_presentsource = 1;
  struct
  {
    int reads = 0;
    uint64_t load(std::memory_order)
    {
      ++reads;
      return 89;
    }
  } m_discardedThrough;
  CBaseRenderer target;
  CBaseRenderer* m_pRenderer = &target;
  void Render(bool presented)
  {
#include <scopetap.inc>
  }
};

namespace StringUtils
{
template<class... Args>
std::string Format(const std::string& text, Args... args)
{
  return std::vformat(text, std::make_format_args(args...));
}
} // namespace StringUtils
std::string Text(int id)
{
  return std::to_string(id);
}
namespace CGUIUtils
{
std::string GetHadesString(int id, int skin)
{
  return Text(id) + "/" + Text(skin);
}
} // namespace CGUIUtils
#include <scopewords.inc>

int failures = 0;
void Check(bool ok, const char* name)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", name);
  if (!ok)
    ++failures;
}

bool Near(double x, double y)
{
  return std::isfinite(x) && std::abs(x - y) <= 0.0005;
}

void Counters()
{
  std::vector<uint32_t> acc(WORDS);
  Signal s;
  Check(!StatsOf(acc.data(), s).valid, "no samples have no percentiles");
  const Params p = ParamsOf(s, 1, 1, 0.0);
  for (int x = 0; x < 100; ++x)
    AccumulateSample(acc.data(), p, x, 0, 0, x < 95 ? 123 : x < 99 ? 824 : 1023, 42);
  Stats st = StatsOf(acc.data(), s);
  Check(st.valid && Near(st.p95, 12300.0 / 1023) && Near(st.p99, 82400.0 / 1023),
        "nearest ranks use the strongest channel, including exact ties");
  Check(st.maxCode == 1023 && Near(st.peak999Nits, 100) && Near(st.peakIre, 100) &&
            Near(st.averageIre, (95 * 123.0 + 4 * 824 + 1023) / 1023),
        "peak, P99.9 and mean keep their original units");
  AccumulateSample(acc.data(), p, 100, 0, 1023, 0, 0);
  st = StatsOf(acc.data(), s);
  Check(Near(st.p95, 82400.0 / 1023) && Near(st.p99, 100),
        "fractional ranks round up with 101 samples");
  ++acc[W_TOTAL];
  Check(!StatsOf(acc.data(), s).valid, "an incomplete histogram supplies no numbers");

  const uint32_t total = std::numeric_limits<uint32_t>::max();
  std::fill(acc.begin(), acc.end(), 0);
  acc[W_TOTAL] = total;
  acc[OFF_HIST_MAX + 64] = 4080218930u;
  acc[OFF_HIST_MAX + 940] = 4252017623u - 4080218930u;
  acc[OFF_HIST_MAX + 1023] = total - 4252017623u;
  s.limited = true;
  st = StatsOf(acc.data(), s);
  Check(st.valid && Near(st.p95, 100) && Near(st.p99, 100),
        "rank arithmetic spans the full counter without wrapping");
  std::fill(acc.begin(), acc.end(), 0);
  acc[W_TOTAL] = acc[OFF_HIST_MAX] = 1;
  st = StatsOf(acc.data(), s);
  Check(st.valid && Near(st.p95, -6400.0 / 876) && Near(st.p99, -6400.0 / 876),
        "one sample can preserve SDR footroom");
  acc[OFF_HIST_MAX] = 0;
  acc[OFF_HIST_MAX + 940] = 1;
  s.transfer = Transfer::PQ;
  st = StatsOf(acc.data(), s);
  Check(st.valid && Near(st.p95, 10000) && Near(st.p99, 10000),
        "PQ limited white has absolute units");
  s.transfer = Transfer::HLG;
  st = StatsOf(acc.data(), s);
  Check(st.valid && Near(st.p95, 1000) && Near(st.p99, 1000),
        "HLG uses the reference display of the existing histogram");

  std::vector<int> values;
  bool ranks = true;
  for (Transfer transfer : {Transfer::SDR, Transfer::PQ, Transfer::HLG})
    for (bool limited : {false, true})
      for (int size : {1, 2, 19, 20, 21, 99, 100, 101, 999, 1000, 1001, 4093})
      {
        s.transfer = transfer;
        s.limited = limited;
        std::fill(acc.begin(), acc.end(), 0);
        values.clear();
        for (int i = 0; i < size; ++i)
        {
          const int code = (i * 739 + size * 23 + 37) % CODES;
          ++acc[OFF_HIST_MAX + code];
          ++acc[W_TOTAL];
          values.push_back(code);
        }
        std::sort(values.begin(), values.end());
        const int c95 = values[size - 1 - size / 20];
        const int c99 = values[size - 1 - size / 100];
        const int c999 = values[size - 1 - size / 1000];
        st = StatsOf(acc.data(), s);
        ranks &= st.valid && Near(st.p95, s.Hdr() ? NitsOfCode(s, c95) : IreOfCode(s, c95)) &&
                 Near(st.p99, s.Hdr() ? NitsOfCode(s, c99) : IreOfCode(s, c99)) &&
                 Near(st.peak999Nits, NitsOfCode(s, c999));
      }
  Check(ranks, "sorted reference agrees for 72 range, transfer and size combinations");

  s = Signal{};
  Params bars = ParamsOf(s, 1, 4, 0.0);
  bars.clipFirst = 1;
  bars.clipEnd = 3;
  std::fill(acc.begin(), acc.end(), 0);
  for (int y = 0; y < 4; ++y)
    for (int x = 0; x < 100; ++x)
    {
      const int level = y == 0 || y == 3 ? 0 : x < 5 ? 0 : x < 92 ? 511 : 1023;
      AccumulateSample(acc.data(), bars, x, y, level, level, level);
    }
  st = StatsOf(acc.data(), s);
  Check(st.valid && st.samples == 200 && Near(st.p95, 100) && Near(st.p99, 100) &&
            Near(st.averageIre, 87 * 51100.0 / 1023 / 100 + 8) && Near(st.highPercent, 8) && Near(st.lowPercent, 5),
        "percentiles, average and clipping count only the active picture");
}

void Labels()
{
  Shown s;
  s.state = State::MEASURED;
  Check(Percentiles(s).empty(), "an unavailable result leaves no stale row");
  s.outStats.valid = true;
  s.outStats.p95 = 57.34;
  s.outStats.p99 = 99.93;
  const std::string out = "MaxRGB  P95 / P99  ·  [B]60761[/B]  57.3 / 99.9 IRE";
  Check(Percentiles(s) == out, "the output names MaxRGB, ranks and SDR units");
  s.hasInput = s.inputComposed = true;
  s.input.transfer = Transfer::PQ;
  s.inStats.valid = true;
  s.inStats.p95 = 5.18;
  s.inStats.p99 = 991.2;
  s.compare = Compare::MEASURED;
  s.compareStats.valid = true;
  s.compareSignal.transfer = Transfer::HLG;
  s.compareStats.p95 = 405.0;
  s.compareStats.p99 = 701.0;
  Check(Percentiles(s) == out + "  ·  [B]63250/57840[/B]  5.2 / 991 cd/m²"
                                "  ·  [B]63251/57841[/B]  405 / 701 cd/m²",
        "composed input and comparison have their own labels, values and units");
  s.inputComposed = false;
  s.compare = Compare::SCENE;
  Check(Percentiles(s) == out + "  ·  [B]60762[/B]  5.2 / 991 cd/m²",
        "plain input and no unmeasured comparison");
  s.inStats.valid = false;
  s.compare = Compare::MEASURED;
  s.compareStats.valid = false;
  Check(Percentiles(s) == out, "missing measurements are never shown as zero");
  s.state = State::OWN_PLANE;
  Check(Percentiles(s).empty(), "a separate plane hides numbers from the last pass");
}

void Await(std::binary_semaphore& step)
{
  if (!step.try_acquire_for(std::chrono::seconds(10)))
  {
    std::fprintf(stderr, "Analyzer worker did not reach the next step\n");
    std::abort();
  }
}

auto Frame(uint64_t serial, double seconds, int level, bool hdr = false)
{
  auto job = std::make_unique<std::pair<Pass, Context>>();
  auto& [pass, c] = *job;
  c.serial = serial;
  c.seconds = seconds;
  if (hdr)
    c.output.transfer = Transfer::PQ;
  pass.output = ParamsOf(c.output, 1, 1, 0.0);
  pass.outputCounts.resize(WORDS);
  AccumulateSample(pass.outputCounts.data(), pass.output, 0, 0, level, level, level);
  return job;
}

void Timeline()
{
  Manager manager;
  manager.Render(true);
  Check(manager.m_discardedThrough.reads == 0 && manager.target.calls == 0,
        "closed analyzer never reads the boundary or calls the tap");
  g_active = true;
  manager.Render(false);
  Check(manager.m_discardedThrough.reads == 0 && manager.target.calls == 0,
        "a missing presentation does no work");
  manager.Render(true);
  Check(manager.m_discardedThrough.reads == 1 && manager.target.calls == 1 &&
            manager.target.number == 91 && manager.target.through == 89 && manager.target.time == 1.25,
        "tap takes serial and playback time of the selected slot");
  manager.m_Queue[1].pts = Manager::DVD_NOPTS_VALUE;
  manager.Render(true);
  Check(manager.target.time < 0, "an unknown timestamp has no second tick");
  g_active = false;

  Service service;
  auto& drawer = service.drawer;
  drawer.m_for = DIALOG;
  drawer.Start();
  Await(idle);
  Shown shown;
  auto changed = [&] { return drawer.Take(shown, shown.generation); };
  auto run = [&](auto frame)
  {
    drawer.Post(std::move(frame));
    Await(idle);
    return changed() && shown.state == State::MEASURED;
  };
  Check(service.Current(1, 1, 0) && run(Frame(1, 0.1, 600)), "first selected picture is accepted");
  const auto single = shown.history.pixels;
  Check(run(Frame(1, 0.1, 600)) && shown.history.pixels == single,
        "repeated sampling of a paused picture leaves one point");
  Check(run(Frame(2, 0.5, 620)) && shown.history.pixels != single &&
            shown.history.Get(HISTORY_WIDTH - 1, 1) != DRAW::LABEL,
        "new pictures in one video second retain their points");
  Check(run(Frame(3, 1.0, 620)) && shown.history.Get(HISTORY_WIDTH - 1, 1) == DRAW::LABEL,
        "a tick marks a new second of video");
  const auto timed = shown.history.pixels;
  drawer.m_mode = WaveMode::RGB;
  drawer.Redraw();
  Await(idle);
  Check(changed() && shown.history.pixels == timed && shown.mode == WaveMode::RGB,
        "waveform changes leave time and history intact");
  Check(run(Frame(4, -1.0, 630)) && shown.history.Get(HISTORY_WIDTH - 1, 1) != DRAW::LABEL,
        "an untimed pass has no fabricated interval");
  service.contexts[31] = Context{};
  holdDrawing = true;
  drawer.Post(Frame(5, 1.125, 700));
  Await(drawn);
  Check(!service.Current(1, 5, 5) && service.contexts.empty() && changed() &&
            shown.state == State::WAITING && shown.history.pixels.empty(),
        "the held picture on the seek boundary and queued counters are discarded");
  resumeDrawing.release();
  Await(idle);
  Check(!changed() && !service.Current(1, 4, 5),
        "a late drawing and older frame cannot reappear while seeking");
  Check(service.Current(1, 6, 5) && run(Frame(6, 45.0, 600)) && shown.history.pixels == single,
        "first picture beyond the boundary starts fresh");
  Check(service.Current(1, 7, 5) && run(Frame(7, 45.5, 600)) && shown.history.pixels != single,
        "an unchanged queue keeps history");
  Check(service.Current(1, 13, 12) && run(Frame(13, 50.0, 600)) && shown.history.pixels == single,
        "stream reset without a held picture still starts fresh");
  Check(run(Frame(14, 50.5, 380)) && !service.Current(2, 1, 12),
        "a different video cannot revive an obsolete slot");
  Check(service.Current(2, 13, 12) && run(Frame(13, 0.0, 600)) && shown.history.pixels == single,
        "a new movie with the same boundary starts fresh");
  Check(run(Frame(14, 0.25, 512, true)) && run(Frame(15, 0.5, 600)) && shown.history.pixels == single,
        "switching SDR and PQ resets the scale in either direction");
  auto mapped = Frame(16, 0.75, 580);
  mapped->first.hasInput = mapped->first.hasCompare = true;
  mapped->second.inputComposed = true;
  mapped->second.input.transfer = Transfer::PQ;
  mapped->second.compare = Compare::MEASURED;
  mapped->first.inputCounts = Frame(16, 0.75, 740, true)->first.outputCounts;
  mapped->first.compareCounts = Frame(16, 0.75, 465)->first.outputCounts;
  Check(run(std::move(mapped)) && shown.hasInput && shown.inputComposed &&
            shown.compare == Compare::MEASURED && Near(shown.outStats.p95, 58000.0 / 1023) &&
            Near(shown.inStats.p99, NitsOfCode(shown.input, 740)) &&
            Near(shown.compareStats.p95, 46500.0 / 1023),
        "one pass keeps all three histograms distinct");
  const std::string before = Percentiles(shown);
  drawer.m_mode = WaveMode::PARADE;
  drawer.Redraw();
  Await(idle);
  Check(changed() && shown.mode == WaveMode::PARADE && Percentiles(shown) == before,
        "a redraw keeps the last measured percentiles");
  Check(run(Frame(17, 1.0, 582)) && !shown.hasInput && !shown.inStats.valid &&
            shown.compare == Compare::NONE && !shown.compareStats.valid && shown.outStats.valid,
        "an output-only pass clears previous input and comparison readings");
  drawer.Stop();

  History h;
  HistoryPoint p;
  for (int i = 0; i < HISTORY + 9; ++i)
  {
    p.outPeak = static_cast<float>(i);
    h.Add(p);
  }
  p.outPeak = 800;
  h.Add(p, true);
  Check(h.Count() == HISTORY && h.At(0).outPeak == 9 && h.At(HISTORY - 1).outPeak == 800,
        "replacing a held picture at wrap preserves the 240-point limit");
}
} // namespace

int main()
{
  Counters();
  Labels();
  Timeline();
  std::printf("SCOPEPERCENTILES %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
