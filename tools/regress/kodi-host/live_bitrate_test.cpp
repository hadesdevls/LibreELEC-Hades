/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// Hades 1.3 (point 98): the bitrate "now" of the player information after a pause, a seek and a wait
// (cores/VideoPlayer/LiveBitrateGap.h), with Kodi's own BitstreamStats.cpp on a clock of the test's.
// -DOLD_RULE: the window is never started again (Kodi as it was): the checks after a gap must fail.

#include "cores/VideoPlayer/LiveBitrateGap.h"
#include "utils/BitstreamStats.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>

using KODI::VIDEOPLAYER::CLiveBitrateGap;

namespace
{
int64_t g_nowNs = 1'000'000'000;
int g_fail = 0;
void Check(bool ok, const char* what, double got)
{
  std::printf("%s %s (%.2f Mb/s)\n", ok ? "ok  " : "FAIL", what, got / 1e6);
  if (!ok)
    ++g_fail;
}
} // namespace

int64_t CurrentHostCounter(void)
{
  return g_nowNs;
}
int64_t CurrentHostFrequency(void)
{
  return 1'000'000'000;
}

namespace
{
struct Stream
{
  BitstreamStats stats{};
  CLiveBitrateGap gap;
  double periodS;
  unsigned bytes;
  double lowest = 1e18; // the lowest value shown since Watch()
  void Watch() { lowest = 1e18; }
  explicit Stream(double fps, double bitsPerS) : periodS(1.0 / fps), bytes(unsigned(bitsPerS / fps / 8))
  {
    stats.Start();
  }
  // a packet handed to the decoder, as CVideoPlayerVideo::Process() counts it
  void Packet()
  {
    const auto now = CLiveBitrateGap::Clock::time_point(std::chrono::nanoseconds(g_nowNs));
#ifndef OLD_RULE
    if (gap.Restart(now, periodS))
      stats.Start();
#else
    (void)now;
#endif
    stats.AddSampleBytes(bytes);
    lowest = std::fmin(lowest, stats.GetBitrate());
  }
  void Play(double seconds)
  {
    const int n = int(std::lround(seconds / periodS));
    for (int i = 0; i < n; ++i)
    {
      Packet();
      g_nowNs += int64_t(periodS * 1e9);
    }
  }
};
void Wait(double seconds)
{
  g_nowNs += int64_t(seconds * 1e9);
}
bool Near(double v, double want)
{
  return std::fabs(v - want) <= 0.1 * want;
}
} // namespace

int main()
{
  // a film at 24 Mb/s and 23.976 pictures a second
  Stream film(23.976, 24e6);
  film.Play(10);
  Check(Near(film.stats.GetBitrate(), 24e6), "playing: the stream's bitrate", film.stats.GetBitrate());

  // a pause of a minute: the value before it stays while nothing comes, then the stream's own
  Wait(60);
  film.Watch();
  film.Play(0.5);
  Check(Near(film.stats.GetBitrate(), 24e6), "half a second after a pause of a minute: the value before it",
        film.stats.GetBitrate());
  film.Play(2.5);
  Check(Near(film.stats.GetBitrate(), 24e6), "three seconds after it: the stream's bitrate",
        film.stats.GetBitrate());
  Check(Near(film.lowest, 24e6), "in those three seconds: never less than the stream's", film.lowest);

  // a seek that took 1.5 s to bring data
  film.Play(5);
  Wait(1.5);
  film.Watch();
  film.Play(3);
  Check(Near(film.lowest, 24e6), "in the three seconds after a seek of 1.5 s: never less than the stream's",
        film.lowest);

  // a stream of a picture a second (a slideshow, a still menu) is never cut up
  Stream slow(1.0, 2e6);
  slow.Play(12);
  Check(Near(slow.stats.GetBitrate(), 2e6), "a picture a second: its bitrate is measured",
        slow.stats.GetBitrate());

  // a gap shorter than a second inside a window is counted as before (at most a third of it)
  Stream gappy(23.976, 24e6);
  gappy.Play(10);
  Wait(0.4);
  gappy.Play(3);
  Check(gappy.stats.GetBitrate() > 0.8 * 24e6, "a gap of 0.4 s: counted, as before", gappy.stats.GetBitrate());

  std::printf(g_fail ? "FAILED %d\n" : "PASSED\n", g_fail);
  return g_fail ? 1 : 0;
}
