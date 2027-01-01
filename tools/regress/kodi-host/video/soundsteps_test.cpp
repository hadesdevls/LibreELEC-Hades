/*
 *  Copyright (C) 2026 Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A pause that goes on picture by picture (FrameAdvance), for a minute and more: the picture never stops for want of
 *  data, no sound ahead of the clock is lost, and the video that plays again has the sound of its picture
 *  (SoundInSteps.h, and the code of CVideoPlayerAudio::Process() that soundsteps_gen.py cuts out of it). Around it, a
 *  player as CVideoPlayer is: it reads no packet while the queue of the sound or that of the picture is full.
 */

#include "cores/VideoPlayer/SoundInSteps.h"
#include "soundsteps_code.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace std::chrono_literals;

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

#define DVD_PLAYSPEED_PAUSE 0
#define DVD_PLAYSPEED_NORMAL 1000
#define LOGINFO 0
constexpr double SECOND = 1000000.0;
struct CLog
{
  template<typename... A> static void Log(A...) {}
};
struct IDVDStreamPlayer
{
  enum { SYNC_STARTING, SYNC_WAITSYNC, SYNC_INSYNC };
};
struct Packet
{
  double pts, duration;
};
using Msg = std::shared_ptr<Packet>;

struct Cache
{
  void SetAudioDialnormSent(int, std::nullopt_t) {}
};
struct CServiceBroker
{
  static Cache& GetDataCacheCore() { static Cache cache; return cache; }
};
namespace HADES_SOUND
{
static int flushed = 0;
static void Flush() { ++flushed; }
}

//! The sound of a video: what CVideoPlayerAudio has of it in Process()
struct Sound
{
  struct Codec { int resets = 0; void Reset() { ++resets; } } codec;
  Codec* m_pAudioCodec = &codec;
  struct Clock { double now = 0; double GetClock() const { return now; } } clock;
  Clock* m_pClock = &clock;
  struct Process { bool advance = false; bool IsFrameAdvance() const { return advance; } } m_processInfo;
  struct Sink
  {
    bool playing = true; double from = 0, until = 0;
    int flushed = 0;
    void Flush() { from = until; ++flushed; } void Pause() { playing = false; } void Resume() { playing = true; }
  } m_audioSink;
  struct Queue
  {
    std::deque<Msg> packets;
    void PutBack(const Msg& m) { packets.push_front(m); }
  } m_messageQueue;
  struct Frame { int nb_frames = 0, framesOut = 0; } audioframe;
  CSoundInSteps m_steps;
  int m_speed = DVD_PLAYSPEED_NORMAL, m_syncState = IDVDStreamPlayer::SYNC_INSYNC, m_outputTicket = 0;
  double m_audioClock = 0;
  bool m_hasAudioTimestamp = true;
  std::chrono::milliseconds waited{0};
  std::vector<Packet> gone;

  //! One turn of the loop. \return whether a packet left the queue
  bool Turn(std::chrono::milliseconds cache)
  {
    const int currentSpeed = m_speed;
    int priority = 1;
    std::chrono::milliseconds timeout = cache;
    STEPS_ASKS
    waited = timeout;
    if (priority > 0 || m_messageQueue.packets.empty())
      return false;
    const std::size_t had = m_messageQueue.packets.size();
    const Msg pMsg = m_messageQueue.packets.front();
    m_messageQueue.packets.pop_front();
    const Packet* pPacket = pMsg.get();
    const bool bPacketDrop = false;
    for (int once = 0; once < 1; ++once)
    {
      STEPS_PACKET
      Check("a packet of a step is let go or stays", false);
    }
    if (m_messageQueue.packets.size() < had)
      gone.push_back(*pMsg);
    return m_messageQueue.packets.size() < had;
  }
  void Play(int speed)
  {
    if (speed != m_speed)
    {
      STEPS_AGAIN
      if (m_syncState == IDVDStreamPlayer::SYNC_INSYNC)
        m_audioSink.Resume();
    }
    m_speed = speed;
  }
};

//! The player around it, with a file of an hour: a packet of each kind after another, by their times
struct Film
{
  static constexpr double QUEUE = 8 * SECOND;
  Sound sound;
  double packet; //!< how long one of the sound is
  bool durations;
  double picture = SECOND / 24, readSound = 0, readPicture = 0, shown = 0;
  int64_t sounds = 0, seen = 0; //!< read so far
  std::deque<double> pictures;

  Film(double p, bool d) : packet(p), durations(d) {}
  bool Full() const
  {
    const auto& q = sound.m_messageQueue.packets;
    return (!q.empty() && q.back()->pts - q.front()->pts >= QUEUE) ||
           (!pictures.empty() && pictures.back() - pictures.front() >= QUEUE);
  }
  void Read()
  {
    while (!Full())
    {
      if (readSound <= readPicture)
      {
        sound.m_messageQueue.packets.push_back(std::make_shared<Packet>(Packet{readSound, durations ? packet : 0.0}));
        readSound = ++sounds * packet;
      }
      else
      {
        pictures.push_back(readPicture);
        readPicture = ++seen * picture;
      }
    }
  }
  //! It plays until here, with a cache of sound of a third of a second in the output, and is paused
  void PlayTo(double to)
  {
    auto& q = sound.m_messageQueue.packets;
    Read();
    for (double now = 0; now <= to; now += SECOND)
    {
      sound.clock.now = now;
      Show();
      while (!q.empty() && q.front()->pts < now + 0.33 * SECOND)
      {
        sound.m_audioClock = q.front()->pts + packet;
        q.pop_front();
        Read();
      }
    }
    sound.m_audioSink.until = sound.m_audioClock;
    sound.Play(DVD_PLAYSPEED_PAUSE);
    sound.m_audioSink.Pause();
  }
  void Show()
  {
    while (!pictures.empty() && pictures.front() <= sound.clock.now + 1.0)
    {
      shown = pictures.front();
      pictures.pop_front();
      Read();
    }
  }
  void Step(int frames)
  {
    sound.m_processInfo.advance = true;
    sound.clock.now += frames * picture;
    for (int turn = 0; turn < 4000 && sound.Turn(300ms); ++turn)
      Read();
    Show();
  }
};

static void Steps(const std::string& name, double packet, bool durations)
{
  Film film(packet, durations);
  film.PlayTo(20 * SECOND);
  const double given = film.sound.m_audioClock;
  const double next = film.sound.m_messageQueue.packets.front()->pts;

  // one step, as most are: the sound is not touched
  film.Step(1);
  Check(name + ": a step touches nothing", film.sound.gone.empty() && film.sound.m_messageQueue.packets.front()->pts == next &&
                                               film.sound.codec.resets == 0);
  Check(name + ": ... and the picture follows", std::fabs(film.shown - film.sound.clock.now) < 2.0);

  // a minute and a half of them, two pictures at a time
  bool follows = true, order = true, whole = true;
  double stopped = 0;
  for (int i = 0; i < 90 * 12; ++i)
  {
    film.Step(2);
    if (std::fabs(film.shown - film.sound.clock.now) >= 2.0 && follows)
    {
      follows = false;
      stopped = film.sound.clock.now - 20 * SECOND;
    }
    const auto& q = film.sound.m_messageQueue.packets;
    // what is ahead of the clock is all there, from the packet that the clock is in
    whole = whole && !q.empty() && (q.front()->pts <= film.sound.clock.now + packet || film.sound.gone.empty());
  }
  Check(name + ": the picture follows every step (it stopped after " + std::to_string(stopped / SECOND) + " s)", follows);
  double last = given - packet;
  for (const Packet& p : film.sound.gone)
  {
    order = order && std::fabs(p.pts - last - packet) < 2.0;
    whole = whole && p.pts + (durations ? packet : 0.0) <= film.sound.clock.now + 1.0;
    last = p.pts;
  }
  Check(name + ": what is let go has passed, one after another from what the output has", order && !film.sound.gone.empty());
  Check(name + ": nothing ahead of the clock is", whole);
  Check(name + ": it waits for the clock then", !film.sound.Turn(0ms) && film.sound.waited == 0ms);

  // it plays again: from the picture
  const int flushed = HADES_SOUND::flushed;
  film.sound.audioframe.nb_frames = 0;
  film.sound.Play(DVD_PLAYSPEED_NORMAL);
  const auto& q = film.sound.m_messageQueue.packets;
  Check(name + ": the sound starts at the clock", film.sound.m_syncState == IDVDStreamPlayer::SYNC_STARTING &&
                                                      !film.sound.m_audioSink.playing && film.sound.m_audioSink.flushed == 1 && !film.sound.m_hasAudioTimestamp &&
                                                      HADES_SOUND::flushed == flushed + 1);
  Check(name + ": ... with that of the picture", std::fabs(q.front()->pts - film.sound.clock.now) <= packet + 1.0);

  // paused again, with no steps: nothing is behind any more
  film.sound.m_syncState = IDVDStreamPlayer::SYNC_INSYNC;
  film.sound.m_processInfo.advance = false;
  film.sound.m_audioClock = film.sound.clock.now + 0.33 * SECOND;
  film.sound.Play(DVD_PLAYSPEED_PAUSE);
  film.sound.m_audioSink.Pause();
  Check(name + ": a pause takes nothing", !film.sound.Turn(300ms));
  film.sound.Play(DVD_PLAYSPEED_NORMAL);
  Check(name + ": ... and goes on as it was", film.sound.m_syncState == IDVDStreamPlayer::SYNC_INSYNC &&
                                                  film.sound.m_audioSink.playing);
}

int main()
{
  Steps("AC-3", 0.032 * SECOND, true);
  Steps("TrueHD", SECOND / 1200, true);
  Steps("DTS, no durations", 0.0107 * SECOND, false);
  Steps("half a second at once", 0.5 * SECOND, true);

  // a pause without steps, a video that plays, and one that starts
  Film film(0.032 * SECOND, true);
  film.PlayTo(5 * SECOND);
  film.sound.clock.now += 3 * SECOND;
  Check("no steps: the queue stays", !film.sound.Turn(300ms) && film.sound.gone.empty());
  film.sound.m_processInfo.advance = true;
  film.sound.m_syncState = IDVDStreamPlayer::SYNC_STARTING;
  Check("a stream that starts keeps its packets", !film.sound.Turn(300ms) && film.sound.gone.empty());
  film.sound.m_syncState = IDVDStreamPlayer::SYNC_INSYNC;
  film.sound.m_speed = DVD_PLAYSPEED_NORMAL;
  Check("a video that plays too", !film.sound.Turn(300ms) && film.sound.gone.empty());

  // an output without sound in it: the loop does not spin
  film.sound.m_speed = DVD_PLAYSPEED_PAUSE;
  film.sound.m_messageQueue.packets.clear();
  film.sound.Turn(0ms);
  Check("with nothing in the queue nor in the output it waits", film.sound.waited >= 10ms);

  // a flush after steps (a seek): nothing of them is left
  CSoundInSteps steps;
  Check("a packet of the past goes", steps.Looks(9.0, 5.0) && steps.Passes(5.0, 1.0, 9.0));
  steps.Reset();
  Check("after a seek nothing is behind", !steps.PlaysAgain() && !steps.Looks(9.0, 9.0) && steps.Looks(9.5, 9.0));
  Check("a packet without a time goes with those before it", steps.Passes(DVD_NOPTS_VALUE, 1.0, 9.0) && steps.PlaysAgain());
  Check("once", !steps.PlaysAgain());

  std::printf("%s: %d checks, %d failed\n", failures ? "SOUND STEPS FAILED" : "SOUND STEPS PASSED", checks, failures);
  return failures ? 1 : 0;
}
