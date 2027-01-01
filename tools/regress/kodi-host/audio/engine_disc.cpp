// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The sounds that a Blu-ray disc has for the buttons of its menu (IAE::MakeContentSound()): mixed with the audio of
// the disc, alone where that audio has nothing more to give, one at a time, and never at the cost of the output
#include "engine.h"
#include "cores/AudioEngine/Interfaces/AESound.h"
#include "wav.h"

#include <algorithm>
#include <numeric>

#include <fcntl.h>
#include <unistd.h>

struct DiscSounds : EngineTest
{
  DiscSounds() { m_hdmi = true; }

  static constexpr float DISC = 0.25f; // the level of the audio of the disc
  static constexpr float CLICK = 0.125f; // ... and that of the sound of a button

  static IAE::SoundPtr Click(ActiveAE::CActiveAE& ae, int ms = 100, float level = CLICK, unsigned channels = 2)
  {
    const std::vector<int16_t> samples(48 * ms * channels, static_cast<int16_t>(std::lround(level * 32768)));
    return ae.MakeContentSound(samples, channels, 48000);
  }
  static void SoundsOfTheInterface(int when)
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_GUISOUNDMODE, when);
  }
  // the first channel of all that the output played, frame by frame; a silence of the output itself (nothing given to
  // it) is a gap: NaN once
  static std::vector<float> Played()
  {
    std::vector<float> out;
    double end = 0;
    for (const Piece& p : Device::Get().Pieces())
    {
      if (p.raw || p.frameSize == 0)
        continue;
      if (end > 0 && p.playsAt > end + 0.5)
        out.push_back(NAN);
      end = p.playsAt + p.ms;
      for (size_t i = 0; i + p.frameSize <= p.data.size(); i += p.frameSize)
      {
        float f;
        std::memcpy(&f, &p.data[i], sizeof(f));
        out.push_back(f);
      }
    }
    return out;
  }
  // the lengths (ms) of the runs of frames at a level
  static std::vector<double> Runs(const std::vector<float>& frames, float level)
  {
    std::vector<double> runs;
    size_t n = 0;
    for (size_t i = 0; i <= frames.size(); ++i)
    {
      if (i < frames.size() && std::fabs(frames[i] - level) < 0.002f)
        ++n;
      else if (n > 0)
      {
        runs.push_back(n / 48.0);
        n = 0;
      }
    }
    return runs;
  }
  static int Opens()
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    return d.opens;
  }
  // the packets of a stream in passthrough that the output was given, each by the byte that it is made of (1 to 40),
  // with a sound of the disc asked for twice among them
  std::vector<uint8_t> RawPlayed()
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_RAW;
    f.m_sampleRate = 48000;
    f.m_channelLayout += AE_CH_RAW;
    f.m_channelLayout += AE_CH_RAW;
    f.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_AC3;
    f.m_streamInfo.m_sampleRate = 48000;
    f.m_streamInfo.m_channels = 2;
    f.m_streamInfo.m_repeat = 1;
    m_stream = m_ae->MakeStream(f, 0, nullptr);
    if (!m_stream)
      return {};
    auto sound = Click(*m_ae);
    int opens = 0;
    for (uint8_t n = 1; n <= 40; ++n)
    {
      if (n == 14)
        opens = Opens(); // (the output is open for the stream by now)
      if (n == 15 || n == 25)
        sound->Play();
      std::vector<uint8_t> packet(2560, n);
      packet[0] = 0x0b; // (an AC-3 frame of this size, 32 ms)
      packet[1] = 0x77;
      packet[4] = 0x1e;
      const uint8_t* planes[1] = {packet.data()};
      IAEStream::ExtData ext;
      unsigned done = 0;
      for (const double end = NowMs() + 2000; done < packet.size() && NowMs() < end;)
      {
        done += m_stream->AddData(planes, done, packet.size() - done, &ext);
        if (done < packet.size())
          std::this_thread::sleep_for(1ms);
      }
    }
    std::this_thread::sleep_for(1000ms);
    EXPECT_EQ(opens, Opens());
    std::vector<uint8_t> out;
    for (const Piece& p : Device::Get().Pieces())
      if (p.raw)
        out.insert(out.end(), p.data.begin(), p.data.end());
    // (the bursts that carry something: how many pauses the output makes before the first one depends on the moment)
    std::vector<uint8_t> packets;
    for (size_t i = 0; i + 40 < out.size(); i += 2)
      if (out[i] == 0x72 && out[i + 1] == 0xF8 && out[i + 2] == 0x1F && out[i + 3] == 0x4E && (out[i + 4] & 0x1F) != 3)
        packets.push_back(out[i + 40]);
    m_stream.reset();
    return packets;
  }
};

TEST_F(DiscSounds, MixedWithTheAudioOfTheDisc)
{
  SoundsOfTheInterface(AE_SOUND_IDLE); // the default: those of the interface are not played over a video
  MakePcm(false);
  auto click = Click(*m_ae);
  ASSERT_TRUE(click);
  auto gui = m_ae->MakeSound(WriteTestWav(2, 4800, "gui.wav"));
  ASSERT_TRUE(gui);
  int opens = 0;
  std::thread keys([&] {
    std::this_thread::sleep_for(700ms);
    opens = Opens();
    click->Play();
    std::this_thread::sleep_for(400ms);
    gui->Play();
  });
  FeedPcm(1700, DISC);
  keys.join();
  std::this_thread::sleep_for(400ms);
  const auto frames = Played();
  const auto with = Runs(frames, DISC + CLICK);
  double sum = 0;
  for (double ms : with)
    sum += ms;
  // whole, once, over the audio, which goes on as it was
  EXPECT_NEAR(100, sum, 2);
  ASSERT_EQ(1u, with.size());
  EXPECT_EQ(2u, Runs(frames, DISC).size());
  EXPECT_EQ(opens, Opens());
}

TEST_F(DiscSounds, AtTheVolumeOfTheProgram)
{
  SoundsOfTheInterface(AE_SOUND_IDLE);
  m_ae->SetVolume(0.7f);
  MakePcm(false);
  auto click = Click(*m_ae, 200, DISC);
  ASSERT_TRUE(click);
  std::thread keys([&] {
    std::this_thread::sleep_for(700ms);
    click->Play();
  });
  FeedPcm(1500, DISC);
  keys.join();
  std::this_thread::sleep_for(400ms);
  // as loud as the same level in the audio of the disc: twice what there was, for as long as it lasts
  const auto frames = Played();
  const float loudest = *std::max_element(frames.begin(), frames.end());
  ASSERT_GT(loudest, 0.01f);
  ASSERT_LT(loudest, 2 * DISC - 0.02f);
  const auto before = Runs(frames, loudest / 2), with = Runs(frames, loudest);
  ASSERT_EQ(1u, with.size());
  EXPECT_NEAR(200, with[0], 2);
  EXPECT_GE(before.size(), 2u);
}

TEST_F(DiscSounds, NotWithTheSoundsTurnedOff)
{
  SoundsOfTheInterface(AE_SOUND_OFF);
  MakePcm(false);
  auto click = Click(*m_ae);
  ASSERT_TRUE(click);
  std::thread keys([&] {
    std::this_thread::sleep_for(400ms);
    click->Play();
  });
  FeedPcm(1000, DISC);
  keys.join();
  std::this_thread::sleep_for(400ms);
  EXPECT_TRUE(Runs(Played(), DISC + CLICK).empty());
  EXPECT_EQ(1u, Runs(Played(), DISC).size());
}

TEST_F(DiscSounds, PassthroughGoesOutAsItIs)
{
  SoundsOfTheInterface(AE_SOUND_ALWAYS);
  std::vector<uint8_t> all(40);
  std::iota(all.begin(), all.end(), uint8_t{1});
  EXPECT_EQ(all, RawPlayed());
  EXPECT_EQ(1u, Logged("the sounds of the menu of the disc are not played"));
}

// The audio of a menu that ended while its picture stays, and a pause: the stream is there and has nothing to give
TEST_F(DiscSounds, AloneWhenTheStreamHasNothing)
{
  SoundsOfTheInterface(AE_SOUND_IDLE);
  MakePcm(false);
  auto click = Click(*m_ae, 300);
  ASSERT_TRUE(click);
  for (const bool paused : {false, true})
  {
    FeedPcm(400, DISC);
    std::this_thread::sleep_for(900ms);
    if (paused)
      m_stream->Pause();
    std::this_thread::sleep_for(100ms);
    Device::Get().Clear();
    const int opens = Opens();
    const double asked = NowMs();
    click->Play();
    ASSERT_TRUE(WaitFor([&] { return Heard(); }, 1500)) << paused;
    EXPECT_LT(NowMs() - asked, 450) << paused;
    std::this_thread::sleep_for(800ms);
    const auto runs = Runs(Played(), CLICK);
    ASSERT_EQ(1u, runs.size()) << paused;
    EXPECT_NEAR(300, runs[0], 2) << paused;
    EXPECT_EQ(opens, Opens()) << paused;
  }
}

// With no stream at all, as those of the interface
TEST_F(DiscSounds, AloneWithoutAStream)
{
  SoundsOfTheInterface(AE_SOUND_IDLE);
  auto click = Click(*m_ae, 100, CLICK, 1);
  ASSERT_TRUE(click);
  click->Play();
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

TEST_F(DiscSounds, LeftOutWhenItWouldComeLate)
{
  SoundsOfTheInterface(AE_SOUND_IDLE);
  auto click = Click(*m_ae);
  ASSERT_TRUE(click);
  std::this_thread::sleep_for(300ms);
  ASSERT_TRUE(m_ae->Suspend());
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
  click->Play();
  std::this_thread::sleep_for(900ms);
  Device::Get().Clear();
  ASSERT_TRUE(m_ae->Resume());
  std::this_thread::sleep_for(1500ms);
  EXPECT_FALSE(Heard());
  click->Play();
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

// The one asked for last is the one heard, and the one before goes without a step
TEST_F(DiscSounds, OneAtATime)
{
  SoundsOfTheInterface(AE_SOUND_IDLE);
  auto first = Click(*m_ae, 2000, 0.25f);
  auto second = Click(*m_ae, 200, -0.125f);
  ASSERT_TRUE(first && second);
  first->Play();
  ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
  std::this_thread::sleep_for(300ms);
  second->Play();
  std::this_thread::sleep_for(1500ms);
  const auto frames = Played();
  const auto runs = Runs(frames, -0.125f);
  ASSERT_EQ(1u, runs.size());
  EXPECT_NEAR(195, runs[0], 2); // (5 ms of it under the end of the one before)
  EXPECT_EQ(1u, Runs(frames, 0.25f).size());
  // from one frame to the next, no more than the second one brings by itself (its own beginning and end)
  float step = 0;
  size_t last = 0;
  for (size_t i = 1; i < frames.size(); ++i)
  {
    if (std::isnan(frames[i]) || std::isnan(frames[i - 1]) || std::fabs(frames[i - 1]) < 0.001f)
      continue;
    step = std::max(step, std::fabs(frames[i] - frames[i - 1]));
    if (std::fabs(frames[i]) > 0.001f)
      last = i;
  }
  EXPECT_LT(step, 0.13f);
  EXPECT_LT(frames[last], 0);
}

TEST_F(DiscSounds, NothingToPlay)
{
  const std::vector<int16_t> samples(960, 1000);
  EXPECT_FALSE(m_ae->MakeContentSound(samples, 0, 48000));
  EXPECT_FALSE(m_ae->MakeContentSound(samples, 3, 48000));
  EXPECT_FALSE(m_ae->MakeContentSound(samples, 2, 0));
  EXPECT_FALSE(m_ae->MakeContentSound({}, 2, 48000));
  EXPECT_FALSE(m_ae->MakeContentSound(samples, 1, 10)); // (96 seconds)
  EXPECT_TRUE(m_ae->MakeContentSound(samples, 2, 48000));
}

// A sound of the interface or of an add-on (playSFX()) whose file is damaged, or is something else (the page of an
// error with the name of a sound): there is none, and Kodi goes on. FFmpeg took the reader of ours for one of its own
// and closed it. In a process of its own, that a crash ends alone, and with an engine that no thread serves: nothing
// is asked of one before the sound is read
TEST(SoundFiles, WhatIsNoSound)
{
  struct Engine : ActiveAE::CActiveAE
  {
  } engine;
  const std::string path = TestFile("nosound.wav");
  for (const size_t size : {size_t{1}, size_t{100}, size_t{5000}, size_t{40000}})
  {
    FILE* f = fopen(path.c_str(), "wb");
    ASSERT_TRUE(f);
    const std::string line = "this is not a sound\n";
    for (size_t i = 0; i < size; ++i)
      fputc(line[i % line.size()], f);
    fclose(f);
    // (its crash is told by how it ends: the bench takes a report of the sanitizer in the log for one of the test)
    EXPECT_EXIT({ _exit(dup2(open("/dev/null", O_WRONLY), 2) == 2 && !engine.MakeSound(path) ? 0 : 1); },
                testing::ExitedWithCode(0), "")
        << size << " bytes";
  }
}
