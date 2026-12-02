// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The player's audio sink (CAudioSinkAE) on the real engine: a packet that waits for room while
// the engine is suspended (the display reset as a video closes), and the close of the stream
#include "engine.h"

#include "cores/VideoPlayer/AudioSinkAE.h"
#include "cores/VideoPlayer/DVDClock.h"
#include "cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodec.h"
#include "cores/VideoPlayer/Interface/TimingConstants.h"

// (engine_services.cpp: what CServiceBroker::GetActiveAE() gives)
extern IAE* g_testActiveAE;

struct SinkAE : EngineTest
{
  SinkAE() { m_hdmi = true; }
  void SetUp() override
  {
    EngineTest::SetUp();
    g_testActiveAE = m_ae.get();
  }
  void TearDown() override
  {
    g_testActiveAE = nullptr;
    EngineTest::TearDown();
  }
};

namespace
{
DVDAudioFrame Frame(std::vector<float>& data)
{
  DVDAudioFrame frame{};
  frame.format.m_dataFormat = AE_FMT_FLOAT;
  frame.format.m_sampleRate = 48000;
  frame.format.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  frame.nb_frames = 4800;
  frame.framesize = 8;
  frame.planes = 1;
  data.assign(4800 * 2, 0.5f);
  frame.data[0] = reinterpret_cast<uint8_t*>(data.data());
  frame.duration = 0.1 * DVD_TIME_BASE;
  frame.pts = 0;
  frame.bits_per_sample = 32;
  return frame;
}
} // namespace

// The audio thread gives packets as the player has it; the stream is closed as
// CVideoPlayerAudio::CloseStream() closes it when the end is not played out
TEST_F(SinkAE, AStreamBeingClosedWhileTheEngineIsSuspended)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  CDVDClock clock;
  CAudioSinkAE sink(&clock);
  std::vector<float> data;
  DVDAudioFrame frame = Frame(data);
  ASSERT_TRUE(sink.Create(frame, AV_CODEC_ID_PCM_F32LE, false));
  m_ae->OnLostDisplay();
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
  std::atomic<bool> stop{false};
  std::atomic<int> calls{0};
  std::thread audio(
      [&]
      {
        while (!stop)
        {
          DVDAudioFrame f = frame;
          sink.AddPackets(f);
          ++calls;
        }
      });
  std::this_thread::sleep_for(300ms); // it waits in AddPackets() for room that does not come
  const double start = NowMs();
#ifdef HADES_ABORT_FOR_CLOSE
  sink.AbortForClose();
#endif
  stop = true;
  audio.join();
  const double took = NowMs() - start;
  printf("  the audio thread ended %.0f ms after the close, after %d packets\n", took, calls.load());
  EXPECT_LT(took, 200);
  const size_t deleted = Logged("audio stream deleted");
  sink.Destroy(true);
  m_ae->OnResetDisplay();
  // freed when the display is back (with the old code too, after FreeStream() failed)
  EXPECT_TRUE(WaitFor([&] { return Logged("audio stream deleted") > deleted; }, 3000));
}

#ifdef HADES_ABORT_FOR_CLOSE
// Closed between two packets: the next one takes nothing (AbortAddPackets() was undone by it);
// a stream made again takes packets as before
TEST_F(SinkAE, ClosedBetweenTwoPackets)
{
  CDVDClock clock;
  CAudioSinkAE sink(&clock);
  std::vector<float> data;
  DVDAudioFrame frame = Frame(data);
  ASSERT_TRUE(sink.Create(frame, AV_CODEC_ID_PCM_F32LE, false));
  sink.AbortForClose();
  const double start = NowMs();
  DVDAudioFrame f = frame;
  EXPECT_EQ(0u, sink.AddPackets(f));
  EXPECT_LT(NowMs() - start, 50);
  sink.Destroy(true);
  ASSERT_TRUE(sink.Create(frame, AV_CODEC_ID_PCM_F32LE, false));
  sink.Resume();
  f = frame;
  EXPECT_EQ(4800u, sink.AddPackets(f));
  sink.Destroy(true);
}
#endif

// The reference clock of the display, which the test has not: the clock of the host
#include "cores/VideoPlayer/VideoReferenceClock.h"
#include "windowing/VideoSync.h"
int64_t CurrentHostCounter(void);
CVideoReferenceClock::CVideoReferenceClock(bool alwaysRun)
  : CThread("RefClock"), m_alwaysRun(alwaysRun)
{
}
CVideoReferenceClock::~CVideoReferenceClock() = default;
int64_t CVideoReferenceClock::GetTime(bool)
{
  return CurrentHostCounter();
}
void CVideoReferenceClock::SetSpeed(double)
{
}
double CVideoReferenceClock::GetSpeed()
{
  return 1.0;
}
double CVideoReferenceClock::GetRefreshRate(double*)
{
  return -1;
}
bool CVideoReferenceClock::GetClockInfo(int&, double&, double&) const
{
  return false;
}
void CVideoReferenceClock::Process()
{
}
