// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// A stream whose channels are not in the order of FFmpeg is put in that order before the engine has it
// (CActiveAEStream::RemapBuffer()). Every frame that the player gives has to go out once, with each channel where
// it belongs: the first buffer of the stream, the full ones and a last one that is only part full (Drain()).
// And a stream with more channels than the output: each one goes to the two that are left at the level that the track
// or the user asks for.
#include "engine.h"

#include "cores/AudioEngine/Utils/DownmixLevels.h"
using Remap = EngineTest;

namespace
{
struct Out
{
  size_t sounding = 0; // frames with sound
  size_t wrong = 0; // of those, frames whose left is not 0.25 and right 0.75
};

Out Count()
{
  Out o;
  Device& d = Device::Get();
  int left = -1, right = -1;
  {
    std::lock_guard<std::mutex> l(d.lock);
    for (unsigned i = 0; i < d.format.m_channelLayout.Count(); ++i)
    {
      if (d.format.m_channelLayout[i] == AE_CH_FL)
        left = i;
      if (d.format.m_channelLayout[i] == AE_CH_FR)
        right = i;
    }
  }
  if (left < 0 || right < 0)
    return o;
  for (const Piece& p : d.Pieces())
  {
    if (p.raw || p.frameSize < 8)
      continue;
    for (size_t at = 0; at + p.frameSize <= p.data.size(); at += p.frameSize)
    {
      float l, r;
      memcpy(&l, &p.data[at + 4 * left], 4);
      memcpy(&r, &p.data[at + 4 * right], 4);
      if (std::fabs(l) > 0.01f || std::fabs(r) > 0.01f)
      {
        ++o.sounding;
        if (std::fabs(l - 0.25f) > 0.01f || std::fabs(r - 0.75f) > 0.01f)
          ++o.wrong;
      }
    }
  }
  return o;
}

// frames of 0.75 on the right and 0.25 on the left, right first or left first, given to the stream and drained
void Play(IAE::StreamPtr& stream, std::unique_ptr<ActiveAE::CActiveAE>& ae, bool rightFirst, unsigned total)
{
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = 48000;
  f.m_channelLayout.Reset();
  f.m_channelLayout += rightFirst ? AE_CH_FR : AE_CH_FL;
  f.m_channelLayout += rightFirst ? AE_CH_FL : AE_CH_FR;
  stream = ae->MakeStream(f, 0, nullptr);
  ASSERT_TRUE(stream);
  std::vector<float> data(total * 2);
  for (unsigned i = 0; i < total; ++i)
  {
    data[2 * i] = rightFirst ? 0.75f : 0.25f;
    data[2 * i + 1] = rightFirst ? 0.25f : 0.75f;
  }
  const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
  unsigned done = 0;
  const double end = NowMs() + 8000;
  while (done < total && NowMs() < end)
    done += stream->AddData(planes, done, std::min(480u, total - done), nullptr);
  ASSERT_EQ(done, total);
  stream->Drain(true);
  std::this_thread::sleep_for(1000ms);
}
} // namespace

// the channels in the order of FFmpeg: no remapping, the reference for the test below
TEST_F(Remap, InOrderEveryFrameGoesOut)
{
  const unsigned total = 48 * 300 + 100;
  Play(m_stream, m_ae, false, total);
  const Out o = Count();
  printf("REMAP in order: fed %u, out %zu, with a channel out of place %zu\n", total, o.sounding, o.wrong);
  EXPECT_EQ(o.sounding, total);
  EXPECT_EQ(o.wrong, 0u);
}

// right before left: remapped
TEST_F(Remap, RemappedEveryFrameGoesOut)
{
  const unsigned total = 48 * 300 + 100;
  Play(m_stream, m_ae, true, total);
  const Out o = Count();
  printf("REMAP remapped: fed %u, out %zu, with a channel out of place %zu, remapper %zu\n", total, o.sounding,
         o.wrong, Logged("initialize remapper"));
  EXPECT_EQ(Logged("initialize remapper"), 1u);
  EXPECT_EQ(o.sounding, total);
  EXPECT_EQ(o.wrong, 0u);
}

// 5.1 on two speakers, with the original volume kept or not, and with the bass of the LFE or without it
struct Downmix : EngineTest, testing::WithParamInterface<std::tuple<bool, int>>
{
  void TearDown() override
  {
    const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_MAINTAINORIGINALVOLUME, false);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_MIXSUBLEVEL, 0);
    EngineTest::TearDown();
  }
};

TEST_P(Downmix, EachChannelAtTheLevelAskedFor)
{
  using namespace KODI::AE::DOWNMIX;
  const auto [keepVolume, sub] = GetParam();
  const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
  s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, AE_CH_LAYOUT_2_0);
  s->SetBool(CSettings::SETTING_AUDIOOUTPUT_MAINTAINORIGINALVOLUME, keepVolume);
  s->SetInt(CSettings::SETTING_AUDIOOUTPUT_MIXSUBLEVEL, sub);
  m_ae->OnSettingsChange();

  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = 48000;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_5_1);
  const auto level = [](AEChannel channel)
  {
    switch (channel)
    {
      case AE_CH_FL: return 0.1;
      case AE_CH_FR: return 0.05;
      case AE_CH_FC: return 0.2;
      case AE_CH_LFE: return 0.12;
      case AE_CH_BL: case AE_CH_SL: return 0.15;
      default: return 0.08;
    }
  };
  constexpr unsigned frames = 14400;
  const unsigned channels = f.m_channelLayout.Count();
  ASSERT_EQ(channels, 6u);
  std::vector<float> data(frames * channels);
  for (unsigned i = 0; i < data.size(); ++i)
    data[i] = level(f.m_channelLayout[i % channels]);
  const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};

  // One track that changes what it asks for: nothing, its own levels (-6 and -4.5 dB), those with the dialogue
  // raised by the video and the setting, and the centre of the track set aside.
  const double low = std::pow(10, -4.5 / 20);
  struct
  {
    double centre;
    double surround;
    double expectCentre; // in dB
    double expectSurround;
  } const parts[]{
      {CentreMixLevel({}, true, 0, 0), SurroundMixLevel({}), -3.01, -3.01},
      {CentreMixLevel(0.5, true, 0, 0), SurroundMixLevel(low), -6.02, -4.5},
      {CentreMixLevel(0.5, true, 3, 1.5), SurroundMixLevel(0.5), -1.52, -6.02},
      {CentreMixLevel(0.5, false, 0, 0), SurroundMixLevel(low), -3.01, -4.5},
  };
  m_stream = m_ae->MakeStream(f, 0, nullptr);
  ASSERT_TRUE(m_stream);
  for (const auto& part : parts)
  {
    IAEStream::ExtData ext;
    ext.hasDownmix = true;
    ext.centerMixLevel = part.centre;
    ext.surroundMixLevel = part.surround;
    unsigned done = 0;
    const double end = NowMs() + 8000;
    while (done < frames && NowMs() < end)
      done += m_stream->AddData(planes, done, std::min(480u, frames - done), &ext);
    ASSERT_EQ(done, frames);
  }
  m_stream->Drain(true);
  std::this_thread::sleep_for(1000ms);

  std::vector<std::array<float, 2>> out;
  for (const Piece& p : Device::Get().Pieces())
  {
    ASSERT_EQ(p.frameSize, 8u);
    for (size_t at = 0; at < p.data.size(); at += p.frameSize)
    {
      std::array<float, 2> v;
      memcpy(v.data(), &p.data[at], sizeof(v));
      if (v[0] != 0 || v[1] != 0)
        out.push_back(v);
    }
  }
  ASSERT_EQ(out.size(), frames * std::size(parts));
  size_t at = 0;
  for (const auto& part : parts)
  {
    const double c = std::pow(10, part.expectCentre / 20);
    const double r = std::pow(10, part.expectSurround / 20);
    const double bass = sub / 100. * M_SQRT1_2;
    const double room = keepVolume ? 1 : 1 + c + r + bass;
    const double left = (0.1 + c * 0.2 + r * 0.15 + bass * 0.12) / room;
    const double right = (0.05 + c * 0.2 + r * 0.08 + bass * 0.12) / room;
    double error = 0;
    for (unsigned i = 0; i < frames; ++i, ++at)
      error = std::max({error, std::abs(out[at][0] - left), std::abs(out[at][1] - right)});
    printf("DOWNMIX volume kept %d, LFE %d %%, centre %.1f dB, surround %.1f dB: left %.4f, right %.4f, largest error %.5f\n",
           keepVolume, sub, part.expectCentre, part.expectSurround, left, right, error);
    EXPECT_LT(error, 0.0005);
  }
}
INSTANTIATE_TEST_SUITE_P(Settings, Downmix, testing::Combine(testing::Bool(), testing::Values(0, 50)));
