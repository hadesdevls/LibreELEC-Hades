/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * cacheturns_test.cpp: the turns of the cache that Kodi keeps of a video read over the network (CDoubleCache of the
 * tree, over CCircularCache; issue #51). A file read in several places by turns has a zone for each place; by turns
 * the reader goes from zone to zone by itself and the cache thread fills one zone at a time, in long runs.
 * - A jump of the user, where a move of the source is a request (HTTP) and where it is free (SMB, NFS), and how much
 *   each read of the source asks for (ReadSize.h). Each new place of a reader that takes ahead misses once.
 * - PlanTurns(), the choice of the zone to fill: the zone filled keeps the source until it holds its time, unless
 *   another runs short once it is safe; then the shortest of those under half of their time; none while all hold
 *   enough; never a full zone, nor one that holds the file to its end; the reader's zone on a tie, and where it
 *   waits, and at once where it waits in the zone written just before (no new request); what the zones hold for the
 *   reader (seconds, once full, and the rate they need together).
 * - CCircularCache's hold (SetHold()): the data from it on is kept behind the reader, the room to write is what is
 *   left; a hold the zone no longer holds, or ahead of the reader, keeps nothing more; a complete Reset() lets it go.
 * - CDoubleCache driven as CFileCache drives it (the reader's Seek(); on a miss the cache thread's
 *   CachedDataEndPosIfSeekTo() and Reset(); the writes of the cache thread into the zone it writes; PlanTurn()):
 *   no turns without AllowTurns() (Kodi's double cache as it was), nor after five quick returns, nor where a return
 *   follows a long read, nor for returns that land away from where the reader left the zone (a user's seeks, a
 *   demuxer's probes); the turns at the sixth quick return to the place left; by turns, the reader changes zone without the cache
 *   thread, a place no zone holds is still asked of it, each zone keeps its place (the nearest reader), two places
 *   close together share a zone; PlanTurn() moves the source to the end of a short zone; the zone at the end of
 *   the file is marked and left; a miss takes the zone the reader left longest ago; the turns end when the reader
 *   stays in one place, when the source fails (LeaveTurns()), and at Close(); a zone that holds no data takes no
 *   place when the turns begin.
 * - Runs (the cache thread driven as Process() drives it, the reader as CFileCache::Read() and Seek()): two places
 *   12 MiB apart, the zone behind stops at the start of the zone ahead (its last chunk past it at most), which keeps
 *   that start for it further back than its own 8 MiB, and the reader behind goes on into it without the cache
 *   thread; nothing is fetched twice. Held from 1 MiB before each place (a return there is read), and kept while
 *   the leader has TURN_SHORT seconds of room, let go beyond. Places too far apart for a zone: no hold, the zone
 *   ahead fills for its own reader. A place that goes on up to 2 MiB past the data of its zone waits there for it.
 * - A reader that reads ahead (FFmpeg's buffer for an MP4 read over the network: it asks for up to 16 MiB at once
 *   and takes all that its zone holds, uses a little and goes on elsewhere): it comes back past where it went to,
 *   behind where its reads stopped, and the turns begin; not where it comes back to where it went to before (a
 *   user's two places), nor further back than it asks for at once. By turns, the rates of its places are what it
 *   uses, not what it takes again; a zone filled as far as it can keeps what its reader comes back to; the seconds
 *   ahead of it count from where it went to.
 * Every byte read is checked against the file. Prints FAIL lines and "ALL PASSED: n of n" last.
 */
#include "filesystem/CacheStrategy.h"
#include "filesystem/ReadCoverage.h"
#include "filesystem/ReadSize.h"
#include "filesystem/CircularCache.h"
#include "filesystem/SpecialProtocol.h"
#include "utils/log.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

std::string CSpecialProtocol::TranslatePath(const std::string& path)
{
  return path;
}

namespace
{
using namespace XFILE;
using Zone = CDoubleCache::STurnZone;
using Action = CDoubleCache::STurn::Action;

int g_checks = 0, g_failed = 0;

void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

constexpr int64_t MIB = 1 << 20;
constexpr int64_t CHUNK = 128 << 10;

Zone Z(int64_t ahead, int64_t capacity, double rate, bool writing = false, bool reading = false)
{
  Zone z;
  z.ahead = ahead;
  z.capacity = capacity;
  z.rate = rate;
  z.writing = writing;
  z.reading = reading;
  return z;
}

void Plans()
{
  const double R = 1 * MIB; // a zone whose reader goes through 1 MiB a second: seconds are MiB
  const int64_t CAP = 64 * MIB;
  auto idle = Z(2 * MIB, CAP, R);
  idle.defer = true;
  auto current = Z(9 * MIB, CAP, R, true, true);
  const auto kept = CDoubleCache::PlanTurns({idle, current}, CHUNK);
  Need(kept.fill == 1 && kept.seconds == 2 && kept.fullSeconds == 64,
       "plan: skip a speculative read without hiding capacity or inventing data");
  current.defer = true;
  current.waiting = true;
  Need(CDoubleCache::PlanTurns({idle, current}, CHUNK).fill == 1, "plan: never defer the reader");
  // the zone filled (2 s) under its time (30 s), the others short too: it keeps the source
  {
    const auto p = CDoubleCache::PlanTurns({Z(2 * MIB, CAP, R, true), Z(0, CAP, R)}, CHUNK);
    Need(p.fill == 0, "plan: a zone filled that is not yet safe keeps the source while another is short");
  }
  // safe (6 s), another short (2 s): the short one
  {
    const auto p = CDoubleCache::PlanTurns({Z(6 * MIB, CAP, R, true), Z(10 * MIB, CAP, R), Z(2 * MIB, CAP, R)},
                                           CHUNK);
    Need(p.fill == 2, "plan: the zone filled, safe, leaves the source to a short one");
  }
  // safe, another not short (4 s): it goes on to its time
  {
    const auto p = CDoubleCache::PlanTurns({Z(8 * MIB, CAP, R, true), Z(4 * MIB, CAP, R)}, CHUNK);
    Need(p.fill == 0, "plan: the zone filled goes on while no other is short");
  }
  // at its time (30 s): the shortest one under half of its time
  {
    const auto p = CDoubleCache::PlanTurns({Z(30 * MIB, CAP, R, true), Z(20 * MIB, CAP, R), Z(12 * MIB, CAP, R)},
                                           CHUNK);
    Need(p.fill == 2, "plan: a zone at its time, the shortest one under half of its time next");
  }
  // at its time, the others over half of theirs: none
  {
    const auto p = CDoubleCache::PlanTurns({Z(30 * MIB, CAP, R, true), Z(20 * MIB, CAP, R), Z(16 * MIB, CAP, R)},
                                           CHUNK);
    Need(p.fill == -1, "plan: no zone filled while every zone holds over half of its time");
  }
  // the time of a zone is what its memory holds where that is less than 30 s: a zone of 10 MiB is full at 10 s
  {
    const auto p = CDoubleCache::PlanTurns({Z(10 * MIB - CHUNK, 10 * MIB, R, true), Z(4 * MIB, 10 * MIB, R)},
                                           CHUNK);
    Need(p.fill == 1, "plan: a zone whose memory holds less than 30 s is at its time once full");
  }
  // the rate of each zone's reader: 4 MiB ahead at 4 MiB/s is 1 s (short), at 0.25 MiB/s 16 s
  {
    const auto p = CDoubleCache::PlanTurns(
        {Z(8 * MIB, CAP, R, true), Z(4 * MIB, CAP, 0.25 * MIB), Z(4 * MIB, CAP, 4 * MIB)}, CHUNK);
    Need(p.fill == 2, "plan: the time of a zone is at the rate of its own reader");
  }
  // a full zone is not filled (room under a chunk), nor one that holds the file to its end
  {
    Zone done = Z(0, CAP, R);
    done.complete = true;
    const auto p =
        CDoubleCache::PlanTurns({Z(8 * MIB, 8 * MIB + CHUNK / 2, R, true), done, Z(10 * MIB, CAP, R)}, CHUNK);
    Need(p.fill == 2, "plan: neither a full zone nor one at the end of the file is filled");
    Need(p.seconds == 8.0, "plan: a zone at the end of the file does not count as short (seconds " +
                               std::to_string(p.seconds) + ")");
  }
  // a tie (both empty): the reader's zone
  {
    const auto p = CDoubleCache::PlanTurns({Z(40 * MIB, CAP, R, true), Z(0, CAP, R), Z(0, CAP, R, false, true)},
                                           CHUNK);
    Need(p.fill == 2, "plan: on a tie the reader's zone first");
  }
  // where the reader waits, the zone counts as empty
  {
    Zone waiting = Z(5 * MIB, CAP, R, false, true);
    waiting.waiting = true;
    const auto p = CDoubleCache::PlanTurns({Z(8 * MIB, CAP, R, true), Z(2 * MIB, CAP, R), waiting}, CHUNK);
    Need(p.fill == 2, "plan: the zone the reader waits in counts as empty");
  }
  // where the reader waits in the zone written just before, the source goes back to it at once (the connection
  // of that zone is still open); in another zone, the zone filled keeps the source until it is safe
  {
    Zone back = Z(5 * MIB, CAP, R, false, true);
    back.waiting = true;
    back.back = true;
    const auto p = CDoubleCache::PlanTurns({Z(2 * MIB, CAP, R, true), back}, CHUNK);
    Need(p.fill == 1, "plan: the reader waits in the zone written just before: the source goes back to it at once");
    back.back = false;
    const auto q = CDoubleCache::PlanTurns({Z(2 * MIB, CAP, R, true), back}, CHUNK);
    Need(q.fill == 0, "plan: the reader waits in another zone: the zone filled keeps the source until it is safe");
    // where a move of the source is free, it goes there once the zone filled got enough to be worth it
    Zone filled = Z(2 * MIB, CAP, R, true);
    filled.worth = true;
    const auto f = CDoubleCache::PlanTurns({filled, back}, CHUNK);
    Need(f.fill == 1, "plan: a free move: the source goes to the zone the reader waits in once the one filled got enough");
    back.waiting = false;
    const auto g = CDoubleCache::PlanTurns({filled, back}, CHUNK);
    Need(g.fill == 0, "plan: a free move: only for a reader that waits");
  }
  // what the zones hold: the shortest one, once full, and the rate they need together
  {
    const auto p = CDoubleCache::PlanTurns({Z(6 * MIB, 12 * MIB, 2 * MIB, true), Z(9 * MIB, 48 * MIB, 1 * MIB)},
                                           CHUNK);
    Need(p.seconds == 3.0 && p.fullSeconds == 6.0 && p.need == 3.0 * MIB,
         "plan: seconds " + std::to_string(p.seconds) + ", once full " + std::to_string(p.fullSeconds) +
             ", need " + std::to_string(p.need) + " (3, 6 and 3 MiB/s expected)");
  }
}

// CCircularCache's hold: what is kept behind the reader, and the room to write
void Holds()
{
  CCircularCache c(24 * MIB, 8 * MIB);
  c.Open();
  std::vector<char> buf(CHUNK);
  const auto fill = [&](int64_t n)
  {
    int64_t done = 0;
    while (done < n)
    {
      const int w = c.WriteToCache(buf.data(), static_cast<size_t>(std::min<int64_t>(CHUNK, n - done)));
      if (w <= 0)
        break;
      done += w;
    }
    return done;
  };
  const size_t any = std::numeric_limits<size_t>::max();
  fill(32 * MIB);
  c.Seek(20 * MIB); // [0, 32): 20 behind the reader, 12 ahead
  Need(c.GetMaxWriteSize(any) == static_cast<size_t>(12 * MIB), "hold: none, 8 MiB kept behind the reader");
  c.SetHold(4 * MIB);
  Need(c.GetMaxWriteSize(any) == static_cast<size_t>(4 * MIB), "hold: at 4 MiB, 16 MiB kept behind the reader (room " +
                                                                  std::to_string(c.GetMaxWriteSize(any)) + ")");
  Need(fill(8 * MIB) == 4 * MIB && c.IsCachedPosition(4 * MIB) && !c.IsCachedPosition(4 * MIB - 1),
       "hold: the writes stop where they would take the data held");
  c.SetHold(-1);
  Need(c.GetMaxWriteSize(any) == static_cast<size_t>(8 * MIB), "hold: let go, 8 MiB behind again");
  c.SetHold(2 * MIB); // [4, 36): no longer held
  Need(c.GetMaxWriteSize(any) == static_cast<size_t>(8 * MIB), "hold: a hold the zone no longer holds keeps nothing");
  c.SetHold(30 * MIB);
  Need(c.GetMaxWriteSize(any) == static_cast<size_t>(8 * MIB), "hold: a hold ahead of the reader keeps nothing more");
  c.SetHold(10 * MIB);
  c.Reset(0); // not held: a new start
  fill(32 * MIB);
  c.Seek(24 * MIB);
  Need(c.GetMaxWriteSize(any) == static_cast<size_t>(16 * MIB), "hold: a Reset() to a position not held lets it go");
}

// the file: a byte of each position
constexpr int64_t FILE_SIZE = 256 * MIB;
uint8_t ByteAt(int64_t pos)
{
  return static_cast<uint8_t>((static_cast<uint64_t>(pos) * 0x9E3779B97F4A7C15ull) >> 56);
}

class Cache : public CDoubleCache
{
public:
  explicit Cache(size_t memory)
    : CDoubleCache(new CCircularCache(memory / 2 - memory / 8, memory / 8), 2 * CHUNK)
  {
  }
  CCacheStrategy* ReadZone() const { return Reading(); }
  CCacheStrategy* WriteZone() const { return m_pCache.load(); }
  size_t Zones() const { return m_count; }
  CCacheStrategy* ZoneAt(size_t i) const { return Zone(i); }
  // the cache thread writes this zone (as PlanTurn() would choose it)
  void WriteZone(CCacheStrategy* zone)
  {
    std::unique_lock lock(m_turnsLock);
    for (size_t i = 0; i < MAX_ZONES; ++i)
      if (Zone(i) == zone)
        WriteIn(i);
  }
  // CFileCache waits for data in the zone read (WaitForCacheData())
  void Waits(bool waits) { m_readerWaits = waits; }
  // the clock of the rates: still, unless the test moves it
  std::chrono::steady_clock::time_point Now() const override { return m_now; }
  void Wait(double seconds)
  {
    m_now += std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(seconds));
  }

private:
  std::chrono::steady_clock::time_point m_now{};
};

// the cache as CFileCache drives it, synchronously: the reader's Seek() and reads, the cache thread's handshake on
// a miss and its writes into the zone it writes
class Driver
{
public:
  Driver(bool allow, size_t memory) : m_cache(memory)
  {
    m_cache.Open();
    if (allow)
      m_cache.AllowTurns();
  }
  Cache& cache() { return m_cache; }
  int handshakes = 0;
  int waits = 0;
  int64_t written = 0;
  bool dataOk = true;

  // CFileCache::Seek(): the cache; where it says to wait (a place just past the data of its zone), the reader waits
  // while the cache thread fills, and seeks again; then (where it says no) the cache thread
  bool Seek(int64_t pos)
  {
    const auto start = std::chrono::steady_clock::now();
    int64_t at = m_cache.Seek(pos);
    // (a zone waits up to 5 s for what lies just past its data, and nothing fills it here: each such seek would
    // make the test five seconds longer, so the first one ends it)
    if (std::chrono::steady_clock::now() - start > std::chrono::seconds(4))
    {
      Need(false, "a seek just past the data of its zone waited in the zone, not for the cache thread");
      std::printf("FAILED: %d of %d\n", g_failed, g_checks);
      std::exit(1);
    }
    if (at == CACHE_RC_WOULD_BLOCK)
    {
      ++waits;
      for (int i = 0; i < 1024 && at == CACHE_RC_WOULD_BLOCK; ++i)
      {
        m_cache.Waits(true);
        Step();
        m_cache.Waits(false);
        at = m_cache.Seek(pos);
      }
    }
    if (at == pos)
      return true;
    ++handshakes;
    const int64_t end = m_cache.CachedDataEndPosIfSeekTo(pos);
    m_cache.ClearEndOfInput();
    m_cache.Reset(pos);
    m_write = m_cache.CachedDataEndPos();
    return m_write == end;
  }
  // the cache thread writes up to n bytes ahead into the zone it writes, from where the source is
  int64_t Write(int64_t n)
  {
    int64_t done = 0;
    std::vector<char> buf(CHUNK);
    while (done < n && m_write < FILE_SIZE)
    {
      const size_t room = m_cache.GetMaxWriteSize(static_cast<size_t>(std::min<int64_t>(CHUNK, n - done)));
      if (room == 0)
        break;
      const size_t want = static_cast<size_t>(std::min<int64_t>(room, FILE_SIZE - m_write));
      for (size_t i = 0; i < want; ++i)
        buf[i] = static_cast<char>(ByteAt(m_write + static_cast<int64_t>(i)));
      const int w = m_cache.WriteToCache(buf.data(), want);
      if (w <= 0)
        break;
      m_write += w;
      done += w;
      written += w;
    }
    return done;
  }
  // one round of Process() by turns: PlanTurn(), then a chunk into the zone it writes
  int64_t Step()
  {
    const CDoubleCache::STurn turn = Plan();
    return turn.action == Action::WRITE ? Write(CHUNK) : 0;
  }
  // the reader reads n bytes from pos as CFileCache::Read() does: where the data of its zone ends, it goes on in
  // the zone that holds what follows (GoOn()), or waits while the cache thread fills
  int64_t ReadOn(int64_t pos, int64_t n)
  {
    if (!Seek(pos))
      return -1;
    int64_t got = 0;
    std::vector<char> buf(32 << 10);
    for (int idle = 0; got < n && idle < 1024;)
    {
      const int r = m_cache.ReadFromCache(buf.data(), static_cast<size_t>(std::min<int64_t>(32 << 10, n - got)));
      if (r > 0)
      {
        for (int i = 0; i < r; ++i)
          dataOk = dataOk && static_cast<uint8_t>(buf[i]) == ByteAt(pos + got + i);
        got += r;
        idle = 0;
        continue;
      }
      if (r != CACHE_RC_WOULD_BLOCK)
        break;
      ++idle;
      m_cache.Waits(true);
      Step();
      m_cache.Waits(false);
    }
    return got;
  }
  // a reader that reads ahead (FFmpeg's buffer for an MP4 read over the network): it seeks to pos and asks for
  // `ask` bytes at once, `reads` times, taking what its zone holds there each time; what it took, checked
  int64_t Take(int64_t pos, int64_t ask, int reads = 1)
  {
    if (!Seek(pos))
      return -1;
    int64_t took = 0;
    std::vector<char> buf(static_cast<size_t>(ask));
    for (int n = 0; n < reads; ++n)
    {
      const int r = m_cache.ReadFromCache(buf.data(), buf.size());
      if (r <= 0)
        break;
      for (int i = 0; i < r; ++i)
        dataOk = dataOk && static_cast<uint8_t>(buf[i]) == ByteAt(pos + took + i);
      took += r;
    }
    return took;
  }
  // the reader reads n bytes from pos (it seeks there first), checking them
  int64_t Read(int64_t pos, int64_t n)
  {
    if (!Seek(pos))
      return -1;
    int64_t got = 0;
    std::vector<char> buf(32 << 10);
    while (got < n)
    {
      const int r = m_cache.ReadFromCache(buf.data(), static_cast<size_t>(std::min<int64_t>(32 << 10, n - got)));
      if (r <= 0)
        break;
      for (int i = 0; i < r; ++i)
        dataOk = dataOk && static_cast<uint8_t>(buf[i]) == ByteAt(pos + got + i);
      got += r;
    }
    return got;
  }
  // PlanTurn() as Process() follows it: where the source goes
  CDoubleCache::STurn Plan()
  {
    const CDoubleCache::STurn turn = m_cache.PlanTurn(CHUNK, FILE_SIZE);
    if (turn.action == Action::MOVE)
      m_write = turn.position;
    return turn;
  }
  int64_t WritePos() const { return m_write; }
  // the cache thread fills this zone from its end
  void Fill(CCacheStrategy* zone)
  {
    m_cache.WriteZone(zone);
    m_write = zone->CachedDataEndPos();
  }

private:
  Cache m_cache;
  int64_t m_write = 0;
};

constexpr size_t MEMORY = 64 * MIB; // two zones of 32 MiB (24 ahead, 8 behind)
constexpr int64_t A = 0, B = 64 * MIB, C = 160 * MIB;

// three places read by turns: the first visit of each is a miss, the next ones returns; each visit reads
// `piece` bytes after the cache thread wrote `ahead` bytes ahead in the zone of the place
void Rounds(Driver& d, int rounds, int64_t piece, int64_t ahead, std::vector<int64_t>& at,
            const std::vector<int64_t>& places)
{
  for (int r = 0; r < rounds; ++r)
  {
    for (size_t i = 0; i < places.size(); ++i)
    {
      if (at[i] < 0)
        at[i] = places[i];
      d.Seek(at[i]);
      if (!d.cache().InTurns())
        d.Write(ahead);
      const int64_t got = d.Read(at[i], piece);
      at[i] += std::max<int64_t>(got, 0);
    }
  }
}

// one visit: the reader seeks to pos; without turns the cache thread writes `ahead` bytes ahead there; the reader
// reads `piece` bytes
void Visit(Driver& d, int64_t pos, int64_t piece, int64_t ahead)
{
  d.Seek(pos);
  if (!d.cache().InTurns())
    d.Write(ahead);
  d.Read(pos, piece);
}

void Turns()
{
  // Kodi's double cache as it was: no turns without AllowTurns(), whatever the reader does
  {
    Driver d(false, MEMORY);
    std::vector<int64_t> at(2, -1);
    Rounds(d, 6, 256 << 10, 1 * MIB, at, {A, B});
    Need(!d.cache().InTurns(), "no turns without AllowTurns()");
    Need(d.handshakes == 11, "without turns every change of zone stops the cache thread (" +
                                 std::to_string(d.handshakes) + " of 11: the cache starts at the first place)");
    Need(d.dataOk, "the bytes read without turns are the file's");
  }
  // five quick returns: not yet; the sixth: the turns
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    Rounds(d, 1, 256 << 10, 1 * MIB, at, {A, B}); // two misses
    Rounds(d, 2, 256 << 10, 1 * MIB, at, {A, B}); // returns 1 to 4
    Rounds(d, 1, 256 << 10, 1 * MIB, at, {A}); // return 5
    Need(!d.cache().InTurns(), "no turns after five quick returns");
    Visit(d, at[1], 256 << 10, 1 * MIB);
    at[1] += 256 << 10;
    Need(d.cache().InTurns(), "the turns at the sixth quick return");
    Need(!CLogStub::Lines().empty() && CLogStub::Lines().back().find("filled by turns") != std::string::npos,
         "a line of the log says the turns began");
    Need(d.dataOk, "the bytes read before the turns are the file's");
  }
  // a return after a long read (4 MiB) ends the count: four quick ones, a long one, five quick ones is no turns
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    Rounds(d, 1, 256 << 10, 1 * MIB, at, {A, B});
    Rounds(d, 2, 256 << 10, 1 * MIB, at, {A, B}); // four quick returns
    d.Write(6 * MIB);
    at[1] += d.Read(at[1], 5 * MIB); // 5 MiB more where the reader is (B)
    Rounds(d, 1, 256 << 10, 1 * MIB, at, {A, B}); // a long one, then a quick one
    Rounds(d, 2, 256 << 10, 1 * MIB, at, {A, B}); // quick ones 2 to 5
    Need(!d.cache().InTurns(), "a return after reading 5 MiB ends the count of quick returns");
    Rounds(d, 1, 256 << 10, 1 * MIB, at, {A});
    Need(d.cache().InTurns(), "six quick returns after it begin the turns");
  }
  // returns that land away from where the reader left the zone (a user's seeks, the probes of a demuxer) do not
  // count: 2.5 MiB past it, 1.5 MiB before it; at 1.9 MiB past it and 0.9 MiB before it, they do
  {
    Driver d(true, MEMORY);
    int64_t a = A, b = B;
    Visit(d, a, 64 << 10, 20 * MIB);
    a += 64 << 10;
    Visit(d, b, 64 << 10, 20 * MIB);
    b += 64 << 10;
    for (int i = 0; i < 4; ++i)
    {
      a += 5 * MIB / 2;
      Visit(d, a, 64 << 10, 0);
      a += 64 << 10;
      b += 5 * MIB / 2;
      Visit(d, b, 64 << 10, 0);
      b += 64 << 10;
    }
    Need(!d.cache().InTurns(), "eight quick returns 2.5 MiB past where the reader left each zone: no turns");
    for (int i = 0; i < 4; ++i)
    {
      Visit(d, a - 3 * MIB / 2, 2 * MIB, 0);
      a += MIB / 2;
      Visit(d, b - 3 * MIB / 2, 2 * MIB, 0);
      b += MIB / 2;
    }
    Need(!d.cache().InTurns(), "eight quick returns 1.5 MiB before where the reader left each zone: no turns");
    for (int i = 0; i < 3; ++i)
    {
      a += 19 * MIB / 10;
      Visit(d, a, 64 << 10, 0);
      a += 64 << 10;
      Visit(d, b - 9 * MIB / 10, 1 * MIB, 0);
      b += MIB / 10;
    }
    Need(d.cache().InTurns(), "six quick returns 1.9 MiB past and 0.9 MiB before where the reader left: the turns");
    Need(d.dataOk, "the bytes read at the returns are the file's");
  }
  // by turns: the reader changes zone without the cache thread; a place no zone holds still asks it
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(3, -1);
    Rounds(d, 6, 256 << 10, 2 * MIB, at, {A, B, C});
    Need(d.cache().InTurns() && d.cache().Zones() == 4, "three places: the turns, in the four zones of the memory shared out");
    // a zone that holds no data (the memory shared out) takes no place: the cache thread fills only zones that hold
    // a place of the reader
    {
      int empty = 0;
      for (size_t i = 0; i < 4; ++i)
      {
        CCacheStrategy* z = d.cache().ZoneAt(i);
        empty += z && z->CachedDataEndPos() == z->CachedDataStartPos() ? 1 : 0;
      }
      bool placed = true;
      for (int i = 0; i < 24; ++i)
      {
        d.Step();
        CCacheStrategy* w = d.cache().WriteZone();
        placed = placed && (w->IsCachedPosition(at[0]) || w->IsCachedPosition(at[1]) || w->IsCachedPosition(at[2]));
      }
      Need(empty >= 1 && placed, "three places: a zone that holds no data takes no place (" + std::to_string(empty) +
                                     " empty; the zone filled holds a place each time)");
    }
    const int before = d.handshakes;
    CCacheStrategy* written = d.cache().WriteZone();
    Rounds(d, 2, 128 << 10, 0, at, {A, B, C});
    Need(d.handshakes == before, "by turns the reader changes zone without the cache thread (" +
                                     std::to_string(d.handshakes - before) + " handshakes)");
    Need(d.cache().WriteZone() == written, "by turns a change of zone of the reader does not change the zone written");
    Need(d.cache().ReadZone() != written, "by turns the zone read is the reader's");
    d.Read(200 * MIB, 64 << 10);
    Need(d.handshakes == before + 1, "by turns a place no zone holds is asked of the cache thread");
    Need(d.dataOk, "the bytes read by turns are the file's");
  }
  // by turns: PlanTurn() moves the source to the end of the zone the reader runs short in; the rates of the readers
  {
    Driver d(true, MEMORY);
    d.cache().SetStreamRate(1 * MIB); // 0.5 MiB/s for each of two zones, until measured
    std::vector<int64_t> at(2, -1);
    Rounds(d, 4, 256 << 10, 2 * MIB, at, {A, B});
    Need(d.cache().InTurns(), "two places: the turns");
    // the reader is in the zone of B (3 MiB ahead: 6 s); the zone of A is filled 20 MiB ahead (40 s)
    CCacheStrategy* zb = d.cache().ReadZone();
    d.Read(at[0], 64 << 10);
    CCacheStrategy* za = d.cache().ReadZone();
    at[0] += 64 << 10;
    d.Read(at[1], 64 << 10);
    at[1] += 64 << 10;
    d.Fill(za);
    d.Write(20 * MIB);
    const CDoubleCache::STurn t = d.Plan();
    Need(t.action == Action::MOVE && d.cache().WriteZone() == zb && t.position == zb->CachedDataEndPos(),
         "by turns the source moves to the end of the zone under half of its time");
    const CDoubleCache::STurn u = d.Plan();
    Need(u.action == Action::WRITE, "the zone the source moved to is filled next");
    Need(t.need == 1.0 * MIB, "until measured the zones share the rate of the stream (" + std::to_string(t.need) + ")");
    // a second after the turns began, 5.3125 MiB read in the zone of B since (5 MiB now), 0.0625 MiB in the zone of
    // A: each rate goes a fifth of the way (averaged over 4 s) from 0.5 MiB/s to what was measured
    d.Write(6 * MIB);
    at[1] += d.Read(at[1], 5 * MIB);
    d.cache().Wait(1.0);
    const CDoubleCache::STurn v = d.Plan();
    const double want = (0.5 + (5.3125 - 0.5) / 5 + 0.5 + (0.0625 - 0.5) / 5) * MIB;
    Need(std::abs(v.need - want) < 1024, "the rates of the readers, measured: " + std::to_string(v.need / MIB) +
                                             " MiB/s together (" + std::to_string(want / MIB) + " expected)");
    Need(d.dataOk, "the bytes read by turns are the file's (two places)");
  }
  // the zone at the end of the file: marked, and never filled
  {
    Driver e(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    Rounds(e, 4, 256 << 10, 2 * MIB, at, {A, FILE_SIZE - 3 * MIB});
    Need(e.cache().InTurns(), "a place at the end of the file: the turns");
    CCacheStrategy* end = e.cache().ReadZone();
    e.Read(at[0], 64 << 10);
    e.Fill(e.cache().ReadZone());
    e.Write(1 * MIB);
    int moves = 0;
    for (int i = 0; i < 8; ++i)
    {
      const CDoubleCache::STurn t = e.Plan();
      moves += t.action == Action::MOVE && e.cache().WriteZone() == end ? 1 : 0;
      e.Write(1 * MIB);
    }
    Need(moves == 0, "by turns the zone that holds the file to its end is never filled again");
    e.Read(FILE_SIZE - 64 * 1024, 64 * 1024);
    std::vector<char> buf(64 << 10);
    Need(e.cache().ReadFromCache(buf.data(), buf.size()) == 0,
         "by turns the zone that holds the file to its end gives its reader the end of the file");
  }
  // each zone keeps its place: the nearest reader; two places close together share a zone
  {
    Driver d(true, MEMORY);
    const int64_t b = A + 12 * MIB;
    std::vector<int64_t> at(2, -1);
    Rounds(d, 4, 256 << 10, 2 * MIB, at, {A, b});
    Need(d.cache().InTurns(), "the turns (places 12 MiB apart)");
    // the zone of A is filled to 22 MiB: it holds the place of B too
    d.Read(at[0], 64 << 10);
    at[0] += 64 << 10;
    CCacheStrategy* za = d.cache().ReadZone();
    d.Fill(za);
    d.Write(20 * MIB);
    d.Read(at[0] + 4 * MIB, 64 << 10);
    Need(d.cache().ReadZone() == za, "a place 4 MiB ahead stays in the zone read (it keeps 8 MiB behind)");
    d.Read(at[0], 64 << 10);
    Need(d.cache().ReadZone() == za && za->IsCachedPosition(at[0]), "and the place left is still there");
    d.Read(at[1], 64 << 10);
    Need(d.cache().ReadZone() != za, "a place 12 MiB ahead that the zone read also holds goes to its own zone");
    Need(d.dataOk, "the bytes read across the places are the file's");
  }
  // the reader stays in one place: the turns end, and the zone written is the one it reads
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    Rounds(d, 4, 256 << 10, 2 * MIB, at, {A, B});
    Need(d.cache().InTurns(), "the turns (before staying)");
    d.Seek(at[0]);
    for (int i = 0; i < 12; ++i)
    {
      d.Fill(d.cache().ReadZone());
      d.Write(4 * MIB);
      at[0] += d.Read(at[0], 2 * MIB);
      d.Plan();
    }
    Need(!d.cache().InTurns(), "the turns end once the reader reads one place for 24 MiB");
    Need(d.cache().WriteZone() == d.cache().ReadZone(), "after the turns the zone written is the one read");
    Need(d.dataOk, "the bytes read in one place are the file's");
  }
  // the source fails: one zone again, the reader's
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(3, -1);
    Rounds(d, 6, 256 << 10, 2 * MIB, at, {A, B, C});
    Need(d.cache().InTurns(), "the turns (before the source fails)");
    d.Read(at[1], 64 << 10);
    const int64_t end = d.cache().LeaveTurns();
    Need(!d.cache().InTurns() && d.cache().WriteZone() == d.cache().ReadZone() &&
             end == d.cache().ReadZone()->CachedDataEndPos(),
         "LeaveTurns(): no turns, the zone written is the reader's and the source goes to its end");
  }
  // a miss by turns takes the zone the reader left longest ago (not the one written longest ago, nor the one the
  // cache thread used longest ago: the reader changes zone without it), whichever place it left first
  for (size_t p = 0; p < 2; ++p)
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    Rounds(d, 4, 256 << 10, 2 * MIB, at, {A, B});
    const std::string order = p ? " (B left first)" : " (A left first)";
    Need(d.cache().InTurns() && d.cache().Zones() == 2, "two zones by turns" + order);
    d.Read(at[p], 64 << 10);
    CCacheStrategy* left = d.cache().ReadZone(); // left first
    d.Read(at[1 - p], 64 << 10);
    CCacheStrategy* last = d.cache().ReadZone();
    // the zone written is the one the reader read last
    d.Fill(last);
    d.Read(C, 64 << 10);
    Need(d.cache().ReadZone() == left, "by turns a miss takes the zone the reader left longest ago" + order);
    Need(last->IsCachedPosition(at[1 - p]), "the zone the reader left last keeps its place" + order);
  }
  // Close(): no turns
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    Rounds(d, 4, 256 << 10, 2 * MIB, at, {A, B});
    d.cache().Close();
    Need(!d.cache().InTurns(), "Close() ends the turns");
  }
}
// two places by turns, 12 MiB apart (or `apart`), at 1 MiB/s each
void TwoPlaces(Driver& d, int64_t apart, std::vector<int64_t>& at, CCacheStrategy*& behind, CCacheStrategy*& ahead)
{
  d.cache().SetStreamRate(2 * MIB);
  Rounds(d, 4, 256 << 10, 2 * MIB, at, {A, A + apart});
  d.Read(at[0], 64 << 10);
  at[0] += 64 << 10;
  behind = d.cache().ReadZone();
  d.Read(at[1], 64 << 10);
  at[1] += 64 << 10;
  ahead = d.cache().ReadZone();
}

void Runs()
{
  // the zone behind runs into the zone ahead: it stops at its start, which the zone ahead keeps for it, and the
  // reader behind goes on into it without the cache thread; then both places are in one zone, held 1 MiB before
  // the one behind while the leader has 3 s (TURN_SHORT) of room, let go beyond
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    CCacheStrategy *za = nullptr, *zb = nullptr;
    TwoPlaces(d, 12 * MIB, at, za, zb);
    Need(d.cache().InTurns() && za != zb, "runs: the turns, a zone for each place (12 MiB apart)");
    const int64_t begB = zb->CachedDataStartPos();
    const int before = d.handshakes;
    int64_t endA = 0, crossed = -1;
    bool kept = true;
    for (int i = 0; i < 4000 && at[0] < begB + 2 * MIB; ++i)
    {
      d.Step();
      endA = std::max(endA, za->CachedDataEndPos());
      if (i % 2)
        continue;
      at[0] += std::max<int64_t>(d.ReadOn(at[0], 64 << 10), 0);
      at[1] += std::max<int64_t>(d.ReadOn(at[1], 64 << 10), 0);
      kept = kept && (at[0] >= begB || zb->CachedDataStartPos() <= begB);
      if (crossed < 0 && at[0] >= begB)
        crossed = at[1];
    }
    Need(at[0] >= begB + 2 * MIB && d.handshakes == before,
         "runs: the reader behind goes on into the zone ahead without the cache thread (" +
             std::to_string(d.handshakes - before) + " handshakes, " + std::to_string((at[0] - begB) / MIB) +
             " MiB into it)");
    Need(endA <= begB + CHUNK, "runs: the zone behind stops at the start of the zone ahead, its last chunk past it at "
                               "most (nothing fetched twice; it ends " + std::to_string(endA - begB) + " past it)");
    Need(kept && crossed - begB > 8 * MIB + CHUNK,
         "runs: the zone ahead keeps its start for the place behind, further back than its own 8 MiB (its reader " +
             std::to_string((crossed - begB) / MIB) + " MiB past it)");
    Need(d.dataOk, "runs: the bytes read across the run are the file's");

    // the leader goes on alone, 27 MiB ahead of the place behind: held (TURN_SAFE would not be), and a return 0.5 MiB
    // behind that place is read there, after the leader read last (the zone keeps 8 MiB behind it only) and its zone
    // was filled as far as it keeps
    const int handshakes = d.handshakes;
    for (int i = 0; i < 4000 && at[1] - at[0] < 27 * MIB; ++i)
    {
      d.Step();
      at[1] += std::max<int64_t>(d.ReadOn(at[1], 256 << 10), 0);
      at[0] += std::max<int64_t>(d.ReadOn(at[0], 32 << 10), 0);
    }
    at[1] += std::max<int64_t>(d.ReadOn(at[1], 64 << 10), 0);
    d.Plan();
    d.Fill(zb);
    d.Write(32 * MIB);
    const int64_t back = d.ReadOn(at[0] - MIB / 2, 64 << 10);
    Need(at[1] - at[0] >= 27 * MIB && back == 64 << 10 && d.handshakes == handshakes,
         "runs: kept while the leader has 3 s of room (" + std::to_string((at[1] - at[0]) / MIB) +
             " MiB apart), and a return 0.5 MiB behind the place is read there");
    // 31 MiB apart: let go
    for (int i = 0; i < 4000 && at[1] - at[0] < 31 * MIB; ++i)
    {
      d.Step();
      at[1] += std::max<int64_t>(d.ReadOn(at[1], 256 << 10), 0);
    }
    for (int i = 0; i < 64; ++i)
      d.Step();
    Need(zb->CachedDataStartPos() > at[0], "runs: let go once the leader would have less than 3 s of room");
    Need(d.dataOk, "runs: the bytes read by the two places in one zone are the file's");
  }
  // the zone ahead keeps its start for the place behind before the zone behind reaches it (the run behind stops
  // there while the leader has 6 s, TURN_SAFE, of room), and once linked keeps the data after the zone behind while
  // the leader has 3 s (TURN_SHORT)
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    CCacheStrategy *za = nullptr, *zb = nullptr;
    TwoPlaces(d, 12 * MIB, at, za, zb);
    Need(d.cache().InTurns() && za != zb, "runs: the turns, a zone for each place (12 MiB apart, filled ahead)");
    const int64_t begB = zb->CachedDataStartPos();
    // the leader 10 MiB into its zone (beyond the 8 MiB the zone keeps behind it), the place behind 11 MiB before
    // that zone: its zone filled as far as it keeps
    d.Fill(zb);
    d.Write(12 * MIB);
    at[1] += std::max<int64_t>(d.Read(at[1], 9 * MIB), 0);
    d.Plan();
    d.Fill(zb);
    d.Write(32 * MIB);
    Need(at[1] - begB > 8 * MIB + CHUNK && zb->CachedDataStartPos() <= begB,
         "runs: the zone ahead keeps its start for the place behind before the zone behind reaches it (from " +
             std::to_string(zb->CachedDataStartPos() - begB) + " past it, the leader " +
             std::to_string((at[1] - begB) / MIB) + " MiB into it)");
    // the zone behind filled up to the data of the zone ahead (linked), the leader 26 MiB ahead of the place behind
    // (27 MiB from where that place is kept: 3 s of room, not 6)
    d.Fill(za);
    d.Write(zb->CachedDataStartPos() - za->CachedDataEndPos() + CHUNK);
    at[1] += std::max<int64_t>(d.Read(at[1], 5 * MIB), 0);
    d.Plan();
    d.Fill(zb);
    d.Write(32 * MIB);
    Need(at[1] - at[0] >= 26 * MIB && zb->CachedDataStartPos() <= za->CachedDataEndPos(),
         "runs: linked, the zone ahead keeps the data after the zone behind while the leader has 3 s of room (" +
             std::to_string((at[1] - at[0]) / MIB) + " MiB apart, from " +
             std::to_string(zb->CachedDataStartPos() - za->CachedDataEndPos()) + " past the zone behind)");
    Need(d.dataOk, "runs: the bytes read ahead of the run are the file's");
  }
  // places too far apart for a zone (30 MiB in 32): no hold, the zone ahead fills for its own reader
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    CCacheStrategy *za = nullptr, *zb = nullptr;
    TwoPlaces(d, 30 * MIB, at, za, zb);
    Need(d.cache().InTurns() && za != zb, "runs: the turns (places 30 MiB apart)");
    const int64_t begB = zb->CachedDataStartPos();
    for (int i = 0; i < 4000 && at[1] < begB + 14 * MIB; ++i)
    {
      d.Step();
      at[1] += std::max<int64_t>(d.ReadOn(at[1], 128 << 10), 0);
      at[0] += std::max<int64_t>(d.ReadOn(at[0], 16 << 10), 0);
    }
    for (int i = 0; i < 256; ++i)
      d.Step();
    Need(zb->CachedDataEndPos() - at[1] >= 22 * MIB && zb->CachedDataStartPos() > begB,
         "runs: too far apart, the zone ahead keeps nothing for the place behind and fills ahead of its reader (" +
             std::to_string((zb->CachedDataEndPos() - at[1]) / MIB) + " MiB ahead)");
    Need(d.dataOk, "runs: the bytes read 30 MiB apart are the file's");
  }
  // a place that goes on up to 2 MiB past the data of its zone waits there (no new zone); 3 MiB past, a new place
  {
    Driver d(true, MEMORY);
    std::vector<int64_t> at(2, -1);
    CCacheStrategy *za = nullptr, *zb = nullptr;
    TwoPlaces(d, 64 * MIB, at, za, zb);
    Need(d.cache().InTurns(), "runs: the turns (places 64 MiB apart)");
    // the reader reads its place to the end of the data of its zone, then goes on 1 MiB further
    const int64_t end = za->CachedDataEndPos();
    at[0] += d.Read(at[0], end - at[0]);
    const int handshakes = d.handshakes;
    const int waits = d.waits;
    const int64_t got = d.ReadOn(end + MIB, 64 << 10);
    Need(got == 64 << 10 && d.handshakes == handshakes && d.waits == waits + 1 && d.cache().ReadZone() == za,
         "runs: a place 1 MiB past the data of its zone waits there while the cache thread fills it (" +
             std::to_string(d.handshakes - handshakes) + " handshakes, " + std::to_string(d.waits - waits) +
             " waits)");
    d.Read(za->CachedDataEndPos() + 3 * MIB, 64 << 10);
    Need(d.handshakes == handshakes + 1, "runs: 3 MiB past it is a new place, asked of the cache thread");
    Need(d.dataOk, "runs: the bytes read after the wait are the file's");
  }
}

// a reader that reads ahead: FFmpeg's buffer for an MP4 whose tracks lie up to 8 MiB apart, read over the network
// (ff_configure_buffers_for_index()), asks for up to 16 MiB at once and takes all that its zone holds
// (3.0.1, #51) the subtitles of an MP4 whose tracks lie apart: the video and the sound are read by turns, and every
// few of their visits a sample of the subtitles, far from both and each time 6 MiB on, where no zone was. With two
// zones it takes the one of the video or of the sound: the reads of the subtitles do not end the count of what misses
// because of it, and the memory goes to four; then nothing of the video or of the sound misses any more
void Subtitles()
{
  constexpr int64_t USED = 170 << 10;
  Driver d(true, 256 * MIB);
  d.cache().FreeMoves(true);
  d.cache().SetStreamRate(5 * MIB);
  int64_t video = 0, sound = 100 * MIB, words = 180 * MIB;
  const auto visit = [&d](int64_t& at, int64_t on)
  {
    d.Seek(at);
    if (d.cache().InTurns())
      d.Step();
    else
      d.Write(MIB);
    d.Take(at, 16 * MIB);
    at += on;
  };
  const auto rounds = [&](int n)
  {
    int misses = 0;
    for (int i = 0; i < n; ++i)
    {
      for (int k = 0; k < 5; ++k)
      {
        const int before = d.handshakes;
        visit(video, USED);
        visit(sound, USED);
        misses += d.handshakes - before;
      }
      visit(words, 6 * MIB);
    }
    return misses;
  };
  rounds(2);
  Need(d.cache().InTurns() && d.cache().Zones() == 2, "subtitles far on each time: by turns between two zones at first");
  rounds(3);
  Need(d.cache().Zones() > 2, "subtitles far on each time: a third zone within a few of them");
  rounds(1);
  const int misses = rounds(6);
  Need(misses == 0, "subtitles far on each time: with four zones the video and the sound keep theirs (" +
                        std::to_string(misses) + " misses in 60 visits)");
  Need(d.dataOk, "subtitles far on each time: the bytes are the file's");
}

// (3.0.1, #51) where a move of the source is free, what a zone gets before the source goes where the reader waits is
// what the source sends in 25 ms, up to 2 MiB: of a slow network, not 2 MiB for a sample of a few KB
int64_t BeforeTheMove(double sourceRate)
{
  Driver d(true, 256 * MIB);
  d.cache().FreeMoves(true);
  d.cache().SetStreamRate(6 * MIB);
  std::vector<int64_t> at(3, -1);
  Rounds(d, 6, 256 << 10, 2 * MIB, at, {A, B, C});
  d.cache().SetSourceRate(sourceRate);
  int64_t a = A + 24 * MIB, b = B + 24 * MIB;
  d.ReadOn(a, 64 << 10); // both new places, empty
  d.ReadOn(b, 64 << 10);
  const int64_t before = d.written;
  d.ReadOn(a + (64 << 10), 4 * MIB); // the reader waits in the first
  return d.written - before;
}

void Worth()
{
  const int64_t slow = BeforeTheMove(10e6), fast = BeforeTheMove(200e6), unknown = BeforeTheMove(0);
  const std::string what = std::to_string(slow >> 10) + " KiB at 10 MB/s, " + std::to_string(fast >> 10) +
                           " at 200, " + std::to_string(unknown >> 10) + " not known";
  Need(slow + MIB <= fast, "a move of the source: a slow one goes at once where the reader waits (" + what + ")");
  Need(fast == unknown, "a move of the source: a fast one, or one not known, once a zone got 2 MiB (" + what + ")");
  std::printf("a move: %s\n", what.c_str());
}

void Takes()
{
  constexpr int64_t ASK = 16 * MIB;
  constexpr int64_t USED = 256 << 10;
  // one visit: without turns the cache thread writes `ahead` bytes there; the reader takes all that its zone holds,
  // up to 16 MiB, uses 256 KiB and goes on elsewhere (it comes back 256 KiB past where it went to)
  const auto visit = [&](Driver& d, int64_t& at, int64_t ahead)
  {
    d.Seek(at);
    if (!d.cache().InTurns())
      d.Write(ahead);
    const int64_t took = d.Take(at, ASK);
    at += USED;
    return took;
  };
  // two places: a miss each, then returns; the turns at the sixth (B's third visit back)
  const auto begin = [&](Driver& d, int64_t& a, int64_t& b, int64_t ahead)
  {
    visit(d, a, ahead);
    visit(d, b, ahead);
    for (int i = 0; i < 2; ++i)
    {
      visit(d, a, ahead);
      visit(d, b, ahead);
    }
    visit(d, a, ahead);
    const bool five = d.cache().InTurns();
    visit(d, b, ahead);
    return !five && d.cache().InTurns();
  };
  {
    Driver d(true, MEMORY);
    int64_t a = A, b = B;
    Need(begin(d, a, b, 6 * MIB), "a reader that takes all that its zone holds, up to 16 MiB at once, and comes back "
                                  "past where it went to: no turns at the fifth quick return, the turns at the sixth");
    Need(d.dataOk, "the bytes taken ahead are the file's");
  }
  // a reader that goes back each time to where it went to before (a user's two places, an MP4): no turns
  {
    Driver d(true, MEMORY);
    for (int i = 0; i < 8; ++i)
    {
      int64_t a = A + 8 * MIB, b = B + 8 * MIB;
      visit(d, a, 6 * MIB);
      visit(d, b, 6 * MIB);
    }
    Need(!d.cache().InTurns(), "a reader that takes ahead and goes back each time to where it went to before: no turns");
  }
  // a reader that asks for 2 MiB at once (4 MiB in a visit) holds no more than 2 MiB it did not use: 3 MiB before
  // where its reads stopped is elsewhere; 1.5 MiB before is its place
  {
    Driver d(true, MEMORY);
    int64_t a = A, b = B;
    const auto visit2 = [&](int64_t& at, int64_t back)
    {
      d.Seek(at);
      if (!d.cache().InTurns())
        d.Write(8 * MIB);
      at += d.Take(at, 2 * MIB, 2) - back;
    };
    for (int i = 0; i < 4; ++i)
    {
      visit2(a, 3 * MIB);
      visit2(b, 3 * MIB);
    }
    Need(!d.cache().InTurns(), "a reader that asks for 2 MiB at once, back 3 MiB before where its reads stopped: no "
                               "turns");
    // (the first visit to each place still comes back where the last one left it, 3 MiB before)
    for (int i = 0; i < 3; ++i)
    {
      visit2(a, 3 * MIB / 2);
      visit2(b, 3 * MIB / 2);
    }
    visit2(a, 3 * MIB / 2);
    const bool five = d.cache().InTurns();
    visit2(b, 3 * MIB / 2);
    Need(!five && d.cache().InTurns(), "a reader that asks for 2 MiB at once, back 1.5 MiB before where its reads "
                                       "stopped: no turns at the fifth return, the turns at the sixth");
    Need(d.dataOk, "the bytes taken 2 MiB at a time are the file's");
  }
  // by turns, the rate of each place is what its reader uses there (256 KiB a visit, eight visits in a second: 2
  // MiB/s), not what it takes again: each rate goes a fifth of the way from 0.5 MiB/s (averaged over 4 s)
  {
    Driver d(true, MEMORY);
    int64_t a = A, b = B;
    Need(begin(d, a, b, 6 * MIB), "rates: the turns (a reader that takes ahead)");
    d.Plan();
    int64_t taken = 0;
    for (int i = 0; i < 8; ++i)
    {
      taken += visit(d, a, 0);
      taken += visit(d, b, 0);
    }
    d.cache().Wait(1.0);
    const CDoubleCache::STurn t = d.Plan();
    const double want = 2 * (0.5 + (2.0 - 0.5) / 5) * MIB;
    Need(std::abs(t.need - want) < 1024, "by turns the rates of a reader that takes ahead are what it uses: " +
                                             std::to_string(t.need / MIB) + " MiB/s together (" +
                                             std::to_string(want / MIB) + " expected; it took " +
                                             std::to_string(taken / MIB) + " MiB)");
  }
  // by turns, a zone filled as far as it can keeps the data from where its reader went to: it comes back to it
  // there, without the cache thread
  {
    Driver d(true, MEMORY);
    d.cache().SetStreamRate(1 * MIB);
    int64_t a = A, b = B;
    Need(begin(d, a, b, 6 * MIB), "hold: the turns (a reader that takes ahead)");
    const int64_t took = visit(d, a, 0);
    CCacheStrategy* za = d.cache().ReadZone();
    visit(d, b, 0);
    d.Plan();
    d.Fill(za);
    d.Write(64 * MIB);
    const int before = d.handshakes;
    visit(d, a, 0);
    Need(took > 9 * MIB && d.handshakes == before && d.cache().ReadZone() == za,
         "by turns a zone filled as far as it can keeps what its reader comes back to, " + std::to_string(took / MIB) +
             " MiB behind where its reads stopped (" + std::to_string(d.handshakes - before) + " handshakes)");
    Need(d.dataOk, "the bytes taken where the zone was held are the file's");
  }
  // by turns, the seconds ahead of a reader that took all that its zones hold count from where it went to: 11 MiB in
  // the zone of A, 8 MiB in the zone of B (the visit that began the turns wrote nothing there), at 0.5 MiB/s each:
  // the shortest, 16 s, at the 1 MiB/s of the stream
  {
    Driver d(true, MEMORY);
    d.cache().SetStreamRate(1 * MIB);
    int64_t a = A, b = B;
    Need(begin(d, a, b, 3 * MIB), "seconds: the turns (a reader that takes ahead)");
    visit(d, a, 0);
    visit(d, b, 0);
    const CDoubleCache::STurn t = d.Plan();
    Need(std::abs(t.forward - 16 * MIB) < 64 * 1024, "by turns the zones hold for a reader that took all they hold "
                                                     "what lies past where it went to (" +
                                                         std::to_string(static_cast<double>(t.forward) / MIB) +
                                                         " MiB, 16 expected)");
  }
}
} // namespace

// a jump of the user in a video read in three places by turns: how much the source sends before its reader got 2 MiB
// in each, in pieces of 64 KiB. free: a move of the source costs no request (SMB, NFS)
int64_t Jump(bool free, int& moves)
{
  Driver d(true, 256 * MIB);
  d.cache().FreeMoves(free);
  d.cache().SetStreamRate(6 * MIB);
  std::vector<int64_t> at(3, -1);
  Rounds(d, 6, 256 << 10, 2 * MIB, at, {A, B, C});
  Need(d.cache().InTurns(), "jump: by turns before it");
  const int64_t before = d.written;
  at = {A + 24 * MIB, B + 24 * MIB, C + 24 * MIB};
  int64_t from = d.WritePos();
  moves = 0;
  for (int64_t got = 0; got < 2 * MIB; got += 64 << 10)
  {
    for (int64_t& p : at)
    {
      p += std::max<int64_t>(d.ReadOn(p, 64 << 10), 0);
      moves += std::abs(d.WritePos() - from) > 16 * MIB;
      from = d.WritePos();
    }
  }
  Need(d.dataOk && at[0] == A + 26 * MIB && at[1] == B + 26 * MIB && at[2] == C + 26 * MIB,
       "jump: the reader got what it asked for in each place");
  return d.written - before;
}

void Jumps()
{
  int movesFree = 0, movesAsked = 0;
  const int64_t sentFree = Jump(true, movesFree), sentAsked = Jump(false, movesAsked);
  const std::string what = std::to_string(sentFree / MIB) + " MiB and " + std::to_string(movesFree) +
                           " moves where they are free, " + std::to_string(sentAsked / MIB) + " and " +
                           std::to_string(movesAsked) + " where each is a request";
  Need(sentFree * 2 <= sentAsked, "jump: with free moves the reader waits for less than half as much (" + what + ")");
  Need(movesFree <= 24, "jump: and each move is worth it (" + what + ")");
  std::printf("a jump: %s\n", what.c_str());
}

// a jump of the user in a video read in four places by turns by a reader that takes ahead (FFmpeg's buffer for an
// MP4): it asks for 16 MiB at once, gets the chunk or two that are there, and goes on elsewhere; it comes back some
// 170 KiB past where it went to. Each new place misses once and takes a zone of the places that were left
void JumpAhead()
{
  constexpr int64_t USED = 170 << 10;
  Driver d(true, 256 * MIB);
  d.cache().FreeMoves(true);
  d.cache().SetStreamRate(5 * MIB);
  const auto round = [&d](std::vector<int64_t>& at)
  {
    for (int64_t& p : at)
    {
      d.Seek(p);
      if (d.cache().InTurns())
        d.Step();
      else
        d.Write(MIB);
      d.Take(p, 16 * MIB);
      p += USED;
    }
  };
  std::vector<int64_t> at{0, 24 * MIB, 48 * MIB, 72 * MIB};
  for (int i = 0; i < 12; ++i)
    round(at);
  Need(d.cache().InTurns() && d.cache().Zones() == 4, "a jump of a reader that takes ahead: by turns before it");
  for (int64_t to : {FILE_SIZE / 2, FILE_SIZE / 4})
  {
    at = {to, to + 24 * MIB, to + 48 * MIB, to + 72 * MIB};
    const int before = d.handshakes;
    for (int i = 0; i < 12; ++i)
      round(at);
    Need(d.handshakes - before == 4, "a jump of a reader that takes ahead: each new place misses once (" +
                                         std::to_string(d.handshakes - before) + " in 48 visits)");
  }
  Need(d.dataOk, "a jump of a reader that takes ahead: the bytes are the file's");
}

// how much each read of the source asks for (ReadSize.h)
void ReadSizes()
{
  using namespace std::chrono_literals;
  constexpr int64_t ROOM = 64 * MIB;
  XFILE::CReadSize r;
  const auto sizes = [&r](int n, std::chrono::milliseconds took)
  {
    std::string s;
    for (int i = 0; i < n; ++i)
    {
      const int64_t size = r.Next(ROOM);
      s += (i ? " " : "") + std::to_string(size >> 10);
      r.Took(size, took);
    }
    return s;
  };
  r.Set(CHUNK, CHUNK);
  Need(sizes(8, 3ms) == "128 128 128 128 128 128 128 128", "reads: a source that does not say so keeps the chunk size");
  r.Set(CHUNK, MIB);
  Need(sizes(10, 3ms) == "128 128 128 128 256 256 512 512 1024 1024", "reads: they grow while they go on in one place");
  r.Moved();
  Need(r.Next(ROOM) == 512 << 10, "reads: after a move of the cache's own, from four chunks");
  r.Sought();
  Need(sizes(5, 3ms) == "128 128 128 128 256", "reads: after a seek of the reader, from the chunk size");
  r.Moved();
  Need(r.Next(ROOM) == 256 << 10, "reads: a move does not make them longer");
  r.Set(CHUNK, MIB);
  Need(sizes(6, 50ms) == "128 128 128 128 128 128", "reads: not where each takes 50 ms");
  r.Set(CHUNK, MIB);
  sizes(8, 3ms);
  Need(sizes(4, 150ms) == "1024 512 256 128", "reads: back to half at each slow one, down to the chunk size");
  r.Set(CHUNK, MIB);
  sizes(8, 3ms);
  Need(r.Next(MIB - 1) == CHUNK && r.Next(ROOM) == CHUNK, "reads: the chunk size where a long one has no room");
  r.Set(CHUNK, MIB);
  for (int i = 0; i < 8; ++i)
    r.Took(r.Next(ROOM) - 1, 1ms);
  Need(r.Next(ROOM) == CHUNK, "reads: a read cut short (the end of the file) does not make them longer");
}

void NetworkRanges()
{
  using namespace XFILE;
  // A return crossing two old ranges counts only what was sent twice.
  CReadCoverage bytes;
  bytes.Add(12, 4);
  bytes.Add(20, 4);
  bytes.Add(14, 8);
  Need(bytes.Total() == 16 && bytes.Repeated() == 4, "coverage: two partial overlaps");
  bytes.Add(12, 12);
  Need(bytes.Total() == 28 && bytes.Repeated() == 16, "coverage: one merged span");
  bytes.Add(0, 0);
  bytes.Add(UINT64_MAX - 2, 5);
  Need(bytes.Total() == 28, "coverage: empty and invalid spans");
  CReadCoverage many;
  for (unsigned i = 0; i < 33; ++i)
    many.Add(2 * i, 1);
  many.Add(0, 1);
  many.Add(64, 1);
  const bool retained = many.Total() == 35 && many.Repeated() == 2;
  // Slots 0 and 32 were just refreshed. At the first eviction, slot 1
  // leaves first. Returning to it must not count as an observed repeat.
  for (unsigned i = 33; i < 129; ++i)
    many.Add(2 * i, 1);
  many.Add(2, 1);
  many.Add(0, 1);
  many.Add(64, 1);
  many.Add(256, 1);
  const bool evicted = many.Total() == 135 && many.Repeated() == 5;
  // Merge all 128 live ranges, then reuse every released slot.
  many.Add(0, 257);
  for (unsigned i = 0; i < 127; ++i)
    many.Add(300 + 2 * i, 1);
  many.Add(300, 1);
  many.Add(0, 1);
  Need(retained && evicted && many.Total() == 521 && many.Repeated() == 135,
       "coverage: eviction cannot exaggerate overlap");

  CCircularCache c(24576, 8192);
  Need(c.ShareMemory(2) && c.Open() == CACHE_RC_OK, "split: start with a quarter");
  Need(!c.Split(6145) && c.GetForwardSize() == 12288, "split: one byte short, leave it alone");
  auto other = c.Split(6144);
  Need(other && c.GetForwardSize() == 6144 && other->GetForwardSize() == 6144 &&
           c.GetBackSize() == 2048 && other->GetBackSize() == 2048,
       "split: two eighths including the back buffers");
  if (!other)
    return;
  Need(!other->Split(1) && !c.Split(1), "split: neither slice can be cut again");
  std::vector<char> a(8192, 'a'), b(8192, 'b'), result(8192);
  Need(c.WriteToCache(a.data(), a.size()) == 8192 && other->WriteToCache(b.data(), b.size()) == 8192,
       "split: write all the way to each boundary");
  Need(c.ReadFromCache(result.data(), result.size()) == 8192 && result == a, "split: untouched first slice");
  c.Close();
  Need(other->ReadFromCache(result.data(), result.size()) == 8192 && result == b, "split: independent lifetime");
  other.reset();
  Need(c.ShareMemory(1) && c.GetForwardSize() == 24576, "split: a new session gets the full buffer");
}

int main()
{
  NetworkRanges();
  Plans();
  Jumps();
  JumpAhead();
  Subtitles();
  Worth();
  ReadSizes();
  Holds();
  Turns();
  Runs();
  Takes();
  if (g_failed)
    std::printf("FAILED: %d of %d\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
