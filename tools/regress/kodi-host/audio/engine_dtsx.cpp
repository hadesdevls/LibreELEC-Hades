// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
// DTS:X with its four heights (ffmpeg-9998-45): the decoder of Kodi (CDVDAudioCodecFFmpeg) with the engine, on the streams
// of ../../ffmpeg/tools/dtsx_make.py, whose samples are known. The speakers get the 7.1 of the disc to the bit, as before;
// the headphones of the headphone mode get the heights apart, by their names, and the 7.1 without them
#include "engine.h"

#include "DVDCodecs/Audio/DVDAudioCodecFFmpeg.h"
#include "DVDCodecs/DVDCodecs.h"
#include "DVDStreamInfo.h"
#include "cores/FFmpeg.h"

#include <fstream>

extern "C"
{
#include <libavformat/avformat.h>
}

extern IAE* g_testActiveAE;

// What CDVDStreamInfo asks of cores/FFmpeg.cpp: the extra data of a stream, which DTS does not have
FFmpegExtraData::~FFmpegExtraData() = default;
FFmpegExtraData& FFmpegExtraData::operator=(const FFmpegExtraData&)
{
  return *this;
}
FFmpegExtraData& FFmpegExtraData::operator=(FFmpegExtraData&&) noexcept
{
  return *this;
}
bool FFmpegExtraData::operator==(const FFmpegExtraData&) const
{
  return true;
}
bool FFmpegExtraData::operator!=(const FFmpegExtraData&) const
{
  return false;
}

namespace
{
struct Dtsx : EngineTest
{
  CProcessInfo m_info;

  void SetUp() override
  {
    EngineTest::SetUp();
    Device::Get().onlyListed = true;
    g_testActiveAE = m_ae.get();
  }
  void TearDown() override
  {
    g_testActiveAE = nullptr;
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL, false);
    EngineTest::TearDown();
    Device::Get().onlyListed = false;
  }
  void Choose(const std::string& output, bool headphones)
  {
    const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, output);
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL, headphones);
    m_ae->OnSettingsChange();
    std::this_thread::sleep_for(300ms);
  }
  std::unique_ptr<CDVDAudioCodecFFmpeg> Open()
  {
    CDVDStreamInfo hints;
    hints.codec = AV_CODEC_ID_DTS;
    hints.channels = 8;
    hints.channellayout = AV_CH_LAYOUT_7POINT1;
    hints.samplerate = 48000;
    CDVDCodecOptions options;
    auto codec = std::make_unique<CDVDAudioCodecFFmpeg>(m_info);
    return codec->Open(hints, options) ? std::move(codec) : nullptr;
  }
  struct Sound
  {
    std::vector<int32_t> data; // interleaved
    CAEChannelInfo layout;
    bool same{true}; // (the layout of all the frames)
  };
  // Decodes a stream, its packets from the first to the last, and plays it where a stream is given
  Sound Decode(CDVDAudioCodecFFmpeg& codec, const std::string& name, int first, int last, bool play = false)
  {
    Sound sound;
    AVFormatContext* fc = nullptr;
    EXPECT_EQ(0, avformat_open_input(&fc, TestFile(name + ".dts").c_str(), nullptr, nullptr));
    AVPacket* p = av_packet_alloc();
    for (int n = 0; fc && n < last && av_read_frame(fc, p) >= 0; av_packet_unref(p), ++n)
    {
      if (n < first)
        continue;
      DemuxPacket packet;
      packet.pData = p->data;
      packet.iSize = p->size;
      EXPECT_TRUE(codec.AddData(packet));
      DVDAudioFrame frame{};
      for (codec.GetData(frame); frame.nb_frames > 0; frame.nb_frames = 0, codec.GetData(frame))
      {
        const unsigned count = frame.format.m_channelLayout.Count();
        EXPECT_EQ(AE_FMT_S32NEP, frame.format.m_dataFormat);
        sound.same = sound.same && (sound.data.empty() || sound.layout == frame.format.m_channelLayout);
        sound.layout = frame.format.m_channelLayout;
        for (unsigned i = 0; i < frame.nb_frames; ++i)
          for (unsigned c = 0; c < count; ++c)
            sound.data.push_back(reinterpret_cast<const int32_t*>(frame.data[c])[i]);
        if (play)
          Play(frame);
      }
    }
    av_packet_free(&p);
    avformat_close_input(&fc);
    return sound;
  }
  void Play(DVDAudioFrame& frame)
  {
    if (!m_stream)
    {
      AEAudioFormat format = frame.format;
      format.m_frameSize = frame.framesize;
      m_stream = m_ae->MakeStream(format, 0);
      ASSERT_TRUE(m_stream);
    }
    IAEStream::ExtData ext;
    for (unsigned done = 0; done < frame.nb_frames;)
    {
      const unsigned took = m_stream->AddData(frame.data, done, frame.nb_frames - done, &ext);
      done += took;
      if (!took)
        std::this_thread::sleep_for(5ms);
    }
  }
  static std::vector<int32_t> Want(const std::string& name)
  {
    std::ifstream f(TestFile(name), std::ios::binary | std::ios::ate);
    std::vector<int32_t> want(static_cast<size_t>(f.tellg()) / 4);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(want.data()), static_cast<std::streamsize>(want.size() * 4));
    EXPECT_TRUE(f.good());
    return want;
  }
  static CAEChannelInfo Bed()
  {
    static const enum AEChannel bed[] = {AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR,
                                         AE_CH_NULL};
    return CAEChannelInfo(bed);
  }
  static CAEChannelInfo WithHeights()
  {
    static const enum AEChannel twelve[] = {AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_SL,
                                            AE_CH_SR, AE_CH_TFL, AE_CH_TFR, AE_CH_TBL, AE_CH_TBR, AE_CH_NULL};
    return CAEChannelInfo(twelve);
  }
};
} // namespace

TEST_F(Dtsx, SpeakersPlayTheSoundOfTheDisc)
{
  Choose("FAKE:dev", false);
  EXPECT_FALSE(m_ae->PlaysHeights());
  const auto codec = Open();
  ASSERT_TRUE(codec);
  const Sound sound = Decode(*codec, "x24", 0, 1000);
  EXPECT_TRUE(sound.same);
  EXPECT_EQ(Bed(), sound.layout);
  EXPECT_TRUE(Want("x24.bed") == sound.data) << "not the 7.1 as it is coded";
  EXPECT_FALSE(codec->OpensOtherwise());
}

TEST_F(Dtsx, HeadphonesPlayTheHeightsApart)
{
  Choose("FAKE:dev", true);
  EXPECT_TRUE(m_ae->PlaysHeights());
  const auto codec = Open();
  ASSERT_TRUE(codec);
  const Sound sound = Decode(*codec, "x24", 0, 1000, true);
  EXPECT_TRUE(sound.same);
  EXPECT_EQ(WithHeights(), sound.layout);
  EXPECT_TRUE(Want("x24.twelve") == sound.data) << "not the twelve channels";
  EXPECT_FALSE(codec->OpensOtherwise());
  EXPECT_TRUE(m_ae->IsBinauralActive()) << "the engine does not take them for the headphones";
}

// The headphones are away, which the engine knows once it opens an output: the television in their place gets the sound of
// speakers from then on, and the headphones get the heights when they are back
TEST_F(Dtsx, WithoutTheHeadphonesAsForSpeakers)
{
  Choose("FAKE:bluetooth", true);
  auto codec = Open();
  ASSERT_TRUE(codec);
  Decode(*codec, "x24", 0, 20, true);
  ASSERT_TRUE(WaitFor([&] { return !m_ae->PlaysHeights(); }, 2000));
  EXPECT_TRUE(codec->OpensOtherwise());
  codec = Open();
  ASSERT_TRUE(codec);
  EXPECT_EQ(Bed(), Decode(*codec, "x24", 20, 40).layout);
  EXPECT_FALSE(codec->OpensOtherwise());
  Choose("FAKE:dev", true);
  ASSERT_TRUE(WaitFor([&] { return m_ae->PlaysHeights(); }, 2000));
  EXPECT_TRUE(codec->OpensOtherwise());
}

TEST_F(Dtsx, ChangesWithTheHeadphoneMode)
{
  Choose("FAKE:dev", false);
  auto codec = Open();
  ASSERT_TRUE(codec);
  EXPECT_EQ(Bed(), Decode(*codec, "x24", 0, 30).layout);
  for (const bool on : {true, false, true})
  {
    EXPECT_FALSE(codec->OpensOtherwise());
    Choose("FAKE:dev", on);
    EXPECT_TRUE(codec->OpensOtherwise()) << "turned " << (on ? "on" : "off") << " while it plays";
    codec = Open();
    ASSERT_TRUE(codec);
    const int first = on ? 30 : 50;
    const Sound sound = Decode(*codec, "x24", first, first + 20);
    EXPECT_EQ(on ? WithHeights() : Bed(), sound.layout);
    std::vector<int32_t> want = Want(on ? "x24.twelve" : "x24.bed");
    const size_t each = static_cast<size_t>(on ? 12 : 8) * 512;
    want = {want.begin() + first * each, want.begin() + (first + 20) * each};
    EXPECT_TRUE(want == sound.data) << "from the first frame after the change";
  }
}

// Nothing is opened again for a track that has no heights: a frame would be lost for nothing
TEST_F(Dtsx, ATrackWithoutHeightsGoesOn)
{
  for (const std::string name : {"plain24", "imax24"})
  {
    Choose("FAKE:dev", false);
    const auto codec = Open();
    ASSERT_TRUE(codec);
    EXPECT_EQ(Bed(), Decode(*codec, name, 0, 20).layout) << name;
    Choose("FAKE:dev", true);
    EXPECT_FALSE(codec->OpensOtherwise()) << name;
    const auto again = Open();
    ASSERT_TRUE(again);
    const Sound sound = Decode(*again, name, 0, 1000);
    EXPECT_EQ(Bed(), sound.layout) << name;
    EXPECT_TRUE(Want(name + ".bed") == sound.data) << name;
  }
}
