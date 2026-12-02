// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Point 51 (issue #43): an RX 7800 XT with an AV receiver on DEV=1 and a projector, the display in
// use, on DEV=3; both device settings on DEV=1, chosen by the user; "Keep the display of the audio
// output on". The real engine on two simulated HDMI outputs of an ALSA driver: which output the
// sink opens for PCM and for passthrough. Built with the code before and after the change.
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEFollowDisplay.h"
#include "engine.h"
#include "utils/DisplayIdentity.h"

namespace
{
KODI::UTILS::DisplayIdentity Id(uint16_t maker, uint16_t product, const char* model)
{
  KODI::UTILS::DisplayIdentity id;
  id.maker = maker;
  id.product = product;
  id.model = model;
  return id;
}
// MJI (Marantz) and XGM (XGIMI), as their PNP IDs
const KODI::UTILS::DisplayIdentity MARANTZ = Id(0x3549, 0x0001, "marantz-AVR");
const KODI::UTILS::DisplayIdentity XGIMI = Id(0x60ED, 0x0002, "XGIMI TV");
const char* DEV1 = "hdmi:CARD=HDMI,DEV=1";
const char* DEV3 = "hdmi:CARD=HDMI,DEV=3";
bool g_receiverThere = true;

void TwoOutputs(AEDeviceInfoList& list, bool)
{
  for (const bool receiver : {true, false})
  {
    CAEDeviceInfo info;
    info.m_deviceName = receiver ? DEV1 : DEV3;
    info.m_displayName = "HDA ATI HDMI";
    info.m_deviceType = AE_DEVTYPE_HDMI;
    info.m_channels = CAEChannelInfo(AE_CH_LAYOUT_7_1);
    info.m_sampleRates = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    info.m_dataFormats = {AE_FMT_FLOAT, AE_FMT_S16NE, AE_FMT_RAW};
    info.m_streamTypes = {CAEStreamInfo::STREAM_TYPE_AC3, CAEStreamInfo::STREAM_TYPE_EAC3,
                          CAEStreamInfo::STREAM_TYPE_TRUEHD};
    info.m_wantsIECPassthrough = true;
    const bool there = receiver ? g_receiverThere : true;
    info.m_display = there ? CAEDeviceInfo::Display::PRESENT : CAEDeviceInfo::Display::ABSENT;
    if (there)
      info.m_displayIdentity = receiver ? MARANTZ : XGIMI;
    list.push_back(info);
  }
}

std::string Remembered(const KODI::UTILS::DisplayIdentity& id, bool chosen)
{
  ActiveAE::INTERNAL::RememberedDisplay r;
  r.device = std::string("ALSA:") + DEV1;
  r.identity = id;
  r.chosen = chosen;
  return ActiveAE::INTERNAL::RememberedText(r);
}
} // namespace

struct Follow : EngineTest
{
  void SetUp() override
  {
    const std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
    g_receiverThere = name.find("Away") == std::string::npos;
    Device& d = Device::Get();
    {
      std::lock_guard<std::mutex> l(d.lock);
      d.pieces.clear();
      d.opens = d.tries = d.flushes = 0;
      d.endsAt = 0;
      d.device.clear();
    }
    KODI::UTILS::CDrivenDisplay::Set(XGIMI);
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    const std::string dev1 = std::string("ALSA:") + DEV1;
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, dev1);
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGHDEVICE, dev1);
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_HADESAUTODEVICE, "");
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_HADESAUTOPASSTHROUGHDEVICE, "");
    // the audio output kept with the receiver as the user chose it ("kept lit" in the report); the
    // passthrough output with the projector, the display its number had when it was first seen
    // (the only state of the code in which the report's log is reached)
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_HADESDEVICEDISPLAY, Remembered(MARANTZ, true));
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_HADESPASSTHROUGHDISPLAY,
                 name.find("Away") == std::string::npos ? Remembered(XGIMI, false)
                                                         : Remembered(MARANTZ, true));
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESLIGHTFORSOUND, true);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, AE_CH_LAYOUT_7_1);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_AUTO);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 48000);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_GUISOUNDMODE, 2);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_PROCESSQUALITY, AE_QUALITY_MID);
    for (auto id : {CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGH, CSettings::SETTING_AUDIOOUTPUT_AC3PASSTHROUGH,
                    CSettings::SETTING_AUDIOOUTPUT_EAC3PASSTHROUGH,
                    CSettings::SETTING_AUDIOOUTPUT_TRUEHDPASSTHROUGH})
      s->SetBool(id, true);
    AE::CAESinkFactory::ClearSinks();
    AE::AESinkRegEntry entry;
    entry.sinkName = "ALSA";
    entry.createFunc = [](std::string& device, AEAudioFormat& format) -> std::unique_ptr<IAESink>
    {
      auto sink = std::make_unique<FakeSink>();
      sink->m_name = "ALSA";
      if (!sink->Initialize(format, device))
        return nullptr;
      return sink;
    };
    entry.enumerateFunc = TwoOutputs;
    AE::CAESinkFactory::RegisterSink(entry);
    m_ae = std::make_unique<ActiveAE::CActiveAE>();
    m_ae->Start();
    std::this_thread::sleep_for(300ms);
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    KODI::UTILS::CDrivenDisplay::Set({});
    g_receiverThere = true;
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    for (auto id : {CSettings::SETTING_AUDIOOUTPUT_HADESDEVICEDISPLAY,
                    CSettings::SETTING_AUDIOOUTPUT_HADESPASSTHROUGHDISPLAY})
      s->SetString(id, "");
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESLIGHTFORSOUND, false);
  }
  void Ac3(int ms)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_RAW;
    f.m_sampleRate = 48000;
    for (int i = 0; i < 2; ++i)
      f.m_channelLayout += AE_CH_RAW;
    f.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_AC3;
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
  static std::string Opened()
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    return d.device;
  }
};

TEST_F(Follow, PassthroughGoesToTheChosenReceiver)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  MakePcm(false);
  FeedPcm(500);
  const std::string pcm = Opened();
  m_stream.reset();
  Ac3(600);
  printf("FOLLOW receiver there: PCM opened '%s', passthrough opened '%s'\n", pcm.c_str(),
         Opened().c_str());
  EXPECT_EQ(DEV1, pcm);
  EXPECT_EQ(DEV1, Opened());
}

TEST_F(Follow, PassthroughStaysWhileTheReceiverIsAway)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Ac3(600);
  printf("FOLLOW receiver away: passthrough opened '%s'\n", Opened().c_str());
  EXPECT_EQ(DEV1, Opened());
}
