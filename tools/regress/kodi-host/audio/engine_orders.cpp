// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The orders of a stream in every state of the engine
#include "engine.h"
using Orders = EngineTest;

TEST_F(Orders, Plays)
{
  MakePcm(false);
  FeedPcm(300);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

// the output fails while the stream is paused, and the resume comes before it opens again
TEST_F(Orders, ResumeInError)
{
  MakePcm(true);
  FeedPcm(300);
  Device::Get().failOpens = 3;
  m_ae->DeviceChange();
  ASSERT_TRUE(WaitFor([&] { return m_ae->HasNoSink(); }, 2000));
  m_stream->Resume();
  ASSERT_TRUE(WaitFor([&] { return !m_ae->HasNoSink(); }, 8000));
  Device::Get().Clear();
  FeedPcm(1500);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 1500));
}

TEST_F(Orders, PauseInError)
{
  MakePcm(false);
  FeedPcm(300);
  Device::Get().failOpens = 3;
  m_ae->DeviceChange();
  ASSERT_TRUE(WaitFor([&] { return m_ae->HasNoSink(); }, 2000));
  m_stream->Resume();
  m_stream->Pause();
  ASSERT_TRUE(WaitFor([&] { return !m_ae->HasNoSink(); }, 8000));
  Device::Get().Clear();
  FeedPcm(800);
  EXPECT_FALSE(Heard());
  m_stream->Resume();
  FeedPcm(500);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 1500));
}

TEST_F(Orders, VolumeInError)
{
  MakePcm(false);
  FeedPcm(300);
  Device::Get().failOpens = 3;
  m_ae->DeviceChange();
  ASSERT_TRUE(WaitFor([&] { return m_ae->HasNoSink(); }, 2000));
  m_stream->SetVolume(0.0f);
  ASSERT_TRUE(WaitFor([&] { return !m_ae->HasNoSink(); }, 8000));
  std::this_thread::sleep_for(700ms);
  Device::Get().Clear();
  FeedPcm(800);
  EXPECT_FALSE(Heard());
}

// a flush in an error: what was there before it is never heard, and what comes after it is
TEST_F(Orders, FlushInError)
{
  MakePcm(true);
  FeedPcm(300, 0.5f);
  Device::Get().failOpens = 3;
  m_ae->DeviceChange();
  ASSERT_TRUE(WaitFor([&] { return m_ae->HasNoSink(); }, 2000));
  const double start = NowMs();
  m_stream->Flush();
  EXPECT_LT(NowMs() - start, 500);
  m_stream->Pause();
  ASSERT_TRUE(WaitFor([&] { return !m_ae->HasNoSink(); }, 8000));
  FeedPcm(200, 0.0f);
  m_stream->Resume();
  FeedPcm(800, 0.0f);
  EXPECT_FALSE(Heard());
  FeedPcm(800, 0.5f);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 1500));
}

// a flush of a stream that was made as the output could not be opened: it has no buffers
TEST_F(Orders, FlushOfAStreamWithoutBuffers)
{
  Device::Get().failOpens = 4;
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_sampleRate = 48000;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  f.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_AC3;
  f.m_streamInfo.m_sampleRate = 48000;
  f.m_streamInfo.m_channels = 2;
  m_stream = m_ae->MakeStream(f, AESTREAM_PAUSED, nullptr);
  ASSERT_TRUE(m_stream);
  ASSERT_TRUE(WaitFor([&] { return m_ae->HasNoSink(); }, 2000));
  m_stream->Flush();
  m_stream->Pause();
  m_stream->Resume();
  m_stream->Drain(false);
  EXPECT_TRUE(WaitFor([&] { return !m_ae->HasNoSink(); }, 8000));
}

// pause and resume while the engine drains to reconfigure: the last one stands
TEST_F(Orders, WhileReconfiguring)
{
  for (const bool last : {true, false})
  {
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_AUTO);
    m_ae->OnSettingsChange();
    MakePcm(last);
    FeedPcm(350);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_FIXED);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, last ? 96000 : 44100);
    m_ae->OnSettingsChange();
    last ? m_stream->Resume() : m_stream->Pause();
    std::this_thread::sleep_for(1500ms);
    Device::Get().Clear();
    FeedPcm(900);
    EXPECT_EQ(last, WaitFor([&] { return Heard(); }, last ? 1500 : 0));
    m_stream.reset();
  }
}

// A flush that the engine cannot get to in time: it is done before anything new is played, and the
// caller never goes on with buffers that the engine takes back later
TEST_F(Orders, FlushWhileTheEngineIsBusy)
{
  for (const int busy : {600, 1500, 3500})
  {
    MakePcm(true);
    FeedPcm(300, 0.5f);
    Device::Get().openMs = busy;
    m_ae->DeviceChange();
    std::this_thread::sleep_for(50ms);
    const double start = NowMs();
    m_stream->Flush();
    EXPECT_LT(NowMs() - start, 2500);
    m_stream->Pause();
    Device::Get().openMs = 0;
    FeedPcm(busy + 600, 0.0f);
    Device::Get().Clear();
    m_stream->Resume();
    FeedPcm(700, 0.0f);
    EXPECT_FALSE(Heard()) << busy;
    FeedPcm(800, 0.5f);
    EXPECT_TRUE(WaitFor([&] { return Heard(); }, 1500)) << busy;
    m_stream.reset();
  }
  EXPECT_EQ(0u, Logged("inconsistency in stream sample"));
}

TEST_F(Orders, ResumeWhileSuspended)
{
  MakePcm(true);
  FeedPcm(300, 0.5f);
  m_ae->Suspend();
  m_stream->Resume();
  std::this_thread::sleep_for(100ms);
  m_ae->Resume();
  Device::Get().Clear();
  FeedPcm(1200, 0.5f);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 1500));
}
