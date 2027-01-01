// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test of CSeekTrace (SeekTrace.h) and CSeekPending (SeekPending.h), and of what the player measures
// and shows of a slow source while it buffers (SourceRate.h, and where VideoPlayer.cpp calls it).
// Build: g++ -std=c++20 -O1 -Wall -Wextra -I<dir with the headers> seek_test.cpp -o seek_test -lpthread
#include "ModeChangeTime.h"
#include "SeekPending.h"
#include "SeekTrace.h"
#include "SourceRate.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                                \
  do                                                                               \
  {                                                                                \
    if (cond)                                                                      \
      ++g_pass;                                                                    \
    else                                                                           \
    {                                                                              \
      ++g_fail;                                                                    \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                \
    }                                                                              \
  } while (0)

static bool Has(const std::string& s, const char* part)
{
  return s.find(part) != std::string::npos;
}

static CSeekTrace::Seek MakeSeek(double from, double to, double landed, int64_t asked = 1000000000LL)
{
  CSeekTrace::Seek s;
  s.askedNs = asked;
  s.handledNs = asked + 2000000; // 2 ms
  s.doneNs = asked + 644000000; // 642 ms later
  s.fromMs = from;
  s.toMs = to;
  s.landedMs = landed;
  return s;
}

static void TestTime()
{
  CHECK(CSeekTrace::Time(0) == "00:00:00.000");
  CHECK(CSeekTrace::Time(3723004) == "01:02:03.004");
  CHECK(CSeekTrace::Time(59999.6) == "00:01:00.000");
  CHECK(CSeekTrace::Time(-1500) == "-00:00:01.500");
  CHECK(CSeekTrace::Time(NAN) == "?");
  CHECK(CSeekTrace::Time(36000000.0 * 3) == "30:00:00.000");
}

static void TestTrace()
{
  CSeekTrace t;
  CHECK(!t.Waiting());
  CHECK(t.Shown(5, 1).empty()); // no seek: nothing
  CHECK(t.Ended().empty());

  // a seek handled when 10 frames were added: frames 1..10 are of before it
  CHECK(t.Handled(MakeSeek(2472345, 2700000, 2698120), 10).empty());
  CHECK(t.Waiting());
  CHECK(t.Shown(9, 2000000000).empty());
  CHECK(t.Shown(10, 2000000000).empty()); // the last frame of before the seek
  CHECK(t.Waiting());
  int64_t asked = 0;
  const std::string line = t.Shown(11, 1000000000LL + 1210000000, &asked);
  CHECK(!line.empty());
  CHECK(asked == 1000000000);
  CHECK(Has(line.c_str(), "Seek: from 00:41:12.345 to 00:45:00.000"));
  CHECK(Has(line.c_str(), "the player began 2 ms after it was asked for"));
  CHECK(Has(line.c_str(), "had the stream at 00:44:58.120 642 ms later"));
  CHECK(Has(line.c_str(), "the first frame after it went to the screen 1210 ms after it was asked for"));
  CHECK(!t.Waiting());
  CHECK(t.Shown(12, 3000000000).empty()); // the seek ended once
  CHECK(t.Ended().empty());

  // two seeks, no frame of the first: the first is told when the second is handled
  CHECK(t.Handled(MakeSeek(1000, 61000, 60500), 20).empty());
  const std::string first = t.Handled(MakeSeek(61000, 121000, 120000), 20);
  CHECK(Has(first.c_str(), "from 00:00:01.000 to 00:01:01.000"));
  CHECK(Has(first.c_str(), "no frame after it went to the screen before the next seek"));
  CHECK(t.Waiting());
  const std::string second = t.Shown(21, 1000000000LL + 300000000);
  CHECK(Has(second.c_str(), "from 00:01:01.000 to 00:02:01.000"));
  CHECK(Has(second.c_str(), "went to the screen 300 ms after"));

  // the playback ends first
  CHECK(t.Handled(MakeSeek(5000, 1000, 0), 30).empty());
  const std::string ended = t.Ended();
  CHECK(Has(ended.c_str(), "before the playback ended"));
  CHECK(t.Ended().empty());
  CHECK(t.Shown(31, 1).empty());

  // a stream that could not seek, a relative seek, paused
  CSeekTrace::Seek s = MakeSeek(10000, 40000, NAN);
  s.relative = true;
  s.paused = true;
  CHECK(t.Handled(s, 40).empty());
  const std::string rel = t.Shown(41, 1000000000LL + 50000000);
  CHECK(Has(rel.c_str(), "(a step of +30.0 s), paused"));
  CHECK(Has(rel.c_str(), "could not seek there"));
  s.toMs = 4000;
  CHECK(t.Handled(s, 41).empty());
  CHECK(Has(t.Ended().c_str(), "(a step of -6.0 s)"));
}

static void TestPending()
{
  auto p = std::make_shared<CSeekPending>();
  CHECK(!p->Pending());
  CHECK(p->Time(5) == 5);
  {
    auto t1 = p->Ticket(100);
    CHECK(p->Pending());
    CHECK(p->Time(5) == 100);
    auto t2 = p->Ticket(200);
    CHECK(p->Time(5) == 200);
    t1.reset(); // the first left out for the second
    CHECK(p->Pending());
    CHECK(p->Time(5) == 200);
    t2.reset();
    CHECK(!p->Pending());
    CHECK(p->Time(7) == 7);
  }
  {
    // the later message gone first: nothing is on its way, whatever the earlier one does
    auto t1 = p->Ticket(300);
    auto t2 = p->Ticket(400);
    t2.reset();
    CHECK(!p->Pending());
    t1.reset();
    CHECK(!p->Pending());
    CHECK(p->Time(9) == 9);
  }
  {
    // a ticket copied (a message shared by two holders) ends with its last copy
    auto t1 = p->Ticket(500);
    auto copy = t1;
    t1.reset();
    CHECK(p->Pending());
    copy.reset();
    CHECK(!p->Pending());
  }
  {
    auto t1 = p->Ticket(600);
    p->Clear();
    CHECK(!p->Pending());
    CHECK(p->Time(1) == 1);
    auto t2 = p->Ticket(700); // a seek after the clear
    CHECK(p->Time(1) == 700);
    t1.reset(); // the old ticket ends nothing of the new seek
    CHECK(p->Pending());
    t2.reset();
    CHECK(!p->Pending());
  }
  {
    // the ticket outlives the player
    auto other = std::make_shared<CSeekPending>();
    auto t = other->Ticket(1);
    other.reset();
    t.reset(); // must not touch freed memory (run under the address sanitizer)
    CHECK(true);
  }
  {
    // threads: tickets made and dropped from several threads at once
    auto q = std::make_shared<CSeekPending>();
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
      threads.emplace_back(
          [q, i]
          {
            for (int j = 0; j < 2000; ++j)
            {
              auto t = q->Ticket(i * 10000 + j);
              (void)q->Time(0);
            }
          });
    for (auto& th : threads)
      th.join();
    CHECK(!q->Pending());
  }
}

static void TestModeChange()
{
  using namespace std::chrono;
  CHECK(CModeChangeTime::TakeMs() == 0);
  CModeChangeTime::Add(steady_clock::now() - milliseconds(450));
  CModeChangeTime::Add(steady_clock::now() - milliseconds(250));
  const long long ms = CModeChangeTime::TakeMs();
  CHECK(ms >= 700 && ms < 800);
  CHECK(CModeChangeTime::TakeMs() == 0); // taken once
  CModeChangeTime::Add(steady_clock::now() + milliseconds(100)); // a start in the future adds nothing
  CHECK(CModeChangeTime::TakeMs() == 0);
}

// A model of the player's queue of seeks (CVideoPlayer::HandleMessages()): a seek message with a
// newer one queued behind it is left out; a relative step goes from the player's clock. The asker
// is CVideoPlayer::SeekTime() and SeekTimeRelative() as Hades has them.
struct SeekMsg
{
  bool relative;
  double ms;
  std::shared_ptr<void> ticket;
};
struct PlayerModel
{
  std::shared_ptr<CSeekPending> pending = std::make_shared<CSeekPending>();
  double clock = 0;
  std::deque<SeekMsg> queue;
  void SeekTime(double ms) { queue.push_back({false, ms, pending->Ticket(ms)}); }
  void SeekTimeRelative(double deltaMs)
  {
    if (const auto target = pending->RelativeTarget(deltaMs))
    {
      SeekTime(*target);
      return;
    }
    queue.push_back({true, deltaMs, pending->Ticket(clock + deltaMs)});
  }
  void Handle()
  {
    while (!queue.empty())
    {
      SeekMsg m = queue.front();
      queue.pop_front();
      if (!queue.empty())
        continue; // left out: a newer seek is queued
      clock = m.relative ? clock + m.ms : m.ms;
    }
  }
};

static void TestRelativeWhilePending()
{
  {
    // the bar dragged to 1:00:00, then +30 s before the player took the first seek
    PlayerModel p;
    p.clock = 600000;
    p.SeekTime(3600000);
    CHECK(p.pending->Time(p.clock) == 3600000);
    p.SeekTimeRelative(30000);
    CHECK(p.pending->Time(p.clock) == 3630000);
    p.Handle();
    CHECK(p.clock == 3630000); // not 630000, the old time plus 30 s
    CHECK(!p.pending->Pending());
  }
  {
    // two steps after it
    PlayerModel p;
    p.clock = 600000;
    p.SeekTime(3600000);
    p.SeekTimeRelative(30000);
    p.SeekTimeRelative(-10000);
    p.Handle();
    CHECK(p.clock == 3620000);
  }
  {
    // steps alone: the first relative as Kodi has it, the next ones from its target
    PlayerModel p;
    p.clock = 600000;
    p.SeekTimeRelative(30000);
    CHECK(p.queue.size() == 1 && p.queue.front().relative);
    p.SeekTimeRelative(30000);
    p.Handle();
    CHECK(p.clock == 660000);
    p.SeekTimeRelative(-60000);
    p.Handle();
    CHECK(p.clock == 600000);
    CHECK(!p.pending->Pending());
    CHECK(!p.pending->RelativeTarget(1000).has_value());
  }
}

static std::string ReadTree(const char* rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

static std::string BodyOf(const std::string& text, const char* head)
{
  const size_t at = text.find(head);
  if (at == std::string::npos)
    return {};
  const size_t end = text.find("\n}\n", at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

// A resync and a manual seek may land on the same millisecond. The request
// that reached the renderer determines the label, even if no frame followed.
static void TestAudioResync()
{
  CSeekTrace t;
  const auto manual = MakeSeek(12345, 12345, 12000);
  auto automatic = manual;
  automatic.audioResync = true;
  const std::string target = "Seek: from 00:00:12.345 to 00:00:12.345";
  const std::string reason = " (audio resync at 0% queue level)";
  CHECK(CSeekTrace::Request(manual) == target);
  CHECK(CSeekTrace::Request(automatic) == target + reason);

  t.Handled(automatic, 10);
  const auto first = t.Handled(manual, 10);
  CHECK(first.starts_with(target + reason + ": "));
  CHECK(Has(first, "before the next seek"));
  const auto ordinary = t.Shown(11, 2000000000);
  CHECK(ordinary.starts_with(target + ": "));
  CHECK(!Has(ordinary, "resync"));

  t.Handled(automatic, 11);
  const auto shown = t.Shown(12, 2000000000);
  CHECK(ordinary.starts_with(target) && shown == target + reason + ordinary.substr(target.size()));

  automatic.toMs += 2;
  automatic.landedMs = NAN;
  t.Handled(automatic, 12);
  const auto ended = t.Ended();
  CHECK(Has(ended, "00:00:12.347 (audio resync at 0% queue level)"));
  CHECK(Has(ended, "could not seek there"));
  CHECK(Has(ended, "before the playback ended"));

  const auto player = ReadTree("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const auto message = ReadTree("xbmc/cores/VideoPlayer/DVDMessage.h");
  const auto speed = BodyOf(player, "void CVideoPlayer::HandlePlaySpeed()");
  const auto handler = BodyOf(player, "void CVideoPlayer::HandleMessages()");
  CHECK(Has(message, "bool audioResync = false;"));
  CHECK(Has(message, "bool IsAudioResync() const { return m_mode.audioResync; }"));
  const auto mark = speed.find("mode.audioResync = true;");
  const auto send = speed.find("if (m_messenger.PutOwnSeek(mode))", mark);
  const auto empty = speed.find("m_VideoPlayerAudio->GetLevel() == 0 &&");
  // (3.1: and not where one that was asked for waits, video/ownseek_test.cpp)
  const auto waits = speed.find("!m_messenger.HasPendingSeek(false))", empty);
  CHECK(empty < waits && waits < mark && mark < send && send != std::string::npos);
  CHECK(player.find("mode.audioResync") == player.rfind("mode.audioResync"));
  // (3.1: the last moments of a file start with what there is: fix/eofpresentation_test.cpp)
  const auto loop = BodyOf(player, "void CVideoPlayer::PlayLoop()");
  CHECK(Has(speed, "startsWithout(CLastStart::Stream::VIDEO, m_CurrentVideo, *m_VideoPlayerVideo);"));
  CHECK(Has(speed, "startsWithout(CLastStart::Stream::AUDIO, m_CurrentAudio, *m_VideoPlayerAudio);"));
  const auto still = loop.find("AbortableWait(m_messenger.PrepareMessageWait(), 10ms);");
  const auto noMore = loop.find("m_lastStart.Ended();");
  const auto waited = loop.find("m_CurrentVideo.syncState == IDVDStreamPlayer::SYNC_WAITSYNC)");
  CHECK(still < noMore && noMore < waited && waited < loop.find("if (LastMoments())"));
  CHECK(loop.find("m_lastStart.Reset();") > waited && loop.find("m_lastStart.Reset();") != std::string::npos);
  CHECK(Has(BodyOf(player, "void CVideoPlayer::FlushBuffers(double pts, bool accurate, bool sync, bool overCut)"),
            "m_lastStart.Reset();"));
  const auto use = handler.find("trace.audioResync = msg.IsAudioResync();");
  const auto skip = handler.find("const auto leftOut");
  CHECK(handler.find("CDVDMsgPlayerSeek& msg(") < use && use < skip && skip != std::string::npos);
  CHECK(Has(handler, "CSeekTrace::Request(trace), why"));

  CHECK(Has(message, "int8_t resyncVideoLevel = -1;"));
  CHECK(Has(message, "GetResyncVideoLevel() const { return m_mode.resyncVideoLevel; }"));
  const auto sample = speed.find("audioLevel <= 50 ? m_processInfo->GetLevelVQ() : -1;");
  const auto decision = speed.find("if (audioLevel <= 50 && videoLevel <= 50)");
  const auto record = speed.find("mode.resyncVideoLevel = static_cast<int8_t>(videoLevel);");
  const auto flush = speed.find("FlushBuffers(DVD_NOPTS_VALUE, true, true);", decision);
  CHECK(sample < decision && decision < record && record < flush && flush < mark);
  CHECK(Has(speed, "m_CurrentVideo.id >= 0 && videoLevel >= 0 && videoLevel <= 100"));
  CHECK(handler.find("trace.resyncVideoLevel = msg.GetResyncVideoLevel();") < skip);

  auto measured = manual;
  measured.resyncVideoLevel = 99;
  CHECK(CSeekTrace::Request(measured) == target);
  measured.audioResync = true;
  const auto full = target + reason + " (video queue 99% before flush)";
  CHECK(CSeekTrace::Request(measured) == full);
  CHECK(t.Handled(measured, 20).empty());
  measured.resyncVideoLevel = 51;
  CHECK(t.Handled(measured, 21).starts_with(full + ": "));
  CHECK(t.Shown(22, 2000000000).starts_with(target + reason + " (video queue 51% before flush): "));
  measured.resyncVideoLevel = 100;
  CHECK(t.Handled(measured, 22).empty());
  CHECK(t.Ended().starts_with(target + reason + " (video queue 100% before flush): "));
  measured.resyncVideoLevel = 101;
  CHECK(CSeekTrace::Request(measured) == target + reason);
  CHECK(t.Handled(manual, 23).empty());
  CHECK(t.Shown(24, 2000000000) == ordinary);
}

// The video after a jump, in seconds of it, with the rule of the tree (CRefill) or the whole queue as Kodi: a source of
// `rate` times the video that stops for `cut` seconds each `every` from `from` on, and what the cache holds already
// where the jump goes. How often the video stops in 30 s of it, and how long the jump took.
struct Source
{
  double rate, cut, every, from, held;
};
struct Played
{
  int stops = 0;
  double wait = -1;
};
static Played PlayOn(const Source& s, double queueSize, bool whole)
{
  constexpr double STEP = 0.02, CACHE = 38, DEMUX = 40, ANSWER = 0.05, READ = 0.1;
  constexpr uint32_t TAKES = 5000000;
  Played p;
  SOURCE_RATE::CRefill refill;
  double queue = 0, cache = s.held, sent = 0, coming = 0, played = 0, since = 0;
  bool playing = false;
  refill.Begin(queueSize, 0);
  for (double t = 0; played < 30 && t < 400; t += STEP)
  {
    const bool cut = s.cut > 0 && t >= s.from && std::fmod(t - s.from, s.every) < s.cut;
    if (t >= ANSWER && !cut && cache < CACHE)
    {
      for (coming += s.rate * STEP; coming >= READ; coming -= READ)
      {
        cache += READ;
        sent += READ;
      }
    }
    const double demuxed = std::min({cache, queueSize - queue, DEMUX * STEP});
    cache -= demuxed;
    queue += demuxed;
    const auto bytes = static_cast<int64_t>(std::llround(sent * TAKES));
    if (playing)
    {
      queue -= STEP;
      played += STEP;
      if (queue <= 0)
      {
        queue = 0;
        playing = false;
        ++p.stops;
        since = t;
        refill.RanDry();
        refill.Begin(queueSize, bytes);
      }
      continue;
    }
    // (GetCachingTimes() and HandlePlaySpeed(): what the cache holds at the rate of the source, and the queue)
    const bool enough = refill.Pass(queue, queue, bytes, TAKES, std::llround((t - since) * 1000));
    if ((sent > 0 && cache / (sent / t) + queue > queueSize) || (enough && !whole))
    {
      playing = true;
      if (p.wait < 0)
        p.wait = t;
    }
  }
  return p;
}
static void TestStops()
{
  for (const double queue : {4.0, 8.0, 16.0})
  {
    int runs = 0, more = 0, longRuns = 0, longMore = 0;
    double before = 0, now = 0;
    for (const double rate : {0.8, 1.05, 1.3, 1.6, 2.0, 2.5, 3.0, 5.0, 12.0})
      for (int eighths = 0; eighths <= 10; eighths += eighths < 4 ? 2 : 1)
        for (const double every : {7.0, 12.0, 25.0, 60.0})
        {
          const double cut = queue * eighths / 8;
          if ((cut == 0 && every != 7) || cut >= every * 0.8)
            continue;
          for (const double held : {0.0, 1.0, 2.0, 5.0})
            for (int phase = 0; phase < (cut == 0 ? 1 : 7); ++phase)
            {
              const Source source{rate, cut, every, every * phase / 7, held};
              const Played whole = PlayOn(source, queue, true);
              const Played tree = PlayOn(source, queue, false);
              (eighths <= 4 ? runs : longRuns)++;
              (eighths <= 4 ? more : longMore) += tree.stops > whole.stops;
              if (cut == 0 && held == 0 && rate >= 3)
              {
                before += whole.wait;
                now += tree.wait;
              }
            }
        }
    std::printf("queue of %.0f s: the video stops more often than with all of it waited for in %d of %d sources that "
                "stop for up to half of it, and in %d of %d that stop for longer; a jump over a source of 3 times "
                "the video or more: %.2f s, and %.2f\n",
                queue, more, runs, longMore, longRuns, before / 3, now / 3);
    CHECK(runs > 1500 && more == 0);
    CHECK(longRuns > 2500 && longMore * 80 < longRuns);
    CHECK(now < before * 0.7);
  }
}

static void TestSourceRate()
{
  namespace R = SOURCE_RATE;
  // a film of 3840x2160 at 48 frames a second, two views: about 6 MB/s (48 Mbit/s) on average
  const uint32_t film = 6000000;
  CHECK(std::fabs(R::Mbits(6000000, 1000) - 48.0) < 1e-9);
  CHECK(std::fabs(R::Mbits(27000000, 14600) - 14.794520547945206) < 1e-9);
  CHECK(R::Mbits(1000, 0) == 0.0);
  // 14.6 s of a buffering after a seek, a third of what the film takes: slower, told
  CHECK(R::Slower(14600, 29200000, film));
  // the same source for 2.9 s: not told yet
  CHECK(!R::Slower(2900, 5800000, film));
  // as fast as the film, or faster: never told
  CHECK(!R::Slower(5000, 30000000, film));
  CHECK(!R::Slower(5000, 60000000, film));
  // nothing known of the video, or of what came: not told
  CHECK(!R::Slower(5000, 1000, 0));
  CHECK(!R::Slower(5000, -1, film));
  // just below and just at what the film takes, after 3 s
  CHECK(R::Slower(3000, 17999999, film));
  CHECK(!R::Slower(3000, 18000000, film));
  // At 105% of the film average the source keeps up, even below the 110% cache target.
  CHECK(R::FileBytesPerSecond(48000000) == film);
  CHECK(!R::Slower(3000, 18900000, R::FileBytesPerSecond(48000000)));
  CHECK(R::Slower(3000, 18900000, 6600000));
  CHECK(R::FileBytesPerSecond(0) == 0 && R::FileBytesPerSecond(-1) == 0);
  CHECK(R::FileBytesPerSecond(static_cast<int64_t>(UINT32_MAX) * 8) == UINT32_MAX);
  CHECK(R::FileBytesPerSecond((static_cast<int64_t>(UINT32_MAX) + 1) * 8) == 0);
  CHECK(R::RepeatedDuring(100, 180, 120) == 80);
  CHECK(R::RepeatedDuring(100, 100, 120) == 0);
  CHECK(R::RepeatedDuring(100, 221, 120) == -1);
  CHECK(R::RepeatedDuring(100, 90, 120) == -1);
  CHECK(R::RepeatedDuring(100, UINT64_MAX, 120) == -1);
  CHECK(R::RepeatedDuring(UINT64_MAX, 100, 120) == -1);

  // the level shown while buffering: how far the queues got to playing on (2 s of 4)
  CHECK(R::Progress(1.0, 1.0, 2.0, 4.0) == 0.5);
  CHECK(R::Progress(3.0, 3.0, 2.0, 4.0) == 1.0);
  CHECK(R::Progress(0.0, 1.0, 2.0, 4.0) == 0.25); // a stream sends nothing: a full queue of the other
  CHECK(R::Progress(1.0, 3.6, 2.0, 4.0) == 3.6 / 4.0);
  CHECK(R::Progress(0.0, 0.0, 2.0, 4.0) == 0.0);
  CHECK(R::Progress(2.0, 2.0, 0.0, 0.0) == 0.0);

  // what the queues have to get to go on (#51): half of what the user chose where they fill three times as fast as
  // they are played or more; half as much to spare: half of the rest; twice as fast, or less: all of it
  for (const double queue : {4.0, 8.0, 16.0})
  {
    CHECK(R::SecondsToPlay(queue, 3.0) == queue / 2 && R::SecondsToPlay(queue, 50.0) == queue / 2);
    CHECK(std::fabs(R::SecondsToPlay(queue, 2.5) - queue * 0.75) < 1e-9);
    CHECK(R::SecondsToPlay(queue, 2.0) == queue && R::SecondsToPlay(queue, 0.5) == queue);
    CHECK(R::SecondsToPlay(queue, 0.0) == queue);
  }
  // a queue that the user made that short
  CHECK(R::SecondsToPlay(2.0, 50.0) == 2.0 && R::SecondsToPlay(0.5, 50.0) == 0.5);

  // a jump where nothing is held, 0.2 s after it, with 2 s of the video in the queues and 12 MB from the source
  constexpr uint32_t takes = 5000000;
  const auto jump = [&](double gained, int64_t sent, uint32_t needed, int64_t ms, bool dry, double held = 0.0)
  {
    R::CRefill refill;
    if (dry)
      refill.RanDry();
    refill.Begin(4.0, 700000000);
    const bool before = refill.Pass(held, held, 700000000, needed, 0);
    refill.Pass(held, held, 700000000 + 1000000, needed, 40); // what was on its way
    return !before && refill.Pass(held + gained, held + gained, 700000000 + 1000000 + sent, needed, ms);
  };
  CHECK(jump(2.0, 12000000, takes, 200, false));
  CHECK(!jump(1.9, 12000000, takes, 200, false)); // not enough yet
  CHECK(!jump(2.0, 12000000, takes, 1100, false)); // too slow
  CHECK(!jump(2.0, 0, takes, 200, false)); // the cache held them; the source sent what was on its way
  CHECK(!jump(2.0, 2500000, takes, 200, false)); // ... and little more
  CHECK(!jump(2.0, 12000000, takes, 200, true)); // the video stopped once in this file
  CHECK(!jump(2.0, 12000000, 0, 200, false)); // what the video takes is not known
  CHECK(!jump(4.0, 1000000, takes, 200, false)); // the whole queue: Kodi's rule
  CHECK(jump(2.0, 12000000, takes, 200, false, 1.5)); // from what the queues held
  CHECK(!jump(0.5, 12000000, takes, 200, false, 1.5));
  {
    R::CRefill refill;
    refill.Begin(4.0, -1);
    refill.Pass(0.0, 0.0, -1, takes, 0);
    CHECK(!refill.Pass(2.0, 2.0, -1, takes, 200)); // the cache does not count what the source sends
    CHECK(refill.Level() == 0.5);
    refill.Pass(1.0, 1.0, -1, takes, 300);
    CHECK(refill.Level() == 0.5); // it does not go back
    refill.Begin(4.0, 0);
    CHECK(refill.Level() == 0.0);
  }

  TestStops();

  const std::string player = ReadTree("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  CHECK(Has(player, "    state.cache_level =\n"
                    "        state.caching ? m_buffering.refill.Level() : std::max(0.0, std::min(1.0, cache.level));\n"));
  const std::string filled = BodyOf(player, "bool CVideoPlayer::FilledToPlay()");
  CHECK(Has(filled, "  const double low = audio < 0 || video < 0 ? high : std::min(audio, video) * level;\n"));
  CHECK(Has(filled, "  return m_buffering.refill.Pass(\n      low, high, m_buffering.sourceBytes, DemuxStreamLength() > 0 ? "
                    "m_buffering.needed : 0,\n"));
  // a video that stopped by itself waits for all of it from then on, in this file
  CHECK(Has(BodyOf(player, "void CVideoPlayer::OnInputWait(std::chrono::milliseconds waited)"),
            "    m_buffering.refill.RanDry(); // (Hades)\n"));
  const std::string caching = BodyOf(player, "void CVideoPlayer::SetCaching(ECacheState state)");
  CHECK(Has(caching, "  if (state == CACHESTATE_FLUSH || (m_caching == CACHESTATE_FULL && state != "
                     "CACHESTATE_FULL))\n    WatchBuffering(true);"));
  const std::string speed = BodyOf(player, "void CVideoPlayer::HandlePlaySpeed()");
  CHECK(Has(speed, "  if (m_caching == CACHESTATE_FULL)\n  {\n    // Hades: what the source sends while "
                   "the player buffers (SourceRate.h)\n    WatchBuffering(false);"
                   "\n    const bool filled = FilledToPlay();\n"));
  CHECK(Has(speed, "            m_sourceRead.outOfData++; // (Hades)\n            m_buffering.refill.RanDry(); // (Hades)\n"));
  // Kodi's own rule stays, for a source that fills them slower; a live one waits as before
  CHECK(Has(speed, "      if (cache.time > m_messageQueueTimeSize)\n        SetCaching(CACHESTATE_INIT);\n"));
  CHECK(Has(speed, "      else if (filled && !m_pInputStream->IsRealtime())\n        SetCaching(CACHESTATE_INIT);\n"));
  const std::string watch = BodyOf(player, "void CVideoPlayer::WatchBuffering(bool ends)");
  // (1.2.3: told only where the source is what the player waited for; what the cache took from it, SourceRate.h)
  CHECK(Has(watch, "  if (m_buffering.told || !limited || !SOURCE_RATE::Slower(ms, sent, m_buffering.fileRate))\n"
                   "    return;\n  m_buffering.told = true;"));
  const std::string demux = BodyOf(player, "bool CVideoPlayer::OpenDemuxStream()");
  CHECK(Has(demux, "  const int64_t fileBitRate =\n"
                   "      KODI::VIDEOPLAYER::FileBitRate(len, tim, m_pInputStream->IsRealtime());"));
  CHECK(Has(demux, "  CServiceBroker::GetDataCacheCore().SetFileBitRate(fileBitRate);"));
  CHECK(Has(demux, "  m_buffering.fileRate = SOURCE_RATE::FileBytesPerSecond(fileBitRate);"));
  CHECK(Has(watch, "  const double needed = SOURCE_RATE::Mbits(m_buffering.fileRate, 1000);"));
  CHECK(Has(watch, "      if (m_buffering.fileRate > 0)\n        comparison = StringUtils::Format("));
  CHECK(Has(watch, "      m_buffering.startRepeated = status.sourceRepeated;"));
  CHECK(Has(watch, "SOURCE_RATE::RepeatedDuring(m_buffering.startRepeated, status.sourceRepeated, sent);"));
  CHECK(Has(watch, "      if (counted && sent > 0 && repeated >= 0)"));
  CHECK(Has(watch, "status.sourceCounted"));
  CHECK(Has(watch, "  m_buffering.sourceBytes = counted ? bytes : -1;\n  m_buffering.needed = status.maxrate;\n"));
  CHECK(Has(watch, "      m_buffering.refill.Begin(m_messageQueueTimeSize, m_buffering.sourceBytes);\n"
                   "      m_buffering.since = now;\n"));
  CHECK(Has(watch, "position + static_cast<int64_t>(status.forward)"));
  const std::string open = BodyOf(player, "bool CVideoPlayer::OpenInputStream()");
  CHECK(Has(open, "  m_buffering = BufferingState{};"));
}

int main()
{
  TestTime();
  TestTrace();
  TestAudioResync();
  TestPending();
  TestModeChange();
  TestRelativeWhilePending();
  TestSourceRate();
  std::printf("%s: %d passed, %d failed\n", g_fail ? "FAILED" : "PASSED", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
