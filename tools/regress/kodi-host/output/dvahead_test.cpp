// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test of CDVAhead (xbmc/windowing/gbm/DVAhead.h): whether the frames of native Dolby Vision output are
// presented a frame ahead, fed as the window system feeds it. Build: g++ -std=c++20 -Wall -Wextra
// -fsanitize=address,undefined -I <work repo>/xbmc/windowing/gbm dvahead_test.cpp
//
// Hades: also the frames presented the way that waits that miss their refresh again and again
// (CDVAhead::PresentedWaiting()), with the 10 s windows of real logs as data:
//   dvahead_test [<windows.tsv>...]   (rows of the per-window lines of kodi.log files, see run-kodi-host.sh)
// Built against a header without PresentedWaiting() the frames are told to nothing (Waited() below),
// so that the same test shows what the header before did with them.
#include "DVAhead.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using KODI::WINDOWING::GBM::CDVAhead;
using Mode = CDVAhead::Mode;
using Change = CDVAhead::Change;

// The first column of a row names the set of logs it comes from; run-kodi-host.sh gives it as the first 12
// hexadecimal digits of the SHA256 of the name the set had, so that nothing here names a report. These two are the
// sets of the logs of issue #4 that the replay checks by name: the Quadro RTX 4000's profile 8 film of 1.0, and its
// profile 7 film of 1.0 RC3.
static const char* const LOG_FILM = "d4be6d73ba3f";
static const char* const LOG_RC3 = "e2540df8251c";

// A frame presented the way that waits, as the window system tells it; NONE with a header that has
// no such call
template<typename A>
static Change Waited(A& ahead, bool late, double period)
{
  if constexpr (requires { ahead.PresentedWaiting(late, period); })
    return ahead.PresentedWaiting(late, period);
  else
    return Change::NONE;
}

// Hades: the GPU time of a frame without GUI elements (nothing with a header without TimedWithoutGui())
template<typename A>
static void Timed(A& ahead, double ms, double period)
{
  if constexpr (requires { ahead.TimedWithoutGui(ms, period); })
    ahead.TimedWithoutGui(ms, period);
}
template<typename A>
static bool SustainedSaid(const A& ahead)
{
  if constexpr (requires { ahead.SustainedRuns(); })
    return ahead.SustainedRuns();
  else
    return false;
}
template<typename A>
static bool Sustained(const A& ahead, unsigned int hits)
{
  if constexpr (requires { ahead.SustainedRuns(); })
    return ahead.SustainedRuns() && ahead.SustainedCalledHits() == hits;
  else
    return false;
}

// ... what it says of them (false and 0 with that header)
template<typename A>
static bool MissesCall(const A& ahead, double period)
{
  if constexpr (requires { ahead.MissesCallForIt(period); })
    return ahead.MissesCallForIt(period);
  else
    return false;
}
template<typename A>
static bool MissedWere(const A& ahead, unsigned int before, unsigned int last)
{
  if constexpr (requires { ahead.MissedLast(); })
    return ahead.MissedBefore() == before && ahead.MissedLast() == last;
  else
    return false;
}

static int failures = 0;

static void Check(const char* what, bool ok)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++failures;
}

// n frames of the same time: the changes they made, as a count of each
struct Fed
{
  unsigned int needed = 0;
  unsigned int notNeeded = 0;
};

static Fed Feed(CDVAhead& ahead, unsigned int frames, double ms, double period)
{
  Fed fed;
  for (unsigned int i = 0; i < frames; ++i)
  {
    const Change change = ahead.Measured(ms, period);
    fed.needed += change == Change::NEEDED;
    fed.notNeeded += change == Change::NOT_NEEDED;
  }
  return fed;
}

// A run of frames presented the way that waits, of which the ones at the positions in late missed
// their refresh: the changes they made
static Fed Runs(CDVAhead& ahead, unsigned int frames, std::vector<unsigned int> late, double period)
{
  Fed fed;
  std::sort(late.begin(), late.end());
  size_t next = 0;
  for (unsigned int i = 0; i < frames; ++i)
  {
    const bool isLate = next < late.size() && late[next] == i;
    if (isLate)
      ++next;
    const Change change = Waited(ahead, isLate, period);
    fed.needed += change == Change::NEEDED;
    fed.notNeeded += change == Change::NOT_NEEDED;
  }
  return fed;
}

// Hades: a run of frames presented the way that waits, the GPU time of each told first (ms, and overMs at the
// positions in over), of which the ones at the positions in late missed their refresh
static Fed TimedRuns(CDVAhead& ahead, unsigned int frames, std::vector<unsigned int> late, std::vector<unsigned int> over,
                     double ms, double overMs, double period)
{
  Fed fed;
  std::sort(late.begin(), late.end());
  std::sort(over.begin(), over.end());
  size_t next = 0, nextOver = 0;
  for (unsigned int i = 0; i < frames; ++i)
  {
    const bool isOver = nextOver < over.size() && over[nextOver] == i;
    if (isOver)
      ++nextOver;
    Timed(ahead, isOver ? overMs : ms, period);
    const bool isLate = next < late.size() && late[next] == i;
    if (isLate)
      ++next;
    const Change change = Waited(ahead, isLate, period);
    fed.needed += change == Change::NEEDED;
    fed.notNeeded += change == Change::NOT_NEEDED;
  }
  return fed;
}

// n late frames spread over a run of 240
static std::vector<unsigned int> Spread(unsigned int n)
{
  std::vector<unsigned int> at;
  for (unsigned int i = 0; i < n; ++i)
    at.push_back(i * 240 / n + 7);
  return at;
}

// ---- the windows of real logs, replayed frame by frame
struct Window
{
  std::string source, log, renderer;
  int output = 0;
  unsigned int shown = 0, notShown = 0, gui = 0, late = 0, ahead = 0, still = 0;
  double gpuAvg = 0.0, gpuMax = 0.0;
};

static std::vector<Window> ReadWindows(const char* path)
{
  std::vector<Window> windows;
  std::ifstream in(path);
  std::string line;
  while (std::getline(in, line))
  {
    std::vector<std::string> f;
    std::stringstream ss(line);
    std::string cell;
    while (std::getline(ss, cell, '\t'))
      f.push_back(cell);
    // source log renderer output time kind shown kept notshown gui prepavg prepmax presavg presmax
    // gap late ahead flips flipgapmax flipslate gpuavg gpumax gpuframes still
    // (Hades: kodi.old.log.gz too)
    if (f.size() < 24 || f[5] != "last" ||
        (f[1].find("kodi.log.gz") == std::string::npos && f[1].find("kodi.old.log.gz") == std::string::npos))
      continue;
    Window w;
    w.source = f[0];
    w.log = f[1];
    w.renderer = f[2];
    w.output = std::atoi(f[3].c_str());
    w.shown = std::strtoul(f[6].c_str(), nullptr, 10);
    w.notShown = std::strtoul(f[8].c_str(), nullptr, 10);
    w.gui = std::strtoul(f[9].c_str(), nullptr, 10);
    w.late = std::strtoul(f[15].c_str(), nullptr, 10);
    w.ahead = std::strtoul(f[16].c_str(), nullptr, 10);
    w.still = std::strtoul(f[23].c_str(), nullptr, 10);
    w.gpuAvg = std::atof(f[20].c_str());
    w.gpuMax = std::atof(f[21].c_str());
    windows.push_back(w);
  }
  return windows;
}

// the refresh period of a window of 10 s, by the frames in it
static double PeriodOf(const Window& w)
{
  const double rates[] = {23.976, 24.0, 25.0, 29.97, 30.0, 50.0, 59.94, 60.0};
  const double counted = (w.shown + w.notShown) / 10.0;
  double best = rates[0];
  for (double r : rates)
    if (std::abs(r - counted) < std::abs(best - counted))
      best = r;
  return 1000.0 / best;
}

struct Replay
{
  bool engaged = false;
  unsigned int windows = 0; //!< windows replayed until it was
};

// One log: its windows of frames presented the way that waits, the late ones at random places in
// each (seeded). bound "low": only windows without GUI elements, whose late frames are frames
// without them; "high": every window, every late frame of it counted as one without them. The first
// window of an output (its modeset), windows with frames ahead, pauses, and windows of fewer than 100
// frames are left out.
static Replay ReplayLog(const std::vector<Window>& all, const std::string& source, const std::string& log,
                        bool high, uint32_t seed)
{
  CDVAhead ahead;
  Replay r;
  int output = -1;
  uint32_t state = seed * 2654435761u + 1u;
  auto rnd = [&state]() { state = state * 1664525u + 1013904223u; return state >> 8; };
  for (const auto& w : all)
  {
    if (w.source != source || w.log != log)
      continue;
    if (w.output != output)
    {
      if (output >= 0)
        ahead.Ended();
      output = w.output;
      continue; // (its first window)
    }
    if (w.ahead > 0 || w.still > 0 || w.shown < 100 || (!high && w.gui > 0))
      continue;
    ++r.windows;
    std::vector<unsigned int> late;
    while (late.size() < std::min(w.late, w.shown))
    {
      const unsigned int at = rnd() % w.shown;
      if (std::find(late.begin(), late.end(), at) == late.end())
        late.push_back(at);
    }
    const double period = PeriodOf(w);
    // the GPU time: the window's average, and its maximum on its late frames where that is over a
    // period (a window without a late frame and a maximum over a period: one frame of it); the high bound tells
    // the GPU time of the windows with GUI elements as that of frames without them as well
    std::vector<unsigned int> over;
    if (w.gpuMax > period)
    {
      over = late;
      if (over.empty())
        over.push_back(rnd() % w.shown);
    }
    TimedRuns(ahead, w.shown, late, over, w.gpuAvg, w.gpuMax, period);
    if (ahead.Wanted(Mode::NEEDED, period))
    {
      r.engaged = true;
      return r;
    }
  }
  return r;
}

static int ReplayFiles(int count, char** paths)
{
  std::vector<Window> all;
  for (int i = 0; i < count; ++i)
  {
    auto rows = ReadWindows(paths[i]);
    all.insert(all.end(), rows.begin(), rows.end());
  }
  std::printf("replay: %zu windows of 10 s read\n", all.size());
  // the logs, in order
  std::vector<std::pair<std::string, std::string>> logs;
  std::map<std::pair<std::string, std::string>, std::string> renderers;
  for (const auto& w : all)
  {
    const auto key = std::make_pair(w.source, w.log);
    if (!renderers.count(key))
    {
      logs.push_back(key);
      renderers[key] = w.renderer;
    }
  }
  constexpr uint32_t SEEDS = 50;
  bool any4080 = false;
  bool quadroSeen = false, quadroFilm = false, any5090 = false;
  for (const auto& key : logs)
  {
    const std::string& renderer = renderers[key];
    unsigned int on[2] = {0, 0};
    std::vector<unsigned int> when[2];
    for (int high = 0; high < 2; ++high)
      for (uint32_t seed = 0; seed < SEEDS; ++seed)
      {
        const Replay r = ReplayLog(all, key.first, key.second, high, seed);
        if (r.engaged)
        {
          ++on[high];
          when[high].push_back(r.windows);
        }
      }
    auto median = [](std::vector<unsigned int> v) -> int
    {
      if (v.empty())
        return -1;
      std::sort(v.begin(), v.end());
      return static_cast<int>(v[v.size() / 2]);
    };
    std::printf("replay: %s %s (%s): frames ahead called for in %u of %u replays without GUI "
                "windows (median window %d), %u of %u with all of them (median window %d)\n",
                key.first.c_str(), key.second.c_str(), renderer.c_str(), on[0], SEEDS,
                median(when[0]), on[1], SEEDS, median(when[1]));
    if (renderer.find("RTX 4080") != std::string::npos)
    {
      any4080 = true;
      Check(("the RTX 4080 SUPER never calls for it: " + key.first + " " + key.second).c_str(),
            on[0] == 0 && on[1] == 0);
    }
    if (key.first == LOG_FILM && key.second == "x/hades-diag/start-46/shutdown/kodi.log.gz")
    {
      quadroFilm = true;
      Check(("the Quadro RTX 4000 at 35 W with its profile 8 film of 1.0 (issue #4, start-46) calls for it in every "
             "replay without GUI windows (median window " + std::to_string(median(when[0])) + "), and in every one "
             "with all of them (median window " + std::to_string(median(when[1])) + ")").c_str(),
            on[0] == SEEDS && on[1] == SEEDS);
    }
    if (renderer.find("RTX 5090") != std::string::npos)
    {
      any5090 = true;
      Check(("the RTX 5090 never calls for it: " + key.first + " " + key.second).c_str(), on[0] == 0 && on[1] == 0);
    }
    if (key.first == LOG_RC3 && key.second == "hades-diag/start-4/shutdown/kodi.log.gz")
    {
      quadroSeen = true;
      Check("the Quadro RTX 4000 with its profile 7 film (issue #4, start-4) calls for it in "
            "every replay, both ways",
            on[0] == SEEDS && on[1] == SEEDS);
    }
  }
  Check("the replay had logs of the RTX 4080 SUPER and the one of issue #4", any4080 && quadroSeen);
  Check("... and the Quadro's film of 1.0 and a log of the RTX 5090", quadroFilm && any5090);
  return 0;
}

// A release after actual frames ahead. Exercise only this bounded source
// of demand. The normal decision sees the same waiting frames as before.
template<typename A>
static bool ReturnFrame(A& a, bool late, bool ahead = false, bool eligible = true,
                        bool drained = false, double period = 40.0)
{
  if constexpr (requires { a.AfterAhead(eligible, ahead, drained, late, period); })
    return a.AfterAhead(eligible, ahead, drained, late, period);
  return false;
}

static void ReturnStart(CDVAhead& a)
{
  ReturnFrame(a, false, true);
  ReturnFrame(a, true, false, true, true);
}

static unsigned int ReturnRun(CDVAhead& a, unsigned int frames, bool late, bool ahead = false)
{
  unsigned int starts = 0;
  for (unsigned int i = 0; i < frames; ++i)
    starts += ReturnFrame(a, late, ahead);
  return starts;
}

// Frames with something drawn over the picture: their GPU time, and whether they came with their
// refresh the way that waits (with a header that has no such calls, their time alone)
template<typename A>
static Fed FeedOver(A& ahead, unsigned int frames, double ms, double period)
{
  Fed fed;
  for (unsigned int i = 0; i < frames; ++i)
  {
    Change change = Change::NONE;
    if constexpr (requires { ahead.Measured(ms, period, true); })
      change = ahead.Measured(ms, period, true);
    else
      change = ahead.Measured(ms, period);
    fed.needed += change == Change::NEEDED;
    fed.notNeeded += change == Change::NOT_NEEDED;
  }
  return fed;
}
template<typename A>
static unsigned int OverRun(A& ahead, unsigned int frames, bool late, double period, bool over = true)
{
  unsigned int needed = 0;
  for (unsigned int i = 0; i < frames; ++i)
    if constexpr (requires { ahead.PresentedOver(over, late, period); })
      needed += ahead.PresentedOver(over, late, period) == Change::NEEDED;
  return needed;
}

int main(int argc, char** argv)
{
  const double film = 1000.0 / 23.976; // 41.7 ms
  const double sixty = 1000.0 / 59.94; // 16.7 ms

  if constexpr (requires { CDVAhead{}.OverLikely(); })
  {
    // The UHD Graphics of a Core i5-12450H (3.1, a profile 7 film with its enhancement layer): 12.9 ms of
    // the 41.7 of a refresh, and 6 pictures skipped when the first controls came over it; and one with the
    // change of way made as they came
    CDVAhead ahead;
    Fed fed = Feed(ahead, 23, 12.9, film);
    Check("a film of 12.9 ms of 41.7: not before its first second is measured",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Feed(ahead, 1, 12.9, film);
    Check("... which calls for it, with nothing over the picture yet, and it is told why",
          fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film) && ahead.OverLikely() &&
              ahead.Average() > 12.8 && ahead.Average() < 13.0);
    Check("... once", Feed(ahead, 24 * 10, 12.9, film).needed == 0 &&
                          OverRun(ahead, 24 * 10, true, film) == 0);
    fed = FeedOver(ahead, 24 * 10, 13.0, film);
    Check("... and light frames, with something over them or not, do not end it",
          fed.notNeeded == 0 && Feed(ahead, 24 * 60, 12.9, film).notNeeded == 0 &&
              ahead.Wanted(Mode::NEEDED, film));
    Check("... nor the end of the video, and it is worth keeping, at that rate only",
          !ahead.Ended() && ahead.Wanted(Mode::NEEDED, film) && ahead.Kept(film) && !ahead.Kept(sixty) &&
              !ahead.Kept(0.0));
    Feed(ahead, 24, 2.0, sixty);
    Check("... at another rate, what it is told for is what was missed there",
          OverRun(ahead, CDVAhead::QUICK_LATE, true, sixty) == 1 && !ahead.OverLikely());
    // a GPU with time to spare: an RTX or an RX of the last years, 2 to 6 ms, and 18 with the controls
    CDVAhead strong;
    Feed(strong, 24 * 5, 6.0, film);
    Check("frames of 6 ms: the ones with something over them, in time, call for nothing",
          OverRun(strong, 24 * 10, false, film) == 0 && !strong.OverLikely() &&
              !strong.Wanted(Mode::NEEDED, film) && !strong.Kept(film));
    Check("... and a quarter of a second of them missed does, as before, and not by what is likely",
          OverRun(strong, CDVAhead::QUICK_LATE, true, film) == 1 && !strong.OverLikely());
    // what is measured with something over the picture, or around a seek, says nothing of the others
    CDVAhead over;
    FeedOver(over, 24 * 5, 17.0, film);
    Check("frames measured with something over them are not taken for the ones without",
          OverRun(over, 24, false, film) == 0 && !over.Wanted(Mode::NEEDED, film));
    CDVAhead seek;
    Feed(seek, 24, 6.0, film);
    seek.Seeked();
    fed = Feed(seek, 24, 19.0, film);
    Check("... nor those of the time after a seek", fed.needed == 0 && !seek.Wanted(Mode::NEEDED, film));
    // frames that call for it by themselves, and then take less: it goes on as long as the ones with
    // something over them would miss their refresh, and it ends under that
    CDVAhead less;
    fed = Feed(less, 24, 25.0, film);
    Check("half of the refresh and more calls for it by itself", fed.needed == 1 && !less.OverLikely());
    fed = Feed(less, 24 * 5, 13.0, film);
    Check("... and under a third it is not given up to be called for again",
          fed.notNeeded == 0 && fed.needed == 0 && less.Wanted(Mode::NEEDED, film));
    CDVAhead other;
    Feed(other, 24, 12.9, film);
    fed = Feed(other, 24, 9.0, sixty);
    Check("... at 60 Hz half of the refresh is told as what it is", fed.needed == 1 && !other.OverLikely());
    CDVAhead light;
    Feed(light, 24, 25.0, film);
    fed = Feed(light, 24 * 5, 6.0, film);
    Check("... frames with time to spare end it", fed.notNeeded == 1 && !light.Wanted(Mode::NEEDED, film));
    // the mark, and another refresh rate
    CDVAhead mark;
    Check("under a quarter of the refresh nothing is said before it is seen",
          Feed(mark, 24 * 5, 0.249 * film, film).needed == 0);
    Check("... from a quarter on it is", Feed(mark, 24, 0.251 * film, film).needed == 1);
    Check("... and at that refresh rate alone", !mark.Wanted(Mode::NEEDED, sixty));
    // on nvidia-drm only what is missed counts
    CDVAhead nvidia;
    nvidia.SetMissesOnly(true);
    Feed(nvidia, 24 * 5, 19.0, film);
    Check("where only misses count, what is likely does not",
          OverRun(nvidia, 24 * 5, false, film) == 0 && !nvidia.Wanted(Mode::NEEDED, film) && !nvidia.Kept(film));
    OverRun(nvidia, CDVAhead::QUICK_RUNS * CDVAhead::QUICK_WINDOW, true, film);
    Check("... and what frames with something over them missed there is worth keeping", nvidia.Kept(film));
    // what the sessions before kept
    CDVAhead next;
    next.Remembered(film);
    Check("kept from an earlier session: wanted from the first frame, at that rate, and not where it is turned off",
          next.Wanted(Mode::NEEDED, film) && !next.Wanted(Mode::NEEDED, sixty) && !next.Wanted(Mode::NEVER, film));
    Check("... and it is not called for again, nor ended by light frames",
          OverRun(next, 24, true, film) == 0 && FeedOver(next, 240, 8.0, film).notNeeded == 0 &&
              next.Wanted(Mode::NEEDED, film));
    next.Remembered(0.0);
    Check("... with no refresh period nothing changes", next.Wanted(Mode::NEEDED, film));
    for (int i = 0; i < 3; ++i)
      next.Failed();
    Check("... frames that could not be presented so end it for the video, and then it is not worth keeping",
          !next.Wanted(Mode::NEEDED, film) && !next.Kept(film));
    // refreshes missed without anything over them can have another cause: kept for the session alone
    CDVAhead misses;
    for (int i = 0; i < 24 * 8; ++i)
      misses.PresentedWaiting(i % 3 == 0, film);
    Check("refreshes missed with nothing over the picture call for it, and are not kept for other sessions",
          misses.Wanted(Mode::NEEDED, film) && !misses.Kept(film));
  }
  {
    CDVAhead ahead;
    Check("nothing measured: not wanted where it goes by need, wanted when asked for always, never when turned off",
          !ahead.Wanted(Mode::NEEDED, film) && ahead.Wanted(Mode::ALWAYS, film) &&
              !ahead.Wanted(Mode::NEVER, film));
    Check("no refresh period known: not wanted in any mode", !ahead.Wanted(Mode::ALWAYS, 0.0));
    // the integrated GPU: 30 ms composed, of 41.7
    Fed fed = Feed(ahead, 23, 30.0, film);
    Check("23 frames of 30 ms decide nothing yet", fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Feed(ahead, 1, 30.0, film);
    Check("the 24th does: frames of 30 ms of 41.7 call for it, and it is told once",
          fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film) && ahead.Average() > 29.9 &&
              ahead.Average() < 30.1);
    fed = Feed(ahead, 24 * 60, 30.0, film);
    Check("a minute more of them changes nothing and tells nothing", fed.needed == 0 && fed.notNeeded == 0 &&
                                                                         ahead.Wanted(Mode::NEEDED, film));
    Check("... and never when it is turned off", !ahead.Wanted(Mode::NEVER, film));
    fed = Feed(ahead, 24, 8.0, film); // 0.19 of the period
    Check("a second of frames of 8 ms ends it, told once", fed.notNeeded == 1 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Feed(ahead, 24 * 10, 10.0, film); // 0.24
    Check("... and frames of 10 ms do not bring it back", fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Feed(ahead, 24, 21.0, film); // 0.504
    Check("frames of 21 ms, half the period, do", fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film));
    // frames that would miss their refresh with something over them keep it, from then on
    fed = Feed(ahead, 24 * 10, 17.0, film); // 0.41
    Check("frames of 17 ms after them keep it", fed.notNeeded == 0 && fed.needed == 0 &&
                                                    ahead.Wanted(Mode::NEEDED, film));
    fed = Feed(ahead, 24 * 10, 8.0, film);
    Check("... and lighter ones after those do not end it", fed.notNeeded == 0 && ahead.Wanted(Mode::NEEDED, film));
  }
  {
    // the discrete GPU: 8 ms without GUI elements, 18 with them, of 41.7; and 9 ms of the 16.7 of 60 Hz
    CDVAhead ahead;
    Fed fed = Feed(ahead, 24 * 60, 8.0, film);
    ahead.Changed();
    Fed gui = FeedOver(ahead, 24 * 60, 18.0, film);
    ahead.Changed();
    Check("frames of 8 ms, and of 18 ms with GUI elements, of 41.7 never call for it",
          fed.needed == 0 && gui.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Feed(ahead, 60, 9.0, sixty);
    Check("frames of 9 ms of the 16.7 ms of a 60 Hz refresh do", fed.needed == 1 && ahead.Wanted(Mode::NEEDED, sixty));
    Check("... which says nothing of film: not wanted at 23.976 Hz", !ahead.Wanted(Mode::NEEDED, film));
    fed = Feed(ahead, 24 * 60, 8.0, film);
    Check("... and the frames of a film after it do not call for it, nor end it for 60 Hz",
          fed.needed == 0 && fed.notNeeded == 0 && !ahead.Wanted(Mode::NEEDED, film) &&
              ahead.Wanted(Mode::NEEDED, sixty));
  }
  {
    // a change of refresh rate in the middle of an average starts the average again
    CDVAhead ahead;
    Feed(ahead, 20, 30.0, film);
    Fed fed = Feed(ahead, 23, 4.0, sixty);
    Check("frames of two refresh rates are not averaged together",
          fed.needed == 0 && fed.notNeeded == 0 && !ahead.Wanted(Mode::NEEDED, film) &&
              !ahead.Wanted(Mode::NEEDED, sixty));
    fed = Feed(ahead, 1, 4.0, sixty);
    Check("... the 24th of the second rate ends an average of that rate alone (4 ms: not called for)",
          fed.needed == 0 && ahead.Average() > 3.9 && ahead.Average() < 4.1);
    Check("times that are no times are left out", ahead.Measured(0.0, film) == Change::NONE &&
                                                      ahead.Measured(30.0, 0.0) == Change::NONE &&
                                                      ahead.Measured(-1.0, film) == Change::NONE);
  }
  {
    // what is found stays from one native output to the next
    CDVAhead ahead;
    Feed(ahead, 24, 30.0, film);
    ahead.Presented();
    Check("the end of a native output that had it tells nothing", !ahead.Ended());
    Check("... and the next one has it from its first frame", ahead.Wanted(Mode::NEEDED, film));
    Feed(ahead, 20, 4.0, film);
    ahead.Ended();
    Fed fed = Feed(ahead, 23, 30.0, film);
    Check("an average does not go on from one output into the next", fed.notNeeded == 0 && fed.needed == 0);
  }
  {
    // failures
    CDVAhead ahead;
    Feed(ahead, 24, 30.0, film);
    Check("two frames that could not be presented a frame ahead leave it on",
          !ahead.Failed() && !ahead.Failed() && ahead.Wanted(Mode::NEEDED, film) && !ahead.Off());
    Check("the third gives it up for this native output, and says so once",
          ahead.Failed() && !ahead.Wanted(Mode::NEEDED, film) && !ahead.Wanted(Mode::ALWAYS, film) &&
              ahead.Off() && !ahead.Failed());
    Check("the end of that output does not give it up for good", !ahead.Ended());
    Check("the next output tries again", ahead.Wanted(Mode::NEEDED, film) && !ahead.Off());
    ahead.Failed();
    ahead.Failed();
    ahead.Failed();
    Check("a second output that gives it up: still not for good", !ahead.Ended() && ahead.Wanted(Mode::NEEDED, film));
    ahead.Failed();
    ahead.Failed();
    ahead.Failed();
    Check("the third in a row: not again until Kodi starts again, told once",
          ahead.Ended() && !ahead.Wanted(Mode::NEEDED, film) && !ahead.Wanted(Mode::ALWAYS, film) &&
              ahead.Off() && !ahead.Ended() && !ahead.Failed() && !ahead.Failed(true));
  }
  {
    // an output that had it to its end stops the count of those that gave it up
    CDVAhead ahead;
    for (int output = 0; output < 2; ++output)
    {
      ahead.Failed();
      ahead.Failed();
      ahead.Failed();
      ahead.Ended();
    }
    ahead.Presented();
    ahead.Failed();
    Check("two outputs gave it up, the third had it to its end: nothing is given up",
          !ahead.Ended() && ahead.Wanted(Mode::ALWAYS, film));
    for (int output = 0; output < 2; ++output)
    {
      ahead.Failed();
      ahead.Failed();
      ahead.Failed();
      Check("... and two more that give it up are not three in a row", !ahead.Ended());
    }
    // an output in which nothing was presented that way says nothing either way
    Check("an output without a frame ahead and without a failure leaves the count", !ahead.Ended());
    ahead.Failed();
    ahead.Failed();
    ahead.Failed();
    Check("... so the next one that gives it up is the third", ahead.Ended());
  }
  {
    // failures that come far apart are not three in a row: a minute of frames presented a frame ahead
    // forgets the ones before it
    CDVAhead ahead;
    ahead.Failed();
    ahead.Failed();
    for (int i = 0; i < 1439; ++i)
      ahead.Presented();
    Check("two failures, 1439 frames presented a frame ahead, a third failure: given up for this output",
          ahead.Failed() && ahead.Off());
    ahead.Ended();
    ahead.Failed();
    ahead.Failed();
    for (int i = 0; i < 1440; ++i)
      ahead.Presented();
    Check("two failures, a minute of frames presented a frame ahead, and two more: not given up",
          !ahead.Failed() && !ahead.Failed() && !ahead.Off());
    Check("... the third of those gives it up", ahead.Failed() && ahead.Off());
    ahead.Ended();
    // a failure in the middle of the minute starts the minute again
    ahead.Failed();
    for (int i = 0; i < 1000; ++i)
      ahead.Presented();
    ahead.Failed();
    for (int i = 0; i < 1000; ++i)
      ahead.Presented();
    Check("a failure starts the minute again: two failures 1000 frames apart and a third 1000 frames later give it up",
          ahead.Failed() && ahead.Off());
  }
  {
    // what counts as the same refresh rate, and the mark itself
    CDVAhead ahead;
    Fed fed = Feed(ahead, 24, 20.0, 40.0);
    Check("frames that take exactly half of the refresh period call for it", fed.needed == 1);
    CDVAhead film24;
    Feed(film24, 24, 30.0, 1000.0 / 23.976);
    Check("found at 23.976 Hz: wanted at 24 Hz too, not at 25 Hz",
          film24.Wanted(Mode::NEEDED, 1000.0 / 24.0) && !film24.Wanted(Mode::NEEDED, 1000.0 / 25.0));
    fed = Feed(film24, 24, 30.0, 1000.0 / 24.0);
    Check("... and frames at 24 Hz go on with it, without telling of it again", fed.needed == 0 && fed.notNeeded == 0 &&
                                                                                 film24.Wanted(Mode::NEEDED, 1000.0 / 24.0));
  }
  {
    CDVAhead ahead;
    Check("a reason that does not pass gives it up at once, told once",
          ahead.Failed(true) && !ahead.Wanted(Mode::ALWAYS, film) && ahead.Off() && !ahead.Failed(true) &&
              !ahead.Ended() && !ahead.Wanted(Mode::ALWAYS, film));
  }
  // ---- Hades: frames presented the way that waits that miss their refresh
  {
    CDVAhead ahead;
    Fed fed = Runs(ahead, 240, Spread(3), film);
    Check("a run of 240 with 3 that missed their refresh does not call for it alone",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Runs(ahead, 240, Spread(3), film);
    Check("a second such run does, told once, and the GPU time was never told",
          fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film) && MissesCall(ahead, film));
    Check("... with the figures of the two runs for the log", MissedWere(ahead, 3, 3));
    fed = Runs(ahead, 240 * 6, Spread(9), film);
    Check("more of them tell nothing more", fed.needed == 0 && fed.notNeeded == 0);
    // an average of light frames does not end it: they were light when they missed their refresh
    fed = Feed(ahead, 24 * 60, 8.0, film);
    Check("a minute of GPU times of 8 ms of 41.7 does not end it, and tells nothing",
          fed.needed == 0 && fed.notNeeded == 0 && ahead.Wanted(Mode::NEEDED, film));
    Check("... at that refresh rate only", !ahead.Wanted(Mode::NEEDED, sixty));
    ahead.Presented();
    Check("it is kept from one native output to the next", !ahead.Ended() && ahead.Wanted(Mode::NEEDED, film));
  }
  {
    CDVAhead ahead;
    Fed fed = Runs(ahead, 240 * 30, Spread(2), film);
    Check("runs of 240 with 2 that missed their refresh never call for it (5 minutes)",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Runs(ahead, 240, Spread(3), film);
    fed = Runs(ahead, 240, {}, film);
    fed = Runs(ahead, 240, {}, film);
    fed = Runs(ahead, 240, Spread(3), film);
    Check("two runs that count, three runs apart, do not either", fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Runs(ahead, 240, {}, film);
    fed = Runs(ahead, 240, Spread(4), film);
    Check("... two in three do", fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film));
  }
  {
    // what is set aside
    CDVAhead ahead;
    Runs(ahead, 240, Spread(3), film);
    ahead.Seeked();
    // 2 s of film: 48 frames, all of them late, count for nothing
    std::vector<unsigned int> first48;
    for (unsigned int i = 0; i < 48; ++i)
      first48.push_back(i);
    Fed fed = Runs(ahead, 48, first48, film);
    fed = Runs(ahead, 240, {}, film);
    Check("after a seek, 2 s of frames that all missed their refresh count for nothing",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Runs(ahead, 240, Spread(3), film);
    Check("... the runs after it count, and with the one before the seek call for it",
          fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film));
  }
  {
    CDVAhead ahead;
    // GUI elements came and went: the first second of frames without them after that is set aside,
    // and the run goes on
    Runs(ahead, 200, {10, 20}, film);
    ahead.Changed();
    std::vector<unsigned int> first24;
    for (unsigned int i = 0; i < 24; ++i)
      first24.push_back(i);
    Fed fed = Runs(ahead, 24, first24, film);
    fed = Runs(ahead, 40, {30}, film); // the run of 240 ends here, with 3
    Check("after GUI elements, 1 s of late frames counts for nothing; the run goes on and counts",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = Runs(ahead, 240, Spread(3), film);
    Check("... and with the next one calls for it", fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film));
  }
  {
    // both reasons: the average that ends the one of the GPU time does not end it while misses call for it
    CDVAhead ahead;
    Fed fed = Feed(ahead, 24, 30.0, film);
    Check("the GPU time calls for it first", fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film));
    fed = Runs(ahead, 240 * 3, Spread(9), film);
    Check("frames presented the way that waits while it is called for tell nothing", fed.needed == 0);
    fed = Feed(ahead, 24, 8.0, film);
    Check("light frames end what the GPU time called for, and tell it", fed.notNeeded == 1 &&
                                                                          !ahead.Wanted(Mode::NEEDED, film));
    Runs(ahead, 240, Spread(3), film);
    fed = Runs(ahead, 240, Spread(3), film);
    Check("then misses call for it", fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film));
    fed = Feed(ahead, 24, 30.0, film);
    Check("... and a heavy average says nothing more", fed.needed == 0 && fed.notNeeded == 0);
    fed = Feed(ahead, 24, 8.0, film);
    Check("... nor a light one: nothing ends while the misses call for it",
          fed.needed == 0 && fed.notNeeded == 0 && ahead.Wanted(Mode::NEEDED, film));
  }
  {
    // refresh rates and the rest
    CDVAhead ahead;
    Runs(ahead, 240, Spread(3), film);
    Fed fed = Runs(ahead, 240, Spread(3), sixty);
    Check("runs at two refresh rates do not count together", fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film) &&
                                                                  !ahead.Wanted(Mode::NEEDED, sixty));
    fed = Runs(ahead, 240, Spread(3), sixty);
    Check("two runs at 59.94 Hz call for it there, not at 23.976 Hz",
          fed.needed == 1 && ahead.Wanted(Mode::NEEDED, sixty) && !ahead.Wanted(Mode::NEEDED, film));
    Check("no refresh period: nothing", Waited(ahead, true, 0.0) == Change::NONE);
    Check("it is never wanted where frames ahead are turned off", !ahead.Wanted(Mode::NEVER, sixty));
    ahead.Failed();
    ahead.Failed();
    ahead.Failed();
    Check("three failures give it up for the output all the same", ahead.Off() && !ahead.Wanted(Mode::NEEDED, sixty));
    ahead.Ended();
    Check("... and the next output has it again", ahead.Wanted(Mode::NEEDED, sixty));
  }
  {
    // a run half counted does not go on into the next output
    CDVAhead ahead;
    Runs(ahead, 240, Spread(3), film);
    Runs(ahead, 200, {1, 2, 3}, film);
    ahead.Ended();
    Fed fed = Runs(ahead, 40, {}, film);
    fed = Runs(ahead, 240, Spread(3), film);
    Check("the runs of an output that ended do not go on into the next one",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
  }
  // ---- Hades: a GPU that cannot keep up at all: QUICK_LATE of QUICK_WINDOW frames late in QUICK_RUNS runs in a row,
  // past the first START_ASIDE_MS of an output, call for frames ahead at once (QuickRuns(), the GT 1030)
  {
    const unsigned int aside = static_cast<unsigned int>(CDVAhead::START_ASIDE_MS / film) + 1;
    const unsigned int frames = aside + CDVAhead::QUICK_RUNS * CDVAhead::QUICK_WINDOW;
    std::vector<unsigned int> late, atStart;
    for (unsigned int r = 0; r < CDVAhead::QUICK_RUNS; ++r)
      for (unsigned int k = 0; k < CDVAhead::QUICK_LATE; ++k)
      {
        late.push_back(aside + r * CDVAhead::QUICK_WINDOW + k * 4);
        atStart.push_back(r * CDVAhead::QUICK_WINDOW + k * 4);
      }
    CDVAhead quick;
    Fed fed = Runs(quick, frames, late, film);
    Check("quick: QUICK_RUNS runs of QUICK_WINDOW frames with QUICK_LATE late each call for it at once, told as such",
          fed.needed == 1 && quick.QuickRuns() && quick.Wanted(Mode::NEEDED, film));
    CDVAhead fewer;
    late.pop_back();
    fed = Runs(fewer, frames, late, film);
    Check("quick: ... one late frame fewer in the last run does not", fed.needed == 0 && !fewer.QuickRuns());
    CDVAhead early;
    fed = Runs(early, frames - aside, atStart, film);
    Check("quick: ... nor the same runs in the first START_ASIDE_MS of an output", fed.needed == 0 && !early.QuickRuns());
  }
  // ---- Hades: misses all along, each with a frame over a period of GPU time (SustainedRuns(), issue #4)
  {
    CDVAhead ahead;
    const double over = 45.0; // (a frame over the 41.7 ms of a film refresh)
    Fed fed{};
    for (int r = 0; r < 6; ++r)
    {
      const Fed f = TimedRuns(ahead, 240, {100}, {100}, 8.0, over, film);
      fed.needed += f.needed;
    }
    Check("six runs of 240, each with a frame late and a frame over a period, do not call for it",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    fed = TimedRuns(ahead, 240, {100}, {100}, 8.0, over, film);
    Check("the seventh does, told once, as sustained misses (7 runs)",
          fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film) && MissesCall(ahead, film) && Sustained(ahead, 7));
    fed = TimedRuns(ahead, 240 * 10, Spread(1), {7}, 8.0, over, film);
    Check("... more of them tell nothing more", fed.needed == 0 && fed.notNeeded == 0);
    ahead.Presented();
    Check("... and it is kept into the next native output, at that rate", !ahead.Ended() &&
              ahead.Wanted(Mode::NEEDED, film) && !ahead.Wanted(Mode::NEEDED, sixty));
  }
  {
    // the RTX 4080 SUPER: frames late now and then, without a frame over a period of GPU time
    CDVAhead ahead;
    Fed fed{};
    for (int r = 0; r < 300; ++r)
    {
      const Fed f = TimedRuns(ahead, 240, {50}, {}, 9.0, 0.0, film);
      fed.needed += f.needed;
    }
    Check("300 runs, each with a frame late and none over a period of GPU time, never call for it",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    // frames over a period, none late
    for (int r = 0; r < 60; ++r)
    {
      const Fed f = TimedRuns(ahead, 240, {}, {10, 20}, 9.0, 60.0, film);
      fed.needed += f.needed;
    }
    Check("60 runs with frames over a period and none late never call for it",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    // late and over in different runs: not the same run
    for (int r = 0; r < 60; ++r)
    {
      const Fed f = TimedRuns(ahead, 240, r % 2 ? std::vector<unsigned int>{30} : std::vector<unsigned int>{},
                              r % 2 ? std::vector<unsigned int>{} : std::vector<unsigned int>{30}, 9.0, 60.0, film);
      fed.needed += f.needed;
    }
    Check("late frames and frames over a period in alternate runs never call for it",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
  }
  {
    // marked runs too far apart: five in every 30
    CDVAhead ahead;
    Fed fed{};
    for (int r = 0; r < 300; ++r)
    {
      const bool mark = r % 5 == 0;
      const Fed f = TimedRuns(ahead, 240, mark ? std::vector<unsigned int>{90} : std::vector<unsigned int>{},
                              mark ? std::vector<unsigned int>{90} : std::vector<unsigned int>{}, 9.0, 50.0, film);
      fed.needed += f.needed;
    }
    Check("a marked run in every five (six in 30) never calls for it", fed.needed == 0 &&
                                                                               !ahead.Wanted(Mode::NEEDED, film));
    // one more in the window: a marked run in every five (six in 30) does
    for (int r = 0; r < 30; ++r)
    {
      const bool mark = r % 4 == 0;
      const Fed f = TimedRuns(ahead, 240, mark ? std::vector<unsigned int>{90} : std::vector<unsigned int>{},
                              mark ? std::vector<unsigned int>{90} : std::vector<unsigned int>{}, 9.0, 50.0, film);
      fed.needed += f.needed;
    }
    Check("... a marked run in every four (seven or eight in 30) does", fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film));
  }
  {
    // what ends the count: a refresh rate, the end of an output; a seek keeps it
    CDVAhead ahead;
    for (int r = 0; r < 6; ++r)
      TimedRuns(ahead, 240, {100}, {100}, 8.0, 45.0, film);
    ahead.Seeked();
    TimedRuns(ahead, 48, {}, {}, 8.0, 0.0, film); // (the 2 s set aside)
    Fed fed = TimedRuns(ahead, 240, {100}, {100}, 8.0, 45.0, film);
    Check("a seek keeps the marked runs: six before it and one after call for it",
          fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film));
    CDVAhead b;
    for (int r = 0; r < 6; ++r)
      TimedRuns(b, 240, {100}, {100}, 8.0, 45.0, film);
    b.Ended();
    fed = TimedRuns(b, 240, {100}, {100}, 8.0, 45.0, film);
    Check("the end of an output forgets them: six, the end, one: not called for",
          fed.needed == 0 && !b.Wanted(Mode::NEEDED, film));
    CDVAhead c;
    for (int r = 0; r < 6; ++r)
      TimedRuns(c, 240, {100}, {100}, 8.0, 45.0, film);
    TimedRuns(c, 240, {100}, {100}, 8.0, 45.0 * 16.7 / 41.7, sixty);
    fed = TimedRuns(c, 240, {100}, {100}, 8.0, 45.0, film);
    Check("another refresh rate in between forgets them", fed.needed == 0 && !c.Wanted(Mode::NEEDED, film));
    // the frames over a period in the time set aside after GUI elements went count for nothing
    CDVAhead d;
    for (int r = 0; r < 6; ++r)
      TimedRuns(d, 240, {100}, {100}, 8.0, 45.0, film);
    d.Changed();
    fed = TimedRuns(d, 264, {5}, {5}, 8.0, 45.0, film); // (frame 5 is in the first second: set aside; the run ends at 264)
    Check("a late frame over a period in the second set aside after GUI elements does not count",
          fed.needed == 0 && !d.Wanted(Mode::NEEDED, film));
  }
  {
    // the rule of MISS_LATE comes first, and says so
    CDVAhead ahead;
    TimedRuns(ahead, 240, Spread(3), Spread(3), 8.0, 45.0, film);
    const Fed fed = TimedRuns(ahead, 240, Spread(3), Spread(3), 8.0, 45.0, film);
    Check("two runs with 3 late call for it by MISS_LATE, not as sustained misses",
          fed.needed == 1 && ahead.Wanted(Mode::NEEDED, film) && !SustainedSaid(ahead) && MissedWere(ahead, 3, 3));
  }
  {
    CDVAhead a;
    ReturnStart(a);
    Check("draining the queue does not count as a missed refresh",
          !ReturnRun(a, 5, true) && !a.Wanted(Mode::NEEDED, 40.0));
    ReturnRun(a, 18, false);
    Check("the sixth miss within 24 waiting frames asks for a retry immediately",
          ReturnFrame(a, true) && a.Wanted(Mode::NEEDED, 40.0) && !a.Needed(40.0) &&
              !a.Wanted(Mode::NEVER, 40.0) && !a.Wanted(Mode::NEEDED, film));
    ReturnRun(a, 239, false, true);
    Check("the 239th picture is still ahead", a.Wanted(Mode::NEEDED, 40.0));
    ReturnFrame(a, false, true);
    Check("the 240th picture completes the retry without a lasting need",
          !a.Wanted(Mode::NEEDED, 40.0) && !MissesCall(a, 40.0));
    ReturnFrame(a, false, false, true, true);
    Check("a new burst after a retry qualifies immediately",
          ReturnRun(a, 6, true) == 1 && a.Wanted(Mode::NEEDED, 40.0));
    ReturnFrame(a, false, true, false);
    Check("an unrelated overlay ends a retry", !a.Wanted(Mode::NEEDED, 40.0));
  }
  {
    CDVAhead a, b, c, d, e;
    Check("no retry without an actual presentation ahead", !ReturnRun(a, 12, true));
    ReturnStart(a);
    ReturnRun(a, 7, false);
    ReturnFrame(a, true);
    ReturnRun(a, 18, false);
    ReturnRun(a, 5, true);
    Check("a full rolling window qualifies even across a fixed block boundary",
          a.Wanted(Mode::NEEDED, 40.0));
    ReturnStart(b);
    ReturnFrame(b, true);
    ReturnRun(b, 19, false);
    Check("six misses spread over 25 frames are too few", !ReturnRun(b, 5, true));
    ReturnStart(c);
    ReturnRun(c, 234, false);
    Check("a burst ending on the last eligible frame qualifies", ReturnRun(c, 6, true) == 1);
    ReturnStart(d);
    ReturnRun(d, 235, false);
    Check("a burst ending one frame later does not", !ReturnRun(d, 6, true));
    ReturnStart(e);
    ReturnRun(e, 5, true);
    ReturnFrame(e, true, false, false);
    Check("a menu breaks the burst", !ReturnRun(e, 6, true));
  }
  {
    CDVAhead seek, title, rate, driver, failed, active;
    ReturnStart(seek);
    ReturnRun(seek, 6, true);
    seek.Seeked();
    Check("a seek clears the retry and its evidence",
          !seek.Wanted(Mode::NEEDED, 40.0) && !ReturnRun(seek, 6, true));
    ReturnStart(title);
    ReturnRun(title, 6, true);
    title.Ended();
    Check("a retry does not carry into a new title", !title.Wanted(Mode::NEEDED, 40.0));
    ReturnStart(rate);
    ReturnRun(rate, 5, true);
    ReturnFrame(rate, true, false, true, false, film);
    Check("a different refresh period breaks the burst", !ReturnRun(rate, 6, true));
    driver.SetMissesOnly(true);
    ReturnStart(driver);
    Check("the driver restricted to ordinary misses cannot use the new rule",
          !ReturnRun(driver, 6, true) && !driver.Wanted(Mode::NEEDED, 40.0));
    ReturnStart(failed);
    ReturnRun(failed, 6, true);
    Check("a driver failure overrides the retry",
          failed.Failed(true) && !failed.Wanted(Mode::NEEDED, 40.0));
    ReturnStart(active);
    ReturnRun(active, 6, true);
    const auto heavy = Feed(active, 24, 22.0, 40.0);
    ReturnRun(active, 240, false, true);
    Check("a sustained need takes over without a second request",
          !heavy.needed && active.Needed(40.0) && active.Wanted(Mode::NEEDED, 40.0));
    Check("normal release still works", Feed(active, 24, 9.0, 40.0).notNeeded == 1);
  }

  // ---- Hades: frames with something drawn over the picture
  {
    // a UHD Graphics 630 with a profile 7 film: 14.5 ms, and 36.1 with the controls over it, every
    // such frame a refresh late while they were presented the way that waits
    if constexpr (requires { CDVAhead{}.OverLikely(); })
    {
      CDVAhead uhd630;
      Feed(uhd630, 240, 14.5, film);
      uhd630.Changed();
      Check("over: a film of 14.5 ms: called for before the controls come, and no frame of theirs calls again",
            uhd630.OverLikely() && uhd630.Wanted(Mode::NEEDED, film) && OverRun(uhd630, 24, true, film) == 0);
    }
    // (a film whose frames take less than a quarter of the refresh says nothing before: 9 ms)
    CDVAhead ahead;
    Feed(ahead, 240, 9.0, film);
    ahead.Changed();
    Check("over: five late frames with the controls over the picture call for nothing",
          OverRun(ahead, 5, true, film) == 0 && !ahead.Wanted(Mode::NEEDED, film));
    Check("over: the sixth does, a quarter of a second of film after they came",
          OverRun(ahead, 1, true, film) == 1 && ahead.Wanted(Mode::NEEDED, film));
    Fed fed = FeedOver(ahead, 72, 36.1, film);
    Check("over: ... and the averages after it tell nothing again", fed.needed == 0 && fed.notNeeded == 0);
    ahead.Changed();
    fed = Feed(ahead, 24 * 60, 9.0, film);
    Check("over: a minute of light frames without the controls does not end it",
          fed.notNeeded == 0 && ahead.Wanted(Mode::NEEDED, film));
    ahead.Presented();
    ahead.Ended();
    Check("over: ... nor does the end of the video, so that the next one has it when they come",
          ahead.Wanted(Mode::NEEDED, film) && !ahead.Wanted(Mode::NEEDED, sixty));
    ahead.Changed();
    fed = FeedOver(ahead, 24, 9.0, film);
    Check("over: a light average of the first second with them says nothing", fed.notNeeded == 0);
    fed = FeedOver(ahead, 24, 9.0, film);
    Check("over: light frames with something over the picture end it, told once",
          fed.notNeeded == 1 && !ahead.Wanted(Mode::NEEDED, film));
    OverRun(ahead, 6, true, film);
    fed = FeedOver(ahead, 240, 9.0, film);
    Check("over: ... but not where they were late again, light as they are",
          fed.notNeeded == 0 && ahead.Wanted(Mode::NEEDED, film));
  }
  {
    // by the average alone: no frame was presented the way that waits
    CDVAhead ahead;
    Fed fed = FeedOver(ahead, 24, 30.0, film);
    ahead.Changed();
    const Fed after = Feed(ahead, 240, 12.0, film);
    Check("over: an average of heavy frames with something over the picture is kept too",
          fed.needed == 1 && after.notNeeded == 0 && ahead.Wanted(Mode::NEEDED, film));
    // the second in which the GUI came, of a GPU that keeps up with it (an RTX 4080 Laptop GPU)
    CDVAhead first;
    first.Changed();
    fed = FeedOver(first, 24, 45.0, film);
    first.Changed();
    const Fed gone = Feed(first, 48, 9.0, film);
    Check("over: ... not one of the second in which it came, which ends with the frames after it",
          fed.needed == 1 && gone.notNeeded == 1 && !first.Wanted(Mode::NEEDED, film));
  }
  {
    CDVAhead spread, broken, seek, rate;
    OverRun(spread, 1, true, film);
    OverRun(spread, 19, false, film);
    Check("over: six late frames spread over 25 are too few", OverRun(spread, 5, true, film) == 0);
    OverRun(broken, 5, true, film);
    OverRun(broken, 1, true, film, false);
    Check("over: frames before one with nothing over it do not count", OverRun(broken, 5, true, film) == 0);
    OverRun(seek, 5, true, film);
    seek.Seeked();
    Check("over: nor do those before a seek", OverRun(seek, 5, true, film) == 0);
    OverRun(rate, 5, true, film);
    Check("over: nor those of another refresh rate", OverRun(rate, 5, true, sixty) == 0);
  }
  {
    // nvidia-drm: only refreshes missed call for it, and twice as many of them
    CDVAhead ahead;
    ahead.SetMissesOnly(true);
    Fed fed = FeedOver(ahead, 240, 40.0, film);
    Check("over, misses only: heavy frames that come in time call for nothing",
          fed.needed == 0 && !ahead.Wanted(Mode::NEEDED, film));
    Check("over, misses only: eleven late frames of 48 are too few", OverRun(ahead, 11, true, film) == 0);
    Check("over, misses only: the twelfth calls for it",
          OverRun(ahead, 1, true, film) == 1 && ahead.Wanted(Mode::NEEDED, film));
    fed = FeedOver(ahead, 240, 9.0, film);
    Check("over, misses only: an average does not end what refreshes missed called for",
          fed.notNeeded == 0 && ahead.Wanted(Mode::NEEDED, film));
  }

  if (argc > 1)
    ReplayFiles(argc - 1, argv + 1);
  std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
  return failures != 0;
}
