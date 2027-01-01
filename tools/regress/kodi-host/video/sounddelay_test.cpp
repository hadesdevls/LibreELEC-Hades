/*
 *  Copyright (C) 2026 Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  After a jump with the sound set later or sooner than the picture: where the clock starts, which sound is
 *  read, and that no picture is left out (SoundDelay.h, and the code of CVideoPlayer that sounddelay_gen.py
 *  cuts out of it).
 */

#include "cores/VideoPlayer/SoundDelay.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>

static int failures = 0, checks = 0;
static void Check(const std::string& what, bool ok)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
}
static bool Near(double a, double b) { return std::fabs(a - b) < 1.0; }

#define DVD_PLAYSPEED_PAUSE 0
#define DVD_PLAYSPEED_NORMAL 1000
#define LOGDEBUG 0
struct CLog
{
  template<typename... A> static void Log(A...) {}
};
struct IDVDStreamPlayer
{
  enum { SYNC_STARTING, SYNC_WAITSYNC, SYNC_INSYNC };
};
struct Stream
{
  int syncState = IDVDStreamPlayer::SYNC_WAITSYNC;
  double starttime = DVD_NOPTS_VALUE, cachetime = 0, cachetotal = 0, startpts = DVD_NOPTS_VALUE;
  int packets = 10;
};
struct Player
{
  struct { int delay = 0; int GetDelay() const { return delay; } } m_renderManager;
  struct Input { bool realtime = false; bool IsRealtime() const { return realtime; } };
  std::unique_ptr<Input> m_pInputStream = std::make_unique<Input>();
  struct Audio
  {
    std::optional<double> delay;
    int level = 50;
    std::optional<double> GetStartDelay() const { return delay; }
    int GetLevel() const { return level; }
  };
  std::unique_ptr<Audio> m_VideoPlayerAudio = std::make_unique<Audio>();
  Stream m_CurrentAudio, m_CurrentVideo;
  int m_playSpeed = DVD_PLAYSPEED_NORMAL;
  double m_messageQueueTimeSize = 8.0;
  double StartClock();
  void Flush(double pts, bool accurate, bool overCut);
};
#include "sounddelay_cut.h"

static constexpr double MS = 1000.0; // of the player's times
static constexpr double T = 600000.0 * MS;

// The first picture due with the clock: the pictures before it are left out. A picture is on the screen when
// the clock and the delay of the picture reach it (CRenderManager::PrepareNextRender(), without the display's
// own latency, which is the same for all)
static double LeftOut(double clock, double first, int delayMs)
{
  return std::max(0.0, clock - delayMs * MS - first);
}

int main()
{
  using namespace KODI::VIDEOPLAYER;
  Check("only a sound set later than the picture counts, in the unit of the clock",
        SoundLater(0) == 0.0 && SoundLater(200) == 0.0 && SoundLater(-200) == 200000.0);
  static_assert(PictureClock(DVD_NOPTS_VALUE, -200) == DVD_NOPTS_VALUE);
  static_assert(FirstSound(DVD_NOPTS_VALUE, -200, false) == DVD_NOPTS_VALUE);

  for (const int delay : {0, -25, -200, -1000, -10000, 25, 200, 10000})
  {
    const std::string at = " (delay of the picture " + std::to_string(delay) + " ms)";
    const double later = std::max(0, -delay) * MS;
    {
      // an accurate jump to T, from a keyframe two seconds before it
      Player p;
      p.m_renderManager.delay = delay;
      p.Flush(T, true, false);
      Check("the picture is read from the time asked for" + at, p.m_CurrentVideo.startpts == T);
      Check("the sound from what is heard with it" + at, Near(p.m_CurrentAudio.startpts, T - later));
      // both arrive: packets of 32 ms of sound, the first at or after the start
      p.m_CurrentVideo.starttime = T;
      p.m_CurrentAudio.starttime = std::ceil(p.m_CurrentAudio.startpts / (32 * MS)) * 32 * MS;
      const double clock = p.StartClock();
      Check("no picture is left out" + at, LeftOut(clock, T, delay) == 0.0);
      Check("the sound is not cut either: at most a packet of silence" + at,
            clock <= p.m_CurrentAudio.starttime && p.m_CurrentAudio.starttime - clock <= 32 * MS);
      Check("the first picture is not held for longer than the sound was set sooner" + at,
            Near(clock, T - later));
      // ... with the time that the audio device needs before its first sample
      p.m_VideoPlayerAudio->delay = 60 * MS;
      const double early = p.StartClock();
      Check("... with the start of the audio device in it" + at,
            LeftOut(early, T, delay) == 0.0 && early <= p.m_CurrentAudio.starttime - 28 * MS);
      // paused: the picture is put on the screen without looking at the clock, and it goes on from it
      p.m_playSpeed = DVD_PLAYSPEED_PAUSE;
      Check("paused, playing goes on from the picture on the screen" + at,
            LeftOut(p.StartClock(), T, delay) == 0.0 && Near(p.StartClock(), T - later));
    }
    {
      // the source has nothing before T: its sound starts with its picture
      Player p;
      p.m_renderManager.delay = delay;
      p.Flush(T, true, false);
      p.m_CurrentVideo.starttime = p.m_CurrentAudio.starttime = T;
      Check("a jump to where the source begins: no picture is left out" + at,
            LeftOut(p.StartClock(), T, delay) == 0.0 && Near(p.StartClock(), T - later));
      // the video alone
      p.m_CurrentAudio.starttime = DVD_NOPTS_VALUE;
      Check("... nor in a video without sound" + at, LeftOut(p.StartClock(), T, delay) == 0.0);
    }
    {
      // a jump that is not accurate takes what comes
      Player p;
      p.m_renderManager.delay = delay;
      p.Flush(T, false, false);
      Check("a jump that is not accurate asks for no time" + at,
            p.m_CurrentAudio.startpts == DVD_NOPTS_VALUE && p.m_CurrentVideo.startpts == DVD_NOPTS_VALUE);
      // the picture two seconds after the sound: the sound before it is not waited out
      p.m_CurrentAudio.starttime = T;
      p.m_CurrentVideo.starttime = T + 2000 * MS;
      const double clock = p.StartClock();
      Check("a picture that begins well after its sound is not left out" + at,
            LeftOut(clock, p.m_CurrentVideo.starttime, delay) == 0.0);
    }
    {
      Player p;
      p.m_renderManager.delay = delay;
      p.Flush(T, true, true);
      Check("over a cut, nothing of the cut is heard" + at, p.m_CurrentAudio.startpts == T);
      p.m_CurrentVideo.starttime = p.m_CurrentAudio.starttime = T;
      Check("... and no picture after it is left out" + at, LeftOut(p.StartClock(), T, delay) == 0.0);
    }
    {
      // live television: 400 ms behind the sound that has come
      Player p;
      p.m_renderManager.delay = delay;
      p.m_pInputStream->realtime = true;
      p.m_CurrentAudio.starttime = p.m_CurrentVideo.starttime = T;
      p.m_CurrentAudio.cachetotal = 100 * MS;
      Check("live: no picture is left out" + at, LeftOut(p.StartClock(), T, delay) == 0.0);
    }
  }
  {
    // with no delay set, the clock is the one of before, to the last bit
    for (const double video : {T, T + 100 * MS, T + 3000 * MS, T + 60000 * MS, T - 500 * MS})
    {
      Player p;
      p.m_CurrentAudio.starttime = T;
      p.m_CurrentAudio.cachetime = 40 * MS;
      p.m_CurrentVideo.starttime = video;
      p.m_CurrentVideo.cachetotal = 7 * MS;
      const double base = T - 40 * MS;
      const double most = base + 8.0 * 1000.0 * 50 / 100.0 * MS;
      const double before = video - 7 * MS < base ? video - 7 * MS
                            : video > T           ? std::min(video - 7 * MS, most)
                                                  : base;
      Check("without a delay nothing changes", p.StartClock() == before);
      p.m_renderManager.delay = 300;
      Check("... nor with the sound set sooner", p.StartClock() == before);
    }
  }
  std::printf("SOUND DELAY %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
