// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// light_seen_test.cpp: the light of a film as it has played (DoviL1Seen.h of the Kodi tree), the series that it
// makes and the image that DoviL1GraphDraw.cpp draws of it. Prints a line per failed check and PASSED or FAILED (n)
// last.
#include "cores/VideoPlayer/DVDDemuxers/DoviL1Seen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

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

// a height of the graph, in rows: of a PQ code, and as near as the row that it ends in
static long Rows(double pq, int height)
{
  return std::lround(pq / 4095.0 * height);
}
static void high(long got, long wanted, const char* what, long within = 1)
{
  if (std::abs(got - wanted) > within)
    is(got, wanted, what);
}

// half a second of film: 12 pictures, then the look that finds the film at `film`
static void Half(CL1Seen& seen, double film, int max, int avg, unsigned int seeks = 0, bool steady = true)
{
  for (int i = 0; i < 12; ++i)
    seen.Picture(max, avg);
  seen.Look(7, seeks, film, steady);
}

// What DoviL1GraphDraw.cpp draws, looked at
struct CGraph
{
  CGraph(const L1Series& series, double duration, int width, int height)
    : W(width), H(height), px(CL1Graph::Draw(series, duration, width, height))
  {
  }
  long At(int x, int y, int channel) const { return px[static_cast<size_t>((y * W + x) * 4 + channel)]; }
  long Alpha(int x, int y) const { return At(x, y, 3); }
  // how many rows the light of a column is high (the lines behind it are a fifth as strong), and those of its average
  long Light(int x) const
  {
    int rows = 0;
    while (rows < H && Alpha(x, H - 1 - rows) > 100)
      ++rows;
    return rows;
  }
  long Average(int x) const
  {
    int rows = 0;
    while (rows < H && At(x, H - 1 - rows, 2) - At(x, H - 1 - rows, 0) > 40)
      ++rows;
    return rows;
  }
  int W, H;
  std::vector<uint8_t> px;
};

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

  // the image: clear where nothing has played, the light of the film and the average below it where it has
  L1Series drawn = seen.Series();
  CL1Graph::Finish(drawn);
  is(drawn.peakPq, 4095, "the peak");
  const int W = 1200, H = 240;
  CGraph graph(drawn, 6000.0, W, H);
  is(graph.Light(0), H, "the brightest picture at the top");
  is(graph.Average(0) > 0, true, "the average light, filled");
  is(graph.Light(300), 0, "a part not played yet");
  is(graph.Alpha(300, 5), 0, "with no ground of its own");
  high(graph.Light(600), Rows(3000.0, H), "the part after the jump, at half of the film");
  is(graph.Light(602), 0, "and nothing after it");

  // a flash of one second in a dark film is as high as it is, and no column falls off a step
  L1Series flash;
  for (int i = 0; i < 6000; ++i)
    CL1Graph::Add(flash, i, i == 3000 ? 3500 : 1500, i < 3000 ? 700 : 1100);
  CGraph lit(flash, 6000.0, 2048, 264);
  high(lit.Light(1024), Rows(3500.0, 264), "a flash of a second is as high as it is");
  high(lit.Light(900), Rows(1500.0, 264), "and the film beside it as dark as it is");
  high(lit.Average(500), Rows(700.0, 264), "the average of the first half");
  high(lit.Average(1500), Rows(1100.0, 264), "and of the second");
  long step = 0;
  for (int x = 1; x < 2048; ++x)
    step = std::max(step, std::abs(lit.Light(x) - lit.Light(x - 1)));
  is(step < 30, true, "soft on both sides of the flash");

  // the pictures that never came stay out, up to the column where they begin
  L1Series part;
  for (int i = 0; i < 6000; ++i)
    if (i < 2000 || i >= 4000)
      CL1Graph::Add(part, i, 3000, 1500);
  CGraph gap(part, 6000.0, 600, 264);
  high(gap.Light(199), Rows(3000.0, 264), "whole up to where nothing came");
  is(gap.Light(200), 0, "nothing where nothing came");
  is(gap.Light(399), 0, "nor at its end");
  high(gap.Light(400), Rows(3000.0, 264), "and whole from there on");

  // a short film: the middle of each second is what that second was, and one goes into the next
  L1Series brief;
  for (int i = 0; i < 10; ++i)
    CL1Graph::Add(brief, i, i < 5 ? 1500 : 3500, 700);
  CGraph smooth(brief, 10.0, 1200, 264);
  high(smooth.Light(4 * 120 + 60), Rows(1500.0, 264), "the middle of a second");
  high(smooth.Light(5 * 120 + 60), Rows(3500.0, 264), "the middle of the next");
  high(smooth.Light(600), Rows(2500.0, 264), "and half way between them", 3);

  // another video, and none
  seen.Look(8, 2, 0.0, true);
  is(static_cast<long>(seen.Series().buckets.size()), 0, "another video begins again");
  Half(seen, 1.0, 3000, 3000, 2);
  seen.Look(0, 2, 0.0, true);
  is(static_cast<long>(seen.Series().frames), 0, "no video");

  std::printf(failed ? "FAILED (%d)\n" : "PASSED\n", failed);
  return failed ? 1 : 0;
}
