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
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
using namespace std::chrono_literals;
constexpr int LOGWARNING = 1, LOGFATAL = 2, DVD_NOPTS_VALUE = -1;
struct CLog { template<class... T> static void Log(T...) {} };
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
  enum Message { NONE, DEMUXER_PACKET, PLAYER_SEEK, PLAYER_SEEK_CHAPTER, PLAYER_SET_STATE, OTHER };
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
@HEADER@
@QUEUE@
@CHECKS@
void CDVDMessageQueue::UpdateTimeFront() {}
void CDVDMessageQueue::UpdateTimeBack() {}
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
};
@REOPEN@
int main()
{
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
  assert(q.Get(msg, 0ms) == MSGQ_OK && msg->IsType(CDVDMsg::PLAYER_SEEK));
  auto seek = std::static_pointer_cast<CDVDMsgPlayerSeek>(msg);
  assert(seek->GetTime() == 180000 && seek->GetAccurate() && seek->GetBackward() &&
         seek->GetTrickPlay() && seek->GetSync());
  assert(q.Get(msg, 0ms) == MSGQ_TIMEOUT);
  printf("SUBTITLE REFRESH PASSED: %d arrival cases, 7 no-seek paths, 1 fallback\n", count);
}
"""
parts = {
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
