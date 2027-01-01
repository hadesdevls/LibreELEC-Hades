/*
 *  Copyright (C) 2026 Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A seek or a chapter that was asked for is never lost to one that the player makes by itself: to catch up
 *  in fast forward, to go back to playing from it, when the sound runs dry, over a cut or a commercial break
 *  (the code of CVideoPlayer and of its message queue, cut out by ownseek_gen.py).
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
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

constexpr int LOGDEBUG = 0, LOGINFO = 1, LOGWARNING = 2, LOGFATAL = 3;
constexpr double DVD_NOPTS_VALUE = -4611686018427387904.0;
constexpr int DVD_PLAYSPEED_PAUSE = 0, DVD_PLAYSPEED_NORMAL = 1000;
constexpr int CACHESTATE_DONE = 0;
struct CLog
{
  template<typename... A> static void Log(A&&...) {}
};
struct StringUtils
{
  static int MillisecondsToTimeString(std::chrono::milliseconds) { return 0; }
};
struct CCriticalSection
{
  std::recursive_mutex m;
  static inline int depth = 0;
  void lock() { m.lock(); ++depth; }
  void unlock() { --depth; m.unlock(); }
};
struct CEvent
{
  static inline int atInsertion = 0;
  explicit CEvent(bool) {}
  void Set() { atInsertion = CCriticalSection::depth; }
  void Reset() {}
  bool Wait(std::chrono::milliseconds) { return false; }
};
struct CDVDMsg
{
  enum Message { NONE, DEMUXER_PACKET, PLAYER_SEEK, PLAYER_SEEK_CHAPTER, PLAYER_SET_STATE, PLAYER_OPENFILE,
                 PLAYER_REFRESH, PLAYER_SETSPEED, VIDEO_DRAIN, GENERAL_RESYNC, OTHER };
  Message type;
  explicit CDVDMsg(Message t) : type(t) {}
  virtual ~CDVDMsg() = default;
  bool IsType(Message t) const { return t == type; }
};
constexpr unsigned int SYNCSOURCE_ANY = 0x08;
struct CDVDMsgGeneralSynchronize
{
  bool Wait(std::chrono::milliseconds, unsigned int) { std::abort(); }
};
struct DemuxPacket
{
  int iSize, iStreamId, iGroupId;
  int64_t demuxerId;
  bool m_inputDropped;
};
struct CDVDMsgDemuxerPacket : CDVDMsg
{
  DemuxPacket* GetPacket() { std::abort(); }
  bool GetPacketDrop() { std::abort(); }
};
#include "ownseek_queue.h"
void CDVDMessageQueue::UpdateTimeFront() {}
void CDVDMessageQueue::UpdateTimeBack() {}
int CDVDMessageQueue::GetLevel(bool) const { return 0; }

struct IDVDStreamPlayer
{
  enum { SYNC_STARTING, SYNC_WAITSYNC, SYNC_INSYNC };
};

struct CVideoPlayer
{
  CDVDMessageQueue m_messenger{"player"};
  std::function<void()> onClock; // what comes from another thread while the seek is being put together
  struct Clock
  {
    CVideoPlayer& p;
    double GetClock()
    {
      p.Arrives();
      return 60000000.0;
    }
  } m_clock{*this};
  void Arrives()
  {
    if (onClock)
      std::exchange(onClock, nullptr)();
  }
  struct { double lastseekpts = 0, lastpts = 0; } m_SpeedState;
  struct { double time_offset = 0; } m_State;
  struct { int id = 0; bool inited = true; int syncState = IDVDStreamPlayer::SYNC_INSYNC; } m_CurrentAudio, m_CurrentVideo;
  struct Audio { int GetLevel() const { return 0; } } audio, *m_VideoPlayerAudio = &audio;
  struct Video
  {
    bool IsRewindStalled() const { return false; }
    double GetCurrentPts() const { return 59000000.0; }
  } video, *m_VideoPlayerVideo = &video;
  struct { int resyncs = 0; } m_sourceRead;
  struct
  {
    std::chrono::milliseconds last{-1};
    int action = 0;
    void SetLastEditTime(std::chrono::milliseconds t) { last = t; }
    void ResetLastEditTime() { last = -1ms; }
    void SetLastEditActionType(int a) { action = a; }
  } m_Edl;
  struct Edit { int action = 7; } e, *edit = &e;
  int m_playSpeed = 4 * DVD_PLAYSPEED_NORMAL, flushes = 0;
  bool m_error = false, m_bAbortRequest = false, atEnd = false;
  CVideoPlayer() { m_messenger.Init(); }
  void FlushBuffers(double, bool, bool) { ++flushes; }
  double GetUpdatedTime() { Arrives(); return 59000; }
  bool GoesOnFromPicture() { Arrives(); return true; }
  bool IsNearStreamEnd(std::chrono::milliseconds) { Arrives(); return atEnd; }
  std::chrono::milliseconds GetSourceStreamLength() { return 1h; }
  void SetCaching(int) {}
  void Stall(int videoLevel);
  void CatchUp(double error, bool demuxerCatchingUp);
  void Back(int speed);
  bool QueueAutoSceneSkip(std::chrono::milliseconds seekTime);
  void Cut(std::chrono::milliseconds seek);
  void Break(std::chrono::milliseconds seek);
  bool Makes(const std::shared_ptr<CDVDMsg>& pMsg);
  // CVideoPlayer::HandleMessages(), as to what it makes: the seeks and chapters, or what comes with them
  std::vector<std::shared_ptr<CDVDMsg>> Handle()
  {
    std::vector<std::shared_ptr<CDVDMsg>> made;
    std::shared_ptr<CDVDMsg> msg;
    while (m_messenger.Get(msg, 0ms) == MSGQ_OK)
      if (Makes(msg) || msg->IsType(CDVDMsg::PLAYER_OPENFILE) || msg->IsType(CDVDMsg::PLAYER_SET_STATE))
        made.push_back(msg);
    return made;
  }
};
#include "ownseek_cut.h"

struct Own
{
  const char* name;
  std::function<void(CVideoPlayer&)> run;
  double time;
};

int main()
{
  const Own owns[] = {
      {"to catch up in fast forward", [](CVideoPlayer& p) { p.CatchUp(5000, false); }, 61000},
      {"back from fast forward", [](CVideoPlayer& p) { p.Back(DVD_PLAYSPEED_NORMAL); }, 59000},
      {"when the sound runs dry", [](CVideoPlayer& p) { p.Stall(80); }, 59000},
      {"over a cut", [](CVideoPlayer& p) { p.Cut(90s); }, 90000},
      {"over a commercial break", [](CVideoPlayer& p) { p.m_Edl.last = 90s; p.Break(90s); }, 90000},
  };
  struct Asked
  {
    const char* name;
    std::vector<CDVDMsg::Message> put;
    int priority{0};
  };
  const Asked askeds[] = {{"a seek", {CDVDMsg::PLAYER_SEEK}},
                          {"a chapter", {CDVDMsg::PLAYER_SEEK_CHAPTER}},
                          {"a bookmark", {CDVDMsg::PLAYER_SET_STATE, CDVDMsg::PLAYER_SEEK}},
                          {"what a disc had kept", {CDVDMsg::PLAYER_SET_STATE}},
                          {"another file", {CDVDMsg::PLAYER_OPENFILE}},
                          {"a seek before the others", {CDVDMsg::PLAYER_SEEK}, 1}};
  Check("every seek of the player's own is put this way", OWN_SEEKS == 4);
  for (const Own& own : owns)
  {
    const std::string name = own.name;
    {
      CVideoPlayer p;
      own.run(p);
      Check(name + ": it is put with nothing else in the queue, under one lock with the check",
            p.m_messenger.GetPacketCount(CDVDMsg::PLAYER_SEEK) == 1 && CEvent::atInsertion >= 2);
      const auto made = p.Handle();
      const auto seek = made.size() == 1 ? std::dynamic_pointer_cast<CDVDMsgPlayerSeek>(made[0]) : nullptr;
      Check(name + ": it is made, to where it goes", seek && seek->IsOwn() && std::fabs(seek->GetTime() - own.time) < 1.0);
    }
    for (const Asked& asked : askeds)
      for (int when = 0; when < (asked.priority ? 2 : 3); ++when)
      {
        CVideoPlayer p;
        std::shared_ptr<CDVDMsg> last;
        const auto arrives = [&]
        {
          for (const auto type : asked.put)
          {
            last = type == CDVDMsg::PLAYER_SEEK
                       ? std::make_shared<CDVDMsgPlayerSeek>(CDVDMsgPlayerSeek::CMode{.time = 1234})
                       : std::make_shared<CDVDMsg>(type);
            p.m_messenger.Put(last, asked.priority);
          }
        };
        const std::string at = name + ", " + asked.name +
                               (when == 0 ? " waiting" : when == 1 ? " coming meanwhile" : " coming after it");
        const double before = p.m_SpeedState.lastseekpts;
        if (when == 0)
          arrives();
        else if (when == 1)
          p.onClock = arrives;
        own.run(p);
        // the cut and the break look for the end of the file before their message only
        if (when == 1 && !last)
          Check(at + ": the test never sent it", false);
        const bool put = when == 2;
        Check(at + ": what the player notes of its own seek is as it was made",
              (p.m_sourceRead.resyncs == 1) == (put && name.starts_with("when")) &&
                  (p.m_SpeedState.lastseekpts != before) == (put && name.starts_with("to catch")) &&
                  (p.m_Edl.last == 90s) == (put && name.starts_with("over")));
        if (when == 0)
          Check(at + ": the buffers are not flushed for nothing", p.flushes == 0);
        if (when == 2)
          arrives();
        const auto made = p.Handle();
        Check(at + ": what was asked for is made, and nothing in its place",
              !made.empty() && made.back() == last &&
                  // (its own seek is made before another file, or before what a disc had kept, that come after it)
                  ((when == 2 && !p.m_messenger.HasPendingSeek() && !last->IsType(CDVDMsg::PLAYER_SEEK) &&
                    !last->IsType(CDVDMsg::PLAYER_SEEK_CHAPTER)) ||
                   std::none_of(made.begin(), made.end(),
                                [](const auto& m)
                                {
                                  const auto seek = std::dynamic_pointer_cast<CDVDMsgPlayerSeek>(m);
                                  return seek && seek->IsOwn();
                                })));
      }
  }
  {
    // fast forward left just after it put a seek to catch up: that one does not set the clock again
    CVideoPlayer p;
    p.CatchUp(5000, false);
    p.Back(DVD_PLAYSPEED_NORMAL);
    const auto made = p.Handle();
    const auto seek = made.size() == 1 ? std::dynamic_pointer_cast<CDVDMsgPlayerSeek>(made[0]) : nullptr;
    Check("back from fast forward takes the place of a seek to catch up",
          seek && seek->GetSync() && seek->GetAccurate() && std::fabs(seek->GetTime() - 59000) < 1.0);
  }
  {
    CVideoPlayer p;
    p.atEnd = true;
    Check("a cut to the end of the file ends the playback", p.QueueAutoSceneSkip(90s) && p.m_bAbortRequest && !p.m_error &&
                                                                !p.m_messenger.HasPendingSeek());
    p.m_messenger.End();
    p.atEnd = false;
    Check("a closed queue takes no seek", !p.QueueAutoSceneSkip(90s));
  }
  std::printf("OWN SEEK %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
