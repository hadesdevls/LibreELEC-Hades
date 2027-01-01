// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// clock_align_test.cpp: the player's clock started in step with the refreshes of the output (3.0.1:
// xbmc/cores/VideoPlayer/VideoRenderers/ClockAlign.h, xbmc/windowing/gbm/RefreshGrid.h of the Kodi tree), played with the
// samples of the render manager (VsyncPhase.h) and the rule of CDVDClock::ErrorAdjust() over starts, seeks and pauses at
// any point between two refreshes: no picture is lost, the sound stays where it was placed, and the clock is never set back
// by a whole period. The same starts without it lose pictures, so the simulation tells the two apart. And, in the source,
// where the player and the output take it. Prints a line per failed check and PASSED or FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/ClockAlign.h"
#include "cores/VideoPlayer/VideoRenderers/VsyncPhase.h"
#include "windowing/gbm/RefreshGrid.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using KODI::RENDERQUEUE::ClockBackBy;
using KODI::RENDERQUEUE::CVsyncPhase;
using KODI::WINDOWING::GBM::CRefreshGrid;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

// A video that plays: refreshes every period from 0, its clock and its sound (microseconds)
struct Play
{
  double period, frame, latency;
  double clockAt0 = 0; // the clock is clockAt0 + time
  double soundAt0 = 0; // ... and what is heard is of soundAt0 + time (a bitstream: never resampled)
  double vsync = 0;
  double at = 0; // ... the refreshes are this long after 0
  double offset = 0;
  int jumps = 0;
  CVsyncPhase phase{};

  double Clock(double t) const { return clockAt0 + t; }
  void Run(double from, double seconds)
  {
    for (double r = std::ceil((from - at) / period) * period + at; r < from + seconds * 1e6; r += period)
    {
      const double t = r + 700.0; // the pass after the flip
      const double due = Clock(t) + latency;
      const double next = std::ceil((due - period / 2) / frame) * frame;
      double mean = 0;
      if (phase.Add(std::fmod(due - next, period), period, mean))
      {
        offset = mean;
        vsync = -mean;
      }
      // CDVDClock::ErrorAdjust(): what is heard against the clock that the sound follows
      // (8 ms either way: the times of a TrueHD stream wander by as much, Dune on an RTX 4080 SUPER)
      const double error = soundAt0 + t - (Clock(t) + vsync) + 8000 * std::sin(t / 700000);
      const double move = vsync == 0 ? 0 : error > 20000 ? frame : error < -27000 ? -frame : 0;
      if (move != 0)
      {
        ++jumps;
        clockAt0 += move;
      }
    }
  }
};

static std::string source(const char* file)
{
  std::ifstream in(std::string(KODI_TREE) + "/xbmc/" + file);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

int main()
{
  struct Rate
  {
    double fps, hz;
  };
  const Rate rates[] = {{24000.0 / 1001, 24000.0 / 1001}, {24, 24},     {25, 50}, {30000.0 / 1001, 60000.0 / 1001},
                        {24000.0 / 1001, 120000.0 / 1001}, {50, 50}, {60, 60}};
  int jumpsWithout = 0;
  double worstWithout = 0;
  for (const Rate& rate : rates)
    for (const double latencyMs : {0.0, 125.1, 41.0, -35.0})
      for (int i = 0; i < 40; ++i)
      {
        const std::string at = std::to_string(rate.fps) + " fps at " + std::to_string(rate.hz) + " Hz, latency " +
                               std::to_string(latencyMs) + ", start " + std::to_string(i);
        const double period = 1e6 / rate.hz, frame = 1e6 / rate.fps;
        const double latency = latencyMs * 1000;
        const double now = 7 * period + (i + 0.5) / 40 * period; // between two refreshes
        const double clock = -90000.0; // the sound that the output holds plays first
        const double back = ClockBackBy(clock, now - 7 * period, latency, 0.0, 0.0, period);
        expect(back >= 0 && back < period, at + ": back by less than a period: " + std::to_string(back));

        Play play{period, frame, latency};
        play.clockAt0 = play.soundAt0 = clock - back - now;
        expect(ClockBackBy(clock - back, now - 7 * period, latency, 0.0, 0.0, period) < 1,
               at + ": a clock in step is left as it is");
        expect(back == 0 || ClockBackBy(clock - back - 500, now - 7 * period, latency, 0.0, 0.0, period) == 0,
               at + ": one a little short of it is not set back a whole period");
        play.Run(now, 5);
        expect(std::abs(play.offset) < 2500, at + ": the offset found is next to nothing: " + std::to_string(play.offset));
        expect(play.jumps == 0, at + ": no picture is lost");

        // a pause, at any point; what is heard stops with the clock
        const double paused = now + 5e6 + i * 1234.0;
        const double stood = play.Clock(paused);
        const double resumed = paused + 3.3 * period + i * 777.0;
        const double last = std::floor(resumed / period) * period;
        const double before = play.offset;
        const double again = ClockBackBy(stood, resumed - last, latency, 5 * frame, before, period);
        play.clockAt0 = play.soundAt0 = stood - again - resumed;
        play.Run(resumed, 5);
        expect(std::abs(play.offset - before) < 2500,
               at + ": after a pause the offset is the one before it: " + std::to_string(play.offset - before));
        expect(play.jumps == 0, at + ": no picture is lost after a pause");

        // the display changes to a mode of the same rate that refreshes at other moments (native Dolby Vision begins), the
        // clock standing meanwhile: in step again with those, or up to half a refresh off for the whole film
        const double other = i * period / 40;
        const double held = play.Clock(resumed + 5e6);
        const double up = resumed + 5.5e6;
        const double seen = std::floor((up - other) / period) * period + other;
        const double anew = ClockBackBy(held, up - seen, latency, 5 * frame, 0.0, period);
        play.at = other;
        play.phase.Reset();
        play.vsync = 0;
        play.clockAt0 = play.soundAt0 = held - anew - up;
        play.Run(up, 5);
        expect(std::abs(play.offset) < 2500 && play.jumps == 0,
               at + ": in step after a change of mode: " + std::to_string(play.offset));

        // and as Kodi starts
        Play kodi{period, frame, latency};
        kodi.clockAt0 = kodi.soundAt0 = clock - now;
        kodi.Run(now, 5);
        // ... and a pause of a video that started so: the offset that its sound follows is kept
        if (kodi.jumps == 0)
        {
          const double was = kodi.offset;
          kodi.clockAt0 = kodi.soundAt0 =
              kodi.Clock(paused) - ClockBackBy(kodi.Clock(paused), resumed - last, latency, 0.0, was, period) - resumed;
          kodi.phase.Reset();
          kodi.Run(resumed, 2);
          const double moved = kodi.offset - was;
          expect(std::abs(moved - period * std::round(moved / period)) < 2500,
                 at + ": a pause keeps the offset of a clock that was not in step: " + std::to_string(moved));
        }
        jumpsWithout += kodi.jumps;
        worstWithout = std::max(worstWithout, std::abs(kodi.offset));
      }
  expect(jumpsWithout > 100, "without it, pictures are lost: " + std::to_string(jumpsWithout));
  expect(worstWithout > 15000, "without it, starts are off by most of half a period: " + std::to_string(worstWithout));

  expect(ClockBackBy(1, 1, 1, 1, 0, 0) == 0, "no period: left as it is");
  expect(ClockBackBy(NAN, 1, 1, 1, 0, 41000) == 0, "no time: left as it is");

  {
    CRefreshGrid grid;
    expect(!grid.Last(5), "nothing known at first");
    grid.Refreshed(1000, 41);
    grid.Refreshed(900, 41);
    expect(grid.Last(2000) && grid.Last(2000)->ns == 1000, "the fence of an older flip read late changes nothing");
    grid.Refreshed(990, 41);
    expect(grid.Last(2000)->ns == 990, "the same refresh, by its own time");
    grid.Refreshed(1000, 41);
    grid.Refreshed(0, 41);
    grid.Refreshed(1500, 0);
    expect(grid.Last(2000) && grid.Last(2000)->ns == 1000, "a time not known, or no mode: nothing told");
    expect(!grid.Last(1000 + CRefreshGrid::MAX_AGE + 1), "too long ago to count on");
    expect(!grid.Last(500), "nothing of what is to come");
    grid.Refreshed(950, 20);
    expect(grid.Last(2000) && grid.Last(2000)->period == 20, "another mode");
    grid.Lost();
    expect(!grid.Last(2000), "a change of mode: nothing before it counts");
  }

  // where it is taken
  {
    const std::string vp = source("cores/VideoPlayer/VideoPlayer.cpp");
    const size_t align = vp.find("m_renderManager.AlignClock(clock, m_CurrentVideo.starttime, true)");
    const size_t set = vp.find("      m_clock.Discontinuity(clock);\n      m_CurrentAudio.syncState");
    const size_t told = vp.find("CDVDMsg::GENERAL_RESYNC, clock)", set);
    expect(align != std::string::npos && set != std::string::npos && told != std::string::npos && align < set &&
               vp.find("clock -= *back;", align) < set,
           "VideoPlayer.cpp: the clock is put in step before it is set and told to the players");
    expect(vp.find("      AlignResume(speed); // (Hades)\n      m_clock.SetSpeed(speed);\n") != std::string::npos &&
               vp.find("    AlignResume(m_playSpeed); // (Hades)\n    m_clock.SetSpeed(m_playSpeed);\n") !=
                   std::string::npos,
           "VideoPlayer.cpp: a pause and a wait for data end in step");
    expect(vp.find("      m_clockAligned = true;", told) < vp.find("      SetCaching(CACHESTATE_DONE);\n      m_clockAligned = false;", told) &&
               vp.find("  if (m_clockAligned || speed != DVD_PLAYSPEED_NORMAL") != std::string::npos,
           "VideoPlayer.cpp: a start is put in step once, not again after the players were told");
    const size_t reset = vp.find("void CVideoPlayer::OnResetDisplay()");
    const size_t anew = vp.find("m_renderManager.AlignClock(m_clock.GetClock(), pts, true)", reset);
    const size_t back = vp.find("      m_clock.Advance(-*back);", anew);
    const size_t live = vp.find("      m_alignedPts = DVD_NOPTS_VALUE;\n      if (m_playSpeed == DVD_PLAYSPEED_NORMAL && !m_pInputStream->IsRealtime()");
    expect(reset != std::string::npos && anew != std::string::npos && back < vp.find("  m_clock.Pause(false);", reset) &&
               live != std::string::npos && vp.find("        m_alignedPts = m_CurrentVideo.starttime;", live) < align,
           "VideoPlayer.cpp: a change of mode after the start puts the clock in step with the new one, before it runs");
    const std::string ws = source("windowing/gbm/WinSystemGbmGLESContext.cpp");
    expect(ws.find("    NoteRefresh();\n#endif\n    CWinSystemGbm::OnResetDisplay();") != std::string::npos,
           "WinSystemGbmGLESContext.cpp: ... with a refresh of that mode known");
    const std::string rm = source("cores/VideoPlayer/VideoRenderers/RenderManager.cpp");
    const size_t fn = rm.find("CRenderManager::AlignClock(");
    expect(fn != std::string::npos && rm.find("std::unique_lock lock(m_presentlock);", fn) < rm.find("ClockBackBy(", fn),
           "RenderManager.cpp: under the lock of the pictures");
    const std::string drm = source("windowing/gbm/drm/DRMAtomic.cpp");
    const size_t note = drm.find("void CDRMAtomic::NoteRefresh(");
    expect(note != std::string::npos &&
               drm.find("DRM_MODE_ATOMIC_ALLOW_MODESET)\n    m_refreshGrid.Lost();", note) != std::string::npos,
           "DRMAtomic.cpp: a change of mode forgets the refreshes before it");
  }
  std::printf("starts of Kodi in the same places: %d moves of a whole picture, up to %.1f ms off\n", jumpsWithout,
              worstWithout / 1000);
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
