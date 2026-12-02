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
