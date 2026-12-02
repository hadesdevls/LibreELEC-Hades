// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Point 30 (issue #39), Kodi's half: PCM at a rate that the display declares for LPCM, on an HDMI
// output whose device offers more rates (the HDA HDMI codec offers those of every declared format,
// and, with linux-9870, the rates of the link of E-AC-3, TrueHD and DTS-HD). The simulated device
// opens at any rate it is asked for, as ALSA does at a rate the codec offers. Built with the code
// before and after the change (the field of the display's rates is set only where it exists).
#include "engine.h"

namespace
{
template<class T>
void SetPcmRates(T& info, unsigned int rates)
{
  if constexpr (requires { info.m_maxPcmRates; })
    info.m_maxPcmRates = rates;
}
} // namespace

struct Rates : EngineTest
{
  Rates() { m_hdmi = true; }

  // a display that is there, with audio data: LPCM 2 channels of 24 bits at these rates
  static void Display(unsigned int rates)
  {
    DeviceExtra() = [rates](CAEDeviceInfo& info)
    {
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      info.m_maxPcmChannels = 8;
      info.m_maxPcmBits = 24;
      info.m_maxAc3Channels = 6;
      info.m_maxEac3Channels = 8;
      SetPcmRates(info, rates);
    };
  }
  // each test: the display's LPCM rates and "Limit PCM to what the display declares", before the
  // engine starts and lists the device
  void SetUp() override
  {
    const std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
    const unsigned int rates = name.find("Of96k") != std::string::npos            ? 0x7f
                               : name.find("WithoutAudioData") != std::string::npos ? 0
                                                                                    : HISENSE;
    Display(rates);
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, name.find("LimitOff") == std::string::npos);
    EngineTest::SetUp();
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    DeviceExtra() = nullptr;
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  }
  // a Hisense TV of the reports (2026-10-17): LPCM at 32, 44.1 and 48 kHz; DTS-HD at 44.1 to 192 kHz
  static constexpr unsigned int HISENSE = 0x07;
  void Pcm(unsigned int rate, int ms)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = rate;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    m_stream = m_ae->MakeStream(f, 0);
    ASSERT_TRUE(m_stream);
    const unsigned int frames = rate / 100;
    std::vector<float> data(frames * 2, 0.5f);
    const double end = NowMs() + ms;
    while (NowMs() < end)
    {
      const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
      if (m_stream->GetSpace() < frames * 8)
      {
        std::this_thread::sleep_for(5ms);
        continue;
      }
      m_stream->AddData(planes, 0, frames, nullptr);
    }
  }
  void Eac3(int ms)
  {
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
    const double end = NowMs() + ms;
    while (NowMs() < end)
    {
      const uint8_t* planes[1] = {packet.data()};
      IAEStream::ExtData ext;
      unsigned done = 0;
      while (done < packet.size() && NowMs() < end)
      {
        done += m_stream->AddData(planes, done, packet.size() - done, &ext);
        if (done < packet.size())
          std::this_thread::sleep_for(1ms);
      }
    }
  }
  static AEAudioFormat Opened()
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    return d.format;
  }
  void Report(const char* what)
  {
    const AEAudioFormat f = Opened();
    printf("RATES %s: the output is open for %s at %u Hz in %u channels; heard %d\n", what,
           f.m_dataFormat == AE_FMT_RAW || (f.m_channelLayout.Count() > 0 &&
                                            f.m_channelLayout[0] == AE_CH_RAW)
               ? "RAW"
               : "PCM",
           f.m_sampleRate, f.m_channelLayout.Count(), Heard() ? 1 : 0);
  }
};

TEST_F(Rates, Pcm96kToADisplayOf48k)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(96000, 800);
  Report("96 kHz, display of LPCM up to 48 kHz, limit on");
  EXPECT_EQ(48000u, Opened().m_sampleRate);
  EXPECT_TRUE(Heard());
}

TEST_F(Rates, Pcm192kToADisplayOf48k)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(192000, 800);
  Report("192 kHz, display of LPCM up to 48 kHz, limit on");
  EXPECT_EQ(48000u, Opened().m_sampleRate);
  EXPECT_TRUE(Heard());
}

// what does not change
TEST_F(Rates, Pcm44kAsItIs)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(44100, 800);
  Report("44.1 kHz, display of LPCM up to 48 kHz, limit on");
  EXPECT_EQ(44100u, Opened().m_sampleRate);
  EXPECT_TRUE(Heard());
}

// an LG C5 that declares LPCM at 32 to 192 kHz
TEST_F(Rates, Pcm96kToADisplayOf96k)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(96000, 800);
  Report("96 kHz, display of LPCM up to 192 kHz, limit on");
  EXPECT_EQ(96000u, Opened().m_sampleRate);
}

TEST_F(Rates, Pcm96kWithLimitOff)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(96000, 800);
  Report("96 kHz, display of LPCM up to 48 kHz, limit off");
  EXPECT_EQ(96000u, Opened().m_sampleRate);
}

TEST_F(Rates, Pcm96kWithoutAudioData)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(96000, 800);
  Report("96 kHz, display without audio data, limit on");
  EXPECT_EQ(96000u, Opened().m_sampleRate);
}

TEST_F(Rates, Eac3PassthroughAt192k)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Eac3(800);
  Report("E-AC-3 passthrough, display of LPCM up to 48 kHz, limit on");
  EXPECT_EQ(192000u, Opened().m_sampleRate);
  EXPECT_TRUE(Heard());
}
