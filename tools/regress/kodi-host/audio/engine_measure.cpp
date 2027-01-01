// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Whoever measures the room has the output alone (AEFloor.h, HadesMeasureStage.cpp), with the whole engine: what is
// played goes out as it is, whatever the user has in the way of the sound; anything that changes meanwhile ends it, and
// without a sound after it; what plays afterwards is as always. And a measurement from end to end, in a room that is made
// of what the device was given, heard by a microphone that is not there.
#include "engine.h"
#include "cores/AudioEngine/Interfaces/AESound.h"
#include "cores/AudioEngine/Utils/AERoomSession.h"
#include "cores/AudioEngine/Utils/AERoomStudy.h"
#include "wav.h"

#include <algorithm>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <thread>

// (what hears the device is measure_stubs/, in place of a microphone)
#define HAS_ALSA 1
#include "settings/HadesMeasureStage.cpp"

extern IAE* g_testActiveAE;

using namespace AE::MEASURE;
using Broken = AE::SOUND::Floor::Broken;

struct Measure : EngineTest
{
  void SetUp() override
  {
    EngineTest::SetUp();
    FakeRoom::Get().metres.clear();
    FakeRoom::Get().goneAfterMs = 0;
    g_testActiveAE = m_ae.get();
  }
  void TearDown() override
  {
    m_speaking.reset();
    g_testActiveAE = nullptr;
    EngineTest::TearDown();
  }
  // All that a user can have in the way of the sound
  void InTheWay()
  {
    AE::ROOM::Room room{"half", {{48000, {{0.5f}}, {{AE_CH_NULL, AE_CH_NULL, 0}}}}, 0};
    auto& rooms = m_ae->Room();
    ASSERT_TRUE(rooms.Set(rooms.Get().session, {std::make_shared<const AE::ROOM::Room>(std::move(room)), true}));
    AE::SPEAKERS::SpeakerSet set;
    set.Put(AE_CH_FL, {.db = -6});
    set.Put(AE_CH_FR, {.inverted = true});
    auto& speakers = m_ae->Speakers();
    ASSERT_TRUE(speakers.Set(speakers.Get().session, {std::make_shared<const AE::SPEAKERS::SpeakerSet>(set), true}));
  }
  bool Opens(std::vector<AEChannel> speakers, std::optional<Microphone> microphone = {})
  {
    m_speaking = Speaking::Open(std::move(speakers), microphone, [this] { return m_stops.load(); }, m_refusal);
    return m_speaking != nullptr;
  }
  // The highest number that the device got for a speaker, of what it was given since a time
  static float Most(AEChannel speaker, double since)
  {
    float most = 0;
    std::lock_guard<std::mutex> l(Device::Get().lock);
    const auto& format = Device::Get().format;
    for (const Piece& p : Device::Get().pieces)
      if (!p.raw && p.writtenAt >= since)
        for (unsigned int c = 0; c < format.m_channelLayout.Count(); ++c)
          if (format.m_channelLayout[c] == speaker)
            for (size_t i = 0; i + p.frameSize <= p.data.size(); i += p.frameSize)
            {
              float value;
              memcpy(&value, &p.data[i + c * 4], 4);
              if (std::fabs(value) > std::fabs(most))
                most = value;
            }
    return most;
  }
  // The same number all the time in each speaker, another one in each
  Stage::Fill Steady()
  {
    return [this](std::span<float> to)
    {
      const size_t count = m_speaking->Speakers().size();
      for (size_t i = 0; i < to.size(); ++i)
        to[i] = Level(i % count);
    };
  }
  static float Level(size_t which) { return 0.02f + 0.01f * static_cast<float>(which); }

  std::atomic<bool> m_stops{false};
  Speaking::Refusal m_refusal{};
  std::unique_ptr<Speaking> m_speaking;
};

const std::vector<AEChannel> EIGHT{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR};

// What the room gets is what was meant for it, in the speaker that it was meant for: no level, no correction, no
// polarity of the user's. And what plays afterwards has all of them again.
TEST_F(Measure, ItGoesOutAsItIs)
{
  ASSERT_NO_FATAL_FAILURE(InTheWay());
  ASSERT_TRUE(Opens(EIGHT));
  ASSERT_EQ(m_speaking->Speakers().size(), 8u);
  Device::Get().Clear();
  const double began = NowMs();
  EXPECT_EQ(m_speaking->Perform(1.0, Steady(), [](auto, auto) { return true; }).end, End::DONE);
  const auto& speakers = m_speaking->Speakers();
  for (size_t c = 0; c < speakers.size(); ++c)
    EXPECT_NEAR(Most(speakers[c], began), Level(c), 1e-6) << "speaker " << c;
  m_speaking.reset();

  // (first the output is as before for whoever comes next)
  Device::Get().Clear();
  MakePcm(false);
  FeedPcm(800, 0.4f);
  EXPECT_NEAR(Most(AE_CH_FL, 0), 0.4 * 0.5 * std::pow(10., -6 / 20.), 0.002);
  EXPECT_NEAR(Most(AE_CH_FR, 0), -0.4 * 0.5, 0.002);
}

// Anything that is not as it was when it began: what was heard is worth nothing, and nothing more of it is played.
TEST_F(Measure, AnyChangeEndsIt)
{
  const std::vector<std::tuple<const char*, Broken, std::function<void()>>> changes{
      {"the volume", Broken::VOLUME, [this] { m_ae->SetVolume(0.6f); }},
      {"the sound off", Broken::MUTE, [this] { m_ae->SetMute(true); }},
      {"a setting", Broken::SETTINGS, [this] { m_ae->OnSettingsChange(); }},
      {"the display goes", Broken::DISPLAY, [this] { m_ae->OnLostDisplay(); }},
      {"the display comes", Broken::DISPLAY, [this] { m_ae->OnResetDisplay(); }},
      {"a film", Broken::SOUND, [this] { MakePcm(true); }},
  };
  for (const auto& [what, why, change] : changes)
  {
    SCOPED_TRACE(what);
    ASSERT_TRUE(Opens({AE_CH_FL, AE_CH_FR}));
    double changed = 0;
    std::thread other(
        [&]
        {
          std::this_thread::sleep_for(400ms);
          changed = NowMs();
          change();
        });
    const auto performed = m_speaking->Perform(5.0, Steady(), [](auto, auto) { return true; });
    const double ended = NowMs();
    other.join();
    EXPECT_EQ(performed.end, End::CHANGED);
    EXPECT_EQ(m_speaking->Broken(), why);
    EXPECT_LT(ended - changed, 400 * SLOWER);
    EXPECT_TRUE(performed.recording.samples.empty());
    // (what the engine had already mixed goes out: a fifth of a second)
    std::this_thread::sleep_for(600ms);
    EXPECT_EQ(Most(AE_CH_FL, ended + 450 * SLOWER), 0);
    // (once it is over, it is over: only another one begins again)
    EXPECT_EQ(m_speaking->Perform(1.0, Steady(), [](auto, auto) { return true; }).end, End::CHANGED);
    m_speaking.reset();
    m_stream.reset();
    m_ae->SetMute(false);
    m_ae->OnResetDisplay();
    m_ae->SetVolume(1.0f);
    std::this_thread::sleep_for(100ms);
  }
}

// The clicks of the menus are not heard while it measures
TEST_F(Measure, NoSoundOfTheMenus)
{
  auto click = m_ae->MakeSound(WriteTestWav(2, 9600, "click.wav"));
  ASSERT_TRUE(click);
  ASSERT_TRUE(Opens({AE_CH_FL, AE_CH_FR}));
  Device::Get().Clear();
  std::thread other(
      [&]
      {
        std::this_thread::sleep_for(200ms);
        click->Play();
      });
  EXPECT_EQ(m_speaking->Perform(1.0, [](std::span<float> to) { std::ranges::fill(to, 0.f); }, [](auto, auto) { return true; }).end,
            End::DONE);
  other.join();
  EXPECT_EQ(Most(AE_CH_FL, 0), 0);
  m_speaking.reset();
  MakePcm(false);
  FeedPcm(200, 0.f);
  Device::Get().Clear();
  click->Play();
  FeedPcm(500, 0.f);
  EXPECT_GT(Most(AE_CH_FL, 0), 0.05);
}

// Whoever has it and does not say so again, loses it: the user has all of his sound back
TEST_F(Measure, WithoutThemAllIsAsBefore)
{
  ASSERT_NO_FATAL_FAILURE(InTheWay());
  MakePcm(false);
  FeedPcm(400, 0.4f);
  const auto who = m_ae->SoundFloor().Take();
  ASSERT_NE(who, 0u);
  EXPECT_EQ(m_ae->SoundFloor().Take(), 0u);
  FeedPcm(600, 0.4f);
  Device::Get().Clear();
  FeedPcm(500, 0.4f);
  EXPECT_NEAR(Most(AE_CH_FR, 0), 0.4, 0.002);
  FeedPcm(2600, 0.4f);
  Device::Get().Clear();
  FeedPcm(500, 0.4f);
  EXPECT_NEAR(Most(AE_CH_FR, 0), -0.4 * 0.5, 0.002);
  EXPECT_EQ(m_ae->SoundFloor().Renew(who), Broken::LATE);
}

// It has fewer speakers than Kodi thought: those are the ones that are measured
TEST_F(Measure, TheSpeakersThatThereAre)
{
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, AE_CH_LAYOUT_5_1);
  m_ae->OnSettingsChange();
  ASSERT_TRUE(Opens(EIGHT));
  const auto& speakers = m_speaking->Speakers();
  EXPECT_EQ(speakers.size(), 6u);
  Device::Get().Clear();
  EXPECT_EQ(m_speaking->Perform(0.5, Steady(), [](auto, auto) { return true; }).end, End::DONE);
  for (size_t c = 0; c < speakers.size(); ++c)
    EXPECT_NEAR(Most(speakers[c], 0), Level(c), 1e-6) << "speaker " << c;
}

// Without a microphone, without an output, and with somebody who does not want it any more
TEST_F(Measure, WhenItCannotBe)
{
  const auto opened = Device::Get().Opens();
  EXPECT_FALSE(Opens({AE_CH_FL, AE_CH_FR}, Microphone{"busy", "Busy", true}));
  EXPECT_EQ(m_refusal, Speaking::Refusal::NO_MICROPHONE);
  EXPECT_EQ(Device::Get().Opens(), opened);

  m_stops = true;
  EXPECT_FALSE(Opens({AE_CH_FL, AE_CH_FR}));
  EXPECT_EQ(m_refusal, Speaking::Refusal::STOPPED);
  m_stops = false;

  std::this_thread::sleep_for(300ms);
  Device::Get().failOpens = 1000;
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, AE_CH_LAYOUT_5_1);
  m_ae->OnSettingsChange();
  const double began = NowMs();
  EXPECT_FALSE(Opens(EIGHT));
  EXPECT_EQ(m_refusal, Speaking::Refusal::NO_OUTPUT);
  EXPECT_LT(NowMs() - began, 9000 * SLOWER);
  Device::Get().failOpens = 0;
}

// Any key: it stops at once, and without a click
TEST_F(Measure, ItStopsAtOnce)
{
  ASSERT_TRUE(Opens({AE_CH_FL, AE_CH_FR}));
  std::thread other(
      [&]
      {
        std::this_thread::sleep_for(1500ms); // (it is heard by then)
        m_stops = true;
      });
  const double began = NowMs();
  EXPECT_EQ(m_speaking->Perform(5.0, Steady(), [](auto, auto) { return true; }).end, End::STOPPED);
  const double ended = NowMs();
  other.join();
  EXPECT_LT(ended - began, 1500 + 200 * SLOWER);
  std::this_thread::sleep_for(800ms);
  double last = 0;
  float before = 0;
  float step = 0;
  for (const Piece& p : Device::Get().Pieces())
    for (size_t i = 0; i + 4 <= p.data.size(); i += p.frameSize)
    {
      float value;
      memcpy(&value, &p.data[i], 4);
      if (p.playsAt > ended)
        step = std::max(step, std::fabs(value - before));
      before = value;
      if (value != 0)
        last = p.playsAt + static_cast<double>(i) / p.frameSize * 1000 / p.rate;
    }
  // (what the output already had is heard: a fifth of a second, and what was given ahead)
  EXPECT_GT(last, ended);
  EXPECT_LT(last - ended, 700 * SLOWER);
  EXPECT_LT(step, 0.002);
}

const Microphone THERE{"there", "Test", true};

TEST_F(Measure, TheMicrophoneIsPulledOut)
{
  FakeRoom::Get().metres = {{AE_CH_FL, 2}, {AE_CH_FR, 2}};
  FakeRoom::Get().goneAfterMs = 500;
  ASSERT_TRUE(Opens({AE_CH_FL, AE_CH_FR}, THERE));
  const double began = NowMs();
  EXPECT_EQ(m_speaking->Perform(5.0, Steady(), [](auto, auto) { return true; }).end, End::NO_MICROPHONE);
  EXPECT_LT(NowMs() - began, 1500 * SLOWER);
}

// The computer stands still for longer than the output waits for whoever has it. If nothing else is different, it is
// theirs again and only that sound is lost; if something is, it is as if it had not stood still.
TEST_F(Measure, TheComputerStandsStill)
{
  FakeRoom::Get().metres = {{AE_CH_FL, 2}, {AE_CH_FR, 2}};
  for (const bool changed : {false, true})
  {
    SCOPED_TRACE(changed);
    ASSERT_TRUE(Opens({AE_CH_FL, AE_CH_FR}, THERE));
    int blocks = 0;
    const auto still = [&, steady = Steady()](std::span<float> to)
    {
      if (++blocks == 10)
      {
        std::this_thread::sleep_for(AE::SOUND::Floor::LASTS + 200ms);
        EXPECT_FALSE(m_ae->SoundFloor().Taken());
        if (changed)
          m_ae->SetVolume(0.6f);
      }
      steady(to);
    };
    const auto performed = m_speaking->Perform(1.0, still, [](auto, auto) { return true; });
    EXPECT_EQ(performed.end, changed ? End::CHANGED : End::CUT);
    EXPECT_EQ(m_speaking->Broken(), changed ? Broken::VOLUME : Broken::NO);
    EXPECT_TRUE(performed.recording.samples.empty());
    const auto next = m_speaking->Perform(1.0, Steady(), [](auto, auto) { return true; });
    EXPECT_EQ(next.end, changed ? End::CHANGED : End::DONE);
    if (!changed)
    {
      // (the room hears both, as loud as before)
      constexpr size_t TENTH = 4800;
      const auto& heard = next.recording.samples;
      double most = 0;
      for (size_t i = 0; i + TENTH <= heard.size(); i += TENTH)
        most = std::max(most, std::accumulate(heard.begin() + i, heard.begin() + i + TENTH, 0.) / TENTH);
      EXPECT_NEAR(most, (Level(0) + Level(1)) / 2, 1e-3);
    }
    m_speaking.reset();
    m_ae->SetVolume(1.0f);
  }
}

// All of it: how quiet it is, how loud, and each speaker, with a microphone that is in one of two inputs; the distances
// and the levels of the room that there is
TEST_F(Measure, FromEndToEnd)
{
  ASSERT_NO_FATAL_FAILURE(InTheWay());
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, AE_CH_LAYOUT_5_1);
  m_ae->OnSettingsChange();
  const std::map<AEChannel, double> metres{{AE_CH_FL, 2.4}, {AE_CH_FR, 2.6}, {AE_CH_FC, 2.2}, {AE_CH_LFE, 3.1},
                                           {AE_CH_BL, 1.5}, {AE_CH_BR, 1.8}, {AE_CH_SL, 1.5}, {AE_CH_SR, 1.8}};
  FakeRoom::Get().metres = metres;
  ASSERT_TRUE(Opens({AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_SL, AE_CH_SR}, THERE));
  const auto speakers = m_speaking->Speakers();
  ASSERT_EQ(speakers.size(), 6u);
  std::set<AEChannel> told;
  Session session(*m_speaking, {speakers, {}, {}, AE_CH_FL}, true, FIRST_DB,
                  [&](const Session::Progress& progress)
                  {
                    told.insert(progress.speaker);
                    EXPECT_FALSE(progress.again) << static_cast<int>(*progress.again);
                  });
  const auto outcome = session.Measure();
  EXPECT_EQ(outcome.end, End::DONE);
  ASSERT_TRUE(outcome.Good()) << (outcome.trouble ? static_cast<int>(*outcome.trouble) : -1);
  EXPECT_TRUE(outcome.missed.empty());
  EXPECT_EQ(told.size(), 7u);
  EXPECT_LE(session.Level(), LAST_DB);
  const auto study = Work({speakers, {session.Last()}, {}, AE_CH_FL}, {}, "test");
  for (const auto speaker : speakers)
  {
    const auto how = study.set.Of(speaker);
    const auto front = study.set.Of(AE_CH_FL);
    EXPECT_NEAR(how.metres - front.metres, metres.at(speaker) - metres.at(AE_CH_FL), 0.03) << CAEChannelInfo::GetChName(speaker);
    EXPECT_FALSE(how.inverted) << CAEChannelInfo::GetChName(speaker);
    // (a subwoofer is another matter: what it is for is only below 120 Hz)
    if (speaker != AE_CH_LFE)
      EXPECT_NEAR(how.db - front.db, 20 * std::log10(metres.at(speaker) / metres.at(AE_CH_FL)), 0.6)
          << CAEChannelInfo::GetChName(speaker);
  }
}
