// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// (3.1) DTS to a display that does not declare it: what the engine answers to a player that asks whether its
// track may pass through, with the ELDs of real displays, while the display is away and when another one comes.
#include "cores/AudioEngine/Utils/AudioSettingsWatch.h"
#include "cores/AudioEngine/Utils/SoundTrackLine.h"
#include "engine.h"

namespace
{
const char* ANYWAY = "audiooutput.hadesdtsanyway";
using Stream = CAEStreamInfo::DataType;
// (as AEPcmChannels has them: LPCM 2, AC-3 6, E-AC-3 8; the same with DTS; with DTS-HD too; PCM alone)
const std::vector<uint8_t> DOLBY = {0x09, 0x57, 0x07, 0x15, 0x07, 0x50, 0x57, 0x04, 0x03};
const std::vector<uint8_t> DTS = {0x09, 0x57, 0x07, 0x15, 0x07, 0x50, 0x3d, 0x07, 0xc0};
const std::vector<uint8_t> DTSHD = {0x09, 0x57, 0x07, 0x15, 0x07, 0x50, 0x3d, 0x07, 0xc0, 0x5f, 0x7e, 0x01};
const std::vector<uint8_t> PCM = {0x0f, 0x07, 0x07};
} // namespace

struct DtsOfDisplay : EngineTest
{
  std::mutex lock;
  std::vector<uint8_t> sads = DOLBY;
  bool there = true;

  DtsOfDisplay() { m_hdmi = true; }
  void SetUp() override
  {
    DeviceExtra() = [this](CAEDeviceInfo& info)
    {
      std::lock_guard<std::mutex> l(lock);
      info.m_display = there ? CAEDeviceInfo::Display::PRESENT : CAEDeviceInfo::Display::ABSENT;
      if (!there)
        return;
      info.m_displayIdentity.maker = 0x1E6D;
      info.m_displayIdentity.product = 0xC0A0;
      info.m_displayIdentity.model = "LG TV SSCR2";
      info.m_eld.assign(20, 0);
      info.m_eld[0] = 2 << 3;
      info.m_eld[2] = static_cast<uint8_t>((16 + sads.size() + 3) / 4);
      info.m_eld[5] = static_cast<uint8_t>(sads.size() / 3 << 4);
      info.m_eld.insert(info.m_eld.end(), sads.begin(), sads.end());
    };
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(ANYWAY, false);
    EngineTest::SetUp();
    std::this_thread::sleep_for(300ms);
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    DeviceExtra() = nullptr;
  }
  void Display(const std::vector<uint8_t>& what, bool isThere = true)
  {
    {
      std::lock_guard<std::mutex> l(lock);
      sads = what;
      there = isThere;
    }
    m_ae->DeviceChange();
    std::this_thread::sleep_for(500ms);
  }
  bool Raw(Stream type)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_RAW;
    f.m_sampleRate = type == CAEStreamInfo::STREAM_TYPE_DTSHD || type == CAEStreamInfo::STREAM_TYPE_DTSHD_MA ||
                             type == CAEStreamInfo::STREAM_TYPE_TRUEHD
                         ? 192000
                         : 48000;
    f.m_streamInfo.m_type = type;
    f.m_streamInfo.m_sampleRate = 48000;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    return m_ae->SupportsRaw(f);
  }
  // what passes through: d the four of the core, h the two of DTS-HD, x the others
  std::string Passes()
  {
    std::string s;
    int core = 0, hd = 0, others = 0;
    for (const auto t : {CAEStreamInfo::STREAM_TYPE_DTS_512, CAEStreamInfo::STREAM_TYPE_DTS_1024,
                         CAEStreamInfo::STREAM_TYPE_DTS_2048, CAEStreamInfo::STREAM_TYPE_DTSHD_CORE})
      core += Raw(t);
    for (const auto t : {CAEStreamInfo::STREAM_TYPE_DTSHD, CAEStreamInfo::STREAM_TYPE_DTSHD_MA})
      hd += Raw(t);
    for (const auto t : {CAEStreamInfo::STREAM_TYPE_AC3, CAEStreamInfo::STREAM_TYPE_EAC3, CAEStreamInfo::STREAM_TYPE_TRUEHD})
      others += Raw(t);
    return "core " + std::to_string(core) + " hd " + std::to_string(hd) + " others " + std::to_string(others);
  }
  uint64_t Asks() { return LIVEAUDIO::SETTINGS::CWatch::Get().Now().passthrough; }
};

TEST_F(DtsOfDisplay, ByWhatTheDisplayDeclares)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  std::string who;
  // (Dolby is as before, declared or not: TrueHD is not in this list)
  EXPECT_EQ("core 0 hd 0 others 3", Passes());
  EXPECT_TRUE(m_ae->DisplayRefuses(CAEStreamInfo::STREAM_TYPE_DTSHD_CORE, &who));
  EXPECT_EQ("GSM LG TV SSCR2 (product 0xC0A0)", who);
  EXPECT_FALSE(m_ae->DisplayRefuses(CAEStreamInfo::STREAM_TYPE_TRUEHD));
  EXPECT_TRUE(m_ae->IsSettingVisible(ANYWAY));
  EXPECT_EQ(1u, Logged("LG TV SSCR2 (product 0xC0A0)) declares: other formats"));

  // the user's word over the display's
  auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
  s->SetBool(ANYWAY, true);
  EXPECT_EQ("core 4 hd 2 others 3", Passes());
  EXPECT_FALSE(m_ae->DisplayRefuses(CAEStreamInfo::STREAM_TYPE_DTSHD_CORE));
  EXPECT_TRUE(m_ae->IsSettingVisible(ANYWAY));
  s->SetBool(ANYWAY, false);

  Display(DTS);
  EXPECT_EQ("core 4 hd 0 others 3", Passes());
  EXPECT_TRUE(m_ae->IsSettingVisible(ANYWAY));
  Display(DTSHD);
  EXPECT_EQ("core 4 hd 2 others 3", Passes());
  EXPECT_FALSE(m_ae->IsSettingVisible(ANYWAY));
  Display(PCM);
  EXPECT_EQ("core 4 hd 2 others 3", Passes());
  EXPECT_FALSE(m_ae->IsSettingVisible(ANYWAY));
}

TEST_F(DtsOfDisplay, AskedAgainWhenTheAnswerChanges)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  auto asks = Asks();
  Display(DOLBY);
  EXPECT_EQ(asks, Asks());
  // a change of mode: the display is away, and it is still that one
  Display(DOLBY, false);
  EXPECT_EQ(asks, Asks());
  EXPECT_EQ("core 0 hd 0 others 3", Passes());
  std::string who;
  EXPECT_TRUE(m_ae->DisplayRefuses(CAEStreamInfo::STREAM_TYPE_DTS_1024, &who));
  EXPECT_EQ("GSM LG TV SSCR2 (product 0xC0A0)", who);
  // (what the log says of each track is of that one too)
  EXPECT_EQ(who, m_ae->PassthroughDisplay().first);
  EXPECT_EQ("PCM 2 ch, Dolby Digital 6 ch, Dolby Digital Plus 8 ch with Atmos",
            AE::TRACK_LINE::Declared(m_ae->PassthroughDisplay().second));
  // the sound bar is turned on: what plays asks again, and goes out as it is
  Display(DTSHD);
  EXPECT_NE(asks, Asks());
  EXPECT_EQ("core 4 hd 2 others 3", Passes());
  asks = Asks();
  // (nothing said, after a yes: nothing changes)
  Display(PCM);
  EXPECT_EQ(asks, Asks());
  Display(DOLBY);
  EXPECT_NE(asks, Asks());
}
