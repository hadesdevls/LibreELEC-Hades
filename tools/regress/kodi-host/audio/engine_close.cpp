// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Closing a stream while the display is lost: how long the one who frees it waits, and that the
// stream is freed when the display is back
#include "engine.h"

struct Close : EngineTest
{
  Close() { m_hdmi = true; }
};

TEST_F(Close, FreeingAStreamWhileTheDisplayIsLost)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  MakePcm(false);
  FeedPcm(300);
  m_ae->OnLostDisplay();
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
  const double start = NowMs();
  m_stream.reset(); // CActiveAE::FreeStream()
  const double took = NowMs() - start;
  printf("  freeing the stream took %.0f ms\n", took);
  EXPECT_LT(took, 200);
  EXPECT_EQ(0u, Logged("FreeStream - failed"));
  const size_t deleted = Logged("audio stream deleted");
  m_ae->OnResetDisplay();
  EXPECT_TRUE(WaitFor([&] { return Logged("audio stream deleted") > deleted; }, 3000));
  // and a new stream after it plays
  Device::Get().Clear();
  MakePcm(false);
  FeedPcm(300);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

// The same with the stream flushed while the display is lost, as the player flushes its audio as it closes a video
// (the end of native Dolby Vision tells the loss of the display before it): the engine is still suspended after the
// flush, and the stream is freed when the display is back. The flush reset the figures of the output, and with them
// the engine said that it was no longer suspended: the free waited its second, and failed.
TEST_F(Close, FreeingAFlushedStreamWhileTheDisplayIsLost)
{
  MakePcm(false);
  FeedPcm(300);
  m_ae->OnLostDisplay();
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
  m_stream->Flush();
  EXPECT_TRUE(m_ae->IsSuspended()) << "the engine says that it is not suspended after a flush";
  const size_t failed = Logged("FreeStream - failed");
  const double start = NowMs();
  m_stream.reset(); // CActiveAE::FreeStream()
  const double took = NowMs() - start;
  printf("  freeing the flushed stream took %.0f ms\n", took);
  EXPECT_LT(took, 200);
  EXPECT_EQ(failed, Logged("FreeStream - failed"));
  const size_t deleted = Logged("audio stream deleted");
  m_ae->OnResetDisplay();
  EXPECT_TRUE(WaitFor([&] { return Logged("audio stream deleted") > deleted; }, 3000));
  EXPECT_TRUE(WaitFor([&] { return !m_ae->IsSuspended(); }, 3000)) << "still suspended with the display back";
  Device::Get().Clear();
  MakePcm(false);
  FeedPcm(300);
  EXPECT_TRUE(WaitFor([&] { return Heard(); }, 2000));
}

// Not suspended: freed at once and answered, as before
TEST_F(Close, FreeingAStreamAsUsual)
{
  MakePcm(false);
  FeedPcm(200);
  const size_t deleted = Logged("audio stream deleted");
  const size_t later = Logged("the stream is freed when it is back"); // (the log is of the process)
  const double start = NowMs();
  m_stream.reset();
  EXPECT_LT(NowMs() - start, 200);
  EXPECT_TRUE(WaitFor([&] { return Logged("audio stream deleted") > deleted; }, 2000));
  EXPECT_EQ(later, Logged("the stream is freed when it is back"));
}

// The next song is given up while the one before it drains: the engine, which was to resume it then, does not touch it
TEST_F(Close, FreeingTheStreamThatWaitsForAnother)
{
  MakePcm(false);
  FeedPcm(300);
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = 48000;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  auto next = m_ae->MakeStream(f, AESTREAM_PAUSED, nullptr);
  ASSERT_TRUE(next);
  m_stream->RegisterSlave(next.get());
  m_stream->Drain(false);
  ASSERT_FALSE(m_stream->IsDrained());
  next.reset();
  EXPECT_TRUE(WaitFor([&] { return m_stream->IsDrained(); }, 2000));
}

// The engine ends while its output still holds sound of a stream that was closed before: the output's pool of buffers
// gives it back to the pool of that stream, which is there until then. It was the last of the two to go, and wrote to
// memory that was freed (the sanitizers say so; nothing else in the test can)
TEST(CloseEngine, EndsWithSoundOfAClosedStreamInTheOutput)
{
  struct Engine : ActiveAE::CActiveAE
  {
    Engine()
    {
      AEAudioFormat f;
      f.m_dataFormat = AE_FMT_FLOATP;
      f.m_sampleRate = 48000;
      f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
      f.m_frames = 4096;
      f.m_frameSize = sizeof(float);
      const auto pool = [&f](auto made)
      {
        EXPECT_TRUE(made->Create(200));
        return made;
      };
      const auto resampled = [&](auto& to, ActiveAE::CActiveAEBufferPool& from)
      {
        to = std::make_unique<ActiveAE::CActiveAEBufferPoolResample>(f, f, AE_QUALITY_MID);
        EXPECT_TRUE(to->Create(200, false, false));
        to->m_inputSamples.push_back(from.GetFreeBuffer());
        to->m_outputSamples.push_back(from.GetFreeBuffer());
      };
      // the pool of a closed stream (CActiveAE::DiscardStream()), and an output's that was put aside with its sound
      // (CActiveAE::Configure())
      auto input = pool(std::make_unique<ActiveAE::CActiveAEBufferPool>(f));
      std::unique_ptr<ActiveAE::CActiveAEBufferPoolResample> before;
      resampled(before, *input);
      resampled(m_sinkBuffers, *input);
      m_vizBuffersInput = pool(std::make_unique<ActiveAE::CActiveAEBufferPool>(f));
      resampled(m_vizBuffers, *m_vizBuffersInput);
      m_discardBufferPools.push_back(std::move(input));
      m_discardBufferPools.push_back(std::move(before));
    }
  };
  Engine().Shutdown();
}
