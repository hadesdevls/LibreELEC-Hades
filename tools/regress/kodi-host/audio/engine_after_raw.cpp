// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// A PCM stream that starts while the output still plays what came before it (a change of track,
// the next file of a list, passthrough turned off during a video): what the output is opened with
// for it, and whether it is heard. Built with the code before and after the change.
#include "engine.h"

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
