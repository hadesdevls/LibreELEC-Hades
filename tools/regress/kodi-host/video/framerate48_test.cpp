// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// framerate48_test: 48 and 48/1.001 images a second (films of high frame rate) are common rates, as 24, 25, 30, 50
// and 60 are, in the code of Kodi as it is (framerate_pieces.h; PTSTracker.cpp compiled with it):
// - NormalizeFrameduration() takes a duration within 20 us of 1/48 s or 1.001/48 s for it, the nearer of the two,
//   and the rates that it had are as they were (the nearer of two common rates wins, as for 60 and 59.94);
// - the timestamps of a 48 or 47.952 fps stream give the tracker its frame duration, and its shortest and longest
//   ones (which it keeps only for a common rate, for the detection of a variable rate);
// - SnapMsQuantisedFrameRate(): a Matroska rate of 1000/21 (a duration of 21 ms, whole milliseconds) is 48 or
//   48/1.001 where the timestamps say so, and nothing else.
#include "cores/VideoPlayer/PTSTracker.h"
#include "framerate_pieces.h"

#include <cstdio>
#include <string>

namespace
{
int g_failed = 0;
int g_checks = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

void Normal(double duration, double want, bool wantMatch, const char* what)
{
  bool match = !wantMatch;
  const double got = CDVDCodecUtils::NormalizeFrameduration(duration, &match);
  char line[200];
  std::snprintf(line, sizeof(line), "%s: %.3f us gives %.3f (%s), wanted %.3f (%s)", what, duration, got,
                match ? "a common rate" : "none", want, wantMatch ? "a common rate" : "none");
  Check(std::fabs(got - want) < 1e-6 && match == wantMatch, line);
}

void Tracked(double fps, const char* what)
{
  CPtsTracker tracker;
  const double duration = DVD_TIME_BASE / fps;
  for (int i = 0; i < 400; ++i)
    tracker.Add(1e6 + i * duration);
  const double d = tracker.GetFrameDuration();
  char line[240];
  std::snprintf(line, sizeof(line), "%s: the tracker's frame duration %.3f us, shortest %.3f, longest %.3f; wanted %.3f",
                what, d, tracker.GetMinFrameDuration(), tracker.GetMaxFrameDuration(), duration);
  Check(std::fabs(d - duration) < 1e-6 && std::fabs(tracker.GetMinFrameDuration() - duration) < 1e-6 &&
            std::fabs(tracker.GetMaxFrameDuration() - duration) < 1e-6,
        line);
}

void Snap(int rate, int scale, double hint, bool want, int wantRate, int wantScale)
{
  int r = rate;
  int s = scale;
  const bool got = CDVDDemuxUtils::SnapMsQuantisedFrameRate(r, s, hint);
  char line[200];
  std::snprintf(line, sizeof(line), "%d/%d with %.3f fps seen: %s %d/%d, wanted %s %d/%d", rate, scale, hint,
                got ? "snapped to" : "left", r, s, want ? "snapped to" : "left", wantRate, wantScale);
  Check(got == want && r == wantRate && s == wantScale, line);
}
} // namespace

int main()
{
  const double d48 = DVD_TIME_BASE / 48.0;
  const double d47 = DVD_TIME_BASE * 1.001 / 48.0;
  Normal(d48, d48, true, "48 fps");
  Normal(d48 + 8, d48, true, "48 fps, 8 us long");
  Normal(d48 - 8, d48, true, "48 fps, 8 us short");
  Normal(d47, d47, true, "47.952 fps");
  Normal(d47 + 8, d47, true, "47.952 fps, 8 us long");
  Normal(d48 + 9, d48, true, "between the two, nearer 48");
  Normal(d47 - 9, d47, true, "between the two, nearer 47.952");
  Normal(d48 - 25, d48 - 25, false, "25 us off 48: no common rate");
  Normal(DVD_TIME_BASE / 47.619, DVD_TIME_BASE / 47.619, false, "1000/21 fps: no common rate");
  // the rates it had
  for (const double fps : {24000.0 / 1001, 24.0, 25.0, 30000.0 / 1001, 30.0, 50.0, 60000.0 / 1001, 60.0})
    Normal(DVD_TIME_BASE / fps + 5, DVD_TIME_BASE / fps, true, "a rate it had");
  Normal(DVD_TIME_BASE / 100.0, DVD_TIME_BASE / 100.0, false, "100 fps, as before");

  Tracked(48.0, "48 fps");
  Tracked(48000.0 / 1001, "47.952 fps");
  Tracked(24.0, "24 fps, as before");

  Snap(1000, 21, 48.0, true, 48, 1);
  Snap(1000, 21, 47.952, true, 48000, 1001);
  Snap(1000, 21, 47.619, false, 1000, 21);
  Snap(48, 1, 48.0, false, 48, 1);
  Snap(1000, 42, 23.976, true, 24000, 1001);
  Snap(1000, 42, 24.0, true, 24, 1);

  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  if (g_failed)
    return 1;
  std::printf("FRAMERATE48 PASSED\n");
  return 0;
}
