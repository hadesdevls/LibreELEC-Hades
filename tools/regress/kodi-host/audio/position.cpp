// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#include "Interface/TimingConstants.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <mutex>
#include <optional>

struct TestStream
{
  double seconds{0.25};
  unsigned int queries{0};
  void Resume() {}
  void Pause() {}
  void Flush() {}
  double GetCacheTime()
  {
    ++queries;
    return seconds;
  }
};

struct TestClock
{
  double now{1e9};
  double GetAbsoluteClock() const { return now; }
};

struct CLog
{
  static void Log(int, const char*) {}
};

constexpr int LOGDEBUG = 0;

struct CAudioSinkAE
{
  std::recursive_mutex m_critSection;
  TestStream stream;
  TestStream* m_pAudioStream{&stream};
  TestClock clock;
  TestClock* m_pClock{&clock};
  double m_timeOfPts{clock.now};
  double m_playingPts{2e9};
  double m_syncError{};
  unsigned int m_syncErrorTime{};
  bool m_bAbort{};
  bool m_bPaused{};
  std::optional<double> m_cachedToStart;
  void TellSyncError(bool) {}
  void Pause();
  void Resume();
  void Flush();
  double GetPlayingPts();
  double GetCacheTime();
};

#include "pts.inc"

int checks = 0;
int failed = 0;
void Check(bool ok, int line)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::fprintf(stderr, "Audio position check at line %d failed\n", line);
  }
}
#define CHECK(value) Check((value), __LINE__)

int main()
{
  for (double fps : {23.976, 24.0, 47.952, 48.0, 50.0, 60.0})
  {
    for (double seconds : {0.0, 0.001, 0.010, 0.020, 0.250})
    {
      CAudioSinkAE sink;
      sink.clock.now += 1e6 / fps;
      sink.stream.seconds = seconds;
      const double expected = 2e9 + std::min(1e6 / fps, seconds * 1e6);
      CHECK(std::abs(sink.GetPlayingPts() - expected) < 1e-5);
      CHECK(std::abs(sink.GetPlayingPts() - expected) < 1e-5);
    }
  }

  CAudioSinkAE sink;
  sink.clock.now += 20000;
  CHECK(sink.GetPlayingPts() == 2000020000.0);
  sink.clock.now -= 2000;
  CHECK(sink.GetPlayingPts() == 2000020000.0);
  sink.clock.now += 3000;
  CHECK(sink.GetPlayingPts() == 2000021000.0);
  for (double seconds : {-0.1, std::numeric_limits<double>::quiet_NaN(), 0.0})
  {
    sink.stream.seconds = seconds;
    sink.clock.now += 40000;
    CHECK(sink.GetPlayingPts() == 2000021000.0);
  }
  sink.stream.seconds = 0.5;
  sink.clock.now += 1000;
  CHECK(sink.GetPlayingPts() == 2000022000.0);

  // A timed packet may already be queued before the clock starts.
  sink.Pause();
  CHECK(sink.GetPlayingPts() == DVD_NOPTS_VALUE);
  sink.m_playingPts = 1000000.0;
  sink.m_timeOfPts = sink.clock.now;
  const auto before = sink.stream.queries;
  sink.clock.now += 8000000;
  CHECK(sink.GetPlayingPts() == DVD_NOPTS_VALUE);
  CHECK(sink.stream.queries == before);
  sink.clock.now += 4000000;
  sink.m_cachedToStart = 0.5;
  sink.Resume();
  // (the start that this belonged to is over)
  CHECK(!sink.m_cachedToStart);
  sink.clock.now += 10000;
  sink.Resume();
  sink.clock.now += 10000;
  CHECK(sink.GetPlayingPts() == 1020000.0);
  sink.m_cachedToStart = 0.5;
  sink.Flush();
  CHECK(!sink.m_cachedToStart);
  CHECK(sink.GetPlayingPts() == DVD_NOPTS_VALUE);
  sink.m_playingPts = 0.0;
  sink.m_timeOfPts = sink.clock.now;
  CHECK(sink.GetPlayingPts() == 0.0);
  sink.m_pAudioStream = nullptr;
  CHECK(sink.GetPlayingPts() == DVD_NOPTS_VALUE);

  std::printf("Audio position failures: %d/%d\n", failed, checks);
  return failed != 0;
}
