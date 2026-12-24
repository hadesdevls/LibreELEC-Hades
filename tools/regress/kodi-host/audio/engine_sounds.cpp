// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// GUI sounds whose frames are not what the file says, and packets that cannot be allocated
#include "engine.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAESound.h"
#include "cores/AudioEngine/Interfaces/AESound.h"

#include "wav.h"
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
