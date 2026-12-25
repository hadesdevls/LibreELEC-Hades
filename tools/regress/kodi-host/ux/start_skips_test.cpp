// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// start_skips_test.cpp: the pictures that the renderer leaves out before the first picture of a video is shown
// (xbmc/cores/VideoPlayer/VideoRenderers/StartSkips.h of the Kodi tree), counted apart from the pictures it skips while
// the video plays: the skip loop of CRenderManager::PrepareNextRender() played over the start of Avatar on the owner's
// RTX 4080 SUPER (1.2.3: the clock ran from the first picture ready, the first frame went out 126 ms later, three
// pictures due at 23.976 Hz; the player information said "skipped 1"), and where RenderManager.cpp takes it (in the
// source). Hades 1.2.3 (av3): the same for a stream set up again while the video plays (Start(true): the owner's Hokum,
// its output switched while it played, "skipped 7"), and each choice that skips pictures while the video plays told in
// kodi.log with what came before it (CSkipsTold: the output showed no new picture for more than a refresh and a half,
// or the pictures came late), ten a video. Prints a line per failed check and PASSED or FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/RenderQueueOrder.h"
#include "cores/VideoPlayer/VideoRenderers/StartSkips.h"
#include "cores/VideoPlayer/VideoRenderers/VsyncPhase.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <deque>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

using KODI::RENDERQUEUE::CSkipsTold;
using KODI::RENDERQUEUE::CStartSkips;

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
// Run the late-picture selection loop from RenderManager.cpp. The previous presentation's
// second buffer has already been retired here. The test only simulates the surrounding queues.
struct Renderer
{
  CStartSkips start;
  int skipped = 0;
  int past = -1;
  int discarded = 0;
  std::string said;
  std::deque<double> queued;
  double period = 1000.0 / 23.976;
  bool onlyCurrent = false;

  void Prepare(double renderPts)
  {
    if (queued.empty() || renderPts < queued.front())
      return;
    struct Frame
    {
      double pts;
    };
    std::vector<Frame> m_Queue;
    std::deque<int> m_queued;
    for (double pts : queued)
    {
      m_queued.push_back(static_cast<int>(m_Queue.size()));
      m_Queue.push_back({pts});
    }
    std::deque<int> m_discard;
    int m_presentsourcePast = -1;
    CStartSkips& m_startSkips = start;
    std::atomic<int> m_QueueSkip{skipped};
    const int m_lateframes = 0;
    const double frametime = period;
    [[maybe_unused]] const bool m_ignoresPastPicture = onlyCurrent;

#include "late_selection.inc"

    expect(skippedBefore == skipped, "skip count before selection");
    expect(!m_queued.empty() && m_queued.front() == idx, "the selected picture stays queued");
    past = m_presentsourcePast;
    discarded = static_cast<int>(m_discard.size());
    skipped = m_QueueSkip;
    const std::string line = m_startSkips.Shown((renderPts - m_Queue[idx].pts) * 1000.0);
    if (!line.empty())
      said = line;
    queued.erase(queued.begin(), queued.begin() + idx + 1);
  }
};

std::string Read(const std::string& path)
{
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
} // namespace

// Simulate a stopped clock, delivery of whole pairs, and a fresh start on the same
// renderer. Use the actual queue, skip and feedback logic for every selection.
namespace history
{
struct CLog
{
  template<class... Args> static void Log(const Args&...) {}
  template<class... Args> static void LogFC(const Args&...) {}
};
constexpr int LOGDEBUG = 0, LOGAVTIMING = 0, LOGERROR = 0, LOGWARNING = 0, LOGINFO = 0;

struct CServiceBroker
{
  static CServiceBroker* GetWinSystem()
  {
    static CServiceBroker service;
    return &service;
  }
  CServiceBroker& GetGfxContext() { return *this; }
  double GetFPS() const { return fps; }
  double GetDisplayLatency() const { return 0; }
  double GetFrameLatencyAdjustment() const { return 0; }
  double fps = 48;
};

struct CRenderManager
{
  struct Clock
  {
    double pts = 0;
    bool paused = false;
    double GetClock() const { return pts; }
    bool IsPaused() const { return paused; }
    double GetClockSpeed() const { return paused ? 0.0 : 1.0; }
    void SetVsyncAdjust(double) {}
  } m_dvdClock;
  struct Phase
  {
    KODI::RENDERQUEUE::CVsyncPhase m_phase;
    bool m_enabled = true;
    double m_syncOffset = 0;
  } m_clockSync;
  struct Picture { double pts; };
  struct Service
  {
    bool VideoBypassesFramebuffer() const { return false; }
    bool Flush(bool save) const { return save; }
    void UpdateRenderBuffers(size_t, size_t, size_t) {}
    void Reset() {}
    void notifyAll() {}
  } m_presentevent, m_activeArea;
  Service* m_pRenderer = &m_presentevent;
  Service* m_playerPort = &m_presentevent;
  void SideDataChosen(int) {}
  void SeekFrameChosen(int) {}
  CStartSkips m_startSkips;
  CSkipsTold m_skipsTold;
  std::mutex m_presentlock;
  std::atomic_bool m_showVideo{true};
  bool m_forceNext = false, m_ignoresPastPicture = true;
  enum {PRESENT_READY, PRESENT_IDLE, PRESENT_FLIP} m_presentstep = PRESENT_READY;
  int m_lateframes = -1, m_presentsource = 0, m_presentsourcePast = -1;
  int m_QueueSize = 6, m_addSerial = 0;
  std::atomic<int> m_QueueSkip{0}, m_discardedThrough{0}, m_videoDelay{0};
  std::atomic<float> m_fps;
  std::atomic<double> m_displayLatency{0.0};
  double m_latencyTweak = 0.0, m_presentpts = 0.0;
  std::deque<int> m_queued, m_discard, m_free;
  Picture m_Queue[6]{};

  void ShowVideo(bool enable);
  void DiscardBuffer();
  bool GetStats(int& lateframes, double& pts, int& queued, int& discard);
  void PrepareNextRender();
  void Flush(bool saveBuffers)
  {
    std::unique_lock lock(m_presentlock);
#include "late_flush.inc"
  }

  explicit CRenderManager(double fps) : m_fps(fps)
  {
    CServiceBroker::GetWinSystem()->fps = fps;
    m_startSkips.Start();
    m_startSkips.Shown(0);
  }

  int Late()
  {
    int late = -1, queued = 0, discard = 0;
    double pts = 0;
    expect(GetStats(late, pts, queued, discard), "read delivery statistics");
    return late;
  }

  double Choose(double clock, std::initializer_list<double> times, bool forced = false)
  {
    std::unique_lock lock(m_presentlock);
    expect(m_queued.empty(), "feed only when the previous queue has drained");
    m_discard.clear();
    int slot = 0;
    for (double at : times)
    {
      while (slot == m_presentsource || slot == m_presentsourcePast)
        ++slot;
      m_Queue[slot].pts = at;
      m_queued.push_back(slot++);
    }
    m_dvdClock.pts = clock;
    m_dvdClock.paused = forced;
    m_forceNext = forced;
    m_presentstep = PRESENT_READY;
    PrepareNextRender();
    m_forceNext = false;
    expect(m_presentstep == PRESENT_FLIP, "a due picture must be selected");
    return m_Queue[m_presentsource].pts;
  }
};

#include "late_history.inc"

void Check()
{
  for (const double fps : {24000.0 / 1001.0, 24.0, 48000.0 / 1001.0, 48.0, 60.0})
  {
    const double tick = DVD_TIME_BASE / fps;
    CRenderManager r(fps);
    r.Choose(23 * tick, {0.0});
    expect(r.Late() == 2, "a sustained delay reaches the decoder");
    expect(r.Choose(24.25 * tick, {23 * tick, 24 * tick}) == 24 * tick,
           "the same run still catches up");
    r.Choose(48 * tick, {25 * tick, 50 * tick});
    const int skipped = r.m_QueueSkip;
    r.DiscardBuffer();
    expect(r.Late() == 0, "decoder reopen removes pressure to drop new pictures");
    expect(r.Choose(49.25 * tick, {48 * tick, 49 * tick}) == 48 * tick,
           "a decoder reopen restores the grace interval");
    expect(r.m_QueueSkip == skipped, "a decoder reopen remembers the old skips only");

    // The first kept picture is forced out before the player has synchronized the clock.
    for (const double offset : {12.0, -12.0})
    {
      CRenderManager s(fps);
      s.Choose(23 * tick, {0.0});
      s.ShowVideo(false);
      expect(s.Late() == 0, "a seek clears the delay of the previous pictures");
      s.Choose((400 + offset) * tick, {400 * tick}, true);
      s.ShowVideo(true);
      expect(s.Late() == 0, "the forced picture before sync does not measure delivery");
      expect(s.Choose(402.25 * tick, {401 * tick, 402 * tick}) == 401 * tick,
             "the first timed pair has the normal grace interval");
    }

    CRenderManager f(fps);
    f.Choose(23 * tick, {0.0, 25 * tick});
    f.Flush(true);
    expect(f.Late() == 2 && f.m_queued.size() == 1, "preserving the queue keeps its delay");
    f.Flush(false);
    expect(f.Late() == 0 && f.m_queued.empty(), "tearing down the queue clears its delay");
  }
}
} // namespace history

int main()
{
  history::Check();

  const double period = 1000.0 / 23.976;
  // the start of Avatar: four pictures queued from the clock's 0, the output shows its first frame 126 ms later
  {
    Renderer r;
    r.start.Start();
    for (int i = 0; i < 8; ++i)
      r.queued.push_back(i * period);
    r.Prepare(126.0);
    expect(r.skipped == 0, "the start: no picture counted as skipped (got " + std::to_string(r.skipped) + ")");
    expect(r.start.Count() == 1, "the start: one picture counted apart (got " + std::to_string(r.start.Count()) + ")");
    expect(r.said.find("1 picture of the start came due before the output showed its first frame") == 0,
           "kodi.log says it: " + r.said);
    expect(r.said.find(", 1 ms after its time by the clock") != std::string::npos ||
               r.said.find(" ms after its time by the clock") != std::string::npos,
           "kodi.log says how late the picture shown was");
    // then the video plays: a picture late by more than a period is skipped as before, and counted
    for (double t = 126.0 + period; t < 126.0 + 3 * period; t += period)
      r.Prepare(t);
    r.Prepare(126.0 + 6 * period);
    expect(r.skipped >= 1, "while it plays: a late picture is counted as skipped (got " + std::to_string(r.skipped) + ")");
    expect(r.start.Count() == 1, "while it plays: nothing more counted apart");
  }
  // Hokum (HDR10): seven pictures came due before the first frame: five counted apart, none skipped
  {
    Renderer r;
    r.start.Start();
    for (int i = 0; i < 10; ++i)
      r.queued.push_back(i * period);
    r.Prepare(7.2 * period);
    expect(r.skipped == 0 && r.start.Count() == 5,
           "seven due at the first frame: five apart, none skipped (got " + std::to_string(r.start.Count()) + "/" +
               std::to_string(r.skipped) + ")");
    expect(r.said.find("5 pictures of the start came due") == 0 && r.said.find("were left out") != std::string::npos,
           "kodi.log: five, in the plural");
  }
  // a start in time: nothing said
  {
    Renderer r;
    r.start.Start();
    for (int i = 0; i < 4; ++i)
      r.queued.push_back(i * period);
    r.Prepare(5.0);
    expect(r.said.empty() && r.start.Count() == 0 && r.skipped == 0, "a start in time: nothing said or counted");
    expect(r.start.FirstShown(), "the first picture is marked shown");
  }
  // a new video starts the count again
  {
    CStartSkips s;
    s.Start();
    expect(s.Skipped(), "before the first picture: counted apart");
    s.Shown(0.0);
    expect(!s.Skipped(), "after it: not counted apart");
    s.Start();
    expect(s.Skipped() && s.Count() == 1, "the next video: counted apart again");
  }
  // a stream set up again while the video plays: what comes due before its first frame is counted apart, and said as
  // of the stream set up again
  {
    Renderer r;
    r.start.Start();
    for (int i = 0; i < 4; ++i)
      r.queued.push_back(i * period);
    r.Prepare(5.0);
    // set up again (CRenderManager::Configure() with a picture shown): the queue starts again, the clock runs on
    r.start.Start(true);
    r.past = -1;
    r.queued.clear();
    for (int i = 20; i < 32; ++i)
      r.queued.push_back(i * period);
    r.Prepare(30.3 * period);
    expect(r.skipped == 0 && r.start.Count() == 8,
           "nine left out at the first frame of the stream set up again: eight apart, none skipped (got " +
               std::to_string(r.start.Count()) + "/" + std::to_string(r.skipped) + ")");
    expect(r.said.find("8 pictures of the stream set up again while the video played") == 0,
           "kodi.log says them as of the stream set up again: " + r.said);
  }
  // each choice that skips while the video plays is told, with what came before it
  {
    using C = CSkipsTold::Clock;
    const C::time_point t0 = C::time_point() + std::chrono::seconds(100);
    const auto at = [&](double ms)
    { return t0 + std::chrono::microseconds(static_cast<long long>(ms * 1000.0)); };
    CSkipsTold told;
    told.Start();
    expect(told.Chosen(at(0), 0, 0.0, period, period, 0, 0.0, 1.0).empty(), "the first picture, nothing skipped: nothing said");
    expect(told.Chosen(at(period), 0, 0.0, period, period, 0, period * 1000, 1.0).empty(), "a picture in time: nothing said");
    // the output showed nothing for 268 ms (the longest gap of the owner's first windows): two pictures skipped
    const std::string stall = told.Chosen(at(period + 268.0), 2, 60000.0, period, period, 2, (period + 268.0) * 1000, 1.0);
    expect(stall.find("2 pictures skipped as late while the video plays (2 in this video, ") == 0,
           "a stall: how many, and in this video: " + stall);
    expect(stall.find("chosen 268.0 ms earlier (6.4 refresh periods): the output showed no new picture meanwhile") !=
               std::string::npos,
           "a stall: said as the output showing nothing: " + stall);
    expect(stall.find("the one shown instead was 60.0 ms after its time by the clock") != std::string::npos,
           "a stall: how late the picture shown was: " + stall);
    // pictures that came late, with a frame at every refresh
    const std::string late = told.Chosen(at(period * 2 + 268.0), 1, 45000.0, period, period, 3, (period * 2 + 268.0) * 1000, 1.0);
    expect(late.find("1 picture skipped") == 0 &&
               late.find("the pictures were late when they came (the decoder, the player)") != std::string::npos,
           "late pictures: said as late when they came: " + late);
    // (3.0.1) the clock moved ahead by a picture between two choices, to follow its sound
    const std::string moved = told.Chosen(at(period * 3 + 268.0), 1, 13600.0, period, period, 4, (period * 4 + 268.0) * 1000, 1.0);
    expect(moved.find("the clock was moved 41.7 ms ahead meanwhile, to follow its sound; the pictures came in time") !=
               std::string::npos,
           "the clock moved: said so: " + moved);
    const std::string after = told.Chosen(at(period * 4 + 268.0), 1, 45000.0, period, period, 5, (period * 5 + 268.0) * 1000, 1.0);
    expect(after.find("the pictures were late when they came") != std::string::npos,
           "after it: late pictures again: " + after);
    // (3.0.1) a film on a faster mode: a picture is due every few refreshes, and none of it is a stall; fast forward: its
    // clock runs ahead by itself
    CSkipsTold slow;
    slow.Start();
    slow.Chosen(at(0), 0, 0.0, period / 5, period, 0, 0.0, 1.0);
    const std::string five = slow.Chosen(at(period), 1, 13600.0, period / 5, period, 1, period * 2000, 1.0);
    expect(five.find("the clock was moved 41.7 ms ahead") != std::string::npos, "24 at 120 Hz, the clock moved: " + five);
    const std::string fast = slow.Chosen(at(period * 2), 1, 45000.0, period, period, 2, period * 4000, 2.0);
    expect(fast.find("the pictures were late when they came") != std::string::npos, "twice as fast: " + fast);
    // ten a video, then once that the rest are counted only, then nothing
    CSkipsTold many;
    many.Start();
    int lines = 0, rest = 0;
    for (int i = 0; i < 30; ++i)
    {
      const std::string line = many.Chosen(at(i * period), 1, 0.0, period, period, i + 1, i * period * 1000, 1.0);
      if (line.find("further pictures skipped in this video are counted only") == 0)
        ++rest;
      else if (!line.empty())
        ++lines;
    }
    expect(lines == CSkipsTold::MOST && rest == 1,
           "ten lines a video and one for the rest (" + std::to_string(lines) + ", " + std::to_string(rest) + ")");
    many.Start();
    expect(!many.Chosen(at(1000.0), 1, 0.0, period, period, 1, 1e6, 1.0).empty(), "the next video: told again");
  }
  // Each queue entry is a whole picture, even when it carries two eyes.
  for (double fps : {24000.0 / 1001.0, 24.0, 48000.0 / 1001.0, 48.0, 60.0})
  {
    for (bool onlyCurrent : {false, true})
    {
      for (int late = 0; late <= 6; ++late)
      {
        Renderer r;
        r.onlyCurrent = onlyCurrent;
        r.period = 1000.0 / fps;
        const int counted = onlyCurrent ? late : std::max(0, late - 1);
        const auto choose = [&]
        {
          r.queued.clear();
          for (int i = 0; i <= late + 1; ++i)
            r.queued.push_back(i * r.period);
          r.Prepare((late + 0.99) * r.period);
          expect(r.past == late - 1, "retain the same previous buffer on both renderers");
          expect(r.discarded == std::max(0, late - 1), "unchanged discard queue");
          expect(r.queued.size() == 1 && r.queued.front() == (late + 1) * r.period,
                 "leave the same next picture for both renderers");
        };
        r.start.Start();
        choose();
        expect(r.start.Count() == counted && r.skipped == 0, "startup accounted separately");
        choose();
        expect(r.skipped == counted, "one omission per late picture the renderer does not use");
        choose();
        expect(r.skipped == 2 * counted, "do not count the old reference again");
        r.start.Start(true);
        choose();
        expect(r.start.Count() == counted && r.skipped == 2 * counted,
               "keep the playback count across a display change");
        r.Prepare(-r.period);
        expect(r.skipped == 2 * counted, "waiting for the next picture skips nothing");
      }

      Renderer r;
      r.period = 1000.0 / fps;
      r.onlyCurrent = onlyCurrent;
      r.start.Start();
      r.start.Shown(0.0);
      r.queued = {0.0, r.period, 2 * r.period};
      r.Prepare(1.979 * r.period);
      expect(r.past == -1 && r.skipped == 0 && r.queued.size() == 2,
             "just inside the grace interval the first picture is still due");
    }
  }
  // where RenderManager.cpp takes it
  {
    const std::string rm = Read(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp");
    const std::string path = std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/VideoRenderers/";
    expect(Read(path + "RenderInfo.h").find("ignoresPastPicture = false;") != std::string::npos,
           "keep counting unchanged unless the renderer opts in");
    expect(rm.find("m_ignoresPastPicture = info.ignoresPastPicture;") != std::string::npos,
           "read the renderer's choice again on configuration");
    for (const char* file : {"LinuxRendererGLES.cpp", "HwDecRender/RendererDRMPRIME.cpp",
                             "HwDecRender/RendererDRMPRIMEGLES.cpp"})
    {
      const std::string source = Read(path + file);
      expect(source.find("info.ignoresPastPicture = true;") != std::string::npos &&
                 source.find("index2") != std::string::npos &&
                 source.find("index2") == source.rfind("index2"),
             std::string(file) + " consumes only the selected picture");
    }
    const std::string gl = Read(path + "LinuxRendererGL.cpp");
    expect(gl.find("m_iYUVRenderBuffer = index2;") != std::string::npos &&
               gl.find("ignoresPastPicture = true;") == std::string::npos,
           "GL can draw the previous buffer");
    expect(rm.find("  m_QueueSkip   = 0;\n  m_startSkips.Start();\n") != std::string::npos,
           "RenderManager.cpp: a video starts the count again where the skips are reset (PreInit())");
    expect(rm.find("        if (!m_startSkips.Skipped())\n          m_QueueSkip++;\n") != std::string::npos,
           "RenderManager.cpp: a late picture left out before the first one shown is not counted as skipped");
    size_t at = 0;
    int shown = 0;
    while ((at = rm.find("m_startSkips.Shown(", at)) != std::string::npos)
    {
      ++shown;
      ++at;
    }
    expect(shown == 2, "RenderManager.cpp: both ways of choosing a picture mark the first one shown (" +
                           std::to_string(shown) + ")");
    expect(rm.find("    if (m_startSkips.FirstShown())\n      m_startSkips.Start(true);\n") != std::string::npos,
           "RenderManager.cpp: a stream set up again after a picture was shown counts apart again (Configure())");
    expect(rm.find("  m_startSkips.Start();\n  m_skipsTold.Start();\n") != std::string::npos,
           "RenderManager.cpp: a video starts the lines of the skips again (PreInit())");
    size_t chosen = 0;
    int choices = 0;
    while ((chosen = rm.find("m_skipsTold.Chosen(", chosen)) != std::string::npos)
    {
      ++choices;
      ++chosen;
    }
    expect(choices == 2, "RenderManager.cpp: both ways of choosing a picture are told to CSkipsTold (" +
                             std::to_string(choices) + ")");
    expect(rm.find("    const int skippedBefore = m_QueueSkip;") != std::string::npos &&
               rm.find("                                             m_QueueSkip - skippedBefore,") != std::string::npos,
           "RenderManager.cpp: what a choice skipped is what it counted");
  }
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
