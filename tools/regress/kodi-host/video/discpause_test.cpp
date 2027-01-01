/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A pause of a Blu-ray with Java, of the viewer and of the program of the disc (DiscPause.h, and the code of
 *  CVideoPlayer and CDVDInputStreamBluray cut out by discpause_gen.py): each side ends knowing what the other did, once,
 *  and nothing that was on its way undoes a pause. The loop, the queue of events and the disc are of this file.
 */
#include "cores/VideoPlayer/DiscPause.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
#include <random>
#include <ranges>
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

#define HAVE_LIBBLURAY 1
constexpr int DVD_PLAYSPEED_PAUSE = 0, DVD_PLAYSPEED_NORMAL = 1000;
constexpr int BD_EVENT_BDJ_PAUSE = -5;
enum : uint32_t { BD_EVENT_NONE, BD_EVENT_SEEK, BD_EVENT_TITLE, BD_EVENT_PLAYLIST, BD_EVENT_PLAYITEM, BD_EVENT_STILL };
constexpr uint32_t BLURAY_RATE_PAUSED = 0, BLURAY_RATE_NORMAL = 90000;
struct BD_EVENT
{
  uint32_t event{BD_EVENT_NONE}, param{0};
};
struct BLURAY
{
  std::deque<BD_EVENT> events;
  bool plays{true}; // the rate of the player of the disc
  bool forbids{false};
  int told{0}, asked{0}; // it hears only what changes
};
static int bd_get_event(BLURAY* bd, BD_EVENT* event)
{
  if (bd->events.empty())
    return 0;
  *event = bd->events.front();
  bd->events.pop_front();
  return 1;
}
static int bd_set_rate(BLURAY* bd, uint32_t rate)
{
  if (bd->forbids)
    return -1;
  ++bd->asked;
  bd->told += bd->plays != (rate != 0);
  bd->plays = rate != 0;
  return 1;
}

struct CDVDMsgPlayerSetSpeed
{
  struct SpeedParams
  {
    int m_speed;
    bool m_isTempo;
    bool m_ofDisc{false};
  } p;
  explicit CDVDMsgPlayerSetSpeed(const SpeedParams& params) : p(params) {}
  bool IsOfDisc() const { return p.m_ofDisc; }
};
struct IDVDStreamPlayer
{
  enum { SYNC_STARTING, SYNC_WAITSYNC, SYNC_INSYNC };
};
struct CCurrentStream
{
  int id{0}, syncState{IDVDStreamPlayer::SYNC_INSYNC};
};
struct CVideoPlayer;
struct CDVDInputStream
{
  virtual ~CDVDInputStream() = default;
};
struct CDVDInputStreamBluray : CDVDInputStream
{
  BLURAY disc;
  BLURAY* m_bd{&disc};
  bool m_navmode{true}, java{true};
  CVideoPlayer* m_player{nullptr};
  std::mutex m_eventLock;
  std::deque<BD_EVENT> m_taken;
  BD_EVENT m_event;
  bool IsBdjTitle() const { return java; }
  bool TellPaused(bool paused);
  bool TakeEventsInPause();
  bool NextEvent();
  void TellStill(int still);
};
struct CVideoPlayer
{
  struct Info
  {
    float speed{1}, tempo{1}; // what the application shows
    float GetNewSpeed() const { return speed; }
    float GetNewTempo() const { return tempo; }
  } info;
  Info* m_processInfo{&info};
  struct
  {
    std::deque<std::shared_ptr<CDVDMsgPlayerSetSpeed>> q;
    void Put(std::shared_ptr<CDVDMsgPlayerSetSpeed> m) { q.push_back(std::move(m)); }
  } m_messenger;
  KODI::VIDEOPLAYER::CDiscPause m_discPause;
  std::shared_ptr<CDVDInputStream> m_pInputStream;
  int m_playSpeed{DVD_PLAYSPEED_NORMAL};
  CCurrentStream m_CurrentVideo, m_CurrentAudio;
  void SetSpeed(float speed)
  {
    info.speed = speed;
    const bool tempo = speed == 1 && info.tempo != 1;
    m_messenger.Put(std::make_shared<CDVDMsgPlayerSetSpeed>(CDVDMsgPlayerSetSpeed::SpeedParams{
        .m_speed = static_cast<int>((tempo ? info.tempo : speed) * DVD_PLAYSPEED_NORMAL), .m_isTempo = tempo}));
  }
  void FollowDiscPause();
  void TellDiscPaused(bool paused);
  void TakeDiscEventsInPause();
  void Speed(const CDVDMsgPlayerSetSpeed* msg, int speed);
  void OnDiscNavResult(void* pData, int iMessage);
};
#include "discpause_cut.h"

struct World : CVideoPlayer
{
  CDVDInputStreamBluray* in{new CDVDInputStreamBluray};
  BLURAY& disc{in->disc};
  std::string taken; // the other events, in the order in which the reads took them
  int empty{0}, jumps{0}; // turns until a picture is there after a jump

  World()
  {
    m_pInputStream.reset(in);
    in->m_player = this;
  }
  bool Plays() const { return m_playSpeed != DVD_PLAYSPEED_PAUSE; }
  bool Shown() const { return info.speed != 0; } // as played
  int Told() const { return disc.told; }
  void Viewer(bool play) { SetSpeed(play ? 1 : 0); }
  void Key() { OnDiscNavResult(nullptr, BD_EVENT_BDJ_PAUSE); }
  void Program(bool play, bool key = false)
  {
    if (key)
      Key();
    disc.plays = play;
    disc.events.push_back({BD_EVENT_STILL, play ? 0u : 1u});
  }
  void Does(uint32_t event) { disc.events.push_back({event}); }
  void Picture(bool there)
  {
    m_CurrentVideo.syncState = there ? IDVDStreamPlayer::SYNC_INSYNC : IDVDStreamPlayer::SYNC_STARTING;
  }
  // one turn of the loop: with the queues of the streams full, a pause reads nothing
  void Turn()
  {
    while (!m_messenger.q.empty())
    {
      const auto msg = m_messenger.q.front();
      m_messenger.q.pop_front();
      m_playSpeed = msg->p.m_speed;
      Speed(msg.get(), msg->p.m_speed);
    }
    if (empty > 0 && --empty == 0)
      Picture(true);
    FollowDiscPause();
    if (!Plays())
    {
      TakeDiscEventsInPause();
      return;
    }
    if (in->m_event.event == BD_EVENT_NONE && !in->NextEvent())
      return;
    if (in->m_event.event == BD_EVENT_STILL)
      in->TellStill(static_cast<int>(in->m_event.param));
    else
      taken += static_cast<char>('0' + in->m_event.event);
    if (in->m_event.event == BD_EVENT_SEEK || in->m_event.event == BD_EVENT_PLAYLIST)
    {
      Picture(false);
      empty = 3;
      ++jumps;
    }
    in->m_event = {};
  }
  void Turns(int n = 10)
  {
    for (int i = 0; i < n; ++i)
      Turn();
  }
};

int main()
{
  {
    World w;
    w.Viewer(false);
    w.Turns();
    Check("the program is told of a pause of the viewer, once", !w.Plays() && !w.disc.plays && w.Told() == 1);
    w.Viewer(true);
    w.Turns();
    Check("... and that it goes on", w.Plays() && w.disc.plays && w.Told() == 2);
    w.Viewer(true);
    w.Turns();
    Check("... and nothing where nothing changed", w.Told() == 2);
  }
  {
    World w;
    w.Program(false);
    w.Turns();
    Check("a pause of the program pauses the film", !w.Plays());
    Check("... without the viewer having paused, nor an echo", w.Shown() && w.Told() == 0);
    w.Program(true);
    w.Turns();
    Check("... until it goes on", w.Plays() && w.Told() == 0);
    w.info.tempo = 1.25f;
    w.Program(false);
    w.Turns();
    w.Program(true);
    w.Turns();
    Check("... at the tempo of the viewer", w.m_playSpeed == 1250);
  }
  {
    World w;
    w.Program(false);
    w.Turns();
    w.Viewer(false);
    w.Turns();
    Check("the viewer pauses too: nothing changes for the program", w.Told() == 0 && !w.Plays());
    w.Viewer(true);
    w.Turns();
    Check("... and plays: the program is told", w.Plays() && w.disc.plays && w.Told() == 1);
  }
  {
    World w;
    w.Viewer(false);
    w.disc.events.push_back({BD_EVENT_STILL, 0}); // a playlist started, before it knew
    w.Turns();
    Check("a playlist that starts does not undo a pause on its way", !w.Plays() && !w.Shown() && !w.disc.plays);
    w.Program(true);
    w.Turns();
    Check("nor does the program on its own", !w.Plays() && !w.Shown());
    w.Program(true, true);
    w.Turns();
    Check("the answer to a key of the disc does, and everybody knows", w.Plays() && w.Shown() && w.disc.plays);
    w.Viewer(false);
    w.Turns();
    w.Program(true);
    w.Turns();
    Check("... and that key does not count for the pause after it", !w.Plays() && !w.Shown());
  }
  {
    World w;
    w.Key();
    w.Viewer(false);
    w.Turns();
    w.Program(true);
    w.Turns();
    Check("nor one from before the pause", !w.Plays() && !w.Shown());
    w.Viewer(true);
    w.Turns();
    Check("... and the viewer goes on", w.Plays() && w.disc.plays);
  }
  {
    World w;
    w.Program(false);
    w.Turns();
    w.Program(true);
    w.Turn(); // it is known, and not done yet
    w.Viewer(false);
    w.FollowDiscPause();
    w.Turns();
    Check("a pause of the viewer as the program goes on is kept", !w.Plays() && !w.Shown() && !w.disc.plays);
  }
  {
    World w;
    w.Picture(false);
    w.Program(false);
    w.Turns();
    Check("no pause before a picture is there", w.Plays());
    w.Picture(true);
    w.m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_WAITSYNC;
    w.Turns();
    Check("... nor before the sound is ready to go with it", w.Plays());
    w.m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_INSYNC;
    w.Turns();
    Check("... and then it is made", !w.Plays());
    w.Picture(false);
    w.Program(true);
    w.Turns();
    Check("going on does not wait for one", w.Plays());
    w.m_CurrentAudio = {-1, IDVDStreamPlayer::SYNC_STARTING};
    w.Picture(true);
    w.Program(false);
    w.Turns();
    Check("a film without sound is paused too", !w.Plays());
  }
  {
    World w;
    w.Picture(false);
    w.Program(false);
    w.Program(true);
    w.Turns();
    w.Picture(true);
    w.Turns();
    Check("a pause that was taken back is not made later", w.Plays());
    w.Picture(false);
    w.Program(false);
    w.Turns();
    w.m_discPause.Reset();
    w.Picture(true);
    w.Turns();
    Check("another file knows of none", w.Plays());
  }
  {
    World w;
    w.Program(false);
    w.Turns();
    w.Does(BD_EVENT_PLAYITEM);
    w.Does(BD_EVENT_PLAYITEM);
    w.Turns();
    Check("the next play item, read ahead, waits for the end of the pause", !w.Plays() && w.taken.empty());
    w.Program(true);
    w.Turns(2);
    w.Does(BD_EVENT_TITLE);
    w.Turns();
    Check("... and does not hide that the program goes on", w.Plays());
    Check("... with every event in its order", w.taken == "442");
  }
  for (const uint32_t to : {BD_EVENT_SEEK, BD_EVENT_PLAYLIST})
  {
    World w;
    w.Program(false);
    w.Turns();
    w.Does(to);
    w.Turns(4);
    Check("a jump of the program in its own pause lets the film go on to it", w.Plays() && w.jumps == 1);
    w.Turns();
    Check("... until its picture is there, where it is paused again", !w.Plays() && w.Shown() && w.Told() == 0);
    w.Program(true);
    w.Turns();
    Check("... and goes on when it says so", w.Plays() && w.jumps == 1);
    w.Program(false);
    w.Turns();
    w.Does(to);
    w.Program(true);
    w.Turns(20);
    Check("one that goes on with its jump is not paused there", w.Plays() && w.jumps == 2);
    w.Viewer(false);
    w.Turns();
    w.Does(to);
    w.Turns();
    Check("a jump of the program does not end the pause of the viewer", !w.Plays() && !w.Shown() && w.jumps == 2);
  }
  {
    World w;
    w.disc.forbids = true;
    w.Viewer(false);
    w.Turns();
    w.Viewer(true);
    w.disc.forbids = false;
    w.Turns();
    Check("a disc that forbids the pause was not told of one", w.Plays() && w.disc.plays && w.disc.asked == 0);
    w.in->java = false;
    w.Program(false);
    w.Turns();
    Check("a still of a menu is no pause of a program", w.Plays());
    w.Viewer(false);
    w.Turns();
    w.Viewer(true);
    w.Turns();
    Check("a disc without a program has its stills as before", w.Plays() && w.disc.asked == 0);
  }
  // whatever both do, in any order: nothing goes round, only the viewer ends a pause of the viewer, and after the last
  // word of the viewer both sides are where the viewer left them
  std::mt19937 random{31};
  int same = 0, quiet = 0, kept = 0, runs = 4000;
  for (int run = 0; run < runs; ++run)
  {
    World w;
    bool viewers = true;
    for (int i = 0; i < 12; ++i)
    {
      const auto r = random();
      if (r % 7 < 2)
        w.Viewer(r >> 4 & 1);
      else if (r % 7 < 4)
        w.Program(r >> 4 & 1);
      else if (r % 7 == 4)
        w.Does(r >> 4 & 1 ? BD_EVENT_SEEK : BD_EVENT_PLAYITEM);
      const bool paused = !w.Shown();
      w.Turns(static_cast<int>(r >> 8 & 3));
      viewers = viewers && (!paused || !w.Shown());
    }
    w.Turns(40);
    const int before = w.Told();
    w.Turns(40);
    quiet += w.Told() == before && w.m_messenger.q.empty() && w.disc.events.empty() && w.Told() <= 24;
    kept += viewers;
    const bool last = random() >> 4 & 1;
    w.Viewer(last);
    w.Turns();
    same += w.Plays() == last && w.disc.plays == last && w.Shown() == last;
  }
  Check("both sides end where the viewer says: " + std::to_string(same) + " of " + std::to_string(runs), same == runs);
  Check("nothing goes round: " + std::to_string(quiet), quiet == runs);
  Check("only the viewer ends a pause of the viewer: " + std::to_string(kept), kept == runs);
  std::printf("DISC PAUSE %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
