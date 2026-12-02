// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Point 50 (issue #41), Kodi's half: "Multichannel PCM whatever the display declares", for the
// output it was turned on for. A display (or an adaptor) that declares LPCM in 2 channels, "Number
// of channels" at 5.1, a 5.1 track. Built with the code before and after the change: before, the
// setting does not exist and the track is mixed down to stereo whatever it says.
#include "engine.h"

#if __has_include("cores/AudioEngine/Utils/AEChannelsBeyondEld.h")
#include "cores/AudioEngine/Utils/AEChannelsBeyondEld.h"
#define HAS_BEYOND 1
#else
#define HAS_BEYOND 0
#endif

namespace
{
const char* ON = "audiooutput.hadesbeyondeld";
const char* KEPT = "audiooutput.hadesbeyondeldoutput";

unsigned int Asked()
{
#if HAS_BEYOND
  return AE::PCM::CChannelsBeyondEld::Get("dev");
#else
  return 0;
#endif
}
} // namespace

struct Beyond : EngineTest
{
  Beyond() { m_hdmi = true; }

  void SetUp() override
  {
    const std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
    DeviceExtra() = [](CAEDeviceInfo& info)
    {
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      info.m_maxPcmChannels = 2;
      info.m_maxPcmBits = 24;
      info.m_displayIdentity.maker = 0x1E6D;
      info.m_displayIdentity.product = 0xC0A0;
      info.m_displayIdentity.model = "LG TV SSCR2";
    };
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, true);
    s->SetBool(ON, false);
    s->SetString(KEPT, "");
    EngineTest::SetUp();
    // the engine has listed its outputs: the user turns it on (or it was on, for another output or
    // for this one with another display)
    std::this_thread::sleep_for(300ms);
    s->SetString(KEPT, name.find("OtherOutput") != std::string::npos    ? "@FAKE:other"
                       : name.find("OtherDisplay") != std::string::npos ? "3E8D 0001 7 HISENSEFAKE:dev"
                                                                        : "");
    s->SetBool(ON, name.find("Off") == std::string::npos);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, AE_CH_LAYOUT_5_1);
    m_ae->OnSettingsChange();
    std::this_thread::sleep_for(300ms);
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    DeviceExtra() = nullptr;
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetBool(ON, false);
    s->SetString(KEPT, "");
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  }
  void Play51(int ms)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = 48000;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_5_1);
    m_stream = m_ae->MakeStream(f, 0);
    ASSERT_TRUE(m_stream);
    std::vector<float> data(480 * 6, 0.5f);
    const double end = NowMs() + ms;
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
  static unsigned int OpenChannels()
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    return d.format.m_channelLayout.Count();
  }
  void Report(const char* what)
  {
    printf("BEYOND %s: the output is open for %u channels; the kernel is asked for %u; kept for "
           "'%s'\n",
           what, OpenChannels(), Asked(),
           CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(KEPT).c_str());
  }
};

TEST_F(Beyond, OffAsBefore)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Play51(600);
  Report("off");
  EXPECT_EQ(2u, OpenChannels());
  EXPECT_EQ(0u, Asked());
  EXPECT_EQ("", CServiceBroker::GetSettingsComponent()->GetSettings()->GetString(KEPT));
}

TEST_F(Beyond, OnForThisOutput)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Play51(600);
  Report("on, turned on for this output");
  EXPECT_EQ(6u, OpenChannels());
  EXPECT_EQ(6u, Asked());
  EXPECT_NE(std::string::npos, CServiceBroker::GetSettingsComponent()
                                   ->GetSettings()
                                   ->GetString(KEPT)
                                   .find("LG TV SSCR2FAKE:dev"));
  EXPECT_GT(Logged("whatever the display declares\" is on for 'FAKE:dev'"), 0u);
}

TEST_F(Beyond, OnForAnOtherOutput)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Play51(600);
  Report("on, kept for another output");
  EXPECT_EQ(2u, OpenChannels());
  EXPECT_EQ(0u, Asked());
  EXPECT_GT(Logged("not for the audio output in use"), 0u);
}

TEST_F(Beyond, OnForThisOutputWithAnOtherDisplay)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Play51(600);
  Report("on, kept for this output with another display");
  EXPECT_EQ(2u, OpenChannels());
  EXPECT_EQ(0u, Asked());
}

TEST_F(Beyond, OnThenTurnedBack)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Play51(400);
  auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
  s->SetBool(ON, false);
  m_ae->OnSettingsChange();
  std::this_thread::sleep_for(300ms);
  Play51(600);
  Report("on, then off");
  EXPECT_EQ(2u, OpenChannels());
  EXPECT_EQ(0u, Asked());
  EXPECT_EQ("", s->GetString(KEPT));
}
