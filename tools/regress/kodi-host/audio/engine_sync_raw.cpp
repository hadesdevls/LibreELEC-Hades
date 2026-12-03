// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Where a passthrough stream (TrueHD, E-AC-3) plays against the clock of the video at a start and after seeks, and
// what of its sound is heard, started and seeked as the player does it (the stream made paused and fed to three
// quarters of its cache, the clock started at the pts after the last packet less the delay that the stream tells; a
// seek stops the clock, pauses and flushes the stream, feeds it again and starts both as at a start). Every packet
// carries its number in its payload, so what the simulated device plays says which packet plays when. Checked:
// - nothing of the stream that is not late is lost: the first packet heard after a start or a seek is the first one
//   the player gave, unless the stream starts behind the video (then the packets that would be late are left out);
// - once a start or a seek is put right, every packet plays within a few milliseconds of the video, until the next
//   seek, also for a seek made while the sync of the one before is still measured, or right after it.
// (what the engine then logs as "measured after its correction" is printed, not checked: its first average is a few
// ms off the device after a start, from readings taken while packets queue up for the sink)
#include "engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace
{
struct RawFormat
{
  const char* name;
  CAEStreamInfo::DataType type;
  int channels;
  size_t size; // bytes of a packet
  double ms; // its time
};
const RawFormat TRUEHD{"TrueHD", CAEStreamInfo::STREAM_TYPE_TRUEHD, 8, 61440, 20};
const RawFormat EAC3{"E-AC-3", CAEStreamInfo::STREAM_TYPE_EAC3, 2, 1792, 32};

// what a landed stream may be off the video (the corrections of the user's kodi.log land within 5 ms)
constexpr double LANDED_MS = 5.0;

// a clock with its history: what it said at any time of the run
class StepClock : public IAEClockCallback
{
public:
  double GetClock() override
  {
    std::lock_guard<std::mutex> l(m_lock);
    return Value(NowMs());
  }
  double GetClockSpeed() override { return 1.0; }
  void Set(double v, bool run)
  {
    std::lock_guard<std::mutex> l(m_lock);
    m_seg.push_back({NowMs(), v, run});
  }
  void Run(bool run)
  {
    std::lock_guard<std::mutex> l(m_lock);
    const double t = NowMs();
    m_seg.push_back({t, Value(t), run});
  }
  double At(double t)
  {
    std::lock_guard<std::mutex> l(m_lock);
    return Value(t);
  }

private:
  struct Seg
  {
    double t, v;
    bool run;
  };
  double Value(double t) const
  {
    const Seg* s = nullptr;
    for (const Seg& x : m_seg)
    {
      if (x.t > t)
        break;
      s = &x;
    }
    if (!s)
      return m_seg.empty() ? 0 : m_seg.front().v;
    return s->run ? s->v + t - s->t : s->v;
  }
  std::mutex m_lock;
  std::vector<Seg> m_seg;
};

// a packet that the device played: its number, and when its burst started
struct PlayedPacket
{
  uint32_t n;
  double at;
};

// a place of the film: the first packet the player gave there, its pts, and when the player started the clock
struct Place
{
  uint32_t first;
  double pts;
  double startedAt;
  double leftAt = 1e300; // when the player seeked away from it
};
} // namespace

struct SyncRaw : EngineTest
{
  SyncRaw() { m_hdmi = true; }
  void SetUp() override
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 1);
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      TestLog().clear();
    }
    EngineTest::SetUp();
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
  }

  void Make(const RawFormat& f)
  {
    m_f = &f;
    AEAudioFormat format;
    format.m_dataFormat = AE_FMT_RAW;
    format.m_sampleRate = 48000;
    for (int i = 0; i < f.channels; ++i)
      format.m_channelLayout += AE_CH_RAW;
    format.m_streamInfo.m_type = f.type;
    format.m_streamInfo.m_sampleRate = 48000;
    format.m_streamInfo.m_channels = f.channels;
    format.m_streamInfo.m_repeat = 1;
    m_clock.Set(0, false);
    m_stream = m_ae->MakeStream(format, AESTREAM_PAUSED, &m_clock);
    ASSERT_TRUE(m_stream);
  }

  // gives the stream numbered packets for ms, or (ms < 0) until it holds three quarters of its cache
  void Feed(double ms)
  {
    std::vector<uint8_t> packet(m_f->size, 0x66);
    const double end = NowMs() + (ms < 0 ? 3000 : ms);
    while (NowMs() < end)
    {
      if (ms < 0 && m_stream->GetCacheTime() >= 0.75 * m_stream->GetCacheTotal())
        break;
      if (m_stream->GetSpace() < 1)
      {
        std::this_thread::sleep_for(1ms);
        continue;
      }
      // (each byte of its number twice: the payload goes out in 16-bit words of the other byte order;
      // a MAT frame of TrueHD comes with the room for the header of its burst, 8 bytes)
      const size_t at = m_f->type == CAEStreamInfo::STREAM_TYPE_TRUEHD ? 8 : 0;
      for (int b = 0; b < 3; ++b)
        packet[at + 2 + 2 * b] = packet[at + 3 + 2 * b] = static_cast<uint8_t>(m_next >> (8 * b));
      const uint8_t* planes[1] = {packet.data()};
      IAEStream::ExtData ext;
      ext.pts = m_pts;
      unsigned done = 0;
      while (done < m_f->size && NowMs() < end + 1000)
      {
        done += m_stream->AddData(planes, done, static_cast<unsigned>(m_f->size - done),
                                  done ? nullptr : &ext);
        if (done < m_f->size)
          std::this_thread::sleep_for(1ms);
      }
      m_ptsOf[m_next] = m_pts;
      ++m_next;
      m_pts += m_f->ms;
    }
  }
  // the start, or the end of a seek: fed to three quarters of the cache, the clock started and the stream resumed
  void Start(double pts, double aheadMs = 0)
  {
    m_pts = pts;
    const uint32_t first = m_next;
    Feed(-1);
    const double at = NowMs();
    m_clock.Set(m_pts - m_stream->GetDelay() * 1000 - aheadMs, true);
    m_stream->Resume();
    m_places.push_back({first, pts, at});
  }
  // a seek as the player makes it: the clock stopped, the stream flushed and paused (in that order, as
  // CVideoPlayerAudio has it at GENERAL_FLUSH: a flush lets a paused stream go on), and started again at pts after
  // refillMs (the demuxer's time to the new place) and its cache
  void Seek(double pts, double refillMs = 0)
  {
    if (!m_places.empty())
      m_places.back().leftAt = NowMs();
    m_clock.Run(false);
    m_stream->Flush();
    m_stream->Pause();
    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(refillMs));
    Start(pts);
  }

  std::vector<PlayedPacket> PlayedPackets()
  {
    std::vector<PlayedPacket> out;
    for (const Piece& p : Device::Get().Pieces())
    {
      if (!p.raw)
        continue;
      for (size_t i = 0; i + 16 <= p.data.size(); i += 2)
        if (p.data[i] == 0x72 && p.data[i + 1] == 0xF8 && p.data[i + 2] == 0x1F && p.data[i + 3] == 0x4E &&
            (p.data[i + 4] & 0x1F) != 3 && p.data[i + 8] == 0x66 && p.data[i + 9] == 0x66)
        {
          const uint32_t n = p.data[i + 10] | p.data[i + 12] << 8 | p.data[i + 14] << 16;
          out.push_back({n, p.playsAt + static_cast<double>(i / p.frameSize) * 1000 / p.rate});
        }
    }
    std::sort(out.begin(), out.end(), [](const PlayedPacket& a, const PlayedPacket& b) { return a.at < b.at; });
    return out;
  }

  // the values that the engine logged after a text, in order
  static std::vector<double> LoggedAfter(const std::string& text)
  {
    std::vector<double> v;
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      if (const size_t at = line.find(text); at != std::string::npos)
        v.push_back(strtod(line.c_str() + at + text.size(), nullptr));
    return v;
  }

  struct Landing
  {
    uint32_t firstHeard = 0;
    double firstError = 0; // of the first packet heard
    double worst = 0; // the farthest a packet was off the video once landed
    double mean = 0;
    size_t landed = 0; // packets counted as landed
  };
  // for each place: what was heard first, and where its packets played from settleMs after the first was heard
  // until the next place
  std::vector<Landing> Landings(double settleMs)
  {
    const std::vector<PlayedPacket> heard = PlayedPackets();
    std::vector<Landing> out;
    for (size_t k = 0; k < m_places.size(); ++k)
    {
      const uint32_t from = m_places[k].first;
      const uint32_t to = k + 1 < m_places.size() ? m_places[k + 1].first : m_next;
      const double until = m_places[k].leftAt;
      Landing l;
      bool any = false;
      double firstAt = 0, sum = 0;
      for (const PlayedPacket& h : heard)
      {
        if (h.n < from || h.n >= to || h.at >= until)
          continue;
        const double error = m_ptsOf[h.n] - m_clock.At(h.at);
        if (!any)
        {
          any = true;
          l.firstHeard = h.n - from;
          l.firstError = error;
          firstAt = h.at;
          continue;
        }
        if (h.at < firstAt + settleMs)
          continue;
        l.worst = std::max(l.worst, std::fabs(error));
        sum += error;
        ++l.landed;
      }
      l.mean = l.landed ? sum / l.landed : 0;
      out.push_back(l);
    }
    return out;
  }
  void Report(const std::vector<Landing>& ls)
  {
    for (size_t k = 0; k < ls.size(); ++k)
      printf("SYNCRAW %s place %zu: first heard packet %u (%+.1f ms against the video), then %zu packets "
             "landed at %+.2f ms on average, the farthest %.2f ms off\n",
             m_f->name, k, ls[k].firstHeard, ls[k].firstError, ls[k].landed, ls[k].mean, ls[k].worst);
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      if (line.find("SyncStream") != std::string::npos)
        printf("  log: %s\n", line.c_str());
  }

  const RawFormat* m_f = nullptr;
  StepClock m_clock;
  uint32_t m_next = 0;
  double m_pts = 0;
  std::map<uint32_t, double> m_ptsOf;
  std::vector<Place> m_places;
};

// what is lost, and where the stream lands, at a start
static void StartOf(SyncRaw& t, const RawFormat& f, double aheadMs = 0)
{
  t.Make(f);
  t.Start(10000, aheadMs);
  t.Feed(2500);
  std::this_thread::sleep_for(300ms);
  const auto ls = t.Landings(300);
  t.Report(ls);
  ASSERT_EQ(1u, ls.size());
  // the first packet the player gave is heard (nothing went out as pauses while the sync was measured)
  EXPECT_EQ(0u, ls[0].firstHeard) << f.name << ": the beginning of the stream was not heard";
  EXPECT_GE(ls[0].landed, 40u);
  EXPECT_LT(ls[0].worst, LANDED_MS) << f.name;
}

TEST_F(SyncRaw, TrueHDStartHeardFromItsFirstPacket)
{
  StartOf(*this, TRUEHD);
}

TEST_F(SyncRaw, EAc3StartHeardFromItsFirstPacket)
{
  StartOf(*this, EAC3);
}

// three seeks as in a kodi.log of 1.3: the second one made while the sync of the first is still measured, the third
// one with the new place already read (the stream fed at once), right after the correction of the second one was
// measured; every one lands, and nothing of the new place that is not late is lost
TEST_F(SyncRaw, TrueHDSeeksInARowLand)
{
  Make(TRUEHD);
  Start(10000);
  Feed(1500);
  Seek(30000, 80);
  Feed(220);
  Seek(90000, 120);
  Feed(1500);
  Seek(100000, 0);
  Feed(2500);
  std::this_thread::sleep_for(300ms);
  const auto ls = Landings(300);
  Report(ls);
  ASSERT_EQ(4u, ls.size());
  // where the engine measured each place as its first packet went out: behind, the packets that would be late are
  // left out, and only those (a packet left out that was not late puts the place a packet behind, which the landing
  // below sees)
  const auto placed = LoggedAfter("is placed at its start: ");
  for (size_t k = 0; k < ls.size(); ++k)
  {
    SCOPED_TRACE(k);
    if (k == 1)
      continue; // (seeked away before it was put right)
    const double behindMs = k < placed.size() ? std::max(0.0, -placed[k]) : 0.0;
    EXPECT_LE(ls[k].firstHeard, static_cast<uint32_t>(std::ceil(behindMs / TRUEHD.ms - 1e-9)))
        << "the beginning of the new place was not heard";
    EXPECT_GE(ls[k].landed, 10u);
    EXPECT_LT(ls[k].worst, LANDED_MS) << "a seek that did not land";
  }
}

// a start whose sound comes 77 ms ahead of the video (the player's clock set behind it, as in a kodi.log of 1.3 after
// a quick seek): put back with pauses, it lands
TEST_F(SyncRaw, TrueHDStartAheadLands)
{
  StartOf(*this, TRUEHD, 77);
}

TEST_F(SyncRaw, EAc3StartAheadLands)
{
  StartOf(*this, EAC3, 77);
}
