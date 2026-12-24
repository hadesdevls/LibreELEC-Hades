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

// Send two changes after the engine has read the first rate. Both messages
// arrive before its first drain pass, independently of the host scheduler.
TEST_F(Orders, SettingsDuringReconfigure)
{
  MakePcm(false);
  FeedPcm(350);
  ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
  auto& device = Device::Get();
  int initialOpens;
  {
    std::lock_guard<std::mutex> lock(device.lock);
    ASSERT_EQ(device.format.m_sampleRate, 48000u);
    initialOpens = device.opens;
  }
  auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
  const auto rate = CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE;
  const auto dropped = Logged("OutputControlPort not handled for state: 4");
  s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_FIXED);
  s->SetInt(rate, 96000);
  s->AfterRead(rate,
               [this, rate, settings = s.get()]
               {
                 settings->SetInt(rate, 44100);
                 m_ae->OnSettingsChange();
                 settings->SetInt(rate, 176400);
                 m_ae->OnSettingsChange();
               });
  m_ae->OnSettingsChange();
  const bool applied = WaitFor(
      [&]
      {
        std::lock_guard<std::mutex> lock(device.lock);
        return device.open && device.format.m_sampleRate == 176400u;
      },
      3000);
  s->AfterRead({}, {});
  EXPECT_TRUE(applied);
  EXPECT_EQ(Logged("OutputControlPort not handled for state: 4"), dropped);
  EXPECT_EQ(s->GetInt(rate), 176400);
  device.Clear();
  FeedPcm(600);
  EXPECT_TRUE(WaitFor(
      [&]
      {
        for (const Piece& p : device.Pieces())
          if (!p.raw && p.rate == 176400u && Sounds(p) && p.playsAt <= NowMs())
            return true;
        return false;
      },
      1500));
  std::lock_guard<std::mutex> lock(device.lock);
  EXPECT_EQ(device.format.m_sampleRate, 176400u);
  EXPECT_EQ(device.opens, initialOpens + 1);
}

// The default test device closes while nothing plays, and a stream made paused leaves it closed. Measure that path
// separately so a normal reopen is never mistaken for one caused by a rate change.
TEST_F(Orders, ResumeWithKeepAliveOff)
{
  auto& device = Device::Get();
  // (before the stream is made: one that comes while the output is still open, on a loaded host, keeps it open until it
  // starts, which is what the stream of a player is about to do)
  ASSERT_TRUE(WaitFor(
      [&]
      {
        std::lock_guard<std::mutex> lock(device.lock);
        return device.opens > 0 && !device.open;
      },
      2500));
  const auto opened = [&]
  {
    std::lock_guard<std::mutex> lock(device.lock);
    return device.opens;
  };
  const int opens = opened();
  MakePcm(true);
  FeedPcm(200);
  EXPECT_EQ(opened(), opens) << "a stream that waits paused opened the output";
  m_stream->Resume();
  ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2500));
  std::lock_guard<std::mutex> lock(device.lock);
  EXPECT_EQ(device.format.m_sampleRate, 48000u);
  EXPECT_EQ(device.opens, opens + 1);
}

class KeptOutput : public EngineTest
{
protected:
  void SetUp() override
  {
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    m_previous = s->GetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 1);
    EngineTest::SetUp();
  }

  void TearDown() override
  {
    EngineTest::TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, m_previous);
  }

private:
  int m_previous{0};
};

// A rate selected and then withdrawn before draining finishes should never
// reopen the device at the abandoned rate or lose a pending resume.
TEST_F(KeptOutput, RevertedSettingsDuringReconfigure)
{
  MakePcm(true);
  FeedPcm(200);
  auto& device = Device::Get();
  int initialOpens;
  {
    std::lock_guard<std::mutex> lock(device.lock);
    ASSERT_TRUE(device.open);
    ASSERT_EQ(device.format.m_sampleRate, 48000u);
    initialOpens = device.opens;
  }
  auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
  const auto rate = CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE;
  const auto dropped = Logged("OutputControlPort not handled for state: 4");
  s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_FIXED);
  s->SetInt(rate, 96000);
  s->AfterRead(rate,
               [this, rate, settings = s.get()]
               {
                 settings->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_AUTO);
                 settings->SetInt(rate, 48000);
                 m_ae->OnSettingsChange();
                 m_stream->Resume();
               });
  m_ae->OnSettingsChange();
  const bool heard = WaitFor([&] { return Heard(); }, 2500);
  s->AfterRead({}, {});
  EXPECT_TRUE(heard);
  EXPECT_EQ(Logged("OutputControlPort not handled for state: 4"), dropped);
  std::lock_guard<std::mutex> lock(device.lock);
  EXPECT_EQ(device.format.m_sampleRate, 48000u);
  EXPECT_EQ(device.opens, initialOpens);
}

// The paused stream already owns several empty buffers. Drain replies to each
// one. The incoming messages must also return to their pool (LeakSanitizer).
TEST_F(Orders, DrainQueuedBuffers)
{
  const auto timeouts = Logged("CActiveAEStream::Drain - timeout");
  for (bool wait : {false, true})
  {
    SCOPED_TRACE(wait);
    MakePcm(true);
    ASSERT_TRUE(m_stream);
    ASSERT_TRUE(WaitFor([&] { return m_stream->GetSpace() >= 480 * 8 * 4; }, 2000));
    m_stream->Drain(wait);
    if (!wait)
      m_stream->Resume();
    EXPECT_TRUE(WaitFor([&] { return m_stream->IsDrained(); }, 2000));
    m_stream.reset();
  }
  EXPECT_EQ(Logged("CActiveAEStream::Drain - timeout"), timeouts);
}

// A mode switch can suspend HDMI without a change in the list of devices.
// A settings notification during that interval must survive even in that case.
class SuspendedSettings : public EngineTest
{
protected:
  SuspendedSettings() { m_hdmi = true; }

  enum class Cycle
  {
    Display,
    Explicit,
    ChangedDevices,
    RepeatedLoss,
    ExplicitDuringDisplayLoss,
  };

  void Check(Cycle cycle)
  {
    const bool explicitSuspend = cycle == Cycle::Explicit;
    const bool relist = cycle == Cycle::ChangedDevices;
    const bool suspendDuringLoss = cycle == Cycle::ExplicitDuringDisplayLoss;
    MakePcm(false);
    FeedPcm(350);
    ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
    auto& device = Device::Get();
    const auto lost = Logged("OutputControlPort not handled for state: 6");
    const auto lists = Logged("Enumerated FAKE devices:");
    if (explicitSuspend)
      ASSERT_TRUE(m_ae->Suspend());
    else
      m_ae->OnLostDisplay();
    ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
    int initialOpens;
    {
      std::lock_guard<std::mutex> lock(device.lock);
      ASSERT_FALSE(device.open);
      initialOpens = device.opens;
    }

    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_FIXED);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 96000);
    auto readWhileSuspended = std::make_shared<std::atomic<bool>>(false);
    s->AfterRead(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE,
                 [readWhileSuspended] { readWhileSuspended->store(true); });
    m_ae->OnSettingsChange();
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 176400);
    m_ae->OnSettingsChange();
    if (relist)
      m_ae->DeviceCountChange("FAKE");
    if (cycle == Cycle::RepeatedLoss)
      m_ae->OnLostDisplay();
    if (suspendDuringLoss)
    {
      ASSERT_TRUE(m_ae->Suspend());
      // A display reset must leave the explicit suspension in place.
      m_ae->OnResetDisplay();
    }
    // The sink was never reserved, so this synchronous request changes no state.
    // Its reply establishes that the engine processed the preceding notifications.
    const bool received = m_ae->ReclaimDevice();
    s->AfterRead({}, {});
    ASSERT_TRUE(received);
    EXPECT_FALSE(readWhileSuspended->load());
    EXPECT_TRUE(m_ae->IsSuspended());
    {
      std::lock_guard<std::mutex> lock(device.lock);
      EXPECT_FALSE(device.open);
      EXPECT_EQ(device.opens, initialOpens);
    }
    if (explicitSuspend || suspendDuringLoss)
      ASSERT_TRUE(m_ae->Resume());
    else
      m_ae->OnResetDisplay();

    ASSERT_TRUE(WaitFor([&] { return !m_ae->IsSuspended() && !m_ae->HasNoSink(); }, 2500));
    Device::Get().Clear();
    FeedPcm(450, 0.5f);
    EXPECT_TRUE(WaitFor(
        [&]
        {
          for (const Piece& p : device.Pieces())
            if (!p.raw && p.rate == 176400u && Sounds(p) && p.playsAt <= NowMs())
              return true;
          return false;
        },
        2200));
    EXPECT_EQ(Logged("OutputControlPort not handled for state: 6"), lost);
    EXPECT_EQ(Logged("Enumerated FAKE devices:"), lists + (explicitSuspend || relist || suspendDuringLoss));
    std::lock_guard<std::mutex> lock(device.lock);
    EXPECT_EQ(device.format.m_sampleRate, 176400u);
    EXPECT_EQ(device.opens, initialOpens + 1);
  }
};

TEST_F(SuspendedSettings, UnchangedDisplay)
{
  Check(Cycle::Display);
}

TEST_F(SuspendedSettings, ExplicitResume)
{
  Check(Cycle::Explicit);
}

TEST_F(SuspendedSettings, ChangedDevices)
{
  Check(Cycle::ChangedDevices);
}

TEST_F(SuspendedSettings, RepeatedDisplayLoss)
{
  Check(Cycle::RepeatedLoss);
}

TEST_F(SuspendedSettings, ExplicitSuspendDuringDisplayLoss)
{
  Check(Cycle::ExplicitDuringDisplayLoss);
}
