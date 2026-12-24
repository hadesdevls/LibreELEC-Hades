// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The places where the engine and the player shared a value without a lock. Run with TSan: the
// question is whether it reports a race on m_streamSpace (Configure()), on the nb_samples of a buffer
// (UpdateStream() against AddData()), or on the latency and the cache of the output (InitSink() against
// GetSyncInfo() and GetMaxDelay()). The checks below only make sure that the tests really ran.
#include "engine.h"
using Races = EngineTest;
struct RacesHdmi : EngineTest // an output that goes with the display
{
  RacesHdmi() { m_hdmi = true; }
};

namespace
{
void MakeAt(EngineTest* t, IAE::StreamPtr& stream, std::unique_ptr<ActiveAE::CActiveAE>& ae, unsigned rate)
{
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = rate;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  stream = ae->MakeStream(f, 0, nullptr);
}
} // namespace

// the player asks for space while the engine sets the new stream up
TEST_F(Races, SpaceAsTheStreamIsSetUp)
{
  for (int round = 0; round < 3; ++round)
  {
    MakePcm(false);
    unsigned int space = 0;
    const double end = NowMs() + 2000;
    while (space == 0 && NowMs() < end)
      space = m_stream->GetSpace();
    EXPECT_GT(space, 0u);
    EXPECT_EQ(space % 8, 0u); // whole stereo float frames
    m_stream.reset();
  }
}

// the player takes the buffers that the engine gave it a little late, while the engine counts what they hold
TEST_F(Races, BuffersCountedAsThePlayerTakesThem)
{
  for (unsigned rate : {48000u, 96000u})
  {
    MakeAt(this, m_stream, m_ae, rate);
    ASSERT_TRUE(m_stream);
    const unsigned frames = rate / 100;
    std::vector<float> data(frames * 2, 0.5f);
    const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
    unsigned taken = 0;
    for (int i = 0; i < 120; ++i)
    {
      taken += m_stream->AddData(planes, 0, frames, nullptr);
      std::this_thread::sleep_for(8ms);
    }
    EXPECT_GT(taken, frames * 60);
    EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
    m_stream.reset();
  }
}

// the player asks where the sound is, and how much there may be before it, while the output is opened again. Each asks all
// the time, and more than once: the engine takes the same lock right before and right after, and only an answer that
// falls between the two tells
TEST_F(RacesHdmi, OutputMeasuredAsItOpensAgain)
{
  MakePcm(false);
  FeedPcm(300);
  std::atomic<bool> stop{false};
  std::atomic<size_t> places{0}, limits{0};
  std::vector<std::thread> player;
  for (int i = 0; i < 2; ++i)
    player.emplace_back([&] {
      while (!stop)
        places += std::isfinite(m_stream->GetSyncInfo().delay);
    });
  player.emplace_back([&] {
    while (!stop)
      limits += m_stream->GetMaxDelay() > 0;
  });
  for (int round = 0; round < 20; ++round)
  {
    const int opens = Device::Get().Opens();
    m_ae->OnLostDisplay();
    std::this_thread::sleep_for(20ms);
    m_ae->OnResetDisplay();
    EXPECT_TRUE(WaitFor([&] { return Device::Get().Opens() > opens; }, 3000));
    std::this_thread::sleep_for(30ms);
  }
  stop = true;
  for (std::thread& t : player)
    t.join();
  EXPECT_GT(places, 1000u);
  EXPECT_GT(limits, 1000u);
}
