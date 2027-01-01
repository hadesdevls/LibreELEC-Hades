// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The sound started again by hand, for a receiver that stays silent (IAE::StartAgain()): the output closed for a moment
// and opened again by itself, whatever kind of output it is and whatever comes meanwhile. The sound against the
// picture after it is in engine_sync_raw.cpp (StartedAgain...)
#include "engine.h"

namespace
{
const double AWAY = static_cast<double>(IAE::START_AGAIN_OFF.count());

struct Again : EngineTest
{
  bool Open()
  {
    std::lock_guard<std::mutex> l(Device::Get().lock);
    return Device::Get().open;
  }
  // closed at once: when, ms
  double Closed()
  {
    EXPECT_TRUE(WaitFor([&] { return !Open(); }, 1000)) << "the output is not closed";
    return NowMs();
  }
  void Playing()
  {
    MakePcm(false);
    FeedPcm(400);
    ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
    m_opens = Device::Get().Opens();
  }
  // it is open again once, after that long, and plays
  void Back(double closed, double least, double most)
  {
    ASSERT_TRUE(WaitFor([&] { return Open(); }, 4000)) << "the output stays closed";
    const double away = NowMs() - closed;
    printf("  the output was closed for %.0f ms\n", away);
    EXPECT_GE(away, least - 5);
    EXPECT_LE(away, most * SLOWER);
    ASSERT_TRUE(WaitFor([&] { return !m_ae->IsSuspended(); }, 1000));
    Device::Get().Clear();
    FeedPcm(400);
    EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000)) << "no sound with the output open again";
    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(m_opens + 1, Device::Get().Opens()) << "it is opened once";
  }
  int m_opens{0};
};
struct AgainHdmi : Again
{
  AgainHdmi() { m_hdmi = true; }
};
//! ... with "Keep audio device alive" at its minute by default (the other tests have it off)
struct AgainKept : AgainHdmi
{
  void SetUp() override
  {
    Alive(1);
    AgainHdmi::SetUp();
  }
  void TearDown() override
  {
    AgainHdmi::TearDown();
    Alive(0);
  }
  static void Alive(int minutes)
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, minutes);
  }
};
} // namespace

TEST_F(Again, OpensByItselfOnAnyOutput)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  EXPECT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 200)) << "who plays does not know that there is no output";
  Back(closed, AWAY, AWAY + 150);
}

TEST_F(AgainHdmi, OpensByItself)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  Back(Closed(), AWAY, AWAY + 150);
}

// Pressed again and again: the time that it is closed for is that of the first one
TEST_F(AgainHdmi, PressedSeveralTimes)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  for (int i = 0; i < 6; ++i)
  {
    std::this_thread::sleep_for(100ms);
    m_ae->StartAgain();
  }
  Back(closed, AWAY, AWAY + 150);
}

// Orders that come while it is closed (a pause, a volume, a seek) do not open it sooner nor later
TEST_F(AgainHdmi, OrdersMeanwhile)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  for (int i = 0; i < 8; ++i)
  {
    std::this_thread::sleep_for(60ms);
    m_ae->SetVolume(0.5f + 0.05f * i);
    if (i == 2)
      m_stream->Pause();
    else if (i == 4)
      m_stream->Flush();
    else if (i == 5)
      m_stream->Resume();
  }
  Back(closed, AWAY, AWAY + 150);
}

// With nothing that plays any more, for the sounds of the menus: it stays open for as long as "Keep audio device alive" says
// (a minute by default); a film that begins then gets its stream when it is back
TEST_F(AgainKept, WithNothingThatPlays)
{
  Playing();
  m_stream.reset();
  std::this_thread::sleep_for(300ms);
  ASSERT_TRUE(Open());
  m_opens = Device::Get().Opens();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = 48000;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  EXPECT_FALSE(m_ae->MakeStream(f)) << "a stream of an engine without its output";
  ASSERT_TRUE(WaitFor([&] { return Open() && !m_ae->IsSuspended(); }, 4000)) << "the output stays closed";
  EXPECT_GE(NowMs() - closed, AWAY - 5);
  std::this_thread::sleep_for(500ms);
  EXPECT_TRUE(Open()) << "nothing plays, and it closes at once";
  MakePcm(false);
  FeedPcm(400);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

// ... and with "Keep audio device alive" off: opened once and closed, as after any sound, and the film that begins has it
TEST_F(AgainHdmi, WithNothingThatPlaysNorKeptAlive)
{
  Playing();
  m_stream.reset();
  std::this_thread::sleep_for(300ms);
  m_opens = Device::Get().Opens();
  ASSERT_TRUE(m_ae->StartAgain());
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 1000));
  ASSERT_TRUE(WaitFor([&] { return !m_ae->IsSuspended(); }, 4000));
  std::this_thread::sleep_for(500ms);
  EXPECT_EQ(m_opens + 1, Device::Get().Opens());
  EXPECT_FALSE(Open()) << "it is kept, with the setting off";
  MakePcm(false);
  FeedPcm(400);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

// The display is lost meanwhile: the sound comes back with it and not before
TEST_F(AgainHdmi, TheDisplayGoesMeanwhile)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  std::this_thread::sleep_for(300ms);
  m_ae->OnLostDisplay();
  std::this_thread::sleep_for(1500ms);
  EXPECT_FALSE(Open()) << "it is opened without its display";
  EXPECT_TRUE(m_ae->IsSuspended());
  m_ae->OnResetDisplay();
  Back(closed, 1800, 2000);
}

// ... and is back before its time: with the display there, there is nothing to wait for
TEST_F(AgainHdmi, TheDisplayIsBackBeforeItsTime)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  std::this_thread::sleep_for(200ms);
  m_ae->OnLostDisplay();
  std::this_thread::sleep_for(200ms);
  m_ae->OnResetDisplay();
  Back(closed, 400, 600);
}

// ... where the output is not the display's (an optical one): it does not wait for the display
TEST_F(Again, TheDisplayIsNotItsOwn)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  std::this_thread::sleep_for(200ms);
  m_ae->OnLostDisplay();
  Back(closed, AWAY, AWAY + 150);
  m_ae->OnResetDisplay();
  std::this_thread::sleep_for(300ms);
  EXPECT_EQ(m_opens + 1, Device::Get().Opens());
}

// Another program takes the output meanwhile: it is given back only when that one ends
TEST_F(AgainHdmi, SuspendedMeanwhile)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  std::this_thread::sleep_for(200ms);
  ASSERT_TRUE(m_ae->Suspend());
  std::this_thread::sleep_for(1500ms);
  EXPECT_FALSE(Open()) << "it is opened while another program has it";
  ASSERT_TRUE(m_ae->Resume());
  Back(closed, 1700, 2000);
}

// ... or has it already: nothing is done
TEST_F(AgainHdmi, WhileSuspended)
{
  Playing();
  ASSERT_TRUE(m_ae->Suspend());
  const double closed = Closed();
  m_ae->StartAgain();
  std::this_thread::sleep_for(1500ms);
  EXPECT_FALSE(Open());
  ASSERT_TRUE(m_ae->Resume());
  Back(closed, 1500, 1800);
}

// It does not open the first time: it is tried again, as any other output that does not open
TEST_F(AgainHdmi, DoesNotOpenAtFirst)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  Device::Get().failOpens = 3;
  Back(closed, AWAY + 100, AWAY + 1500);
  EXPECT_EQ(0, Device::Get().failOpens);
}

// The stream is freed while it is closed, as when the film is stopped then
TEST_F(AgainHdmi, TheFilmStopsMeanwhile)
{
  Playing();
  ASSERT_TRUE(m_ae->StartAgain());
  const double closed = Closed();
  const double start = NowMs();
  m_stream.reset();
  EXPECT_LT(NowMs() - start, 200);
  ASSERT_TRUE(WaitFor([&] { return Open(); }, 4000));
  EXPECT_GE(NowMs() - closed, AWAY - 5);
  m_opens = Device::Get().Opens();
  Device::Get().Clear();
  MakePcm(false);
  FeedPcm(400);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

// ... and freed just after that is asked, with the engine about to close the output: it reads nothing of its streams until
// the output is open again. Who frees one waits while the output closes (what it has is played: a quarter of a second
// here), and not until it opens
TEST_F(AgainHdmi, TheFilmStopsAsItCloses)
{
  for (int i = 0; i < 5; ++i)
  {
    Playing();
    ASSERT_TRUE(m_ae->StartAgain());
    const double start = NowMs();
    m_stream.reset();
    EXPECT_LT(NowMs() - start, 600);
    EXPECT_FALSE(Open());
    ASSERT_TRUE(WaitFor([&] { return Open() && !m_ae->IsSuspended(); }, 4000));
  }
  MakePcm(false);
  FeedPcm(400);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}
