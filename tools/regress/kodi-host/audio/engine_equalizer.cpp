// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The filters that the user chose, in the whole engine: what the device gets each time that it opens
#include "engine.h"

#include <algorithm>

struct Equalizer : EngineTest
{
  // As when the user applies the filters of a file.
  void Apply(const std::string& text)
  {
    using namespace AE::PEQ;
    auto file = Import(text);
    ASSERT_TRUE(std::holds_alternative<Filters>(file));
    auto& control = Engine().Equalizer();
    ASSERT_TRUE(control.Set(control.Get().session,
                            {std::make_shared<const Filters>(std::move(std::get<Filters>(file))), true}));
  }
  ActiveAE::CActiveAE& Engine() { return *m_ae; }

  void Play(unsigned int rate, AEStdChLayout layout, int ms)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = rate;
    f.m_channelLayout = CAEChannelInfo(layout);
    m_stream = m_ae->MakeStream(f, 0);
    ASSERT_TRUE(m_stream);
    const unsigned int channels = f.m_channelLayout.Count(), frames = rate / 100;
    std::vector<float> data(frames * channels, 0.5f);
    const double end = NowMs() + ms;
    while (NowMs() < end)
    {
      const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
      if (m_stream->GetSpace() < data.size() * sizeof(float))
        std::this_thread::sleep_for(5ms);
      else
        m_stream->AddData(planes, 0, frames, nullptr);
    }
  }
  void Stop()
  {
    m_stream->Flush();
    m_stream.reset();
    Device::Get().Clear();
  }
  // The loudest sample that the device was given, and its last one that sounds.
  std::pair<float, float> Level(unsigned int rate)
  {
    float loudest = 0, last = 0;
    for (const Piece& p : Device::Get().Pieces())
      if (!p.raw && p.rate == rate)
        for (size_t i = 0; i + 4 <= p.data.size(); i += 4)
        {
          float value;
          memcpy(&value, &p.data[i], 4);
          loudest = std::max(loudest, std::abs(value));
          if (std::abs(value) > 0.01f)
            last = value;
        }
    return {loudest, last};
  }
  static constexpr float LOWERED = 0.250594f; // 0.5 at -6 dB
};

// The choice outlives every output: it is made before any, and it is there at
// another rate, with other speakers, after the device closed and after sleep.
TEST_F(Equalizer, EveryOpeningPlaysTheFilters)
{
  ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB\nFilter: ON PK Fc 8000 Hz Gain -3 dB Q 1"));
  auto& control = Engine().Equalizer();
  for (const auto& [rate, layout] :
       {std::pair{48000u, AE_CH_LAYOUT_2_0}, std::pair{96000u, AE_CH_LAYOUT_5_1},
        std::pair{44100u, AE_CH_LAYOUT_2_0}, std::pair{48000u, AE_CH_LAYOUT_7_1}})
  {
    SCOPED_TRACE(rate);
    ASSERT_NO_FATAL_FAILURE(Play(rate, layout, 400));
    EXPECT_NEAR(LOWERED, Level(rate).second, 0.001);
    const auto state = control.Get();
    ASSERT_TRUE(state.output);
    EXPECT_EQ(rate, state.output->sampleRate);
    EXPECT_EQ(CAEChannelInfo(layout).Count(), state.output->speakers.size());
    EXPECT_EQ(0u, state.unusable);
    Stop();
  }
  MakePcm(false);
  FeedPcm(300);
  m_ae->Suspend();
  std::this_thread::sleep_for(100ms);
  m_ae->Resume();
  Device::Get().Clear();
  FeedPcm(600);
  EXPECT_NEAR(LOWERED, Level(48000).second, 0.001);
  EXPECT_LT(Level(48000).first, 0.3f);
}

// The sink opens the device again by itself after a pause that closed it.
TEST_F(Equalizer, ADeviceClosedWhileIdleComesBackWithTheFilters)
{
  ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB"));
  MakePcm(true);
  FeedPcm(200);
  auto& device = Device::Get();
  ASSERT_TRUE(WaitFor(
      [&] {
        std::lock_guard<std::mutex> lock(device.lock);
        return device.opens > 0 && !device.open;
      },
      2500));
  m_stream->Resume();
  ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2500));
  FeedPcm(300);
  EXPECT_LT(Level(48000).first, 0.3f);
  EXPECT_NEAR(LOWERED, Level(48000).second, 0.001);
}

// A user who signs out takes the filters along.
TEST_F(Equalizer, TheNextUserStartsWithoutFilters)
{
  ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB"));
  ASSERT_NO_FATAL_FAILURE(Play(48000, AE_CH_LAYOUT_2_0, 400));
  EXPECT_NEAR(LOWERED, Level(48000).second, 0.001);
  Stop();
  Engine().Equalizer().Leave();
  ASSERT_NO_FATAL_FAILURE(Play(48000, AE_CH_LAYOUT_2_0, 400));
  EXPECT_NEAR(0.5f, Level(48000).second, 0.001);
}

TEST_F(Equalizer, PassthroughKeepsItsBytes)
{
  ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB"));
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_sampleRate = 48000;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  f.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_EAC3;
  f.m_streamInfo.m_sampleRate = 48000;
  f.m_streamInfo.m_channels = 6;
  f.m_streamInfo.m_repeat = 1;
  m_stream = m_ae->MakeStream(f, 0);
  ASSERT_TRUE(m_stream);
  std::vector<uint8_t> packet(1792, 0x55);
  const double end = NowMs() + 500;
  while (NowMs() < end)
  {
    const uint8_t* planes[1] = {packet.data()};
    IAEStream::ExtData ext;
    if (!m_stream->AddData(planes, 0, packet.size(), &ext))
      std::this_thread::sleep_for(1ms);
  }
  EXPECT_FALSE(Engine().Equalizer().Get().output);
  size_t bursts = 0;
  for (const Piece& p : Device::Get().Pieces())
    if (p.raw && Sounds(p))
    {
      ++bursts;
      const auto payload = std::count(p.data.begin(), p.data.end(), 0x55);
      EXPECT_GE(payload, 1792);
      EXPECT_EQ(0, payload % 1792);
    }
  EXPECT_GT(bursts, 1u);
}
