/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * netcache_test.cpp: Kodi's file cache of a video read over the network, in real time (issue #51). The CFileCache,
 * CDoubleCache and CCircularCache of the tree, with their threads (FileCache.cpp, CacheStrategy.cpp,
 * CircularCache.cpp), read a file from a source with the latency of a network, for a player that reads it as
 * FFmpeg's MP4 demuxer does, against the clock of playback. One scenario a run: the name is the first argument
 * (`list` lists them).
 * - The source: HTTP as CCurlFile reads it (a request answers 20 ms later; two connections, the one not read keeps
 *   receiving up to 1 MiB that it throws away when it is asked elsewhere; a skip of up to 32 KiB forward reads through)
 *   or SMB as libsmbclient reads it (each read a round trip of 20 ms; a seek is free), with 12.5 MB/s (100 Mbit/s)
 *   for all it sends. The four-place scenario models faster SMB reads (0.8 ms plus transfer at
 *   46 MB/s). A read gives what it was asked (up to the end of the file), so that the reads and seeks of the
 *   source do not depend on the moment.
 * - The file: an MP4 of samples of several tracks, each placed at its time plus a lag of its track (mp4re.py of the
 *   tests of play: a lag of 0 for all is a file interleaved as usual; lags of a few seconds put the places that the
 *   demuxer reads by turns that far apart; lags of the whole length put each track in a region of its own). Each
 *   byte is a function of its position, and the player checks each byte it reads.
 * - The player: the next sample is the one of lowest position among those within 1 s of the lowest time, else that
 *   of the lowest time (mov_find_next_sample()); its reads go through a buffer of 64 KiB, which reads through a gap of
 *   up to 32 KiB and seeks the cache otherwise (avio). Or (the scenarios *-ff) through the buffer that FFmpeg gives
 *   the demuxer of an MP4 read over a network protocol (ff_configure_buffers_for_index(): twice the largest gap
 *   between its tracks, under 16 MiB; a gap of up to half of it, or of its largest sample, read through), which
 *   asks for the room left in it and takes what one read gives (fill_buffer()): all that its zone holds there, up
 *   to that. It reads up to 8 s ahead of the clock of playback, starts and
 *   goes on after a stall once every track is 3 s ahead, and gives the cache the rate of the file plus 10 %
 *   (CACHE_SETRATE), its abort flag (READ_ABORT) and its wait (READ_WAIT), and asks it for its status every 100 ms.
 * - Those that jump (jumps-*, the file of the report of #51 and others at its network's speed): the player goes on
 *   after a jump as CVideoPlayer does (GoesOn(): GetCachingTimes(), HandlePlaySpeed() and FilledToPlay(), with
 *   SourceRate.h) with the queues of 4 s that Kodi has by default (NETCACHE_QUEUE: of so many seconds), and the source is a file of SMB as Kodi opens it now: smb://, whose moves are free, with reads of
 *   up to 1 MiB (CSMBFile::GetLongChunkSize()). The others keep the reads of 128 KB and the 3 s, so that their numbers
 *   go on being compared with the cache as it was.
 * - The scenarios of one reader (one place, the user's seeks, the probes of a demuxer), and many-http-inter-256, end
 *   with the cache settled (the player paused and the source silent for 300 ms) before each seek of the user and at
 *   the end: their reads and seeks of the source are then the same from run to run.
 * Prints the scenario's numbers, the seeks of the source with the reads after each and when (SEGMENT), the lines of the log of
 * LOGINFO and above, and DATA ok or bad. netcache_check.py runs them and judges them.
 */
#include "cores/VideoPlayer/SourceRate.h"
#include "filesystem/File.h"
#include "filesystem/FileCache.h"
#include "filesystem/SpecialProtocol.h"
#include "platform/posix/ConvUtils.h"
#include "settings/Settings.h"
#include "utils/log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

// --------------------------------------------------------------------------------------- what the tree's code names
std::string CSpecialProtocol::TranslatePath(const std::string& path)
{
  return path;
}

namespace
{
thread_local DWORD t_lastError = 0;
}
DWORD GetLastError()
{
  return t_lastError;
}
void SetLastError(DWORD error)
{
  t_lastError = error;
}

class BitstreamStats
{
};

namespace XFILE
{
// CFile is named by FileCache.cpp for its own source (not used here: the test gives CFileCache its source)
CFile::CFile() = default;
CFile::~CFile() = default;
bool CFile::Open(const std::string&, const unsigned int)
{
  return false;
}
void CFile::Close()
{
}
ssize_t CFile::Read(void*, size_t)
{
  return -1;
}
int64_t CFile::Seek(int64_t, int)
{
  return -1;
}
int64_t CFile::GetLength()
{
  return 0;
}
int CFile::GetChunkSize()
{
  return 0;
}
int CFile::IoControl(IOControl, void*)
{
  return -1;
}
bool CFile::Exists(const std::string&, bool)
{
  return false;
}
int CFile::Stat(const std::string&, struct __stat64*)
{
  return -1;
}
// (as File.cpp has it)
int CFile::DetermineChunkSize(const int srcChunkSize, const int reqChunkSize)
{
  return (srcChunkSize > 1 ? srcChunkSize : reqChunkSize);
}
// (CFile holds one; its type is named where the sanitizer checks the deletion)
CFileStreamBuffer::~CFileStreamBuffer() = default;
std::streambuf::int_type CFileStreamBuffer::underflow()
{
  return traits_type::eof();
}
std::streamsize CFileStreamBuffer::showmanyc()
{
  return 0;
}
std::streambuf::pos_type CFileStreamBuffer::seekoff(off_type, std::ios_base::seekdir, std::ios_base::openmode)
{
  return pos_type(off_type(-1));
}
std::streambuf::pos_type CFileStreamBuffer::seekpos(pos_type, std::ios_base::openmode)
{
  return pos_type(off_type(-1));
}
} // namespace XFILE

namespace
{
using namespace XFILE;
using Clock = std::chrono::steady_clock;

const Clock::time_point g_start = Clock::now();
double Now()
{
  return std::chrono::duration<double>(Clock::now() - g_start).count();
}

constexpr double MB = 1e6;
constexpr int64_t KIB = 1024;
constexpr int64_t MIB = 1024 * 1024;

// the network
constexpr double LINK_RATE = 12.5e6; // bytes a second, all that the source sends
constexpr double DELAY = 0.020; // an HTTP answer, an SMB round trip
constexpr int64_t HTTP_WINDOW = 1 * MIB; // what a connection receives ahead of its reader
constexpr int64_t HTTP_BLOCK = 64 * KIB; // what the server sends at a time
constexpr int64_t HTTP_SKIP = 32 * KIB; // CCurlFile's buffer: a skip forward within it reads through

// the player
constexpr double QUEUE_AHEAD = 8.0; // seconds demuxed ahead of the clock at most
constexpr double FIRST_FRAMES = 0.1; // ... demuxed of each track before its players start
constexpr double KODI_QUEUE = 4.0; // ... those that jump: videoplayer.queuetimesize
constexpr double START_AHEAD = 3.0; // seconds ahead of every track to start, and to go on after a stall
constexpr int64_t AVIO_BUFFER = 64 * KIB;
constexpr int64_t AVIO_SHORT_SEEK = 32 * KIB;

#ifdef NETCACHE_DEMUXER
// the head of the file, as a demuxer reads it, where the other bytes are made up
std::vector<uint8_t> g_head;
int64_t g_headAt = 0;
// the bytes that the source gave more than once, by blocks of 64 KiB
std::unordered_set<int64_t> g_given;
int64_t g_again = 0;
#endif

uint8_t ByteAt(int64_t pos)
{
#ifdef NETCACHE_DEMUXER
  if (pos >= g_headAt && pos < g_headAt + static_cast<int64_t>(g_head.size()))
    return g_head[static_cast<size_t>(pos - g_headAt)];
#endif
  const uint64_t x = static_cast<uint64_t>(pos) * 0x9E3779B97F4A7C15ull;
  return static_cast<uint8_t>((x >> 56) ^ (x >> 29));
}

// ------------------------------------------------------------------------------------------------------- the source
struct Op
{
  double t;
  char kind; // 'S' seek, 'R' read, 'X' read canceled before delivery
  int64_t pos;
  int64_t size;
  bool request; // HTTP: a new request (a connection opened at pos)
};

class NetSource : public IFileCacheSource
{
public:
  // longChunk: what its reads may grow to (0: they do not); cutEvery, cutFor: the network stops (seconds)
  NetSource(bool http, int64_t size, double roundTrip, double bytesPerSecond, int longChunk = 0,
            double cutEvery = 0, double cutFor = 0)
    : m_http(http),
      m_size(size),
      m_roundTrip(roundTrip),
      m_bytesPerSecond(bytesPerSecond),
      m_longChunk(longChunk),
      m_cutEvery(cutEvery),
      m_cutFor(cutFor)
  {
  }

  bool Open(const CURL&, unsigned int) override
  {
    std::unique_lock lock(m_lock);
    const double now = Now();
    m_requests = 1;
    if (m_http)
    {
      m_conn[0] = {true, 0, 0, now + DELAY};
      m_active = 0;
      m_linkT = now;
    }
    m_pos = 0;
    lock.unlock();
    SleepUntil(now + DELAY);
    return true;
  }
  void Close() override
  {
    std::unique_lock lock(m_lock);
    for (auto& c : m_conn)
    {
      if (c.open)
        m_thrown += c.sent - c.pos;
      c.open = false;
    }
  }
  ssize_t Read(void* buffer, size_t size) override
  {
    std::unique_lock lock(m_lock);
    const double now = Now();
    double until = now;
    int64_t pos = 0;
    int64_t n = 0;
    if (m_http)
    {
      Advance(now);
      Conn& c = m_conn[m_active];
      if (!c.open)
        return -1;
      pos = c.pos;
      n = std::min<int64_t>(static_cast<int64_t>(size), m_size - pos);
      if (n > 0)
        until = Arrival(c, pos + n, now);
      c.pos = pos + n;
    }
    else
    {
      pos = m_pos;
      n = std::max<int64_t>(0, std::min<int64_t>(static_cast<int64_t>(size), m_size - pos));
      until = Cut(now + m_roundTrip + static_cast<double>(n) / m_bytesPerSecond);
      m_requests++;
      m_link += n;
      m_pos = pos + n;
    }
    const size_t read = m_ops.size();
    m_ops.push_back({now, 'R', pos, n, false});
    m_bytes += n;
#ifdef NETCACHE_DEMUXER
    for (int64_t block = pos / (64 * KIB); block * 64 * KIB < pos + n; ++block)
      if (!g_given.insert(block).second)
        g_again += 64 * KIB;
#endif
    m_lastOp = until;
    lock.unlock();
    if (!SleepUntil(until))
    {
      lock.lock();
      m_ops[read].kind = 'X';
      return -1;
    }
    auto* out = static_cast<uint8_t*>(buffer);
    for (int64_t i = 0; i < n; ++i)
      out[i] = ByteAt(pos + i);
    return static_cast<ssize_t>(n);
  }
  int64_t Seek(int64_t position, int whence) override
  {
    if (whence != SEEK_SET || position < 0 || position > m_size)
      return -1;
    std::unique_lock lock(m_lock);
    const double now = Now();
    double until = now;
    bool request = false;
    if (m_http)
    {
      Advance(now);
      const auto within = [position](const Conn& c)
      { return c.open && position >= c.pos && position - c.pos <= HTTP_SKIP; };
      if (within(m_conn[m_active]))
      {
        until = Arrival(m_conn[m_active], position, now);
        m_conn[m_active].pos = position;
      }
      else
      {
        // CCurlFile::Seek(): the other connection, where it is; else it is closed and asked again there
        m_active = 1 - m_active;
        Conn& c = m_conn[m_active];
        if (within(c))
        {
          until = Arrival(c, position, now);
          c.pos = position;
        }
        else
        {
          if (c.open)
            m_thrown += c.sent - c.pos;
          c = {true, position, position, now + DELAY};
          m_requests++;
          request = true;
          until = now + DELAY;
        }
      }
    }
    else
      m_pos = position;
    m_ops.push_back({now, 'S', position, 0, request});
    m_seeks++;
    m_lastOp = until;
    lock.unlock();
    if (!SleepUntil(until))
      return -1;
    return position;
  }
  int64_t GetLength() override { return m_size; }
  int GetChunkSize() override { return 0; }
  int GetLongChunkSize() { return m_longChunk; } // (no override: the code before the long reads has none)
  int IoControl(IOControl request, void* param) override
  {
    if (request == IOControl::SEEK_POSSIBLE)
      return 1;
    if (request == IOControl::READ_ABORT)
    {
      m_abort = static_cast<const std::atomic<bool>*>(param);
      return 0;
    }
    if (request == IOControl::SET_CACHE || request == IOControl::SET_RETRY)
      return 0;
    return -1;
  }
  IFile* GetImplementation() override { return nullptr; }

  // the numbers, once the cache is closed
  struct Numbers
  {
    int64_t requests, link, thrown, bytes, seeks;
    double lastOp;
  };
  Numbers Count()
  {
    std::unique_lock lock(m_lock);
    return {m_requests, m_link, m_thrown, m_bytes, m_seeks, m_lastOp};
  }
  std::vector<Op> Ops()
  {
    std::unique_lock lock(m_lock);
    return m_ops;
  }
  double LastOp()
  {
    std::unique_lock lock(m_lock);
    return m_lastOp;
  }
  size_t OpCount()
  {
    std::unique_lock lock(m_lock);
    return m_ops.size();
  }

private:
  // when what would arrive at t does, on a network that stops every now and then
  double Cut(double t) const
  {
    const double in = m_cutEvery > 0 && t - m_begin > m_cutEvery ? std::fmod(t - m_begin, m_cutEvery) : m_cutFor;
    return in < m_cutFor ? t + m_cutFor - in : t;
  }
  struct Conn
  {
    bool open = false;
    int64_t pos = 0; // the next byte its reader takes
    int64_t sent = 0; // what the server sent up to
    double start = 0; // when the answer begins
  };

  // the link, up to time t: it sends a block at a time to a connection that has room (its window), in turns
  bool SendOne(double limit)
  {
    for (;;)
    {
      int pick = -1;
      double next = std::numeric_limits<double>::infinity();
      for (int k = 0; k < 2; ++k)
      {
        const int i = (m_lastSent + 1 + k) % 2;
        Conn& c = m_conn[i];
        if (!c.open || c.sent >= std::min(m_size, c.pos + HTTP_WINDOW))
          continue;
        if (c.start <= m_linkT)
        {
          pick = i;
          break;
        }
        next = std::min(next, c.start);
      }
      if (pick >= 0)
      {
        Conn& c = m_conn[pick];
        const int64_t b = std::min({HTTP_BLOCK, std::min(m_size, c.pos + HTTP_WINDOW) - c.sent});
        m_linkT += static_cast<double>(b) / LINK_RATE;
        c.sent += b;
        m_link += b;
        m_lastSent = pick;
        return true;
      }
      if (next >= limit)
        return false;
      m_linkT = next;
    }
  }
  void Advance(double t)
  {
    while (m_linkT < t && SendOne(t))
    {
    }
    if (m_linkT < t)
      m_linkT = t;
  }
  // when the byte before target has arrived on c
  double Arrival(Conn& c, int64_t target, double now)
  {
    if (c.sent >= target)
      return std::max(now, c.start);
    while (c.sent < target)
    {
      if (!SendOne(std::numeric_limits<double>::infinity()))
        break;
    }
    return std::max({now, c.start, m_linkT});
  }
  bool SleepUntil(double t)
  {
    for (;;)
    {
      if (m_abort && *m_abort)
        return false;
      const double left = t - Now();
      if (left <= 0)
        return true;
      std::this_thread::sleep_for(std::chrono::duration<double>(std::min(left, 0.005)));
    }
  }

  const bool m_http;
  const int64_t m_size;
  const double m_roundTrip;
  const double m_bytesPerSecond;
  const int m_longChunk;
  const double m_cutEvery, m_cutFor;
  const double m_begin = Now();
  std::mutex m_lock;
  Conn m_conn[2];
  int m_active = 0;
  int m_lastSent = 1;
  double m_linkT = 0;
  int64_t m_pos = 0; // SMB
  int64_t m_requests = 0, m_link = 0, m_thrown = 0, m_bytes = 0, m_seeks = 0;
  double m_lastOp = 0;
  std::vector<Op> m_ops;
  const std::atomic<bool>* m_abort = nullptr;
};

class TestCache : public CFileCache
{
public:
  TestCache(unsigned int flags, std::unique_ptr<IFileCacheSource> source)
    : CFileCache(flags, std::move(source))
  {
  }
};

// --------------------------------------------------------------------------------------------------------- the file
struct Sample
{
  int64_t pos;
  int64_t size;
  double dts;
  double dur;
  bool selected;
};
enum class TrackKind
{
  VIDEO,
  AUDIO,
  SUBTITLE
};

struct TrackSpec
{
  double rate; // bytes a second
  double frame; // seconds a sample
  double lag; // seconds: where its samples lie in the file, against their time
  TrackKind kind;
  double block = 0; // seconds: its samples of each such stretch lie together, after those of the track before it
  double selectedFrom = 0; // keep the bytes in the file before this track is selected
};
struct Layout
{
  int64_t size = 0;
  int64_t header = 0; // where the demuxer reads its header (ftyp, moov)
  int64_t headerSize = 0;
  int64_t first = 0; // the first sample
  double duration = 0;
  double rate = 0; // bytes a second of the file
  std::vector<std::vector<Sample>> tracks;
  std::vector<TrackKind> kinds;

  // The sample duration does not identify the stream. A 48 Hz picture
  // lasts less than a 32 ms audio packet. Keep both heads independent.
  std::array<double, 2> QueueTimes(const std::vector<double>& ends, double clock, double limit,
                                   const std::function<bool(size_t)>& counts = {}) const
  {
    std::array<double, 2> queue{limit, limit};
    for (size_t k = 0; k < kinds.size(); ++k)
    {
      if (kinds[k] == TrackKind::SUBTITLE || (counts && !counts(k)))
        continue;
      double& level = queue[kinds[k] == TrackKind::VIDEO ? 0 : 1];
      level = std::min(level, ends[k] - clock);
    }
    return queue;
  }
};

Layout MakeLayout(const std::vector<TrackSpec>& specs, double duration, bool moovAtEnd)
{
  Layout l;
  l.duration = duration;
  struct Placed
  {
    double at;
    size_t track;
    size_t index;
  };
  std::vector<Placed> placed;
  l.tracks.resize(specs.size());
  for (size_t k = 0; k < specs.size(); ++k)
  {
    const TrackSpec& s = specs[k];
    l.kinds.push_back(s.kind);
    const size_t count = static_cast<size_t>(std::llround(duration / s.frame));
    for (size_t i = 0; i < count; ++i)
    {
      const bool video = s.kind == TrackKind::VIDEO;
      const double unit = video ? s.rate * s.frame * 24.0 / 27.0 : s.rate * s.frame;
      const double scale = video && i % 24 == 0 ? 4.0 : 1.0;
      const int64_t size = std::max<int64_t>(64, static_cast<int64_t>(unit * scale) + static_cast<int64_t>(i % 7) * 97);
      const double dts = static_cast<double>(i) * s.frame;
      l.tracks[k].push_back({0, size, dts, s.frame, dts >= s.selectedFrom});
      placed.push_back({s.block > 0 ? std::floor(dts / s.block) * s.block + s.lag : dts + s.lag, k, i});
    }
  }
  std::stable_sort(placed.begin(), placed.end(), [](const Placed& a, const Placed& b)
                   { return a.at < b.at || (a.at == b.at && a.track < b.track); });
  l.headerSize = 200 * KIB;
  const int64_t ftyp = 32, mdatHeader = 16;
  int64_t pos = moovAtEnd ? ftyp + mdatHeader : ftyp + l.headerSize + mdatHeader;
  l.first = pos;
  for (const Placed& p : placed)
  {
    Sample& s = l.tracks[p.track][p.index];
    s.pos = pos;
    pos += s.size;
  }
  l.header = moovAtEnd ? pos : 0;
  l.size = moovAtEnd ? pos + l.headerSize : pos;
  if (!moovAtEnd)
    l.headerSize += ftyp;
  l.rate = static_cast<double>(l.size) / duration;
  return l;
}

#ifdef NETCACHE_DEMUXER
// what reads the file for the player in place of its model of FFmpeg's demuxer
class Demuxer
{
public:
  virtual ~Demuxer() = default;
  virtual bool Open() = 0;
  // the next sample of the file, by its track and its place in it; false at the end
  virtual bool Next(size_t& track, size_t& index, std::string& wrong) = 0;
  virtual bool Seek(double seconds) = 0;
  // another track is played in place of one (Step::SWITCH), as CVideoPlayer does; whether a seek follows
  virtual bool Switch(size_t from, size_t to) = 0;
  virtual bool Plays(size_t track) const = 0;
  virtual bool IsEnd() const = 0;
};
#endif

// ------------------------------------------------------------------------------------------------------- the player
struct Step
{
  enum Kind
  {
    PLAY, // the clock goes on for `value` seconds
    SETTLE, // the player pauses; the cache settles (the source silent for 300 ms)
    SEEK, // a seek of the user to `value` seconds
    SEEK_EDGE, // a seek of the user to where the cache holds the last `value` seconds
    PROBE, // the demuxer reads `size` bytes at `pos` (bytes; negative: from the end)
    MARK, // where the player read up to is marked
    PROBE_MARK, // ... at `pos` bytes from the mark
    HOME, // the demuxer goes back to its first sample (after its header)
    READAHEAD, // the demuxer reads `value` seconds ahead, the clock stopped
    QUIET, // nothing until the source is silent for 300 ms (the cache filled what it would)
    SWITCH, // (a real demuxer) track `size` is played in place of track `pos`
  } kind;
  double value = 0;
  int64_t pos = 0;
  int64_t size = 0;
};

class Player
{
public:
  // ffBuffer: FFmpeg's buffer for an MP4 read over the network (0: Kodi's of 64 KiB, as for any other demuxer)
  // jumps: it goes on as CVideoPlayer does
  Player(CFileCache& file, NetSource& source, const Layout& layout, double deadline, int64_t ffBuffer = 0,
         bool jumps = false)
    : m_file(file), m_source(source), m_l(layout), m_deadline(deadline), m_jumps(jumps)
  {
    if (const char* queue = std::getenv("NETCACHE_QUEUE"); jumps && queue)
      m_queue = std::atof(queue);
    m_next.assign(m_l.tracks.size(), 0);
    m_demuxed.assign(m_l.tracks.size(), 0.0);
    if (ffBuffer > AVIO_BUFFER)
    {
      // ff_configure_buffers_for_index(): a skip forward of up to the gap between the tracks (half the buffer), or
      // of the largest sample, is read through
      int64_t largest = 0;
      for (const auto& track : m_l.tracks)
        for (const Sample& sample : track)
          largest = std::max(largest, sample.size);
      m_bufSize = ffBuffer;
      m_shortSeek = std::max({AVIO_SHORT_SEEK, ffBuffer / 2, largest});
      m_big.resize(static_cast<size_t>(ffBuffer));
      std::printf("AVIO buffer=%lld shortseek=%lld\n", static_cast<long long>(m_bufSize),
                  static_cast<long long>(m_shortSeek));
    }
  }

  bool ok = true; // every byte the file's, no read failed
  std::string error;
  double opened = 0, startWait = -1, playedAt = -1;
  int stalls = 0;
  int early = 0; // the times that it went on before a queue was full (SOURCE_RATE::CRefill)
  double stalled = 0;
  std::vector<double> seekWaits;
  int64_t cacheSeeks = 0, cacheReads = 0;
  bool settledAll = true;

  void Open()
  {
    m_aborted = false;
    m_wait = [](std::chrono::milliseconds) {};
    m_file.IoControl(IOControl::READ_ABORT, &m_aborted);
    opened = Now();
    m_waitFrom = opened;
#ifdef NETCACHE_DEMUXER
    if (demuxer)
    {
      if (!demuxer->Open())
        Fail("the demuxer did not open the file");
      uint32_t rate = static_cast<uint32_t>(m_l.rate * 1.1);
      m_file.IoControl(IOControl::CACHE_SETRATE, &rate);
      return;
    }
#endif
    // the header: at the start; or at the end, after the first block (an MP4 whose moov follows its samples)
    if (m_l.header == 0)
      ReadAt(0, m_l.headerSize);
    else
    {
      ReadAt(0, 64);
      ReadAt(m_l.header, m_l.headerSize);
    }
    uint32_t rate = static_cast<uint32_t>(m_l.rate * 1.1);
    m_file.IoControl(IOControl::CACHE_SETRATE, &rate);
  }

  void Run(const Step& s)
  {
    switch (s.kind)
    {
      case Step::PLAY:
        Play(s.value);
        break;
      case Step::SETTLE:
        Settle();
        break;
      case Step::SEEK:
        SeekTo(s.value);
        break;
      case Step::SEEK_EDGE:
      {
        SCacheStatus status;
        m_file.IoControl(IOControl::CACHE_STATUS, &status);
        const double held = static_cast<double>(status.forward) / m_l.rate;
        std::printf("EDGE the cache holds %.1f s after the queues, at %.1f s\n", held, MinDemuxed());
        SeekTo(MinDemuxed() + std::max(0.0, held - s.value));
        break;
      }
      case Step::PROBE:
        ReadAt(s.pos >= 0 ? s.pos : m_l.size + s.pos, s.size);
        break;
      case Step::MARK:
        m_mark = m_filePos;
        break;
      case Step::PROBE_MARK:
        ReadAt(m_mark + s.pos, s.size);
        break;
      case Step::HOME:
        ReadAt(m_l.first, 32 * KIB);
        break;
      case Step::READAHEAD:
        ReadAhead(s.value);
        break;
      case Step::QUIET:
        Quiet();
        break;
      case Step::SWITCH:
#ifdef NETCACHE_DEMUXER
        SwitchTo(static_cast<size_t>(s.pos), static_cast<size_t>(s.size));
#endif
        break;
    }
  }

  double Clock(double now) const { return m_playing ? m_clockAt + (now - m_playSince) : m_clockAt; }

#ifdef NETCACHE_DEMUXER
  Demuxer* demuxer = nullptr;
  std::vector<double> switches; // from the choice of a track to its first sample that is shown

private:
  size_t m_switched = SIZE_MAX;
  double m_switchedAt = 0;
  void SwitchTo(size_t from, size_t to)
  {
    m_switched = to;
    m_switchedAt = Now();
    const double at = Clock(m_switchedAt);
    if (demuxer->Switch(from, to))
    {
      m_clockAt = at;
      SeekTo(at);
      return;
    }
    // (the subtitles read again: the pictures and the sound go on from what they hold, and what was read already
    // passes at once)
    if (!demuxer->Seek(at))
      Fail("the demuxer did not seek");
    const double until = MinDemuxed();
    while (ok && m_switched != SIZE_MAX && m_again < until && Now() < m_deadline && DemuxReal())
    {
    }
    m_again = 0;
  }
  double m_again = 0; // ... up to where it is read again
  bool DemuxReal()
  {
    size_t k = 0, i = 0;
    std::string wrong;
    if (!demuxer->Next(k, i, wrong))
    {
      if (!wrong.empty())
        Fail(wrong);
      return false;
    }
    const Sample& s = m_l.tracks[k][i];
    m_demuxed[k] = std::max(m_demuxed[k], s.dts + s.dur);
    m_again = s.dts;
    m_next[k] = std::max(m_next[k], i + 1);
    if (k == m_switched && s.dts + s.dur > Clock(Now()))
    {
      switches.push_back(Now() - m_switchedAt);
      m_switched = SIZE_MAX;
    }
    return true;
  }
  bool Counts(size_t track) const { return !demuxer || demuxer->Plays(track); }
#else
private:
  bool Counts(size_t) const { return true; }
#endif
  double MinDemuxed() const
  {
    double low = std::numeric_limits<double>::infinity();
    for (size_t k = 0; k < m_l.tracks.size(); ++k)
      if (m_l.kinds[k] != TrackKind::SUBTITLE && Counts(k)) // (Kodi waits for no subtitles)
        low = std::min(low, m_next[k] < m_l.tracks[k].size() ? m_demuxed[k] : std::numeric_limits<double>::infinity());
    return low;
  }
  // the clock against what is demuxed: a stall where it caught up, playback again 3 s ahead
  // as CVideoPlayer: GetCachingTimes() and HandlePlaySpeed() (what the cache holds at the rate that the source
  // sends, and the queue that holds the most, are the queue time), and FilledToPlay() (both queues got what
  // SourceRate.h says)
  bool GoesOn(double now)
  {
    SCacheStatus status;
    m_file.IoControl(IOControl::CACHE_STATUS, &status);
    const auto queue = m_l.QueueTimes(m_demuxed, m_clockAt, m_queue, [this](size_t k) { return Counts(k); });
    // (its first pass after a jump comes before the first read there: what the cache held ahead of the place that was
    // left counts then, as in Kodi)
    if (status.currate > 0 && static_cast<double>(status.forward) / status.currate +
                                      std::max(queue[0], queue[1]) > m_queue)
      return true;
#ifndef NETCACHE_PLAYER_BEFORE // (to compare with the player as it was)
    if (m_refillFrom != m_waitFrom)
    {
      m_refillFrom = m_waitFrom;
      m_refill.Begin(m_queue, static_cast<int64_t>(status.sourceBytes));
    }
    const bool enough = m_refill.Pass(std::min(queue[0], queue[1]), std::max(queue[0], queue[1]),
                                      static_cast<int64_t>(status.sourceBytes), status.maxrate,
                                      static_cast<int64_t>((now - m_waitFrom) * 1000));
    early += enough;
    return enough;
#else
    return false;
#endif
  }
  void Update(double now)
  {
    const double low = std::min(MinDemuxed(), m_l.duration);
    if (m_playing && Clock(now) >= low && low < m_l.duration)
    {
      const double at = m_playSince + (low - m_clockAt);
      m_clockAt = low;
      m_playing = false;
      m_waitFrom = at;
      ++stalls;
      m_inStall = true;
#ifndef NETCACHE_PLAYER_BEFORE
      m_refill.RanDry();
#endif
    }
    if (!m_playing && !m_paused &&
        (m_jumps ? (m_goesOn = m_goesOn || GoesOn(now)) && low - m_clockAt >= FIRST_FRAMES : low - m_clockAt >= std::min(START_AHEAD, m_l.duration - m_clockAt)))
    {
      m_playing = true;
      m_goesOn = false;
      m_playSince = now;
      if (startWait < 0)
      {
        startWait = now - opened;
        if (CLogStub::Debug())
          std::printf("PLAYER start %.4f\n", now - opened);
      }
      else if (m_inStall)
        stalled += now - m_waitFrom;
      else if (m_afterSeek)
        seekWaits.push_back(now - m_waitFrom);
      m_inStall = false;
      m_afterSeek = false;
    }
  }
  void Status(double now)
  {
    if (now - m_lastStatus < 0.1)
      return;
    m_lastStatus = now;
    SCacheStatus status;
    m_file.IoControl(IOControl::CACHE_STATUS, &status);
  }
  // the next sample (mov_find_next_sample()): of the lowest position within 1 s of the lowest time, else the lowest
  // time
  int Pick() const
  {
#ifdef NETCACHE_DEMUXER
    if (demuxer)
      return demuxer->IsEnd() ? -1 : 0;
#endif
    int best = -1;
    for (size_t k = 0; k < m_l.tracks.size(); ++k)
    {
      if (m_next[k] >= m_l.tracks[k].size())
        continue;
      const Sample& s = m_l.tracks[k][m_next[k]];
      if (best < 0)
      {
        best = static_cast<int>(k);
        continue;
      }
      const Sample& b = m_l.tracks[best][m_next[best]];
      if ((std::abs(b.dts - s.dts) <= 1.0 && s.pos < b.pos) || (std::abs(b.dts - s.dts) > 1.0 && s.dts < b.dts))
        best = static_cast<int>(k);
    }
    return best;
  }
  bool DemuxOne()
  {
#ifdef NETCACHE_DEMUXER
    if (demuxer)
      return DemuxReal();
#endif
    const int k = Pick();
    if (k < 0)
      return false;
    const Sample& s = m_l.tracks[k][m_next[k]];
    if (s.selected && !ReadAt(s.pos, s.size))
      return false;
    if (CLogStub::Debug() && std::floor(s.dts + s.dur) > std::floor(m_demuxed[k]))
      std::printf("PLAYER demuxed %.4f track %d to %.0f s at %lld\n", Now() - opened, k, std::floor(s.dts + s.dur),
                  static_cast<long long>(s.pos));
    m_demuxed[k] = s.dts + s.dur;
    ++m_next[k];
    return true;
  }
  void Play(double seconds)
  {
    m_paused = false;
    const double target = std::min(m_clockAt + seconds, m_l.duration);
    for (;;)
    {
      const double now = Now();
      Update(now);
      Status(now);
      if (Clock(now) >= target && m_playing)
      {
        playedAt = now;
        break;
      }
      if (now > m_deadline || !ok)
        break;
      if (MinDemuxed() - Clock(now) < m_queue && Pick() >= 0)
      {
        if (!DemuxOne())
          break;
      }
      else
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    // the clock stops where the play ends (a pause)
    const double now = Now();
    m_clockAt = std::min(Clock(now), target);
    m_playing = false;
    m_paused = true;
  }
  void ReadAhead(double seconds)
  {
    const double target = m_clockAt + seconds;
    while (ok && Now() < m_deadline && MinDemuxed() < target && Pick() >= 0)
    {
      if (!DemuxOne())
        break;
    }
  }
  void Settle()
  {
    m_paused = true;
    m_playing = false;
    ReadAhead(QUEUE_AHEAD);
    Quiet();
  }
  void Quiet()
  {
    const double limit = Now() + 60.0;
    size_t ops = m_source.OpCount();
    double since = Now();
    for (;;)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      const double now = Now();
      Status(now);
      const size_t count = m_source.OpCount();
      if (count != ops)
      {
        ops = count;
        since = now;
      }
      if (now - since >= 0.3 && now - m_source.LastOp() >= 0.3)
        break;
      if (now > limit)
      {
        settledAll = false;
        break;
      }
    }
  }
  void SeekTo(double t)
  {
    for (size_t k = 0; k < m_l.tracks.size(); ++k)
    {
      const auto& v = m_l.tracks[k];
      size_t i = 0;
      while (i < v.size() && v[i].dts < t)
        ++i;
      m_next[k] = i;
      m_demuxed[k] = t;
    }
#ifdef NETCACHE_DEMUXER
    if (demuxer && !demuxer->Seek(t))
      Fail("the demuxer did not seek");
#endif
    m_clockAt = t;
    m_playing = false;
    m_paused = false;
    m_inStall = false;
    m_afterSeek = true;
    m_goesOn = false;
    m_waitFrom = Now();
  }

  // avio: [m_bufStart, m_bufEnd) is in its buffer; a gap of up to its short seek after it is read through, anything
  // else seeks
  bool ReadAt(int64_t pos, int64_t n)
  {
    while (n > 0)
    {
      if (pos >= m_bufStart && pos < m_bufEnd)
      {
        const int64_t take = std::min(n, m_bufEnd - pos);
        pos += take;
        n -= take;
        continue;
      }
      if (!(pos >= m_bufEnd && pos <= m_bufEnd + m_shortSeek && m_bufEnd == m_filePos))
      {
        ++cacheSeeks;
        const double seekFrom = Now();
        const int64_t sought = m_file.Seek(pos, SEEK_SET);
        if (CLogStub::Debug() && Now() - seekFrom > 0.02)
          std::printf("PLAYER seekwait %.4f %.4f %lld\n", seekFrom - opened, Now() - seekFrom,
                      static_cast<long long>(pos));
        if (sought != pos)
        {
          Fail("the cache did not seek to " + std::to_string(pos));
          return false;
        }
        m_filePos = pos;
        m_bufStart = m_bufEnd = pos;
      }
      if (!(m_big.empty() ? Fill() : FillFF()))
        return false;
    }
    return true;
  }
  // FFmpeg's fill_buffer() with the buffer of an MP4 read over the network (its samples are far smaller): it adds
  // to what the buffer holds while that leaves room for a packet (64 KiB), else starts it over, asks for the room
  // left and takes what one read gives. Its bytes are checked every 4 KiB and the last (up to 16 MiB a read)
  bool FillFF()
  {
    if (m_bufEnd - m_bufStart + AVIO_BUFFER > m_bufSize)
      m_bufStart = m_bufEnd;
    const int64_t want = std::min(m_bufSize - (m_bufEnd - m_bufStart), m_l.size - m_filePos);
    if (want <= 0)
    {
      Fail("a read past the end of the file");
      return false;
    }
    m_file.IoControl(IOControl::READ_WAIT, &m_wait);
    ++cacheReads;
    const double readFrom = Now();
    const ssize_t r = m_file.Read(m_big.data(), static_cast<size_t>(want));
    m_file.IoControl(IOControl::READ_WAIT, nullptr);
    if (CLogStub::Debug() && Now() - readFrom > 0.02)
      std::printf("PLAYER readwait %.4f %.4f %lld\n", readFrom - opened, Now() - readFrom,
                  static_cast<long long>(m_filePos));
    if (r <= 0)
    {
      Fail("the cache read " + std::to_string(r) + " at " + std::to_string(m_filePos));
      return false;
    }
    for (int64_t i = 0; i < r; i = i + 4096 < r ? i + 4096 : (i == r - 1 ? r : r - 1))
    {
      if (static_cast<uint8_t>(m_big[static_cast<size_t>(i)]) != ByteAt(m_filePos + i))
      {
        Fail("a byte read at " + std::to_string(m_filePos + i) + " is not the file's");
        return false;
      }
    }
    m_filePos += r;
    m_bufEnd = m_filePos;
    return true;
  }
  // a block of the buffer, read whole (up to the end of the file)
  bool Fill()
  {
    const int64_t from = m_filePos;
    const int64_t want = std::min(AVIO_BUFFER, m_l.size - from);
    if (want <= 0)
    {
      Fail("a read past the end of the file");
      return false;
    }
    int64_t got = 0;
    m_file.IoControl(IOControl::READ_WAIT, &m_wait);
    while (got < want)
    {
      ++cacheReads;
      const double readFrom = Now();
      const ssize_t r = m_file.Read(m_buffer + got, static_cast<size_t>(want - got));
      if (CLogStub::Debug() && Now() - readFrom > 0.02)
        std::printf("PLAYER readwait %.4f %.4f %lld\n", readFrom - opened, Now() - readFrom,
                    static_cast<long long>(from + got));
      if (r <= 0)
      {
        m_file.IoControl(IOControl::READ_WAIT, nullptr);
        Fail("the cache read " + std::to_string(r) + " at " + std::to_string(from + got));
        return false;
      }
      for (ssize_t i = 0; i < r; ++i)
      {
        if (static_cast<uint8_t>(m_buffer[got + i]) != ByteAt(from + got + i))
        {
          m_file.IoControl(IOControl::READ_WAIT, nullptr);
          Fail("a byte read at " + std::to_string(from + got + i) + " is not the file's");
          return false;
        }
      }
      got += r;
    }
    m_file.IoControl(IOControl::READ_WAIT, nullptr);
    m_bufStart = from;
    m_bufEnd = from + got;
    m_filePos = m_bufEnd;
    return true;
  }
  void Fail(const std::string& what)
  {
    if (ok)
      error = what;
    ok = false;
  }

  CFileCache& m_file;
  NetSource& m_source;
  const Layout& m_l;
  const double m_deadline;
  const bool m_jumps;
  double m_queue = m_jumps ? KODI_QUEUE : QUEUE_AHEAD;
#ifndef NETCACHE_PLAYER_BEFORE
  SOURCE_RATE::CRefill m_refill;
  double m_refillFrom = -1;
#endif
  std::vector<size_t> m_next;
  std::vector<double> m_demuxed;
  std::atomic<bool> m_aborted{false};
  std::function<void(std::chrono::milliseconds)> m_wait;
  bool m_playing = false, m_paused = false, m_inStall = false;
  double m_clockAt = 0, m_playSince = 0, m_waitFrom = 0, m_lastStatus = 0;
  int64_t m_bufStart = 0, m_bufEnd = 0, m_filePos = 0, m_mark = 0;
  bool m_afterSeek = false;
  bool m_goesOn = false; // (jumps) the player goes on, and waits for the first frames (CACHESTATE_INIT)
  char m_buffer[AVIO_BUFFER];
  int64_t m_bufSize = AVIO_BUFFER, m_shortSeek = AVIO_SHORT_SEEK;
  std::vector<char> m_big; // FFmpeg's buffer for an MP4 read over the network (empty: Kodi's)
};

// ---------------------------------------------------------------------------------------------------- the scenarios
struct Scenario
{
  std::string name;
  bool http;
  int memory; // MB
  bool multiStream;
  std::vector<TrackSpec> tracks;
  double duration;
  bool moovAtEnd;
  std::vector<Step> steps;
  double limit; // seconds of the run at most
  int64_t ffBuffer = 0; // FFmpeg's buffer for an MP4 read over the network (0: Kodi's of 64 KiB)
  double smbRoundTrip = DELAY;
  double smbBytesPerSecond = LINK_RATE;
  bool jumps = false; // the player goes on as CVideoPlayer does, and the source is a file of SMB as Kodi opens it
  double cutEvery = 0, cutFor = 0; // seconds: each so many of the run, so many in which nothing arrives
};

// the tracks of play's MP4 (mp4re.py): video, and audio; m-3reg has the video twice (half the rate each)
std::vector<TrackSpec> Tracks(const std::vector<double>& lags, bool twoVideo)
{
  const double audio = 48000;
  if (twoVideo)
    return {{1.6e6, 1.0 / 24, lags.at(0), TrackKind::VIDEO},
            {1.6e6, 1.0 / 24, lags.at(1), TrackKind::VIDEO},
            {audio, 0.032, lags.at(2), TrackKind::AUDIO}};
  return {{3.2e6, 1.0 / 24, lags.at(0), TrackKind::VIDEO}, {audio, 0.032, lags.at(1), TrackKind::AUDIO}};
}

std::vector<Scenario> Scenarios()
{
  using K = Step::Kind;
  const auto play = [](double s) { return Step{K::PLAY, s}; };
  const auto settle = Step{K::SETTLE};
  const auto seek = [](double t) { return Step{K::SEEK, t}; };
  const auto probe = [](int64_t pos, int64_t n) { return Step{K::PROBE, 0, pos, n}; };
  const auto probeMark = [](int64_t pos, int64_t n) { return Step{K::PROBE_MARK, 0, pos, n}; };
  const auto home = Step{K::HOME};
  const auto ahead = [](double s) { return Step{K::READAHEAD, s}; };

  // the user's seeks: forward, back into the first place, further on, back near the second, near the start
  const std::vector<Step> seeks = {play(4), settle, seek(30), play(3), settle, seek(12), play(3), settle,
                                   seek(45), play(3), settle, seek(31), play(3), settle, seek(5), play(3), settle};
  const auto quiet = Step{K::QUIET};
  // a user who goes back and forth between two times, half a second of reading at each; quick: the next at once,
  // where the cache thread is (its timing: compared by its numbers); else once the cache filled (its seeks and reads
  // the same each time)
  const auto pingpong = [&](bool quick)
  {
    std::vector<Step> v = {play(4), settle};
    for (int i = 0; i < 4; ++i)
    {
      for (double t : {40.0, 3.0})
      {
        v.push_back(seek(t));
        v.push_back(ahead(0.5));
        if (!quick)
          v.push_back(quiet);
      }
    }
    v.push_back(play(3));
    v.push_back(settle);
    return v;
  };
  // a Matroska opened: three elements at the end read by turns with the header (FFmpeg's seekhead entries)
  const auto mkvopen = [&](bool quick)
  {
    std::vector<Step> v;
    for (int64_t at : {-3 * MIB, -2 * MIB, -MIB})
    {
      v.push_back(probe(at, 32 * KIB));
      if (!quick)
        v.push_back(quiet);
      v.push_back(home);
      if (!quick)
        v.push_back(quiet);
    }
    v.push_back(play(6));
    v.push_back(settle);
    return v;
  };
  // the probes of a binary search (a TS): in the zone of the place played and in one at the end, away from where
  // the reader left each
  const auto tsseek = [&](bool quick)
  {
    std::vector<Step> v = {play(6), settle, Step{K::MARK}, probe(-8 * MIB, 64 * KIB), settle};
    for (int i = 0; i < 4; ++i)
    {
      v.push_back(probeMark(i % 2 ? -3 * MIB : -6 * MIB, 64 * KIB));
      if (!quick)
        v.push_back(quiet);
      v.push_back(probe(i % 2 ? -2 * MIB : -5 * MIB, 64 * KIB));
      if (!quick)
        v.push_back(quiet);
    }
    v.push_back(seek(30));
    v.push_back(play(4));
    v.push_back(settle);
    return v;
  };

  const std::vector<Step> play25 = {play(25)};
  const std::vector<double> inter = {0, 0}, lag5 = {0, 5}, reg3lags = {0, 4, 11}, regions = {0, 60, 120};
  std::vector<Scenario> s;
  // The report in #51 shows four places and 192 MiB ahead per zone. The track layout
  // is synthetic. At about 38 Mbit/s the sample needs far less than this source sends.
  // Play a short stretch, seek to 20 minutes, then play another 25 seconds.
  const std::vector<TrackSpec> four = {{2.16e6, 1.0 / 24, 0, TrackKind::VIDEO},
                                        {2.16e6, 1.0 / 24, 6, TrackKind::VIDEO},
                                        {352000, 0.032, 12, TrackKind::AUDIO},
                                        {48000, 0.032, 18, TrackKind::AUDIO}};
  s.push_back({"many-smb-4reg-1024", false, 1024, true, four, 7200, false,
               {play(8), seek(1200), play(25)}, 95, 0, 0.0008, 46e6});
  // The user of that report jumps about, on his network: a jump took 1.3 to 5.1 s, and up to 187 MB were read for it.
  // Each jump is where nothing of it is held. The same with FFmpeg's buffer; a file whose tracks lie in blocks of
  // 10 s one after the other; one interleaved as usual; and this one where the network sends just what a film of
  // 5 MB/s needs and stops 1.5 s each 7
  const std::vector<Step> jumps = {play(8), seek(1204), play(6), seek(2407), play(6), seek(902), play(6),
                                   seek(3005), play(25)};
  const std::vector<TrackSpec> blocks = {{4.32e6, 1.0 / 24, 0, TrackKind::VIDEO, 10},
                                         {352000, 0.032, 0, TrackKind::AUDIO, 10},
                                         {80000, 0.032, 0, TrackKind::AUDIO, 10}};
  const std::vector<TrackSpec> usual = {{4.32e6, 1.0 / 24, 0, TrackKind::VIDEO}, {352000, 0.032, 0, TrackKind::AUDIO}};
  constexpr int64_t FF_LARGEST = 16700000;
  s.push_back({"jumps-smb-four", false, 1024, true, four, 7200, false, jumps, 150, 0, 0.0008, 46e6, true});
  s.push_back({"jumps-smb-four-ff", false, 1024, true, four, 7200, false, jumps, 150, FF_LARGEST, 0.0008, 46e6, true});
  s.push_back({"jumps-smb-blocks", false, 1024, true, blocks, 7200, false, jumps, 150, 0, 0.0008, 46e6, true});
  s.push_back({"jumps-smb-usual", false, 1024, true, usual, 7200, false, jumps, 150, 0, 0.0008, 46e6, true});
  // ... and jumps to where the cache holds the last second only, of a source a third faster than the film that stops
  // 1.5 s each 7: what comes from memory at once does not make it a fast one (early=0)
  const auto edge = Step{K::SEEK_EDGE, 1};
  s.push_back({"jumps-smb-edge", false, 1024, true, usual, 7200, false,
               {play(20), edge, play(12), edge, play(12), edge, play(12), edge, play(25)}, 200, 0, 0.0008, 6.2e6, true, 7, 1.5});
  s.push_back({"jumps-smb-slow", false, 1024, true, usual, 7200, false, jumps, 200, 0, 0.0008, 6.5e6, true, 7, 1.5});
  // (3.0.1) the file of the next report of #51: three places, of the video, the sound and the subtitles (a sample a
  // second), in blocks of half a second and a second; three jumps close together, on a network 1.5 times as fast as
  // the film. With 3.0 it stopped four times in 15 s
  const std::vector<TrackSpec> words = {{5.8e6, 1.0 / 24, 0, TrackKind::VIDEO, 0.5},
                                        {96000, 0.032, 9, TrackKind::AUDIO, 0.5},
                                        {100, 1.0, 15, TrackKind::SUBTITLE, 1}};
  s.push_back({"jumps-smb-words-ff", false, 1024, true, words, 1800, false,
               {play(4), seek(64), play(3), seek(367), play(1), seek(547), play(30)}, 120, FF_LARGEST, 0.005, 9e6, true});
  // Synthetic stress case for #51, not a reconstruction of the reported file.
  // Four regions at first, six after the first jump. A three-minute jump
  // back keeps all six active. Each track is read through a large AVIO buffer.
  const std::vector<TrackSpec> distant = {{5.315e6, 1.0 / 48, 0, TrackKind::VIDEO, 0.5},
                                          {168000, 0.032, 9, TrackKind::AUDIO, 0.5},
                                          {96000, 0.032, 18, TrackKind::AUDIO, 0.5},
                                          {88000, 0.032, 27, TrackKind::AUDIO, 0.5},
                                          {88000, 0.032, 36, TrackKind::AUDIO, 0.5, 532},
                                          {88000, 0.032, 45, TrackKind::AUDIO, 0.5, 532}};
  s.push_back({"tracks-smb-return", false, 1024, true, distant, 1100, false,
               {play(4), seek(710), play(2), seek(532), play(23)}, 88, FF_LARGEST, 0.0025, 43e6, true});
  // Equal durations, high frame rates and short subtitle cues must not
  // leave a full video queue in the simulation before the first picture.
  for (const double fps : {24.0, 31.25, 48000.0 / 1001.0, 48.0, 60.0})
  {
    const Layout l = MakeLayout({{5e6, 1.0 / fps, 0, TrackKind::VIDEO},
                                  {96000, 0.032, 0, TrackKind::AUDIO},
                                  {100, 0.02, 0, TrackKind::SUBTITLE}},
                                2.0, false);
    if (l.QueueTimes({1.0, 1.5, 1.0}, 1.0, 4.0) != std::array<double, 2>{0.0, 0.5} ||
        l.QueueTimes({1.5, 1.25, 1.0}, 1.0, 4.0) != std::array<double, 2>{0.5, 0.25})
    {
      std::fprintf(stderr, "Invalid video or audio queue at %.3f fps\n", fps);
      std::exit(1);
    }
  }
  // one reader
  s.push_back({"one-http-linear", true, 64, true, Tracks(inter, false), 30, false, {play(30), settle}, 120});
  s.push_back({"one-smb-linear", false, 64, true, Tracks(inter, false), 30, false, {play(30), settle}, 120});
  s.push_back({"one-http-plain", true, 64, false, Tracks(inter, false), 30, false, {play(30), settle}, 120});
  s.push_back({"one-http-seeks-64", true, 64, true, Tracks(inter, false), 60, true, seeks, 240});
  s.push_back({"one-smb-seeks-64", false, 64, true, Tracks(inter, false), 60, true, seeks, 240});
  s.push_back({"one-http-seeks-256", true, 256, true, Tracks(inter, false), 60, true, seeks, 240});
  s.push_back({"one-http-pingpong", true, 64, true, Tracks(inter, false), 60, false, pingpong(false), 240});
  s.push_back({"one-http-mkvopen", true, 64, true, Tracks(inter, false), 60, false, mkvopen(false), 240});
  s.push_back({"one-http-tsseek", true, 64, true, Tracks(inter, false), 60, false, tsseek(false), 240});
  s.push_back({"one-http-pingpong-quick", true, 64, true, Tracks(inter, false), 60, false, pingpong(true), 240});
  s.push_back({"one-http-mkvopen-quick", true, 64, true, Tracks(inter, false), 60, false, mkvopen(true), 240});
  s.push_back({"one-http-tsseek-quick", true, 64, true, Tracks(inter, false), 60, false, tsseek(true), 240});
  // several places read by turns
  // (two tracks read together in one place: the turns never begin, and its reads are compared with GOLDEN, so it
  // ends settled, as the scenarios of one reader; closed while it plays, the last read of the cache thread falls on
  // either side of the close, from run to run)
  s.push_back({"many-http-inter-256", true, 256, true, Tracks(inter, false), 60, false, {play(25), settle}, 150});
  s.push_back({"many-http-lag5-256", true, 256, true, Tracks(lag5, false), 60, false, play25, 150});
  s.push_back({"many-http-lag5-64", true, 64, true, Tracks(lag5, false), 60, false, play25, 150});
  s.push_back({"many-http-3reg-256", true, 256, true, Tracks(reg3lags, true), 60, false, play25, 150});
  s.push_back({"many-smb-3reg-256", false, 256, true, Tracks(reg3lags, true), 60, false, play25, 150});
  s.push_back({"many-http-3reg-64", true, 64, true, Tracks(reg3lags, true), 60, false, play25, 150});
  s.push_back({"many-http-3reg-2048", true, 2048, true, Tracks(reg3lags, true), 60, false, play25, 150});
  s.push_back({"many-http-regions-256", true, 256, true, Tracks(regions, true), 60, false, play25, 150});
  s.push_back({"many-smb-regions-256", false, 256, true, Tracks(regions, true), 60, false, play25, 150});
  // read by FFmpeg's demuxer of an MP4 over the network, its buffer as FFmpeg made it for play's files (the reads of
  // Kodi in QEMU: 7,085,622 bytes for m-inter, 16,663,502 for m-lag5, 16,731,450 for m-3reg)
  constexpr int64_t FF_INTER = 7085622, FF_LAG5 = 16663502, FF_3REG = 16731450;
  s.push_back({"one-http-linear-ff", true, 64, true, Tracks(inter, false), 30, false, {play(30), settle}, 120,
               FF_INTER});
  s.push_back({"one-smb-linear-ff", false, 64, true, Tracks(inter, false), 30, false, {play(30), settle}, 120,
               FF_INTER});
  s.push_back({"one-http-seeks-64-ff", true, 64, true, Tracks(inter, false), 60, true, seeks, 240, FF_INTER});
  s.push_back({"one-http-pingpong-ff", true, 64, true, Tracks(inter, false), 60, false, pingpong(false), 240,
               FF_INTER});
  s.push_back({"one-http-pingpong-quick-ff", true, 64, true, Tracks(inter, false), 60, false, pingpong(true), 240,
               FF_INTER});
  s.push_back({"many-http-inter-256-ff", true, 256, true, Tracks(inter, false), 60, false, play25, 150, FF_INTER});
  s.push_back({"many-http-lag5-256-ff", true, 256, true, Tracks(lag5, false), 60, false, play25, 150, FF_LAG5});
  s.push_back({"many-http-3reg-256-ff", true, 256, true, Tracks(reg3lags, true), 60, false, play25, 150, FF_3REG});
  s.push_back({"many-smb-3reg-256-ff", false, 256, true, Tracks(reg3lags, true), 60, false, play25, 150, FF_3REG});
  s.push_back({"many-http-3reg-64-ff", true, 64, true, Tracks(reg3lags, true), 60, false, play25, 150, FF_3REG});
  return s;
}

// Build the same workload against older trees for --old. The new binary must
// also pass the split counter checks in netcache_check.py.
template<typename Status>
uint32_t FillSeeks(const Status& status)
{
  if constexpr (requires { status.sourceFillSeeks; })
    return status.sourceFillSeeks;
  return 0;
}

#ifdef NETCACHE_DEMUXER
// the head of the file of a layout, its samples placed after it, and the demuxer that reads it
void PlaceHead(Layout& layout);
std::unique_ptr<Demuxer> MakeDemuxer(const Scenario& sc, const Layout& layout, CFileCache& file);
void Report(Demuxer& demuxer, const Player& player);
#endif

int RunScenario(const Scenario& sc)
{
#ifdef NETCACHE_DEMUXER
  Layout layout = MakeLayout(sc.tracks, sc.duration, sc.moovAtEnd);
  PlaceHead(layout);
#else
  const Layout layout = MakeLayout(sc.tracks, sc.duration, sc.moovAtEnd);
#endif
  CSettings::MemorySize() = sc.memory;
  CSettings::ReadFactor() = 0;
  CSettings::ChunkSize() = 128 * 1024;
  auto owned = std::make_unique<NetSource>(sc.http, layout.size, sc.smbRoundTrip,
                                           sc.smbBytesPerSecond, sc.jumps ? 1 << 20 : 0, sc.cutEvery,
                                           sc.cutFor);
  NetSource& source = *owned;
  const unsigned int flags = READ_TRUNCATED | READ_CACHED | (sc.multiStream ? READ_AUDIO_VIDEO | READ_MULTI_STREAM : 0);
  auto cache = std::make_unique<TestCache>(flags, std::move(owned));
  std::printf("SCENARIO %s\n", sc.name.c_str());
  std::printf("FILE size=%lld rate=%.0f tracks=%zu\n", static_cast<long long>(layout.size), layout.rate,
              layout.tracks.size());
  const double begin = Now();
  if (!cache->Open(CURL((sc.jumps ? "smb://host/" : "http://host/") + sc.name + ".mp4")))
  {
    std::printf("DATA bad\nERROR the cache did not open\n");
    return 1;
  }
  Player player(*cache, source, layout, begin + sc.limit, sc.ffBuffer, sc.jumps);
#ifdef NETCACHE_DEMUXER
  const std::unique_ptr<Demuxer> demuxer = MakeDemuxer(sc, layout, *cache);
  player.demuxer = demuxer.get();
#endif
  player.Open();
  for (const Step& step : sc.steps)
  {
    if (!player.ok || Now() > begin + sc.limit)
      break;
    player.Run(step);
  }
  const double end = Now();
  SCacheStatus status;
  cache->IoControl(IOControl::CACHE_STATUS, &status);
  cache->Close();
#ifdef NETCACHE_DEMUXER
  Report(*demuxer, player);
#endif
  const NetSource::Numbers n = source.Count();
  std::printf("RESULT wall=%.3f start=%.3f played=%.3f stalls=%d stalled=%.3f seekwaits=%zu seekwait=%.3f "
              "requests=%lld link=%lld thrown=%lld bytes=%lld seeks=%lld cachereads=%lld cacheseeks=%lld "
              "settled=%d sourceseeks=%u fillseeks=%u early=%d timeout=%d\n",
              end - begin, player.startWait, player.playedAt > 0 ? player.playedAt - begin : -1.0, player.stalls,
              player.stalled, player.seekWaits.size(),
              [&player]
              {
                double t = 0;
                for (double w : player.seekWaits)
                  t += w;
                return t;
              }(),
              static_cast<long long>(n.requests), static_cast<long long>(n.link), static_cast<long long>(n.thrown),
              static_cast<long long>(n.bytes), static_cast<long long>(n.seeks),
              static_cast<long long>(player.cacheReads), static_cast<long long>(player.cacheSeeks),
              player.settledAll ? 1 : 0, status.sourceSeeks, FillSeeks(status), player.early,
              end > begin + sc.limit ? 1 : 0);
  // the seeks of the source, each with the reads after it, joined where they follow one another
  const std::vector<Op> ops = source.Ops();
  int64_t at = -1, reads = 0, bytes = 0, next = 0;
  bool request = true;
  double when = begin;
  const auto flush = [&]
  {
    std::printf("SEGMENT from=%lld request=%d reads=%lld bytes=%lld t=%.3f\n", static_cast<long long>(at),
                request ? 1 : 0, static_cast<long long>(reads), static_cast<long long>(bytes), when - begin);
  };
  at = 0;
  for (const Op& op : ops)
  {
    if (op.kind == 'S')
    {
      flush();
      at = op.pos;
      request = op.request;
      when = op.t;
      reads = bytes = 0;
      next = op.pos;
    }
    else
    {
      if (op.pos != next)
        std::printf("GAP read at %lld after %lld\n", static_cast<long long>(op.pos), static_cast<long long>(next));
      ++reads;
      bytes += op.size;
      next = op.pos + op.size;
    }
  }
  flush();
  if (sc.name == "tracks-smb-return")
  {
    // Emit the synthetic read sizes after Close(), outside the timed run.
    std::string trace;
    for (const Op& op : ops)
    {
      if (op.kind != 'S')
      {
        trace += ' ';
        trace += op.kind;
        trace += std::to_string(op.size);
      }
    }
    std::printf("LOG %.3f Source reads:%s\n", end - begin, trace.c_str());
  }
  if (CLogStub::Debug())
  {
    for (const Op& op : ops)
      std::printf("OP %.4f %c %lld %lld\n", op.t - begin, op.kind, static_cast<long long>(op.pos),
                  static_cast<long long>(op.size));
  }
  {
    std::unique_lock lock(CLogStub::Lock());
    for (const auto& line : CLogStub::Lines())
      std::printf("LOG %.3f %s\n", line.ms / 1000.0 - begin, line.text.c_str());
  }
  std::printf("DATA %s\n", player.ok ? "ok" : "bad");
  if (!player.ok)
    std::printf("ERROR %s\n", player.error.c_str());
  return player.ok ? 0 : 1;
}
} // namespace

#ifndef NETCACHE_DEMUXER
int main(int argc, char** argv)
{
  CLogStub::Start(); // (the clock of the log: the lines say when, from the start of the scenario)
  const std::vector<Scenario> all = Scenarios();
  if (argc < 2 || std::string(argv[1]) == "list")
  {
    for (const Scenario& s : all)
      std::printf("%s\n", s.name.c_str());
    return 0;
  }
  CLogStub::Debug() = argc > 2 && std::string(argv[2]) == "debug";
  for (const Scenario& s : all)
  {
    if (s.name == argv[1])
      return RunScenario(s);
  }
  std::printf("no scenario %s\n", argv[1]);
  return 2;
}
#endif
