// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// A pause of decoded sound (PCM) keeps its sound (PcmPause.h). The player is as Kodi's
// (PlayerStart): the stream made paused and fed to three quarters of its cache, the clock started at
// the pts after the last frame given less the delay that the stream tells; a pause stops the clock
// and then the stream; a resume starts both; the player moves its clock by the error that the engine
// tells when it is over 50 ms (CVideoPlayerAudio, SYNC_DISCON); a seek stops the clock, flushes and
// pauses the stream, feeds it again and starts as at a start. Every frame of the stream carries its
// number (left: n / 2^19; right: 0.5), so what the simulated device plays says which frame plays when,
// through a resampler too. For each pause: nothing of the stream is lost or played twice, what plays
// with the picture stopped is the time the pause takes to reach the device (on an output that can
// take back what it holds: ALSA; on one that cannot, what it holds, as before), the first frame after
// the resume plays where the picture is, within a millisecond, and the player never moves its clock.
#include "engine.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace
{
constexpr double SCALE = 524288.0;
// what the device keeps at a pause where it gives back (PcmPause.h, HOLD_KEEP_MS), and so what may
// play with the picture stopped at most
constexpr double KEEP_MS = 5.0;
constexpr double HEARD_MAX_MS = KEEP_MS + 1.0 + REACTION_MAX_MS;

// a clock with its history: what it said at any time of the run
class HistClock : public IAEClockCallback
{
public:
  double GetClock() override
  {
    if (m_heldMs > 0 && SoundGiven(m_heldFrom) >= m_heldAfter)
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(m_heldMs.exchange(0)));
    std::lock_guard<std::mutex> l(m_lock);
    return Value(NowMs());
  }
  // The engine is held up for ms, once, as it reads this clock with that much sound (ms) given to the output since from
  void HoldReader(double from, double after, double ms) { m_heldFrom = from, m_heldAfter = after, m_heldMs = ms; }
  bool HoldsReader() const { return m_heldMs > 0; }
  double GetClockSpeed() override { return 1.0; }
  void Set(double v, bool run)
  {
    std::lock_guard<std::mutex> l(m_lock);
    m_seg.push_back({NowMs(), v, run});
  }
  void Run(bool run)
  {
    std::lock_guard<std::mutex> l(m_lock);
    const double t = NowMs();
    m_seg.push_back({t, Value(t), run});
  }
  void Move(double by)
  {
    std::lock_guard<std::mutex> l(m_lock);
    const double t = NowMs();
    const bool run = !m_seg.empty() && m_seg.back().run;
    m_seg.push_back({t, Value(t) + by, run});
  }
  double At(double t)
  {
    std::lock_guard<std::mutex> l(m_lock);
    return Value(t);
  }

private:
  struct Seg
  {
    double t, v;
    bool run;
  };
  double Value(double t) const
  {
    const Seg* s = nullptr;
    for (const Seg& x : m_seg)
    {
      if (x.t > t)
        break;
      s = &x;
    }
    if (!s)
      return m_seg.empty() ? 0 : m_seg.front().v;
    return s->run ? s->v + t - s->t : s->v;
  }
  static double SoundGiven(double from)
  {
    double ms = 0;
    for (const Piece& p : Device::Get().Pieces())
      if (p.writtenAt >= from && Sounds(p))
        ms += p.ms;
    return ms;
  }
  std::mutex m_lock;
  std::vector<Seg> m_seg;
  std::atomic<double> m_heldFrom{0}, m_heldAfter{0}, m_heldMs{0};
};

// the player: its audio thread feeds the stream 10 ms at a time, and takes the orders between them
class Player
{
public:
  Player(IAEStream* s, unsigned int rate, HistClock& c, double pts)
    : m_s(s), m_rate(rate), m_chunk(rate / 100), m_clock(c)
  {
    m_segments.push_back({0, pts});
    m_thread = std::thread([this] { Loop(); });
  }
  ~Player()
  {
    m_stop = true;
    m_thread.join();
  }
  double Start()
  {
    const double end = NowMs() + 3000;
    while (NowMs() < end)
    {
      {
        std::lock_guard<std::mutex> l(m_mutex);
        if (m_done == 0 && m_s->GetCacheTime() >= 0.75 * m_s->GetCacheTotal())
        {
          m_clock.Set(NextPts() - StartDelay(m_s) * 1000, true);
          m_s->Resume();
          m_running = true;
          return NowMs();
        }
      }
      std::this_thread::sleep_for(1ms);
    }
    return -1;
  }
  // the same with a slow source: it has given this much sound by then (ms), and gives no more for a while
  double StartWith(double givenMs, double heldMs)
  {
    double started = -1;
    for (const double end = NowMs() + 3000; started < 0 && NowMs() < end;)
    {
      std::this_thread::sleep_for(1ms);
      std::lock_guard<std::mutex> l(m_mutex);
      if (m_done != 0 || m_s->GetCacheTime() * 1000 < givenMs)
        continue;
      m_feed = false;
      m_clock.Set(NextPts() - StartDelay(m_s) * 1000, true);
      m_s->Resume();
      m_running = true;
      started = NowMs();
    }
    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(heldMs));
    std::lock_guard<std::mutex> l(m_mutex);
    m_feed = true;
    return started;
  }
  double Pause()
  {
    std::lock_guard<std::mutex> l(m_mutex);
    const double t = NowMs();
    m_clock.Run(false);
    m_s->Pause();
    m_running = false;
    m_feed = false;
    return t;
  }
  double Resume()
  {
    std::lock_guard<std::mutex> l(m_mutex);
    const double t = NowMs();
    m_clock.Run(true);
    m_s->Resume();
    m_running = true;
    m_feed = true;
    return t;
  }
  // the film runs out of data: no more is fed until a resume; returns how much of the sound is still to play (ms)
  double RunDry()
  {
    std::lock_guard<std::mutex> l(m_mutex);
    m_feed = false;
    return m_s->GetDelay() * 1000;
  }
  // a seek: the frames go on from pts; returns when the order was given (between: until when the thread of the player
  // is switched out between the flush and the pause that follows it)
  double Seek(double pts, const std::function<void()>& between = {})
  {
    std::lock_guard<std::mutex> l(m_mutex);
    const double t = NowMs();
    m_clock.Run(false);
    m_s->Flush();
    if (between)
      between();
    m_s->Pause();
    m_running = false;
    m_done = 0;
    m_seekFrom = m_next;
    m_segments.push_back({m_next, pts});
    m_feed = true;
    return t;
  }
  // the pts of frame n (fractional through a resampler)
  double PtsOf(double n)
  {
    std::lock_guard<std::mutex> l(m_mutex);
    const Segment* s = &m_segments.front();
    for (const Segment& x : m_segments)
      if (x.from <= n)
        s = &x;
    return s->pts + (n - s->from) * 1000.0 / m_rate;
  }
  long SeekFrom()
  {
    std::lock_guard<std::mutex> l(m_mutex);
    return m_seekFrom;
  }
  std::vector<std::pair<double, double>> Moves()
  {
    std::lock_guard<std::mutex> l(m_mutex);
    return m_moves;
  }
  // what the engine told of the sync, each time it told something new
  struct Told
  {
    double at, error;
    int state;
  };
  std::vector<Told> AllTold()
  {
    std::lock_guard<std::mutex> l(m_mutex);
    return m_told;
  }

private:
  double NextPts() const
  {
    const Segment& s = m_segments.back();
    return s.pts + static_cast<double>(m_next - s.from) * 1000.0 / m_rate;
  }
  void Loop()
  {
    std::vector<float> pcm(m_chunk * 2);
    unsigned int errortime = 0;
    while (!m_stop)
    {
      {
        std::lock_guard<std::mutex> l(m_mutex);
        if (m_running)
        {
          const CAESyncInfo info = m_s->GetSyncInfo();
          if (info.errortime != errortime)
          {
            errortime = info.errortime;
            m_told.push_back({NowMs(), info.error, static_cast<int>(info.state)});
            // (CAudioSinkAE::AddPackets(): what is not in sync yet has no error)
            if (info.state == CAESyncInfo::SYNC_INSYNC && std::fabs(info.error) > 50)
            {
              m_clock.Move(info.error);
              m_moves.emplace_back(NowMs(), info.error);
            }
          }
        }
        if (m_feed)
          Feed(pcm);
      }
      std::this_thread::sleep_for(1ms);
    }
  }
  void Feed(std::vector<float>& pcm)
  {
    if (m_done == 0)
    {
      if (m_s->GetSpace() < m_chunk * 8)
        return;
      for (unsigned int i = 0; i < m_chunk; ++i)
      {
        pcm[2 * i] = static_cast<float>((m_next + i + 1) / SCALE);
        pcm[2 * i + 1] = 0.5f;
      }
    }
    IAEStream::ExtData ext;
    ext.pts = NextPts();
    const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(pcm.data())};
    const unsigned int n = m_s->AddData(planes, m_done, m_chunk - m_done, m_done ? nullptr : &ext);
    m_done += n;
    if (m_done >= m_chunk)
    {
      m_done = 0;
      m_next += m_chunk;
    }
  }

  struct Segment
  {
    long from;
    double pts;
  };
  IAEStream* m_s;
  unsigned int m_rate, m_chunk;
  HistClock& m_clock;
  std::vector<Segment> m_segments;
  long m_next = 0, m_seekFrom = -1;
  unsigned int m_done = 0;
  bool m_running = false, m_feed = true;
  std::vector<std::pair<double, double>> m_moves;
  std::vector<Told> m_told;
  std::mutex m_mutex;
  std::atomic<bool> m_stop{false};
  std::thread m_thread;
};

// a frame of the stream that the device played: when, and which (in frames of the stream)
struct Frame
{
  double at;
  double n;
};
std::vector<Frame> Played(std::vector<Piece> pieces, unsigned int& outRate)
{
  std::sort(pieces.begin(), pieces.end(),
            [](const Piece& a, const Piece& b) { return a.playsAt < b.playsAt; });
  std::vector<Frame> f;
  for (const Piece& p : pieces)
  {
    if (p.raw || p.frameSize < 8)
      continue;
    outRate = p.rate;
    const size_t frames = p.data.size() / p.frameSize;
    for (size_t j = 0; j < frames; ++j)
    {
      float l, r;
      memcpy(&l, &p.data[j * p.frameSize], 4);
      memcpy(&r, &p.data[j * p.frameSize + 4], 4);
      if (r > 0.25f)
        f.push_back({p.playsAt + j * 1000.0 / p.rate, l * SCALE - 1});
    }
  }
  return f;
}

struct PauseSeen
{
  double heardMs = 0; // of the stream after the pause and before the resume
  double lostMs = 0; // frames of the stream skipped, in its time
  long twice = 0; // frames of the stream that played again (or went back)
  double errBefore = 0; // the last frame before the pause against the picture
  double errFirst = 0; // the first frame after the resume against the picture
  double firstAfterMs = -1; // when it played, after the order to resume
  double pictureMs = 0; // what the picture moved from the pause until it played
  double maxDev = 0; // the largest step from a frame to the next one, less the step of the rates
  bool sound = false;
};

// what the device played around a pause (from 300 ms before it to 1200 ms after the resume)
PauseSeen See(const std::vector<Frame>& f,
              double tPause,
              double tResume,
              Player& player,
              HistClock& clock,
              unsigned int inRate,
              unsigned int outRate,
              double tolerance)
{
  PauseSeen s;
  const double step = static_cast<double>(inRate) / outRate;
  const Frame* prev = nullptr;
  const Frame* first = nullptr;
  long heard = 0;
  for (const Frame& x : f)
  {
    if (x.at < tPause - 300 || x.at > tResume + 1200)
      continue;
    if (x.at < tPause)
      s.errBefore = player.PtsOf(x.n) - clock.At(x.at);
    else if (x.at < tResume)
      heard++;
    else if (!first)
      first = &x;
    if (prev)
    {
      const double d = x.n - prev->n;
      s.maxDev = std::max(s.maxDev, std::fabs(d - step));
      if (d > step + tolerance)
        s.lostMs += (d - step) * 1000.0 / inRate;
      else if (d < step - tolerance)
        s.twice++;
    }
    prev = &x;
  }
  s.heardMs = heard * 1000.0 / outRate;
  if (first)
  {
    s.sound = true;
    s.errFirst = player.PtsOf(first->n) - clock.At(first->at);
    s.firstAfterMs = first->at - tResume;
    s.pictureMs = clock.At(first->at) - clock.At(tPause);
  }
  return s;
}

struct Case
{
  const char* name;
  unsigned int rate; // of the stream
  int keepAlive; // minutes
  bool fixed48k = false; // the output at 48 kHz whatever the stream (a resampler between)
  bool syncResample = false; // the sync by resampling (SetResampleMode)
  bool takeBack = true; // the output gives back what it holds (ALSA)
  double keepMs = 1.0; // but this much of what it holds (more: through a plugin that cannot rewind)
  bool placed = false; // "Place sound at its start" (expert setting)
  // the player moved its running clock by this much (ms) before each pause, as it follows a start
  // that was off (CVideoPlayerAudio, SYNC_DISCON)
  double movedMs = 0;
};
} // namespace

// The figures of the engine (CActiveAE::m_stats, protected), read through a pointer to the member
// that a class derived from the engine may name
struct EngineFigures : ActiveAE::CActiveAE
{
  static ActiveAE::CEngineStats& Of(ActiveAE::CActiveAE& ae) { return ae.*(&EngineFigures::m_stats); }
};

// What the engine said that it left out at each resume (CActiveAE::ResumePcmStream()), ms: the sound
// that the picture is past, as it moved on for longer before the engine heard of the resume than the
// sound had after the pause (a loaded host). No more than that, on an output that gives back what it
// holds.
std::vector<double> SaidLeftOut(bool takeBack)
{
  std::vector<double> resumes;
  std::lock_guard<std::mutex> l(TestLogLock());
  for (auto& [level, line] : TestLog())
  {
    if (line.find("the PCM stream resumes after ") == std::string::npos ||
        line.find("ms where it stopped") == std::string::npos)
      continue;
    double played = 0, moved = 0, past = 0;
    if (const size_t a = line.find("where the picture reaches them ("); a != std::string::npos)
      EXPECT_EQ(sscanf(line.c_str() + a,
                       "where the picture reaches them (%lf ms played with the picture stopped, the "
                       "picture moved %lf ms",
                       &played, &moved),
                2);
    if (const size_t a = line.find("the picture is past "); a != std::string::npos)
      EXPECT_EQ(sscanf(line.c_str() + a, "the picture is past %lf ms of it", &past), 1);
    if (takeBack)
      EXPECT_LE(past, std::max(0.0, moved - played) + 0.05) << "sound left out that was not late";
    resumes.push_back(past);
  }
  return resumes;
}

// what the sink said of each resume (CActiveAESink::OutputResumeGapPcm()): how late, ms, it put the
// first frame kept, the silence that it could not take back
std::vector<double> SaidLate()
{
  std::vector<double> resumes;
  std::lock_guard<std::mutex> l(TestLogLock());
  for (auto& [level, line] : TestLog())
  {
    const size_t a = line.find("the PCM stream resumes after ");
    if (a == std::string::npos || line.find("ms of silence") == std::string::npos)
      continue;
    double gap = 0, ahead = 0, since = 0, device = 0, took = 0;
    if (sscanf(line.c_str() + a,
               "the PCM stream resumes after %lf ms of silence (what played with the picture "
               "stopped less what the picture moved, %lf ms; %lf ms since; the device held %lf "
               "ms, %lf ms",
               &gap, &ahead, &since, &device, &took) == 5)
      resumes.push_back(gap > 0 ? 0.0 : std::max(0.0, device - took - (ahead - since)));
  }
  return resumes;
}
// where a place may play against the picture once it is found, ms
constexpr double START_MS = 5.0;

struct PausePcm : EngineTest
{
  void Fresh(const Case& c)
  {
    TearDown();
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, c.keepAlive);
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      TestLog().clear();
    }
    SetUp();
    Device::Get().takeBack = c.takeBack;
    Device::Get().keepMs = c.keepMs;
    if (c.fixed48k || c.placed)
    {
      // (the settings before the engine starts)
      m_ae->Shutdown();
      m_ae.reset();
      if (c.fixed48k)
        s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_FIXED);
      if (c.placed)
        s->SetBool("audiooutput.hadesplacestart", true);
      m_ae = std::make_unique<ActiveAE::CActiveAE>();
      m_ae->Start();
    }
  }
  void TearDown() override
  {
    // (the stream goes before its clock: the engine reads the clock as long as the stream is there)
    EngineTest::TearDown();
    m_clock.reset();
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
    Device::Get().takeBack = true;
  }
  HistClock& NewClock()
  {
    m_clock = std::make_unique<HistClock>();
    return *m_clock;
  }
  std::unique_ptr<HistClock> m_clock;
  IAEStream* Make(const Case& c, HistClock& clock)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = c.rate;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    m_stream = m_ae->MakeStream(f, AESTREAM_PAUSED, &clock);
    if (m_stream && c.syncResample)
      m_stream->SetResampleMode(1);
    return m_stream.get();
  }
  // What a seek while paused finds in the sink as its pause, which follows the flush, gets there: that is up to the
  // host, whose threads run in any order
  enum class SinkAtThePause
  {
    ANY,
    FULL, // the output has filled up with its silence
    BEFORE_ITS_WRITE, // the sink has written nothing yet
    IN_ITS_WRITE, // it is in its first write, and the engine waits for it: the player goes on meanwhile
  };
  // a seek while paused, the sink's first write after the flush that late (ms)
  void Seeks(const Case& c, double sinkLateMs = 0, SinkAtThePause sink = SinkAtThePause::ANY);
  void RapidPauses(const Case& c);
  void Stepped(const Case& c, int frames, double engineHeldMs = 0, double thenMs = 0, const char* at = "below threshold of",
               double sinkHeldMs = 0, double soundMs = 0);
  void RapidSeeks(const Case& c);
  void Rebuffered(const Case& c, double leftMs, double engineHeldMs = 0, double thenMs = 0);
  void Overtaken(const Case& c, int times, double mostMs);
  void Reopened(const Case& c, int playedMs, int closedMs, bool inPause = false);
  void StartsOff(const Case& c, double aheadMs);
  double m_within{30}; //!< StartsOff(): what may be left of the error at the end (ms)
  // pauses of these lengths (ms), each after `between` ms of sound; every one checked
  void Pauses(const Case& c, const std::vector<int>& pauses, int between = 1500)
  {
    Fresh(c);
    HistClock& clock = NewClock();
    clock.Set(10000, false);
    IAEStream* stream = Make(c, clock);
    ASSERT_TRUE(stream);
    std::vector<std::pair<double, double>> at;
    std::vector<std::pair<double, double>> moves;
    {
      Player player(stream, c.rate, clock, 10000);
      ASSERT_GT(player.Start(), 0) << c.name << ": the player did not start";
      for (const int ms : pauses)
      {
        if (c.movedMs != 0)
        {
          std::this_thread::sleep_for(300ms);
          clock.Move(c.movedMs);
          std::this_thread::sleep_for(std::chrono::milliseconds(between - 300));
        }
        else
          std::this_thread::sleep_for(std::chrono::milliseconds(between));
        const double tPause = player.Pause();
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        at.emplace_back(tPause, player.Resume());
      }
      std::this_thread::sleep_for(1500ms);
      moves = player.Moves();
      unsigned int outRate = 0;
      const auto f = Played(Device::Get().Pieces(), outRate);
      ASSERT_GT(outRate, 0u) << c.name << ": nothing played";
      // (a resampler between: the frames are read through its filter, which moves each one by up to
      // 0.3 of a frame; a frame lost or played twice moves it by a whole one)
      const double step = static_cast<double>(c.rate) / outRate;
      const double tolerance = outRate == c.rate && !c.syncResample ? 0.001 : step / 2;
      std::vector<double> resumes = SaidLate();
      if (resumes.size() != at.size())
        resumes.clear();
      const std::vector<double> past = SaidLeftOut(c.takeBack && c.keepMs < KEEP_MS);
      // what the engine said of each pause (CActiveAE::HoldPcmStream()): what plays with the picture
      // stopped, and of it the time until the output stopped
      std::vector<std::pair<double, double>> holds;
      {
        std::lock_guard<std::mutex> l(TestLogLock());
        for (auto& [level, line] : TestLog())
        {
          const size_t a = line.find("the PCM stream is paused: ");
          double kept = 0, given = 0, told = 0, stopping = 0;
          if (a != std::string::npos &&
              sscanf(line.c_str() + a,
                     "the PCM stream is paused: %lf ms of its sound that the output had not played "
                     "are kept for the resume (%lf ms of them given back by the device); %lf ms play "
                     "with the picture stopped (%lf until the output stopped",
                     &kept, &given, &told, &stopping) == 4)
            holds.emplace_back(told, stopping);
        }
      }
      for (size_t i = 0; i < at.size(); ++i)
      {
        const PauseSeen s =
            See(f, at[i].first, at[i].second, player, clock, c.rate, outRate, tolerance);
        int movesAfter = 0;
        for (const auto& [t, by] : moves)
          if (t >= at[i].first)
          {
            movesAfter++;
            printf("PCMPAUSE %s pause %zu: the player moved its clock by %+.2f ms, %.1f ms after the "
                   "resume\n",
                   c.name, i + 1, by, t - at[i].second);
          }
        printf("PCMPAUSE %s pause %zu of %d ms: heard with the picture stopped %.2f ms; lost %.2f ms; "
               "played twice %ld; after the resume the sound starts %.2f ms later, %.2f ms of picture "
               "without sound; the first frame %+.3f ms against the picture (before the pause "
               "%+.3f ms); the player moved its clock %d times; steps off by %.4f frames at most\n",
               c.name, i + 1, pauses[i], s.heardMs, s.lostMs, s.twice, s.firstAfterMs,
               s.pictureMs - s.heardMs, s.errFirst, s.errBefore, movesAfter, s.maxDev);
        if (getenv("PP_TOLD"))
        {
          int shown = 0;
          for (const auto& t : player.AllTold())
            if (t.at >= at[i].first - 1100 && t.at <= at[i].second + 1500 && shown++ < 16)
              printf("PCMPAUSE   told %+9.1f ms from the resume: error %+8.3f, state %d\n",
                     t.at - at[i].second, t.error, t.state);
          std::lock_guard<std::mutex> l(TestLogLock());
          for (auto& [level, line] : TestLog())
            if (line.find("PCM stream") != std::string::npos ||
                line.find("SyncStream") != std::string::npos)
              printf("PCMPAUSE   log %s\n", line.c_str());
        }
        ASSERT_TRUE(s.sound) << c.name << ": no sound after resume " << i + 1;
        const double leftOut = i < past.size() ? past[i] : 0.0;
        EXPECT_LE(s.lostMs, leftOut > 0 ? leftOut + 0.05 : 0.0) << c.name << ": sound lost at pause " << i + 1;
        EXPECT_LE(leftOut, REACTION_MAX_MS) << c.name << ": the resume reached the engine late";
        EXPECT_EQ(s.twice, 0) << c.name << ": sound played twice at pause " << i + 1;
        // The pause moves the sound against the picture by less than a millisecond, as it was
        // before it (a start on a closed output may have left it off, PlayerStart: not this test's).
        // The sink can only be late by what the resume took longer to reach it than the pause did
        // (the picture moves from the order, the sound from when the sink has it), which it says in
        // its line: that much more is allowed late, never ahead, and it is bounded.
        const double late = i < resumes.size() ? resumes[i] : 0.0;
        printf("PCMPAUSE %s pause %zu: the sink said it resumed %.3f ms late\n", c.name, i + 1,
               late);
        EXPECT_LE(s.errFirst - s.errBefore, 1.0) << c.name << ": the resume against the picture";
        EXPECT_GE(s.errFirst - s.errBefore, -1.0 - late)
            << c.name << ": the resume against the picture";
        EXPECT_LE(late, REACTION_MAX_MS) << c.name << ": the resume reached the sink late";
        // (a start that the player's clock had to follow, 50 ms off under load, is followed after
        // the pause as before it: not the pause's)
        if (std::fabs(s.errBefore) < 25)
          EXPECT_EQ(movesAfter, 0) << c.name << ": the clock of the picture moved";
        // What played with the picture stopped is what the engine says (the time the pause took to
        // stop the output, and what the device kept), and the device kept only HOLD_KEEP_MS where
        // it gives back
        const double told = i < holds.size() ? holds[i].first : -1;
        const double stopping = i < holds.size() ? holds[i].second : -1;
        printf("PCMPAUSE %s pause %zu: the engine said %.1f ms play with the picture stopped, %.1f "
               "until the output stopped\n",
               c.name, i + 1, told, stopping);
        ASSERT_EQ(holds.size(), at.size()) << c.name << ": a pause that was not held";
        EXPECT_NEAR(s.heardMs, told, 1.0) << c.name << ": played with the picture stopped";
        EXPECT_LE(stopping, REACTION_MAX_MS) << c.name << ": the pause reached the output late";
        if (c.takeBack && c.keepMs < KEEP_MS)
          EXPECT_LE(told - stopping, KEEP_MS + 0.5) << c.name << ": what the device kept";
        else
          // (it plays out what it holds, 200 ms, as before)
          EXPECT_LE(told - stopping, 200.0) << c.name;
      }
      // and the sink waited for room itself, where a pause or a resume stops the wait: no write of
      // it found the device short of room. A write that waits in the device holds a pause or a
      // resume that comes meanwhile for what is left of the wait, up to a period (50 ms here): the
      // measures of the sound above take it only where that is past the bound of the host's load
      if (c.takeBack)
        EXPECT_LE(Device::Get().roomWaitMaxMs.load(), 1.0)
            << c.name << ": a write of the sink waited in the device for room";
    }
  }
};

TEST_F(PausePcm, Keeps48k)
{
  Pauses({"PCM 48 kHz", 48000, 1}, {1000});
}

TEST_F(PausePcm, Keeps44k1)
{
  Pauses({"PCM 44.1 kHz", 44100, 1}, {1000});
}

TEST_F(PausePcm, Keeps44k1ResampledTo48k)
{
  Case c{"PCM 44.1 kHz out at 48 kHz", 44100, 1};
  c.fixed48k = true;
  Pauses(c, {1000});
}

// The player moved its clock back before the pause, as it does to follow a start that was 50 ms
// off on a loaded host: the engine took the clock that ran less than the time since its reading as
// one that had stood still, and that stand stayed in every reading after it. The pause then counted
// that much more as played with the picture stopped, and the sound came back that much late.
TEST_F(PausePcm, KeepsAfterThePlayerMovedItsClock)
{
  Case c{"PCM 48 kHz, the clock moved back before", 48000, 1};
  c.movedMs = -30;
  Pauses(c, {1000});
}

TEST_F(PausePcm, KeepsWithTheSyncByResampling)
{
  Case c{"PCM 48 kHz, sync by resampling", 48000, 1};
  c.syncResample = true;
  // (paused before the first average of the sync in step: from the first ratio that the sync sets,
  // the engine reads the stream 50 ms behind where it plays, with or without a pause, Kodi
  // eeb6cf5 as well; not this test's)
  Pauses(c, {1000}, 600);
}

TEST_F(PausePcm, KeepsWithoutKeepAlive)
{
  // (the output is drained and stopped while paused)
  Pauses({"PCM 48 kHz, device not kept alive", 48000, 0}, {1000});
}

TEST_F(PausePcm, ShortAndLongPausesInARow)
{
  Pauses({"PCM 48 kHz, pauses in a row", 48000, 1}, {20, 150, 1000, 60}, 400);
}

TEST_F(PausePcm, KeepsOnAnOutputThatCannotGiveBack)
{
  Case c{"PCM 48 kHz, output that cannot give back", 48000, 1};
  c.takeBack = false;
  Pauses(c, {1000});
}

TEST_F(PausePcm, KeepsOnAnOutputThatGivesBackNothing)
{
  // (it can, but gives back nothing: ALSA through a plugin that cannot rewind)
  Case c{"PCM 48 kHz, output that gives back nothing", 48000, 1};
  c.keepMs = 1000;
  Pauses(c, {1000});
}

TEST_F(PausePcm, KeepsWithThePlacedStart)
{
  Case c{"PCM 48 kHz, placed start", 48000, 1};
  c.placed = true;
  Pauses(c, {1000});
}

TEST_F(PausePcm, KeepsWhenTheOutputWasClosed)
{
  // not kept alive: drained at once, closed after 10 s
  Pauses({"PCM 48 kHz, output closed while paused", 48000, 0}, {11000});
}

TEST_F(PausePcm, LongerThanKeepAlive)
{
  // kept alive for a minute (Kodi's default): the output stays open for as long as the pause lasts
  // (CActiveAESink::SetSilenceTimer(); engine_pause_long.cpp)
  Pauses({"PCM 48 kHz, paused longer than kept alive", 48000, 1}, {61000});
}

// a seek while paused: nothing of where it was plays after the seek, and the new place starts as a
// seek has it, where the picture is
TEST_F(PausePcm, SeekWhilePaused)
{
  Seeks({"PCM 48 kHz, seek while paused", 48000, 1});
}

// and when the sink's first write after the flush lands 250 ms late (its thread switched out on a
// loaded host): the sound starts that much later, and the picture follows it. The engine took the
// output to run from the flush on, as the write began: every reading of the first average took the
// sound to start at once, the start was handed to the player's clock as in time, and the new place
// played 216 ms behind the picture (with ThreadSanitizer on a loaded host, 212 ms in a run of the
// test above).
// What the engine measures then is what the output is late by, 215 ms, and it has to be: it is what the picture is
// moved by. The device plays nothing yet, nor for 100 ms more (two periods of silence come first), and from its
// first frame on the sound is where the picture is.
// What makes it right is checked as well: the output counted as stopped from the flush until the device took the
// sink's first write after it, and started when it did (CEngineStats::SinkFlushed(), SinkStarts()).
TEST_F(PausePcm, SeekWhilePausedWithTheSinkLate)
{
  Seeks({"PCM 48 kHz, seek while paused, the sink 250 ms late", 48000, 1}, 250, SinkAtThePause::BEFORE_ITS_WRITE);
}

// and when the sink is in that late write as the pause of the seek reaches it: the engine waits for the sink, and
// the player, which had the buffers of the stream already, fills them and starts its clock meanwhile. The engine
// hears of that once the write has landed, and its first average ends as the sound starts, or a period after: the
// picture follows it then, and the sound goes on as it was
TEST_F(PausePcm, SeekWhilePausedWithTheSinkInALateWrite)
{
  Seeks({"PCM 48 kHz, seek while paused, the sink in a write 250 ms late", 48000, 1}, 250,
        SinkAtThePause::IN_ITS_WRITE);
}

// and when the output has filled up with its own silence by the time the pause that follows the flush reaches it (the
// player's thread switched out in between): the pause empties the engine and not the device, which holds 200 ms. The
// engine took it to hold nothing until the sink's next write ended, a period later, which was after the first measures
// of the new place: it heard the sound 113 ms ahead, put silence before it, and left it 100 ms late in some runs
TEST_F(PausePcm, SeekWhilePausedWithTheOutputFull)
{
  Seeks({"PCM 48 kHz, seek while paused, the output full", 48000, 1}, 0, SinkAtThePause::FULL);
}

// A seek through a room correction that needs 340 ms of sound before the first of it comes out, and a slow source: it
// has given 250 ms when the picture starts, and gives no more for 400 ms. The start is measured once the correction has
// all that it needs: it is known then how late the sound is, the player's clock moves to it before any of it is heard,
// and it starts with its first frame. Measured at its first packet it had a place that was past by the time that the
// sound was there, and the sink left out the beginning.
TEST_F(PausePcm, SeekFromASlowSourceThroughARoomCorrection)
{
  Case c{"PCM 48 kHz, seek from a slow source through a room correction", 48000, 1};
  c.placed = true;
  Fresh(c);
  ASSERT_TRUE(DelayingRoom(340));
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  std::this_thread::sleep_for(1500ms);
  player.Pause();
  std::this_thread::sleep_for(300ms);
  const size_t moves = player.Moves().size();
  player.Seek(60000);
  const double tStart = player.StartWith(250, 400);
  ASSERT_GT(tStart, 0);
  std::this_thread::sleep_for(2000ms);
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  const long seekFrom = player.SeekFrom();
  double first = -1, firstError = 0, worst = 0, lost = 0;
  for (const Frame& x : f)
  {
    if (x.n < seekFrom || x.at < tStart || x.at > tStart + 1700)
      continue;
    const double error = player.PtsOf(x.n) - clock.At(x.at);
    if (first < 0)
      first = x.at, firstError = error, lost = (x.n - seekFrom) * 1000 / c.rate;
    worst = std::max(worst, std::fabs(error));
  }
  const auto moved = player.Moves();
  printf("PCMSLOW: the new place starts %.1f ms after the picture without the first %.2f ms, %+.2f ms against it, %.2f ms "
         "at most; the player moved its clock %zu times (%.1f ms before the first of the sound, by %+.1f ms)\n",
         first - tStart, lost, firstError, worst, moved.size() - moves, moved.size() > moves ? first - moved[moves].first : 0,
         moved.size() > moves ? moved[moves].second : 0);
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("PCMSLOW   log %s\n", line.c_str());
  }
  ASSERT_GT(first, tStart + 400) << "the correction had all that it needs before";
  EXPECT_LE(worst, 5.0);
  EXPECT_NEAR(0, lost, 0.01);
  ASSERT_EQ(moved.size(), moves + 1);
  EXPECT_LT(moved[moves].first, first) << "the clock of the picture moved with the sound under way";
}

// what the engine measured at its starts, ms, in order
static std::vector<double> AverageErrors()
{
  std::vector<double> v;
  const std::string text = "average error of ";
  std::lock_guard<std::mutex> l(TestLogLock());
  for (auto& [level, line] : TestLog())
    if (const size_t at = line.find(text); at != std::string::npos)
      v.push_back(strtod(line.c_str() + at + text.size(), nullptr));
  return v;
}

void PausePcm::Seeks(const Case& c, double sinkLateMs, SinkAtThePause sink)
{
  Fresh(c);
  Device::Get().lateAfterFlushMs = sinkLateMs;
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  std::this_thread::sleep_for(1500ms);
  const double tPause = player.Pause();
  std::this_thread::sleep_for(500ms);
  const size_t measured = AverageErrors().size();
  std::function<void()> between;
  if (sink == SinkAtThePause::FULL)
    between = [] { EXPECT_TRUE(WaitDeviceHolds(150)); };
  else if (sink == SinkAtThePause::BEFORE_ITS_WRITE)
    SinkTakesThePauseAfterItsFlush();
  else if (sink == SinkAtThePause::IN_ITS_WRITE)
    between = [&]
    {
      const double room = 0.9 * stream->GetCacheTotal() * c.rate;
      EXPECT_TRUE(WaitFor([&] { return !Device::Get().lateNext && stream->GetSpace() >= room; }, 200))
          << "the sink did not begin its write, or the stream has no room";
    };
  const double tSeek = player.Seek(60000, between);
  const double tStart = player.Start();
  ASSERT_GT(tStart, 0);
  std::this_thread::sleep_for(1500ms);
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  const long seekFrom = player.SeekFrom();
  double oldAfter = 0, heard = 0;
  const Frame* firstNew = nullptr;
  for (const Frame& x : f)
  {
    if (x.n < seekFrom)
    {
      heard += x.at >= tPause ? 1000.0 / outRate : 0;
      oldAfter += x.at >= tSeek ? 1000.0 / outRate : 0;
    }
    else if (!firstNew)
      firstNew = &x;
  }
  ASSERT_TRUE(firstNew) << "no sound after the seek";
  const double err = player.PtsOf(firstNew->n) - clock.At(firstNew->at);
  printf("PCMPAUSE %s: heard with the picture stopped %.2f ms, of the old place after the seek "
         "%.2f ms; the new place starts %.2f ms after the seek, %+.3f ms against the picture\n",
         c.name, heard, oldAfter, firstNew->at - tSeek, err);
  if (sinkLateMs > 0)
    EXPECT_GE(firstNew->at - tSeek, sinkLateMs) << "the sink was not late";
  EXPECT_LE(heard, HEARD_MAX_MS);
  EXPECT_EQ(oldAfter, 0.0);
  const auto errors = AverageErrors();
  if (sinkLateMs <= 0)
  {
    EXPECT_LE(std::fabs(err), 1.0);
    for (size_t i = measured; i < errors.size(); ++i)
      EXPECT_LE(std::fabs(errors[i]), 5.0) << "the new place was measured off the picture";
  }
  else
  {
    // The new place would have started this far from the picture, had the player left its clock as it set it: that is
    // what the engine has to measure, and the player to move its clock by
    const double due = player.PtsOf(firstNew->n) - (clock.At(tStart) + firstNew->at - tStart);
    double told = 0, followed = tStart;
    for (const auto& [at, by] : player.Moves())
      if (at >= tSeek && told == 0)
        followed = at, told = by;
    double worst = 0;
    for (const Frame& x : f)
      if (x.n >= seekFrom && x.at >= followed)
        worst = std::max(worst, std::fabs(player.PtsOf(x.n) - clock.At(x.at)));
    printf("PCMPAUSE %s: the player started its clock %.2f ms after the seek, and the new place %+.3f ms from the "
           "picture by it; told %+.3f ms, it moved the picture %.2f ms after the seek, %.2f ms before the sound; "
           "%.3f ms from it at most from there on\n",
           c.name, tStart - tSeek, due, told, followed - tSeek, firstNew->at - followed, worst);
    ASSERT_EQ(errors.size(), measured + 1) << "measures of the new place";
    EXPECT_LE(std::fabs(errors[measured] - due), 1.0) << "the engine did not measure how late the output was";
    EXPECT_LE(worst, 1.0) << "the picture did not follow the sound";
    // (in the write, the engine begins its average as the write lands, takes 100 ms of it, and ends it with the next
    // packet that goes out, one for each period of the output; the sound starts two periods, 100 ms, after the write)
    EXPECT_LE(followed - firstNew->at,
              sink == SinkAtThePause::IN_ITS_WRITE ? Device::Get().periodMs + REACTION_MAX_MS : 0.0)
        << "heard off the picture";
    // the device took the sink's first write after the flush (the late one) ...
    double flushedAt = 0, landed = -1;
    {
      std::lock_guard<std::mutex> l(Device::Get().lock);
      flushedAt = Device::Get().flushedAt;
    }
    for (const Piece& p : Device::Get().Pieces())
      if (p.writtenAt >= flushedAt && (landed < 0 || p.writtenAt < landed))
        landed = p.writtenAt;
    ASSERT_GE(landed, 0.0) << "no write after the flush";
    // ... and the output started then, not before: stopped from the flush on
    std::chrono::steady_clock::time_point startedAt;
    ASSERT_TRUE(EngineFigures::Of(*m_ae).SinkRunning(startedAt)) << "the output did not start";
    const double startedMs = std::chrono::duration<double, std::milli>(startedAt.time_since_epoch()).count();
    printf("PCMPAUSE %s: the device took the first write after the flush %.2f ms after the seek, and the "
           "output counts as started from %.2f ms\n",
           c.name, landed - tSeek, startedMs - tSeek);
    EXPECT_GE(startedMs, landed) << "the output counted as playing before the device took a write after "
                                    "the flush (CEngineStats::SinkFlushed())";
  }
}

// Pauses and resumes one right after the other (RAPID_PAUSES). Whatever the order they reach the output
// in, nothing of the stream is lost or plays twice, the sound is where the picture is after the last
// resume, and neither the player moves its clock nor the output is opened again.
void PausePcm::RapidPauses(const Case& c)
{
  Fresh(c);
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  std::this_thread::sleep_for(1500ms);
  const int opens = Device::Get().Opens();
  const size_t moves = player.Moves().size();
  double tPause = 0, tResume = 0;
  for (const auto& [play, pause] : RAPID_PAUSES)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(play));
    const double t = player.Pause();
    if (!tPause)
      tPause = t;
    std::this_thread::sleep_for(std::chrono::milliseconds(pause));
    tResume = player.Resume();
  }
  std::this_thread::sleep_for(1700ms);
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  ASSERT_GT(outRate, 0u);
  // (resampled, the numbers go through a filter of floats: a frame lost or played twice is a whole one)
  const PauseSeen s = See(f, tPause, tResume, player, clock, c.rate, outRate, outRate == c.rate ? 0.001 : 0.75);
  // (a second later: until then a device that cannot give back may still play what it held)
  double behind = 0, ahead = 0;
  for (const Frame& x : f)
    if (x.at >= tResume + 1000 && x.at < tResume + 1500)
    {
      const double moved = player.PtsOf(x.n) - clock.At(x.at) - s.errBefore;
      behind = std::max(behind, -moved), ahead = std::max(ahead, moved);
    }
  double late = 0, latest = 0; // what the sink said that its resumes came late (as at each of Pauses())
  for (const double ms : SaidLate())
    late += ms, latest = std::max(latest, ms);
  printf("PCMRAPID %s: %zu pauses, lost %.2f ms, played twice %ld; after the last resume the sound starts %.2f ms "
         "later, and a second later it is %.3f ms ahead and %.3f ms behind of the picture at most, less the %+.3f ms "
         "before the pauses; the sink said it resumed %.1f ms late in all; the player moved its clock %zu times; the "
         "output opened %d times\n",
         c.name, RAPID_PAUSES.size(), s.lostMs, s.twice, s.firstAfterMs, ahead, behind, s.errBefore, late,
         player.Moves().size() - moves, Device::Get().Opens() - opens);
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("PCMRAPID   log %s\n", line.c_str());
  }
  ASSERT_TRUE(s.sound) << "no sound after the last resume";
  double leftOut = 0, mostLeftOut = 0;
  const std::vector<double> past = SaidLeftOut(c.takeBack && c.keepMs < KEEP_MS);
  EXPECT_EQ(past.size(), RAPID_PAUSES.size()) << "a pause that was not held";
  for (const double ms : past)
    leftOut += ms, mostLeftOut = std::max(mostLeftOut, ms);
  EXPECT_LE(s.lostMs, leftOut > 0 ? leftOut + 0.05 * past.size() : 0.0);
  EXPECT_LE(mostLeftOut, REACTION_MAX_MS) << "a resume reached the engine late";
  EXPECT_EQ(s.twice, 0);
  EXPECT_LE(latest, REACTION_MAX_MS) << "a resume reached the sink late";
  EXPECT_LE(ahead, 1.0 * SLOWER) << "of the picture";
  // (with ThreadSanitizer, up to what Kodi lets be)
  EXPECT_LE(behind, (SLOWER > 1 ? 50.0 : 1.0) + late) << "the picture";
  EXPECT_EQ(player.Moves().size(), moves) << "the clock of the picture moved";
  EXPECT_EQ(Device::Get().Opens(), opens);
}
TEST_F(PausePcm, RapidPauses)
{
  RapidPauses({"PCM 48 kHz", 48000, 1});
}
TEST_F(PausePcm, RapidPausesNotKeptAlive)
{
  RapidPauses({"PCM 48 kHz, device not kept alive", 48000, 0});
}
TEST_F(PausePcm, RapidPausesOnAnOutputThatCannotGiveBack)
{
  Case c{"PCM 48 kHz, output that cannot give back", 48000, 1};
  c.takeBack = false;
  RapidPauses(c);
}
TEST_F(PausePcm, RapidPausesResampledTo48k)
{
  Case c{"PCM 44.1 kHz out at 48 kHz", 44100, 1};
  c.fixed48k = true;
  RapidPauses(c);
}

// how long a loaded host keeps the thread of the engine, ms
constexpr double ENGINE_HELD_MS = 120;

// Paused, the picture moved on a frame at a time (CVideoPlayer, PLAYER_FRAME_ADVANCE), and resumed: the sound
// goes on where the picture is by then, and not where it stopped, which would play that much late until the
// player moved the picture back to it.
// (sinkHeldMs: the sink is busy for that long as the resume comes; soundMs: the engine is held up once the output has got
// that much of the sound)
void PausePcm::Stepped(const Case& c, int frames, double engineHeldMs, double thenMs, const char* at, double sinkHeldMs,
                       double soundMs)
{
  Fresh(c);
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  std::this_thread::sleep_for(1500ms);
  const size_t moves = player.Moves().size();
  const double tPause = player.Pause();
  std::this_thread::sleep_for(300ms);
  for (int i = 0; i < frames; ++i)
  {
    clock.Move(1001.0 / 24);
    std::this_thread::sleep_for(20ms);
  }
  if (engineHeldMs > 0)
    TestLogStop::At(at, engineHeldMs, thenMs);
  if (sinkHeldMs > 0)
    KeepSinkBusy(sinkHeldMs);
  if (soundMs > 0)
    clock.HoldReader(NowMs(), soundMs, 2 * ENGINE_HELD_MS);
  const double tResume = player.Resume();
  std::this_thread::sleep_for(1700ms);
  if (engineHeldMs > 0)
    EXPECT_TRUE(TestLogStop::Done()) << "nothing was left out at the resume";
  EXPECT_FALSE(clock.HoldsReader()) << "the engine was not held up";
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  ASSERT_GT(outRate, 0u);
  double before = 0, first = -1, worst = 0;
  for (const Frame& x : f)
  {
    const double error = player.PtsOf(x.n) - clock.At(x.at);
    if (x.at < tPause)
      before = error;
    if (x.at < tResume || x.at > tResume + 1500)
      continue;
    if (first < 0)
      first = x.at;
    worst = std::max(worst, std::fabs(error - before));
  }
  printf("PCMSTEP %s, %d frames: the sound goes on %.1f ms after the resume, %.2f ms from the picture at most, less the "
         "%+.2f ms before; the player moved its clock %zu times\n",
         c.name, frames, first - tResume, worst, before, player.Moves().size() - moves);
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("PCMSTEP   log %s\n", line.c_str());
  }
  ASSERT_GE(first, 0) << "no sound after the resume";
  EXPECT_LE(worst, START_MS * SLOWER);
  EXPECT_EQ(player.Moves().size(), moves) << "the clock of the picture moved";
}
// The film runs out of data and the player pauses to fill its cache (CVideoPlayer, CACHESTATE_FULL) with leftMs of the
// sound still to play (less than none: it ended that long before) and none to come. At the resume the sound goes on
// where the picture is, also where the engine is held up for engineHeldMs after it has measured the packet that it
// places there and before it sends it: the output holds little by then, and has to go on with silence of its own. And for
// thenMs before the packet after that one, of which little or nothing is left once that silence is made up for
void PausePcm::Rebuffered(const Case& c, double leftMs, double engineHeldMs, double thenMs)
{
  Fresh(c);
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  std::this_thread::sleep_for(1500ms);
  const size_t moves = player.Moves().size();
  std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(player.RunDry() - leftMs));
  const double tPause = player.Pause();
  std::this_thread::sleep_for(600ms);
  if (engineHeldMs > 0)
    TestLogStop::At("is placed at its start", engineHeldMs, thenMs);
  const double tResume = player.Resume();
  std::this_thread::sleep_for(1700ms);
  if (engineHeldMs > 0)
    EXPECT_TRUE(TestLogStop::Done()) << "nothing was placed at the resume";
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  ASSERT_GT(outRate, 0u);
  // (an output closed by the pause is opened again. The film's own start on one is up to 50 ms off, left to the player's
  // clock, and says nothing of the place after the pause, which is that of the picture; and the silence before the sound
  // goes by whole periods of the output, 50 ms: one more of them where the resume just misses one)
  const bool closed = c.keepAlive == 0 && leftMs < 0;
  double before = 0, first = -1, firstError = 0, last = 0, worst = 0;
  for (const Frame& x : f)
  {
    const double error = player.PtsOf(x.n) - clock.At(x.at);
    if (!closed && x.at < tPause - leftMs - 100)
      before = error;
    if (x.at < tResume + 20 || x.at > tResume + 1500)
      continue;
    if (first < 0)
      first = x.at, firstError = error - before;
    last = error - before;
    worst = std::max(worst, std::fabs(last));
  }
  printf("PCMBUFFER %s, %.0f ms left: the sound goes on %.1f ms after the resume, %+.2f ms against the picture, %.2f ms "
         "at most, %+.2f ms at the end; the player moved its clock %zu times\n",
         c.name, leftMs, first - tResume, firstError, worst, last, player.Moves().size() - moves);
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("PCMBUFFER   log %s\n", line.c_str());
  }
  ASSERT_GE(first, 0) << "no sound after the resume";
  EXPECT_LE(worst, 5.0);
  EXPECT_LE(first - tResume, (closed ? 230.0 : 180.0) + engineHeldMs + thenMs);
  EXPECT_EQ(player.Moves().size(), moves) << "the clock of the picture moved";
}
// Pauses that come before the output has heard of the resume before them (engine_sync_raw.cpp): the picture moves 40 ms
// each time, and the sound goes on where it is. An output that gives back what it holds had the sound at the picture, and
// what the picture moved is past. One that cannot has it as far ahead as what it played out, and none is left out; its
// silence goes by whole periods of 50 ms, so the sound can be late by what is over its place
void PausePcm::Overtaken(const Case& c, int times, double mostMs)
{
  Fresh(c);
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  std::this_thread::sleep_for(1500ms);
  const size_t moves = player.Moves().size();
  const double tPause = player.Pause();
  std::this_thread::sleep_for(300ms);
  double moved = 0;
  for (int i = 0; i < times; ++i)
  {
    KeepSinkBusy(70);
    const double from = player.Resume();
    std::this_thread::sleep_for(40ms);
    moved += player.Pause() - from;
    std::this_thread::sleep_for(200ms);
  }
  const double tResume = player.Resume();
  std::this_thread::sleep_for(1700ms);
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  ASSERT_GT(outRate, 0u);
  double before = 0, first = -1, worst = 0, lost = 0;
  const Frame* last = nullptr;
  for (const Frame& x : f)
  {
    const double error = player.PtsOf(x.n) - clock.At(x.at);
    if (x.at < tPause - 100)
      before = error;
    if (last && x.at >= tPause && x.at <= tResume + 1500)
      lost += std::max(0.0, player.PtsOf(x.n) - player.PtsOf(last->n) - 1000.0 / outRate);
    last = &x;
    if (x.at < tResume || x.at > tResume + 1500)
      continue;
    if (first < 0)
      first = x.at;
    worst = std::max(worst, std::fabs(error - before));
  }
  printf("PCMOVERTAKEN %s: %.1f ms left out, the picture moved %.1f ms; the sound goes on %.1f ms after the last resume, %.2f ms at most against "
         "the picture; the player moved its clock %zu times\n",
         c.name, lost, moved, first - tResume, worst, player.Moves().size() - moves);
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("PCMOVERTAKEN   log %s\n", line.c_str());
  }
  ASSERT_GE(first, 0) << "no sound after the resume";
  EXPECT_LE(lost, (c.takeBack ? moved : 0.0) + 2.0);
  EXPECT_LE(worst, mostMs);
  EXPECT_EQ(player.Moves().size(), moves) << "the clock of the picture moved";
}

// The output closed and opened again while the stream plays (engine_sync_raw.cpp)
void PausePcm::Reopened(const Case& c, int playedMs, int closedMs, bool inPause)
{
  m_hdmi = true; // (another output is not closed when the display is lost)
  Fresh(c);
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(playedMs));
  const size_t moves = player.Moves().size();
  if (inPause)
  {
    player.Pause();
    std::this_thread::sleep_for(300ms);
  }
  m_ae->OnLostDisplay();
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
  Device::Get().Clear();
  std::this_thread::sleep_for(std::chrono::milliseconds(closedMs));
  m_ae->OnResetDisplay();
  if (inPause)
  {
    std::this_thread::sleep_for(400ms);
    player.Resume();
  }
  const double tOpen = NowMs();
  std::this_thread::sleep_for(3500ms);
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  ASSERT_GT(outRate, 0u);
  double first = -1, firstError = 0, end = 0, worst = 0, cuts = 0, gaps = 0;
  const Frame* last = nullptr;
  for (const Frame& x : f)
  {
    if (x.at > tOpen + 3200)
      break;
    const double error = player.PtsOf(x.n) - clock.At(x.at);
    if (first < 0)
      first = x.at, firstError = error;
    if (last)
    {
      cuts += std::max(0.0, player.PtsOf(x.n) - player.PtsOf(last->n) - 1000.0 / outRate);
      gaps += std::max(0.0, x.at - last->at - 1000.0 / outRate);
    }
    last = &x;
    worst = std::max(worst, std::fabs(error));
    end = error;
  }
  const size_t moved = player.Moves().size() - moves;
  printf("PCMREOPENED %s, played %d ms, closed %d ms%s: the sound goes on %.1f ms after, %+.1f ms against the picture, "
         "%.1f ms at most and %+.1f ms at the end; %.1f ms cut and %.1f ms of gaps after its first sound; the player "
         "moved its clock %zu times\n",
         c.name, playedMs, closedMs, inPause ? " in a pause" : "", first - tOpen, firstError, worst, end, cuts, gaps,
         moved);
  ASSERT_GE(first, 0) << "no sound after the output was opened again";
  EXPECT_LE(std::fabs(end), 5);
  EXPECT_LE(cuts, 1);
  // (a start that was still being measured is measured again, as any start of PCM: heard meanwhile up to what the player
  // puts up with, and its clock takes one that is late. Closed, a filter loses the sound that it had taken in and nobody
  // had heard: the stream can be that much further ahead, and is heard up to the 100 ms of Kodi's own rule for a start,
  // startThreshold in CActiveAE::SyncStream())
  const bool inSync = playedMs >= 1000;
  const double measured = getenv("HADES_ROOM_MS") ? 100 : 60;
  EXPECT_LE(worst, inSync ? 5 : measured);
  EXPECT_LE(gaps, inSync ? 1 : measured);
  EXPECT_LE(moved, inSync ? 0u : 1u);
}

// A start with the sound that far off the picture, as Kodi has it (measured for 100 ms, and then put right with silence,
// or with frames left out, for longer than an average takes)
void PausePcm::StartsOff(const Case& c, double aheadMs)
{
  Fresh(c);
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  clock.Move(-aheadMs);
  std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(std::fabs(aheadMs) + 3000));
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  ASSERT_GT(outRate, 0u);
  double cuts = 0, gaps = 0, end = 0;
  const Frame* last = nullptr;
  for (const Frame& x : f)
  {
    if (last)
    {
      cuts += std::max(0.0, player.PtsOf(x.n) - player.PtsOf(last->n) - 1000.0 / outRate);
      gaps += std::max(0.0, x.at - last->at - 1000.0 / outRate);
    }
    last = &x;
    end = player.PtsOf(x.n) - clock.At(x.at);
  }
  const double lost = f.empty() ? -1 : f.front().n * 1000 / c.rate;
  printf("PCMOFF %s, %+.0f ms: it starts without the first %.1f ms, %.1f ms of silence, %.1f ms cut, %+.1f ms at the end; "
         "the player moved its clock %zu times\n",
         c.name, aheadMs, lost, gaps, cuts, end, player.Moves().size());
  EXPECT_LE(std::fabs(end), 30); // (Kodi's band for PCM)
  EXPECT_LE(std::fabs(end), m_within);
  EXPECT_LE(gaps, 1) << "more was left out than the sound was late by";
  // (silent for the 100 ms of the measure and the 200 that the output holds by then, and no longer for what a filter
  // had taken in: it is put right with the rest)
  if (aheadMs > 0)
    EXPECT_LE(lost, 400);
}
TEST_F(PausePcm, StartsOffForLong)
{
  for (const double ms : {200, 500, 1500, -300, -1500, -2500})
    StartsOff({"PCM 48 kHz", 48000, 1}, ms);
}

// Silence for longer than an average takes, and as long as the error, whenever that average ends
TEST_F(PausePcm, StartsAheadForLong)
{
  m_within = 15;
  for (const double ms : {200, 500, 800, 1100})
    StartsOff({"PCM 48 kHz", 48000, 1}, ms);
}

TEST_F(PausePcm, ReopenedAsItStarts)
{
  for (const int closed : {0, 150, 400})
    Reopened({"PCM 48 kHz", 48000, 1}, 60, closed);
}
TEST_F(PausePcm, Reopened)
{
  for (const int closed : {0, 150, 400})
    Reopened({"PCM 48 kHz", 48000, 1}, 1500, closed);
}
TEST_F(PausePcm, ReopenedInAPause) { Reopened({"PCM 48 kHz", 48000, 1}, 1500, 150, true); }

TEST_F(PausePcm, OvertakenResumes)
{
  Overtaken({"PCM 48 kHz", 48000, 1}, 3, 2.0);
}
TEST_F(PausePcm, OvertakenResumesOnAnOutputThatCannotGiveBack)
{
  Case c{"PCM 48 kHz, cannot give back", 48000, 1};
  c.takeBack = false;
  Overtaken(c, 2, 20.0);
}

TEST_F(PausePcm, RebufferedWithNoneLeft)
{
  Rebuffered({"PCM 48 kHz", 48000, 1}, -20);
  Rebuffered({"PCM 48 kHz, not kept alive", 48000, 0}, -60);
}
TEST_F(PausePcm, RebufferedWithALittleLeft)
{
  // (twice: what is left at the resume, and with it the place, is a matter of when the output heard of the pause)
  Rebuffered({"PCM 48 kHz", 48000, 1}, 20);
  Rebuffered({"PCM 48 kHz", 48000, 1}, 20);
}
TEST_F(PausePcm, RebufferedOnAnOutputThatCannotGiveBack)
{
  Case c{"PCM 48 kHz, cannot give back", 48000, 1};
  c.takeBack = false;
  Rebuffered(c, 20);
  Rebuffered(c, -20);
}
// The engine held up between the measure of the packet that it places and the packet, for longer than what the output has:
// the period of silence that went out meanwhile went before the packet, and it was 50 ms late, 100 in some, for good
// (the limit of the player is 50). It is taken back, or left out of the sound where the output gives nothing back
TEST_F(PausePcm, RebufferedWithTheEngineHeldUp)
{
  Rebuffered({"PCM 48 kHz, the engine held up", 48000, 1}, 20, ENGINE_HELD_MS);
  Rebuffered({"PCM 48 kHz, the engine held up", 48000, 1}, -20, ENGINE_HELD_MS);
}
TEST_F(PausePcm, RebufferedWithTheEngineHeldUpTwice)
{
  Rebuffered({"PCM 48 kHz, the engine held up twice", 48000, 1}, 20, ENGINE_HELD_MS, 40);
  Rebuffered({"PCM 48 kHz, the engine held up twice", 48000, 1}, -20, ENGINE_HELD_MS, 40);
}
TEST_F(PausePcm, RebufferedWithTheEngineHeldUpOnAnOutputThatCannotGiveBack)
{
  Case c{"PCM 48 kHz, cannot give back, the engine held up", 48000, 1};
  c.takeBack = false;
  Rebuffered(c, -20, ENGINE_HELD_MS);
}
TEST_F(PausePcm, SteppedAFrame) { Stepped({"PCM 48 kHz", 48000, 1}, 1); }
TEST_F(PausePcm, SteppedFourFrames) { Stepped({"PCM 48 kHz", 48000, 1}, 4); }
TEST_F(PausePcm, SteppedTwelveFrames) { Stepped({"PCM 48 kHz", 48000, 1}, 12); }
// past all that is kept, 0.4 s, and into what the stream has queued, and past that as well: the stream takes
// some ms to leave out each 50 ms of it, and the silence that the output has to put meanwhile is made up for
TEST_F(PausePcm, SteppedTwentyFrames) { Stepped({"PCM 48 kHz", 48000, 1}, 20); }
TEST_F(PausePcm, SteppedThirtyFrames) { Stepped({"PCM 48 kHz", 48000, 1}, 30); }
// What is left of the buffer that the picture has reached can be some ms, and the engine be held up before it sends
// that, or before it sends the next one: the output puts silence of its own there, and what comes is late by it
TEST_F(PausePcm, SteppedWithTheEngineHeldUp)
{
  Stepped({"PCM 48 kHz, the engine held up", 48000, 1}, 12, ENGINE_HELD_MS);
  Stepped({"PCM 48 kHz, the engine held up twice", 48000, 1}, 12, 20, ENGINE_HELD_MS);
  // (some ms of what was kept are left, and are the first to go)
  Stepped({"PCM 48 kHz, the engine held up after the first", 48000, 1}, 9, ENGINE_HELD_MS, 0,
          "go first, where the picture reaches them");
}
// The engine is held up a little later: the output holds some of the sound by then, but not enough
TEST_F(PausePcm, SteppedWithTheEngineHeldUpLater)
{
  Stepped({"PCM 48 kHz, the engine held up with 100 ms given", 48000, 1}, 12, 0, 0, "", 0, 100);
  Stepped({"PCM 48 kHz, the engine held up with 100 ms given", 48000, 1}, 30, 0, 0, "", 0, 100);
}
// The output hears of the resume late: what it is late by is left out once, by it, and not by the engine as well
TEST_F(PausePcm, SteppedWithTheSinkHeldUp)
{
  Stepped({"PCM 48 kHz, the sink held up", 48000, 1}, 30, 0, 0, "", 140);
  Stepped({"PCM 48 kHz, the sink held up", 48000, 1}, 12, 0, 0, "", 140);
}
TEST_F(PausePcm, SteppedFourFramesOnAnOutputThatCannotGiveBack)
{
  Case c{"PCM 48 kHz, output that cannot give back", 48000, 1};
  c.takeBack = false;
  Stepped(c, 4);
}

// Short jumps one right after the other (RAPID_SEEKS): none of an old place plays after the jump away
// from it, and the last place plays where the picture is.
void PausePcm::RapidSeeks(const Case& c)
{
  Fresh(c);
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  Player player(stream, c.rate, clock, 10000);
  ASSERT_GT(player.Start(), 0);
  std::this_thread::sleep_for(1000ms);
  const int opens = Device::Get().Opens();
  double pts = 20000, tStart = 0;
  std::vector<std::pair<double, long>> seeks; // when, and the first frame of the new place
  for (const int ms : RAPID_SEEKS)
  {
    const double t = player.Seek(pts += 10000);
    seeks.emplace_back(t, player.SeekFrom());
    if (ms == 0)
      continue;
    tStart = player.Start();
    ASSERT_GT(tStart, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
  }
  std::this_thread::sleep_for(2000ms);
  unsigned int outRate = 0;
  const auto f = Played(Device::Get().Pieces(), outRate);
  ASSERT_GT(outRate, 0u);
  ASSERT_LT(f.back().n, SCALE) << "the numbers of the frames do not fit in the sound any more";
  double oldAfter = 0, oldFor = 0, worst = 0, firstErr = 0, firstAt = -1;
  for (const Frame& x : f)
  {
    for (size_t i = 0; i < seeks.size(); ++i)
      if (x.at >= seeks[i].first && (i + 1 == seeks.size() || x.at < seeks[i + 1].first) && x.n < seeks[i].second)
      {
        oldFor = std::max(oldFor, x.at - seeks[i].first);
        oldAfter += x.at >= seeks[i].first + REACTION_MAX_MS ? 1000.0 / outRate : 0;
      }
    if (x.n < seeks.back().second)
      continue;
    const double err = player.PtsOf(x.n) - clock.At(x.at);
    if (firstAt < 0)
      firstAt = x.at, firstErr = err;
    if (x.at >= tStart + 1000)
      worst = std::max(worst, std::fabs(err));
  }
  printf("PCMRAPID %s: %zu seeks, an old place plays for %.1f ms at most after a seek; the last place starts %.2f ms after its "
         "clock, %+.3f ms against the picture, and %.3f ms off at most later on; the output opened %d times\n",
         c.name, seeks.size(), oldFor, firstAt - tStart, firstErr, worst, Device::Get().Opens() - opens);
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("PCMRAPID   log %s\n", line.c_str());
  }
  EXPECT_EQ(oldAfter, 0.0) << "of an old place past the time an order takes";
  ASSERT_GE(firstAt, 0) << "the last place did not play";
  EXPECT_LE(worst, START_MS);
  EXPECT_EQ(Device::Get().Opens(), opens);
}
TEST_F(PausePcm, RapidSeeks)
{
  RapidSeeks({"PCM 48 kHz", 48000, 1});
}
TEST_F(PausePcm, RapidSeeksNotKeptAlive)
{
  RapidSeeks({"PCM 48 kHz, device not kept alive", 48000, 0});
}

// The figures of the engine around a flush that the sink told (CEngineStats::SinkFlushed()): the
// device is empty and the output counts as stopped until the device takes a write; the silence that
// the sink starts to write before the engine resets its own figures stays in the delay; and the
// output starts when the device holds the write, not when it began.
TEST(EngineStats, AFlushStopsTheOutputUntilTheDeviceTakesAWrite)
{
  ActiveAE::CEngineStats stats;
  stats.Reset(48000, true);
  AEDelayStatus device;
  device.SetDelay(0.2);
  stats.UpdateSinkDelay(device, 0);
  std::chrono::steady_clock::time_point startedAt;
  ASSERT_TRUE(stats.SinkRunning(startedAt));
  stats.SinkFlushed();
  EXPECT_FALSE(stats.SinkRunning(startedAt)) << "a flushed device counts as playing";
  stats.SinkWrites(0.05);
  stats.Reset(48000, true, true);
  AEDelayStatus delay;
  stats.GetDelay(delay);
  EXPECT_NEAR(delay.GetDelay(), 0.05, 1e-9) << "the silence that the sink writes after the flush";
  EXPECT_FALSE(stats.SinkRunning(startedAt)) << "the output started as the write began";
  const auto before = std::chrono::steady_clock::now();
  device.SetDelay(0.05);
  stats.UpdateSinkDelay(device, 0);
  EXPECT_TRUE(stats.SinkRunning(startedAt)) << "the device holds the write";
  EXPECT_TRUE(startedAt >= before) << "started before the write landed";
}

// a stop while paused: what was kept is let go, and nothing of it plays
TEST_F(PausePcm, StopWhilePaused)
{
  const Case c{"PCM 48 kHz, stop while paused", 48000, 1};
  Fresh(c);
  HistClock& clock = NewClock();
  clock.Set(10000, false);
  IAEStream* stream = Make(c, clock);
  ASSERT_TRUE(stream);
  double tPause;
  {
    Player player(stream, c.rate, clock, 10000);
    ASSERT_GT(player.Start(), 0);
    std::this_thread::sleep_for(1500ms);
    tPause = player.Pause();
    std::this_thread::sleep_for(300ms);
  }
  m_stream.reset();
  std::this_thread::sleep_for(500ms);
  unsigned int outRate = 48000;
  const auto f = Played(Device::Get().Pieces(), outRate);
  double heard = 0;
  for (const Frame& x : f)
    heard += x.at >= tPause ? 1000.0 / outRate : 0;
  printf("PCMPAUSE %s: heard after the pause %.2f ms; let go: %zu\n", c.name, heard,
         Logged("kept at its pause are let go"));
  EXPECT_LE(heard, HEARD_MAX_MS);
  EXPECT_EQ(Logged("kept at its pause are let go: the stream was closed"), 1u);
}

namespace
{
// The music player (PAPlayer): its stream has no clock. Its thread feeds it 10 ms at a time while
// it plays and while a pause fades it out, until it is paused, and not while paused
// (PAPlayer::ProcessStream(), m_fadingToPause); it starts it fed, resumed and faded in; a pause
// fades it out, waits for the fade and pauses it (SetSpeed(0), SoftStop(true, false)); a resume
// resumes it and fades it in (SetSpeed(1), SoftStart()). Every frame carries its number as the
// video player's do, so that it says it at any volume: left / right = 2 (n + 1) / SCALE.
constexpr unsigned int MUSIC_FADE_MS = 80; // PAPlayer's FAST_XFADE_TIME

class MusicPlayer
{
public:
  explicit MusicPlayer(IAEStream* s) : m_s(s) { m_thread = std::thread([this] { Loop(); }); }
  ~MusicPlayer()
  {
    m_stop = true;
    m_thread.join();
  }
  bool Start()
  {
    const double end = NowMs() + 3000;
    while (NowMs() < end)
    {
      if (m_s->GetCacheTime() >= 0.75 * m_s->GetCacheTotal())
      {
        m_s->Resume();
        m_s->FadeVolume(0.0f, 1.0f, MUSIC_FADE_MS);
        return true;
      }
      std::this_thread::sleep_for(1ms);
    }
    return false;
  }
  // when the pause was asked for
  double Pause()
  {
    // (the stream's buffers are a period of the output each, and most of its cache is on its way to the
    // device: what the engine has of it and has not mixed is two periods. Each period that the engine mixes
    // frees a buffer that its thread fills again, 10 ms at a time; until it has, the stream holds one period,
    // less than the fade here. The thread goes on feeding it while the fade lasts, as PAPlayer's does, so the
    // fade has its sound; a pause at a given time would still come at any point of that cycle by chance, more
    // often on a loaded host. So that every run asks for it at the same point, the pause is asked for as the
    // thread catches up after the engine took a period: a period before the next)
    const double by = NowMs() + 2000;
    bool behind = false;
    while (!m_caughtUp && NowMs() < by)
    {
      const bool room = Room();
      m_caughtUp = behind && !room;
      behind = behind || room;
      if (!m_caughtUp)
        std::this_thread::sleep_for(100us);
    }
    m_heldMs = m_s->GetCacheTime() * 1000;
    const double t = NowMs();
    m_s->FadeOutForPause(MUSIC_FADE_MS);
    std::this_thread::sleep_for(std::chrono::milliseconds(MUSIC_FADE_MS));
    const double end = NowMs() + 1000; // (PAPlayer's fail-safe)
    while (m_s->IsFading() && NowMs() < end)
      std::this_thread::sleep_for(1ms);
    m_s->Pause();
    // (fed until it is paused, as PAPlayer's thread does while m_fadingToPause is set)
    m_feed = false;
    return t;
  }
  double Resume()
  {
    const double t = NowMs();
    m_feed = true;
    m_s->FadeVolume(0.0f, 1.0f, MUSIC_FADE_MS);
    m_s->Resume();
    return t;
  }
  //! what the stream held of its sound, not mixed yet, at the pause (ms), and whether its thread had caught up
  //! with the engine then
  double HeldMs() const { return m_heldMs; }
  bool CaughtUp() const { return m_caughtUp; }

private:
  // room in the stream for the 10 ms that its thread feeds at a time
  bool Room() const { return m_s->GetSpace() >= m_chunk * 8; }
  void Loop()
  {
    std::vector<float> pcm(m_chunk * 2);
    while (!m_stop)
    {
      if (m_feed)
        Feed(pcm);
      std::this_thread::sleep_for(1ms);
    }
  }
  void Feed(std::vector<float>& pcm)
  {
    if (m_done == 0)
    {
      if (!Room())
        return;
      for (unsigned int i = 0; i < m_chunk; ++i)
      {
        pcm[2 * i] = static_cast<float>((m_next + i + 1) / SCALE);
        pcm[2 * i + 1] = 0.5f;
      }
    }
    const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(pcm.data())};
    const unsigned int n = m_s->AddData(planes, m_done, m_chunk - m_done, nullptr);
    m_done += n;
    if (m_done >= m_chunk)
    {
      m_done = 0;
      m_next += m_chunk;
    }
  }

  IAEStream* m_s;
  const unsigned int m_chunk = 480;
  long m_next = 0;
  unsigned int m_done = 0;
  double m_heldMs = 0;
  bool m_caughtUp = false;
  std::atomic<bool> m_feed{true};
  std::atomic<bool> m_stop{false};
  std::thread m_thread;
};

// a frame of the stream that the device played at any volume over 1/5000: when, which, how loud
struct MusicFrame
{
  double at;
  double n;
  double volume;
};
std::vector<MusicFrame> MusicPlayed(std::vector<Piece> pieces, unsigned int& outRate)
{
  std::sort(pieces.begin(), pieces.end(),
            [](const Piece& a, const Piece& b) { return a.playsAt < b.playsAt; });
  std::vector<MusicFrame> h;
  for (const Piece& p : pieces)
  {
    if (p.raw || p.frameSize < 8)
      continue;
    outRate = p.rate;
    const size_t frames = p.data.size() / p.frameSize;
    for (size_t j = 0; j < frames; ++j)
    {
      float l, r;
      memcpy(&l, &p.data[j * p.frameSize], 4);
      memcpy(&r, &p.data[j * p.frameSize + 4], 4);
      if (r > 0.0001f)
        h.push_back({p.playsAt + j * 1000.0 / p.rate, l / r * SCALE / 2 - 1, r / 0.5});
    }
  }
  return h;
}
} // namespace

struct PauseMusic : PausePcm
{
};

// The pause of the music player: what the engine mixed of its stream, the fade-out, plays out, and
// the resume goes on from what the stream has. Kodi flushed the engine at the pause: the fade-out
// never reached the device, the sound stopped at once, and the resume went on past all that had
// been mixed and not heard. The frame after the ramp stays in the stream until the resume.
TEST_F(PauseMusic, ItsFadeOutPlaysAndNothingIsLost)
{
  Fresh({"music player", 48000, 1});
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = 48000;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  m_stream = m_ae->MakeStream(f, AESTREAM_PAUSED, nullptr);
  ASSERT_TRUE(m_stream);
  double tPause, tResume, heldMs;
  bool caughtUp;
  {
    MusicPlayer player(m_stream.get());
    ASSERT_TRUE(player.Start());
    std::this_thread::sleep_for(1500ms);
    tPause = player.Pause();
    std::this_thread::sleep_for(1000ms);
    tResume = player.Resume();
    std::this_thread::sleep_for(1000ms);
    heldMs = player.HeldMs();
    caughtUp = player.CaughtUp();
  }
  unsigned int outRate = 48000;
  const auto h = MusicPlayed(Device::Get().Pieces(), outRate);
  const MusicFrame* last = nullptr;
  const MusicFrame* first = nullptr;
  double fadeMs = 0;
  long twice = 0;
  double highest = -1;
  for (const MusicFrame& x : h)
  {
    if (x.n < highest - 0.5)
      ++twice;
    highest = std::max(highest, x.n);
    if (x.at < tResume)
    {
      last = &x;
      if (x.at >= tPause && x.volume > 0.05 && x.volume < 0.95)
        fadeMs += 1000.0 / outRate;
    }
    else if (!first)
      first = &x;
  }
  ASSERT_TRUE(last && first) << "no sound before or after the pause";
  const double lostMs = (first->n - last->n - 1) * 1000.0 / outRate;
  printf("PCMPAUSE music player: the stream held %.0f ms of its sound at the pause, its thread %s; the "
         "fade-out heard %.2f ms, the last frame before the resume %.2f ms after the pause; lost at the resume "
         "%.2f ms; played twice %ld; device flushes %d\n",
         heldMs, caughtUp ? "caught up" : "behind", fadeMs, last->at - tPause, lostMs, twice,
         Device::Get().flushes);
  ASSERT_TRUE(caughtUp) << "the player's thread did not catch up with the engine in 2 s before the pause";
  EXPECT_GE(fadeMs, 0.75 * MUSIC_FADE_MS);
  EXPECT_NEAR(first->n - last->n - 1, 1.0, 0.125);
  EXPECT_LE(lostMs, Device::Get().periodMs + 5.0);
  EXPECT_EQ(twice, 0);
  EXPECT_EQ(Logged("faded itself out before its pause"), 1u);
}
