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
#include <functional>
#include <limits>
#include <locale>
#include <map>
#include <memory>
#include <mutex>
#include <semaphore>
#include <thread>
#include <utility>

using namespace HADES_SCOPES;

// The window: with an SDR video under the menus in Dolby Vision, it measures in its own pass
struct CWinSystemBase
{
  virtual ~CWinSystemBase() = default;
};
namespace KODI::WINDOWING::GBM
{
struct CWinSystemGbmGLESContext : CWinSystemBase
{
  bool menus = false;
  std::function<void()> later;
  bool MeasureWithMenus(std::function<void()> measure)
  {
    if (menus)
      later = std::move(measure);
    return menus;
  }
};
} // namespace KODI::WINDOWING::GBM
struct CServiceBroker
{
  static inline CWinSystemBase* window = nullptr;
  static CWinSystemBase* GetWinSystem() { return window; }
};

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
namespace fmt
{
template<class... Args>
std::string format(const std::locale& locale, std::string_view text, Args... args)
{
  return std::vformat(locale, text, std::make_format_args(args...));
}
} // namespace fmt
struct
{
  std::locale GetOriginalLocale() const { return std::locale::classic(); }
} g_langInfo;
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
  Check(Below(s).empty() && Compared(s).empty(), "an unavailable result leaves no stale row");
  s.outStats.valid = true;
  s.outStats.p95 = 57.34;
  s.outStats.p99 = 99.93;
  s.outStats.peak999Nits = 100.0;
  const std::string head = "67236  ", out = "67211 57 / 100 / 100 %";
  Check(Below(s) == head + out && Compared(s).empty(), "what goes out: the ranks, in percent for SDR");
  s.verdict.told = Told::BEYOND;
  Check(Below(s) == head + "67248 57 / 100 / 100 %", "what the display cannot show is said to be sent to it");
  s.verdict = {};
  s.displayMaps = true;
  s.limitNits = 800.0;
  s.output.transfer = Transfer::PQ;
  Check(Below(s) == head + "67210 57 / 100 / 100 nits" && ReachOf(s) == 0.0,
        "Dolby Vision that the display maps: the film, and nobody knows how far the display reaches");
  s.lowLatency = true;
  Check(Below(s) == head + "67211 57 / 100 / 100 nits" && ReachOf(s) == 800.0, "... and in Low-Latency Hades knows it");
  s.displayMaps = s.lowLatency = false;
  s.output = Signal{};
  Check(ReachOf(s) == 100.0, "SDR beside HDR: its white, on the scale of the film");
  s.hasInput = s.inputComposed = true;
  s.input.transfer = Transfer::PQ;
  s.inStats.valid = true;
  s.inStats.p95 = 5.18;
  s.inStats.p99 = 991.2;
  s.inStats.peak999Nits = 1210.0;
  s.compare = Compare::MEASURED;
  s.compareStats.valid = true;
  s.compareSignal.transfer = Transfer::HLG;
  s.compareStats.p95 = 405.0;
  s.compareStats.p99 = 701.0;
  s.compareStats.peak999Nits = 822.0;
  Check(Below(s) == head + "67210 5.2 / 991 / 1210 nits    " + out && Compared(s) == "63251/57841 405 / 701 / 822 nits",
        "the film and the comparison have their own labels, values and units");
  s.outStats.peakNits = 90.0;
  s.compareStats.peakNits = 100.0;
  s.outStats.averageNits = 12.0;
  s.compareStats.averageNits = 10.0;
  s.compareSceneKept = true;
  Check(Compared(s) == "63251/57841 405 / 701 / 822 nits    63252/57842    63255/57845",
        "how much the profile changes, and with whose measure of the scenes");
  s.inputComposed = false;
  s.compare = Compare::SCENE;
  Check(Compared(s) == "63254/57844", "no unmeasured comparison");
  s.compare = Compare::SAME;
  Check(Compared(s) == "63253/57843", "a profile that gives the same picture is said to");
  s.inStats.valid = false;
  s.compare = Compare::MEASURED;
  s.compareStats.valid = false;
  Check(Below(s) == head + out && Compared(s).empty(), "missing measurements are never shown as zero");
  s.state = State::OWN_PLANE;
  s.compare = Compare::SAME;
  Check(Below(s).empty() && Compared(s).empty(), "a separate plane hides numbers from the last pass");
}

void Await(std::binary_semaphore& step)
{
  if (!step.try_acquire_for(std::chrono::seconds(10)))
  {
    std::fprintf(stderr, "Analyzer worker did not reach the next step\n");
    std::abort();
  }
}

auto Frame(uint64_t serial, double seconds, int level, bool hdr = false, unsigned int video = 1)
{
  auto job = std::make_unique<std::pair<Pass, Context>>();
  auto& [pass, c] = *job;
  c.serial = serial;
  c.video = video;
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
  KODI::WINDOWING::GBM::CWinSystemGbmGLESContext window;
  CServiceBroker::window = &window;
  manager.m_Queue[1].pts = 2500000.0;
  manager.Render(true);
  Check(manager.target.calls == 3 && manager.target.time == 2.5, "a window without those menus: measured at once");
  window.menus = true;
  manager.m_Queue[1] = {92, 3000000.0};
  manager.Render(true);
  const int atOnce = manager.target.calls;
  manager.m_Queue[1] = {93, 9000000.0};
  if (window.later)
    window.later();
  Check(atOnce == 3 && manager.target.calls == 4 && manager.target.number == 92 && manager.target.time == 3.0,
        "under them: measured once, in their pass, with the numbers of its own picture");
  CServiceBroker::window = nullptr;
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
  Want want;
  want.Of(Graph::WAVE) = {320, 100};
  want.Of(Graph::FILM) = {200, 40};
  drawer.Show(want);
  Await(idle);
  const auto film = [&] { return drawer.FilmSeen(0); };
  Check(service.Current(1, 1, 0) && run(Frame(1, 0.1, 600)) && film().size() == 1, "first selected picture is accepted");
  Check(run(Frame(1, 0.1, 600)) && film().size() == 1 && film()[0].passes == 1,
        "repeated sampling of a paused picture counts once");
  const Signal sdr;
  Check(run(Frame(2, 0.5, 620)) && film().size() == 1 && film()[0].passes == 2 &&
            Near(film()[0].outPeak, NitsOfCode(sdr, 620)) &&
            Near(film()[0].outAverage, (NitsOfCode(sdr, 600) + NitsOfCode(sdr, 620)) / 2),
        "new pictures in one video second: the greatest peak and the mean");
  Check(run(Frame(3, 1.0, 620)) && film().size() == 2 && film()[1].at == 1, "a new second of video has its own place");
  Check(shown.measuredVideo == 1 && shown.measuredSeconds == 1.0,
        "the graph carries its playback session and the time that was measured");
  const auto timed = shown.drawn->whole->displayPeak.cover;
  want.mode = WaveMode::LUMA;
  drawer.Show(want);
  Await(idle);
  Check(changed() && shown.drawn->whole->displayPeak.cover == timed && shown.drawn->mode == WaveMode::LUMA,
        "waveform changes leave time and film intact");
  Check(run(Frame(4, -1.0, 630)) && film().size() == 2 && film()[1].passes == 1, "an untimed pass has no fabricated second");
  service.contexts[31] = Context{};
  holdDrawing = true;
  drawer.Post(Frame(5, 1.125, 700));
  Await(drawn);
  Check(!service.Current(1, 5, 5) && service.contexts.empty() && changed() &&
            shown.state == State::WAITING && !shown.drawn,
        "the held picture on the seek boundary and queued counters are discarded");
  resumeDrawing.release();
  Await(idle);
  Check(!changed() && !service.Current(1, 4, 5),
        "a late drawing and older frame cannot reappear while seeking");
  const size_t before5 = film().size();
  Check(service.Current(1, 6, 5) && run(Frame(6, 45.0, 600)) && film().size() == before5 + 1 && film().back().at == 45 &&
            shown.lastSecond == 45 && shown.plotSeconds == 46.0 && shown.FilmSpan(90.0) == 46.0,
        "first picture beyond the boundary has its own second, and what was seen before stays");
  Check(service.Current(1, 7, 5) && run(Frame(7, 45.5, 600)) && film().back().passes == 2,
        "an unchanged queue goes on with it");
  Check(service.Current(1, 13, 12) && changed() && shown.state == State::WAITING && run(Frame(13, 50.0, 600)),
        "stream reset without a held picture still waits for a fresh one");
  Check(run(Frame(14, 50.5, 380)) && !service.Current(2, 1, 12) && changed() && shown.state == State::WAITING,
        "a different video cannot revive an obsolete slot, nor leaves the other one's picture");
  Check(service.Current(2, 13, 12) && run(Frame(13, 0.0, 600, false, 2)) && film().size() == 1 && film()[0].at == 0,
        "a new movie with the same boundary starts with nothing seen");
  Check(run(Frame(14, 0.25, 1023, true, 2)) && !shown.scale.percent && shown.scale.topNits == 10000.0 &&
            run(Frame(15, 0.5, 600, false, 2)) && shown.scale.percent && run(Frame(16, 0.5, 500, true, 2)) &&
            shown.scale.topNits == 100.0,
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
  const std::string before = Below(shown) + Compared(shown);
  want.mode = WaveMode::PARADE;
  drawer.Show(want);
  Await(idle);
  Check(changed() && shown.drawn->mode == WaveMode::PARADE && Below(shown) + Compared(shown) == before,
        "a redraw keeps the last measured percentiles");
  Check(run(Frame(17, 1.0, 582)) && !shown.hasInput && !shown.inStats.valid &&
            shown.compare == Compare::NONE && !shown.compareStats.valid && shown.outStats.valid,
        "an output-only pass clears previous input and comparison readings");
  drawer.Stop();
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
