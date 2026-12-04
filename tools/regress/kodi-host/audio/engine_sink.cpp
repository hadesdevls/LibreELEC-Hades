// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The output closed or failing under a stream, and what the engine says of the sync of TrueHD
#include "engine.h"
using Sink = EngineTest;

namespace
{
AEAudioFormat Raw(CAEStreamInfo::DataType type, int channels)
{
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_sampleRate = 48000;
  for (int i = 0; i < channels; ++i)
    f.m_channelLayout += AE_CH_RAW;
  f.m_streamInfo.m_type = type;
  f.m_streamInfo.m_sampleRate = 48000;
  f.m_streamInfo.m_channels = channels;
  f.m_streamInfo.m_repeat = 1;
  return f;
}
} // namespace

class RawFeeder
{
public:
  RawFeeder(IAEStream* stream, size_t size, double ms, double pts) : m_stream(stream)
  {
    m_thread = std::thread(
        [=, this]()
        {
          std::vector<uint8_t> packet(size, 0x55);
          for (int i = 0; !m_stop; ++i)
          {
            TakeFlush();
            const uint8_t* planes[1] = {packet.data()};
            IAEStream::ExtData ext;
            ext.pts = pts + i * ms;
            unsigned done = 0;
            // (as the player: one thread at a time has the stream, CAudioSinkAE::m_critSection; an add that a flush
            // aborts gives up the rest of its packet, CAudioSinkAE::AddPackets())
            while (done < size && !m_stop && !m_abort)
            {
              std::unique_lock lock(m_mutex);
              done += m_stream->AddData(planes, done, size - done, &ext);
              lock.unlock();
              if (done < size && !m_abort)
                std::this_thread::sleep_for(1ms);
            }
            ++m_fed;
          }
        });
  }
  ~RawFeeder()
  {
    m_stop = true;
    m_thread.join();
  }
  // A flush as the player makes it (CVideoPlayerAudio::Flush()): a message to the thread that feeds the stream, and
  // the add under way aborted (CAudioSinkAE::AbortAddPackets()); that thread flushes the stream when it takes the
  // message (CAudioSinkAE::Flush(), under the lock that its adds take). Returns how long the stream's Flush() took.
  double FlushAsThePlayer()
  {
    std::unique_lock l(m_flushLock);
    m_flushAsked = true;
    m_abort = true;
    m_flushDone.wait(l, [this] { return !m_flushAsked; });
    return m_flushCallMs;
  }
  std::atomic<int> m_fed{0};
  std::mutex m_mutex;

private:
  void TakeFlush()
  {
    std::unique_lock l(m_flushLock);
    if (!m_flushAsked)
      return;
    m_abort = false;
    const double start = NowMs();
    {
      std::unique_lock lock(m_mutex);
      m_stream->Flush();
    }
    m_flushCallMs = NowMs() - start;
    m_flushAsked = false;
    m_flushDone.notify_all();
  }

  IAEStream* m_stream;
  std::atomic<bool> m_stop{false};
  std::atomic<bool> m_abort{false};
  std::mutex m_flushLock;
  std::condition_variable m_flushDone;
  bool m_flushAsked{false};
  double m_flushCallMs{0};
  std::thread m_thread;
};

// An output that fails while it plays TrueHD and does not open again at once: the sink answers (a
// flush does not wait), the engine knows that there is no output, and the sound is back when it opens
TEST_F(Sink, FailsAndOpensLater)
{
  AEAudioFormat f = Raw(CAEStreamInfo::STREAM_TYPE_TRUEHD, 8);
  m_stream = m_ae->MakeStream(f, 0, nullptr);
  ASSERT_TRUE(m_stream);
  {
    RawFeeder feeder(m_stream.get(), 61440, 20, 1000);
    ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
    Device::Get().failOpens = 3;
    Device::Get().failWrites = 5;
    const bool known = WaitFor([&] { return m_ae->HasNoSink(); }, 2500);
    EXPECT_TRUE(known) << "the engine does not know that the output is gone";
    std::this_thread::sleep_for(1500ms);
    Device::Get().Clear();
    EXPECT_TRUE(WaitFor([&] { return Heard(); }, 6000)) << "the sound is not back";
  }
  m_stream.reset();
  // every packet is back: the pools of the stream are let go
  std::this_thread::sleep_for(1500ms);
  m_ae->DeviceChange();
  std::this_thread::sleep_for(500ms);
  printf("  pools let go: %zu\n", Logged("buffer pool deleted"));
}

// the same with the sink asleep: a flush while there is no output. The flush is made as the player makes it, by the
// thread that feeds the stream (when this test's own thread took the player's lock, it could lose it to
// the feeder's next add, up to 200 ms each with no output, a wait that the player does not have; under
// ThreadSanitizer it made 300 to 700 ms with the engine answering in under 15 ms)
TEST_F(Sink, FlushWithoutAnOutput)
{
  AEAudioFormat f = Raw(CAEStreamInfo::STREAM_TYPE_TRUEHD, 8);
  m_stream = m_ae->MakeStream(f, 0, nullptr);
  ASSERT_TRUE(m_stream);
  double longest = 0, longestCall = 0;
  {
    RawFeeder feeder(m_stream.get(), 61440, 20, 1000);
    ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
    Device::Get().failOpens = 1000;
    Device::Get().failWrites = 5;
    std::this_thread::sleep_for(150ms);
    for (int i = 0; i < 12; ++i)
    {
      const double start = NowMs();
      longestCall = std::max(longestCall, feeder.FlushAsThePlayer());
      longest = std::max(longest, NowMs() - start);
      std::this_thread::sleep_for(100ms);
    }
    Device::Get().failOpens = 0;
  }
  printf("  the longest answer took %.0f ms (the stream's Flush() at most %.0f ms of it)\n", longest, longestCall);
  EXPECT_LT(longest, 250);
}

// An output that the sink closed under a paused stream (the pause longer than the time the output is kept alive: with
// "Off", 10 s after the stream stops, S_TOP_CONFIGURED_IDLE) is opened again by its name in the list of outputs, not
// by the one the driver gave back as it opened it: ALSA adds its parameters to that one (",AES0=...,AES3=..."), and
// opened by it they were added again, once more at each long pause, and the friendly name looked up by it was "Device
// not found"
TEST_F(Sink, OpenedAgainByItsListedName)
{
  TearDown();
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
  SetUp();
  Device& d = Device::Get();
  d.renames = true;
  AEAudioFormat f = Raw(CAEStreamInfo::STREAM_TYPE_TRUEHD, 8);
  m_stream = m_ae->MakeStream(f, 0, nullptr);
  ASSERT_TRUE(m_stream);
  const auto isOpen = [&d]
  {
    std::lock_guard<std::mutex> l(d.lock);
    return d.open;
  };
  const auto opens = [&d]
  {
    std::lock_guard<std::mutex> l(d.lock);
    return d.opens;
  };
  {
    RawFeeder feeder(m_stream.get(), 61440, 20, 1000);
    ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
    m_stream->Pause();
    ASSERT_TRUE(WaitFor([&] { return !isOpen(); }, 13000)) << "the output was not closed in the pause";
    const int before = opens();
    m_stream->Resume();
    ASSERT_TRUE(WaitFor([&] { return isOpen() && opens() > before; }, 3000)) << "not opened again";
  }
  std::vector<std::string> asked;
  {
    std::lock_guard<std::mutex> l(d.lock);
    asked = d.asked;
  }
  printf("  %zu opens:", asked.size());
  for (const std::string& name : asked)
    printf(" \"%s\"", name.c_str());
  printf("\n");
  EXPECT_GE(asked.size(), 2u);
  for (const std::string& name : asked)
    EXPECT_EQ("dev", name) << "an open asked for a name that is not in the list of outputs";
  EXPECT_EQ(0u, Logged("Device not found"));
}

// The engine asks whether the device open is still listed when the number of devices changes: by its name in the list
// it is, and the output is left open (by the name that the driver gave back it never was, and every change closed and
// opened it). The engine is told the device as the output is configured: a change of device configures it again with
// the driver that gives back another name.
TEST_F(Sink, ADeviceCountChangeLeavesTheListedOutputOpen)
{
  Device& d = Device::Get();
  d.renames = true;
  MakePcm(false);
  FeedPcm(300);
  ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2000));
  const auto opens = [&d]
  {
    std::lock_guard<std::mutex> l(d.lock);
    return d.opens;
  };
  const int first = opens();
  m_ae->DeviceChange();
  ASSERT_TRUE(WaitFor([&] { FeedPcm(20); return opens() > first; }, 3000)) << "not configured again";
  FeedPcm(300);
  const int before = opens();
  const size_t reopened = Logged("initialize sink");
  m_ae->DeviceCountChange("FAKE");
  FeedPcm(800);
  int after;
  {
    std::lock_guard<std::mutex> l(d.lock);
    after = d.opens;
  }
  printf("  opens: %d before the change, %d after it\n", before, after);
  EXPECT_EQ(before, after) << "the output was closed and opened again";
  EXPECT_EQ(reopened, Logged("initialize sink"));
}

// the error of the sync that the engine tells is the one that there is, TrueHD or not
TEST_F(Sink, SyncErrorIsTheRealOne)
{
  for (const bool trueHD : {false, true})
  {
    AEAudioFormat f = trueHD ? Raw(CAEStreamInfo::STREAM_TYPE_TRUEHD, 8) : Raw(CAEStreamInfo::STREAM_TYPE_AC3, 2);
    FakeClock clock;
    clock.Set(1000, false);
    m_stream = m_ae->MakeStream(f, AESTREAM_PAUSED, &clock);
    ASSERT_TRUE(m_stream);
    {
      RawFeeder feeder(m_stream.get(), trueHD ? 61440 : 2560, trueHD ? 20 : 32, 1200);
      std::this_thread::sleep_for(500ms);
      clock.Run(true);
      m_stream->Resume();
      ASSERT_TRUE(WaitFor([&] { return m_stream->GetSyncInfo().state == CAESyncInfo::SYNC_INSYNC; }, 4000));
      std::this_thread::sleep_for(1500ms);
      const double before = m_stream->GetSyncInfo().error;
      clock.Set(clock.GetClock() - 60, true);
      std::this_thread::sleep_for(2600ms);
      const double after = m_stream->GetSyncInfo().error;
      printf("  %s: %.1f ms, and %.1f ms with the clock moved by 60\n", trueHD ? "TrueHD" : "AC-3", before, after);
      EXPECT_NEAR(60, after - before, 8);
    }
    m_stream->Flush();
    m_stream.reset();
  }
}
