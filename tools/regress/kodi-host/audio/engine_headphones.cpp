// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The headphone mode (CActiveAE::BinauralOutput()): on the output that it was turned on for, whichever name the user gave
// it, and on no other that is used in its place
#include "engine.h"

namespace
{
struct Headphones : EngineTest
{
  void SetUp() override
  {
    EngineTest::SetUp();
    Device::Get().onlyListed = true; // (as ALSA, which has no output called "Default")
  }
  void TearDown() override
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL, false);
    EngineTest::TearDown();
    Device::Get().onlyListed = Device::Get().alsoListed = false;
  }
  void Choose(const std::string& output, bool on)
  {
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, output);
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL, on);
    m_ae->OnSettingsChange();
    std::this_thread::sleep_for(300ms);
  }
  // six channels, the last two behind
  void Play()
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = 48000;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_5_1);
    m_stream = m_ae->MakeStream(f, 0);
    ASSERT_TRUE(m_stream);
    Device::Get().Clear(); // (what is heard is this one, and not the one before)
    Feed(400);
    ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
  }
  void Feed(int ms, int channels = 6)
  {
    std::vector<float> data(480 * channels, 0.2f);
    const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
    for (const double end = NowMs() + ms + 500; ms > 0 && NowMs() < end;)
    {
      if (m_stream->GetSpace() < static_cast<unsigned>(480 * 4 * channels))
      {
        std::this_thread::sleep_for(5ms);
        continue;
      }
      IAEStream::ExtData ext;
      m_stream->AddData(planes, 0, 480, &ext);
      ms -= 10;
    }
  }
  static bool IsRaw()
  {
    std::lock_guard<std::mutex> l(Device::Get().lock);
    return !Device::Get().rawOpens.empty() && Device::Get().rawOpens.back();
  }
  static int Opens()
  {
    std::lock_guard<std::mutex> l(Device::Get().lock);
    return Device::Get().opens;
  }
  unsigned Channels()
  {
    std::lock_guard<std::mutex> l(Device::Get().lock);
    return Device::Get().format.m_channelLayout.Count();
  }
};
} // namespace

TEST_F(Headphones, OnTheOutputOfThatName)
{
  Choose("FAKE:dev", true);
  Play();
  EXPECT_TRUE(m_ae->IsBinauralActive());
  EXPECT_EQ(2u, Channels());
}

// The default output has no name that a sink opens: the one opened for it is it
TEST_F(Headphones, OnTheDefaultOutput)
{
  Choose("Default", true);
  Play();
  EXPECT_TRUE(m_ae->IsBinauralActive()) << "the headphones are on in the settings and nothing is made for them";
  EXPECT_EQ(2u, Channels());
  // the outputs are listed again: it has the name of the list then
  m_stream.reset();
  m_ae->DeviceChange();
  std::this_thread::sleep_for(500ms);
  Play();
  EXPECT_TRUE(m_ae->IsBinauralActive()) << "with its name of the list";
}

TEST_F(Headphones, OffWhenItIsTurnedOff)
{
  Choose("Default", true);
  Play();
  ASSERT_TRUE(m_ae->IsBinauralActive());
  m_stream.reset();
  Choose("Default", false);
  Play();
  EXPECT_FALSE(m_ae->IsBinauralActive());
  EXPECT_LT(2u, Channels());
}

// The headphones are away: the television that sounds in their place hears it as if the mode were off
TEST_F(Headphones, NotOnTheOneInTheirPlace)
{
  Choose("FAKE:bluetooth", true);
  Play();
  EXPECT_FALSE(m_ae->IsBinauralActive()) << "for what was opened because the headphones did not open";
  m_stream.reset();
  m_ae->DeviceChange();
  std::this_thread::sleep_for(500ms);
  Play();
  EXPECT_FALSE(m_ae->IsBinauralActive());
  EXPECT_LT(2u, Channels());
}

// The headphones are in the list and do not open (another program has them): the same. And on again when they do.
TEST_F(Headphones, NotOnTheOneOpenedWhereTheyDoNotOpen)
{
  Device::Get().alsoListed = true;
  m_ae->DeviceChange();
  std::this_thread::sleep_for(500ms);
  Choose("FAKE:phones", true);
  Play();
  {
    std::lock_guard<std::mutex> l(Device::Get().lock);
    ASSERT_EQ("dev", Device::Get().device) << "the output in their place";
  }
  EXPECT_FALSE(m_ae->IsBinauralActive()) << "for the output that was opened instead";
  EXPECT_LT(2u, Channels()) << "it plays in all its channels, as with the mode off";
  // the next film, while they are taken: opened once, for what it is
  m_stream.reset();
  std::this_thread::sleep_for(300ms);
  Play();
  EXPECT_LT(2u, Channels());
  // a film whose sound is passed through to the output in their place does not stop where some output comes or goes
  m_stream.reset();
  AEAudioFormat raw;
  raw.m_dataFormat = AE_FMT_RAW;
  raw.m_sampleRate = 48000;
  raw.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  raw.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_AC3;
  raw.m_streamInfo.m_sampleRate = 48000;
  raw.m_streamInfo.m_channels = 6;
  EXPECT_TRUE(m_ae->SupportsRaw(raw)) << "what is in their place takes it";
  m_stream = m_ae->MakeStream(raw, 0);
  ASSERT_TRUE(m_stream);
  ASSERT_TRUE(WaitFor([] { return IsRaw(); }, 2000));
  std::this_thread::sleep_for(300ms);
  const int before = Opens();
  m_ae->DeviceCountChange("FAKE");
  std::this_thread::sleep_for(500ms);
  EXPECT_EQ(before, Opens());
  // (the news of a display close the output whatever it is: once, and not again to ask for the headphones)
  m_ae->DeviceChange();
  std::this_thread::sleep_for(500ms);
  EXPECT_EQ(before + 1, Opens());
  // they are free, and the film after that is for them
  m_stream.reset();
  Device::Get().onlyListed = false; // (nobody says so)
  Play();
  {
    std::lock_guard<std::mutex> l(Device::Get().lock);
    ASSERT_EQ("phones", Device::Get().device);
  }
  EXPECT_TRUE(m_ae->IsBinauralActive()) << "they open again";
  EXPECT_EQ(2u, Channels());
}

// ... and what plays in two channels is heard as well: nothing is left made for the output that was opened first
TEST_F(Headphones, TwoChannelsWhereTheyDoNotOpen)
{
  Device::Get().alsoListed = true;
  m_ae->DeviceChange();
  std::this_thread::sleep_for(500ms);
  Choose("FAKE:phones", true);
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = 44100;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  m_stream = m_ae->MakeStream(f, 0);
  ASSERT_TRUE(m_stream);
  Device::Get().Clear();
  Feed(400, 2);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
  EXPECT_FALSE(m_ae->IsBinauralActive());
}
