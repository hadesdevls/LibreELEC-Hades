/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A Blu-ray whose playlist has ended and whose program (BD-J) takes its time to go on: the read of the disc
 *  (CDVDInputStreamBluray::ReadDisc(), cut out by discread_gen.py) asks again until it does, without keeping a core
 *  busy or the lock of libbluray from the program. The disc, its program and the clock are of this file: a read costs
 *  20 us, and the program goes on some time after the first read that found the end, which is what tells it.
 */
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

using namespace std::chrono_literals;

static int failures = 0, checks = 0;
static void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
    std::printf("FAIL: %s\n", what.c_str());
  failures += !ok;
}

enum
{
  BD_EVENT_NONE,
  BD_EVENT_SEEK,
  BD_EVENT_TITLE,
  BD_EVENT_ANGLE,
  BD_EVENT_PLAYLIST,
  BD_EVENT_PLAYITEM,
  BD_EVENT_STILL_TIME,
  BD_EVENT_END_OF_TITLE,
  BD_EVENT_IDLE,
  BD_EVENT_DISCONTINUITY
};
struct BD_EVENT
{
  uint32_t event{BD_EVENT_NONE}, param{0};
};

// the world: its time in us, how often the disc was read, when it heard of the end, and what comes when
static int64_t now, heard, first, second;
static int reads, locked, withLock;
static std::function<int(BD_EVENT&)> Disc;
static std::function<void()> Slept;

namespace KODI::TIME
{
static void Sleep(std::chrono::milliseconds ms)
{
  withLock += locked != 0;
  now += ms.count() * 1000;
  if (Slept)
    Slept();
}
} // namespace KODI::TIME

struct Lock
{
  void lock() { ++locked; }
  void unlock() { --locked; }
};
struct BLURAY
{
};
static uint64_t bd_tell_time(BLURAY*) { return 0; }
// (the read of a film without its menus is not of this test)
static int bd_read(BLURAY*, unsigned char*, int) { return -1; }
static int bd_get_event(BLURAY*, BD_EVENT*) { return 0; }
static int bd_read_ext(BLURAY*, unsigned char*, int, BD_EVENT* event)
{
  withLock += locked != 0;
  now += 20;
  ++reads;
  if (reads == 1)
    first = now;
  if (reads == 2)
    second = now;
  const int got = reads > 50000 ? 6144 : Disc(*event); // (a read without end ends)
  if (!got && event->event == BD_EVENT_NONE && heard < 0)
    heard = now;
  return got;
}

struct Jump
{
  void Event(uint32_t, std::chrono::steady_clock::time_point) {}
  void Data() {}
};

class CDVDInputStreamBluray
{
public:
  int ReadDisc(uint8_t* buf, int buf_size);
  enum { HOLD_NONE, HOLD_HELD, HOLD_DATA, HOLD_STILL, HOLD_ERROR } m_hold{HOLD_NONE};
  bool m_aborted{false};

private:
  bool HasGivenUpReading() const { return false; }
  bool NextEvent() { return false; }
  void StampBdjPending() {}
  void TellMenuPages() {}
  bool KeepStreamsAtJoin(int, bool) { return false; }
  void LetGoAtJump() {}
  void ProcessEvent() { m_event.event = BD_EVENT_NONE; }
  void WaitForBdjPresentation() {}
  void WaitForMenuPages() {}
  BLURAY* m_bd{nullptr};
  bool m_navmode{true}, m_readInFlight{false}, m_menuReading{false};
  int m_dispTimeBeforeRead{0};
  unsigned int m_readErrors{0};
  uint64_t m_readPos{0};
  Lock m_eventLock;
  BD_EVENT m_event;
  std::vector<int> m_taken;
  Jump m_jump;
  std::chrono::steady_clock::time_point m_bdjWaitSince{};
  // (of a film without its menus)
  struct Player
  {
    void OnDiscNavResult(void*, int) {}
  } m_playerIs, *m_player{&m_playerIs};
  std::vector<uint8_t> m_heldBytes;
  bool m_directJoin{false};
  int m_directJoinParam{0};
  std::atomic<int> m_playItem{0};
};

struct CLog
{
  template<typename... A> static void Log(int, const char*, A&&...) {}
};
constexpr int LOGDEBUG = 0, LOGINFO = 1, LOGWARNING = 2, LOGERROR = 3;

#include "discread_cut.h"

static void New(std::function<int(BD_EVENT&)> disc)
{
  now = first = second = 0;
  heard = -1;
  reads = locked = withLock = 0;
  Disc = std::move(disc);
  Slept = nullptr;
}

int main()
{
  uint8_t buffer[6144];
  {
    New([](BD_EVENT&) { return 6144; });
    CDVDInputStreamBluray in;
    Check(in.ReadDisc(buffer, 6144) == 6144 && reads == 1 && now == 20, "a film that plays: read at once");
  }
  for (const int after : {0, 3, 40, 2000, 60000}) // ms that the program takes to go on
  {
    New([after](BD_EVENT&) { return heard >= 0 && now >= heard + after * 1000 ? 6144 : 0; });
    CDVDInputStreamBluray in;
    const int got = in.ReadDisc(buffer, 6144);
    const std::string say = std::to_string(after) + " ms to go on: ";
    std::printf("%s%d reads, %.2f ms\n", say.c_str(), reads, now / 1000.0);
    Check(got == 6144 && now <= heard + after * 1000 + 5040, say + "what it plays next is read within 5 ms");
    Check(reads <= after / 5 + 3, say + "it is asked every 5 ms, not without end");
    Check(withLock == 0, say + "it reads and waits without the lock of the events");
    Check(second - first == 20, say + "the read that follows the end is not kept waiting");
  }
  {
    // the program goes to another playlist: the player is told
    New([](BD_EVENT& e) {
      if (heard >= 0 && now >= heard + 30000)
        e.event = BD_EVENT_PLAYLIST;
      return 0;
    });
    CDVDInputStreamBluray in;
    Check(in.ReadDisc(buffer, 6144) == 0 && in.m_hold == CDVDInputStreamBluray::HOLD_HELD && now <= heard + 35040,
          "another playlist: held for the player");
  }
  {
    // the player is stopped meanwhile
    New([](BD_EVENT&) { return 0; });
    CDVDInputStreamBluray in;
    Slept = [&in] { in.m_aborted = now >= 100000; };
    Check(in.ReadDisc(buffer, 6144) == -1 && now <= 105040, "stopped while the program does nothing: it ends");
  }
  std::printf("DISC READ %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
