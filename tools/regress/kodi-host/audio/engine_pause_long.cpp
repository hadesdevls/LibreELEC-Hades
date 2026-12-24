// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// A pause longer than the time the output is kept alive ("Keep audio device alive", one minute here): the output
// stays open for as long as the pause lasts (CActiveAESink::SetSilenceTimer(), STREAMPAUSED), and the stream goes on
// on the same output, as a receiver keeps its lock on it. Kept alive for no time at all ("Off", chosen in the pause),
// the output is let go as at a pause with it off; a stream stopped in its pause lets the output go after the time it
// is kept alive, as before. The stream is E-AC-3 by passthrough with a clock, so that its pause keeps its packets
// (PassthroughPause.h). These take about three minutes: the time of the keep-alive is in minutes.
#include "engine.h"

#include <atomic>

namespace
{
// a clock that runs or stands
class RunClock : public IAEClockCallback
{
public:
  double GetClock() override
  {
    std::lock_guard<std::mutex> l(m_lock);
    return m_run ? m_value + NowMs() - m_at : m_value;
  }
  double GetClockSpeed() override { return 1.0; }
  void Set(double v, bool run)
  {
    std::lock_guard<std::mutex> l(m_lock);
    m_value = v;
    m_at = NowMs();
    m_run = run;
  }
  void Run(bool run)
  {
    const double v = GetClock();
    Set(v, run);
  }

private:
  std::mutex m_lock;
  double m_value = 0;
  double m_at = 0;
  bool m_run = false;
};

constexpr size_t EAC3_SIZE = 1792;
constexpr double EAC3_MS = 32;
} // namespace

struct PauseLong : EngineTest
{
  PauseLong() { m_hdmi = true; }
  void SetUp() override
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 1);
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      TestLog().clear();
    }
    EngineTest::SetUp();
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
  }

  void Make()
  {
    AEAudioFormat format;
    format.m_dataFormat = AE_FMT_RAW;
    format.m_sampleRate = 48000;
    format.m_channelLayout += AE_CH_RAW;
    format.m_channelLayout += AE_CH_RAW;
    format.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_EAC3;
    format.m_streamInfo.m_sampleRate = 48000;
    format.m_streamInfo.m_channels = 2;
    format.m_streamInfo.m_repeat = 1;
    m_clock.Set(0, false);
    m_stream = m_ae->MakeStream(format, AESTREAM_PAUSED, &m_clock);
    ASSERT_TRUE(m_stream);
  }
  // packets for ms, or (ms < 0) until the stream holds three quarters of its cache
  void Feed(double ms)
  {
    std::vector<uint8_t> packet(EAC3_SIZE, 0x66);
    const double end = NowMs() + (ms < 0 ? 3000 : ms);
    while (NowMs() < end)
    {
      if (ms < 0 && m_stream->GetCacheTime() >= 0.75 * m_stream->GetCacheTotal())
        break;
      if (m_stream->GetSpace() < 1)
      {
        std::this_thread::sleep_for(1ms);
        continue;
      }
      const uint8_t* planes[1] = {packet.data()};
      IAEStream::ExtData ext;
      ext.pts = m_pts;
      unsigned done = 0;
      while (done < EAC3_SIZE && NowMs() < end + 1000)
      {
        done += m_stream->AddData(planes, done, static_cast<unsigned>(EAC3_SIZE - done), done ? nullptr : &ext);
        if (done < EAC3_SIZE)
          std::this_thread::sleep_for(1ms);
      }
      m_pts += EAC3_MS;
    }
  }
  // fed to three quarters of the cache, the clock started and the stream resumed; then ms of playing
  void Play(double ms)
  {
    Feed(-1);
    m_clock.Set(m_pts - StartDelay(m_stream.get()) * 1000, true);
    m_stream->Resume();
    Feed(ms);
  }
  // a pause as the player makes it: the clock stopped, then the stream paused
  void Pause()
  {
    m_clock.Run(false);
    m_stream->Pause();
  }
  void Resume()
  {
    m_clock.Run(true);
    m_stream->Resume();
  }
  bool IsOpen()
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    return d.open;
  }
  int Opens()
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    return d.opens;
  }
  // E-AC-3 that the device played after a time (a burst of it: not a pause burst, not zeros)
  bool PlayedAfter(double at)
  {
    for (const Piece& p : Device::Get().Pieces())
    {
      if (!p.raw || p.playsAt < at)
        continue;
      for (size_t i = 0; i + 10 <= p.data.size(); i += 2)
        if (p.data[i] == 0x72 && p.data[i + 1] == 0xF8 && p.data[i + 2] == 0x1F && p.data[i + 3] == 0x4E &&
            (p.data[i + 4] & 0x1F) != 3 && p.data[i + 8] == 0x66 && p.data[i + 9] == 0x66)
          return true;
    }
    return false;
  }

  RunClock m_clock;
  double m_pts = 0;
};

TEST_F(PauseLong, KeepsTheOutputOpenLongerThanKeptAlive)
{
  Make();
  Play(2000);
  ASSERT_TRUE(IsOpen());
  const int opens = Opens();
  Pause();
  printf("  the pause kept its packets: %s\n",
         Logged("is paused as before") == 0 ? "yes" : "no (paused as before, its packets let go)");
  // kept alive for a minute: closed after 70 s before (a minute of silence, then 10 s drained)
  const double pausedAt = NowMs();
  const bool closed = WaitFor([&] { return !IsOpen(); }, 75000);
  printf("  paused %.1f s: the output %s\n", (NowMs() - pausedAt) / 1000, closed ? "was closed" : "stayed open");
  EXPECT_FALSE(closed) << "the output was closed in a pause longer than the time it is kept alive";
  const double resumedAt = NowMs();
  Resume();
  Feed(1500);
  EXPECT_EQ(Opens(), opens) << "the output was opened again for the resume";
  EXPECT_TRUE(PlayedAfter(resumedAt)) << "no E-AC-3 after the resume";
}

TEST_F(PauseLong, OffChosenInThePauseLetsTheOutputGo)
{
  Make();
  Play(1000);
  ASSERT_TRUE(IsOpen());
  Pause();
  std::this_thread::sleep_for(3s);
  ASSERT_TRUE(IsOpen());
  // "Keep audio device alive": Off, as the settings tell the engine
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
  m_ae->OnSettingsChange();
  const double at = NowMs();
  // drained, then closed 10 s later, as at a pause with it off
  const bool closed = WaitFor([&] { return !IsOpen(); }, 13000);
  printf("  off chosen in the pause: the output %s after %.1f s\n", closed ? "closed" : "still open",
         (NowMs() - at) / 1000);
  EXPECT_TRUE(closed) << "the output was still held 13 s after keep-alive was set to Off in the pause";
  if (!closed)
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      if (line.find("Sink") != std::string::npos || line.find("kept alive") != std::string::npos)
        printf("  log: %s\n", line.c_str());
  }
}

TEST_F(PauseLong, StoppedInThePauseClosesAfterKeptAlive)
{
  Make();
  Play(1000);
  ASSERT_TRUE(IsOpen());
  Pause();
  std::this_thread::sleep_for(2s);
  m_stream.reset();
  const double stoppedAt = NowMs();
  // as before: a minute of silence, then drained and closed 10 s later (the output may be opened again
  // for the sounds of the GUI meanwhile); not held as the pause was
  std::this_thread::sleep_for(50s);
  EXPECT_TRUE(IsOpen()) << "the output was closed before the time it is kept alive after the stop";
  const bool closed = WaitFor([&] { return !IsOpen(); }, 25000);
  printf("  stopped in the pause: the output %s %.1f s after the stop\n", closed ? "closed" : "still open",
         (NowMs() - stoppedAt) / 1000);
  EXPECT_TRUE(closed) << "the output was still held 75 s after the stream stopped in its pause";
}
