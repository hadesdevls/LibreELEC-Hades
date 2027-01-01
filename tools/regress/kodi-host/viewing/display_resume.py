#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Compile the display callbacks and the branch in PlayLoop together. Deliver a
# reset at the wait boundary without relying on the speed of the build host.
# And the wait for a sound that is started again (WaitForSound(), 3.1), which
# shares them, on a clock of the test.
from pathlib import Path
import sys

folder = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer'
source = (folder / 'VideoPlayer.cpp').read_text(encoding='utf-8')
header = (folder / 'VideoPlayer.h').read_text(encoding='utf-8')


def section(text, start, end):
    pos = text.index(start)
    return text[pos:text.index(end, pos)]


ready = section(header, '  CEvent m_displayReady', '\n')
callbacks = section(source, 'void CVideoPlayer::OnLostDisplay()', 'void CVideoPlayer::AttachPlayedVideo(')
loop = section(source, 'void CVideoPlayer::PlayLoop()', '    CheckAutoSceneSkip();')
branch = section(loop, '    if (m_displayLost)', '\n    // check if in an edit')
away = section(header, '  std::atomic<bool> m_soundAway', '  // Reset on loss')
assert callbacks.count('std::chrono::steady_clock::now()') == 2
callbacks = callbacks.replace('std::chrono::steady_clock::now()', 'g_now')
opened = source.count('std::make_shared<CDVDMsgBool>(CDVDMsg::GENERAL_PAUSE,\n'
                      '                                                        m_displayLost || m_soundAway)')

print(r'''
#include "threads/Event.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <optional>

using namespace std::chrono_literals;
constexpr int LOGINFO = 1;
struct CLog { template<typename... T> static void Log(int, const char*, T...) {} };
constexpr double DVD_NOPTS_VALUE = -1.0;
std::chrono::steady_clock::time_point g_now{std::chrono::hours(1)};

struct IAE
{
  static constexpr std::chrono::milliseconds START_AGAIN_OFF{1000};
  bool suspended{false};
  bool IsSuspended() const { return suspended; }
} g_ae;
struct CServiceBroker { static IAE* GetActiveAE() { return &g_ae; } };

struct CDVDMsg
{
  enum Type { GENERAL_PAUSE, PLAYER_DISPLAY_RESET };
  explicit CDVDMsg(Type t) : type(t) {}
  Type type;
  bool pause{false};
};

struct CDVDMsgBool : CDVDMsg
{
  CDVDMsgBool(Type t, bool p) : CDVDMsg(t) { pause = p; }
};

struct Stream
{
  bool open{false};
  bool paused{false};
  int changes{0};
  int resets{0};
  bool IsInited() const { return open; }
  void SendMessage(std::shared_ptr<CDVDMsg> message, int)
  {
    if (message->type == CDVDMsg::GENERAL_PAUSE)
    {
      paused = message->pause;
      ++changes;
    }
    else
      ++resets;
  }
};

struct MediaClock
{
  bool paused{false};
  double back{0.0};
  int turns{0}; //!< how often it was stopped or let go, where that was new
  void Pause(bool value) { turns += value != paused; paused = value; }
  double GetClock() const { return 1000.0; }
  void Advance(double by) { back -= paused ? by : 1e9; }
};

struct RenderManager
{
  std::optional<double> AlignClock(double, double pts, bool anew) { return anew && pts == 5.0 ? std::optional(700.0) : std::nullopt; }
};

struct CThread
{
  int sleeps{0};
  void Sleep(std::chrono::milliseconds) { ++sleeps; }
};

struct CVideoPlayer : CThread
{
  std::atomic<bool> m_displayLost{false};
  CCriticalSection m_displayLostSection;
''')
print(away)
print(ready)
print(r'''
  double m_alignedPts{DVD_NOPTS_VALUE};
  RenderManager m_renderManager;
  void WaitForSound();
  int flushed{0};
  Stream audio, video;
  Stream* m_VideoPlayerAudio{&audio};
  Stream* m_VideoPlayerVideo{&video};
  MediaClock m_clock;
  void FlushRenderer() { ++flushed; }
  void OnLostDisplay();
  void OnResetDisplay();
  enum Return { ABSENT, BACK, LOST_AGAIN };
  Return action{ABSENT};
  int waits{0};
  bool signaled{false};
  bool bounded{true};
  bool resumed{false};

  void AbortableWait(CEvent& event, std::chrono::milliseconds limit)
  {
    ++waits;
    bounded &= limit == 50ms;
    if (action != ABSENT)
      OnResetDisplay();
    if (action == LOST_AGAIN)
      OnLostDisplay();
    signaled = event.Wait(0ms);
  }

  bool Step(Return next)
  {
    action = next;
    std::optional<int> emptySince{1};
    do
    {
''')
print(branch)
print(r'''
      resumed = true;
    } while (false);
    return emptySince.has_value();
  }
};
''')
print(callbacks)
print('constexpr int OPENED = %d;' % opened)
print(r'''
int main()
{
  int failed = 0;
  auto check = [&](bool ok, const char* name)
  {
    if (!ok)
    {
      std::printf("FAIL %s\n", name);
      ++failed;
    }
  };
  CVideoPlayer p;
  p.OnResetDisplay();
  check(p.Step(p.ABSENT) && p.resumed && !p.waits && !p.sleeps, "no wait while connected");
  p.resumed = false;
  p.OnLostDisplay();
  check(!p.Step(p.ABSENT) && !p.resumed && p.m_clock.paused, "hold during loss");
  check(!p.signaled, "the previous return cannot release a later wait");
  check(!p.Step(p.LOST_AGAIN) && p.m_displayLost && !p.signaled, "two losses with a return between");
  check(!p.Step(p.BACK) && !p.m_displayLost && !p.m_clock.paused, "return before the wait");
  check(p.signaled && p.m_displayReady.Wait(0ms), "return remains visible");
  check(p.waits == 3 && p.sleeps == 0 && p.bounded, "interruptible wait with bounded recheck");
  check(p.Step(p.ABSENT) && p.resumed, "resume on the next iteration");
  for (unsigned int streams = 0; streams < 4; ++streams)
  {
    CVideoPlayer v;
    v.audio.open = (streams & 1) != 0;
    v.video.open = (streams & 2) != 0;
    v.OnLostDisplay();
    check(v.audio.paused == v.audio.open && v.video.paused == v.video.open, "pause open streams");
    v.OnResetDisplay();
    v.OnResetDisplay();
    check(!v.audio.paused && !v.video.paused && !v.m_clock.paused, "release open streams");
    check(v.audio.changes == 2 * v.audio.open && v.video.changes == 2 * v.video.open &&
          v.audio.resets == v.audio.open && v.video.resets == 0, "one reset, no call on closed streams");
  }

  // the sound is started again: the film stands, with its picture on, for as long as the output is closed
  const auto later = [](int ms) { g_now += std::chrono::milliseconds(ms); };
  {
    CVideoPlayer v;
    v.audio.open = v.video.open = true;
    v.m_alignedPts = 5.0;
    v.WaitForSound();
    check(v.audio.paused && v.video.paused && v.m_clock.paused && !v.flushed, "sound: the film stands, and its picture stays");
    later(300);
    v.WaitForSound();
    check(v.audio.changes == 1 && v.m_clock.turns == 1, "sound: asked for again meanwhile, it is the same wait");
    g_ae.suspended = false; // (the engine has not come to it yet)
    later(600);
    check(!v.Step(v.ABSENT) && !v.resumed && v.sleeps == 1, "sound: it does not go on before its time, whatever the engine says");
    g_ae.suspended = true;
    later(200);
    check(!v.Step(v.ABSENT) && !v.resumed && v.audio.paused, "sound: nor while the output is not open");
    g_ae.suspended = false;
    check(v.Step(v.ABSENT) && v.resumed && !v.audio.paused && !v.video.paused && !v.m_clock.paused, "sound: it goes on with the sound");
    check(v.audio.resets == 1 && v.video.resets == 0 && v.m_clock.back == 700.0, "sound: ... that is placed anew, in step with the picture");
    v.resumed = false;
    check(v.Step(v.ABSENT) && v.resumed && v.audio.changes == 2 && v.audio.resets == 1, "sound: ... once");
    v.WaitForSound();
    g_ae.suspended = true;
    later(3900);
    v.resumed = false;
    check(!v.Step(v.ABSENT) && !v.resumed, "sound: an output that takes long is waited for");
    later(200);
    check(v.Step(v.ABSENT) && v.resumed && !v.m_clock.paused, "sound: ... and not for ever");
    g_ae.suspended = false;
  }
  for (const bool sound : {false, true})
  {
    CVideoPlayer v;
    v.audio.open = sound;
    v.video.open = true;
    if (sound)
      v.OnLostDisplay();
    v.WaitForSound();
    check(v.m_soundAway == false && v.video.changes == sound, sound ? "sound: with the display away it is not waited for by itself" : "sound: a film without sound does not wait for it");
  }
  {
    // the display is lost while the sound is away: both are back with the display, and only with it
    CVideoPlayer v;
    v.audio.open = v.video.open = true;
    v.WaitForSound();
    later(200);
    v.OnLostDisplay();
    later(5000);
    check(!v.Step(v.ABSENT) && !v.resumed && v.audio.paused && v.m_clock.paused, "sound: the display goes meanwhile, and the film waits for it");
    v.OnResetDisplay();
    check(v.Step(v.ABSENT) && v.resumed && !v.audio.paused && !v.m_clock.paused && v.audio.resets == 1, "sound: ... and goes on once with it");
  }
  check(OPENED == 2, "a stream that opens is told whether the film stands, for the display or for the sound");
  if (!failed)
    std::puts("ALL PASSED");
  return failed != 0;
}
''')
