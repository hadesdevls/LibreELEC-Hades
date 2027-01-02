/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A Blu-ray whose playlist has ended and whose program (BD-J) takes its time to go on: the read of the disc
 *  (CDVDInputStreamBluray::ReadDisc(), cut out by discread_gen.py) asks again until it does, without keeping a core
 *  busy or the lock of libbluray from the program. The disc, its program and the clock are of this file: a read costs
 *  20 us, and the program goes on some time after the first read that found the end, which is what tells it.
 *
 *  And the same end where libbluray holds it for the program until its picture is shown, seconds after it was read
 *  (WaitForBdjPresentation(), and of the player ReleaseBdjPresented(), ReleaseAllBdjPresented() and
 *  IsDiscReadInTheWay(), cut out too): a pause, a seek or another file asked for meanwhile is not kept waiting, and the
 *  program is not told that the film ended.
 */
#define HAVE_LIBBLURAY
#define BD_BDJ_PRESENTATION_TIMING 1
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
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
// what libbluray holds for the program (the numbers of it), and when each was told
static std::deque<uint32_t> held;
static std::vector<int64_t> told;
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

// (the clock of the system, from here on: that of the world)
struct WorldClock
{
  using duration = std::chrono::steady_clock::duration;
  using time_point = std::chrono::steady_clock::time_point;
  static time_point now() { return time_point{1h + std::chrono::microseconds(::now)}; }
};
namespace std::chrono
{
using world_clock = ::WorldClock;
}
#define steady_clock world_clock

struct Lock
{
  void lock() { ++locked; }
  void unlock() { --locked; }
};
struct BLURAY
{
};
static uint64_t bd_tell_time(BLURAY*) { return 0; }
static uint32_t bd_bdj_pending_seq(BLURAY*) { return held.empty() ? 0 : held.back(); }
static void bd_bdj_release(BLURAY*, uint32_t upto)
{
  for (; !held.empty() && held.front() <= upto; held.pop_front())
    told.push_back(now);
}
static void bd_bdj_release_all(BLURAY* bd) { bd_bdj_release(bd, UINT32_MAX); }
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

struct CLog
{
  template<typename... A> static void Log(int level, const char*, A&&...) { warnings += level == 2; }
  static inline int warnings{0};
};
constexpr int LOGDEBUG = 0, LOGINFO = 1, LOGWARNING = 2, LOGERROR = 3;

// (DVDInputStreamNavigator.h)
constexpr int NAVRESULT_HOLD = 4;
constexpr uint32_t BD_EVENT_BDJ_PRESENTATION_STAMP = 1000;
struct IVideoPlayer
{
  virtual ~IVideoPlayer() = default;
  virtual int OnDiscNavResult(void*, int) { return 0; }
};
struct CDVDInputStream
{
  virtual ~CDVDInputStream() = default;
};

class CDVDInputStreamBluray : public CDVDInputStream
{
public:
  explicit CDVDInputStreamBluray(IVideoPlayer* player = &NOBODY) : m_player(player) {}
  int ReadDisc(uint8_t* buf, int buf_size);
  void ReleaseBdjEvents(uint32_t seq) { bd_bdj_release(m_bd, seq); }
  void ReleaseAllBdjEvents() { bd_bdj_release_all(m_bd); }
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
  void WaitForBdjPresentation();
  bool IsBdjTitle() const { return true; }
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
  bool m_bdjTiming{true};
  static inline IVideoPlayer NOBODY;
  IVideoPlayer* m_player;
  // (of a film without its menus)
  std::vector<uint8_t> m_heldBytes;
  bool m_directJoin{false};
  int m_directJoinParam{0};
  std::atomic<int> m_playItem{0};
};

// (its variables have names of this file)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#include "discread_cut.h"
#pragma GCC diagnostic pop

// the player, with what the cut code of it asks for. Its times are in us, and the clock is that of the world less the pauses
constexpr double DVD_NOPTS_VALUE = -1e18;
constexpr int DVD_PLAYSPEED_PAUSE = 0, DVD_PLAYSPEED_NORMAL = 1000;
constexpr double DVD_SEC_TO_TIME(double s)
{
  return s * 1e6;
}
enum ECacheState { CACHESTATE_DONE, CACHESTATE_FULL };
class CVideoPlayer : public IVideoPlayer
{
public:
  int OnDiscNavResult(void* pData, int iMessage) override
  {
    switch (iMessage)
    {
#include "discread_events_cut.h"
      case BD_EVENT_BDJ_PRESENTATION_STAMP:
        if (!pData)
          ReleaseBdjPresented(true);
        break;
    }
    return 0;
  }
  // the thread of the player reads a packet; and does what was asked for
  int Read(uint8_t* buffer)
  {
    m_packetReadSince = 1;
    const int got = m_disc->ReadDisc(buffer, 6144);
    m_packetReadSince = 0;
    return got;
  }
  void Pause(bool pause)
  {
    m_playSpeed = pause ? DVD_PLAYSPEED_PAUSE : DVD_PLAYSPEED_NORMAL;
    if (!pause)
      m_clock.paused += now - m_clock.stopped;
    m_clock.stopped = pause ? now : -1;
  }
  struct Clock
  {
    double GetClock() const { return stuck ? 0.0 : static_cast<double>((stopped >= 0 ? stopped : now) - paused); }
    int64_t stopped{-1}, paused{0};
    bool stuck{false};
  } m_clock;
  struct Messages
  {
    bool IsEmpty() const { return !waiting; }
    bool waiting{false};
  } m_messenger;
  struct SBdjStamp
  {
    double pts;
    uint32_t seq;
  };
  std::deque<SBdjStamp> m_bdjStamps;
  int64_t m_packetReadSince{0};
  int m_playSpeed{DVD_PLAYSPEED_NORMAL};
  ECacheState m_caching{CACHESTATE_DONE};
  double m_messageQueueTimeSize{8.0};
  std::shared_ptr<CDVDInputStreamBluray> m_disc{std::make_shared<CDVDInputStreamBluray>(this)};
  std::shared_ptr<CDVDInputStream> m_pInputStream{m_disc};

private:
  void ReleaseBdjPresented(bool waitingInRead);
  void ReleaseAllBdjPresented();
  bool IsDiscReadInTheWay() const;
};

#include "discread_player_cut.h"

static void New(std::function<int(BD_EVENT&)> disc)
{
  now = first = second = 0;
  heard = -1;
  reads = locked = withLock = 0;
  held.clear();
  told.clear();
  CLog::warnings = 0;
  Disc = std::move(disc);
  Slept = nullptr;
}

// the film was read to its end, whose picture is shown in 5 s; told of it, the program goes on 100 ms later
constexpr int64_t END = 5000000;
static std::unique_ptr<CVideoPlayer> NearTheEnd()
{
  New([](BD_EVENT&) { return !told.empty() && now >= told.back() + 100000 ? 6144 : 0; });
  held = {7};
  auto player = std::make_unique<CVideoPlayer>();
  player->m_bdjStamps.push_back({static_cast<double>(END), 7});
  return player;
}
static bool ToldAt(int64_t at)
{
  return told.size() == 1 && told[0] >= at && told[0] <= at + 10000;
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
  {
    auto player = NearTheEnd();
    Check(player->Read(buffer) == 6144 && ToldAt(END), "the end of the film: told when its picture is shown");
  }
  {
    // a seek, a pause, another track or another file: asked for 2 s before the end is shown
    auto player = NearTheEnd();
    Slept = [&] { player->m_messenger.waiting = now >= END - 2000000; };
    Check(player->Read(buffer) == -EAGAIN && now <= END - 2000000 + 5040, "asked for something near the end: attended to at once");
    Check(told.empty() && held.size() == 1 && player->m_disc->m_hold == CDVDInputStreamBluray::HOLD_NONE,
          "asked for something near the end: the program is not told that the film ended");
    // (that did not change where it plays)
    Slept = nullptr;
    player->m_messenger.waiting = false;
    Check(player->Read(buffer) == 6144 && ToldAt(END), "attended to: the end is told when its picture is shown");
  }
  {
    // paused there for a minute, more than the limit of a picture that does not get there
    auto player = NearTheEnd();
    Slept = [&] { player->m_messenger.waiting = now >= END - 2000000; };
    bool left = player->Read(buffer) == -EAGAIN;
    Slept = nullptr;
    player->m_messenger.waiting = false;
    player->Pause(true);
    const int64_t shown = END - now, until = now + 60000000;
    while (now < until)
    {
      const int64_t before = now;
      left = left && player->Read(buffer) == -EAGAIN && now <= before + 40;
      now += 10000; // (the player, with nothing to do)
    }
    Check(left, "paused near the end: no read keeps the player");
    Check(told.empty(), "paused near the end: the program is not told that the film ended");
    player->Pause(false);
    const int64_t again = now;
    Check(player->Read(buffer) == 6144 && ToldAt(again + shown), "it plays again: the end is told when its picture is shown");
    Check(CLog::warnings == 0, "the time of a pause is not that of a picture that does not get there");
  }
  {
    // the reads that open the streams cannot be made again
    auto player = NearTheEnd();
    player->m_messenger.waiting = true;
    Check(player->m_disc->ReadDisc(buffer, 6144) == 6144 && ToldAt(END), "opening its streams: the read is not left");
  }
  {
    // the program itself holds the film, and nothing waits for a picture
    auto player = NearTheEnd();
    player->m_bdjStamps.clear();
    held.clear();
    player->Pause(true);
    Disc = [](BD_EVENT&) { return now >= 300000 ? 6144 : 0; };
    Check(player->Read(buffer) == 6144 && now <= 305040, "paused with nothing held: the program goes on");
  }
  {
    // a clock that does not run: without this it would never go on
    auto player = NearTheEnd();
    player->m_clock.stuck = true;
    Check(player->Read(buffer) == 6144 && ToldAt(20000000) && CLog::warnings == 1, "a picture that does not get there: 20 s");
  }
  std::printf("DISC READ %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
