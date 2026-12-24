// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// light_seen_test.cpp: the light of a film as it has played (DoviL1Seen.h of the Kodi tree), the series that it
// makes and the image that DoviL1GraphDraw.cpp draws of it. Prints a line per failed check and PASSED or FAILED (n)
// last.
#include "cores/VideoPlayer/DVDDemuxers/DoviL1Seen.h"

#include <cstdio>
#include <string>

using namespace KODI::DOVI;

static int failed = 0;
static void is(long got, long wanted, const char* what)
{
  if (got != wanted)
  {
    std::printf("FAIL: %s: %ld, not %ld\n", what, got, wanted);
    ++failed;
  }
}

// half a second of film: 12 pictures, then the look that finds the film at `film`
static void Half(CL1Seen& seen, double film, int max, int avg, unsigned int seeks = 0, bool steady = true)
{
  for (int i = 0; i < 12; ++i)
    seen.Picture(max, avg);
  seen.Look(7, seeks, film, steady);
}

int main()
{
  CL1Seen seen;
  // the first look of a video only begins it: what came before is not of a known moment
  Half(seen, 0.0, 4000, 4000);
  is(static_cast<long>(seen.Series().buckets.size()), 0, "before the first look");
  is(seen.TakeNew(), false, "nothing new before the first look");

  for (int i = 1; i <= 20; ++i)
    Half(seen, i * 0.5, 2000 + i, 1000);
  const auto& s = seen.Series();
  is(static_cast<long>(s.buckets.size()), 10, "ten seconds of film");
  is(s.buckets[0].count, 24, "the pictures of a second");
  is(s.buckets[0].maxPq, 2002, "its brightest picture");
  is(s.buckets[9].maxPq, 2020, "the brightest picture of the last second");
  is(s.buckets[0].AvgPq(), 1000, "its average light");
  is(static_cast<long>(s.frames), 240, "every picture counted");
  is(seen.TakeNew(), true, "something new");
  is(seen.TakeNew(), false, "said once");

  // paused, or on its way: pictures shown again are not the film's
  Half(seen, 10.0, 4095, 4095, 0, false);
  is(static_cast<long>(seen.Series().frames), 240, "a pause adds nothing");
  is(seen.TakeNew(), false, "and is nothing new");
  Half(seen, 3000.0, 4095, 4095, 1);
  is(static_cast<long>(seen.Series().buckets.size()), 10, "what was on its way at a jump is left out");

  // after the jump: the place where it plays now, and the gap stays empty
  Half(seen, 3000.5, 3000, 500, 1);
  is(static_cast<long>(seen.Series().buckets.size()), 3001, "the place after a jump");
  is(seen.Series().buckets[1500].count, 0, "the gap has no pictures");
  is(seen.Series().buckets[3000].maxPq, 3000, "the light after a jump");

  // a second seen again is not counted twice, and keeps its brightest picture
  Half(seen, 0.2, 100, 100, 2);
  Half(seen, 0.5, 1500, 400, 2);
  Half(seen, 1.0, 1500, 400, 2);
  is(seen.Series().buckets[0].count, 24, "a second seen again");
  is(seen.Series().buckets[0].AvgPq(), 400, "with its average of now");
  is(seen.Series().buckets[0].maxPq, 2002, "and the brightest that it had");
  is(static_cast<long>(seen.Series().frames), 240 + 12, "and the pictures of the film as they are");

  // codes that are none, or too high
  seen.Picture(-1, -1);
  seen.Look(7, 2, 1.5, true);
  is(seen.Series().buckets[1].maxPq, 2004, "a picture without level 1");
  seen.Picture(9999, 9999);
  seen.Look(7, 2, 1.6, true);
  is(seen.Series().buckets[1].maxPq, 4095, "a code past 12 bits");
  // a live stream whose clock is not a film's (that of a day of the year has 1.7e9 seconds, for which nothing here has the
  // memory where they are taken: these eleven days are as much of none)
  Half(seen, 1.0e6, 3000, 3000, 2);
  is(static_cast<long>(seen.Series().buckets.size()), 3001, "a clock that is not a film's");

  // the image: dark where nothing has played, the line of the brightest and the light under it where it has
  L1Series drawn = seen.Series();
  CL1Graph::Finish(drawn);
  is(drawn.peakPq, 4095, "the peak");
  const int W = 1200, H = 240;
  const auto px = CL1Graph::Draw(drawn, 6000.0, W, H);
  const auto red = [&px](int x, int y) { return static_cast<long>(px[(y * W + x) * 4 + 2]); };
  is(red(0, 0), 255, "the brightest picture at the top");
  is(red(1, H - 1), 142, "the average light, filled");
  is(red(300, H - 1), 0, "a part not played yet");
  is(red(600, H - 1), 142, "the part after the jump, at half of the film");

  // another video, and none
  seen.Look(8, 2, 0.0, true);
  is(static_cast<long>(seen.Series().buckets.size()), 0, "another video begins again");
  Half(seen, 1.0, 3000, 3000, 2);
  seen.Look(0, 2, 0.0, true);
  is(static_cast<long>(seen.Series().frames), 0, "no video");

  std::printf(failed ? "FAILED (%d)\n" : "PASSED\n", failed);
  return failed ? 1 : 0;
}
