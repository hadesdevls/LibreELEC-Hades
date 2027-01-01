// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The room correction and the speakers that the user chose, in the whole engine. What each frame goes
// through, and when it is heard, is in engine_mix.cpp and engine_rate_sync.cpp; and with HADES_ROOM_MS
// every other test of the engine runs behind a filter that holds the sound for that long.
#include "engine.h"

#include <algorithm>

struct Room : EngineTest
{
  // Its main sound after `at` ms, and an echo later.
  void Correct(double at, double echo, float level)
  {
    std::vector<float> filter(static_cast<size_t>(echo * 48) + 1);
    filter[static_cast<size_t>(at * 48)] = 1;
    filter.back() = level;
    AE::ROOM::Room room{"echo", {{48000, {std::move(filter)}, {{AE_CH_NULL, AE_CH_NULL, 0}}}}, 0};
    auto& control = m_ae->Room();
    ASSERT_TRUE(control.Set(control.Get().session,
                            {std::make_shared<const AE::ROOM::Room>(std::move(room)), true}));
  }
  void Speakers(const AE::SPEAKERS::SpeakerSet& set)
  {
    auto& control = m_ae->Speakers();
    ASSERT_TRUE(control.Set(control.Get().session,
                            {std::make_shared<const AE::SPEAKERS::SpeakerSet>(set), true}));
  }
  // How long (ms) the device got the first speaker at a level, since a time.
  static double Heard(float level, double since = 0)
  {
    double ms = 0;
    for (const Piece& p : Device::Get().Pieces())
      if (!p.raw && p.playsAt >= since)
        for (size_t i = 0; i + 4 <= p.data.size(); i += p.frameSize)
        {
          float value;
          memcpy(&value, &p.data[i], 4);
          if (std::abs(value - level) < 0.001f)
            ms += 1000. / p.rate;
        }
    return ms;
  }
};

// What a filter still has of the end of the sound is heard, however long after it.
TEST_F(Room, TheEndIsHeard)
{
  ASSERT_NO_FATAL_FAILURE(Correct(150, 900, 0.25f));
  MakePcm(false);
  FeedPcm(400);
  m_stream->Drain(false);
  ASSERT_TRUE(WaitFor([&] { return m_stream->IsDrained(); }, 3000));
  m_stream.reset();
  std::this_thread::sleep_for(1500ms);
  const double heard = Heard(0.5f);
  EXPECT_GT(heard, 350);
  // The echo of all of it, and nothing in between.
  EXPECT_NEAR(heard, Heard(0.125f), 0.1);
}

// A film that is stopped, or that goes to another place, takes with it what the filter has.
TEST_F(Room, AFlushLeavesNothing)
{
  ASSERT_NO_FATAL_FAILURE(Correct(150, 900, 0.25f));
  MakePcm(false);
  FeedPcm(600);
  m_stream->Flush();
  const double flushed = NowMs();
  std::this_thread::sleep_for(300ms);
  FeedPcm(300, 0.25f);
  m_stream->Drain(false);
  ASSERT_TRUE(WaitFor([&] { return m_stream->IsDrained(); }, 3000));
  std::this_thread::sleep_for(1200ms);
  EXPECT_LT(Heard(0.5f, flushed), 60);
  EXPECT_LT(Heard(0.125f, flushed), 1);
  EXPECT_GT(Heard(0.25f, flushed), 200);
  EXPECT_GT(Heard(0.0625f, flushed), 200);
}

// Before the seek both the amplified stream and the room filter hit their limit.
// The new, quiet passage has opposite polarity. Check its first 10 ms, before either
// limiter could have recovered on its own.
TEST_F(Room, ASeekForgetsThePreviousPeak)
{
  ASSERT_NO_FATAL_FAILURE(Correct(0, 0, 2.0f)); // One tap that doubles the level.
  ASSERT_NO_FATAL_FAILURE(MakePcm(false));
  m_stream->SetAmplification(2.0f);
  FeedPcm(400, 1.0f);
  ASSERT_TRUE(WaitFor([] { return Heard(1.0f) > 50; }, 2000));

  m_stream->Flush();
  Device::Get().Clear();
  FeedPcm(400, -0.0625f);
  ASSERT_TRUE(WaitFor([] { return Heard(-0.25f) > 50; }, 2000));
  unsigned frames = 0;
  for (const Piece& p : Device::Get().Pieces())
  {
    ASSERT_FALSE(p.raw);
    ASSERT_EQ(48000u, p.rate);
    float sample[2];
    ASSERT_EQ(sizeof(sample), p.frameSize);
    ASSERT_EQ(0u, p.data.size() % p.frameSize);
    for (size_t i = 0; i < p.data.size(); i += p.frameSize)
    {
      memcpy(sample, &p.data[i], sizeof(sample));
      if (frames == 0 && std::abs(sample[0]) < 0.001f && std::abs(sample[1]) < 0.001f)
        continue;
      ASSERT_TRUE(std::abs(sample[0] + 0.25f) <= 0.001f && std::abs(sample[1] + 0.25f) <= 0.001f)
          << "Post-seek frame " << frames << " got " << sample[0] << " and " << sample[1];
      if (++frames == 480)
        return;
    }
  }
  FAIL() << "Missing audio after the seek";
}

// A film that runs dry (a slow network) is heard to the last that it gave, as without a filter, and what comes next does
// not wait behind the silence, also while the filter still rings: it is heard as soon as the stream tells (what the
// output has of its own silence).
TEST_F(Room, AFilmThatRunsDryIsHeardToTheLastOfIt)
{
  const std::vector<std::pair<double, int>> cases{{0, 0}, {0, 300}, {171, 0}, {171, 300}, {1500, 0}};
  for (const auto& [echo, quiet] : cases)
  {
    SCOPED_TRACE(std::to_string(echo) + ", " + std::to_string(quiet) + " ms of silence at its end");
    if (echo > 0)
      ASSERT_NO_FATAL_FAILURE(Correct(170, echo, 0));
    Device::Get().Clear();
    MakePcm(false);
    FeedPcm(600);
    if (quiet > 0)
      FeedPcm(quiet, 0);
    // (what is left goes down as time goes by, also where that is silence of the film)
    double jump = 0;
    double before = m_stream->GetDelay() * 1000;
    double at = NowMs();
    for (const double until = at + 900; at < until;)
    {
      std::this_thread::sleep_for(10ms);
      const double left = m_stream->GetDelay() * 1000;
      const double now = NowMs();
      jump = std::max(jump, before - left - (now - at));
      before = left;
      at = now;
    }
    const double dry = at;
    double end = 0;
    for (const Piece& p : Device::Get().Pieces())
      for (size_t i = 0; i + 4 <= p.data.size(); i += p.frameSize)
      {
        float value;
        memcpy(&value, &p.data[i], 4);
        if (std::abs(value - 0.5f) < 0.001f)
          end = p.playsAt + 1000. * static_cast<double>(i / p.frameSize) / p.rate;
      }
    EXPECT_NEAR(600, Heard(0.5f), 0.1);
    EXPECT_LT(end, dry);
    // (asked as soon as the device took some, and the engine has counted it, which it does right after: just before it
    // takes more, what is fed is late for that)
    const size_t taken = Device::Get().Pieces().size();
    ASSERT_TRUE(WaitFor([&] { return Device::Get().Pieces().size() > taken; }, 1000));
    std::this_thread::sleep_for(10ms);
    const double told = m_stream->GetDelay() * 1000;
    const double asked = NowMs();
    FeedPcm(400, 0.25f);
    std::this_thread::sleep_for(300ms);
    double again = 0;
    for (const Piece& p : Device::Get().Pieces())
      for (size_t i = 0; i + 4 <= p.data.size() && again == 0; i += p.frameSize)
      {
        float value;
        memcpy(&value, &p.data[i], 4);
        if (std::abs(value - 0.25f) < 0.001f)
          again = p.playsAt + 1000. * static_cast<double>(i / p.frameSize) / p.rate;
      }
    printf("ROOMDRY echo %.0f, %d ms of silence: the last of it at %.1f ms, the delay down %.1f ms at once, then the stream "
           "told %.1f ms, and what came next was heard after %.1f ms\n", echo, quiet, end - dry, jump,
           told, again - asked);
    EXPECT_LT(jump, 60);
    EXPECT_NEAR(told, again - asked, 5);
    m_stream->Flush();
    m_stream.reset();
  }
}

// The bass of small speakers needs a channel for the subwoofer, also in music in stereo. It is
// there if the user has one by the settings, and not otherwise.
TEST_F(Room, SmallSpeakersOpenTheSubwoofer)
{
  AE::SPEAKERS::SpeakerSet set;
  set.cuts = {120, 0, 0, 0};
  auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  for (const auto& [layout, wanted] :
       {std::pair{AE_CH_LAYOUT_2_1, 3u}, std::pair{AE_CH_LAYOUT_7_1, 3u}, std::pair{AE_CH_LAYOUT_5_0, 2u}})
  {
    SCOPED_TRACE(layout);
    settings->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, layout);
    ASSERT_NO_FATAL_FAILURE(Speakers(set));
    m_ae->OnSettingsChange();
    Device::Get().Clear();
    MakePcm(false);
    FeedPcm(900);
    const auto output = m_ae->Speakers().Get().output;
    ASSERT_TRUE(output);
    ASSERT_EQ(wanted, output->speakers.size());
    if (wanted == 3)
    {
      EXPECT_EQ(AE_CH_LFE, output->speakers[2]);
      // All that does not change with time is bass.
      EXPECT_LT(Heard(0.5f), 1);
      float bass = 0;
      for (const Piece& p : Device::Get().Pieces())
        for (size_t i = 0; i + 12 <= p.data.size(); i += p.frameSize)
        {
          float value;
          memcpy(&value, &p.data[i + 8], 4);
          bass = value != 0 ? value : bass;
        }
      EXPECT_NEAR(std::pow(10, -0.5), bass, 0.001); // Of both, and 10 dB lower.
    }
    else
      EXPECT_GT(Heard(0.5f), 300);
    auto& control = m_ae->Speakers();
    ASSERT_TRUE(control.Set(control.Get().session, {}));
    m_ae->OnSettingsChange();
    m_stream->Flush();
    m_stream.reset();
    MakePcm(false);
    // (at another level: the end of it can still be on its way when the next one begins)
    FeedPcm(200, 0.25f);
    EXPECT_EQ(2u, m_ae->Speakers().Get().output->speakers.size());
    m_stream.reset();
  }
}

TEST_F(Room, PassthroughKeepsItsBytes)
{
  ASSERT_NO_FATAL_FAILURE(Correct(150, 900, 0.25f));
  AE::SPEAKERS::SpeakerSet set;
  set.cuts = {80, 80, 80, 80};
  set.Put(AE_CH_FL, {-6, 1});
  ASSERT_NO_FATAL_FAILURE(Speakers(set));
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
  const double end = NowMs() + 500;
  while (NowMs() < end)
  {
    const uint8_t* planes[1] = {packet.data()};
    IAEStream::ExtData ext;
    if (!m_stream->AddData(planes, 0, packet.size(), &ext))
      std::this_thread::sleep_for(1ms);
  }
  EXPECT_FALSE(m_ae->Room().Get().output);
  EXPECT_FALSE(m_ae->Speakers().Get().output);
  size_t bursts = 0;
  for (const Piece& p : Device::Get().Pieces())
    if (p.raw && Sounds(p))
    {
      ++bursts;
      const auto payload = std::count(p.data.begin(), p.data.end(), 0x55);
      EXPECT_GE(payload, 1792);
      EXPECT_EQ(0, payload % 1792);
    }
  EXPECT_GT(bursts, 1u);
}
