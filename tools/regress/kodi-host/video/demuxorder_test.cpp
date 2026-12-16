// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// demuxorder_test.cpp (2.0): the order in which CDemuxMultiSource reads the demuxers of a video and of the audio files
// beside it (DemuxReadOrder.h of the tree), over demuxers made here that give the packets, the empty packets, the
// failed reads and the end that each case writes down. Times interleave as before; a packet with data and no time
// keeps its demuxer's place; an empty packet or a failed read waits one turn and stops no other demuxer; one read tries
// every demuxer once before it gives nothing; a demuxer at its end leaves without a read that gives nothing; a demuxer
// without a time is read first. -DOLD_RULE reads them with a copy of Kodi's rule before (a priority queue by the time
// of the last packet, DVD_NOPTS_VALUE for a packet without one, -1 after a failed read), which must fail.
#include "cores/VideoPlayer/DVDDemuxers/DemuxReadOrder.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>
#include <queue>
#include <string>
#include <utility>
#include <vector>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}

const double NOPTS = static_cast<double>(DVD_NOPTS_VALUE);

struct Packet
{
  double dts;
  double pts;
  int iSize;
  int demuxer;
  int index; // of the event in its demuxer's script
};
using PacketPtr = std::shared_ptr<Packet>;

enum class Kind
{
  TIMED,
  PTS_ONLY,
  UNTIMED,
  EMPTY,
  FAIL
};
struct Event
{
  Kind kind;
  double time;
};
Event T(double t) { return {Kind::TIMED, t}; }
Event PtsOnly(double t) { return {Kind::PTS_ONLY, t}; }
Event U() { return {Kind::UNTIMED, 0}; }
Event E() { return {Kind::EMPTY, 0}; }
Event F() { return {Kind::FAIL, 0}; }

struct Fake
{
  std::vector<Event> script;
  std::size_t at = 0;
  int reads = 0;
};

#ifdef OLD_RULE
// Kodi's CDemuxMultiSource before: Open() at -1, SeekTime() at the start it gave, Read() as it was
class COrder
{
public:
  void Clear() { m_queue = Queue(); }
  bool Empty() const { return m_queue.empty(); }
  void Open(int demuxer) { m_queue.emplace(-1.0, demuxer); }
  void Seek(int demuxer, double start) { m_queue.emplace(start, demuxer); }
  PacketPtr Read(const std::function<PacketPtr(int)>& read, const std::function<bool(int)>& atEnd)
  {
    if (m_queue.empty())
      return nullptr;
    const int demuxer = m_queue.top().second;
    m_queue.pop();
    PacketPtr packet = read(demuxer);
    if (packet)
      m_queue.emplace(packet->dts != NOPTS ? packet->dts : packet->pts, demuxer);
    else if (!atEnd(demuxer))
      m_queue.emplace(-1.0, demuxer);
    return packet;
  }

private:
  struct Later
  {
    bool operator()(const std::pair<double, int>& x, const std::pair<double, int>& y) const
    {
      return x.first > y.first;
    }
  };
  using Queue = std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, Later>;
  Queue m_queue;
};
#else
class COrder
{
public:
  void Clear() { m_order.Clear(); }
  bool Empty() const { return m_order.Empty(); }
  void Open(int demuxer) { m_order.Add(demuxer, NOPTS); }
  void Seek(int demuxer, double start) { m_order.Add(demuxer, start); }
  PacketPtr Read(const std::function<PacketPtr(int)>& read, const std::function<bool(int)>& atEnd)
  {
    return m_order.Read([&](const int& demuxer) { return read(demuxer); },
                        [&](const int& demuxer) { return atEnd(demuxer); });
  }

private:
  KODI::VIDEOPLAYER::CDemuxReadOrder<int> m_order;
};
#endif

// a video and its audio files: demuxer 0 is the video's, read in the order they are opened
class CRun
{
public:
  explicit CRun(std::vector<std::vector<Event>> scripts)
  {
    for (auto& script : scripts)
    {
      m_fakes.push_back({std::move(script)});
      m_order.Open(static_cast<int>(m_fakes.size()) - 1);
    }
  }

  //! one read of CDemuxMultiSource: the packet's demuxer and event, or {-1, -1} for nothing
  std::pair<int, int> Step()
  {
    PacketPtr packet = m_order.Read([this](int d) { return ReadFake(d); },
                                    [this](int d) { return m_fakes[d].at >= m_fakes[d].script.size(); });
    std::pair<int, int> got{-1, -1};
    if (packet)
      got = {packet->demuxer, packet->index};
    m_steps.push_back(got);
    return got;
  }
  //! reads until the order is empty or a number of reads were made
  void Drain(int most = 1000)
  {
    while (!m_order.Empty() && most-- > 0)
      Step();
  }
  //! the read that gave this event of this demuxer (-1: none)
  int When(int demuxer, int index) const
  {
    for (std::size_t i = 0; i < m_steps.size(); ++i)
      if (m_steps[i] == std::make_pair(demuxer, index))
        return static_cast<int>(i);
    return -1;
  }
  int Nothings() const
  {
    int n = 0;
    for (const auto& s : m_steps)
      n += s.first < 0;
    return n;
  }
  int Reads(int demuxer) const { return m_fakes[demuxer].reads; }
  const std::vector<std::pair<int, int>>& Steps() const { return m_steps; }
  double TimeOf(const std::pair<int, int>& step) const
  {
    const Event& e = m_fakes[step.first].script[step.second];
    return e.time;
  }
  COrder& Order() { return m_order; }

private:
  PacketPtr ReadFake(int d)
  {
    Fake& fake = m_fakes[d];
    ++fake.reads;
    if (fake.at >= fake.script.size())
      return nullptr;
    const int index = static_cast<int>(fake.at);
    const Event e = fake.script[fake.at++];
    switch (e.kind)
    {
      case Kind::TIMED:
        return std::make_shared<Packet>(Packet{e.time, e.time, 100, d, index});
      case Kind::PTS_ONLY:
        return std::make_shared<Packet>(Packet{NOPTS, e.time, 100, d, index});
      case Kind::UNTIMED:
        return std::make_shared<Packet>(Packet{NOPTS, NOPTS, 100, d, index});
      case Kind::EMPTY:
        return std::make_shared<Packet>(Packet{NOPTS, NOPTS, 0, d, index});
      case Kind::FAIL:
        return nullptr;
    }
    return nullptr;
  }

  std::vector<Fake> m_fakes;
  COrder m_order;
  std::vector<std::pair<int, int>> m_steps;
};

std::vector<Event> Every(double from, double to, double step)
{
  std::vector<Event> events;
  for (double t = from; t <= to; t += step)
    events.push_back(T(t));
  return events;
}
} // namespace

int main()
{
  {
    // times interleave as they did: a video every 40 ms and an audio file every 32 ms, its last one by pts alone
    CRun run({Every(0, 160000, 40000), {T(0), T(32000), T(64000), T(96000), T(128000), PtsOnly(160000)}});
    run.Drain();
    // (the demuxer read is the one whose last packet is the earliest: a packet comes at most one packet's time,
    // 40 ms, before the latest one read)
    bool ordered = true;
    double latest = -1;
    for (const auto& step : run.Steps())
    {
      if (step.first < 0)
        continue;
      if (run.TimeOf(step) < latest - 40000)
        ordered = false;
      latest = std::max(latest, run.TimeOf(step));
    }
    check(ordered && run.When(0, 4) >= 0 && run.When(1, 5) >= 0 && run.Order().Empty(),
          "a video and an audio file are read in the order of their times, to their ends");
  }
  {
    // a packet with data and neither time belongs with the one before it (laced audio without durations)
    CRun run({Every(0, 160000, 40000), {T(0), U(), U(), T(96000), T(128000)}});
    run.Drain();
    check(run.When(1, 1) >= 0 && run.When(1, 2) >= 0 && run.When(1, 2) < run.When(0, 2),
          "packets with no time are read with the one before them, before the video's 80 ms");
    check(run.When(1, 3) >= 0 && run.When(1, 3) < run.When(0, 3),
          "the audio file goes on in time after them (its 96 ms before the video's 120 ms)");
  }
  {
    // an empty packet (a read that timed out, a packet of a stream not played) waits one turn
    CRun run({Every(0, 400000, 40000), {T(0), E(), T(32000), T(64000), T(96000)}});
    run.Drain();
    const int empty = run.When(1, 1);
    check(empty >= 0 && run.When(0, 2) == empty + 1 && run.When(1, 2) == empty + 2,
          "after an empty packet one packet of the video, then the audio file again");
    check(run.When(1, 2) >= 0 && run.When(1, 2) < run.When(0, 5),
          "the audio file is read again before the video gets to 200 ms");
  }
  {
    // an audio file whose reads fail 40 times does not stop the video
    std::vector<Event> audio{T(0)};
    for (int i = 0; i < 40; ++i)
      audio.push_back(F());
    audio.push_back(T(32000));
    CRun run({Every(0, 2000000, 40000), audio});
    for (int i = 0; i < 44; ++i)
      run.Step();
    int video = 0;
    for (const auto& s : run.Steps())
      video += s.first == 0;
    check(run.Nothings() == 0, "while the audio file fails, every read gives a packet (" +
                                   std::to_string(run.Nothings()) + " gave nothing)");
    check(video >= 40, "the video is read on meanwhile: " + std::to_string(video) + " packets in 44 reads");
  }
  {
    // the end of an audio file before the video's: no read gives nothing while the video has packets
    CRun run({Every(0, 400000, 40000), {T(0), T(32000)}});
    run.Drain();
    const int lastVideo = run.When(0, 10);
    int nothingBefore = 0;
    for (int i = 0; i < lastVideo; ++i)
      nothingBefore += run.Steps()[i].first < 0;
    check(lastVideo >= 0 && nothingBefore == 0 && run.Order().Empty(),
          "an audio file at its end leaves, and the video is read in the same read");
  }
  {
    // two failed reads at once: nothing, after both were tried once; then both go on
    CRun run({{T(0), F(), T(40000)}, {T(0), F(), T(32000)}});
    run.Step();
    run.Step();
    const int video = run.Reads(0), audio = run.Reads(1);
    const auto third = run.Step();
    check(third.first < 0, "a read where both fail gives nothing");
    check(run.Reads(0) == video + 1 && run.Reads(1) == audio + 1, "both were tried, once each");
    run.Step();
    run.Step();
    check(run.When(0, 2) >= 0 && run.When(1, 2) >= 0, "both give their next packets in the next two reads");
  }
  {
    // a demuxer without a time is read first, in the order opened; after a seek, one with no start first
    CRun run({Every(0, 400000, 40000), Every(0, 400000, 32000)});
    const auto first = run.Step();
    const auto second = run.Step();
    check(first.first == 0 && second.first == 1, "at the start the video, then the audio file");
    run.Order().Clear();
    run.Order().Seek(0, 200000);
    run.Order().Seek(1, NOPTS);
    check(run.Step().first == 1, "after a seek the audio file whose start is not known is read first");
  }
  std::printf("%s (%d failed)\n", failures ? "DEMUX-ORDER FAILED" : "DEMUX-ORDER PASSED", failures);
  return failures != 0;
}
