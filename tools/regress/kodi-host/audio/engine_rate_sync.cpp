// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Where PCM plays against the clock of the video, at 48 kHz and at 44.1 kHz, with the output at the
// stream's rate (nothing resampled) and at 48 kHz (resampled). Every frame of the stream carries its own number
// ((n + 1) / 2^19 on the left channel, against 0.5 on the right: IndexOf()), so what the simulated device plays says
// which frame plays when. Measured
// against the truth (the device), every 100 ms after the start:
// - "real": the pts of the frame that plays at that time, minus the clock of the video then;
// - "player": what the player takes for the frame that plays (the pts after the last frame it gave, minus the delay
//   that the stream tells, IAEStream::GetDelay()), minus the pts of the frame that really plays;
// - "engine": the sync error that the engine tells (CAESyncInfo::error), minus the real one.
#include "engine.h"

#include <cmath>
#include <cstdio>

namespace
{
constexpr double SCALE = 524288.0; // 2^19: 3 s at 96 kHz stay under 1

struct Sample
{
  double at; // NowMs()
  double lastPtsEnd; // the pts after the last frame the player gave
  double delayMs; // IAEStream::GetDelay()
  double engineError; // CAESyncInfo::error
  double clock; // the clock of the video then
};

struct Row
{
  double firstIndex = -1;
  double firstError = 0, firstAt = 0;
  double firstTold = 0; // the first error that the engine told (its first average, or the late start it hands over)
  bool told = false;
  std::vector<double> at; // NowMs() of each sample
  std::vector<double> real, player, engine; // at the times of the samples, while a frame sounds
  int jumps = 0, gaps = 0;
  unsigned sinkRate = 0;
  double madeAt = 0, resumedAt = 0;
  double dueAt = 0; // when the stream's first frame is due: the clock reaches its pts
  double outputStartsAt = -1; // when the first piece that the sink wrote after the resume plays
  double playerDelay = -1; // PlayerStart: the delay that the stream told as the player started its clock
  int opensMade = 0, opensResumed = 0, opensEnd = 0;
  bool closedFirst = false; // the sink had closed the device before the stream was made, and after settleMs (Play())
  unsigned rate = 0; // of the stream
  bool averaged = false; // the first average of the start, as the engine logs it ("average error of")
  double startAverage = 0;
  std::vector<Piece> pieces;
  std::vector<std::pair<double, double>> adjusts; // when the player moved its clock, and by how much
};

// The number of a frame is read as left / right, not off the left channel alone: the resampler gives
// both channels its own gain, 1 - 7.5e-6 from 44.1 to 48 kHz (measured with the right channel at 0.5: 0.499996245),
// which made a frame read off the left channel alone seem late by as much as it numbered (a sample at 3 s, 0.02 ms),
// as a drift of 5.7 ppm that the device did not have. Nothing resampled, the right channel is 0.5.
double IndexOf(const uint8_t* frame)
{
  float left, right;
  memcpy(&left, frame, sizeof(left));
  memcpy(&right, frame + sizeof(left), sizeof(right));
  if (std::fabs(right) < 1e-9f)
    return left * SCALE - 1;
  return left / right * 0.5 * SCALE - 1;
}

// the frame of the stream that plays at time t, or -1
double PlayingIndex(const std::vector<Piece>& pieces, double t)
{
  for (const Piece& p : pieces)
  {
    if (p.raw || p.frameSize < 8 || t < p.playsAt || t >= p.playsAt + p.ms)
      continue;
    const size_t j = static_cast<size_t>((t - p.playsAt) * p.rate / 1000);
    if ((j + 1) * p.frameSize > p.data.size())
      return -1;
    float v;
    memcpy(&v, &p.data[j * p.frameSize], sizeof(v));
    if (std::fabs(v) < 0.5 / SCALE)
      return -1;
    return IndexOf(&p.data[j * p.frameSize]);
  }
  return -1;
}

int Opens()
{
  std::lock_guard<std::mutex> l(Device::Get().lock);
  return Device::Get().opens;
}

// whether the sink has closed the device that the engine opened as it started, within a time
bool WaitClosed(double ms)
{
  const double until = NowMs() + ms;
  for (;;)
  {
    {
      std::lock_guard<std::mutex> l(Device::Get().lock);
      if (Device::Get().opens > 0 && !Device::Get().open)
        return true;
    }
    if (NowMs() >= until)
      return false;
    std::this_thread::sleep_for(1ms);
  }
}
} // namespace

struct RateSync : EngineTest
{
  RateSync() { m_hdmi = true; }
  static void Display(unsigned int rates)
  {
    DeviceExtra() = [rates](CAEDeviceInfo& info)
    {
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      info.m_maxPcmChannels = 8;
      info.m_maxPcmBits = 24;
      info.m_maxAc3Channels = 6;
      info.m_maxEac3Channels = 8;
      if constexpr (requires { info.m_maxPcmRates; })
        info.m_maxPcmRates = rates;
    };
  }
  void SetUp() override
  {
    const std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
    // LPCM at 32, 44.1 and 48 kHz, or at 48 kHz alone (the output is then at 48 kHz)
    Display(name.find("To48k") != std::string::npos ? 0x04 : 0x07);
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, true);
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      TestLog().clear();
    }
    // the tests of PlaceStart with "Place sound at its start" on (audiooutput.hadesplacestart: EngineTest)
    if (std::string(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name()) == "PlaceStart")
      setenv("HADES_PLACE", "1", 1);
    EngineTest::SetUp();
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    unsetenv("HADES_PLACE");
    DeviceExtra() = nullptr;
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  }

  Row Play(unsigned rate, double offsetMs, double seconds = 3.0, int settleMs = 0, bool closedFirst = false)
  {
    Row r;
    r.rate = rate;
    FakeClock clock;
    clock.slowEvery = m_clockSlowEvery;
    clock.slowMs = m_clockSlowMs;
    clock.Set(10000, false);
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = rate;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    // Every start here is on an output that the sink has closed. In the harness "keep audio device
    // alive" is off: the engine opens the device as it starts, tells the sink that nothing streams, and the sink
    // closes it (S_TOP_CONFIGURED_SUSPEND); the first packet opens it again. The test waits for that before it makes
    // the stream. On a loaded machine the sink could take that message only after the stream's own (a stream
    // streams: CActiveAE::Configure()), and streamed its silence on the open device, a start that these tests were
    // not written for (2 of 120 runs of RateSync.Pcm48kOnAClosedOutput and 2 of 60 of PlaceStart.Pcm48kAhead120
    // under load, seen in the order of the messages that the sink took). The stream is made paused, as the player
    // makes it (CAudioSinkAE::Create()), and a closed output stays closed until the first packet. (An earlier way
    // to a closed output, a stream made streaming and then paused, was not one: a sink that streamed when it was told
    // that nothing does drains and keeps the device open for 10 s, S_TOP_CONFIGURED_IDLE, as Kodi has it.)
    r.closedFirst = WaitClosed(2000);
    if (!r.closedFirst)
      return r;
    m_stream = m_ae->MakeStream(f, AESTREAM_PAUSED, &clock);
    if (!m_stream)
      return r;
    std::this_thread::sleep_for(std::chrono::milliseconds(settleMs));
    if (closedFirst)
    {
      std::lock_guard<std::mutex> l(Device::Get().lock);
      r.closedFirst = !Device::Get().open;
    }
    r.madeAt = NowMs();
    r.opensMade = Opens();
    const double pts0 = 10000 + offsetMs;
    const unsigned total = static_cast<unsigned>(rate * seconds);
    const unsigned chunk = rate / 100;
    std::vector<float> data(total * 2);
    for (unsigned i = 0; i < total; ++i)
    {
      data[2 * i] = static_cast<float>((i + 1) / SCALE);
      data[2 * i + 1] = 0.5f;
    }
    const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
    unsigned done = 0;
    bool started = false;
    const auto start = [&]
    {
      // PlayerStart: as VideoPlayer starts its clock, at the pts after the last frame given less the delay that the
      // stream tells then (CVideoPlayer::Sync(), clock = starttime - cachetime; CVideoPlayerAudio, cachetime =
      // GetDelay()); the other tests start it offsetMs behind the first pts
      double at = 10000;
      if (m_playerClock)
      {
        r.playerDelay = m_stream->GetDelay() * 1000;
        at = pts0 + static_cast<double>(done) * 1000 / rate - r.playerDelay;
      }
      r.dueAt = NowMs() + (pts0 - at);
      clock.Set(at, true);
      m_stream->Resume();
      started = true;
      r.resumedAt = NowMs();
      r.opensResumed = Opens();
    };
    std::vector<Sample> samples;
    double nextSample = 0;
    unsigned errorTime = 0;
    const double end = NowMs() + seconds * 1000 + 4000;
    while (done < total && NowMs() < end)
    {
      if (started && m_whilePlaying)
        m_whilePlaying(NowMs() - r.resumedAt);
      // a quarter of a second given, or no more room: the video starts and the sound with it (PlayerStart: once the
      // stream holds three quarters of what it can, as CVideoPlayerAudio waits for, and not before)
      if (!started && (m_playerClock ? m_stream->GetCacheTime() >= 0.75 * m_stream->GetCacheTotal()
                                     : done >= rate / 4))
        start();
      // the player's clock moves to the sound by the error that the engine tells, as VideoPlayer
      // has it without resampling (CVideoPlayerAudio::OutputPacket(), SYNC_DISCON: more than
      // maxpassthroughoffsyncduration, 50 ms; CDVDClock::ErrorAdjust()), once for each new error
      if (started)
      {
        const CAESyncInfo info = m_stream->GetSyncInfo();
        if (info.errortime != errorTime)
        {
          errorTime = info.errortime;
          if (!r.told && info.error != 0)
          {
            r.told = true;
            r.firstTold = info.error;
          }
          if (std::fabs(info.error) > 50)
          {
            clock.Set(clock.GetClock() + info.error, true);
            r.adjusts.emplace_back(NowMs(), info.error);
          }
        }
      }
      if (started && NowMs() >= nextSample)
      {
        Sample s;
        s.lastPtsEnd = pts0 + static_cast<double>(done) * 1000 / rate;
        s.delayMs = m_stream->GetDelay() * 1000;
        s.engineError = m_stream->GetSyncInfo().error;
        s.at = NowMs();
        // (at that time, not read again: a loaded machine put tens of microseconds between the two)
        s.clock = clock.At(s.at);
        samples.push_back(s);
        nextSample = s.at + 100;
      }
      if (m_stream->GetSpace() < chunk * 8)
      {
        if (!started && !m_playerClock)
          start();
        std::this_thread::sleep_for(2ms);
        continue;
      }
      IAEStream::ExtData ext;
      ext.pts = pts0 + static_cast<double>(done) * 1000 / rate;
      done += m_stream->AddData(planes, done, std::min(chunk, total - done), &ext);
    }
    std::this_thread::sleep_for(800ms);

    r.pieces = Device::Get().Pieces();
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      for (auto& [level, line] : TestLog())
        if (const size_t at = line.find("average error of "); at != std::string::npos && !r.averaged)
        {
          r.averaged = true;
          r.startAverage = strtod(line.c_str() + at + 17, nullptr);
        }
    }
    {
      std::lock_guard<std::mutex> l(Device::Get().lock);
      r.sinkRate = Device::Get().format.m_sampleRate;
      r.opensEnd = Device::Get().opens;
    }
    // what the clock said at time t (before a move of the player, less that move)
    const auto clockAt = [&](double t)
    {
      double c = clock.At(t);
      for (const auto& [movedAt, by] : r.adjusts)
        if (t < movedAt)
          c -= by;
      return c;
    };
    // the first frame that sounds, and the frames after it
    bool sounding = false, any = false;
    double last = -1;
    const double step = static_cast<double>(rate) / r.sinkRate;
    size_t frames = 0;
    for (const Piece& p : r.pieces)
    {
      if (p.raw || p.frameSize < 8)
        continue;
      const size_t n = p.data.size() / p.frameSize;
      for (size_t j = 0; j < n; ++j)
      {
        float v;
        memcpy(&v, &p.data[j * p.frameSize], sizeof(v));
        const double at = p.playsAt + static_cast<double>(j) * 1000 / p.rate;
        if (std::fabs(v) < 0.5 / SCALE)
        {
          sounding = false;
          continue;
        }
        if (any && !sounding)
          r.gaps++;
        const double index = IndexOf(&p.data[j * p.frameSize]);
        if (!any)
        {
          any = true;
          r.firstIndex = index;
          r.firstError = pts0 + index * 1000 / rate - clockAt(at);
          r.firstAt = at;
        }
        // (through the resampler, past its first frames, which its filter builds up)
        else if (std::fabs(index - last - step) > 0.5 && sounding && (rate == r.sinkRate || frames > 64))
          r.jumps++;
        sounding = true;
        last = index;
        frames++;
      }
    }
    for (const Piece& p : r.pieces)
      if (p.writtenAt >= r.resumedAt)
      {
        r.outputStartsAt = p.playsAt;
        break;
      }
    for (const Sample& s : samples)
    {
      const double index = PlayingIndex(r.pieces, s.at);
      if (index < 0)
        continue;
      const double ptsPlaying = pts0 + index * 1000 / rate;
      const double real = ptsPlaying - s.clock;
      r.at.push_back(s.at);
      r.real.push_back(real);
      r.player.push_back((s.lastPtsEnd - s.delayMs) - ptsPlaying);
      r.engine.push_back(s.engineError - real);
    }
    return r;
  }

  void Report(const char* name, const Row& r)
  {
    printf("RATESYNC %s: output %u Hz, first frame %.1f at %+.3f ms, jumps %d, gaps %d\n", name, r.sinkRate,
           r.firstIndex, r.firstError, r.jumps, r.gaps);
    printf("  opens: made %d, resumed %d (%.1f ms after made), end %d\n", r.opensMade, r.opensResumed,
           r.resumedAt - r.madeAt, r.opensEnd);
    for (const auto& [movedAt, by] : r.adjusts)
      printf("  the player moved its clock by %+.3f ms, %.1f ms after the resume\n", by, movedAt - r.resumedAt);
    int shown = 0;
    for (const Piece& p : r.pieces)
    {
      if (p.playsAt < r.madeAt - 300 || shown >= 12)
        continue;
      shown++;
      bool sounds = false;
      if (!p.raw && p.frameSize >= 8)
        for (size_t j = 0; (j + 1) * p.frameSize <= p.data.size(); ++j)
        {
          float v;
          memcpy(&v, &p.data[j * p.frameSize], sizeof(v));
          if (std::fabs(v) >= 0.5 / SCALE)
          {
            printf("  piece at %+8.2f ms from resume, %6.2f ms, %u Hz, sounds from its frame %zu: index %.1f\n",
                   p.playsAt - r.resumedAt, p.ms, p.rate, j, IndexOf(&p.data[j * p.frameSize]));
            sounds = true;
            break;
          }
        }
      if (!sounds)
        printf("  piece at %+8.2f ms from resume, %6.2f ms, %u Hz, silent\n", p.playsAt - r.resumedAt, p.ms,
               p.rate);
    }
    for (size_t i = 0; i < r.real.size(); ++i)
      printf("  sample %2zu: real %+8.3f  player-truth %+8.3f  engine-truth %+8.3f\n", i, r.real[i], r.player[i],
             r.engine[i]);
    std::lock_guard<std::mutex> l(TestLogLock());
    // (debug builds: the lines of pdbg7.py, with what the device really held at that time)
    for (auto& [level, line] : TestLog())
    {
      const size_t at = line.find(" t=");
      if (line.rfind("DBG", 0) != 0 || at == std::string::npos)
        continue;
      const double t = strtod(line.c_str() + at + 3, nullptr);
      if ((t < r.resumedAt - 50 || t > r.resumedAt + 450) && line.rfind("DBGSTATE", 0) != 0)
        continue;
      double ends = 0;
      for (const Piece& p : r.pieces)
        if (p.writtenAt <= t)
          ends = std::max(ends, p.playsAt + p.ms);
      printf("  dbg %+8.3f %s | device %.3f\n", t - r.resumedAt, line.c_str(), std::max(0.0, ends - t));
    }
    for (auto& [level, line] : TestLog())
      if (line.find("SyncStream") != std::string::npos || line.find("sync of audio") != std::string::npos ||
          line.find("Configure") != std::string::npos || line.find("Drain") != std::string::npos ||
          line.find("Sink") != std::string::npos)
        printf("  log: %s\n", line.c_str());
  }

  bool m_playerClock = false; // PlayerStart
  std::function<void(double)> m_whilePlaying; // each time that the player gives sound, with the ms since the start
  int m_clockSlowEvery = 0; // FakeClock::slowEvery
  double m_clockSlowMs = 0;
};

// where the sound plays once the start is over (from 1 s after the first frame that sounds). How a start
// comes out depends on how soon the sink opens the device and writes, which a loaded machine changes (with 60 ms ahead,
// a sink that took more than 10 ms to open made a late start). So each test checks, to a millisecond, what Kodi does
// with the start that the run had, as the engine measured it (its first average, which it logs) and the device shows:
// - late by more than the player's clock moves for (maxpassthroughoffsyncduration, 50 ms), or ahead by up to one
//   pause (a period, 50 ms on the simulated device): the sound lands within a millisecond of the video, and the
//   engine tells it there;
// - late by less: Kodi leaves it to the player's clock, which does not move for it: the sound stays where it
//   started, which is the error that the engine measured and told;
// - ahead by more than one pause: Kodi pauses one period, and what is left is under its threshold (30 ms) and stays:
//   the sound plays that much ahead, which the engine tells;
// and in every case the stream sounds within half a second (it is muted while its first 100 ms are averaged).
constexpr double PLAYER_MOVES_MS = 50.0;
constexpr double PAUSE_MS = 50.0;

void ExpectSettled(const Row& r)
{
  EXPECT_TRUE(r.closedFirst);
  ASSERT_TRUE(r.averaged);
  const double start = r.startAverage;
  const bool leftLate = start < 0 && -start <= PLAYER_MOVES_MS;
  const double left = start > PAUSE_MS ? start - PAUSE_MS : 0.0;
  size_t n = 0;
  double worst = 0, worstTold = 0;
  for (size_t i = 0; i < r.real.size(); ++i)
    if (r.at[i] >= r.firstAt + 1000)
    {
      ++n;
      worst = std::max(worst, std::fabs(r.real[i] - left));
      worstTold = std::max(worstTold, std::fabs(r.engine[i]));
    }
  printf("  start averaged at %+.3f ms (%s); settled: %zu samples, the worst %.3f ms off %+.3f ms, the engine tells "
         "it to %.3f ms\n",
         start, leftLate ? "late, left as it is" : (left > 0 ? "ahead by more than a pause" : "lands"), n, worst,
         left, worstTold);
  EXPECT_GE(n, 5u);
  EXPECT_LT(r.firstIndex, r.rate / 2.0);
  if (leftLate)
  {
    // the start that it handed over to the player's clock is where the sound started
    printf("  the engine told %+.3f ms first; the sound started %+.3f ms against the video\n", r.firstTold,
           r.firstError);
    EXPECT_TRUE(r.told);
    EXPECT_NEAR(start, r.firstError, 1.0);
    EXPECT_NEAR(r.firstTold, r.firstError, 1.0);
  }
  else
  {
    EXPECT_LT(worstTold, 1.0);
    EXPECT_LT(worst, 1.0);
  }
  EXPECT_EQ(r.jumps, 0);
}

// A room correction is turned on, changed and turned off in the middle of a film: the sound stays with its picture,
// with no cut, no silence and nothing twice, and the engine and the player know all the time where it is.
TEST_F(RateSync, ARoomCorrectionLeavesTheSoundWithItsPicture)
{
  int changes = 0;
  m_whilePlaying = [&](double ms)
  {
    if (ms < 1500 + changes * 900 || changes == 3)
      return;
    auto& control = m_ae->Room();
    if (++changes == 3)
      ASSERT_TRUE(control.Set(control.Get().session, {control.Get().choice.filters, false}));
    else
      ASSERT_TRUE(DelayingRoom(changes == 1 ? 340 : 60));
  };
  const Row r = Play(48000, 60, 5.5);
  Report("48k->48k, with a room correction that changes", r);
  EXPECT_EQ(3, changes);
  ASSERT_GE(r.firstIndex, 0);
  ExpectSettled(r);
  EXPECT_EQ(r.adjusts.size(), 0u);
  EXPECT_LE(r.gaps, 1); // (that of the start)
  for (size_t i = 0; i < r.player.size(); ++i)
    if (r.at[i] > r.firstAt + 1000)
      EXPECT_NEAR(0, r.player[i], 1) << i;
}

// With a room correction on, the first of a film is heard as without it, while its sync is measured: nothing of it is
// lost. (The engine holds 200 ms and the correction 170 more: silent for as long as an average takes, a start and each
// seek lost half a second.)
TEST_F(RateSync, ARoomCorrectionLosesNothingOfTheStart)
{
  ASSERT_TRUE(DelayingRoom(170));
  const Row r = Play(48000, 60);
  Report("48k->48k, with a room correction from the start", r);
  EXPECT_NEAR(r.firstIndex, 0, 0.01);
  ExpectSettled(r);
}

TEST_F(RateSync, Pcm48kAt48k)
{
  const Row r = Play(48000, 60);
  Report("48k->48k", r);
  ASSERT_GE(r.firstIndex, 0);
  EXPECT_EQ(r.sinkRate, 48000u);
  ExpectSettled(r);
}

TEST_F(RateSync, Pcm44k1At44k1)
{
  const Row r = Play(44100, 60);
  Report("44.1k->44.1k", r);
  ASSERT_GE(r.firstIndex, 0);
  EXPECT_EQ(r.sinkRate, 44100u);
  ExpectSettled(r);
}

TEST_F(RateSync, Pcm44k1To48k)
{
  const Row r = Play(44100, 60);
  Report("44.1k->48k", r);
  ASSERT_GE(r.firstIndex, 0);
  EXPECT_EQ(r.sinkRate, 48000u);
  ExpectSettled(r);
}

// a stream that starts on a stopped output: the sink closed the device, and opens it again for the first packet
TEST_F(RateSync, Pcm48kOnAClosedOutput)
{
  const Row r = Play(48000, 60, 3.0, 300, true);
  Report("48k on a closed output", r);
  ASSERT_TRUE(r.closedFirst);
  ASSERT_GE(r.firstIndex, 0);
  EXPECT_GT(r.opensEnd, r.opensResumed);
  ExpectSettled(r);
}

// the same with a device that takes 40 ms to open
TEST_F(RateSync, Pcm48kOnAClosedOutputThatOpensIn40ms)
{
  Device::Get().openMs = 40;
  const Row r = Play(48000, 60, 3.0, 300, true);
  Report("48k on a closed output, opened in 40 ms", r);
  ASSERT_TRUE(r.closedFirst);
  EXPECT_LT(r.startAverage, 0);
  ASSERT_GE(r.firstIndex, 0);
  EXPECT_GT(r.opensEnd, r.opensResumed);
  ExpectSettled(r);
}

// The start as the player makes it: the stream made paused, given until it holds three quarters of what
// it can, and the clock started at the pts after the last frame given less the delay that the stream tells then
// (Play(), m_playerClock). On a closed output, the delay counts the period that the sink puts before the first packet
// (commit G), and the sound lands. On an output that the stream opens again at its own rate (44.1 kHz), the sink
// streams its silence before the resume (a stream streams: CActiveAE::Configure()), and the device holds about 200 ms
// of it then; the delay that the stream tells holds it too, and the sound lands as well: that silence makes the
// start later, sound and picture alike, and does not put one against the other.
struct PlayerStart : RateSync
{
  PlayerStart() { m_playerClock = true; }
};

TEST_F(PlayerStart, Pcm48kOnAClosedOutput)
{
  const Row r = Play(48000, 0);
  Report("player start 48k on a closed output", r);
  printf("  the stream told %.3f ms as the clock started; the first frame played %.3f ms after the resume\n",
         r.playerDelay, r.firstAt - r.resumedAt);
  ASSERT_GE(r.firstIndex, 0);
  EXPECT_GT(r.opensEnd, r.opensResumed);
  ExpectSettled(r);
}

TEST_F(PlayerStart, Pcm44k1OnAnOutputOpenedAgain)
{
  const Row r = Play(44100, 0);
  Report("player start 44.1k on an output opened again", r);
  double held = 0;
  for (const Piece& p : r.pieces)
    if (p.writtenAt <= r.resumedAt)
      held = std::max(held, p.playsAt + p.ms - r.resumedAt);
  printf("  the stream told %.3f ms as the clock started, the device held %.3f ms at the resume; the first frame "
         "played %.3f ms after the resume\n",
         r.playerDelay, held, r.firstAt - r.resumedAt);
  ASSERT_GE(r.firstIndex, 0);
  EXPECT_EQ(r.sinkRate, 44100u);
  ExpectSettled(r);
}

// "Place sound at its start" on (point 23): no frame of the stream is muted or lost but those that would be late,
// none is put twice, no silence comes after the first that sounds, and that first one plays within a sample of the
// video (2 samples for what the device and the clock of the test can tell apart), as does the rest of the sound
struct PlaceStart : RateSync
{
};

namespace
{
size_t CountLog(const std::string& text)
{
  std::lock_guard<std::mutex> l(TestLogLock());
  size_t n = 0;
  for (auto& [level, line] : TestLog())
    n += line.find(text) != std::string::npos;
  return n;
}

void ExpectPlaced(const Row& r, unsigned rate, bool leftOut)
{
  const double sample = 1000.0 / rate;
  size_t n = 0;
  double worst = 0;
  for (size_t i = 0; i < r.real.size(); ++i)
    if (r.at[i] >= r.firstAt + 300)
    {
      ++n;
      worst = std::max(worst, std::fabs(r.real[i]));
    }
  printf("  placed: first frame %.1f at %+.4f ms, after it %zu samples, the worst %.4f ms off; %zu placed\n",
         r.firstIndex, r.firstError, n, worst, CountLog("is placed at its start"));
  EXPECT_EQ(CountLog("is placed at its start after"), 1u);
  EXPECT_TRUE(r.closedFirst);
  if (leftOut)
    EXPECT_GT(r.firstIndex, 0);
  else
  {
    // A stream given ahead of what the output takes to start loses nothing, if the output starts in
    // time. On the closed output the first frame cannot play before the period of silence that the sink writes as it
    // opens the device and the 1 ms that starts it (PlacePcmStart()): the device shows when that period plays. A
    // loaded machine can start it so late that the stream is late by then (with ThreadSanitizer, the engine took up
    // to 15 ms after the resume to send the 1 ms: 6 runs of 100 of Pcm44k1To48kAhead60, whose output, 60 ms ahead,
    // has 9 ms to spare). Kodi then leaves out the frames that would be late, if by no more than the player's clock
    // lets pass, and the first frame that plays is checked below to 2 samples: those frames and no others. So what is
    // left out is checked against the start that the run had, which the device tells to a few microseconds (the
    // engine measured 6.845 ms ahead where the device said 6.86).
    // (within a quarter of a millisecond of the edge, either is right)
    const double late = r.outputStartsAt + Device::Get().periodMs + 1.0 - r.dueAt;
    printf("  the output started %+.3f ms against what the stream needed\n", late);
    if (late > 0.25 && late <= PLAYER_MOVES_MS)
      EXPECT_GT(r.firstIndex, 0);
    else if (late < -0.25 || late > PLAYER_MOVES_MS)
      EXPECT_NEAR(r.firstIndex, 0, 0.01);
  }
  EXPECT_LT(std::fabs(r.firstError), 2 * sample);
  EXPECT_GE(n, 5u);
  EXPECT_LT(worst, 2 * sample);
  EXPECT_EQ(r.jumps, 0);
  EXPECT_EQ(r.gaps, 0);
}
} // namespace

// ahead by more than the output takes to start (one period of the sink's silence, 50 ms, and the 1 ms that starts
// it): a pause before it, and nothing is lost
TEST_F(PlaceStart, Pcm48kAhead120)
{
  const Row r = Play(48000, 120);
  Report("placed 48k ahead 120", r);
  ExpectPlaced(r, 48000, false);
  EXPECT_TRUE(r.adjusts.empty());
}

// the same with a player's clock whose every other read takes 0.4 ms before it reads the time, as one
// does whose thread is switched out there on a loaded machine: the start is measured from the delay of the output and
// the clock at one time, and is placed as without it (with ThreadSanitizer under load, one start of 100 had been
// measured 0.333 ms late and its sound placed 16 frames ahead)
TEST_F(PlaceStart, Pcm48kAhead120WithSlowClockReads)
{
  m_clockSlowEvery = 2;
  m_clockSlowMs = 0.4;
  const Row r = Play(48000, 120);
  Report("placed 48k ahead 120, slow clock reads", r);
  ExpectPlaced(r, 48000, false);
  EXPECT_TRUE(r.adjusts.empty());
}

TEST_F(PlaceStart, Pcm48kAhead300)
{
  const Row r = Play(48000, 300);
  Report("placed 48k ahead 300", r);
  ExpectPlaced(r, 48000, false);
  EXPECT_TRUE(r.adjusts.empty());
}

// ahead by less than the output takes to start: late by less than the player's clock lets pass (50 ms) once the
// output runs, and the frames that would be late are left out
TEST_F(PlaceStart, Pcm48kAhead30)
{
  const Row r = Play(48000, 30);
  Report("placed 48k ahead 30", r);
  ExpectPlaced(r, 48000, true);
  EXPECT_LT(r.firstIndex, 48 * 50);
  EXPECT_TRUE(r.adjusts.empty());
}

// late by more than the player's clock lets pass, up to MAX_LATE_START_MS: left to that clock, which moves to the
// sound; nothing left out
TEST_F(PlaceStart, Pcm48kLate30)
{
  const Row r = Play(48000, -30);
  Report("placed 48k late 30", r);
  ExpectPlaced(r, 48000, false);
  EXPECT_EQ(r.adjusts.size(), 1u);
}

TEST_F(PlaceStart, Pcm48kLate200)
{
  const Row r = Play(48000, -200);
  Report("placed 48k late 200", r);
  ExpectPlaced(r, 48000, false);
  EXPECT_EQ(r.adjusts.size(), 1u);
}

// late by more than MAX_LATE_START_MS: whole buffers are left out without going out (the sink would put its silence
// for an empty one) until it is late by no more than that, and the rest is left to the player's clock
TEST_F(PlaceStart, Pcm48kLate800)
{
  const Row r = Play(48000, -800);
  Report("placed 48k late 800", r);
  ExpectPlaced(r, 48000, true);
  EXPECT_GT(r.firstIndex, 48 * 300);
  EXPECT_EQ(r.adjusts.size(), 1u);
}

TEST_F(PlaceStart, Pcm44k1At44k1Ahead60)
{
  const Row r = Play(44100, 60);
  Report("placed 44.1k->44.1k ahead 60", r);
  EXPECT_EQ(r.sinkRate, 44100u);
  ExpectPlaced(r, 44100, false);
}

// resampled: its first frames are the filter's build-up; the first that sounds is placed
TEST_F(PlaceStart, Pcm44k1To48kAhead60)
{
  const Row r = Play(44100, 60);
  Report("placed 44.1k->48k ahead 60", r);
  EXPECT_EQ(r.sinkRate, 48000u);
  ExpectPlaced(r, 48000, false);
}

// the same on an output that takes 15 ms to open, longer than the 9 ms that the stream has to spare: the
// output starts late for it, as a loaded machine can make it, and the frames that would be late are left out (the
// check of ExpectPlaced() for a run whose output started late, every time)
TEST_F(PlaceStart, Pcm44k1To48kAhead60OnAnOutputThatOpensIn15ms)
{
  Device::Get().openMs = 15;
  const Row r = Play(44100, 60);
  Report("placed 44.1k->48k ahead 60, opened in 15 ms", r);
  EXPECT_EQ(r.sinkRate, 48000u);
  ExpectPlaced(r, 48000, false);
  EXPECT_GT(r.firstIndex, 0);
  EXPECT_TRUE(r.adjusts.empty());
}

// on a closed output that takes 40 ms to open: the stream waits for it, and is placed against it running (ahead
// by more than the output takes to start: nothing lost)
TEST_F(PlaceStart, Pcm48kOnAClosedOutputThatOpensIn40ms)
{
  Device::Get().openMs = 40;
  const Row r = Play(48000, 150, 3.0, 300, true);
  Report("placed 48k on a closed output, opened in 40 ms", r);
  ASSERT_TRUE(r.closedFirst);
  EXPECT_GT(r.opensEnd, r.opensResumed);
  ExpectPlaced(r, 48000, false);
}
