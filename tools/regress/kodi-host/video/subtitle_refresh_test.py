#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Drive the reviewed player's reopen path and both lists of its message queue."""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(sys.argv[1]) / "xbmc/cores/VideoPlayer"


def section(name, begin, end=None):
    src = (root / name).read_text()
    pos = src.index(begin)
    return src[pos:src.index(end, pos) if end else None]


test = r"""
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
using namespace std::chrono_literals;
struct CSeekTrace { static double Time(double value) { return value; } };
constexpr int LOGINFO = 0, LOGWARNING = 1, LOGFATAL = 2, DVD_NOPTS_VALUE = -1;
struct CLog
{
  static void Log(int, const char*, double, long) {}
  static inline int audio = 0, video = 0;
  static void Log(int level, const char* message, const std::string& owner)
  {
    if (level == LOGWARNING && std::string(message) == "CDVDMessageQueue({})::Put MSGQ_NOT_INITIALIZED")
    {
      if (owner == "audio") ++audio;
      if (owner == "video") ++video;
    }
  }
};
struct CCriticalSection
{
  std::recursive_mutex m;
  static inline thread_local int depth = 0;
  void lock() { m.lock(); ++depth; }
  void unlock() { --depth; m.unlock(); }
};
struct CEvent
{
  static inline thread_local int atInsertion = 0;
  explicit CEvent(bool) {}
  void Set() { atInsertion = CCriticalSection::depth; }
  void Reset() {}
  bool Wait(std::chrono::milliseconds) { return false; }
};
struct CDVDMsg
{
  enum Message { NONE, DEMUXER_PACKET, PLAYER_SEEK, PLAYER_SEEK_CHAPTER, PLAYER_SET_STATE, PLAYER_STARTED,
                 PLAYER_OPENFILE, PLAYER_REFRESH, GENERAL_RESYNC, GENERAL_FLUSH, VIDEO_DRAIN, OTHER };
  Message type;
  explicit CDVDMsg(Message t) : type(t) {}
  virtual ~CDVDMsg() = default;
  bool IsType(Message t) const { return t == type; }
};
// This test only puts control messages on the queue. A packet read
// or a wait on an audio drain here would be a regression.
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
@SEEK@
@REFRESH@
@HEADER@
@STEP@
@QUEUE@
@CHECKS@
void CDVDMessageQueue::UpdateTimeFront() {}
void CDVDMessageQueue::UpdateTimeBack() {}

struct CDVDMsgBool : CDVDMsg
{
  bool value;
  CDVDMsgBool(Message type, bool sync) : CDVDMsg(type), value(sync) {}
};
struct CDVDMsgDouble : CDVDMsg
{
  double value;
  CDVDMsgDouble(Message type, double t) : CDVDMsg(type), value(t) {}
};
struct AudioPlayer
{
  virtual bool IsInited() const = 0;
  virtual void SendMessage(std::shared_ptr<CDVDMsg>, int) = 0;
};
struct CVideoPlayerAudio : AudioPlayer
{
  CDVDMessageQueue m_messageQueue{"audio"};
  struct Sink { int aborted = 0; void AbortAddPackets() { ++aborted; } } m_audioSink;
  void Flush(bool);
@AUDIO_SEND@
};
@AUDIO_FLUSH@
struct CVideoPlayerVideo
{
  CDVDMessageQueue m_messageQueue{"video"};
  struct Progress { void Asked(std::chrono::steady_clock::time_point) { std::abort(); } } m_drainProgress;
  struct Info { int level = 75; void SetLevelVQ(int n) { level = n; } } m_processInfo;
  bool m_bAbortOutput = false;
  bool IsInited() const;
  void SendMessage(std::shared_ptr<CDVDMsg>, int);
  void Flush(bool);
};
@VIDEO_SEND@
@VIDEO_FLUSH@
// There are no packets in this test.
int CDVDMessageQueue::GetLevel(bool) const { return 0; }
struct IDVDStreamPlayer { enum { SYNC_INSYNC }; };
struct CCurrentStream
{
  enum { AV_SYNC_NONE };
  int id = -1, syncState = -1, avsync = -1;
  bool starttimePending = true;
};

bool CheckStreamMessages()
{
  struct Clock
  {
    void Discontinuity(double) {}
    double GetClock() const { return 12.5; }
  } m_clock;
  for (int mask = 0; mask < 4; ++mask)
    for (bool sync : {false, true})
    {
      CVideoPlayerAudio audio;
      CVideoPlayerVideo video;
      auto* m_VideoPlayerAudio = &audio;
      auto* m_VideoPlayerVideo = &video;
      auto* m_processInfo = &video.m_processInfo;
      CCurrentStream m_CurrentAudio, m_CurrentVideo;
      if (mask & 1) audio.m_messageQueue.Init();
      if (mask & 2) video.m_messageQueue.Init();
      CLog::audio = CLog::video = 0;
      @STREAM_FLUSH@
      assert(audio.m_audioSink.aborted == 1 && video.m_bAbortOutput && m_processInfo->level == 0);
      m_processInfo->level = 75;
      // An open queue remains a destination even when the ID is unset.
      const double clock = 25;
      auto broadcast = [&] {
        @BROADCAST@
      };
      broadcast();
      if (CLog::audio || CLog::video || m_processInfo->level != 0)
        return false;
      for (auto* queue : {&audio.m_messageQueue, &video.m_messageQueue})
      {
        if (!queue->IsInited()) continue;
        int priority = 0;
        std::shared_ptr<CDVDMsg> msg;
        assert(queue->Get(msg, 0ms, priority) == MSGQ_OK && priority == 1);
        assert(msg->IsType(CDVDMsg::GENERAL_FLUSH));
        assert(std::static_pointer_cast<CDVDMsgBool>(msg)->value == sync);
        priority = 0;
        assert(queue->Get(msg, 0ms, priority) == MSGQ_OK && priority == 1);
        assert(msg->IsType(CDVDMsg::GENERAL_RESYNC));
        assert(std::static_pointer_cast<CDVDMsgDouble>(msg)->value == clock);
        assert(queue->Get(msg, 0ms) == MSGQ_TIMEOUT);
        queue->End();
      }
      // A directed message to a closed queue must still report the failure.
      for (bool syncAudio : {false, true})
      {
        const bool syncVideo = !syncAudio;
        @DIRECTED@
      }
      if (CLog::audio != 1 || CLog::video != 1)
        return false;
      m_CurrentAudio.id = m_CurrentVideo.id = 0;
      broadcast();
      if (CLog::audio != 2 || CLog::video != 2)
        return false;
    }
  return true;
}

constexpr int STREAM_SOURCE_DEMUX = 1;
int STREAM_SOURCE_MASK(int value) { return value; }
struct SelectionStream { int source = STREAM_SOURCE_DEMUX, demuxerId = 0, id = 0; };

struct CVideoPlayer
{
  CDVDMessageQueue m_messenger{"video"};
  std::optional<std::string> m_seekStateTag;
  int m_CurrentSubtitle = 0;
  std::shared_ptr<CDVDMsg> request;
  int at = -1, priority = 0, reads = 0;
  bool cached = false, reread = false, opens = true;
  CVideoPlayer() { m_messenger.Init(); }
  void CloseStream(int, bool) {}
  bool OpenStream(int, int, int, int) { return opens; }
  void Send(int step)
  {
    assert(CCriticalSection::depth == 0);
    if (step == at)
      std::thread([this] { assert(m_messenger.Put(request, priority) == MSGQ_OK); }).join();
  }
  bool GiveBackSubtitles() { Send(1); return cached; }
  bool RereadSubtitleData() { ++reads; Send(2); return reread; }
  int GetUpdatedTime() { Send(3); return 180000; }
  void ReopenSubtitleStream(const SelectionStream&);
  CSeekLeftOut m_seekLeftOut;
  CCurrentStream m_CurrentVideo;
  struct Clock
  {
    double ms = 0;
    double GetAbsoluteClock() const { return ms * 1000; }
  } m_clock;
  void DropSeekLeftOut(const char*) { m_seekLeftOut.Take(); }
  void ApplySeekLeftOut();
  std::shared_ptr<CDVDMsg> Next()
  {
    std::shared_ptr<CDVDMsg> pMsg;
    @DISPATCH@
      return pMsg;
    }
    return {};
  }
};
@HELD@
@REOPEN@

void CheckPlaybackRefresh()
{
  // A later request wins in both queues, even if it overtakes the refresh.
  for (auto type : {CDVDMsg::PLAYER_SEEK, CDVDMsg::PLAYER_SEEK_CHAPTER,
                    CDVDMsg::PLAYER_SET_STATE, CDVDMsg::PLAYER_OPENFILE})
    for (int priority : {0, 1})
      for (int step = 0; step < 3; ++step)
      {
        CVideoPlayer p;
        p.request = std::make_shared<CDVDMsg>(type);
        p.at = step;
        p.priority = priority;
        p.Send(0);
        p.m_messenger.PutPlaybackRefresh(12000);
        p.Send(1);
        p.m_messenger.PutPlaybackRefresh(13000);
        p.Send(2);
        assert(p.Next() == p.request);
        assert(!p.Next());
      }

  CVideoPlayer p;
  auto& q = p.m_messenger;
  p.m_seekStateTag = "edition";
  q.PutPlaybackRefresh(100);
  assert(!p.Next() && p.m_seekStateTag == "edition");
  p.m_seekStateTag.reset();
  q.PutPlaybackRefresh(900);
  q.PutPlaybackRefresh(0);
  auto first = std::dynamic_pointer_cast<CDVDMsgPlayerSeek>(p.Next());
  assert(first && first->GetTime() == 0 && first->GetAccurate() && first->GetTrickPlay());
  assert(!p.Next());

  auto ticket = std::make_shared<int>(7);
  const CSeekLeftOut::Step hold{42000, false, false, 30000, 0, ticket};
  p.m_CurrentVideo.id = 0;
  for (int elapsed : {4999, 5000})
  {
    p.m_seekLeftOut.Keep(hold);
    p.m_clock.ms = elapsed;
    q.PutPlaybackRefresh(12000);
    auto msg = std::dynamic_pointer_cast<CDVDMsgPlayerSeek>(p.Next());
    assert(msg && msg->GetAccurate() && msg->GetSync() && !p.Next());
    if (elapsed == 4999)
    {
      assert(msg->GetTime() == 42000 && !msg->GetBackward() && !msg->GetRestore());
      assert(msg->GetOffset() == 30000 && msg->TakePending() == ticket && !msg->GetTrickPlay());
    }
    else
      assert(msg->GetTime() == 12000 && msg->GetTrickPlay() && !msg->TakePending());
    assert(!p.m_seekLeftOut.Kept());
  }
  p.m_CurrentVideo.syncState = IDVDStreamPlayer::SYNC_INSYNC;
  p.m_clock.ms = 150;
  p.m_seekLeftOut.Keep(hold);
  p.ApplySeekLeftOut();
  assert(p.m_seekLeftOut.Kept());
  auto step = std::dynamic_pointer_cast<CDVDMsgPlayerSeek>(p.Next());
  assert(step && !step->GetAccurate() && step->GetTime() == 42000 && step->TakePending() == ticket);
  assert(!p.m_seekLeftOut.Kept() && !p.Next());
  p.m_seekLeftOut.Keep(hold);
  p.ApplySeekLeftOut();
  p.DropSeekLeftOut("pause");
  assert(!p.Next());
}

int main()
{
  CheckPlaybackRefresh();
  if (!CheckStreamMessages())
    return 3;
  // A menu transition that does not restart the workers still needs their
  // acknowledgement. A seek restarting both must discard it.
  for (bool sync : {false, true})
  {
    CDVDMessageQueue m_messenger("player");
    m_messenger.Init();
    assert(m_messenger.Put(std::make_shared<CDVDMsg>(CDVDMsg::PLAYER_STARTED)) == MSGQ_OK);
    @FLUSH@
    assert(m_messenger.GetPacketCount(CDVDMsg::PLAYER_STARTED) == unsigned(!sync));
  }

  // A confirmed input wait must belong to this queue state. The last
  // delivered message can be in the worker's hands when the player checks.
  for (int priority : {0, 1})
  {
    CDVDMessageQueue video("video");
    video.Init();
    assert(!video.InputWaitConfirmed());
    std::shared_ptr<CDVDMsg> current;
    assert(video.Get(current, 1ms) == MSGQ_TIMEOUT);
    video.ConfirmInputWait();
    assert(video.InputWaitConfirmed());
    auto data = std::make_shared<CDVDMsg>(CDVDMsg::OTHER);
    std::thread([&] { assert(video.Put(data, priority) == MSGQ_OK); }).join();
    assert(!video.InputWaitConfirmed());
    video.ConfirmInputWait();
    assert(!video.InputWaitConfirmed());
    assert(video.Get(current, 0ms) == MSGQ_OK && current == data);
    assert(!video.InputWaitConfirmed());
    assert(video.Get(current, 1ms) == MSGQ_TIMEOUT);
    video.ConfirmInputWait();
    assert(video.InputWaitConfirmed());
    video.Flush();
    assert(!video.InputWaitConfirmed());
    video.ConfirmInputWait();
    video.Abort();
    assert(!video.InputWaitConfirmed());
    video.End();
    video.Init();
    assert(!video.InputWaitConfirmed());
  }
  struct OnRelease : CDVDMsg
  {
    CDVDMessageQueue& queue;
    int& count;
    bool closing;
    OnRelease(CDVDMessageQueue& owner, int& n, bool end)
      : CDVDMsg(CDVDMsg::OTHER), queue(owner), count(n), closing(end) {}
    ~OnRelease() override
    {
      assert(CCriticalSection::depth == 0);
      assert(queue.IsInited() != closing);
      if (closing)
        assert(queue.Put(std::make_shared<CDVDMsg>(CDVDMsg::OTHER)) == MSGQ_NOT_INITIALIZED);
      ++count;
    }
  };
  for (int priority : {0, 1})
  {
    CDVDMessageQueue owner("video");
    int releases = 0;
    owner.Init();
    auto keep = std::make_shared<CDVDMsg>(CDVDMsg::PLAYER_SET_STATE);
    assert(owner.Put(keep, priority) == MSGQ_OK);
    assert(owner.Put(std::make_shared<OnRelease>(owner, releases, false), priority) == MSGQ_OK);
    owner.Flush(CDVDMsg::OTHER);
    assert(releases == 1);
    std::shared_ptr<CDVDMsg> last = std::make_shared<OnRelease>(owner, releases, false);
    assert(owner.Get(last, 0ms) == MSGQ_OK && last == keep);
    assert(releases == 2);
    last = std::make_shared<OnRelease>(owner, releases, false);
    assert(owner.Get(last, 0ms) == MSGQ_TIMEOUT && last && releases == 2);
    last.reset();
    assert(owner.Put(std::make_shared<OnRelease>(owner, releases, true), priority) == MSGQ_OK);
    owner.End();
    assert(releases == 4);
    owner.Init();
    assert(owner.Get(last, 0ms) == MSGQ_TIMEOUT);
  }
  int count = 0;
  for (auto type : {CDVDMsg::PLAYER_SEEK, CDVDMsg::PLAYER_SEEK_CHAPTER, CDVDMsg::PLAYER_SET_STATE})
    for (int priority : {0, 1})
      for (int step = 0; step <= 4; ++step)
      {
        CVideoPlayer p;
        p.request = std::make_shared<CDVDMsg>(type);
        p.at = step;
        p.priority = priority;
        p.Send(0);
        p.ReopenSubtitleStream({});
        p.Send(4);
        assert(p.reads == (step >= 2 ? 1 : 0));
        auto& q = p.m_messenger;
        std::shared_ptr<CDVDMsg> out;
        assert(q.Get(out, 0ms) == MSGQ_OK);
        if (step == 4)
        {
          // A later request still owns its original priority.
          assert((out == p.request) == (priority > 0));
          assert(q.Get(out, 0ms) == MSGQ_OK);
          assert((out == p.request) == (priority == 0));
        }
        else if (out != p.request || q.Get(out, 0ms) != MSGQ_TIMEOUT)
          return 2;
        assert(q.Get(out, 0ms) == MSGQ_TIMEOUT);
        ++count;
      }
  for (int path = 0; path < 7; ++path)
  {
    CVideoPlayer p;
    auto& q = p.m_messenger;
    if (path == 0) p.cached = true;
    if (path == 1) p.reread = true;
    if (path == 2) p.opens = false;
    if (path == 3) p.m_seekStateTag = "edition";
    if (path == 4) q.Abort();
    if (path == 5) q.End();
    p.ReopenSubtitleStream({path == 6 ? 2 : STREAM_SOURCE_DEMUX});
    assert(q.GetPacketCount(CDVDMsg::PLAYER_SEEK) == 0);
    assert(q.GetPacketCount(CDVDMsg::PLAYER_REFRESH) == 0);
  }
  CVideoPlayer p;
  auto& q = p.m_messenger;
  auto other = std::make_shared<CDVDMsg>(CDVDMsg::OTHER);
  assert(q.Put(other) == MSGQ_OK);
  p.ReopenSubtitleStream({});
  // The last check and Put share the same outer queue lock.
  assert(CEvent::atInsertion >= 2);
  std::shared_ptr<CDVDMsg> msg;
  assert(q.Get(msg, 0ms) == MSGQ_OK && msg == other);
  assert(q.GetPacketCount(CDVDMsg::PLAYER_REFRESH) == 1);
  msg = p.Next();
  assert(msg && msg->IsType(CDVDMsg::PLAYER_SEEK));
  auto seek = std::static_pointer_cast<CDVDMsgPlayerSeek>(msg);
  assert(seek->GetTime() == 180000 && seek->GetAccurate() && seek->GetBackward() &&
         seek->GetTrickPlay() && seek->GetSync());
  assert(q.Get(msg, 0ms) == MSGQ_TIMEOUT);
  printf("SUBTITLE REFRESH PASSED: %d arrival cases, 7 no-seek paths, 1 fallback\n", count);
}
"""
parts = {
    "@AUDIO_SEND@": section("VideoPlayerAudio.h", "  bool IsInited() const override",
                            "  void FlushMessages() override"),
    "@AUDIO_FLUSH@": section("VideoPlayerAudio.cpp", "void CVideoPlayerAudio::Flush(bool sync)",
                             "bool CVideoPlayerAudio::AcceptsData()"),
    "@VIDEO_SEND@": section("VideoPlayerVideo.cpp", "bool CVideoPlayerVideo::IsInited() const",
                            "inline void CVideoPlayerVideo::SendMessageBack"),
    "@VIDEO_FLUSH@": section("VideoPlayerVideo.cpp", "void CVideoPlayerVideo::Flush(bool sync)",
                             "void CVideoPlayerVideo::ProcessOverlays"),
    "@STREAM_FLUSH@": section("VideoPlayer.cpp", "  m_VideoPlayerAudio->Flush(sync);",
                              "  m_VideoPlayerSubtitle->Flush();"),
    "@DIRECTED@": section("VideoPlayer.cpp", "    if (syncAudio)\n    {",
                          "    else if (video && audio && !deferNoPts)"),
    "@BROADCAST@": section("VideoPlayer.cpp", "      m_clock.Discontinuity(clock);\n      m_CurrentAudio.syncState",
                           "      m_clockAligned = true;"),
    "@FLUSH@": section("VideoPlayer.cpp", "if (sync)\n      m_messenger.Flush(CDVDMsg::PLAYER_STARTED);",
                      "// we should now wait for init cache"),
    "@STEP@": section("SeekLeftOut.h", "class CSeekLeftOut"),
    "@REFRESH@": section("DVDMessage.h", "class CDVDMsgPlayerRefresh :", "class CDVDMsgPlayerSetAudioStream"),
    "@HELD@": section("VideoPlayer.cpp", "void CVideoPlayer::ApplySeekLeftOut()",
                     "IDVDStreamPlayer* CVideoPlayer::GetStreamPlayer"),
    "@DISPATCH@": section("VideoPlayer.cpp", "while (m_messenger.Get(pMsg, 0ms) == MSGQ_OK)",
                         "// Hades: the edition state of a bookmark"),
    "@SEEK@": section("DVDMessage.h", "class CDVDMsgPlayerSeek :", "class CDVDMsgPlayerSeekChapter"),
    "@HEADER@": section("DVDMessageQueue.h", "struct DVDMessageListItem"),
    "@QUEUE@": section("DVDMessageQueue.cpp", "CDVDMessageQueue::CDVDMessageQueue(",
                      "CEvent& CDVDMessageQueue::PrepareMessageWait()"),
    "@CHECKS@": section("DVDMessageQueue.cpp", "unsigned CDVDMessageQueue::GetPacketCount(",
                       "bool CDVDMessageQueue::IsEmpty()"),
    "@REOPEN@": section("VideoPlayer.cpp", "void CVideoPlayer::ReopenSubtitleStream(",
                       "bool CVideoPlayer::RereadSubtitleData()"),
}
for name, part in parts.items():
    test = test.replace(name, part)
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "refresh"
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-O1", "-pthread",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-x", "c++", "-", "-o", str(exe)], input=test, text=True, check=True)
    sys.exit(subprocess.run([str(exe)], timeout=10).returncode)
