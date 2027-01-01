#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""Emit a C++ test of the fast forward and rewind that start from a pause, and of play after them.

The actions of CApplication, the built-in function and the change of speed of CVideoPlayer are the code of the
tree, and so is what tells whether play goes on from the picture on screen (CVideoPlayer::GoesOnFromPicture(),
PlayFromPicture.h). The queue of messages, the clock and the demuxer are modeled: a file with a keyframe every
ten seconds, sought as av_seek_frame() does, to the keyframe before the time or to the one after it. Its real
index, that of FFmpeg, is that of playkeys.py.
"""
from pathlib import Path
import re
import sys

k = Path(sys.argv[1]) / 'xbmc'
app = (k / 'application/Application.cpp').read_text()
builtins = (k / 'interfaces/builtins/PlayerBuiltins.cpp').read_text()
player = (k / 'cores/VideoPlayer/VideoPlayer.cpp').read_text()
header = (k / 'cores/VideoPlayer/VideoPlayer.h').read_text()


def cut(source, start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]


def method(signature):
    return cut(player, signature, '\n}\n').replace('CVideoPlayer::', '') + '\n}\n'


actions = cut(app, '    // pause : toggle pause action\n', '\n  }\n\n\n  if (action.GetID() == ACTION_SWITCH_PLAYER)')
builtin = cut(builtins, '  else if (paramlow =="rewind" || paramlow == "forward")', '  else if (paramlow == "tempoup"')
setspeed = cut(player, '      const auto msg = std::static_pointer_cast<CDVDMsgPlayerSetSpeed>(pMsg);',
               '    }\n    else if (pMsg->IsType(CDVDMsg::PLAYER_FRAME_ADVANCE))')
notifications = cut(header, '  struct SpeedChangeNotifications\n', '\n  bool m_players_created;')
ffwd = re.search(r'^#define MAX_FFWD_SPEED \d+$', app, re.M).group()

print(r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "cores/VideoPlayer/PlayFromPicture.h"
''' + ffwd + r'''
#define THREAD_ACTION(x)
constexpr double DVD_NOPTS_VALUE = -4503599627370496.0;
constexpr int DVD_PLAYSPEED_PAUSE = 0, DVD_PLAYSPEED_NORMAL = 1000;
constexpr double DVD_TIME_TO_MSEC(double x) { return x / 1000; }
enum {ACTION_PAUSE = 1, ACTION_PLAYER_PLAY, ACTION_PLAYER_FORWARD, ACTION_PLAYER_REWIND, ACTION_ANALOG_FORWARD,
      ACTION_ANALOG_REWIND, ACTION_PLAYER_INCREASE_TEMPO, ACTION_PLAYER_DECREASE_TEMPO};
enum ECacheState {CACHESTATE_DONE, CACHESTATE_FLUSH};
enum {DVDSTREAM_TYPE_FILE, DVDSTREAM_TYPE_PVRMANAGER};
enum {LOGDEBUG, LOGINFO};
struct CLog { template<class... T> static void Log(T&&...) {} };
struct CAction
{
  int id;
  float amount;
  explicit CAction(int i, float a = 0) : id(i), amount(a) {}
  int GetID() const { return id; }
  float GetAmount() const { return amount; }
};

struct CDVDMsg { virtual ~CDVDMsg() = default; };
struct CDVDMsgPlayerSetSpeed : CDVDMsg
{
  struct SpeedParams { int m_speed; bool m_isTempo; } p;
  explicit CDVDMsgPlayerSetSpeed(SpeedParams x) : p(x) {}
  int GetSpeed() const { return p.m_speed; }
  bool IsTempo() const { return p.m_isTempo; }
  bool IsOfDisc() const { return false; } // (the pause of the program of a disc: video/discpause_test.cpp)
};
struct CDVDMsgPlayerSeek : CDVDMsg
{
  struct CMode
  {
    double time = 0;
    bool relative = false, backward = false, accurate = true, sync = true, restore = true, trickplay = false, own = false;
  } m;
  explicit CDVDMsgPlayerSeek(CMode x) : m(x) {}
};
namespace PFP = KODI::VIDEOPLAYER::PLAY_FROM_PICTURE;
struct CInputStreamPVRBase { void Pause(bool) {} };
struct InputStream : CInputStreamPVRBase
{
  bool IsStreamType(int t) const { return t == DVDSTREAM_TYPE_FILE; }
  // the first byte that the cache holds; NAN: how the file is read is not known
  double cacheFrom = 0;
  bool disc = false, live = false;
  bool IsRealtime() const { return live; }
  void* GetIPosTime() { return disc ? this : nullptr; }
  PFP::Cached InCache(int64_t position) const
  { return std::isnan(cacheFrom) ? PFP::Cached::UNKNOWN : position >= cacheFrom ? PFP::Cached::YES : PFP::Cached::NO; }
};
struct Demuxer { virtual ~Demuxer() = default; };
constexpr double RATE = 1e6; // bytes a second of the film
// the index of the modeled file
struct CDVDDemuxFFmpeg : Demuxer
{
  bool index = true;
  bool KeyFramesAround(double time, PFP::KeyFrames& keys)
  {
    if (!index)
      return false;
    const double before = std::floor(time / 10000) * 10, after = std::ceil(time / 10000) * 10;
    keys = {time / 1000 - before, after - time / 1000, static_cast<int64_t>(before * RATE), static_cast<int64_t>(after * RATE)};
    return true;
  }
};
struct CDVDStreamInfo { int fpsrate = 24000, fpsscale = 1000; };

struct Callback
{
  int paused = 0, resumed = 0;
  std::vector<int> speeds;
  void OnPlayBackPaused() { ++paused; }
  void OnPlayBackResumed() { ++resumed; }
  void OnPlayBackSpeedChanged(int s) { speeds.push_back(s); }
};
struct ProcessInfo
{
  float speed = 1, tempo = 1;
  void SetNewSpeed(float s) { speed = s; }
  float GetNewSpeed() const { return speed; }
  void SetNewTempo(float t) { tempo = t; }
  float GetNewTempo() const { return tempo; }
  bool IsTempoAllowed(float t) const { return t >= .75f && t <= 1.55f; }
  void SetTempo(float) {}
  void SetSpeed(float) {}
  void SetFrameAdvance(bool) {}
  void SeekFinished(int64_t) {}
  bool interlaced = false;
  bool GetVideoInterlaced() const { return interlaced; }
};
struct Clock
{
  double at = 0;
  int speed = DVD_PLAYSPEED_NORMAL;
  double GetAbsoluteClock() const { return 0; }
  double GetClock() const { return at; }
  bool IsPaused() const { return speed == DVD_PLAYSPEED_PAUSE; }
  void Advance(double delta) { at += delta; }
  void SetSpeed(int s) { speed = s; }
};
struct StreamPlayer
{
  int speed = DVD_PLAYSPEED_NORMAL;
  double shown = 0;
  void SetSpeed(int s) { speed = s; }
  double GetCurrentPts() const { return shown; }
  double pace = 0; // not known, as before the decoder has shown any
  double GetDecodePace() const { return pace; }
};
// the commentary of a disc in its window, which goes at the speed of the film
struct DiscPip
{
  int speed = DVD_PLAYSPEED_NORMAL;
  void SetSpeed(int s, bool) { speed = s; }
};
struct Queue
{
  std::deque<std::shared_ptr<CDVDMsg>> q;
  void Put(std::shared_ptr<CDVDMsg> m) { q.push_back(std::move(m)); }
  // not in place of one that was asked for (video/ownseek_test.cpp)
  bool PutOwnSeek(CDVDMsgPlayerSeek::CMode mode)
  {
    for (const auto& m : q)
      if (const auto seek = std::dynamic_pointer_cast<CDVDMsgPlayerSeek>(m); seek && !seek->m.own)
        return false;
    mode.own = true;
    Put(std::make_shared<CDVDMsgPlayerSeek>(mode));
    return true;
  }
};

class CVideoPlayer
{
public:
''' + notifications.replace('static SpeedChange', 'SpeedChange').replace('  // Callbacks', '\n  // Callbacks') + r'''
  Callback m_callback;
  std::shared_ptr<ProcessInfo> m_processInfo = std::make_shared<ProcessInfo>();
  std::shared_ptr<InputStream> m_pInputStream = std::make_shared<InputStream>();
  std::shared_ptr<StreamPlayer> m_VideoPlayerAudio = std::make_shared<StreamPlayer>();
  std::shared_ptr<StreamPlayer> m_VideoPlayerVideo = std::make_shared<StreamPlayer>();
  std::shared_ptr<DiscPip> m_discPip = std::make_shared<DiscPip>();
  Clock m_clock;
  bool m_clockAligned = false;
  struct
  {
    std::optional<double> back;
    int calls = 0;
    double asked = 0;
    std::optional<double> AlignClock(double at, std::optional<double> pts, bool start)
    {
      assert(!start && !pts);
      ++calls;
      asked = at;
      return back;
    }
  } m_renderManager;
  void AlignResume(int speed);
  Queue m_messenger;
  struct { double timestamp = 0, time = 0, time_offset = 0; } m_State;
  double m_stateClock = 0;
  std::shared_ptr<Demuxer> m_pDemuxer = std::make_shared<CDVDDemuxFFmpeg>();
  struct { CDVDStreamInfo hint; int id = 0; } m_CurrentVideo;
  struct { bool jumps = false; bool HasJumps() const { return jumps; } } m_timeline;
  uint32_t m_cacheReadRate = 0;
  bool GoesOnFromPicture();
  int m_playSpeed = DVD_PLAYSPEED_NORMAL, m_streamPlayerSpeed = DVD_PLAYSPEED_NORMAL, m_caching = CACHESTATE_DONE;
  bool canSeek = true, canPause = true, inMenu = false;
  std::vector<CDVDMsgPlayerSeek::CMode> seeks;

  bool CanSeek() const { return canSeek; }
  bool CanPause() const { return canPause; }
  bool IsInMenu() const { return inMenu; }
  bool IsPlaying() const { return true; }
  void DropSeekLeftOut(const char*) {}
  void TellDiscPaused(bool) {}
  double GetCaughtUpClock() const { return 0; }

  void Pause();
  void SetSpeed(float speed);
  void SetTempo(float tempo);
  void SetPlaySpeed(int speed);

  void ChangeSpeed(const std::shared_ptr<CDVDMsg>& pMsg)
  {
''' + setspeed + r'''
  }

  // the messages, and a file with a keyframe every ten seconds
  void Handle()
  {
    while (!m_messenger.q.empty())
    {
      auto msg = m_messenger.q.front();
      m_messenger.q.pop_front();
      if (std::dynamic_pointer_cast<CDVDMsgPlayerSetSpeed>(msg))
        ChangeSpeed(msg);
      else
      {
        const auto& mode = std::dynamic_pointer_cast<CDVDMsgPlayerSeek>(msg)->m;
        seeks.push_back(mode);
        const double key = (mode.backward ? std::floor(mode.time / 10000) : std::ceil(mode.time / 10000)) * 10000;
        // an accurate seek shows no picture before its time
        const double shown = mode.accurate ? std::max(key, mode.time) : key;
        m_VideoPlayerVideo->shown = m_clock.at = shown * 1000;
      }
    }
  }
};
''' + '\n'.join(method(s) for s in (
    'void CVideoPlayer::AlignResume(int speed)', 'void CVideoPlayer::Pause()',
    'void CVideoPlayer::SetSpeed(float speed)', 'void CVideoPlayer::SetTempo(float tempo)',
    'void CVideoPlayer::SetPlaySpeed(int speed)', 'CVideoPlayer::SpeedChangeNotifications CVideoPlayer::GetSpeedChangeNotifications('))
    .replace('void ', 'void CVideoPlayer::')
    .replace('SpeedChangeNotifications GetSpeed', 'CVideoPlayer::SpeedChangeNotifications CVideoPlayer::GetSpeed') +
    method('bool CVideoPlayer::GoesOnFromPicture()').replace('bool GoesOn', 'bool CVideoPlayer::GoesOn')
    .replace('  namespace PFP = KODI::VIDEOPLAYER::PLAY_FROM_PICTURE;\n', '') + r'''

struct AudioManager { bool on = false; void Enable(bool b) { on = b; } };
struct CGUIComponent { AudioManager audio; AudioManager& GetAudioManager() { return audio; } };
static CGUIComponent gui_;
struct CServiceBroker { static CGUIComponent* GetGUI() { return &gui_; } };

struct AppPlayer
{
  CVideoPlayer p;
  bool video = true, game = false;
  bool IsPlaying() const { return true; }
  bool IsPlayingVideo() const { return video; }
  bool IsPlayingGame() const { return game; }
  bool IsInMenu() const { return p.IsInMenu(); }
  float GetPlaySpeed() const { return p.m_processInfo->GetNewSpeed(); }
  bool IsPaused() const { return GetPlaySpeed() == 0; }
  void SetPlaySpeed(float s) { p.SetSpeed(s); }
  void Pause() { p.Pause(); }
};
enum class TempoStepChange {INCREASE, DECREASE};
struct CPlayerUtils
{
  static void AdvanceTempoStep(const std::shared_ptr<AppPlayer>& a, TempoStepChange c)
  { a->p.SetTempo(a->p.m_processInfo->GetNewTempo() + (c == TempoStepChange::INCREASE ? .1f : -.1f)); }
};

struct App
{
  std::shared_ptr<AppPlayer> appPlayer = std::make_shared<AppPlayer>();
  App() { gui_.audio.on = false; Shown(123.4); }
  bool OnAction(const CAction& action)
  {
''' + actions + r'''
    return false;
  }
  void Builtin(const std::string& paramlow)
  {
    if (false) {}
''' + builtin + r'''
  }
  CVideoPlayer& P() { return appPlayer->p; }
  bool Press(int id, float amount = 0) { const bool r = OnAction(CAction(id, amount)); P().Handle(); return r; }
  void Function(const std::string& s) { Builtin(s); P().Handle(); }
  void Shown(double s) { P().m_VideoPlayerVideo->shown = s * 1e6; P().m_clock.at = (s + .5) * 1e6; }
  double Picture() { return P().m_VideoPlayerVideo->shown / 1e6; }
  float Speed() { return appPlayer->GetPlaySpeed(); }
  bool All(int s) { return P().m_playSpeed == s && P().m_clock.speed == s && P().m_VideoPlayerAudio->speed == s && P().m_VideoPlayerVideo->speed == s &&
                             P().m_discPip->speed == s; }
};

static int checks = 0, failed = 0;
static void Check(bool ok, const char* what)
{
  ++checks;
  if (!ok) { ++failed; std::cout << "FAIL: " << checks << ' ' << what << std::endl; }
}
using Speeds = std::vector<int>;

int main()
{
  { // forward from a pause, and a pause again
    App a; auto& c = a.P().m_callback;
    a.Press(ACTION_PAUSE);
    Check(a.Speed() == 0 && a.All(0) && c.paused == 1 && gui_.audio.on, "the pause");
    Check(a.P().seeks.empty() && a.Picture() == 123.4, "a pause of the playback seeks nothing");
    Check(a.Press(ACTION_PLAYER_FORWARD) && a.Speed() == 2 && a.All(2000), "forward from a pause");
    Check(c.resumed == 1 && c.speeds == Speeds{2}, "it is told once, and with its speed");
    Check(!gui_.audio.on, "the sounds of the menus are off again");
    a.Press(ACTION_PLAYER_FORWARD);
    Check(a.Speed() == 4 && c.resumed == 1 && c.speeds == Speeds{2, 4}, "faster");
    a.Shown(163.2);
    a.Press(ACTION_PAUSE);
    Check(a.Speed() == 0 && a.All(0) && c.paused == 2 && gui_.audio.on, "paused again");
    Check(a.P().seeks.size() == 1 && a.P().seeks[0].sync && a.P().seeks[0].accurate, "the clock and the queues begin again there");
    Check(std::abs(a.Picture() - 163.2) < 1e-6, "the picture paused at is held");
    a.Press(ACTION_PLAYER_PLAY);
    Check(a.Speed() == 1 && a.All(1000) && a.P().seeks.size() == 1 && c.resumed == 2 && c.speeds.size() == 2, "and plays from it");
  }
  { // rewind from a pause
    App a; auto& c = a.P().m_callback;
    a.Press(ACTION_PAUSE);
    Check(a.Press(ACTION_PLAYER_REWIND) && a.Speed() == -2 && a.All(-2000), "rewind from a pause");
    Check(c.resumed == 1 && c.speeds == Speeds{-2}, "it is told");
    a.Shown(98.7);
    a.Press(ACTION_PAUSE);
    Check(a.All(0) && a.P().seeks.size() == 1 && std::abs(a.Picture() - 98.7) < 1e-6, "a pause holds its picture");
    a.Press(ACTION_PLAYER_REWIND);
    a.Press(ACTION_PLAYER_PLAY);
    Check(a.All(1000) && a.P().seeks.size() == 2 && c.resumed == 3 && c.speeds == Speeds{-2, -2, 1}, "play ends it");
  }
  { // what a pause did before
    App a; auto& c = a.P().m_callback;
    a.Press(ACTION_PAUSE);
    a.Press(ACTION_PAUSE);
    Check(a.All(1000) && a.P().seeks.empty() && c.resumed == 1 && c.speeds.empty(), "pause and play: told once, nothing sought");
    a.Press(ACTION_PLAYER_FORWARD);
    Check(a.All(2000) && c.resumed == 1 && c.speeds == Speeds{2} && a.P().seeks.empty(), "forward from the playback");
    a.Press(ACTION_PLAYER_PLAY);
    Check(a.All(1000) && a.P().seeks.size() == 1 && !a.P().seeks[0].backward && c.resumed == 2, "and back to it, as before");
    a.Press(ACTION_PLAYER_INCREASE_TEMPO);
    a.Press(ACTION_PAUSE);
    a.Press(ACTION_PAUSE);
    Check(a.All(1100) && a.P().seeks.size() == 1 && c.resumed == 3 && c.speeds == Speeds{2, 1, 1}, "at another tempo");
  }
  for (int what = 0; what < 4; ++what) // where there is none
  {
    App a;
    if (what == 0) a.appPlayer->video = false;
    if (what == 1) a.appPlayer->game = true;
    if (what == 2) a.P().inMenu = true;
    if (what == 3) a.P().canSeek = false;
    a.Press(ACTION_PAUSE);
    a.Press(ACTION_PLAYER_FORWARD);
    a.Press(ACTION_PLAYER_REWIND);
    a.Press(ACTION_ANALOG_FORWARD, .5f);
    a.Function("forward");
    a.Function("rewind");
    static const char* const names[] = {"music stays paused", "a game stays paused", "a disc menu stays paused", "live television without seeking stays paused"};
    Check(a.All(0) && a.Speed() == 0 && a.P().m_callback.resumed == 0 && gui_.audio.on, names[what]);
  }
  { // an analog trigger, and the tempo
    App a;
    a.Press(ACTION_PAUSE);
    a.Press(ACTION_ANALOG_FORWARD, 0);
    a.Press(ACTION_ANALOG_REWIND, .05f);
    Check(a.All(0) && a.P().m_callback.resumed == 0 && gui_.audio.on, "a trigger at rest does not end a pause");
    a.Press(ACTION_PLAYER_INCREASE_TEMPO);
    a.Press(ACTION_PLAYER_DECREASE_TEMPO);
    Check(a.All(0) && a.P().m_processInfo->GetNewTempo() == 1, "nor does the tempo change in one");
    a.Press(ACTION_ANALOG_REWIND, 1);
    Check(a.All(-32000) && a.P().m_callback.resumed == 1 && !gui_.audio.on, "a trigger pressed rewinds from it");
    a.Press(ACTION_ANALOG_REWIND, 0);
    Check(a.All(1000), "and plays when let go, as before");
  }
  { // the buttons on screen
    App a;
    a.Press(ACTION_PAUSE);
    a.Function("rewind");
    Check(a.All(-2000) && a.P().m_callback.resumed == 1 && !gui_.audio.on, "the rewind button from a pause");
    a.Press(ACTION_PAUSE);
    a.Function("forward");
    Check(a.All(2000) && a.P().m_callback.resumed == 2, "the forward button from a pause");
  }
  // play after fast forward: from the picture on screen where the wait for it is short. The picture at 160 s and
  // `after` more, of 24 a second; the decoder gave `pace` a second
  struct Play
  {
    App a;
    Play(double after, double pace) { P().m_VideoPlayerVideo->pace = pace; at = 160 + after; }
    CVideoPlayer& P() { return a.P(); }
    double at;
    // true: from the picture; false: from the next key frame, as before
    bool FromPicture(int start = ACTION_PLAYER_FORWARD, int end = ACTION_PLAYER_PLAY)
    {
      a.Press(start);
      a.Shown(at);
      a.Press(end);
      const auto& s = P().seeks;
      const bool picture = std::abs(a.Picture() - at) < 1e-6 && s.size() == 1 && s[0].backward;
      const bool next = std::abs(a.Picture() - 170) < 1e-6 && s.size() == 1 && !s[0].backward;
      if (picture == next || !s[0].accurate || !s[0].sync || !s[0].trickplay)
      {
        std::cout << "neither: " << a.Picture() << std::endl;
        Check(false, "seek must select one valid destination");
      }
      return picture;
    }
  };
  // 36 pictures at 200 a second are 180 ms; 48 are 240
  Check(Play(1.5, 200).FromPicture(), "from the picture, 180 ms from its key frame");
  Check(!Play(2, 200).FromPicture(), "240 ms from it, at the next key frame");
  Check(Play(2, 400).FromPicture(), "... and from it with a decoder twice as fast");
  Check(Play(0, 48).FromPicture(), "a key frame on screen");
  Check(!Play(1.5, 0).FromPicture(), "the pace of the decoder is not known");
  {
    Play p(1.5, 200);
    p.a.Press(ACTION_PLAYER_FORWARD);
    p.a.Shown(p.at);
    p.P().SetTempo(1.2f);
    p.P().Handle();
    Check(p.P().seeks.size() == 1 && p.P().seeks[0].backward, "to play at another tempo, the same");
  }
  Check(Play(9, 24).FromPicture(ACTION_PLAYER_REWIND), "from a rewind always from the picture, as before");
  Check(Play(9, 24).FromPicture(ACTION_PLAYER_FORWARD, ACTION_PAUSE), "and to a pause");
  {
    Play p(1.5, 200);
    p.P().m_processInfo->interlaced = true;
    Check(!p.FromPicture(), "a video of fields");
    Play q(1.5, 200);
    q.P().m_timeline.jumps = true;
    Check(!q.FromPicture(), "a file whose times jump");
    Play d(1.5, 200);
    d.P().m_pInputStream->disc = true;
    Check(!d.FromPicture(), "a disc, which seeks in its own way");
    Play n(1.5, 200);
    std::static_pointer_cast<CDVDDemuxFFmpeg>(n.P().m_pDemuxer)->index = false;
    Check(!n.FromPicture(), "a file without an index");
    Play o(1.5, 200);
    o.P().m_pDemuxer = std::make_shared<Demuxer>();
    Check(!o.FromPicture(), "a demuxer that is not FFmpeg's");
    Play f(1.5, 200);
    f.P().m_CurrentVideo.hint.fpsrate = 0;
    Check(!f.FromPicture(), "no frame rate");
  }
  {
    // where the file is read from: 1.5 MB from the key frame to the picture, and 180 ms to decode it
    const auto read = [](double cacheFrom, uint32_t rate, double after = 1.5, double pace = 200)
    {
      Play p(after, pace);
      p.P().m_pInputStream->cacheFrom = cacheFrom;
      p.P().m_cacheReadRate = rate;
      return p.FromPicture();
    };
    Check(!read(NAN, 1000000000), "how the file is read is not known");
    Check(read(160e6, 0), "the cache holds the key frame before");
    Check(!read(161e6, 1000000000), "only the next key frame is in the cache: nothing is asked for again");
    Check(read(171e6, 100000000), "neither is: 15 ms more to read what is before the picture");
    Check(!read(171e6, 50000000), "... and 30 ms more are too many");
    Check(!read(171e6, 0), "... or are not known");
  }
  // Exercise the real resume alignment from the speed message. The renderer
  // supplies a measured interval, but the player decides whether to use it.
  for (int which = 0; which < 8; ++which)
  {
    App a;
    auto& p = a.P();
    auto& render = p.m_renderManager;
    a.Press(ACTION_PAUSE);
    const double before = p.m_clock.at;
    render.back = 8000.0;
    if (which == 1) p.m_clockAligned = true;
    if (which == 2) p.m_pInputStream->live = true;
    if (which == 3) p.m_CurrentVideo.id = -1;
    if (which == 4) render.back.reset();
    if (which == 5) render.back = -500.0;
    if (which == 6) render.back = 0.0;
    a.Press(which == 7 ? ACTION_PLAYER_FORWARD : ACTION_PLAYER_PLAY);
    const bool ask = which == 0 || (which >= 4 && which <= 6);
    const char* names[] = {"align once before restarting the clock", "already aligned", "live",
                           "no video", "no timing", "negative adjustment", "on time", "fast forward"};
    Check(render.calls == (ask ? 1 : 0) && (!ask || render.asked == before) &&
              p.m_clock.at == before - (which == 0 ? 8000.0 : 0.0),
          names[which]);
  }
  { // the pace of the decoder
    using Clock = PFP::CPace::Clock;
    PFP::CPace pace;
    Clock::time_point now{std::chrono::hours(1)};
    const auto give = [&](int pictures, double perSecond)
    {
      for (int i = 0; i < pictures; ++i)
        pace.Picture(now += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / perSecond)));
    };
    give(20, 24);
    Check(pace.Best() == 0, "less than a second of pictures tells no pace");
    give(100, 24);
    Check(std::abs(pace.Best() - 24) < .5, "playing");
    give(16, 2000);
    give(100, 24);
    Check(pace.Best() < 24 + 17, "sixteen pictures at once, as a decoder with threads gives them, are no pace");
    give(600, 192);
    Check(std::abs(pace.Best() - 192) < 2, "at eight times the speed");
    now += std::chrono::seconds(60);
    give(100, 24);
    Check(std::abs(pace.Best() - 192) < 2, "the best is kept over a pause");
    pace.Reset();
    Check(pace.Best() == 0, "another video starts again");
  }
  std::cout << "PAUSEDSEEK: " << checks << " checks, " << failed << " failed" << std::endl;
  return failed != 0;
}
''')
