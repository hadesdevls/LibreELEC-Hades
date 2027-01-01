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
#include <optional>

namespace
{
struct RawFormat
{
  const char* name;
  CAEStreamInfo::DataType type;
  int channels;
  size_t size; // bytes of a packet
  double ms; // its time
  double step = 0; // what its pauses are a whole number of, ms (CAEStreamInfo::GetPauseStep())
  // what it may be off the video for that: half of one, and a half ms of the measure
  double Within() const { return step / 2 + 0.5; }
};
const RawFormat TRUEHD{"TrueHD", CAEStreamInfo::STREAM_TYPE_TRUEHD, 8, 61440, 20};
const RawFormat EAC3{"E-AC-3", CAEStreamInfo::STREAM_TYPE_EAC3, 2, 1792, 32, 256.0 / 48};

// what a landed stream may be off the video (the corrections of the user's kodi.log land within 5 ms)
constexpr double LANDED_MS = 5.0;

// Stops the thread of the engine once, in the measure of a placed start, after it has taken the delay of the output and as
// it reads the clock (CActiveAE::StartError()): before the packet that it measures goes to the sink. Or it makes that
// reading a slow one, which is taken again, and stops the thread between the two, before it takes the delay anew; the
// readings after that are slower still, so that the first is the closest of all
class StartHold
{
public:
  void Arm(ActiveAE::CActiveAE& ae, double ms, bool between = false)
  {
    m_ae = &ae;
    m_between = between;
    m_ms = ms;
  }
  void Read()
  {
    if ((m_ms <= 0 && m_slower <= 0) || !Measured(*m_ae))
      return;
    if (m_slower > 0)
    {
      --m_slower;
      std::this_thread::sleep_for(2ms);
      return;
    }
    if (const double ms = m_ms.exchange(0); ms > 0)
    {
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(m_between ? 1 : ms));
      if (m_between)
      {
        HostCounterStop::After(2, ms); // (the one after the clock, and the one before the next delay)
        m_slower = 16; // (START_CLOCK_READS_MAX: all that there are)
      }
    }
  }
  bool Done() const { return m_ae && m_ms <= 0; }

private:
  static bool Measured(ActiveAE::CActiveAE& ae)
  {
    struct Engine : ActiveAE::CActiveAE
    {
      static ActiveAE::CEngineStats& Stats(ActiveAE::CActiveAE& ae) { return ae.*(&Engine::m_stats); }
    };
    struct Figures : ActiveAE::CEngineStats
    {
      static bool Held(ActiveAE::CEngineStats& stats)
      {
        std::unique_lock lock(stats.*(&Figures::m_lock));
        return stats.*(&Figures::m_silenceHeld);
      }
    };
    return Figures::Held(Engine::Stats(ae));
  }
  ActiveAE::CActiveAE* m_ae = nullptr;
  std::atomic<double> m_ms{0};
  std::atomic<bool> m_between{false};
  std::atomic<int> m_slower{0};
};

// a clock with its history: what it said at any time of the run
class StepClock : public IAEClockCallback
{
public:
  double GetClock() override
  {
    m_startHold.Read();
    std::lock_guard<std::mutex> l(m_lock);
    return Value(NowMs());
  }
  double GetClockSpeed() override { return 1.0; }
  StartHold m_startHold;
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
  // (busyMs: the output is that late to hear of it, with the first packet already on its way)
  // (heldMs: the engine is that late to hear of it)
  void Start(double pts, double aheadMs = 0, double busyMs = 0, double heldMs = 0)
  {
    m_pts = pts;
    const uint32_t first = m_next;
    Feed(-1);
    if (busyMs > 0)
      KeepSinkBusy(busyMs);
    std::optional<EngineHeld> held;
    if (heldMs > 0)
      held.emplace(*m_ae);
    const double at = NowMs();
    m_clock.Set(m_pts - StartDelay(m_stream.get()) * 1000 - aheadMs, true);
    m_stream->Resume();
    m_places.push_back({first, pts, at});
    if (held)
      held->For(heldMs);
  }
  // a seek as the player makes it: the clock stopped, the stream flushed and paused (in that order, as
  // CVideoPlayerAudio has it at GENERAL_FLUSH: a flush lets a paused stream go on), and started again at pts after
  // refillMs (the demuxer's time to the new place) and its cache (outputHoldsMs: its thread is switched out
  // between the flush and the pause until the output has that much silence)
  void Seek(double pts, double refillMs = 0, double busyMs = 0, double outputHoldsMs = 0)
  {
    if (!m_places.empty())
      m_places.back().leftAt = NowMs();
    m_clock.Run(false);
    m_stream->Flush();
    if (outputHoldsMs > 0)
      ASSERT_TRUE(WaitDeviceHolds(outputHoldsMs));
    m_stream->Pause();
    if (m_waitForSilence)
      ASSERT_TRUE(WaitDeviceHolds(5));
    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(refillMs));
    Start(pts, 0, busyMs);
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

  // what the engine left out at the resumes, in packets, and by how much it was behind the player at the most: the
  // time that a pause or a resume took to reach it, and that the picture ran from a resume to a pause that came before
  // any packet had gone out. What the picture was past by then can only be left out
  static std::pair<unsigned, double> SaidLeftOut()
  {
    unsigned out = 0;
    double behind = 0, place = 0;
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
    {
      const auto after = [&line](const char* text)
      {
        const size_t at = line.find(text);
        return at == std::string::npos ? nullptr : line.c_str() + at + strlen(text);
      };
      double played = 0, moved = 0, ms = 0;
      unsigned n = 0;
      if (const char* s = after("with the picture stopped (");
          s && sscanf(s, "%lf ms, the picture moved %lf ms before the engine heard", &played, &moved) == 2)
        place = played - moved, behind = std::max(behind, moved);
      if (const char* s = after("the picture is past "); s && sscanf(s, "%u of them", &n) == 1)
        out += n;
      if (const char* s = after(" in the device, "); s && sscanf(s, "%lf before the pause", &ms) == 1)
        behind = std::max(behind, ms);
      if (const char* s = after("since the last resume, "); s && sscanf(s, "%lf ms ahead", &ms) == 1)
        behind = std::max(behind, place - ms);
    }
    return {out, behind};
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

  // "Keep audio device alive" for these minutes, 0: "Off"
  void RapidPauses(const RawFormat& f, int keepAlive);
  void Stepped(const RawFormat& f, int frames, double engineHeldMs = 0, double thenMs = 0, double sinkHeldMs = 0);
  void RapidSeeks(const RawFormat& f, int keepAlive);
  void SeeksWithAStoppedOutputThatIsLate(const RawFormat& f);
  void SeeksWithTheOutputFull(const RawFormat& f);
  // a seek of the demuxer takes longer than the sink takes to write its silence after the flush: fed before that, on a
  // loaded host, the packet and the silence come to an empty device together, and the packet is left out for it
  bool m_waitForSilence = false;
  enum class Paused
  {
    NOT,
    BEFORE, // the output is opened again in the pause
    AFTER, // the pause comes as it has been opened
  };
  static constexpr int BY_ITSELF = -1; // (IAE::StartAgain(), while the film waits with its clock)
  void Reopened(const RawFormat& f, int playedMs, int closedMs, Paused paused = Paused::NOT, int keepAlive = 1);
  void AheadFor(const RawFormat& f, double aheadMs, bool atTheStart);
  // the engine: in the measure of a placed start, between two of them, or after it
  enum class Held { NOT, MEASURING, BETWEEN, MEASURED };
  void Rebuffered(const RawFormat& f, double leftMs, Held held = Held::NOT);
  void Overtaken(const RawFormat& f);

  const RawFormat* m_f = nullptr;
  StepClock m_clock;
  uint32_t m_next = 0;
  double m_pts = 0;
  std::map<uint32_t, double> m_ptsOf;
  std::vector<Place> m_places;
};

// what is lost, and where the stream lands, at a start
static void StartOf(SyncRaw& t, const RawFormat& f, double aheadMs = 0, double engineHeldMs = 0)
{
  t.Make(f);
  t.Start(10000, aheadMs, 0, engineHeldMs);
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

// the engine late to hear of the start: the pause that would keep the output going meanwhile waits for the first packet,
// or, once the output runs low, packets are left out for it, and the rest is in its place
static void StartsLate(SyncRaw& t, const RawFormat& f, double engineHeldMs, uint32_t leftOut)
{
  t.Make(f);
  t.Start(10000, 0, 0, engineHeldMs);
  t.Feed(1000);
  std::this_thread::sleep_for(300ms);
  const auto ls = t.Landings(100);
  t.Report(ls);
  ASSERT_EQ(1u, ls.size());
  EXPECT_LE(ls[0].firstHeard, leftOut) << f.name << ": the beginning of the stream was not heard";
  EXPECT_GE(ls[0].landed, 20u);
  EXPECT_LT(std::max(ls[0].worst, std::fabs(ls[0].firstError)), LANDED_MS) << f.name;
}
TEST_F(SyncRaw, TrueHDStartWithTheEngineLateToHearOfIt) { StartsLate(*this, TRUEHD, ENGINE_LATE_MS, 0); }
TEST_F(SyncRaw, EAc3StartWithTheEngineLateToHearOfIt) { StartsLate(*this, EAC3, ENGINE_LATE_MS, 0); }
TEST_F(SyncRaw, EAc3StartWithTheEngineLateAndTheOutputLow) { StartsLate(*this, EAC3, ENGINE_LATEST_MS, 3); }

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

// Pauses and resumes one right after the other (RAPID_PAUSES): no packet is left out or plays twice, and after
// the last resume the sound is where the video is. (On a host so loaded that the engine is behind the player, the
// picture runs without the sound: SaidLeftOut())
void SyncRaw::RapidPauses(const RawFormat& f, int keepAlive)
{
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, keepAlive);
  Make(f);
  Start(10000);
  Feed(1500);
  const int opens = Device::Get().Opens();
  const double from = NowMs();
  double tResume = 0;
  for (const auto& [play, pause] : RAPID_PAUSES)
  {
    if (play)
      Feed(play);
    m_clock.Run(false);
    m_stream->Pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(pause));
    tResume = NowMs();
    m_clock.Run(true);
    m_stream->Resume();
  }
  Feed(2000);
  std::this_thread::sleep_for(100ms);
  uint32_t lost = 0, again = 0;
  double first = -1, firstError = 0, worst = 0;
  std::optional<uint32_t> last;
  for (const PlayedPacket& h : PlayedPackets())
  {
    if (last && h.at >= from)
    {
      lost += h.n > *last + 1 ? h.n - *last - 1 : 0;
      again += h.n <= *last;
    }
    last = h.n;
    if (h.at < tResume)
      continue;
    const double error = m_ptsOf[h.n] - m_clock.At(h.at);
    if (first < 0)
      first = h.at, firstError = error;
    if (h.at >= tResume + 700)
      worst = std::max(worst, std::fabs(error));
  }
  // what the sink said that its resumes came late (OutputResumeGap(), in whole ms): the picture had moved on
  // further than what the device had to play before the first packet kept
  double late = 0, latest = 0;
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
    {
      double gap = 0, ahead = 0, since = 0, device = 0;
      const size_t a = line.find("the passthrough stream resumes after a pause of ");
      if (a == std::string::npos ||
          sscanf(line.c_str() + a, "the passthrough stream resumes after a pause of %lf ms (the sound played with the "
                                   "picture stopped less what the picture moved, %lf ms; %lf ms since; the device holds "
                                   "%lf ms", &gap, &ahead, &since, &device) != 4)
        continue;
      const double ms = gap > 0 ? 0.0 : std::max(0.0, since + device - ahead);
      late += ms, latest = std::max(latest, ms);
    }
  }
  printf("RAWRAPID %s, kept alive %d: %zu pauses, %u packets left out, %u again; after the last resume the first "
         "packet plays %.1f ms later, %+.2f ms against the video; from 700 ms on %.2f ms off at most; the sink said it "
         "resumed %.0f ms late in all; the output opened %d times\n",
         f.name, keepAlive, RAPID_PAUSES.size(), lost, again, first - tResume, firstError, worst, late,
         Device::Get().Opens() - opens);
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("  log: %s\n", line.c_str());
  }
  ASSERT_GE(first, 0) << "no sound after the last resume";
  const auto [out, behind] = SaidLeftOut();
  EXPECT_LE(lost, behind > REACTION_MAX_MS ? out : 0u) << "the engine was " << behind << " ms behind the player";
  EXPECT_EQ(0u, again);
  EXPECT_LE(latest, REACTION_MAX_MS) << "a resume reached the sink late";
  // (what the pauses leave does not add up: AE::SYNC::RawPauseAfter())
  EXPECT_LE(worst, std::max(2.0, f.Within()) * SLOWER + late) << "the sound against the video";
  EXPECT_EQ(opens, Device::Get().Opens());
}
// Paused, the picture moved on a frame at a time (CVideoPlayer, PLAYER_FRAME_ADVANCE), and resumed: the sound goes
// on where the picture is by then, from its first packet
void SyncRaw::Stepped(const RawFormat& f, int frames, double engineHeldMs, double thenMs, double sinkHeldMs)
{
  Make(f);
  Start(10000);
  Feed(1500);
  m_clock.Run(false);
  m_stream->Pause();
  std::this_thread::sleep_for(300ms);
  for (int i = 0; i < frames; ++i)
  {
    m_clock.Set(m_clock.GetClock() + 1001.0 / 24, false);
    std::this_thread::sleep_for(20ms);
  }
  if (engineHeldMs > 0)
    TestLogStop::At("is in sync with the video again", engineHeldMs, thenMs);
  if (sinkHeldMs > 0)
    KeepSinkBusy(sinkHeldMs);
  const double tResume = NowMs();
  m_clock.Run(true);
  m_stream->Resume();
  Feed(2000);
  std::this_thread::sleep_for(100ms);
  if (engineHeldMs > 0)
    EXPECT_TRUE(TestLogStop::Done()) << "nothing was left out at the resume";
  double first = -1, firstError = 0, worst = 0;
  uint32_t holes = 0, last = 0;
  for (const PlayedPacket& h : PlayedPackets())
  {
    if (h.at < tResume)
      continue;
    const double error = m_ptsOf[h.n] - m_clock.At(h.at);
    if (first < 0)
      first = h.at, firstError = error;
    else
      holes += h.n != last + 1;
    last = h.n;
    worst = std::max(worst, std::fabs(error));
  }
  printf("RAWSTEP %s, %d frames: the first packet plays %.1f ms after the resume, %+.2f ms against the video, %.2f ms at "
         "most; packets left out at %u places after it\n",
         f.name, frames, first - tResume, firstError, worst, holes);
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("  log: %s\n", line.c_str());
  }
  ASSERT_GE(first, 0) << "no sound after the resume";
  EXPECT_EQ(0u, holes);
  EXPECT_LE(worst, LANDED_MS);
}
// Pauses that come before the output has heard of the resume before them: the picture moves OVERTAKEN_MS each time and
// none of the sound goes out. At the last resume it goes on where the picture is, and none of it is left out: the
// silence that keeps the output going meanwhile has not gone past its place
void SyncRaw::Overtaken(const RawFormat& f)
{
  constexpr int OVERTAKEN = 3;
  constexpr auto OVERTAKEN_MS = 40ms;
  Make(f);
  Start(10000);
  Feed(1500);
  const double tPause = NowMs();
  m_clock.Run(false);
  m_stream->Pause();
  std::this_thread::sleep_for(300ms);
  for (int i = 0; i < OVERTAKEN; ++i)
  {
    KeepSinkBusy(70);
    m_clock.Run(true);
    m_stream->Resume();
    std::this_thread::sleep_for(OVERTAKEN_MS);
    m_clock.Run(false);
    m_stream->Pause();
    std::this_thread::sleep_for(200ms);
  }
  const double tResume = NowMs();
  m_clock.Run(true);
  m_stream->Resume();
  Feed(2000);
  std::this_thread::sleep_for(100ms);
  uint32_t lost = 0;
  double worst = 0;
  std::optional<PlayedPacket> last, first;
  for (const PlayedPacket& h : PlayedPackets())
  {
    if (last && h.at >= tPause)
      lost += h.n - last->n - 1;
    last = h;
    if (h.at < tResume)
      continue;
    if (!first)
      first = h;
    worst = std::max(worst, std::fabs(m_ptsOf[h.n] - m_clock.At(h.at)));
  }
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("  log: %s\n", line.c_str());
  }
  ASSERT_TRUE(first) << "no sound after the resume";
  printf("RAWOVERTAKEN %s: %u packets left out; the first plays %.1f ms after the last resume, %+.2f ms against the "
         "video, %.2f ms at most\n",
         f.name, lost, first->at - tResume, m_ptsOf[first->n] - m_clock.At(first->at), worst);
  EXPECT_EQ(0u, lost);
  EXPECT_LE(worst, LANDED_MS);
}
// The film runs out of data and the player pauses to fill its cache (CVideoPlayer, CACHESTATE_FULL) with leftMs of the
// sound still to play (less than none: it ended that long before) and none to come. At the resume the sound goes on
// where the picture is from its first packet heard, soon: the silence that keeps the output going meanwhile does not
// put it late. What is left out is what the picture was past by then. (held: the engine is held up as it measures the
// packet that it places there, for longer than the device holds sound; or after that, before the packet goes to the sink,
// for less than the 100 ms that a new average of the sync takes, which would put it right)
void SyncRaw::Rebuffered(const RawFormat& f, double leftMs, Held held)
{
  const double engineHeldMs = held == Held::NOT ? 0 : held == Held::MEASURED ? 90 : 120;
  Make(f);
  Start(10000);
  Feed(1500);
  const uint32_t next = m_next;
  // (by the clock, which the sound is in sync with: the stream tells passthrough that plays a longer delay than it has,
  // by 192 ms of E-AC-3 and 224 ms of DTS once it has none left, and by up to 636 ms before)
  std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(m_pts - m_clock.At(NowMs()) - leftMs));
  m_clock.Run(false);
  m_stream->Pause();
  std::this_thread::sleep_for(600ms);
  if (held == Held::MEASURING || held == Held::BETWEEN)
    m_clock.m_startHold.Arm(*m_ae, engineHeldMs, held == Held::BETWEEN);
  if (held == Held::MEASURED)
    TestLogStop::At("is placed at its start", engineHeldMs);
  const double tResume = NowMs();
  m_clock.Run(true);
  m_stream->Resume();
  Feed(2000);
  std::this_thread::sleep_for(100ms);
  if (held == Held::MEASURING || held == Held::BETWEEN)
    EXPECT_TRUE(m_clock.m_startHold.Done()) << "nothing was placed at the resume";
  if (held == Held::MEASURED)
    EXPECT_TRUE(TestLogStop::Done()) << "nothing was placed at the resume";
  double worst = 0;
  std::optional<PlayedPacket> first;
  for (const PlayedPacket& h : PlayedPackets())
  {
    if (h.at < tResume || h.n < next)
      continue;
    if (!first)
      first = h;
    worst = std::max(worst, std::fabs(m_ptsOf[h.n] - m_clock.At(h.at)));
  }
  if (getenv("PP_TOLD"))
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
      printf("  log: %s\n", line.c_str());
  }
  ASSERT_TRUE(first) << "no sound after the resume";
  const double out = (first->n - next) * f.ms;
  printf("RAWBUFFER %s, %.0f ms left: %.0f ms of packets left out, the first plays %.1f ms after the resume, %+.2f ms "
         "against the video, %.2f ms at most\n",
         f.name, leftMs, out, first->at - tResume, m_ptsOf[first->n] - m_clock.At(first->at), worst);
  EXPECT_LE(worst, LANDED_MS);
  EXPECT_LE(first->at - tResume, 150.0 + engineHeldMs);
}
// Short seeks one right after the other (RAPID_SEEKS): nothing of an old place plays after the seek away from it,
// and each place that lasts is heard from its first packet that is not late, where the video is
void SyncRaw::RapidSeeks(const RawFormat& f, int keepAlive)
{
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, keepAlive);
  Make(f);
  Start(10000);
  Feed(1000);
  const int opens = Device::Get().Opens();
  double pts = 20000;
  m_waitForSilence = keepAlive > 0;
  for (const int ms : RAPID_SEEKS)
  {
    if (ms == 0)
    {
      m_places.back().leftAt = std::min(m_places.back().leftAt, NowMs());
      m_clock.Run(false);
      m_stream->Flush();
      m_stream->Pause();
      continue;
    }
    const double left = m_places.back().leftAt;
    Seek(pts += 10000, 5);
    m_places[m_places.size() - 2].leftAt = std::min(left, m_places[m_places.size() - 2].leftAt);
    Feed(ms);
  }
  Feed(2000);
  std::this_thread::sleep_for(100ms);
  double oldAfter = 0;
  for (const PlayedPacket& h : PlayedPackets())
    for (size_t k = 0; k + 1 < m_places.size(); ++k)
      if (h.n >= m_places[k].first && h.n < m_places[k + 1].first && h.at > m_places[k].leftAt + REACTION_MAX_MS)
        oldAfter += f.ms;
  const auto ls = Landings(300);
  const Landing& l = ls.back();
  const auto beheaded = std::ranges::count_if(ls, [](const Landing& x) { return x.firstHeard > 0; });
  printf("RAWRAPID %s, kept alive %d: %zu seeks, of an old place after a seek %.1f ms; %td places without their first "
         "packet; the last place: first heard "
         "packet %u, %+.2f ms against the video, then %zu packets %.2f ms off at most; the output opened %d times\n",
         f.name, keepAlive, ls.size() - 1, oldAfter, beheaded, l.firstHeard, l.firstError, l.landed, l.worst,
         Device::Get().Opens() - opens);
  if (getenv("PP_TOLD"))
    Report(ls);
  EXPECT_EQ(0.0, oldAfter);
  EXPECT_GE(l.landed, 40u);
  EXPECT_LE(l.worst, LANDED_MS);
  // (a first packet is only left out where the sound started late against the clock, from 1 ms on: a host that stops the
  // player between its reading of the delay and the start of its clock, 1 run in 144 on a loaded one, by 1.14 ms. The
  // packets lost for want of a place in the output were a pause late, 11 to 32 ms, and with an output that is kept alive
  // half of the places were: a pause that keeps it going started between that reading and the packet)
  const auto starts = LoggedAfter("is placed at its start: ");
  const auto late = std::ranges::count_if(starts, [](double ms) { return ms <= -1 && ms > -LANDED_MS; });
  EXPECT_LE(beheaded, late);
  EXPECT_LE(beheaded, static_cast<std::ptrdiff_t>(ls.size() / 3));
  EXPECT_EQ(opens, Device::Get().Opens());
}

// Seeks with the output stopped, which hears that the stream goes on once the first packet is there: the period of
// silence that the player counted on goes out before that packet all the same. The sound is as late as the output was
// (12 ms, under what the sync puts right), and never ahead by the part of that period that the packet took
void SyncRaw::SeeksWithAStoppedOutputThatIsLate(const RawFormat& f)
{
  constexpr double OUTPUT_LATE_MS = 12;
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
  Make(f);
  Start(10000);
  Feed(600);
  for (int i = 1; i <= 5; ++i)
  {
    Seek(10000 + 100000 * i, 5, OUTPUT_LATE_MS);
    Feed(600);
  }
  std::this_thread::sleep_for(100ms);
  const auto ls = Landings(100);
  if (getenv("PP_TOLD"))
    Report(ls);
  int inPlace = 0;
  for (size_t k = 1; k < ls.size(); ++k)
  {
    printf("RAWLATE %s: first heard packet %u, %+.2f ms against the video, then %zu packets %.2f ms off at most\n", f.name,
           ls[k].firstHeard, ls[k].firstError, ls[k].landed, ls[k].worst);
    inPlace += ls[k].firstHeard == 0 && ls[k].landed >= 5 && ls[k].firstError <= LANDED_MS &&
               ls[k].worst <= OUTPUT_LATE_MS + LANDED_MS;
  }
  // (each place is a case of its own, and the five of them went wrong before: a loaded host may stop a thread in one)
  EXPECT_GE(inPlace, 4);
}

// Seeks whose pause reaches an output that has filled up with its own silence since the flush: that pause empties the
// engine and not the device, and the new place is measured against what the device holds. It was measured against
// nothing until the sink's next write ended, and a pause as long as what the device held went out before the sound
void SyncRaw::SeeksWithTheOutputFull(const RawFormat& f)
{
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 1);
  Make(f);
  Start(10000);
  Feed(600);
  for (int i = 1; i <= 5; ++i)
  {
    Seek(10000 + 100000 * i, 0, 0, 100);
    Feed(600);
  }
  std::this_thread::sleep_for(100ms);
  const auto ls = Landings(100);
  if (getenv("PP_TOLD"))
    Report(ls);
  for (size_t k = 1; k < ls.size(); ++k)
  {
    printf("RAWFULL %s: first heard packet %u, %+.2f ms against the video, then %zu packets %.2f ms off at most\n", f.name,
           ls[k].firstHeard, ls[k].firstError, ls[k].landed, ls[k].worst);
    EXPECT_LE(ls[k].firstHeard, 1u);
    EXPECT_GE(ls[k].landed, 5u);
    EXPECT_LE(ls[k].worst, LANDED_MS);
  }
}
namespace
{
const RawFormat AC3{"AC-3", CAEStreamInfo::STREAM_TYPE_AC3, 2, 2560, 32, 256.0 / 48};
const RawFormat DTS{"DTS", CAEStreamInfo::STREAM_TYPE_DTS_512, 2, 2012, 512 / 48.0};
} // namespace
TEST_F(SyncRaw, RapidPausesTrueHD) { RapidPauses(TRUEHD, 1); }
TEST_F(SyncRaw, RapidPausesEAc3) { RapidPauses(EAC3, 1); }
TEST_F(SyncRaw, RapidPausesAc3) { RapidPauses(AC3, 1); }
TEST_F(SyncRaw, RapidPausesDts) { RapidPauses(DTS, 1); }
TEST_F(SyncRaw, RapidPausesNotKeptAliveTrueHD) { RapidPauses(TRUEHD, 0); }
TEST_F(SyncRaw, RapidPausesNotKeptAliveEAc3) { RapidPauses(EAC3, 0); }
TEST_F(SyncRaw, RapidPausesNotKeptAliveAc3) { RapidPauses(AC3, 0); }
TEST_F(SyncRaw, RapidPausesNotKeptAliveDts) { RapidPauses(DTS, 0); }
TEST_F(SyncRaw, SteppedTwoFramesTrueHD) { Stepped(TRUEHD, 2); }
TEST_F(SyncRaw, SteppedTwelveFramesTrueHD) { Stepped(TRUEHD, 12); }
// (1.25 s: past all that is kept, 0.2 to 0.4 s, and all that the stream has queued)
TEST_F(SyncRaw, SteppedThirtyFramesTrueHD) { Stepped(TRUEHD, 30); }
TEST_F(SyncRaw, SteppedThirtyFramesEAc3) { Stepped(EAC3, 30); }
TEST_F(SyncRaw, SteppedTwelveFramesEAc3) { Stepped(EAC3, 12); }
TEST_F(SyncRaw, SteppedTwelveFramesAc3) { Stepped(AC3, 12); }
TEST_F(SyncRaw, SteppedTwelveFramesDts) { Stepped(DTS, 12); }
// (engine_pause_pcm.cpp, SteppedWithTheEngineHeldUp)
TEST_F(SyncRaw, SteppedWithTheEngineHeldUpTrueHD) { Stepped(TRUEHD, 30, 120); }
TEST_F(SyncRaw, SteppedWithTheEngineHeldUpTwiceTrueHD) { Stepped(TRUEHD, 30, 20, 120); }
TEST_F(SyncRaw, SteppedWithTheEngineHeldUpEAc3) { Stepped(EAC3, 30, 120); }
TEST_F(SyncRaw, SteppedWithTheEngineHeldUpTwiceEAc3) { Stepped(EAC3, 30, 20, 120); }
TEST_F(SyncRaw, SteppedWithTheSinkHeldUpTrueHD) { Stepped(TRUEHD, 30, 0, 0, 140); }
TEST_F(SyncRaw, SteppedWithTheSinkHeldUpEAc3) { Stepped(EAC3, 30, 0, 0, 140); }
TEST_F(SyncRaw, OvertakenResumesTrueHD) { Overtaken(TRUEHD); }
TEST_F(SyncRaw, RebufferedWithSomeLeftTrueHD) { Rebuffered(TRUEHD, 90); }
TEST_F(SyncRaw, RebufferedWithNoneLeftTrueHD) { Rebuffered(TRUEHD, -20); }
// the pauses that the output had to put before a packet already measured (engine_pause_pcm.cpp,
// RebufferedWithTheEngineHeldUp): packets are left out for them, and none of the rest is late
TEST_F(SyncRaw, RebufferedWithTheEngineHeldUpTrueHD) { Rebuffered(TRUEHD, -20, Held::MEASURED); }
TEST_F(SyncRaw, RebufferedWithTheEngineHeldUpEAc3) { Rebuffered(EAC3, -20, Held::MEASURED); }
TEST_F(SyncRaw, RebufferedWithTheEngineHeldUpDts) { Rebuffered(DTS, -20, Held::MEASURED); }
// and none is ahead for a delay that was from before the engine was held up
TEST_F(SyncRaw, RebufferedWithTheMeasureHeldUpTrueHD) { Rebuffered(TRUEHD, -20, Held::MEASURING); }
TEST_F(SyncRaw, RebufferedWithTheMeasureHeldUpEAc3) { Rebuffered(EAC3, -20, Held::MEASURING); }
// (the silence that went out between two measures is in the second only, and the first is the closer to its clock)
TEST_F(SyncRaw, RebufferedWithTheMeasureTakenAgainTrueHD) { Rebuffered(TRUEHD, -20, Held::BETWEEN); }
TEST_F(SyncRaw, RebufferedWithTheMeasureTakenAgainEAc3) { Rebuffered(EAC3, -20, Held::BETWEEN); }
TEST_F(SyncRaw, RebufferedWithNoneLeftEAc3) { Rebuffered(EAC3, -20); }
TEST_F(SyncRaw, RapidSeeksTrueHD) { RapidSeeks(TRUEHD, 1); }
TEST_F(SyncRaw, RapidSeeksEAc3) { RapidSeeks(EAC3, 1); }
TEST_F(SyncRaw, RapidSeeksAc3) { RapidSeeks(AC3, 1); }
TEST_F(SyncRaw, RapidSeeksDts) { RapidSeeks(DTS, 1); }
TEST_F(SyncRaw, RapidSeeksNotKeptAliveEAc3) { RapidSeeks(EAC3, 0); }

// The output is closed and opened again while the stream plays (the display changes its mode as a film starts, or the
// receiver is switched): the picture goes on, and the player waits with its packets. What was measured with the output
// before says nothing of the new one: the first packet heard after it is in its place already, and all of them after it
void SyncRaw::Reopened(const RawFormat& f, int playedMs, int closedMs, Paused paused, int keepAlive)
{
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE,
                                                                keepAlive);
  Make(f);
  Start(10000);
  Feed(playedMs);
  const int opens = Device::Get().Opens();
  if (paused == Paused::BEFORE)
  {
    m_clock.Run(false);
    m_stream->Pause();
    std::this_thread::sleep_for(300ms);
  }
  if (closedMs == BY_ITSELF)
  {
    m_clock.Run(false);
    ASSERT_TRUE(m_ae->StartAgain());
  }
  else
    m_ae->OnLostDisplay();
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
  Device::Get().Clear();
  if (closedMs == BY_ITSELF)
  {
    ASSERT_TRUE(WaitFor([&] { return !m_ae->IsSuspended(); }, 3000));
    if (paused != Paused::BEFORE)
      m_clock.Run(true);
  }
  else
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(closedMs));
    m_ae->OnResetDisplay();
  }
  if (paused != Paused::NOT)
  {
    ASSERT_TRUE(WaitFor([&] { return Device::Get().Opens() > opens; }, 2000));
    if (paused == Paused::AFTER)
    {
      m_clock.Run(false);
      m_stream->Pause();
    }
    std::this_thread::sleep_for(300ms);
    m_clock.Run(true);
    m_stream->Resume();
  }
  const double tOpen = NowMs();
  Feed(3000);
  std::this_thread::sleep_for(100ms);
  EXPECT_GT(Device::Get().Opens(), opens);
  double worst = 0;
  std::optional<PlayedPacket> first, last;
  uint32_t lost = 0;
  double hole = 0;
  for (const PlayedPacket& h : PlayedPackets())
  {
    if (!first)
      first = h;
    else
    {
      lost += h.n - last->n - 1;
      hole = std::max(hole, h.at - last->at - f.ms);
    }
    last = h;
    worst = std::max(worst, std::fabs(m_ptsOf[h.n] - m_clock.At(h.at)));
  }
  ASSERT_TRUE(first) << "no sound after the output was opened again";
  printf("RAWREOPENED %s, played %d ms, closed %d ms%s: the first plays %.1f ms after, %+.2f ms against the video, %.2f "
         "ms at most; then %u packets left out and a hole of %.1f ms\n",
         f.name, playedMs, closedMs,
         paused == Paused::NOT ? "" : paused == Paused::BEFORE ? " in a pause" : ", then paused", first->at - tOpen,
         m_ptsOf[first->n] - m_clock.At(first->at), worst, lost, hole);
  EXPECT_LE(worst, LANDED_MS);
  EXPECT_EQ(0u, lost);
  EXPECT_LE(hole, 1.0);
}

// The sound far ahead of the video, at a start or as it plays (the clock of the player went back): pauses put it back,
// for longer than an average of the error takes. The average that ends meanwhile has readings from before the pauses
// that went out: each correction is still as long as the error that it was for, and leaves nothing to put back the other
// way
void SyncRaw::AheadFor(const RawFormat& f, double aheadMs, bool atTheStart)
{
  TearDown();
  SetUp();
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    TestLog().clear();
  }
  Make(f);
  Start(10000);
  Feed(1500);
  const double tMove = NowMs();
  if (atTheStart)
  {
    m_places.back().leftAt = tMove;
    m_clock.Run(false);
    m_stream->Flush();
    m_stream->Pause();
    Start(200000, aheadMs);
  }
  else
    m_clock.Set(m_clock.GetClock() - aheadMs, true);
  Feed(aheadMs + 3000);
  std::this_thread::sleep_for(100ms);
  double end = 0, behind = 0;
  for (const PlayedPacket& h : PlayedPackets())
    if (h.at >= tMove && (!atTheStart || h.n >= m_places.back().first))
    {
      end = m_ptsOf[h.n] - m_clock.At(h.at);
      behind = std::max(behind, -end);
    }
  // the errors that pauses put back, and the pauses that it took
  std::vector<std::pair<double, double>> corrections;
  double error = 0, most = 0;
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    for (auto& [level, line] : TestLog())
    {
      double ms = 0, pauses = 0;
      size_t a = 0;
      if ((a = line.find(") is placed at its start: ")) != std::string::npos)
        error = sscanf(line.c_str() + a, ") is placed at its start: %lf ms", &ms) == 1 ? ms : 0;
      else if ((a = line.find(" ms ahead of the video")) != std::string::npos)
        error = std::atof(line.c_str() + line.rfind(' ', a - 1) + 1);
      else if (line.find(" ms behind the video") != std::string::npos)
        error = 0;
      else if ((a = line.find("is in sync with the video again after ")) != std::string::npos)
      {
        if (error > 1 && sscanf(line.c_str() + a, "is in sync with the video again after %*d ms: %lf ms of pauses",
                                &pauses) == 1)
        {
          corrections.emplace_back(error, pauses);
          most = std::max(most, pauses - error);
        }
        error = 0;
      }
    }
  }
  printf("RAWAHEAD %s, %.0f ms %s:", f.name, aheadMs, atTheStart ? "at a start" : "as it plays");
  for (const auto& [e, pauses] : corrections)
    printf(" %.0f ms ahead, %.0f ms of pauses;", e, pauses);
  printf(" %.2f ms behind the video at most, %+.2f ms at the end\n", behind, end);
  EXPECT_FALSE(corrections.empty());
  // (a pause is as long as what is left, and up to a millisecond of that is let be)
  EXPECT_LE(most, 2.0) << "a correction went past its error";
  EXPECT_LE(behind, LANDED_MS);
  // (what the last pause, shorter than a packet, left of the error)
  EXPECT_LE(std::fabs(end), LANDED_MS) << "the sound was moved off its place again";
}

// Seeks and a pause that each put the sound another time ahead of the video: what is between the last packet of a place
// and the first of the next one, silence of the output and pauses of the engine, is a whole number of audio blocks (256
// samples), as SMPTE ST 340 (4.10 and 5.10) recommends for a gap in AC-3 and E-AC-3, which a decoder conceals best. Up to
// 3.0.1 it was of any length: a receiver took some of them for another stream and put the voices in another speaker
// (issue #75). Counted in frames of the output: all that is written is one row of them
TEST_F(SyncRaw, GapsOfEAc3AreWholeBlocks)
{
  Device::Get().keepsAtFlush = true;
  Make(EAC3);
  Start(10000);
  Feed(1000);
  double pts = 50000;
  for (const double ahead : {6.3, 13.0, 21.7, 38.2, 70.24, 29.1}) // (the last one leaves the most: 2.4 ms)
  {
    m_places.back().leftAt = NowMs();
    m_clock.Run(false);
    m_stream->Flush();
    m_stream->Pause();
    std::this_thread::sleep_for(60ms);
    Start(pts, ahead);
    Feed(600);
    pts += 40000;
  }
  // (what the device holds goes on playing with the picture stopped: the place is over here, and looked at again below)
  m_places.back().leftAt = NowMs();
  // each pause is a fifth of a block longer than whole ones: with what the seek left, and what each one leaves to the
  // next, the sound is never farther off than half a block
  std::vector<std::pair<double, double>> plays;
  for (int i = 0; i < 6; ++i)
  {
    m_clock.Run(false);
    m_stream->Pause();
    std::this_thread::sleep_for(102400us);
    plays.emplace_back(NowMs(), 0);
    m_clock.Run(true);
    m_stream->Resume();
    Feed(400);
    plays.back().second = NowMs();
  }
  Feed(300);
  std::this_thread::sleep_for(100ms);
  // (the bursts in the order that the device got them, and where in the row of its frames)
  constexpr long PACKET = 6144, BLOCK = 1024; // frames at 192 kHz
  long row = 0, last = -1, gaps = 0, odd = 0;
  for (const Piece& p : Device::Get().Pieces())
  {
    for (size_t i = 0; p.raw && i + 16 <= p.data.size(); i += p.frameSize)
      if (p.data[i] == 0x72 && p.data[i + 1] == 0xF8 && p.data[i + 2] == 0x1F && p.data[i + 3] == 0x4E &&
          (p.data[i + 4] & 0x1F) != 3)
      {
        const long at = row + static_cast<long>(i / p.frameSize);
        if (last >= 0 && at - last != PACKET)
        {
          ++gaps;
          odd += (at - last) % BLOCK != 0;
          printf("GAP %.2f ms, %.3f blocks\n", (at - last - PACKET) / 192.0, static_cast<double>(at - last - PACKET) / BLOCK);
        }
        last = at;
      }
    row += static_cast<long>(p.data.size() / p.frameSize);
  }
  const auto ls = Landings(300);
  Report(ls);
  EXPECT_GE(gaps, 6);
  EXPECT_EQ(0, odd) << "gaps that are no whole number of blocks";
  for (const Landing& l : ls)
    EXPECT_LT(l.worst, LANDED_MS);
  const std::vector<PlayedPacket> heard = PlayedPackets();
  for (const auto& [from, to] : plays)
  {
    double worst = 0;
    size_t resumed = 0;
    for (const PlayedPacket& h : heard)
      if (h.at > from + 150 && h.at < to)
      {
        worst = std::max(worst, std::fabs(m_ptsOf[h.n] - m_clock.At(h.at)));
        ++resumed;
      }
    printf("GAP after a pause: %zu packets, %.2f ms off at most\n", resumed, worst);
    EXPECT_GE(resumed, 3u);
    EXPECT_LE(worst, EAC3.Within() * SLOWER);
  }
}

TEST_F(SyncRaw, SeeksWithTheOutputFullTrueHD) { SeeksWithTheOutputFull(TRUEHD); }
TEST_F(SyncRaw, SeeksWithTheOutputFullEAc3) { SeeksWithTheOutputFull(EAC3); }
TEST_F(SyncRaw, SeeksWithTheOutputFullDts) { SeeksWithTheOutputFull(DTS); }
TEST_F(SyncRaw, SeeksWithAStoppedOutputThatIsLateEAc3) { SeeksWithAStoppedOutputThatIsLate(EAC3); }
TEST_F(SyncRaw, SeeksWithAStoppedOutputThatIsLateTrueHD) { SeeksWithAStoppedOutputThatIsLate(TRUEHD); }
TEST_F(SyncRaw, ReopenedAsItStartsTrueHD) { Reopened(TRUEHD, 40, 150); }
TEST_F(SyncRaw, ReopenedAsItStartsEAc3) { Reopened(EAC3, 40, 150); }
TEST_F(SyncRaw, ReopenedTrueHD) { Reopened(TRUEHD, 1500, 400); }
TEST_F(SyncRaw, ReopenedEAc3) { Reopened(EAC3, 1500, 400); }
TEST_F(SyncRaw, ReopenedForAMomentTrueHD) { Reopened(TRUEHD, 1500, 0); }
TEST_F(SyncRaw, ReopenedForAMomentDts) { Reopened(DTS, 1500, 0); }
TEST_F(SyncRaw, ReopenedAndPausedTrueHD) { Reopened(TRUEHD, 1500, 150, Paused::AFTER); }
TEST_F(SyncRaw, ReopenedAndPausedEAc3) { Reopened(EAC3, 1500, 150, Paused::AFTER); }
TEST_F(SyncRaw, ReopenedInAPauseTrueHD) { Reopened(TRUEHD, 1500, 150, Paused::BEFORE); }
TEST_F(SyncRaw, StartedAgainTrueHD) { Reopened(TRUEHD, 1500, BY_ITSELF); }
TEST_F(SyncRaw, StartedAgainEAc3) { Reopened(EAC3, 1500, BY_ITSELF); }
TEST_F(SyncRaw, StartedAgainDts) { Reopened(DTS, 1500, BY_ITSELF); }
TEST_F(SyncRaw, StartedAgainInAPauseTrueHD) { Reopened(TRUEHD, 1500, BY_ITSELF, Paused::BEFORE); }
TEST_F(SyncRaw, ReopenedInAPauseNotKeptAliveEAc3) { Reopened(EAC3, 1500, 150, Paused::BEFORE, 0); }
TEST_F(SyncRaw, StartsAheadForLongTrueHD)
{
  for (const double ms : {150, 500, 1500})
    AheadFor(TRUEHD, ms, true);
}
TEST_F(SyncRaw, StartsAheadForLongEAc3)
{
  for (const double ms : {150, 500, 1500})
    AheadFor(EAC3, ms, true);
}
TEST_F(SyncRaw, StartsAheadForLongDts)
{
  for (const double ms : {150, 500, 1500})
    AheadFor(DTS, ms, true);
}
TEST_F(SyncRaw, GoesAheadForLongTrueHD) { AheadFor(TRUEHD, 1500, false); }
TEST_F(SyncRaw, GoesAheadForLongEAc3) { AheadFor(EAC3, 1500, false); }

// The figures of the engine for a packet that is measured with others before it: the output holds its silence until that
// one goes, and not until the next of them (CEngineStats::SinkTakes())
TEST(EngineStats, SilenceIsHeldUntilTheMeasuredPacketGoes)
{
  constexpr int PACKET = 480;
  ActiveAE::CEngineStats stats;
  stats.Reset(48000, true);
  AEDelayStatus device;
  device.SetDelay(0.05);
  stats.UpdateSinkDelay(device, 0);
  stats.AddSamples(PACKET, {});
  stats.AddSamples(PACKET, {});
  AEDelayStatus delay;
  stats.GetDelayHoldingSilence(delay);
  // (the device plays on between those lines)
  EXPECT_LE(delay.GetDelay(), 0.07 + 1e-9);
  EXPECT_GT(delay.GetDelay(), 0.05);
  stats.AddSamples(PACKET, {});
  for (int before = 1; before <= 2; ++before)
  {
    EXPECT_EQ(stats.SinkTakes(true), 0.0);
    stats.UpdateSinkDelay(device, PACKET);
    EXPECT_FALSE(stats.SinkSilenceMayStart(0.05)) << "silence after packet " << before << " of the 2 before the one measured";
  }
  EXPECT_EQ(stats.SinkTakes(true), 0.0);
  stats.UpdateSinkDelay(device, PACKET);
  EXPECT_TRUE(stats.SinkSilenceMayStart(0.05)) << "silence still held after the packet that was measured";
}
