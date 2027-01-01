// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// GUI sounds whose frames are not what the file says, and packets that cannot be allocated
#include "engine.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAESound.h"
#include "cores/AudioEngine/Interfaces/AEResample.h"
#include "cores/AudioEngine/Interfaces/AESound.h"

#include "wav.h"

#include <utility>

namespace
{
// Drive the same transition as Configure() with no worker changing the format.
class SoundFormats final : public ActiveAE::CActiveAE
{
public:
  void Check(int mode, AEDataFormat layout, unsigned int rate)
  {
    m_settings = {};
    m_settings.guisoundmode = mode;
    m_internalFormat.m_dataFormat = AE_FMT_FLOAT;
    m_internalFormat.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    m_internalFormat.m_sampleRate = 48000;
    m_internalFormat.m_frameSize = 2 * sizeof(float);
    m_internalFormat.m_frames = 128;
    struct Input final : ActiveAE::CActiveAEStream
    {
      Input(AEAudioFormat& format, CActiveAE* engine) : CActiveAEStream(&format, 1, engine) {}
    } input(m_internalFormat, this);
    ActiveAE::CActiveAESound gui("", this), disc("", this);
    disc.SetContent();
    gui.SetConverted(true);
    disc.SetConverted(true);
    m_sounds = {&gui, &disc};
    m_streams = {&input};
    m_sounds_playing.push_back({&disc, 0});

    const auto before = m_internalFormat;
    ResetSoundsForFormat(before);
    EXPECT_TRUE(gui.IsConverted());
    EXPECT_TRUE(disc.IsConverted());
    EXPECT_FALSE(m_sounds_playing.empty());

    m_internalFormat.m_sampleRate = rate;
    m_internalFormat.m_dataFormat = layout;
    ResetSoundsForFormat(before);
    EXPECT_FALSE(gui.IsConverted());
    EXPECT_FALSE(disc.IsConverted());
    EXPECT_TRUE(m_sounds_playing.empty());
    m_sounds_playing.clear();
    m_sounds.clear();
    m_streams.clear();
  }
};
} // namespace

TEST(SoundFormats, AStreamCanChangeTheFormatWhileMenuSoundsWait)
{
  for (int mode : {AE_SOUND_IDLE, AE_SOUND_OFF, AE_SOUND_ALWAYS})
  {
    SoundFormats engine;
    engine.Check(mode, AE_FMT_FLOATP, 48000);
    // A rate change alone is invisible to the mixer's plane and channel checks.
    engine.Check(mode, AE_FMT_FLOAT, 96000);
  }
}

using Sounds_ = EngineTest;

TEST_F(Sounds_, OfAnyNumberOfChannels)
{
  for (int channels : {1, 2, 6, 8, 9, 17, 24, 65, 120})
  {
    auto sound = m_ae->MakeSound(WriteTestWav(channels, 4800, "s" + std::to_string(channels) + ".wav"));
    if (sound)
      sound->Play();
    std::this_thread::sleep_for(150ms);
    printf("%d channels: %s\n", channels, sound ? "made" : "not made");
  }
}

TEST_F(Sounds_, Played)
{
  auto sound = m_ae->MakeSound(WriteTestWav(2, 4800, "played.wav"));
  ASSERT_TRUE(sound);
  sound->Play();
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

TEST_F(Sounds_, Empty)
{
  auto sound = m_ae->MakeSound(WriteTestWav(2, 0, "empty.wav"));
  auto one = m_ae->MakeSound(WriteTestWav(2, 1, "one.wav"));
}

TEST_F(Sounds_, PacketsThatCannotBeAllocated)
{
  SampleConfig config{};
  config.fmt = AV_SAMPLE_FMT_FLTP;
  config.channels = 2;
  config.sample_rate = 48000;
  config.channel_layout = AV_CH_LAYOUT_STEREO;
  for (int samples : {0, -1, 0x7fffffff})
  {
    // (dirties the memory that the planes are made in)
    for (int i = 0; i < 8; ++i)
    {
      auto p = new uint64_t[2]{0x4141414141414141, 0x4141414141414141};
      delete[] p;
    }
    ActiveAE::CSoundPacket packet(config, samples);
    EXPECT_EQ(0, packet.max_nb_samples);
  }
}

// A suspended engine defers the data port. Shutdown must still honor releases,
// including a sound whose registration never reached the worker.
TEST_F(Sounds_, ReleasesOnShutdown)
{
  auto held = m_ae->MakeSound(WriteTestWav(2, 4800, "held.wav"));
  auto playing = m_ae->MakeSound(WriteTestWav(2, 48000, "playing.wav"));
  ASSERT_TRUE(held && playing);
  held->SetVolume(0.25f);
  playing->Play();
  playing->Play();
  ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
  ASSERT_TRUE(m_ae->Suspend());
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
  auto queued = m_ae->MakeSound(WriteTestWav(2, 4800, "queued.wav"));
  ASSERT_TRUE(queued);
  queued->Play();
  playing.reset();
  queued.reset();

  // Count destruction even when the full host run has leak detection off.
  class CountedSound final : public ActiveAE::CActiveAESound
  {
  public:
    CountedSound(ActiveAE::CActiveAE* engine, std::shared_ptr<std::atomic<int>> count)
      : CActiveAESound("counted", engine),
        m_count(std::move(count))
    {
    }
    ~CountedSound() override { ++*m_count; }

  private:
    std::shared_ptr<std::atomic<int>> m_count;
  };
  auto count = std::make_shared<std::atomic<int>>(0);
  IAE::SoundPtr pending{new CountedSound(m_ae.get(), count), IAESoundDeleter(*m_ae)};
  pending.reset();
  EXPECT_EQ(count->load(), 0);
  m_ae->Shutdown();
  EXPECT_EQ(count->load(), 1);
  EXPECT_FLOAT_EQ(held->GetVolume(), 0.25f);
  held.reset();
  m_ae->Shutdown();
  EXPECT_EQ(count->load(), 1);
}

// Keep the actual engine and look at when each sample reaches the simulated
// device. A single sound can span several writes, especially after Select.
class MenuKeys : public EngineTest
{
protected:
  void SetUp() override
  {
    m_hdmi = true;
    auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
    m_before = settings->GetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE);
    settings->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 1);
    EngineTest::SetUp();
  }

  void TearDown() override
  {
    EngineTest::TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, m_before);
  }

  void Repeat(int interval, int step, bool startWithSelect)
  {
    Device& device = Device::Get();
    device.stepMs = step;
    auto arrow = m_ae->MakeSound(WriteTestWav(1, 1478, "arrow.wav"));
    auto select = m_ae->MakeSound(WriteTestWav(1, 10664, "select.wav"));
    ASSERT_TRUE(arrow && select);
    arrow->Play();
    ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
    std::this_thread::sleep_for(460ms);
    const int opens = device.Opens();
    ASSERT_EQ(device.periodMs.load(), 50);
    ASSERT_EQ(device.bufferMs.load(), 200);

    constexpr int count = 17;
    double requested[count], predicted[count];
    const auto origin = SteadyClock::now();
    const double first = NowMs();
    for (int i = 0; i < count; ++i)
    {
      std::this_thread::sleep_until(origin + std::chrono::milliseconds(i * interval));
      predicted[i] = 1000.0 * m_ae->GetSoundDelay();
      requested[i] = NowMs();
      (i == 0 && startWithSelect ? select : arrow)->Play();
    }

    std::this_thread::sleep_for(1000ms);
    ASSERT_EQ(device.Opens(), opens);
    std::vector<double> starts;
    std::vector<int> lengths;
    double last = 0;
    int span = 0;
    int full = 0;
    for (const auto& piece : device.Pieces())
    {
      if (piece.playsAt < first)
        continue;
      if (last > 0)
        EXPECT_NEAR(piece.playsAt, last, 0.01);
      last = piece.playsAt + piece.ms;
      ASSERT_FALSE(piece.raw);
      ASSERT_EQ(piece.rate, 48000u);
      ASSERT_GT(piece.frameSize, 0u);
      ASSERT_EQ(piece.frameSize % sizeof(float), 0u);
      if (piece.writtenAt > requested[count - 1] + 800)
      {
        EXPECT_DOUBLE_EQ(piece.ms, 50);
        ++full;
      }
      for (size_t pos = 0; pos + piece.frameSize <= piece.data.size(); pos += piece.frameSize)
      {
        bool playing = false;
        for (size_t j = 0; j < piece.frameSize; j += sizeof(float))
        {
          float sample;
          memcpy(&sample, piece.data.data() + pos + j, sizeof(sample));
          playing |= std::fabs(sample) > 0.01f;
        }
        if (playing)
        {
          if (!span)
            starts.push_back(piece.playsAt + (pos / piece.frameSize) / 48.0);
          ++span;
        }
        else if (span)
          lengths.push_back(std::exchange(span, 0));
      }
    }
    EXPECT_GT(full, 0) << "Full periods again once idle";
    ASSERT_EQ(starts.size(), count);
    ASSERT_EQ(lengths.size(), count);
    for (int i = 0; i < count; ++i)
    {
      SCOPED_TRACE(i);
      EXPECT_EQ(lengths[i], i == 0 && startWithSelect ? 10664 : 1478);
      EXPECT_NEAR(requested[i] - first, i * interval, 12);
      const double delay = starts[i] - requested[i];
      EXPECT_GE(delay, 0.0);
      // Select deliberately queues five periods of real audio. Check every
      // sample of it above and the steady rate after that queue drains.
      if (!startWithSelect || i > 4)
      {
        EXPECT_LE(delay, 110);
        EXPECT_NEAR(delay, predicted[i], step + REACTION_MAX_MS);
        if (i > 0)
          EXPECT_NEAR(starts[i] - starts[i - 1], interval, startWithSelect ? 50.01 : 12.51);
      }
    }
  }

private:
  int m_before{0};
};

TEST_F(MenuKeys, RepeatedArrows)
{
  Repeat(125, 0, false);
}

TEST_F(MenuKeys, PositionInWholePeriods)
{
  Repeat(125, 50, false);
}

TEST_F(MenuKeys, SelectThenQuickArrows)
{
  Repeat(83, 0, true);
}

// A delayed write can use most of the idle PCM margin. The next one can
// take longer than a period. The device must have data for both and the
// extra margin must go away when writes are on time again.
TEST_F(MenuKeys, SlowWrites)
{
  Device& device = Device::Get();
  auto arrow = m_ae->MakeSound(WriteTestWav(1, 1478, "arrow.wav"));
  ASSERT_TRUE(arrow);
  arrow->Play();
  ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
  std::this_thread::sleep_for(100ms);
  const int opens = device.Opens();
  const double first = NowMs();

  for (const int late : {34, 76, 76})
  {
    device.lateAfterFlushMs = late;
    device.lateNext = true;
    ASSERT_TRUE(WaitFor([&] { return !device.lateNext; }, 500));
    std::this_thread::sleep_for(std::chrono::milliseconds(late + 60));
  }

  const double until = NowMs();
  std::this_thread::sleep_for(2500ms);
  ASSERT_EQ(device.Opens(), opens);
  double previous = 0;
  int during = 0;
  int after = 0;
  for (const auto& piece : device.Pieces())
  {
    if (piece.writtenAt >= first && previous)
    {
      EXPECT_NEAR(piece.playsAt, previous, 0.01);
      if (piece.writtenAt <= until)
        ++during;
      if (piece.writtenAt > until + 2250)
      {
        EXPECT_DOUBLE_EQ(piece.ms, 50);
        EXPECT_LE(piece.playsAt - piece.writtenAt, 55);
        ++after;
      }
    }
    previous = piece.playsAt + piece.ms;
  }
  EXPECT_GT(during, 3);
  EXPECT_GT(after, 1);
}
