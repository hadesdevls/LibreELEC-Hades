// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Point 50 (issue #41), Kodi's half: "Multichannel PCM whatever the display declares", for the
// output it was turned on for. A display (or an adaptor) that declares LPCM in 2 channels, "Number
// of channels" at 5.1, a 5.1 track. Built with the code before and after the change: before, the
// setting does not exist and the track is mixed down to stereo whatever it says.
#include "engine.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEBeyondEld.h"
#include "cores/AudioEngine/Utils/AERatesBeyondEld.h"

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

// ---- "Force PCM sample rates on this output" (issue #84): a receiver that lists 2 channels of
// LPCM at 32, 44.1, 48, 96 and 192 kHz, and plays 88.2 and 176.4 kHz too
struct BeyondRates : EngineTest
{
  static constexpr const char* RATES = "audiooutput.hadesbeyondrates";
  static constexpr const char* RATES_KEPT = "audiooutput.hadesbeyondratesoutput";
  static constexpr unsigned int SHORT_LIST = 0x57;
  BeyondRates() { m_hdmi = true; }

  static std::shared_ptr<CSettings> Settings()
  {
    return CServiceBroker::GetSettingsComponent()->GetSettings();
  }
  void SetUp() override
  {
    DeviceExtra() = [](CAEDeviceInfo& info)
    {
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      info.m_maxPcmChannels = 2;
      info.m_maxPcmBits = 24;
      info.m_maxPcmRates = SHORT_LIST;
      info.m_displayIdentity.maker = 0x35AE;
      info.m_displayIdentity.product = 0x0001;
      info.m_displayIdentity.model = "marantz-AVR";
    };
    auto s = Settings();
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, true);
    s->SetBool(RATES, false);
    s->SetString(RATES_KEPT, "");
    EngineTest::SetUp();
    std::this_thread::sleep_for(300ms);
    Use(AE_CONFIG_MATCH);
  }
  void TearDown() override
  {
    AE::PCM::CRatesBeyondEld::Try(0);
    EngineTest::TearDown();
    DeviceExtra() = nullptr;
    auto s = Settings();
    s->SetBool(RATES, false);
    s->SetString(RATES_KEPT, "");
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_STEREOUPMIX, false);
  }
  void Use(int config)
  {
    Settings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, config);
    m_ae->OnSettingsChange();
    std::this_thread::sleep_for(300ms);
  }
  // The rates that were heard, kept for the output in use as the test of the menu does
  void Keep(const AE::PCM::RatesBeyond& heard, std::string output = {})
  {
    if (output.empty())
      output = AE::PCM::CRatesBeyondEld::ToHear().keptAs;
    Settings()->SetBool(RATES, true);
    Settings()->SetString(RATES_KEPT, ActiveAE::INTERNAL::RatesBeyondText(heard, output));
    m_ae->OnSettingsChange();
    std::this_thread::sleep_for(300ms);
  }
  // What the output is open at while this plays
  unsigned int Opens(unsigned int rate, AEStdChLayout layout = AE_CH_LAYOUT_2_0)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = rate;
    f.m_channelLayout = CAEChannelInfo(layout);
    // (the one before ends first: the output stays as it is until it has)
    m_stream.reset();
    std::this_thread::sleep_for(400ms);
    m_stream = m_ae->MakeStream(f, 0);
    if (!m_stream)
      return 0;
    const unsigned int frames = rate / 100;
    const unsigned int channels = f.m_channelLayout.Count();
    std::vector<float> data(frames * channels, 0.5f);
    for (const double end = NowMs() + 600; NowMs() < end;)
    {
      const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
      if (m_stream->GetSpace() < frames * channels * 4)
        std::this_thread::sleep_for(5ms);
      else
        m_stream->AddData(planes, 0, frames, nullptr);
    }
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    m_channels = d.format.m_channelLayout.Count();
    return d.format.m_sampleRate;
  }
  unsigned int m_channels{0};
};

TEST_F(BeyondRates, OffAsBefore)
{
  EXPECT_EQ(192000u, Opens(176400));
  EXPECT_EQ(96000u, Opens(88200));
  EXPECT_FALSE(AE::PCM::CRatesBeyondEld::For("dev", 176400, 2).beyond);
  // and what the test would be of: this output, by its display, and its list
  const AE::PCM::OutputToHear output = AE::PCM::CRatesBeyondEld::ToHear();
  EXPECT_NE(std::string::npos, output.keptAs.find("marantz-AVR"));
  EXPECT_NE(std::string::npos, output.keptAs.find("FAKE:dev"));
  EXPECT_EQ(SHORT_LIST, output.listedStereo);
  EXPECT_EQ(AE_CH_LAYOUT_2_0, output.layout);
}

TEST_F(BeyondRates, WhatWasHeardGoesOutAsItIs)
{
  Keep({0x28, 0});
  EXPECT_EQ(176400u, Opens(176400));
  EXPECT_EQ(88200u, Opens(88200));
  EXPECT_EQ((AE::PCM::RateForOpen{true, 192000}), AE::PCM::CRatesBeyondEld::For("dev", 176400, 2));
  // the others as every day, and a rate above all of them goes to the nearest
  EXPECT_EQ(96000u, Opens(96000));
  EXPECT_EQ(44100u, Opens(44100));
  EXPECT_EQ(192000u, Opens(352800));
  EXPECT_GT(Logged("applies to 'FAKE:dev'"), 0u);
}

TEST_F(BeyondRates, NotOfAnotherOutputNorOfAnotherDisplay)
{
  Keep({0x28, 0}, "@FAKE:other");
  EXPECT_EQ(192000u, Opens(176400));
  Keep({0x28, 0}, "3E8D 0001 7 HISENSEFAKE:dev");
  EXPECT_EQ(192000u, Opens(176400));
  // what is kept stays there, for when that one is back
  EXPECT_NE("", Settings()->GetString(RATES_KEPT));
}

TEST_F(BeyondRates, TurnedOffItIsForgotten)
{
  Keep({0x28, 0});
  EXPECT_EQ(176400u, Opens(176400));
  Settings()->SetBool(RATES, false);
  m_ae->OnSettingsChange();
  std::this_thread::sleep_for(300ms);
  EXPECT_EQ(192000u, Opens(176400));
  EXPECT_EQ("", Settings()->GetString(RATES_KEPT));
}

TEST_F(BeyondRates, TheUsersFixedRateStays)
{
  Keep({0x28, 0});
  Settings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 48000);
  Use(AE_CONFIG_FIXED);
  EXPECT_EQ(48000u, Opens(176400));
}

// While one is tried it goes out as it is, with the settings of the user as they were
TEST_F(BeyondRates, ARateThatIsTried)
{
  Settings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 48000);
  Settings()->SetBool(CSettings::SETTING_AUDIOOUTPUT_STEREOUPMIX, true);
  Use(AE_CONFIG_FIXED);
  const std::string before = AE::PCM::CRatesBeyondEld::ToHear().keptAs;
  AE::PCM::CRatesBeyondEld::Try(176400);
  m_ae->OnSettingsChange();
  std::this_thread::sleep_for(300ms);
  EXPECT_EQ(176400u, Opens(176400));
  EXPECT_EQ(2u, m_channels);
  EXPECT_EQ(before, AE::PCM::CRatesBeyondEld::ToHear().keptAs);
  EXPECT_TRUE(AE::PCM::CRatesBeyondEld::For("dev", 176400, 2).beyond);
  EXPECT_FALSE(Settings()->GetBool(RATES));
  m_stream.reset();
  AE::PCM::CRatesBeyondEld::Try(0);
  m_ae->OnSettingsChange();
  std::this_thread::sleep_for(300ms);
  EXPECT_EQ(48000u, Opens(176400));
  EXPECT_FALSE(AE::PCM::CRatesBeyondEld::For("dev", 176400, 2).beyond);
}
