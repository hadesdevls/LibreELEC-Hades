// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// GUI sounds whose frames are not what the file says, and packets that cannot be allocated
#include "engine.h"
#include "cores/AudioEngine/Interfaces/AESound.h"

#include <cstdio>
using Sounds_ = EngineTest;

namespace
{
std::string Wav(int channels, int samples, const std::string& name, int bits = 16)
{
  const std::string path = TestFile(name);
  FILE* f = fopen(path.c_str(), "wb");
  const auto u32 = [f](uint32_t v) { fwrite(&v, 4, 1, f); };
  const auto u16 = [f](uint16_t v) { fwrite(&v, 2, 1, f); };
  const uint32_t size = samples * channels * bits / 8;
  fwrite("RIFF", 4, 1, f);
  u32(36 + size);
  fwrite("WAVEfmt ", 8, 1, f);
  u32(16);
  u16(1);
  u16(channels);
  u32(48000);
  u32(48000 * channels * bits / 8);
  u16(channels * bits / 8);
  u16(bits);
  fwrite("data", 4, 1, f);
  u32(size);
  for (uint32_t i = 0; i < size / 2; ++i)
    u16(8000);
  fclose(f);
  return path;
}
} // namespace

TEST_F(Sounds_, OfAnyNumberOfChannels)
{
  for (int channels : {1, 2, 6, 8, 9, 17, 24, 65, 120})
  {
    auto sound = m_ae->MakeSound(Wav(channels, 4800, "s" + std::to_string(channels) + ".wav"));
    if (sound)
      sound->Play();
    std::this_thread::sleep_for(150ms);
    printf("%d channels: %s\n", channels, sound ? "made" : "not made");
  }
}

TEST_F(Sounds_, Played)
{
  auto sound = m_ae->MakeSound(Wav(2, 4800, "played.wav"));
  ASSERT_TRUE(sound);
  sound->Play();
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

TEST_F(Sounds_, Empty)
{
  auto sound = m_ae->MakeSound(Wav(2, 0, "empty.wav"));
  auto one = m_ae->MakeSound(Wav(2, 1, "one.wav"));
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
