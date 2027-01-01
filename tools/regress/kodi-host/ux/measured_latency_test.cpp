// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// measured_latency_test.cpp: the correction of Kodi's display latency that Hades measures (xbmc/windowing/gbm/
// MeasuredLatency.h of the Kodi tree) where nothing is measured yet for a display mode with this GPU, driver and build
// (CLatencyMemory::Provisional()), and when what was measured is taken (in the source: a seek takes it, not only the
// next video). And (3.0) the same without the clock sync of the render manager, where the refresh rate is no whole
// multiple of the frame rate (24 frames a second at 60 Hz): a simulation of what CRenderManager::PrepareNextRender()
// chooses at each refresh, with each frame flipped one to three periods after its choice: what is measured, where each
// frame starts against its sound, and the frames shown and for how many refreshes, which must not change.
//
// The owner's 1.2.3 test build 7530675 (start-52): each video that was the first at its rate with a new build played a
// refresh period before its sound (Avatar, TrueHD at 23.976 Hz: -38 ms; Carrie, E-AC-3 at 24 Hz: -62 ms), and each seek
// after the measurement said "from the next video or seek on" kept it (a seek empties the render queue through
// CRenderManager::DiscardBuffer(), which did not take the measurement; only Flush() did). The memory of that PC before
// the build: the build before (4eabe75) measured 1 period at every mode and way. Prints a line per failed check and
// PASSED or FAILED (n) last.
#include "windowing/gbm/MeasuredLatency.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using KODI::WINDOWING::GBM::CLatencyMemory;
using KODI::WINDOWING::GBM::CMeasuredLatency;
using From = CLatencyMemory::From;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

namespace
{
std::string Read(const std::string& path)
{
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

const char* Name(From from)
{
  switch (from)
  {
    case From::NOTHING:
      return "nothing";
    case From::THIS_KEY:
      return "this key";
    case From::OTHER_KEYS:
      return "other keys";
  }
  return "?";
}

constexpr uint64_t OLD = 0x4eabe75000000001ULL; // the build before
constexpr uint64_t NEW = 0x7530675000000002ULL; // the build of start-52
constexpr uint64_t IGPU = 0x1a2b3c4d5e6f7081ULL; // another GPU of the same PC

std::string N(uint64_t key, unsigned int w, unsigned int h, unsigned int mhz, CMeasuredLatency::Way way,
              bool interlaced = false)
{
  return CLatencyMemory::Name(key, w, h, mhz, interlaced, way);
}

void Expect(const std::string& all, const std::string& name, From from, int periods, const std::string& what)
{
  int got = -9;
  const From f = CLatencyMemory::Provisional(all, name, got);
  expect(f == from && (from == From::NOTHING || got == periods),
         what + ": " + Name(f) + " " + std::to_string(got) + ", expected " + Name(from) + " " +
             std::to_string(periods));
}
} // namespace

namespace
{
struct Shown
{
  std::vector<double> starts; //!< of each frame against its sound, in ms
  std::vector<int> refreshes; //!< of each frame
  CMeasuredLatency measured;
};
//! fps on a display at hz whose first refresh is at phase of a period, the clock sync off: at each refresh the frame
//! due by the clock, the latency that Kodi takes (three periods) and what is chosen later is taken, and flips after
//! flip periods
Shown Play(double fps, double hz, double phase, int flip, double laterPeriods)
{
  const double period = 1000.0 / hz, picture = 1000.0 / fps, wake = 1.5;
  const double latency = 3 * period - laterPeriods * period;
  Shown s;
  double pts = 1000.0;
  for (int k = 0; s.starts.size() < 1500; ++k)
  {
    const double now = (k + phase) * period + wake;
    if (now + latency < pts)
    {
      if (!s.refreshes.empty())
        s.refreshes.back()++;
      continue;
    }
    const double flipped = now - wake + flip * period;
    s.starts.push_back(flipped - pts);
    s.refreshes.push_back(1);
    // (RenderManager.cpp: the time of the choice and Kodi's latency after it)
    s.measured.Add(CMeasuredLatency::Way::ORDINARY, flipped - (now + 3 * period), period);
    pts += picture;
  }
  return s;
}

void Unsynced()
{
  const auto way = CMeasuredLatency::Way::ORDINARY;
  for (const double fps : {24.0, 24.0 / 1.001, 25.0, 50.0})
    for (const double hz : {60.0, 60.0 / 1.001, 30.0})
      for (int flip = 1; flip <= 3; ++flip)
      {
        if (fps > hz)
          continue;
        const double period = 1000.0 / hz;
        double before = 0.0, after = 0.0, worst = 0.0;
        bool clear = true, same = true;
        for (int p = 0; p < 8; ++p)
        {
          const Shown kodi = Play(fps, hz, p / 8.0, flip, 0.0);
          const auto verdict = kodi.measured.Judge(way);
          clear = clear && verdict.clear && verdict.periods == 3 - flip;
          const Shown now = Play(fps, hz, p / 8.0, flip, CMeasuredLatency::Later(false, verdict.periods));
          // (what is taken changes nothing that is measured)
          clear = clear && now.measured.Judge(way).periods == verdict.periods;
          for (size_t i = 0; i < now.starts.size(); ++i)
          {
            before += kodi.starts[i] / 12000.0;
            after += now.starts[i] / 12000.0;
            worst = std::max(worst, std::fabs(now.starts[i]));
          }
          std::vector<int> a = kodi.refreshes, b = now.refreshes;
          a.pop_back(), b.pop_back();
          std::sort(a.begin(), a.end()), std::sort(b.begin(), b.end());
          long moved = 0;
          for (size_t i = 0; i < a.size(); ++i)
            moved += std::labs(static_cast<long>(a[i]) - b[i]);
          same = same && a.front() == b.front() && a.back() == b.back() && moved <= 2;
        }
        char what[200];
        std::snprintf(what, sizeof(what),
                      "%.3f fps at %.3f Hz, %d periods to the flip: from %+.2f to %+.2f ms on average, %.2f at most",
                      fps, hz, flip, before, after, worst);
        expect(clear, std::string(what) + ": measured, the same before and after");
        expect(same, std::string(what) + ": each frame for as many refreshes as before");
        expect(std::fabs(after) < 0.15 * period, std::string(what) + ": around its sound");
        expect(worst < 0.62 * period, std::string(what) + ": half a period from it at most");
        expect(std::fabs(after) < std::fabs(before) - 0.2 * period, std::string(what) + ": nearer than before");
      }
  expect(CMeasuredLatency::Later(true, 1) == 1.0 && CMeasuredLatency::Later(true, 0) == 0.0,
         "with the clock sync, whole periods");
}
} // namespace

int main()
{
  Unsynced();
  using Way = CMeasuredLatency::Way;
  const Way W = Way::WAITING, O = Way::ORDINARY, A = Way::AHEAD;
  // what the build before measured on the owner's PC
  std::string memory;
  memory = CLatencyMemory::Put(memory, N(OLD, 3840, 2160, 23976, W), 1);
  memory = CLatencyMemory::Put(memory, N(OLD, 3840, 2160, 23976, O), 1);
  memory = CLatencyMemory::Put(memory, N(OLD, 3840, 2160, 120000, W), 1);
  memory = CLatencyMemory::Put(memory, N(OLD, 1920, 1080, 23977, O), 1);

  // Avatar, the first video of the new build, at 23.976 Hz the way that waits: what the build before measured there
  Expect(memory, N(NEW, 3840, 2160, 23976, W), From::OTHER_KEYS, 1, "a new build at a mode measured before");
  // ... and its ordinary output
  Expect(memory, N(NEW, 3840, 2160, 23976, O), From::OTHER_KEYS, 1, "a new build, the ordinary output");
  // once the new build measured 23.976 Hz, Carrie at 24 Hz: what this build measured at its other modes, first
  std::string after = CLatencyMemory::Put(memory, N(NEW, 3840, 2160, 23976, W), 1);
  Expect(after, N(NEW, 3840, 2160, 24000, W), From::THIS_KEY, 1, "this build at another mode");
  // this build's other modes come before the builds before at this mode, where both are there and differ
  std::string both = CLatencyMemory::Put(after, N(OLD, 3840, 2160, 24000, W), 0);
  Expect(both, N(NEW, 3840, 2160, 24000, W), From::THIS_KEY, 1, "this build first, before the builds before");
  // a way is never taken for another: nothing of the new build for frames ahead, and nothing before either
  Expect(after, N(NEW, 3840, 2160, 24000, A), From::NOTHING, 0, "frames ahead: nothing measured that way");
  // this key's modes that disagree: nothing, and not the other keys either
  std::string split = CLatencyMemory::Put(after, N(NEW, 1920, 1080, 60000, W), 0);
  Expect(split, N(NEW, 3840, 2160, 24000, W), From::NOTHING, 0, "this build disagrees with itself");
  // other keys that disagree at this mode: nothing
  std::string others = CLatencyMemory::Put(memory, N(IGPU, 3840, 2160, 23976, W), 0);
  Expect(others, N(NEW, 3840, 2160, 23976, W), From::NOTHING, 0, "the keys before disagree");
  // a mode that nothing measured: nothing
  Expect(memory, N(NEW, 2560, 1440, 59951, W), From::NOTHING, 0, "a mode never measured");
  // an interlaced mode is not its progressive one
  Expect(memory, N(NEW, 3840, 2160, 23976, W, true), From::NOTHING, 0, "an interlaced mode");
  // an empty memory, or one that is not well formed
  Expect("", N(NEW, 3840, 2160, 23976, W), From::NOTHING, 0, "nothing kept");
  Expect("zz/3840x2160@23976/w=1 4eabe75000000001/3840x2160@23976/w=7", N(NEW, 3840, 2160, 23976, W),
         From::NOTHING, 0, "entries not well formed");
  // the measured value of the same name is never consulted here: Get() has it (the caller asks Provisional() only
  // without it); and a measurement of the same key at the same mode is not "another mode"
  Expect(after, N(NEW, 3840, 2160, 23976, W), From::OTHER_KEYS, 1, "the same name: the other keys only");
  // two other keys that agree, one of them a period sooner (-1) at another mode: the mode's entries alone count
  std::string two = CLatencyMemory::Put(memory, N(IGPU, 3840, 2160, 23976, W), 1);
  two = CLatencyMemory::Put(two, N(IGPU, 1280, 720, 50000, W), -1);
  Expect(two, N(NEW, 3840, 2160, 23976, W), From::OTHER_KEYS, 1, "two keys before that agree at this mode");

  // An i915 switch at 23.976 Hz. The timing samples are synthetic, using the two
  // offsets and sample counts from the same video. Only waiting had a prior.
  const auto wait = N(NEW, 3840, 2160, 23976, W);
  const auto ahead = N(NEW, 3840, 2160, 23976, A);
  const auto other = N(NEW, 3840, 2160, 24000, A);
  const auto old = N(OLD, 3840, 2160, 23976, W);
  const auto ordinary = N(NEW, 3840, 2160, 23976, O);
  const double period = 1000.0 * 1.001 / 24;
  CMeasuredLatency samples;
  std::map<std::string, int> pending;
  for (int i = 0; i < 281; ++i)
    samples.Add(W, -42.3, period);
  for (int i = 0; i < 287; ++i)
    samples.Add(A, -41.5, period);
  const auto w = samples.Judge(W);
  const auto a = samples.Judge(A);
  expect(w.clear && a.clear && w.periods == 1 && a.periods == 1, "both ways independently measured a period");
  pending[wait] = w.periods;
  expect(!CLatencyMemory::MatchAhead(wait, ahead, 1, pending), "the waiting measurement alone is insufficient");
  pending[ahead] = a.periods;
  const auto keep = CLatencyMemory::MatchAhead(wait, ahead, 1, pending);
  expect(keep, "two clear measurements can keep the correction already in use");
  const double change = (3 - (keep ? 1 : 0)) * period - (2 - 1) * period;
  expect(std::fabs(change - period) < 0.001, "the queue grows by one refresh, never two");
  pending[other] = pending[ordinary] = pending[old] = 1;
  expect(!CLatencyMemory::MatchAhead(wait, other, 1, pending), "no transfer between refresh rates");
  expect(!CLatencyMemory::MatchAhead(old, ahead, 1, pending), "no transfer between keys");
  expect(!CLatencyMemory::MatchAhead(ordinary, ahead, 1, pending), "no transfer from ordinary output");
  expect(!CLatencyMemory::MatchAhead(wait, ordinary, 1, pending), "no transfer to ordinary output");
  expect(!CLatencyMemory::MatchAhead(ahead, wait, 1, pending), "only on returning to frames ahead");
  expect(!CLatencyMemory::MatchAhead(wait, ahead, 0, pending), "no new correction during playback");
  expect(!CLatencyMemory::MatchAhead("", "", 1, pending), "no measurements without a valid name");
  pending[wait] = 0;
  expect(!CLatencyMemory::MatchAhead(wait, ahead, 1, pending), "waiting no longer agrees");
  pending[wait] = 1;
  pending[ahead] = 2;
  expect(!CLatencyMemory::MatchAhead(wait, ahead, 1, pending), "ahead no longer agrees");
  pending.erase(wait);
  pending[ahead] = 1;
  expect(!CLatencyMemory::MatchAhead(wait, ahead, 1, pending), "no fresh waiting measurement");

  // where it is taken (in the source)
  const std::string K = KODI_TREE;
  const std::string ws = Read(K + "/xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  expect(ws.find("      !known && !name.empty() && period > 0.0\n          ? CLatencyMemory::Provisional(LatencyMemory(), "
                 "name, provisional)") != std::string::npos,
         "WinSystemGbmGLESContext.cpp: what was measured elsewhere is asked only where this mode has nothing");
  expect(ws.find("  const int applied = known ? CLatencyMemory::Taken(LatencyOn(), LatencyMemory(), name)\n"
                 "                      : from != CLatencyMemory::From::NOTHING && LatencyOn() ? provisional\n") !=
             std::string::npos,
         "WinSystemGbmGLESContext.cpp: it is applied, with the setting on, until this mode is measured");
  expect(ws.find("  else if (name != m_latencyAppliedName)\n  {\n    constexpr auto w = ") != std::string::npos &&
             ws.find("clockSync && m_measuredName[w] == m_latencyAppliedName && m_measuredName[a] == name &&") !=
                 std::string::npos &&
             ws.find("!m_measuredUnclear[w] && !m_measuredUnclear[a] &&") != std::string::npos &&
             ws.find("CLatencyMemory::MatchAhead(m_latencyAppliedName, name, m_latencyApplied, m_latencyPending)") !=
                 std::string::npos &&
             ws.find(": m_latencyMatched ? 1") != std::string::npos,
         "only on a synchronized transition, with both current measurements clear");
  expect(ws.find("  m_latencyPending.clear();\n  m_latencyMatched = false;") != std::string::npos,
         "a seek or a new video clears the temporary match");
  const std::string rm = Read(K + "/xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp");
  expect(rm.find("              : nowNs + static_cast<int64_t>(dvWindow->LagLatencyMs() * 1e6);") != std::string::npos,
         "RenderManager.cpp: without the clock sync, a frame is measured from its choice");
  expect(ws.find("  const bool around =\n      !clockSync && LatencyOn() && (known || from != "
                 "CLatencyMemory::From::NOTHING);") != std::string::npos &&
             ws.find("  return clockSync || around ? CMeasuredLatency::Later(clockSync, applied) * period : 0.0;") !=
                 std::string::npos,
         "WinSystemGbmGLESContext.cpp: without the clock sync, half a period less, only where it was measured");
  const size_t discard = rm.find("void CRenderManager::DiscardBuffer()");
  const size_t flag = rm.find("  m_latencyDiscarded = true;", discard);
  const size_t next = rm.find("\n}\n", discard);
  expect(discard != std::string::npos && flag != std::string::npos && flag < next,
         "RenderManager.cpp: a seek (DiscardBuffer()) marks the measurement to be taken");
  const size_t move = rm.find("void CRenderManager::FrameMove()");
  const size_t take = rm.find("  if (m_latencyDiscarded.exchange(false))", move);
  const size_t commit = rm.find("      dvWindow->VideoLatencyCommit(false);", take);
  const size_t prepare = rm.find("      PrepareNextRender();", move);
  expect(move != std::string::npos && take != std::string::npos && commit != std::string::npos &&
             prepare != std::string::npos && take < commit && commit < prepare,
         "RenderManager.cpp: FrameMove() takes it before a picture after the seek is chosen");

  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
