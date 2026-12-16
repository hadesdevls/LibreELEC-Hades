/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * filecache_test.cpp: the cache that Kodi keeps of a video read over the network, with its zones (CDoubleCache of the
 * tree, over CCircularCache), driven as CFileCache drives it: the reader's Seek(), on a miss the seek of the cache
 * thread (CachedDataEndPosIfSeekTo(), Reset()), and the writes of the cache thread ahead of the reader, a chunk at a
 * time. A file is read in one, two, three and four places by turns, as the demuxer reads an MP4 whose tracks lie
 * apart in the file (issue #51). Counted: the complete resets once each place was read (what a zone held is dropped
 * and asked from the source again), the bytes taken from the source against those read, and the memory of the zones
 * (the buffers of CCircularCache, through operator new[]).
 * - One and two places: no reset, nothing read twice, the memory as Kodi shares it (two zones of half).
 * - Three and four places: once the file shows them, the same memory goes to four zones (one line of the log), and
 *   no zone is dropped any more in the second half; little is read twice.
 * - Two places with seeks of the user forward and back (the place found again in what a zone dropped): the memory
 *   is not shared.
 * - A cache too small for four zones of two chunks ahead each (the least CFileCache writes into) keeps Kodi's two
 *   zones in three places, and every byte read is still the file's.
 * - The memory of the zones never goes past what the cache was given, also while it is shared out; Close() gives
 *   the zone in use its memory back.
 * Every byte read is checked against the file. Prints FAIL lines and "ALL PASSED: n of n" last.
 */
#include "filesystem/CacheStrategy.h"
#include "filesystem/CircularCache.h"
#include "filesystem/SpecialProtocol.h"
#include "utils/log.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

namespace
{
// the buffers of the zones (arrays of 64 KiB or more): the bytes they hold now, and the most at once
std::atomic<size_t> g_live{0};
std::atomic<size_t> g_peak{0};
constexpr size_t LARGE = 64 * 1024;
} // namespace

void* operator new[](std::size_t n)
{
  void* p = std::malloc(n + 16);
  if (!p)
    throw std::bad_alloc();
  *static_cast<std::size_t*>(p) = n;
  if (n >= LARGE)
  {
    const size_t live = g_live += n;
    size_t peak = g_peak;
    while (live > peak && !g_peak.compare_exchange_weak(peak, live))
    {
    }
  }
  return static_cast<char*>(p) + 16;
}

void operator delete[](void* p) noexcept
{
  if (!p)
    return;
  char* block = static_cast<char*>(p) - 16;
  const std::size_t n = *reinterpret_cast<std::size_t*>(block);
  if (n >= LARGE)
    g_live -= n;
  std::free(block);
}

void operator delete[](void* p, std::size_t) noexcept
{
  operator delete[](p);
}

std::string CSpecialProtocol::TranslatePath(const std::string& path)
{
  return path;
}

namespace
{
using namespace XFILE;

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

// what the cache was given (CFileCache: half for each of the two zones of a video, a quarter of a zone behind the
// reader), its chunk, and the file
constexpr size_t MEMORY = 8 << 20;
constexpr size_t ZONE = MEMORY / 2;
constexpr size_t BACK = ZONE / 4;
constexpr size_t FRONT = ZONE - BACK;
constexpr size_t CHUNK = 128 << 10;
constexpr int64_t FILE_SIZE = 96ll << 20;
// how far the cache thread reads ahead of the reader (its rate limit), and what the demuxer reads at each place
constexpr int64_t AHEAD = 1 << 20;
constexpr size_t PIECE = 16 << 10;
constexpr int64_t SPACING = 24ll << 20;

uint8_t ByteAt(int64_t pos)
{
  return static_cast<uint8_t>((static_cast<uint64_t>(pos) * 0x9E3779B97F4A7C15ull) >> 56);
}

bool SharedLine()
{
  for (const std::string& line : CLogStub::Lines())
    if (line.find("zones") != std::string::npos)
      return true;
  return false;
}

struct Figures
{
  int completeResets = 0; // once each place was read
  int lateResets = 0; // in the second half
  int sourceSeeks = 0;
  int64_t fetched = 0;
  int64_t read = 0;
  bool dataOk = true;
  bool endsAgree = true; // the zone given the place ends where CachedDataEndPosIfSeekTo() said
};

class Driver
{
public:
  // a cache of the given memory, shared as CFileCache shares it (two zones of half, a quarter of a zone behind)
  explicit Driver(size_t memory = MEMORY)
    : m_cache(new CCircularCache(memory / 2 - memory / 8, memory / 8), 2 * static_cast<int64_t>(CHUNK))
  {
    CLogStub::Lines().clear();
    m_cache.Open();
  }
  ~Driver() { m_cache.Close(); }

  // the demuxer reads len bytes at pos, through CFileCache::Seek() and Read()
  void Read(int64_t pos, size_t len, bool counted, bool late)
  {
    if (m_cache.Seek(pos) != pos)
    {
      // the seek of CFileCache: the cache thread asks the source for the end of what a zone holds at pos, and the
      // cache gives pos the zone with the most ahead of it, or drops one for it
      const int64_t maxPos = m_cache.CachedDataEndPosIfSeekTo(pos);
      ++m_figures.sourceSeeks;
      const bool complete = m_cache.Reset(pos);
      m_writePos = m_cache.CachedDataEndPos();
      m_figures.endsAgree = m_figures.endsAgree && m_writePos == maxPos;
      if (complete && counted)
        ++m_figures.completeResets;
      if (complete && late)
        ++m_figures.lateResets;
    }
    m_readPos = pos;
    Fill();
    std::vector<char> buffer(len);
    size_t got = 0;
    while (got < len)
    {
      const int r = m_cache.ReadFromCache(buffer.data() + got, len - got);
      if (r > 0)
      {
        got += static_cast<size_t>(r);
        m_readPos += r;
        continue;
      }
      if (!Fill())
        break;
    }
    m_figures.read += static_cast<int64_t>(got);
    if (got != len)
      m_figures.dataOk = false;
    for (size_t i = 0; i < got && m_figures.dataOk; ++i)
      m_figures.dataOk = static_cast<uint8_t>(buffer[i]) == ByteAt(pos + static_cast<int64_t>(i));
    Fill();
  }

  // the cache thread: a chunk at a time from the source, where the zone in use has room for it, up to AHEAD past the
  // reader
  bool Fill()
  {
    bool wrote = false;
    std::vector<char> chunk(CHUNK);
    while (m_writePos < FILE_SIZE && m_writePos - m_readPos < AHEAD)
    {
      const size_t want = static_cast<size_t>(std::min<int64_t>(CHUNK, FILE_SIZE - m_writePos));
      if (m_cache.GetMaxWriteSize(want) < want)
        break;
      for (size_t i = 0; i < want; ++i)
        chunk[i] = static_cast<char>(ByteAt(m_writePos + static_cast<int64_t>(i)));
      size_t done = 0;
      while (done < want)
      {
        const int w = m_cache.WriteToCache(chunk.data() + done, want - done);
        if (w <= 0)
          break;
        done += static_cast<size_t>(w);
      }
      m_writePos += static_cast<int64_t>(done);
      m_figures.fetched += static_cast<int64_t>(done);
      wrote = wrote || done > 0;
      if (done < want)
        break;
    }
    return wrote;
  }

  CDoubleCache& Cache() { return m_cache; }
  Figures& Get() { return m_figures; }

private:
  CDoubleCache m_cache;
  Figures m_figures;
  int64_t m_readPos = 0;
  int64_t m_writePos = 0;
};

// the places read by turns, each a PIECE at a time from k * SPACING on
Figures ByTurns(int places, int steps, bool& shared, int64_t& forwardAtEnd, size_t memory = MEMORY)
{
  g_peak = g_live.load();
  Driver d(memory);
  std::vector<int64_t> at(static_cast<size_t>(places));
  for (int k = 0; k < places; ++k)
    at[static_cast<size_t>(k)] = k * SPACING;
  for (int step = 0; step < steps; ++step)
  {
    const size_t k = static_cast<size_t>(step % places);
    d.Read(at[k], PIECE, step >= places, step >= steps / 2);
    at[k] += static_cast<int64_t>(PIECE);
  }
  shared = SharedLine();
  forwardAtEnd = d.Cache().GetForwardSize();
  return d.Get();
}

void Places(int places)
{
  const std::string name = std::to_string(places) + (places == 1 ? " place" : " places");
  bool shared = false;
  int64_t forward = 0;
  const int steps = 1500;
  const Figures f = ByTurns(places, steps, shared, forward);
  const size_t peak = g_peak;
  std::printf("FILECACHE %s by turns: %d complete resets once each was read (%d in the second half), %d seeks of "
              "the source, %.1f MiB from the source for %.1f MiB read; memory shared among more zones: %s; room "
              "ahead in the zone in use %lld KiB; the zones' memory at most %.1f MiB of %.1f\n",
              name.c_str(), f.completeResets, f.lateResets, f.sourceSeeks, f.fetched / 1048576.0,
              f.read / 1048576.0, shared ? "yes" : "no", static_cast<long long>(forward / 1024),
              peak / 1048576.0, MEMORY / 1048576.0);
  Need(f.dataOk, name + ": every byte read is the file's");
  Need(f.endsAgree, name + ": the zone given a place ends where CachedDataEndPosIfSeekTo() said");
  Need(peak <= MEMORY, name + ": the memory of the zones stays within what the cache was given");
  const int64_t readTwice = f.fetched - f.read;
  if (places <= 2)
  {
    Need(f.completeResets == 0, name + ": no zone is dropped once each place was read");
    Need(readTwice <= places * (AHEAD + static_cast<int64_t>(CHUNK)),
         name + ": nothing is asked from the source twice");
    Need(!shared && forward == static_cast<int64_t>(FRONT),
         name + ": the zones are Kodi's, two with half of the memory");
  }
  else
  {
    Need(shared && forward == static_cast<int64_t>(FRONT / 2),
         name + ": the memory goes to four zones once the file shows the places");
    Need(f.lateResets == 0, name + ": no zone is dropped in the second half");
    Need(readTwice <= 12 * (AHEAD + static_cast<int64_t>(CHUNK)),
         name + ": little is asked from the source twice (" + std::to_string(readTwice >> 10) + " KiB)");
  }
}

// two places, with seeks of the user: forward (the zones are dropped), back to the place left, and forward again to
// the second place; each time the two places are found again in what the zones dropped just before. A file read in
// two places keeps Kodi's two zones
void SeeksOfTheUser()
{
  g_peak = g_live.load();
  Driver d;
  int64_t a = 0, b = SPACING;
  auto play = [&](int steps)
  {
    for (int i = 0; i < steps; ++i)
    {
      int64_t& at = i % 2 ? b : a;
      d.Read(at, PIECE, false, false);
      at += static_cast<int64_t>(PIECE);
    }
  };
  play(200);
  const int64_t a0 = a, b0 = b;
  a += 12ll << 20;
  b += 12ll << 20;
  play(100);
  const int64_t a1 = a, b1 = b;
  a = a0 - static_cast<int64_t>(PIECE);
  b = b0 - static_cast<int64_t>(PIECE);
  play(100);
  a = a1 - static_cast<int64_t>(PIECE);
  b = b1 - static_cast<int64_t>(PIECE);
  play(100);
  const bool shared = SharedLine();
  std::printf("FILECACHE 2 places with seeks of the user forward, back and forward again: %d seeks of the source; "
              "memory shared among more zones: %s\n",
              d.Get().sourceSeeks, shared ? "yes" : "no");
  Need(d.Get().dataOk, "seeks of the user: every byte read is the file's");
  Need(!shared && d.Cache().GetForwardSize() == static_cast<int64_t>(FRONT),
       "seeks of the user in a file read in two places: the memory is not shared");
}

// a cache of 1 MiB: a quarter of its zones would hold less than two chunks ahead (CFileCache writes a chunk where
// there is room for it, and makes its cache hold two at least), so the memory is not shared
void SmallCacheKeepsTwoZones()
{
  constexpr size_t SMALL = 1 << 20;
  constexpr size_t SMALL_FRONT = SMALL / 2 - SMALL / 8;
  static_assert(SMALL_FRONT / 2 < 2 * CHUNK && SMALL_FRONT >= 2 * CHUNK);
  bool shared = false;
  int64_t forward = 0;
  const Figures f = ByTurns(3, 300, shared, forward, SMALL);
  std::printf("FILECACHE 3 places by turns in a cache of %.1f MiB: memory shared among more zones: %s; room ahead in "
              "the zone in use %lld KiB\n",
              SMALL / 1048576.0, shared ? "yes" : "no", static_cast<long long>(forward / 1024));
  Need(f.dataOk, "small cache: every byte read is the file's");
  Need(!shared && forward == static_cast<int64_t>(SMALL_FRONT),
       "small cache: two zones, none with less than two chunks ahead");
}

// Close() gives the zone in use the memory it was made with, for the next file of the same cache
void CloseGivesTheMemoryBack()
{
  bool shared = false;
  int64_t forward = 0;
  g_peak = g_live.load();
  Driver d;
  std::vector<int64_t> at{0, SPACING, 2 * SPACING};
  for (int step = 0; step < 60; ++step)
  {
    d.Read(at[static_cast<size_t>(step % 3)], PIECE, false, false);
    at[static_cast<size_t>(step % 3)] += static_cast<int64_t>(PIECE);
  }
  shared = SharedLine();
  forward = d.Cache().GetForwardSize();
  d.Cache().Close();
  d.Cache().Open();
  Need(shared && forward == static_cast<int64_t>(FRONT / 2), "close: the memory was shared before");
  Need(d.Cache().GetForwardSize() == static_cast<int64_t>(FRONT), "close: the zone in use has its memory back");
}
} // namespace

int main()
{
  for (int places = 1; places <= 4; ++places)
    Places(places);
  SeeksOfTheUser();
  SmallCacheKeepsTwoZones();
  CloseGivesTheMemoryBack();
  if (g_failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
