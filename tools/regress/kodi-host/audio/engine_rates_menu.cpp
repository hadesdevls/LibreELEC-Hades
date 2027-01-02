// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
// "Force PCM sample rates on this output" (issue #84): its test, settings/HadesRates.cpp of the tree
// as it is, with the real engine on the simulated device. The one who listens is here: each question
// is answered by what the receiver plays.
#include "engine.h"
#include "HadesRates.cpp"

#include <algorithm>
#include <optional>
#include <set>

namespace
{
using KODI::MESSAGING::HELPERS::DialogResponse;
constexpr const char* ON = "audiooutput.hadesbeyondrates";
constexpr const char* KEPT = "audiooutput.hadesbeyondratesoutput";

// The receiver, and who listens to it
struct Room
{
  std::set<unsigned int> plays; // of those that it does not list, in two channels
  std::set<unsigned int> playsAll; // and in all of them
  int backAt{0}; // the question that is left with Back; 0: none
  int filmAt{0}; // the question during which a film begins
  int otherAt{0}; // the question during which another output is chosen
  bool start{true};
  // what was seen
  std::vector<std::string> questions;
  std::vector<std::string> said;
  std::vector<uint32_t> waits;
  int asked{0};
};
Room room;
ActiveAE::CActiveAE* g_engine{nullptr};
CJobManager g_jobs;

std::pair<unsigned int, unsigned int> OpenAt()
{
  Device& d = Device::Get();
  std::lock_guard<std::mutex> l(d.lock);
  return {d.format.m_sampleRate, d.format.m_channelLayout.Count()};
}
} // namespace

CApplicationComponents& CServiceBroker::GetAppComponents()
{
  static CApplicationComponents components;
  return components;
}
CJobManager* CServiceBroker::GetJobManager()
{
  return &g_jobs;
}
namespace AE::SOUND::MENU
{
std::string Label(uint32_t id)
{
  return '#' + std::to_string(id);
}
void Say(const std::string& title, const std::string& text)
{
  EXPECT_EQ("#66187", title);
  room.said.push_back(text);
}
bool Ask(const std::string& title, const std::string& text)
{
  EXPECT_EQ("#66187", title);
  EXPECT_TRUE(text.starts_with("#66189|") && text.size() > 7) << text; // (which output)
  ++room.asked;
  return room.start;
}
ActiveAE::CActiveAE* Engine()
{
  return g_engine;
}
} // namespace AE::SOUND::MENU

DialogResponse KODI::MESSAGING::HELPERS::ShowYesNoDialogText(
    CVariant, CVariant text, CVariant, CVariant, uint32_t autoClose)
{
  room.questions.push_back(text.text);
  room.waits.push_back(autoClose);
  const int now = static_cast<int>(room.questions.size());
  // (what comes out of the PC while the question is there: the rate that it names, with sound)
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  const auto [rate, channels] = OpenAt();
  EXPECT_NE(std::string::npos, text.text.find(StringUtils::Format("{:g} kHz", rate / 1000.0)))
      << text.text << " at " << rate;
  EXPECT_EQ(channels > 2, text.text.find("2.0") == std::string::npos) << text.text;
  const auto pieces = Device::Get().Pieces();
  EXPECT_TRUE(!pieces.empty() && std::any_of(pieces.begin(), pieces.end(), Sounds));
  if (now == room.filmAt)
    CApplicationPlayer::playing = true;
  if (now == room.otherAt)
  {
    auto other = AE::PCM::CRatesBeyondEld::ToHear();
    other.keptAs = "@FAKE:other";
    AE::PCM::CRatesBeyondEld::SetToHear(other);
  }
  if (now == room.backAt)
    return DialogResponse::CHOICE_CANCELLED;
  return (channels > 2 ? room.playsAll : room.plays).contains(rate) ? DialogResponse::CHOICE_YES
                                                                     : DialogResponse::CHOICE_NO;
}

struct RatesMenu : EngineTest
{
  RatesMenu() { m_hdmi = true; }

  static std::shared_ptr<CSettings> Settings()
  {
    return CServiceBroker::GetSettingsComponent()->GetSettings();
  }
  void SetUp() override
  {
    const std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
    const unsigned int rates = name.find("Whole") != std::string::npos ? 0x7F : 0x57;
    const unsigned int channels = name.find("Surround") != std::string::npos ? 8 : 2;
    const bool list = name.find("WithoutList") == std::string::npos;
    DeviceExtra() = [=](CAEDeviceInfo& info)
    {
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      if (list)
      {
        info.m_maxPcmChannels = channels;
        info.m_maxPcmBits = 24;
        info.m_maxPcmRates = rates;
      }
      info.m_displayIdentity.maker = 0x35AE;
      info.m_displayIdentity.product = 0x0001;
      info.m_displayIdentity.model = "marantz-AVR";
    };
    room = {};
    CApplicationPlayer::playing = false;
    g_jobs.job = {};
    g_jobs.submitted = 0;
    auto s = Settings();
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, true);
    s->SetBool(ON, false);
    s->SetString(KEPT, "");
    EngineTest::SetUp();
    std::this_thread::sleep_for(300ms);
    // (the settings of the reporter: Fixed, at 48 kHz)
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_FIXED);
    m_ae->OnSettingsChange();
    std::this_thread::sleep_for(300ms);
    g_engine = m_ae.get();
  }
  void TearDown() override
  {
    EXPECT_EQ(0u, AE::PCM::CRatesBeyondEld::Tried()) << "nothing is left being tried";
    g_engine = nullptr;
    Device::Get().refusesRate = 0;
    EngineTest::TearDown();
    DeviceExtra() = nullptr;
    auto s = Settings();
    s->SetBool(ON, false);
    s->SetString(KEPT, "");
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  }
  // The user turns it on or off: what the setting does then
  static bool Turn(bool on)
  {
    return AE::RATES::CRatesSetting::GetInstance().OnSettingChanging(
        std::make_shared<CSettingBool>(ON, on));
  }
  static void Listen()
  {
    EXPECT_FALSE(Turn(true)) << "it does not turn on by itself";
    ASSERT_EQ(1, g_jobs.submitted);
    g_jobs.job();
  }
  static std::optional<ActiveAE::INTERNAL::RatesBeyondOutput> Kept()
  {
    return ActiveAE::INTERNAL::ParseRatesBeyond(Settings()->GetString(KEPT));
  }
  static void NothingChanged()
  {
    EXPECT_FALSE(Settings()->GetBool(ON));
    EXPECT_EQ("", Settings()->GetString(KEPT));
  }
};

TEST_F(RatesMenu, WhatIsHeardIsKept)
{
  room.plays = {88200, 176400};
  Listen();
  EXPECT_EQ(1, room.asked);
  EXPECT_EQ((std::vector<std::string>{"#66190|88.2 kHz|2.0", "#66190|176.4 kHz|2.0"}), room.questions);
  EXPECT_EQ((std::vector<uint32_t>{30000, 30000}), room.waits);
  EXPECT_EQ((std::vector<std::string>{"#66193|88.2 kHz, 176.4 kHz"}), room.said);
  EXPECT_TRUE(Settings()->GetBool(ON));
  const auto kept = Kept();
  ASSERT_TRUE(kept);
  EXPECT_EQ((AE::PCM::RatesBeyond{0x28, 0}), kept->rates);
  EXPECT_EQ("FAKE:dev", kept->output.device);
  EXPECT_EQ("marantz-AVR", kept->output.identity.model);
  // the engine takes it at once
  std::this_thread::sleep_for(300ms);
  EXPECT_TRUE(AE::PCM::CRatesBeyondEld::For("dev", 176400, 2).beyond);
}

TEST_F(RatesMenu, OnlyWhatIsHeard)
{
  room.plays = {176400};
  Listen();
  EXPECT_EQ((std::vector<std::string>{"#66193|176.4 kHz"}), room.said);
  ASSERT_TRUE(Kept());
  EXPECT_EQ((AE::PCM::RatesBeyond{0x20, 0}), Kept()->rates);
}

TEST_F(RatesMenu, SurroundFirstAndThenStereo)
{
  room.playsAll = {88200};
  room.plays = {176400};
  Listen();
  EXPECT_EQ((std::vector<std::string>{"#66190|88.2 kHz|7.1", "#66190|176.4 kHz|7.1", "#66190|176.4 kHz|2.0"}),
            room.questions);
  EXPECT_EQ((std::vector<std::string>{"#66193|88.2 kHz, 176.4 kHz"}), room.said);
  ASSERT_TRUE(Kept());
  EXPECT_EQ((AE::PCM::RatesBeyond{0x20, 0x08}), Kept()->rates);
}

TEST_F(RatesMenu, NothingIsHeard)
{
  Listen();
  EXPECT_EQ(2u, room.questions.size());
  EXPECT_EQ((std::vector<std::string>{"#66192"}), room.said);
  NothingChanged();
}

TEST_F(RatesMenu, ACardThatDoesNotOpenAtOne)
{
  Device::Get().refusesRate = 176400;
  room.plays = {88200, 176400};
  Listen();
  EXPECT_EQ((std::vector<std::string>{"#66190|88.2 kHz|2.0"}), room.questions) << "not asked about";
  ASSERT_TRUE(Kept());
  EXPECT_EQ((AE::PCM::RatesBeyond{0x08, 0}), Kept()->rates);
}

TEST_F(RatesMenu, BackChangesNothing)
{
  room.plays = {88200, 176400};
  room.backAt = 2;
  Listen();
  EXPECT_EQ(2u, room.questions.size());
  EXPECT_TRUE(room.said.empty());
  NothingChanged();
}

TEST_F(RatesMenu, AFilmThatBeginsEndsIt)
{
  room.plays = {88200, 176400};
  room.filmAt = 1;
  Listen();
  EXPECT_EQ(1u, room.questions.size());
  NothingChanged();
}

TEST_F(RatesMenu, AFilmDuringTheLastQuestion)
{
  room.plays = {88200, 176400};
  room.filmAt = 2;
  Listen();
  EXPECT_EQ(2u, room.questions.size());
  EXPECT_TRUE(room.said.empty()) << "no window over the film";
  NothingChanged();
}

TEST_F(RatesMenu, AnotherOutputMeanwhile)
{
  room.plays = {88200, 176400};
  room.otherAt = 2;
  Listen();
  EXPECT_EQ((std::vector<std::string>{"#66192"}), room.said);
  NothingChanged();
}

TEST_F(RatesMenu, NotStarted)
{
  room.start = false;
  Listen();
  EXPECT_TRUE(room.questions.empty());
  EXPECT_TRUE(room.said.empty());
  NothingChanged();
}

TEST_F(RatesMenu, NotWhileSomethingPlays)
{
  CApplicationPlayer::playing = true;
  Listen();
  EXPECT_EQ((std::vector<std::string>{"#66720"}), room.said);
  EXPECT_EQ(0, room.asked);
  NothingChanged();
}

TEST_F(RatesMenu, TheWholeListWhole)
{
  Listen();
  EXPECT_EQ((std::vector<std::string>{"#66191"}), room.said);
  EXPECT_EQ(0, room.asked);
  NothingChanged();
}

TEST_F(RatesMenu, WithoutList)
{
  Listen();
  EXPECT_EQ((std::vector<std::string>{"#66191"}), room.said);
  NothingChanged();
}

TEST_F(RatesMenu, OneTestAtATime)
{
  EXPECT_FALSE(Turn(true));
  EXPECT_FALSE(Turn(true));
  EXPECT_EQ(1, g_jobs.submitted);
  room.start = false;
  g_jobs.job();
  // and again when it has ended
  EXPECT_FALSE(Turn(true));
  EXPECT_EQ(2, g_jobs.submitted);
  g_jobs.job();
  // turned off without more, and on where what was heard is there (a backup that is put back)
  EXPECT_TRUE(Turn(false));
  Settings()->SetString(KEPT, "0820 @FAKE:dev");
  EXPECT_TRUE(Turn(true));
  EXPECT_EQ(2, g_jobs.submitted);
}
