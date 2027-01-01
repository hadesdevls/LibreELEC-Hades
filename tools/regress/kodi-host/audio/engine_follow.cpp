// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Point 51 (issue #43): an RX 7800 XT with an AV receiver on DEV=1 and a projector, the display in
// use, on DEV=3; both device settings on DEV=1, chosen by the user; "Keep the display of the audio
// output on". The real engine on two simulated HDMI outputs of an ALSA driver: which output the
// sink opens for PCM and for passthrough. Built with the code before and after the change.
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEFollowDisplay.h"
#include "engine.h"
#include "utils/DisplayIdentity.h"
#include "utils/SoundDisplays.h"

namespace ActiveAE
{
extern bool g_testAutomaticOutputs; // (engine_services.cpp)
}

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
bool g_projectorSounds = true; //!< false: it has no sound by its EDID, and so no output of its own
bool g_secondReceiver = false; //!< another one of the same model, on DEV=5
const char* DEV5 = "hdmi:CARD=HDMI,DEV=5";

void TwoOutputs(AEDeviceInfoList& list, bool)
{
  for (const char* const name : {DEV1, DEV3, DEV5})
  {
    const bool receiver = name != DEV3;
    if (name == DEV5 && !g_secondReceiver)
      continue;
    CAEDeviceInfo info;
    info.m_deviceName = name;
    info.m_displayName = "HDA ATI HDMI";
    info.m_deviceType = AE_DEVTYPE_HDMI;
    info.m_channels = CAEChannelInfo(AE_CH_LAYOUT_7_1);
    info.m_sampleRates = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    info.m_dataFormats = {AE_FMT_FLOAT, AE_FMT_S16NE, AE_FMT_RAW};
    info.m_streamTypes = {CAEStreamInfo::STREAM_TYPE_AC3, CAEStreamInfo::STREAM_TYPE_EAC3,
                          CAEStreamInfo::STREAM_TYPE_TRUEHD};
    info.m_wantsIECPassthrough = true;
    const bool there = name == DEV1 ? g_receiverThere : receiver || g_projectorSounds;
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

// Issue #100: a projector with the picture and a receiver on an output of its own, which is off, so that the driver
// gives no sound output for it. The user chooses it in the settings (CActiveAESettings::TakesChoice() asks for it), the
// graphics output comes on, and the driver lists the sound output of the receiver.
struct Lit : Follow
{
  void SetUp() override
  {
    Follow::SetUp();
    // (nothing was chosen before: the sound is where Hades put it, on the projector)
    m_stream.reset();
    m_ae->Shutdown();
    m_ae.reset();
    const std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
    g_receiverThere = false;
    g_projectorSounds = name.find("WithoutSound") == std::string::npos;
    ActiveAE::g_testAutomaticOutputs = true;
    const std::string dev3 = std::string("ALSA:") + DEV3;
    for (auto id : {CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGHDEVICE,
                    CSettings::SETTING_AUDIOOUTPUT_HADESAUTODEVICE, CSettings::SETTING_AUDIOOUTPUT_HADESAUTOPASSTHROUGHDEVICE})
      Set()->SetString(id, dev3);
    for (auto id : {CSettings::SETTING_AUDIOOUTPUT_HADESDEVICEDISPLAY, CSettings::SETTING_AUDIOOUTPUT_HADESPASSTHROUGHDISPLAY})
      Set()->SetString(id, "");
    Set()->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESLIGHTFORSOUND, false);
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      TestLog().clear();
    }
    m_ae = std::make_unique<ActiveAE::CActiveAE>();
    m_ae->Start();
    std::this_thread::sleep_for(300ms);
  }
  void TearDown() override
  {
    for (const auto& asked : KODI::UTILS::CSoundDisplays::Asked())
      KODI::UTILS::CSoundDisplays::End(asked.number);
    ActiveAE::g_testAutomaticOutputs = false;
    g_projectorSounds = true;
    g_secondReceiver = false;
    Follow::TearDown();
  }
  static std::shared_ptr<CSettings> Set() { return CServiceBroker::GetSettingsComponent()->GetSettings(); }
  static std::string Audio() { return Set()->GetString(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE); }
  static std::string Passed() { return Set()->GetString(CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGHDEVICE); }
  uint64_t Choose(bool passthrough)
  {
    KODI::UTILS::SoundRequest r;
    r.node = "/dev/dri/card1";
    r.output = "HDMI-A-2";
    r.identity = MARANTZ;
    r.passthrough = passthrough;
    r.before = m_ae->OutputsWithDisplay(MARANTZ);
    return KODI::UTILS::CSoundDisplays::Ask(std::move(r));
  }
  static bool Is(const std::string& setting, const char* device)
  {
    return setting.starts_with(std::string("ALSA:") + device);
  }
};

TEST_F(Lit, TheSoundGoesToTheReceiverOnceItsOutputIsOn)
{
  MakePcm(false);
  FeedPcm(300);
  EXPECT_EQ(DEV3, Opened());
  const uint64_t asked = Choose(false);
  m_ae->DeviceChange(); // (the output came on, and its sound output is not there yet)
  FeedPcm(500);
  EXPECT_EQ(DEV3, Opened()) << "the sound stays where it was meanwhile";
  EXPECT_TRUE(Is(Audio(), DEV3));
  EXPECT_TRUE(KODI::UTILS::CSoundDisplays::Waits(asked));
  g_receiverThere = true;
  m_ae->DeviceChange(); // (the ELD)
  EXPECT_TRUE(WaitFor([] { return Opened() == DEV1; }, 3000));
  FeedPcm(200);
  EXPECT_TRUE(Is(Audio(), DEV1)) << Audio();
  EXPECT_FALSE(KODI::UTILS::CSoundDisplays::Waits(asked));
  EXPECT_EQ("", Set()->GetString(CSettings::SETTING_AUDIOOUTPUT_HADESAUTODEVICE)) << "a choice of the user's";
  const auto kept = ActiveAE::INTERNAL::ParseRemembered(Set()->GetString(CSettings::SETTING_AUDIOOUTPUT_HADESDEVICEDISPLAY));
  ASSERT_TRUE(kept);
  EXPECT_TRUE(kept->chosen);
  EXPECT_TRUE(KODI::UTILS::SameDisplay(MARANTZ, kept->identity));
  // the projector has sound of its own: what is passed through, which nobody chose, stays with the picture
  EXPECT_TRUE(Is(Passed(), DEV3)) << Passed();
}

TEST_F(Lit, WithAProjectorWithoutSoundWhatIsPassedThroughGoesToTheReceiverToo)
{
  Choose(false);
  g_receiverThere = true;
  m_ae->DeviceChange();
  EXPECT_TRUE(WaitFor([] { return Is(Audio(), DEV1) && Is(Passed(), DEV1); }, 3000)) << Audio() << " " << Passed();
  Ac3(600);
  EXPECT_EQ(DEV1, Opened());
}

TEST_F(Lit, ChosenForPassthroughAlone)
{
  const uint64_t asked = Choose(true);
  g_receiverThere = true;
  m_ae->DeviceChange();
  EXPECT_TRUE(WaitFor([] { return Is(Passed(), DEV1); }, 3000));
  EXPECT_FALSE(KODI::UTILS::CSoundDisplays::Waits(asked));
  EXPECT_TRUE(Is(Audio(), DEV3));
}

TEST_F(Lit, SomethingElseWasChosenMeanwhile)
{
  Choose(false);
  KODI::UTILS::CSoundDisplays::Forget(false);
  g_receiverThere = true;
  m_ae->DeviceChange();
  std::this_thread::sleep_for(500ms);
  EXPECT_TRUE(Is(Audio(), DEV3)) << Audio();
}

TEST_F(Lit, OfTwoReceiversOfOneModelTheOneThatWasOff)
{
  g_receiverThere = true;
  m_ae->DeviceChange();
  EXPECT_TRUE(WaitFor([this] { return m_ae->OutputsWithDisplay(MARANTZ).size() == 1; }, 3000));
  Choose(false);
  m_ae->DeviceChange();
  std::this_thread::sleep_for(400ms);
  EXPECT_TRUE(Is(Audio(), DEV3)) << "the one that was there already is not the one that was chosen: " << Audio();
  g_secondReceiver = true;
  m_ae->DeviceChange();
  EXPECT_TRUE(WaitFor([] { return Is(Audio(), DEV5); }, 3000)) << Audio();
}
