// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// A PCM stream that starts while the output still plays what came before it (a change of track,
// the next file of a list, passthrough turned off during a video): what the output is opened with
// for it, and whether it is heard. Built with the code before and after the change.
#include "engine.h"
#include "cores/AudioEngine/Interfaces/AESound.h"
#include "wav.h"

#include <algorithm>

struct AfterRaw : EngineTest
{
  AfterRaw() { m_hdmi = true; }

  static AEAudioFormat Raw(CAEStreamInfo::DataType type, int channels)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_RAW;
    f.m_sampleRate = 48000;
    for (int i = 0; i < channels; ++i)
      f.m_channelLayout += AE_CH_RAW;
    f.m_streamInfo.m_type = type;
    f.m_streamInfo.m_sampleRate = 48000;
    f.m_streamInfo.m_channels = channels;
    f.m_streamInfo.m_repeat = 1;
    return f;
  }
  void FeedRaw(int ms, size_t size = 2560)
  {
    std::vector<uint8_t> packet(size, 0x55);
    const double end = NowMs() + ms;
    while (NowMs() < end)
    {
      const uint8_t* planes[1] = {packet.data()};
      IAEStream::ExtData ext;
      unsigned done = 0;
      while (done < size && NowMs() < end)
      {
        done += m_stream->AddData(planes, done, size - done, &ext);
        if (done < size)
          std::this_thread::sleep_for(1ms);
      }
    }
  }
  static AEAudioFormat DeviceFormat()
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    return d.format;
  }
  static int PcmHeardAfter(double t)
  {
    int n = 0;
    for (const Piece& p : Device::Get().Pieces())
      n += !p.raw && p.playsAt >= t && Sounds(p);
    return n;
  }
  // a stream that ends while the output still plays it, as the player ends it when its codec or
  // its format changes (CVideoPlayerAudio::SetupOutput(): CAudioSinkAE::Drain(), then Destroy())
  void EndStream()
  {
    m_stream->Drain(true);
    m_stream.reset();
  }
  void Report(const char* what, size_t failedBefore, double since)
  {
    const AEAudioFormat f = DeviceFormat();
    printf("%s: the output is %s with %s; resamplers that did not open: %zu; PCM pieces heard "
           "since: %d\n",
           what, f.m_dataFormat == AE_FMT_RAW ? "RAW" : "PCM",
           std::string(f.m_channelLayout).c_str(), Logged("did not open") - failedBefore,
           PcmHeardAfter(since));
  }
};

// the case of passthrough of AC-3 5.1 followed by a stereo track
TEST_F(AfterRaw, StereoAfterPassthroughOfSixChannels)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  AEAudioFormat raw = Raw(CAEStreamInfo::STREAM_TYPE_AC3, 6);
  m_stream = m_ae->MakeStream(raw, 0);
  ASSERT_TRUE(m_stream);
  FeedRaw(500);
  const size_t failed = Logged("did not open");
  EndStream();
  const double since = NowMs();
  MakePcm(false);
  FeedPcm(1000);
  Report("stereo after passthrough in 6 channels", failed, since);
  const AEAudioFormat f = DeviceFormat();
  EXPECT_NE(AE_FMT_RAW, f.m_dataFormat);
  EXPECT_FALSE(f.m_channelLayout.HasChannel(AE_CH_RAW));
  EXPECT_EQ(failed, Logged("did not open"));
  EXPECT_GT(PcmHeardAfter(since), 0);
}

// ... of a stereo DTS-HD Master Audio (its parser says 4 channels), and the same stream decoded
TEST_F(AfterRaw, StereoAfterPassthroughOfFourChannels)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  AEAudioFormat raw = Raw(CAEStreamInfo::STREAM_TYPE_DTS_512, 4);
  m_stream = m_ae->MakeStream(raw, 0);
  ASSERT_TRUE(m_stream);
  FeedRaw(500, 2048);
  const size_t failed = Logged("did not open");
  EndStream();
  const double since = NowMs();
  MakePcm(false);
  FeedPcm(1000);
  Report("stereo after passthrough in 4 channels", failed, since);
  const AEAudioFormat f = DeviceFormat();
  EXPECT_NE(AE_FMT_RAW, f.m_dataFormat);
  EXPECT_FALSE(f.m_channelLayout.HasChannel(AE_CH_RAW));
  EXPECT_EQ(failed, Logged("did not open"));
  EXPECT_GT(PcmHeardAfter(since), 0);
}

// what Kodi does on purpose, and still does: a stereo stream after multichannel PCM keeps the
// channels of the output (no reopening between the two)
TEST_F(AfterRaw, StereoAfterMultichannelPcmKeepsTheOutput)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  AEAudioFormat f51;
  f51.m_dataFormat = AE_FMT_FLOAT;
  f51.m_sampleRate = 48000;
  f51.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_5_1);
  m_stream = m_ae->MakeStream(f51, 0);
  ASSERT_TRUE(m_stream);
  {
    std::vector<float> data(480 * 6, 0.5f);
    const double end = NowMs() + 500;
    while (NowMs() < end)
    {
      const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
      if (m_stream->GetSpace() < 480 * 24)
      {
        std::this_thread::sleep_for(5ms);
        continue;
      }
      m_stream->AddData(planes, 0, 480, nullptr);
    }
  }
  const int opens = Device::Get().opens;
  const size_t failed = Logged("did not open");
  EndStream();
  const double since = NowMs();
  MakePcm(false);
  FeedPcm(1000);
  Report("stereo after PCM 5.1", failed, since);
  EXPECT_EQ(6u, DeviceFormat().m_channelLayout.Count());
  EXPECT_EQ(opens, Device::Get().opens);
  EXPECT_GT(PcmHeardAfter(since), 0);
}

// passthrough that ends with nothing after it: the engine goes back to its idle output
TEST_F(AfterRaw, NothingAfterPassthrough)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  AEAudioFormat raw = Raw(CAEStreamInfo::STREAM_TYPE_AC3, 6);
  m_stream = m_ae->MakeStream(raw, 0);
  ASSERT_TRUE(m_stream);
  FeedRaw(500);
  const size_t failed = Logged("did not open");
  EndStream();
  std::this_thread::sleep_for(1500ms);
  Report("idle after passthrough in 6 channels", failed, NowMs());
  EXPECT_EQ(failed, Logged("did not open"));
  EXPECT_FALSE(DeviceFormat().m_channelLayout.HasChannel(AE_CH_RAW) &&
               DeviceFormat().m_dataFormat != AE_FMT_RAW);
}

// Follow the audio check through PCM and three IEC carriers with distinct
// synthetic samples, validating both GUI sounds and the received payload.
TEST_F(AfterRaw, MenuAroundAudioCheck)
{
  auto& device = Device::Get();
  const size_t failed = Logged("did not open");
  const size_t lost = Logged("OutputControlPort not handled for state: 4");
  auto menu = m_ae->MakeSound(WriteTestWav(2, 4800, "before-after.wav"));
  ASSERT_TRUE(menu);
  auto pcm = [&](const char* stage, unsigned channels, float target)
  {
    bool heard = WaitFor(
        [&]
        {
          for (const Piece& p : device.Pieces())
          {
            if (p.raw || p.frameSize != channels * sizeof(float) || p.rate != 48000 ||
                p.playsAt > NowMs() || !Sounds(p))
              continue;
            for (size_t at = 0; at + p.frameSize <= p.data.size(); at += p.frameSize)
            {
              unsigned correct = 0;
              for (unsigned ch = 0; ch < channels; ch++)
              {
                float value;
                std::memcpy(&value, p.data.data() + at + ch * sizeof(float), sizeof(value));
                correct += std::fabs(value - target) < 0.001f;
              }
              if (correct == channels)
                return true;
            }
          }
          return false;
        },
        2200);
    printf("CHECK %s channels=%u sample=%.5f present=%d\n", stage, channels, target, heard);
    return heard;
  };
  device.Clear();
  menu->Play();
  ASSERT_TRUE(pcm("menu before", 2, 8000.f / 32768.f));
  AEAudioFormat multichannel;
  multichannel.m_dataFormat = AE_FMT_FLOAT;
  multichannel.m_sampleRate = 48000;
  multichannel.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_7_1);
  m_stream = m_ae->MakeStream(multichannel, 0);
  ASSERT_TRUE(m_stream);
  device.Clear();
  std::vector<float> samples(480 * 8, 0.375f);
  const uint8_t* planes[1] = {reinterpret_cast<const uint8_t*>(samples.data())};
  const double until = NowMs() + 1800;
  unsigned fed = 0;
  while (fed < 40 && NowMs() < until)
  {
    if (m_stream->GetSpace() < samples.size() * sizeof(float))
    {
      std::this_thread::sleep_for(5ms);
      continue;
    }
    ASSERT_EQ(m_stream->AddData(planes, 0, 480, nullptr), 480u);
    ++fed;
  }
  ASSERT_EQ(fed, 40u);
  ASSERT_TRUE(pcm("speakers", 8, 0.375f));
  EndStream();
  struct Format
  {
    const char* name;
    CAEStreamInfo::DataType type;
    int channels;
    size_t size;
    unsigned carrier;
    int code;
  };
  const Format formats[] = {{"AC-3", CAEStreamInfo::STREAM_TYPE_AC3, 2, 2560, 48000, 1},
                            {"E-AC-3", CAEStreamInfo::STREAM_TYPE_EAC3, 2, 1792, 192000, 0x15},
                            {"TrueHD", CAEStreamInfo::STREAM_TYPE_TRUEHD, 8, 61440, 192000, 0x16}};
  for (const auto& f : formats)
  {
    SCOPED_TRACE(f.name);
    auto raw = Raw(f.type, f.channels);
    m_stream = m_ae->MakeStream(raw, 0);
    ASSERT_TRUE(m_stream);
    device.Clear();
    FeedRaw(350, f.size);
    const bool burst = WaitFor(
        [&]
        {
          for (const Piece& p : device.Pieces())
          {
            if (!p.raw || p.frameSize != f.channels * 2u || p.rate != f.carrier ||
                p.playsAt > NowMs())
              continue;
            for (size_t i = 0; i + 24 <= p.data.size(); i += 2)
              if (p.data[i] == 0x72 && p.data[i + 1] == 0xf8 && p.data[i + 2] == 0x1f &&
                  p.data[i + 3] == 0x4e && (p.data[i + 4] & 31) == f.code &&
                  std::all_of(p.data.begin() + i + 8, p.data.begin() + i + 24,
                              [](uint8_t v) { return v == 0x55; }))
                return true;
          }
          return false;
        },
        1500);
    printf("CHECK %s channels=%d rate=%u IEC=%02x payload=%d\n", f.name, f.channels, f.carrier,
           f.code, burst);
    ASSERT_TRUE(burst);
    EndStream();
  }
  MakePcm(false);
  ASSERT_TRUE(m_stream);
  device.Clear();
  FeedPcm(500, 0.50f);
  ASSERT_TRUE(pcm("stereo", 2, 0.50f));
  EndStream();
  ASSERT_TRUE(WaitFor(
      [&]
      {
        std::lock_guard<std::mutex> lock(device.lock);
        return device.endsAt <= NowMs();
      },
      2200));
  device.Clear();
  menu->Play();
  EXPECT_TRUE(pcm("menu after", 2, 8000.f / 32768.f));
  EXPECT_EQ(failed, Logged("did not open"));
  EXPECT_EQ(lost, Logged("OutputControlPort not handled for state: 4"));
}
