// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: the wait for the last pictures of a file at its end (xbmc/cores/VideoPlayer/EofPresentation.h,
// CVideoPlayer::OnExit()): while pictures are queued, for a file that played to its end and has video, bounded. And the
// last moments of a file (CLastMoments), at the turns of the loop of the player: a request is taken until its end. And
// the start of the clock after a jump to them (CLastStart), with less sound left than a start needs.
#include "EofPresentation.h"

#include <cstdio>
#include <functional>

using namespace KODI::VIDEOPLAYER::EOF_PRESENTATION;
using std::chrono::milliseconds;

namespace
{
int g_checks = 0, g_failures = 0;
void Check(bool ok, const char* what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what);
  }
}

// A file of 10 s, and what the loop finds at each turn, 20 ms apart, from when nothing is left to read
struct Film
{
  double clock{9700}, end{10000}; // ms
  double pictures{10040}; // until when the render manager has pictures that are not shown
  bool inSync{true}, paused{false}, stands{false}, knownEnd{true};
};
// how long the loop goes on, at most so many ms; event: at each turn, what the viewer does
int Loop(Film& f, CLastMoments& last, int most, const std::function<void(int, Film&)>& event = {})
{
  std::chrono::steady_clock::time_point time{std::chrono::hours{5}};
  static int day = 0;
  time += std::chrono::hours{24} * ++day;
  for (int ms = 0;; ms += 20, time += milliseconds{20})
  {
    if (event)
      event(ms, f);
    if (ms >= most ||
        !last.Last({.inSync = f.inSync, .paused = f.paused, .clock = f.clock * 1000,
                    .end = f.knownEnd ? f.end * 1000 : DVD_NOPTS_VALUE, .queued = f.clock < f.pictures ? 2 : 0},
                   time))
      return ms;
    if (!f.paused && !f.stands)
      f.clock += 20;
  }
}
int Loop(Film f, const std::function<void(int, Film&)>& event = {})
{
  CLastMoments last;
  return Loop(f, last, 30000, event);
}

void LastMoments()
{
  Check(Loop({}) == 340, "the loop goes on until the last picture is shown");
  Check(Loop({.pictures = 0}) == 300, "... or the last sound is heard");
  Check(Loop({.pictures = 9900, .knownEnd = false}) == 200, "a file whose times are not known: its pictures");
  Check(Loop({.clock = 10041}) == 0, "nothing left: it ends at once");
  Check(Loop({.inSync = false}) == 0, "streams that never came to play: it ends at once, as before");
  const int stuck = Loop({.stands = true});
  Check(stuck == 2000, "a clock that stands still does not hold the end up");
  Check(Loop({.end = 99000}) == 2000, "nor a time that is far ahead");
  // a pause in the last moments: as long as the viewer wants, and then the rest
  bool resumed = false;
  const int paused = Loop({},
                          [&](int ms, Film& f)
                          {
                            if (ms == 100)
                              f.paused = true;
                            if (ms == 20100)
                              f.paused = false, resumed = f.clock == 9800;
                          });
  Check(resumed && paused == 20340, "a pause keeps the file open where it is, and the rest plays after it");
  Check(Loop({}, [](int ms, Film& f) { f.paused = f.paused || ms == 300; }) == 30000, "... for ever");
  Check(Loop({}, [](int ms, Film& f) { f.paused = f.paused || ms == 340; }) == 30000, "... at the very last picture too");
  Check(Loop({.stands = true}, [](int ms, Film& f) { f.paused = ms < 5000; }) == 7000, "and its time does not count");
  // what it waited counts for the wait of OnExit(), and starts again after a seek
  CLastMoments last;
  Film f{.stands = true};
  Loop(f, last, 30000);
  Check(last.Waited() == MAX_WAIT && !Waits(true, true, 2, last.Waited()), "OnExit() does not wait again");
  last.Reset();
  Film back{};
  Check(last.Waited() == milliseconds{0} && Loop(back, last, 30000) == 340, "after a seek the end is waited for again");
}

// The start after a jump: the sound is ready with 300 ms of it, the video with its first picture. When the clock
// starts, in ms from when nothing is left to read, or -1: never. until: how long each has something left to take.
struct Left
{
  int sound{400}, soundUntil{0}, pictures{5}, picturesUntil{0};
  bool ended{true};
  int readAgainAt{-1};
};
int Start(const Left& l)
{
  using Stream = CLastStart::Stream;
  const auto time = std::chrono::steady_clock::time_point{std::chrono::hours{7}};
  CLastStart last;
  if (l.ended)
    last.Ended();
  for (int ms = 0; ms < 20000; ms += 10)
  {
    if (ms == l.readAgainAt)
      last.Reset();
    const bool sound = l.sound >= 300 && ms >= l.soundUntil, picture = l.pictures > 0 && ms >= l.picturesUntil;
    if (!sound && !picture)
      continue; // (nothing waits: the loop ends)
    const auto at = time + milliseconds{ms};
    if ((sound || last.Without(Stream::AUDIO, true, ms < l.soundUntil, at)) &&
        (picture || last.Without(Stream::VIDEO, true, ms < l.picturesUntil, at)))
      return ms;
  }
  return -1;
}

void LastStart()
{
  const int grace = static_cast<int>(CLastStart::GRACE.count());
  Check(Start({}) == 0, "both are ready: it starts at once");
  Check(Start({.sound = 250}) == grace, "250 ms of sound are left: the picture does not wait for more of it");
  Check(Start({.sound = 0}) == grace, "none is left, as where the sound of a film is shorter");
  Check(Start({.pictures = 0}) == grace, "nor does the sound wait for a picture that is not there");
  Check(Start({.sound = 250, .soundUntil = 900}) == 900 + grace, "but while it still takes what was read, it does");
  Check(Start({.pictures = 0, .picturesUntil = 1500}) == 1500 + grace, "... a decoder that is slow to give its last one too");
  Check(Start({.sound = 400, .soundUntil = 1200}) == 1200, "one that comes to be ready is not left out");
  Check(Start({.pictures = 5, .picturesUntil = 1200}) == 1200, "... nor the picture");
  Check(Start({.sound = 250, .ended = false}) == -1, "in the middle of a film more is read: it is waited for, as ever");
  Check(Start({.sound = 250, .readAgainAt = 100}) == -1, "... and after a jump back from the end");
  Check(grace >= 100 && grace <= 300, "the wait is not noticed, and is longer than a frame takes to decode");
  CLastStart last;
  last.Ended();
  const std::chrono::steady_clock::time_point time{std::chrono::hours{9}};
  const bool first = last.Without(CLastStart::Stream::AUDIO, true, false, time);
  Check(!first && !last.Without(CLastStart::Stream::AUDIO, false, false, time + milliseconds{150}) &&
            !last.Without(CLastStart::Stream::AUDIO, true, false, time + milliseconds{300}) &&
            !last.Without(CLastStart::Stream::VIDEO, true, false, time + milliseconds{500}) &&
            last.Without(CLastStart::Stream::AUDIO, true, false, time + milliseconds{500}),
        "each stream has its own time, from when it had nothing");
}
} // namespace

int main()
{
  LastMoments();
  LastStart();
  Check(Waits(true, true, 3, milliseconds{0}), "the end of the file, 3 pictures queued: it waits");
  Check(Waits(true, true, 1, milliseconds{1999}), "... still, just under the bound");
  Check(!Waits(true, true, 1, milliseconds{2000}), "... not past the bound (a render loop that does not present)");
  Check(!Waits(true, true, 0, milliseconds{0}), "nothing queued: no wait");
  Check(!Waits(false, true, 3, milliseconds{0}), "a stop, an error or another file: no wait");
  Check(!Waits(true, false, 3, milliseconds{0}), "no video stream: no wait");
  Check(MAX_WAIT <= milliseconds{2000} && STEP <= milliseconds{20},
        "the bound and the step stay short (the end of playback is not held up)");
  std::printf("EOF-PRESENTATION %d checks, %d failed\n", g_checks, g_failures);
  if (!g_failures)
    std::printf("ALL PASSED\n");
  return g_failures ? 1 : 0;
}
