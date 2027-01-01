/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  When the pages of a Blu-ray menu (HDMV) are on screen (BlurayMenuTime.h, and the code of CVideoPlayer and
 *  CDVDInputStreamBluray cut out by discmenu_gen.py): a player that reads eight seconds ahead plays small discs, and
 *  each page is seen from its picture on, as is what it does by itself. The disc (as libbluray-9139 says that it
 *  behaves; tools/regress/bdj has the test of it), the loop and the clock are of this file.
 */
#include "cores/VideoPlayer/DVDInputStreams/BlurayMenuTime.h"
#include "cores/VideoPlayer/DVDInputStreams/BlurayTitleTime.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using namespace std::chrono_literals;

static int failures = 0, checks = 0;
static std::string scene;
static void Check(const std::string& what, bool ok)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s: %s\n", scene.c_str(), what.c_str());
    ++failures;
  }
}

#define HAVE_LIBBLURAY 1
#define BD_HDMV_MENU_TIMING 1
#define BD_OVERLAY_INTERFACE_VERSION 2
enum { CACHESTATE_DONE, CACHESTATE_FULL };
constexpr int BD_EVENT_MENU_OVERLAY = -1, BD_EVENT_HDMV_PAGE = -6, BD_EVENT_HDMV_MENU_END = -7;
enum : uint32_t { BD_EVENT_NONE, BD_EVENT_MENU = 23 };
enum { BD_OVERLAY_PG, BD_OVERLAY_IG };
enum { BD_OVERLAY_DRAW, BD_OVERLAY_CLOSE };
struct BD_OVERLAY { int plane, cmd; };
struct BD_EVENT { uint32_t event{BD_EVENT_NONE}, param{0}; };
constexpr int LOGDEBUG = 0, LOGINFO = 1, LOGWARNING = 2;
static int warnings = 0;
struct CLog
{
  template<typename... A> static void Log(int level, const char*, A&&...) { warnings += level == LOGWARNING; }
};

// the time of the world, in ms
static int64_t now = 0;
static std::function<void(int)> Pass;
static std::chrono::steady_clock::time_point Now() { return std::chrono::steady_clock::time_point(std::chrono::milliseconds(now + 5000)); }
namespace KODI::TIME { static void Sleep(std::chrono::milliseconds time) { Pass(static_cast<int>(time.count())); } }
using CCriticalSection = std::recursive_mutex;

// what libbluray does with menu timing
struct BLURAY
{
  struct Page { uint32_t number; int64_t pts; int id; };
  std::deque<Page> waiting;
  uint32_t last{0}, upto{0};
  bool ended{false};
  std::function<void(int)> open;
};
static int bd_hdmv_waiting_page(BLURAY* bd, uint32_t after, uint32_t* seq, int64_t* pts)
{
  for (const auto& page : bd->waiting)
    if (page.number > after)
    {
      if (seq)
        *seq = page.number;
      if (pts)
        *pts = page.pts;
      return 1;
    }
  return 0;
}
static void bd_hdmv_open_page(BLURAY* bd, uint32_t seq)
{
  bd->upto = std::max(bd->upto, seq);
  while (!bd->waiting.empty() && bd->waiting.front().number <= bd->upto)
  {
    const int id = bd->waiting.front().id;
    bd->waiting.pop_front();
    bd->ended = false;
    bd->open(id);
  }
}
static int bd_hdmv_menu_ended(BLURAY* bd) { return bd->ended; }

struct CDVDOverlayGroup
{
  bool bForced{false};
  int id{0};
  void SetDiscMenu(bool) {}
  void SetOverlayContainerFlushable(bool) {}
};
struct IAESound {};
struct CVideoPlayer;
struct CDVDInputStream { virtual ~CDVDInputStream() = default; };
struct CDVDInputStreamBluray : CDVDInputStream
{
  struct SPlane { std::vector<int> o; };
  struct Title { int bdj{0}; };
  BLURAY disc;
  BLURAY* m_bd{&disc};
  Title title;
  Title* m_title{&title};
  CVideoPlayer* m_player{nullptr};
  CCriticalSection m_eventLock, m_overlayLock;
  SPlane m_planes[3];
  BD_EVENT m_event;
  bool m_menuTiming{true}, m_menuEventHeld{false}, m_menuEndTold{false}, m_menu{false}, m_popupMenu{false};
  bool m_isInMainMenu{true}, m_hasOverlay{false};
  uint32_t m_menuPage{0};
  std::atomic<bool> m_menuReading{false}, m_menuCloseHeld{false}, m_menuShows{false};
  KODI::BLURAYTIMELINE::CClipSpans m_clipSpans;
  uint64_t m_readPos{0};
  struct { int asked{0}; void Asked(std::chrono::steady_clock::time_point) { ++asked; } } m_jump;
  int marked{0};
  bool IsBdjTitle() const { return title.bdj != 0; }
  bool InMenu() const { return m_menu || m_menuShows; } // (DiscTakesKeys() of an HDMV title)
  void TakeUserInputEvents() {}
  void MarkMenuPlaylist() { ++marked; }
  IAESound* GetMenuSound(int) { return nullptr; }
  void OverlayClose();
  bool HoldMenuClose();
  void TellMenuPages();
  void WaitForMenuPages();
  void OpenMenuPages(uint32_t upto, bool withPicture);
  void CloseEndedMenu();
  void CloseCallback(const BD_OVERLAY* ov);
  void ProcessEvent();
  void Draw(int id); // (what OverlayFlush() does)
  void Event(uint32_t event, uint32_t param)
  {
    m_event = {event, param};
    ProcessEvent();
    m_event = {};
  }
};
struct IDVDStreamPlayer { enum { SYNC_STARTING, SYNC_WAITSYNC, SYNC_INSYNC }; };
struct CDVDMsg { enum Message { PLAYER_SETSPEED, PLAYER_SEEK, PLAYER_SEEK_CHAPTER }; };
struct CCurrentStream
{
  int id{0}, syncState{IDVDStreamPlayer::SYNC_STARTING};
  double dts{DVD_NOPTS_VALUE};
};
struct CVideoPlayer
{
  KODI::BLURAYMENU::CMenuTimes m_menuTimes;
  int m_playSpeed{DVD_PLAYSPEED_NORMAL}, m_caching{CACHESTATE_DONE};
  double m_messageQueueTimeSize{8.0}, m_offset_pts{0};
  CCurrentStream m_CurrentVideo, m_CurrentAudio;
  struct { std::map<int, unsigned> n; unsigned GetPacketCount(CDVDMsg::Message m) { return n[m]; } } m_messenger;
  struct { double time{0}; double GetClock() const { return time; } } m_clock;
  std::shared_ptr<CDVDInputStream> m_pInputStream;
  bool file{false};
  bool OpenFilePending() const { return file; }
  KODI::BLURAYMENU::CMenuTimes::Playback DiscMenuPlayback() const;
  void OpenDiscMenuPages(bool waitingInRead);
  void OpenAllDiscMenuPages();
  void ApplyDiscMenu(const KODI::BLURAYMENU::CMenuTimes::Due& due, bool withPicture);
  bool WaitForDiscMenuPages();
  void OnDiscNavResult(void* pData, int iMessage);
  void Told(void* data, int message);

  // the screen: the page on it, 0 none; what was seen, and when
  int page{0};
  std::vector<std::pair<int64_t, int>> seen;
  int announced{0}, left{0};
  void Show(int id)
  {
    if (id != page)
      seen.emplace_back(now, id);
    page = id;
  }
};
#include "discmenu_cut.h"

void CDVDInputStreamBluray::Draw(int id)
{
  auto group = std::make_shared<CDVDOverlayGroup>();
  group->id = id;
  m_planes[1].o = {id};
  m_menuCloseHeld = false;
  m_player->OnDiscNavResult(&group, BD_EVENT_MENU_OVERLAY);
  m_hasOverlay = true;
  m_menuShows = true;
}
void CVideoPlayer::Told(void* data, int message)
{
  if (message == BD_EVENT_MENU_OVERLAY)
    Show((*static_cast<std::shared_ptr<CDVDOverlayGroup>*>(data))->id);
  else if (message == static_cast<int>(BD_EVENT_MENU))
    ++(*static_cast<uint32_t*>(data) ? announced : left);
}

//! A page of a clip: where it is read and when it is shown, in ms of the clip; and what it does by itself
struct Page { int read, show, id; int jump{-1}; };
//! A playlist of one clip: what plays after it, and the time of its first picture on the clock of the clip, in s
//! goesOn: what plays after it is its next play item, with its own streams
struct Playlist { int length; std::vector<Page> pages; int next; double start{600}; bool goesOn{false}; };

struct World
{
  static constexpr int STEP = 100, AHEAD = 8000, OPENING = 300;
  CVideoPlayer p;
  std::shared_ptr<CDVDInputStreamBluray> in{std::make_shared<CDVDInputStreamBluray>()};
  std::vector<Playlist> disc;
  int playlist{0}, read{0}; // where the reading is
  int plays{0}, starts{-1}; // the clip on screen: its number of plays, when its picture starts
  int jumpTo{-1};
  bool menuOpen{false}, timing{true}, stuck{false}, ends{false};
  int64_t lastPicture{0};

  explicit World(std::vector<Playlist> d) : disc(std::move(d))
  {
    now = 0;
    warnings = 0;
    p.m_pInputStream = in;
    in->m_player = &p;
    in->disc.open = [this](int id) { Opened(id); };
    Pass = [this](int ms) { Let(ms); };
    Open();
  }
  // libbluray opens a page
  void Opened(int id)
  {
    in->Draw(id);
    if (!menuOpen)
      in->Event(BD_EVENT_MENU, 1);
    menuOpen = true;
    for (const Page& page : disc[playlist].pages)
      if (page.id == id && page.jump >= 0)
        jumpTo = page.jump;
  }
  // time goes by: the clock runs while the picture does
  void Let(int ms)
  {
    now += ms;
    if (starts >= 0 && now >= starts)
    {
      starts = -1;
      p.m_CurrentVideo.syncState = p.m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_INSYNC;
      p.m_clock.time = disc[playlist].start * DVD_TIME_BASE + p.m_offset_pts;
    }
    else if (p.m_CurrentVideo.syncState == IDVDStreamPlayer::SYNC_INSYNC && p.m_playSpeed != DVD_PLAYSPEED_PAUSE &&
             !stuck)
      p.m_clock.time += ms * (DVD_TIME_BASE / 1000);
  }
  // the streams of a playlist open: its first bytes are read for that
  void Open()
  {
    read = 0;
    ends = false;
    starts = static_cast<int>(now) + OPENING;
    p.m_CurrentVideo = {};
    p.m_CurrentAudio = {};
    p.m_CurrentVideo.dts = DVD_NOPTS_VALUE;
    ReadPages(-1, 50);
  }
  void ReadPages(int from, int to)
  {
    in->m_menuReading = true;
    for (const Page& page : disc[playlist].pages)
      if (page.read > from && page.read <= to)
      {
        if (timing)
          in->disc.waiting.push_back({++in->disc.last, page.show < 0 ? 0
                    : static_cast<int64_t>(disc[playlist].start * 90000) + page.show * 90, page.id});
        else
          Opened(page.id);
      }
    in->m_menuReading = false;
    in->TellMenuPages();
  }
  double Shown() const { return (p.m_clock.time - p.m_offset_pts) / (DVD_TIME_BASE / 1000) - disc[playlist].start * 1000; }
  // the old playlist closes for libbluray, inside the read that goes on
  void Leave(int next, bool atEnd)
  {
    BD_OVERLAY close{BD_OVERLAY_IG, BD_OVERLAY_CLOSE};
    in->disc.waiting.clear();
    in->disc.ended = atEnd && menuOpen;
    in->m_menuReading = true;
    if (menuOpen)
      in->CloseCallback(&close);
    in->m_menuReading = false;
    in->TellMenuPages();
    if (menuOpen)
      in->Event(BD_EVENT_MENU, 0);
    menuOpen = false;
    lastPicture = static_cast<int64_t>(disc[playlist].length);
    playlist = next;
  }
  // one turn of the loop of the player
  void Turn()
  {
    p.OpenDiscMenuPages(false);
    if (jumpTo >= 0)
    {
      // what a page did by itself: the disc jumps at the next read, and what was queued goes
      const int to = std::exchange(jumpTo, -1);
      Leave(to, false);
      p.OpenAllDiscMenuPages();
      p.m_menuTimes.Reopened();
      Open();
      return;
    }
    const Playlist& now_ = disc[playlist];
    if (!ends && read < now_.length)
    {
      const double shown = starts >= 0 ? 0 : Shown();
      if (read - shown < AHEAD)
      {
        const int from = read;
        read = std::min(read + STEP, now_.length);
        ReadPages(std::max(from, 50), read);
        in->m_readPos += 1000;
        for (CCurrentStream* stream : {&p.m_CurrentVideo, &p.m_CurrentAudio})
          stream->dts = (now_.start + from / 1000.0) * DVD_TIME_BASE + p.m_offset_pts;
        p.m_menuTimes.Packet(p.m_offset_pts);
      }
      Let(5);
      return;
    }
    if (!ends)
    {
      // nothing more to read: the read waits for the pages
      while (!now_.goesOn && !in->disc.waiting.empty() && now < 200000)
      {
        const int64_t before = now;
        in->WaitForMenuPages();
        if (now == before && !in->disc.waiting.empty())
          break;
        if (jumpTo >= 0)
          return;
      }
      if (now_.next < 0)
      {
        Let(5);
        return;
      }
      ends = true;
      return;
    }
    // the next streams: the old ones are shown to their end, and nothing else is done meanwhile
    if (p.WaitForDiscMenuPages())
    {
      Let(10);
      return;
    }
    const int next = now_.next;
    const double left = now_.length - Shown();
    if (now_.goesOn)
      playlist = next;
    else
      Leave(next, true);
    if (left > 0)
      Let(static_cast<int>(left));
    p.m_menuTimes.Reopened();
    p.m_CurrentVideo.syncState = p.m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_STARTING;
    ++plays;
    Open();
  }
  void Until(int64_t time)
  {
    while (now < time)
      Turn();
  }
  std::string Seen() const
  {
    std::string s;
    for (const auto& [time, id] : p.seen)
      s += (s.empty() ? "" : " ") + std::to_string(id) + "@" + std::to_string(time);
    return s;
  }
  // each page that was seen, with when; 25 ms of the loop are allowed
  void Saw(const std::string& what, const std::vector<std::pair<int, int>>& want) const
  {
    bool same = want.size() == p.seen.size();
    for (size_t i = 0; same && i < want.size(); ++i)
      same = want[i].second == p.seen[i].second && std::abs(static_cast<int>(p.seen[i].first) - want[i].first) <= 25;
    std::string wanted;
    for (const auto& [time, id] : want)
      wanted += (wanted.empty() ? "" : " ") + std::to_string(id) + "@" + std::to_string(time);
    Check(what + ": seen " + Seen() + ", not " + wanted, same);
  }
};

int main()
{
  constexpr int GO = World::OPENING; // when the first picture is there
  {
    scene = "as before";
    // without timing the page is there as soon as it is read, eight seconds before what it belongs to
    World w({{20000, {{10000, 12000, 1}}, -1}});
    w.timing = false;
    w.in->m_menuTiming = false;
    w.Until(15000);
    Check("a page before its picture: " + w.Seen(), w.p.seen.size() == 1 && w.p.seen[0].first < 5000);
  }
  {
    scene = "pages";
    World w({{20000, {{0, 0, 1}, {5000, 9000, 2}, {12000, 13000, 3}}, -1}});
    w.Until(20000);
    w.Saw("each with its picture", {{GO, 1}, {GO + 9000, 2}, {GO + 13000, 3}});
    Check("the disc says that it is in its menu, once", w.p.announced == 1 && w.p.left == 0);
    Check("and the keys go to it", w.in->InMenu());
    Check("no page was late", warnings == 0);
    Check("each may jump with its picture", w.in->m_jump.asked == 3);
  }
  {
    scene = "an offset";
    // the times of the player are not those of the clip
    World w({{20000, {{0, 0, 1}, {5000, 9000, 2}}, -1}});
    w.p.m_offset_pts = -500.0 * DVD_TIME_BASE;
    w.Until(15000);
    w.Saw("each with its picture", {{GO, 1}, {GO + 9000, 2}});
  }
  {
    scene = "a join";
    // a play item that goes on seamlessly: its packets go on the timeline of the title, its page too
    World w({{20000, {{5000, 9000, 2}}, -1, 600}});
    w.in->m_clipSpans.Begin(0, KODI::BLURAYTIMELINE::ClipTime{600 * 90000, 10 * 90000});
    w.p.m_offset_pts = 590.0 * DVD_TIME_BASE;
    // (the clock of this world would be that of the clip: it is not let start)
    w.Until(GO - 10);
    Check("the page waits", w.p.seen.empty() && w.p.m_menuTimes.PageWaits());
    w.p.m_CurrentVideo.syncState = IDVDStreamPlayer::SYNC_INSYNC;
    w.p.m_clock.time = (10 + 590 + 9) * DVD_TIME_BASE - 1;
    w.p.OpenDiscMenuPages(false);
    Check("not a moment before", w.p.seen.empty());
    w.p.m_clock.time = (10 + 590 + 9) * DVD_TIME_BASE;
    w.p.OpenDiscMenuPages(false);
    Check("and opens on the timeline", w.p.page == 2);
  }
  {
    scene = "a menu that is repeated";
    World w({{15000, {{0, 0, 1}}, 0}});
    w.Until(50000);
    w.Saw("stays, without a blink", {{GO, 1}});
    Check("it was repeated", w.plays >= 3);
    Check("it never left for the player", w.p.left == 0 && w.p.announced == 1);
    Check("each round is a menu", w.in->marked >= 3);
    Check("nor did the main menu", w.in->m_isInMainMenu);
    Check("and the keys always go to it", w.in->InMenu());
  }
  {
    scene = "a menu that is repeated, its page a moment after its first picture";
    World w({{15000, {{0, 400, 1}}, 0}});
    w.Until(50000);
    w.Saw("stays, without a blink", {{GO + 400, 1}});
  }
  {
    scene = "a menu of two pages that is repeated";
    World w({{15000, {{0, 0, 1}, {8000, 10000, 2}}, 0}});
    w.Until(27000);
    const int round = 15000 + GO; // (each opens its streams)
    w.Saw("each page of each round", {{GO, 1}, {GO + 10000, 2}, {GO + round, 1}, {GO + round + 10000, 2}});
  }
  {
    scene = "a menu, then a film";
    World w({{15000, {{0, 0, 1}}, 1}, {60000, {}, -1, 900}});
    w.Until(17000);
    w.Saw("goes with the first picture of the film", {{GO, 1}, {GO + 15000 + GO, 0}});
    Check("told then", w.p.left == 1 && !w.in->InMenu() && !w.in->m_isInMainMenu);
  }
  {
    scene = "a menu, then a film whose times are a little before";
    World w({{15000, {{0, 0, 1}}, 1}, {60000, {}, -1, 607}});
    w.Until(17000);
    w.Saw("goes with its first picture all the same", {{GO, 1}, {GO + 15000 + GO, 0}});
  }
  {
    scene = "a menu, then one with its page later";
    World w({{15000, {{0, 0, 1}}, 1}, {60000, {{3000, 5000, 2}}, -1, 500}});
    w.Until(25000);
    w.Saw("goes, and the other comes", {{GO, 1}, {GO + 15000 + GO, 0}, {GO + 15000 + GO + 5000, 2}});
  }
  {
    scene = "a page at the very end";
    World w({{15000, {{13000, 14800, 1}}, 1}, {60000, {{0, 0, 2}}, -1}});
    w.Until(20000);
    w.Saw("is seen before the next one", {{GO + 14800, 1}, {GO + 15000 + GO, 2}});
  }
  {
    scene = "a page at the very end of a play item";
    // the read does not wait for it, and the streams of the next play item are others
    World w({{15000, {{0, 0, 1}, {13000, 14800, 2}}, 1, 600, true}, {60000, {{0, 1000, 3}}, -1, 100}});
    w.Until(20000);
    w.Saw("is seen with its picture", {{GO, 1}, {GO + 14800, 2}, {GO + 15000 + GO + 1000, 3}});
  }
  {
    scene = "a page that jumps";
    World w({{20000, {{0, 5000, 1, 1}, {8000, 9000, 3}}, -1}, {60000, {{0, 2000, 2}}, -1, 40}});
    w.Until(12000);
    w.Saw("with its picture, and what was read after it is not seen",
          {{GO + 5000, 1}, {GO + 5000, 0}, {GO + 5000 + GO + 2000, 2}});
  }
  {
    scene = "a page that jumps, read to the end before";
    World w({{7000, {{0, 5000, 1, 1}}, 0}, {60000, {{0, 2000, 2}}, -1, 40}});
    w.Until(12000);
    w.Saw("with its picture", {{GO + 5000, 1}, {GO + 5000, 0}, {GO + 5000 + GO + 2000, 2}});
  }
  {
    scene = "a pause";
    World w({{20000, {{0, 5000, 1}}, -1}});
    w.Until(GO + 4000);
    w.p.m_playSpeed = DVD_PLAYSPEED_PAUSE;
    w.Until(GO + 104000);
    Check("the page waits as long as it lasts", w.p.seen.empty() && warnings == 0);
    w.p.m_playSpeed = DVD_PLAYSPEED_NORMAL;
    w.Until(GO + 106000);
    w.Saw("and opens with its picture", {{GO + 105000, 1}});
  }
  {
    scene = "a picture that does not come";
    World w({{20000, {{0, 5000, 1}}, -1}});
    w.Until(GO + 1000);
    w.stuck = true;
    w.Until(GO + 15000);
    Check("the page waits", w.p.seen.empty());
    w.Until(GO + 25000);
    Check("not for ever: " + w.Seen(), w.p.page == 1 && w.p.seen[0].first > 19000 && w.p.seen[0].first < 21500);
    Check("and it is said", warnings == 1);
  }
  {
    scene = "a menu that ended, and nothing comes";
    World w({{15000, {{0, 0, 1}}, 1}, {60000, {}, -1}});
    w.Until(GO + 14900);
    w.stuck = true;
    w.starts = -1;
    w.p.m_CurrentVideo.syncState = IDVDStreamPlayer::SYNC_STARTING;
    w.p.m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_STARTING;
    for (int i = 0; i < 4000; ++i)
    {
      w.p.OpenDiscMenuPages(false);
      now += 10;
    }
    Check("leaves too", w.p.page == (w.menuOpen ? 1 : 0));
  }
  {
    scene = "a time that is not known";
    World w({{20000, {{3000, -1, 1}}, -1}});
    w.Until(5000);
    Check("the page opens as it was read, as before: " + w.Seen(), w.p.page == 1 && w.p.seen[0].first < 1000);
  }
  {
    scene = "another timeline";
    // a time that nothing queued can have: the page does not wait for it
    World w({{20000, {{3000, 60000, 1}}, -1}});
    w.Until(5000);
    Check("the page opens: " + w.Seen(), w.p.page == 1 && w.p.seen[0].first <= GO + 50);
  }
  {
    scene = "a message for the player while a read waits";
    for (const auto message : {CDVDMsg::PLAYER_SETSPEED, CDVDMsg::PLAYER_SEEK, CDVDMsg::PLAYER_SEEK_CHAPTER})
    {
      World w({{7000, {{5000, 6500, 1}}, -1}});
      while (w.read < 7000)
        w.Turn();
      Check("it waits", w.p.seen.empty());
      const int64_t from = now;
      w.p.m_messenger.n[message] = 1;
      w.Turn();
      Check("it does not keep it", w.p.page == 1 && now - from <= 50);
    }
    World w({{7000, {{5000, 6500, 1}}, -1}});
    while (w.read < 7000)
      w.Turn();
    const int64_t from = now;
    w.p.file = true;
    w.Turn();
    Check("nor another file", w.p.page == 1 && now - from <= 50);
  }
  {
    scene = "a pause while a read waits";
    World w({{7000, {{5000, 6500, 1}}, -1}});
    while (w.read < 7000)
      w.Turn();
    const int64_t from = now;
    w.p.m_playSpeed = DVD_PLAYSPEED_PAUSE;
    w.Turn();
    Check("the read ends, which kept the player", w.p.page == 1 && now - from <= 50);
  }
  {
    scene = "a read waits, and the player is buffering";
    World w({{7000, {{5000, 6500, 1}}, -1}});
    while (w.read < 7000)
      w.Turn();
    const int64_t from = now;
    w.p.m_caching = CACHESTATE_FULL;
    w.stuck = true;
    w.Turn();
    Check("the read ends", w.p.page == 1 && now - from <= 50);
  }
  {
    scene = "a flush";
    World w({{20000, {{0, 5000, 1}, {1000, 6000, 2}}, -1}});
    w.Until(3000);
    const int asked = w.in->m_jump.asked;
    w.p.OpenAllDiscMenuPages();
    Check("everything that waits opens", w.p.page == 2 && w.p.m_menuTimes.Empty());
    Check("not with its picture: a jump of the disc is not of one", w.in->m_jump.asked == asked);
  }
  {
    scene = "a flush, with a menu that ended";
    World w({{15000, {{0, 0, 1}}, 1}, {60000, {}, -1}});
    w.Until(GO + 14000);
    w.Leave(1, true);
    Check("it is on screen", w.p.page == 1 && w.in->InMenu() && w.p.left == 0);
    w.p.OpenAllDiscMenuPages();
    Check("it goes", w.p.page == 0 && !w.in->InMenu() && w.p.left == 1);
  }
  {
    scene = "a menu that the disc leaves";
    World w({{15000, {{0, 0, 1}}, 1}, {60000, {}, -1}});
    w.Until(5000);
    w.Leave(1, false);
    Check("it goes at once", w.p.page == 0 && !w.in->InMenu() && w.p.left == 1 && w.p.m_menuTimes.Empty());
  }
  {
    scene = "a key";
    World w({{15000, {{0, 0, 1}}, 1}, {60000, {}, -1}});
    w.Until(5000);
    BD_OVERLAY close{BD_OVERLAY_IG, BD_OVERLAY_CLOSE};
    w.in->CloseCallback(&close);
    Check("a menu that closes outside a read is gone", w.p.page == 0);
    w.in->Draw(1);
    BD_OVERLAY subtitles{BD_OVERLAY_PG, BD_OVERLAY_CLOSE};
    w.in->m_menuReading = true;
    w.in->CloseCallback(&subtitles);
    Check("and so is what is not a menu", w.p.page == 0 && !w.in->m_menuCloseHeld);
    w.in->CloseCallback(nullptr);
    Check("and all of it, at the end of the disc", w.p.page == 0 && !w.in->m_menuCloseHeld);
  }
  {
    scene = "a BD-J title";
    World w({{15000, {{0, 5000, 1}}, -1}});
    w.p.m_menuTimes.Clear();
    w.in->title.bdj = 1;
    w.in->m_menuPage = 0;
    w.in->TellMenuPages();
    Check("has no pages", w.p.m_menuTimes.Empty());
  }

  {
    scene = "how far the disc was read";
    using KODI::BLURAYMENU::ReadUpTo;
    constexpr double S = DVD_TIME_BASE, NONE = DVD_NOPTS_VALUE;
    Check("in a film, by the picture", ReadUpTo(600 * S, 599.2 * S) == 600 * S && ReadUpTo(600 * S, 600.9 * S) == 600 * S);
    Check("where one picture stays, by the sound", ReadUpTo(600 * S, 624 * S) == 624 * S && ReadUpTo(600 * S, 601.1 * S) == 601.1 * S);
    Check("by the only one", ReadUpTo(NONE, 5 * S) == 5 * S && ReadUpTo(5 * S, NONE) == 5 * S && ReadUpTo(NONE, NONE) == NONE);
  }

  {
    scene = "the times alone";
    using Menu = KODI::BLURAYMENU::CMenuTimes;
    using enum Menu::Playback;
    const auto at = [](int s) { return Menu::Clock::time_point(std::chrono::seconds(s)); };
    constexpr double S = DVD_TIME_BASE, STALE = 12 * S;
    Menu m;
    m.Read({1, 5 * S});
    Check("a page that no packet followed has no place yet", m.Take(100 * S, STALE, RUNNING, at(0)) == Menu::Due{});
    m.Packet(98 * S);
    Check("then it has", m.Take(102.9 * S, STALE, RUNNING, at(1)) == Menu::Due{});
    m.Packet(-1000 * S); // (the packets of another play item, with another offset, do not move it)
    Check("and keeps it", m.Take(102.95 * S, STALE, RUNNING, at(1)) == Menu::Due{});
    Check("until it is due", m.Take(103 * S, STALE, RUNNING, at(1)) == Menu::Due{.open = 1});
    Check("once", m.Empty());

    m.Ended(110 * S);
    Check("a menu that ended stays for its last pictures", m.Take(109 * S, STALE, RUNNING, at(2)) == Menu::Due{});
    Check("and goes after them", m.Take(110 * S, STALE, RUNNING, at(2)) == Menu::Due{.open = {}, .close = true} && m.Empty());
    m.Ended(110 * S);
    m.Read({2, 9 * S});
    m.Packet(100 * S);
    Check("a page takes its place", m.Take(111 * S, STALE, RUNNING, at(3)) == Menu::Due{.open = 2});
    Check("and it is not closed after it", m.Empty() && m.Take(200 * S, STALE, RUNNING, at(3)) == Menu::Due{});
    m.Read({3, 1 * S});
    m.Read({4, 2 * S});
    m.Read({5, 30 * S});
    m.Packet(0);
    Check("what is due opens together", m.Take(20 * S, STALE, RUNNING, at(4)) == Menu::Due{.open = 4});
    m.Clear();
    m.Ended(1 * S);
    m.Reopened();
    Check("a menu that ended waits for a picture", m.Take(50 * S, STALE, STARTING, at(5)) == Menu::Due{});
    Check("at most so long", m.Take(50 * S, STALE, STARTING, at(26)) == (Menu::Due{.open = {}, .close = true, .late = true}));
    // the time of a pause does not count, nor when it ends
    m.Read({6, 100 * S});
    m.Packet(0);
    m.Take(95 * S, STALE, RUNNING, at(30));
    m.Take(95 * S, STALE, PAUSED, at(35));
    Check("a pause does not count", m.Take(95 * S, STALE, RUNNING, at(90)) == Menu::Due{});
    Check("what comes after it does", m.Take(95 * S, STALE, RUNNING, at(111)).late);
  }

  std::printf("DISC MENU %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
