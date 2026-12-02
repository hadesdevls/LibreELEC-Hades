// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: a drain of the video decoder counts as data until its last picture has gone out
// (xbmc/cores/VideoPlayer/DrainProgress.h, CVideoPlayerVideo). With the real DrainProgress.h and DecoderDrain.h, a
// simulation of the end of a stream: the message queue of the video thread (priorities, and CDVDMessageQueue::m_drain,
// which hands out every message while WaitUntilEmpty() waits), the loop of the video thread as CVideoPlayerVideo
// writes it (VIDEO_DRAIN, the loop that offers a kept picture again and goes on asking the decoder, GENERAL_SYNCHRONIZE,
// GENERAL_FLUSH, pause), a decoder holding numbered pictures (with a Dolby Vision enhancement layer: pairs that come
// out only after the layer is drained, all before the end), a renderer that may not take pictures for a while, and
// CloseStream(true) and HasData() of the player. Counts the pictures shown and lost.
// -DOLD_RULE: CloseStream() and HasData() as before (the queue only): must fail.
// And in the source (KODI_TREE): CVideoPlayerVideo asks, moves and ends the drain where the simulation does.
#include "DecoderDrain.h"
#include "DrainProgress.h"

#include <chrono>
#include <cstdio>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace std::chrono_literals;
namespace DD = KODI::VIDEOPLAYER::DECODER_DRAIN;
namespace DP = KODI::VIDEOPLAYER::DRAIN_PROGRESS;
using Clock = std::chrono::steady_clock;

namespace
{
int g_checks = 0, g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

enum class Msg
{
  PACKET,
  DRAIN,
  SYNC,
  FLUSH,
  PAUSE,
  RESUME
};

struct Item
{
  Msg msg;
  int prio;
};

struct Window
{
  std::chrono::milliseconds from, to;
};

struct Sim
{
  // time
  Clock::time_point t0 = Clock::time_point(1h);
  Clock::time_point now = t0;
  std::chrono::milliseconds Ms() const { return std::chrono::duration_cast<std::chrono::milliseconds>(now - t0); }
  // the message queue (CDVDMessageQueue: prio messages first; m_drain hands out anything)
  std::deque<Item> normal, prio;
  bool qdrain = false;
  int dataPackets = 0;
  // the decoder: pictures it holds; in drain mode it hands them out; with a FEL, the pairs of the last ones come out
  // only once the layer is drained, all before the end (DVDVideoCodecFFmpeg: emit(true) before VC_EOF)
  std::deque<int> decoder;
  bool drainMode = false;
  // the renderer: windows in which it takes nothing; an offer waits up to 500 ms (OutputPicture())
  std::vector<Window> stalls;
  bool configured = true;
  // the thread
  int kept = -1;
  bool again = false;
  bool paused = false;
  bool onlyPrio = false;
  bool stalled = false;
  bool syncDone = false;
  bool stopped = false;
  bool running = false; // m_drainRunning
  DP::CDrainProgress progress;
  std::vector<int> shown;

  bool RendererTakes() const
  {
    for (const auto& w : stalls)
      if (Ms() >= w.from && Ms() < w.to)
        return false;
    return configured;
  }
  void Send(Msg m, int p = 0)
  {
#ifndef OLD_RULE
    if (m == Msg::DRAIN)
      progress.Asked(now);
#endif
    (p > 0 ? prio : normal).push_back({m, p});
  }
  bool Get(Item& out, int priority)
  {
    if (!prio.empty())
    {
      out = prio.front();
      prio.pop_front();
      return true;
    }
    if (!normal.empty() && (priority == 0 || qdrain))
    {
      out = normal.front();
      normal.pop_front();
      if (out.msg == Msg::PACKET)
        --dataPackets;
      return true;
    }
    return false;
  }
  void Moved()
  {
#ifndef OLD_RULE
    progress.Moved(now);
#endif
  }
  void DrainOver()
  {
    running = false;
#ifndef OLD_RULE
    progress.Over();
#endif
  }
  // OutputPicture(): waits up to 500 ms for a buffer; a buffer frees at the display rate
  void Offer()
  {
    if (RendererTakes())
    {
      now += 40ms;
      shown.push_back(kept);
      kept = -1;
      again = false;
      Moved();
    }
    else
    {
      now += 500ms;
      again = true;
    }
  }
  // ProcessDecoderOutput(): a picture from the decoder (in drain mode), offered
  bool ProcessDecoderOutput()
  {
    if (!drainMode || decoder.empty())
      return false;
    kept = decoder.front();
    decoder.pop_front();
    Offer();
    return true;
  }
  DD::Result DrainDecoder()
  {
    const auto result = DD::Drain(
        [&]
        {
          if (stopped)
            return false;
          drainMode = true;
          return ProcessDecoderOutput();
        },
        [&] { return again && kept >= 0; }, [&] { Offer(); }, [&] { return !stopped && !paused; });
    if (result == DD::Result::EMPTY && running)
      DrainOver();
    return result;
  }
  // one turn of CVideoPlayerVideo::Process()
  void Turn()
  {
    int priority = (paused || onlyPrio) ? 1 : 0;
    onlyPrio = false;
    Item it;
    if (!Get(it, priority))
    {
      now += priority ? 1ms : 40ms; // the timeout of the wait for a message
      if (again && kept >= 0)
      {
        Offer();
        if (again)
        {
          onlyPrio = true;
          return;
        }
      }
      else if (!paused)
      {
        if (ProcessDecoderOutput())
        {
          onlyPrio = true;
          return;
        }
        if (running)
          DrainOver();
      }
      if (priority)
        return;
      if (!stalled)
      {
        if (DrainDecoder() == DD::Result::WAITING)
        {
          onlyPrio = true;
          return;
        }
        stalled = true;
      }
      return;
    }
    switch (it.msg)
    {
      case Msg::PACKET:
        if (running)
          DrainOver();
        drainMode = false;
        stalled = false;
        break;
      case Msg::DRAIN:
        running = true;
        Moved();
        if (DrainDecoder() == DD::Result::WAITING)
          onlyPrio = true;
        break;
      case Msg::SYNC:
        syncDone = true;
        break;
      case Msg::FLUSH:
        decoder.clear();
        kept = -1;
        again = false;
        normal.clear();
        dataPackets = 0;
        DrainOver();
        break;
      case Msg::PAUSE:
        paused = true;
        Moved();
        break;
      case Msg::RESUME:
        paused = false;
        Moved();
        break;
    }
  }
  bool HasData() const
  {
#ifdef OLD_RULE
    return dataPackets > 0;
#else
    return dataPackets > 0 || progress.Pending(now);
#endif
  }
  // CVideoPlayerVideo::CloseStream(true): the drain, the wait for the queue (m_drain), [the wait for the drain], abort
  int CloseStream(int* waitedForDrainMs = nullptr)
  {
    Send(Msg::DRAIN);
    qdrain = true;
    Send(Msg::SYNC);
    syncDone = false;
    for (int i = 0; i < 100000 && !syncDone; ++i)
      Turn();
    qdrain = false;
    const auto start = now;
#ifndef OLD_RULE
    if (progress.Outstanding())
      DP::WaitWhilePending(
          progress, [&] { return now; },
          [&](std::chrono::milliseconds) { Turn(); }, // the thread runs while the player sleeps
          [&] { return stopped || !configured; });
#endif
    if (waitedForDrainMs)
      *waitedForDrainMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
    stopped = true;
    return static_cast<int>(decoder.size()) + (kept >= 0 ? 1 : 0); // let go unseen
  }
  void Load(int pictures)
  {
    for (int i = 0; i < pictures; ++i)
      decoder.push_back(i);
  }
};

std::string Seq(const std::vector<int>& v)
{
  std::string s;
  for (int x : v)
    s += std::to_string(x) + ",";
  return s;
}

void TestNormalEnd()
{
  // the decoder holds 16 pictures at the end (frame threads), the renderer takes each: nothing changes
  for (int pictures : {1, 4, 16, 40})
  {
    Sim s;
    s.Load(pictures);
    s.Send(Msg::DRAIN); // the player at the end of the input
    for (int i = 0; i < 20 && s.HasData(); ++i)
      s.Turn();
    const int lost = s.CloseStream();
    std::vector<int> want;
    for (int i = 0; i < pictures; ++i)
      want.push_back(i);
    Check(lost == 0 && s.shown == want, "normal end, " + std::to_string(pictures) + " pictures: all shown in order (" +
                                            Seq(s.shown) + ")");
    Check(!s.progress.Outstanding() || s.progress.Pending(s.now) == false,
          "normal end: nothing outstanding after the close");
  }
}

void TestRendererPauses()
{
  // the renderer takes nothing for 2.6 s at the end (the four waits of DecoderDrain.h, 2 s, are not enough): the
  // drain keeps the picture (WAITING); CloseStream()'s wait for the queue is answered meanwhile (m_drain)
  for (int ms : {2100, 2600, 3500})
  {
    Sim s;
    s.Load(16);
    s.stalls.push_back({0ms, std::chrono::milliseconds(ms)});
    s.Send(Msg::DRAIN);
    s.Turn(); // the thread takes the drain: four offers refused, the picture kept
    int waited = 0;
    const int lost = s.CloseStream(&waited);
    Check(lost == 0, "renderer pauses " + std::to_string(ms) + " ms at the end: no picture let go (" +
                         std::to_string(lost) + " lost, " + std::to_string(s.shown.size()) + " shown)");
    Check(s.shown.size() == 16, "renderer pauses " + std::to_string(ms) + " ms: the 16 pictures shown");
  }
}

void TestFelPairs()
{
  // a Dolby Vision FEL stream: the decoder emits the pairs of its last base pictures once the layer is drained, all
  // before its end (16 base pictures, the last 6 waiting for the layer): with the renderer pausing, every pair shown
  Sim s;
  s.Load(16);
  s.stalls.push_back({0ms, 2600ms});
  s.Send(Msg::DRAIN);
  s.Turn();
  const int lost = s.CloseStream();
  Check(lost == 0 && s.shown.size() == 16, "FEL: every pair shown (" + std::to_string(lost) + " lost)");
}

void TestStalledForGood()
{
  // a render loop that stops presenting for good: the close ends after MAX_STALL, as bounded
  Sim s;
  s.Load(8);
  s.stalls.push_back({0ms, 600000ms});
  s.Send(Msg::DRAIN);
  s.Turn();
  int waited = 0;
  const auto before = s.now;
  s.CloseStream(&waited);
  const auto total = std::chrono::duration_cast<std::chrono::milliseconds>(s.now - before).count();
  Check(total < 8000, "renderer stopped for good: the close ends (" + std::to_string(total) + " ms)");
#ifndef OLD_RULE
  Check(waited >= 1000 && waited <= DP::MAX_STALL.count() + 600,
        "renderer stopped for good: the wait for the drain is bounded by MAX_STALL (" + std::to_string(waited) + " ms)");
#endif
}

void TestStopDuringWait()
{
  // the user stops while the drain waits: the renderer is let go (UnInit), the wait ends at once
  Sim s;
  s.Load(8);
  s.stalls.push_back({0ms, 600000ms});
  s.Send(Msg::DRAIN);
  s.Turn();
  s.configured = false;
  int waited = 0;
  s.CloseStream(&waited);
  Check(waited <= 600, "a stop during the wait: it ends at once (" + std::to_string(waited) + " ms)");
}

void TestSeekBackWindow()
{
  // HasData() for the player at the end of the input ("keep going to allow seekbacks"): true while the decoder still
  // hands pictures over, false once the last one has gone out
  Sim s;
  s.Load(12);
  s.Send(Msg::PACKET);
  ++s.dataPackets;
  s.Turn(); // the last packet taken: the queue has no data
  s.Send(Msg::DRAIN);
  Check(s.HasData(), "the drain asked for: data (the decoder still holds 12 pictures)");
  s.stalls.push_back({s.Ms(), s.Ms() + 2600ms});
  s.Turn(); // the drain keeps a picture: WAITING
  Check(s.HasData(), "the drain keeps a picture for the renderer: still data");
  for (int i = 0; i < 1000 && !s.decoder.empty(); ++i)
    s.Turn();
  for (int i = 0; i < 5; ++i)
    s.Turn();
  Check(s.decoder.empty() && s.kept < 0, "the loop of the thread hands the rest over");
  Check(!s.HasData(), "the last picture out: no data");
  // a seek back then (a flush) ends the drain too
  Sim f;
  f.Load(12);
  f.stalls.push_back({0ms, 2600ms});
  f.Send(Msg::DRAIN);
  f.Turn();
  f.Send(Msg::FLUSH, 1);
  f.Turn();
  Check(!f.HasData() && !f.progress.Outstanding(), "a seek (flush) during the drain: no drain outstanding");
}

void TestPauseDuringDrain()
{
  // paused while the drain waits, then resumed: the stall clock starts again from the resume
  Sim s;
  s.Load(10);
  s.Send(Msg::PAUSE, 1);
  s.Turn();
  s.Send(Msg::DRAIN);
  for (int i = 0; i < 3; ++i)
    s.Turn();
  s.now += 30s; // a long pause
  s.Send(Msg::RESUME, 1);
  s.Turn();
  const int lost = s.CloseStream();
  Check(lost == 0 && s.shown.size() == 10, "paused 30 s during the drain, resumed: all shown (" + std::to_string(lost) +
                                               " lost)");
}

void TestProgressUnit()
{
  DP::CDrainProgress p;
  const auto t = Clock::time_point(10h);
  Check(!p.Outstanding() && !p.Pending(t), "nothing asked: nothing pending");
  p.Asked(t);
  Check(p.Outstanding() && p.Pending(t + DP::MAX_STALL - 1ms), "asked: pending up to MAX_STALL");
  Check(!p.Pending(t + DP::MAX_STALL), "asked, no move for MAX_STALL: not pending");
  p.Moved(t + 3s);
  Check(p.Pending(t + 3s + DP::MAX_STALL - 1ms), "moved: pending again");
  p.Asked(t + 4s);
  p.Over();
  Check(!p.Outstanding(), "over: every drain asked for is over");
  Check(DP::MAX_STALL > 4 * 500ms, "MAX_STALL is longer than the four waits of DecoderDrain.h");
}

std::string Read(const std::string& path)
{
  std::ifstream f(path);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

void TestSource()
{
#ifdef KODI_TREE
  const std::string cpp = Read(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp");
  const std::string h = Read(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/VideoPlayerVideo.h");
  const std::string cm = Read(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/CMakeLists.txt");
  auto has = [&](const std::string& text, const std::string& what) { Check(cpp.find(text) != std::string::npos, what); };
  has("if (pMsg->IsType(CDVDMsg::VIDEO_DRAIN))\n    m_drainProgress.Asked(", "SendMessage() asks for the drain");
  has("m_drainProgress.Pending(std::chrono::steady_clock::now())", "HasData() counts a pending drain");
  has("DP::WaitWhilePending(", "CloseStream() waits for the drain");
  has("m_bStop || !m_renderManager.IsConfigured()", "the wait ends with a stop");
  has("m_drainRunning = true;\n      m_drainProgress.Moved(", "the drain message starts it");
  has("if (result == KODI::VIDEOPLAYER::DECODER_DRAIN::Result::EMPTY && m_drainRunning)\n    DrainOver();",
      "DrainDecoder() ends it when the decoder is empty");
  has("        if (m_drainRunning)\n          DrainOver();\n      }\n", "the loop ends it when the decoder is empty");
  has("      FlushMessages();\n      DrainOver();", "a flush ends it");
  has("      DrainOver(); // (Hades)\n      OpenStream(msg->m_hints", "a stream change ends it");
  has("      if (m_drainRunning)\n        DrainOver();\n", "a packet ends it");
  // one ask, the drain message, three ends by state, and pictures moving it in the three places they go out
  size_t moved = 0;
  for (size_t at = cpp.find("m_drainProgress.Moved("); at != std::string::npos; at = cpp.find("m_drainProgress.Moved(", at + 1))
    ++moved;
  Check(moved == 6, "Moved() in six places (" + std::to_string(moved) + ")");
  Check(h.find("KODI::VIDEOPLAYER::DRAIN_PROGRESS::CDrainProgress m_drainProgress;") != std::string::npos,
        "the member");
  Check(cm.find("DrainProgress.h") != std::string::npos, "CMakeLists.txt lists the header");
#endif
}

} // namespace

int main()
{
  TestProgressUnit();
  TestNormalEnd();
  TestRendererPauses();
  TestFelPairs();
  TestStalledForGood();
  TestStopDuringWait();
  TestSeekBackWindow();
  TestPauseDuringDrain();
  TestSource();
  std::printf("%d checks, %d failures\n", g_checks, g_failures);
  std::printf(g_failures ? "DRAIN-PROGRESS FAILED\n" : "DRAIN-PROGRESS PASSED\n");
  return g_failures ? 1 : 0;
}
