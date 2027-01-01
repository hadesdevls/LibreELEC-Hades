// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// choice_time_test.cpp: a picture is chosen by its refresh, and not by when in it the render manager is asked (3.1:
// xbmc/cores/VideoPlayer/VideoRenderers/ChoiceTime.h of the Kodi tree). Videos of whole and of broken rates are played with
// the samples of the render manager (VsyncPhase.h) and its rule for the choice, on a computer that is asked a little after
// each refresh and now and then much later: each picture stays the refreshes it has to. The same choices without it do not,
// so the simulation tells the two apart. And, in the source, where it is taken. Prints a line per failed check and PASSED or
// FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/ChoiceTime.h"
#include "cores/VideoPlayer/VideoRenderers/VsyncPhase.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using KODI::RENDERQUEUE::CChoiceTime;
using KODI::RENDERQUEUE::CVsyncPhase;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

static std::string source(const char* file)
{
  std::ifstream in(std::string(KODI_TREE) + "/xbmc/" + file);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

struct Seen
{
  int uneven = 0; // pictures that stay other refreshes than the rate says
  int lost = 0; // ... or that are not shown at all
  double meanMs = 0; // when a picture goes out against the time of its sound, on average
};

// Pictures every frame, refreshes every period; the pass after each refresh asks `usual` after it, `wander` more or less,
// and in one of twenty `behind` later. Whether the pictures come a whole number of refreshes apart, the clock sync is on.
static Seen Play(double period, double frame, double start, double usual, double wander, double behind, bool taken)
{
  std::mt19937 random(7);
  std::uniform_real_distribution<double> some(0, 1);
  const double ratio = frame / period;
  const bool sync = std::abs(ratio - std::round(ratio)) < 0.01;
  CChoiceTime choice;
  CVsyncPhase phase;
  double offset = 0;
  std::vector<int> held;
  long shown = -1;
  Seen seen;
  int counted = 0;
  const int from = 200;
  for (int i = 1; i < 6000; ++i)
  {
    const double refresh = i * period;
    const double t = refresh + usual + wander * (some(random) - 0.5) + (some(random) < 0.05 ? behind : 0);
    // (the refresh known is the one before now and then: the time of a flip is read when its fence is)
    const double known = refresh <= t && some(random) < 0.9 ? refresh : refresh - period;
    const double late = taken ? choice.Late(t - known, period) : 0.0;
    double due = t - late + start;
    const double next = (shown + 1) * frame;
    double mean = 0;
    if (sync && phase.Add(std::fmod(due - next, period), period, mean))
      offset = mean;
    if (sync)
      due += period / 2 - offset;
    if (due >= next)
    {
      const long now = static_cast<long>(std::floor(due / frame));
      if (i > from)
      {
        seen.lost += static_cast<int>(now - shown - 1);
        seen.meanMs += (refresh + start - now * frame) / 1000;
        ++counted;
      }
      shown = now;
      held.push_back(0);
    }
    if (!held.empty())
      ++held.back();
  }
  seen.meanMs /= counted;
  if (held.size() > 2)
  {
    held.pop_back();
    held.erase(held.begin(), held.begin() + static_cast<long>(from / ratio) + 2);
  }
  for (size_t i = 1; i < held.size(); ++i)
    if (sync ? held[i] != static_cast<int>(std::round(ratio)) : held[i] + held[i - 1] != static_cast<int>(std::round(2 * ratio)))
      ++seen.uneven;
  return seen;
}

int main()
{
  {
    CChoiceTime c;
    for (size_t i = 0; i < CChoiceTime::KEPT - 1; ++i)
      expect(c.Late(1000, 20000) == 0, "nothing said before enough choices were made");
    expect(c.Late(1000, 20000) == 0, "on time");
    expect(std::abs(c.Late(12000, 20000) - 11000) < 1, "a choice 11 ms late, of a refresh of 20");
    expect(std::abs(c.Late(72000, 20000) - 11000) < 1, "... since a refresh three before");
    expect(std::abs(c.Late(20900, 20000) + 100) < 1, "a little before the usual moment, by the refresh before");
    expect(std::abs(c.Late(17000, 20000) + 4000) < 1, "... no more than a quarter before");
    expect(std::abs(c.Late(15000, 20000) - 14000) < 1, "... what is sooner is the end of the refresh before");
    const std::string said = c.Finish();
    expect(said.find("3 of 6 choices") == 0 && said.find("(up to 0.70 of one)") != std::string::npos, "what is told: " + said);
    expect(c.Finish().empty(), "told once");
    expect(c.Late(5000, 16667) == 0 && c.Late(9000, 16667) == 0, "another refresh rate: from the start");
    expect(c.Late(-1, 16667) == 0 && c.Late(NAN, 16667) == 0 && c.Late(1, 0) == 0 && c.Late(1, INFINITY) == 0, "no time: nothing");
  }
  {
    CChoiceTime c; // made right at the refresh: some a little before it, some a little after
    double most = 0;
    for (int i = 0; i < 400; ++i)
      most = std::max(most, std::abs(c.Late(i % 3 ? (i % 5) * 60.0 : 20000 - (i % 7) * 60.0, 20000)));
    expect(most < 800, "both sides of the refresh are one moment: " + std::to_string(most));
    for (int i = 0; i < 12; ++i)
      expect(std::abs(c.Late(9000, 20000) - 9000) < 800, "twelve late ones in a row are late all the same");
    for (int i = 0; i < 8; ++i)
      c.Late(9000, 20000);
    expect(std::abs(c.Late(9000, 20000)) < 1, "later from then on: that is the usual moment");
  }
  {
    CChoiceTime c; // anywhere in the refresh
    double most = 0;
    for (int i = 0; i < 400; ++i)
      most = std::max(most, std::abs(c.Late(std::fmod(i * 7919.0, 20000.0), 20000)));
    expect(most == 0, "no usual moment: as it comes: " + std::to_string(most));
  }

  struct Rate
  {
    double fps, hz;
  };
  const Rate rates[] = {{24000.0 / 1001, 24000.0 / 1001}, {25, 50}, {50, 50}, {30000.0 / 1001, 60000.0 / 1001}, {60, 60},
                        {24, 60}, {24000.0 / 1001, 60000.0 / 1001}};
  int unevenWithout = 0;
  for (const Rate& rate : rates)
    for (const double usualMs : {0.0, 0.7, 6.0})
      for (int i = 0; i < 24; ++i)
      {
        const double period = 1e6 / rate.hz, frame = 1e6 / rate.fps;
        const double start = (i + 0.5) / 24 * period, usual = usualMs * 1000;
        const double wander = 0.08 * period, behind = 0.6 * period;
        const std::string at = std::to_string(rate.fps) + " fps at " + std::to_string(rate.hz) + " Hz, " + std::to_string(usualMs) +
                               " ms after the refresh, start " + std::to_string(i);
        const Seen with = Play(period, frame, start, usual, wander, behind, true);
        const Seen without = Play(period, frame, start, usual, wander, behind, false);
        const Seen calm = Play(period, frame, start, usual, 0, 0, false);
        unevenWithout += without.uneven;
        // (a clock whose offset lies right where one refresh ends: either is as near, and the choices may take turns)
        const double edge = std::fmod(start + usual, period / 2);
        const bool turns = std::fmod(frame / period, 1.0) > 0.01 && (edge < wander / 2 || edge > period / 2 - wander / 2);
        if (!turns)
        {
          expect(with.uneven == 0, at + ": every picture stays its refreshes: " + std::to_string(with.uneven));
          expect(with.lost == 0, at + ": none is lost: " + std::to_string(with.lost));
          expect(std::abs(with.meanMs - calm.meanMs) < 0.6 * wander / 1000 + 0.2 ||
                     std::abs(std::abs(with.meanMs - calm.meanMs) - period / 1000) < 0.6 * wander / 1000 + 0.2,
                 at + ": the picture against its sound stays: " + std::to_string(with.meanMs) + " for " + std::to_string(calm.meanMs));
        }
        expect(with.uneven <= without.uneven, at + ": never more uneven than as it comes: " + std::to_string(with.uneven) + " for " +
                                                  std::to_string(without.uneven));
      }
  expect(unevenWithout > 5000, "without it, pictures stay a refresh more or less: " + std::to_string(unevenWithout));
  std::printf("the same choices as they come: %d pictures a refresh longer or shorter\n", unevenWithout);

  // where it is taken
  {
    const std::string rm = source("cores/VideoPlayer/VideoRenderers/RenderManager.cpp");
    const size_t fn = rm.find("void CRenderManager::PrepareNextRender()");
    const size_t late = rm.find("lateNs = m_choiceTime.Late(static_cast<double>(choiceNs - refresh->ns),", fn);
    const size_t clock = rm.find("clockNow - lateNs * m_dvdClock.GetClockSpeed() * DVD_TIME_BASE / 1e9;", fn);
    const size_t due = rm.find("double renderPts = frameOnScreen;", fn);
    expect(fn != std::string::npos && late < clock && clock < due && due != std::string::npos,
           "RenderManager.cpp: the clock counts as it was at the usual moment");
    expect(rm.find("gbmWindow && !m_dvdClock.IsPaused() && speed > 0.0 && speed <= 2.0)", fn) < late,
           "RenderManager.cpp: not while the clock stands, goes back or races");
    expect(rm.find("const int64_t nowNs = choiceNs - static_cast<int64_t>(lateNs);", due) != std::string::npos,
           "RenderManager.cpp: what is measured of the latency counts from the same moment");
    expect(rm.find("late = m_choiceTime.Finish();") != std::string::npos, "RenderManager.cpp: the log says it at the end of a video");
  }
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
