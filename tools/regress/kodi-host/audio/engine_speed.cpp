// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Decoded sound that follows the clock of the video by resampling ("Sync playback to display", which
// is also what lets a video play faster or slower), while that clock runs at another speed than real
// time: at a start, a seek, a pause, and as the speed changes. Every frame of the stream carries its
// number (left / right = n / 2^20), so what the simulated device plays says which frame of the stream
// plays when, through the resampler and through atempo alike, and the clock of the video then says how
// far off the sound is. Encoded to Dolby Digital, a level says it (Ramp()). The tone under the number
// is there for atempo: it joins its pieces where they fit best, up to half a window (21 ms) from where
// the tempo puts them, which a level alone would hide.
#include "engine.h"
#include "cores/AudioEngine/Encoders/AEEncoderFFmpeg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <vector>

extern "C"
{
#include <libavcodec/avcodec.h>
}

namespace
{
constexpr double SCALE = 1048576.0; // 2^20: 43 s at 48 kHz stay under 2
constexpr unsigned int RATE = 48000;
// the sound within this of the picture (ms): what atempo leaves (12 at the most at these speeds), and
// what the thread that reads the clock may be late by
constexpr double IN_SYNC = 25 * SLOWER;

// The clock of the player: it runs at a speed, and keeps it while it stands still (CDVDClock)
class SpeedClock : public IAEClockCallback
{
public:
  double GetClock() override
  {
    std::lock_guard<std::mutex> l(m_lock);
    if (m_readAt)
      return *m_readAt += 0.001;
    return Value(NowMs());
  }
  double GetClockSpeed() override
  {
    std::lock_guard<std::mutex> l(m_lock);
    return m_speed;
  }
  // it still runs, and each reading comes right after the one before it: a microsecond on
  void ReadAtOnce()
  {
    std::lock_guard<std::mutex> l(m_lock);
    m_readAt = Value(NowMs());
  }
  void Start(double value)
  {
    std::lock_guard<std::mutex> l(m_lock);
    m_segments.push_back({NowMs(), value, m_speed});
    m_running = true;
  }
  void SetSpeed(double speed)
  {
    std::lock_guard<std::mutex> l(m_lock);
    const double now = NowMs();
    const double value = Value(now);
    m_speed = speed;
    m_segments.push_back({now, value, m_running ? speed : 0.0});
  }
  void Run(bool run)
  {
    std::lock_guard<std::mutex> l(m_lock);
    const double now = NowMs();
    const double value = Value(now);
    m_running = run;
    m_segments.push_back({now, value, run ? m_speed : 0.0});
  }
  double At(double t)
  {
    std::lock_guard<std::mutex> l(m_lock);
    return Value(t);
  }

private:
  struct Segment
  {
    double t, value, speed;
  };
  double Value(double t) const
  {
    const Segment* s = nullptr;
    for (const Segment& x : m_segments)
    {
      if (x.t > t)
        break;
      s = &x;
    }
    if (!s)
      return m_segments.empty() ? 0 : m_segments.front().value;
    return s->value + (t - s->t) * s->speed;
  }
  std::mutex m_lock;
  std::vector<Segment> m_segments;
  double m_speed{1.0};
  bool m_running{false};
  std::optional<double> m_readAt;
};

// What the frames hold
using Pattern = void (*)(long n, float* channels);
void Numbered(long n, float* channels)
{
  const double tone = 0.4 + 0.2 * std::sin(2 * M_PI * 47 * n / RATE);
  channels[0] = static_cast<float>((n + 1) / SCALE * tone);
  channels[1] = static_cast<float>(tone);
}
// 5.1: left / right says where in its second a frame is, as well as a lossy encoder leaves it, and
// centre / right the same half a second on: where a second ends, the two do not agree
void Ramp(long n, float* channels)
{
  const double tone = 0.5 * std::sin(2 * M_PI * 1000 * n / RATE);
  std::fill_n(channels, 6, 0.0f);
  channels[0] = static_cast<float>(tone * (n % RATE) / RATE);
  channels[1] = static_cast<float>(tone);
  channels[2] = static_cast<float>(tone * ((n + RATE / 2) % RATE) / RATE);
}

// The audio thread of the player: 10 ms at a time, as much as the stream takes
class Feeder
{
public:
  Feeder(IAEStream* stream, double pts, bool planar, unsigned int channels, Pattern pattern)
    : m_stream(stream), m_planar(planar), m_channels(channels), m_pattern(pattern)
  {
    m_segments.emplace_back(0, pts);
    if (!m_stream)
      return; // nothing to give
    m_thread = std::thread([this] { Loop(); });
  }
  ~Feeder()
  {
    m_stop = true;
    if (m_thread.joinable())
      m_thread.join();
  }
  // the pts after the last frame given, and with no more of them given until the lock is gone
  double Next(std::unique_lock<std::mutex>& hold)
  {
    hold = std::unique_lock<std::mutex>(m_lock);
    return NextPts();
  }
  double PtsOf(double frame)
  {
    std::lock_guard<std::mutex> l(m_lock);
    auto s = m_segments.begin();
    for (auto i = s; i != m_segments.end(); ++i)
      if (i->first <= frame + 1)
        s = i;
    return s->second + (frame - s->first) * 1000.0 / RATE;
  }
  // the same for what was given after the last seek, of a frame that is known by its place in a second alone
  double PtsInSecondOf(double frame)
  {
    std::lock_guard<std::mutex> l(m_lock);
    return m_segments.back().second + (frame - m_segments.back().first) * 1000.0 / RATE;
  }
  // the player lets go of the sound that it gave, and goes on from another time of the film
  void Seek(double pts)
  {
    {
      std::lock_guard<std::mutex> l(m_lock);
      m_stream->Flush();
      m_stream->Pause();
      m_segments.emplace_back(m_next, pts);
    }
    std::this_thread::sleep_for(100ms);
  }

private:
  void Loop()
  {
    constexpr unsigned int CHUNK = RATE / 100;
    std::vector<float> pcm(CHUNK * m_channels), frame(m_channels);
    const size_t frameSize = m_planar ? sizeof(float) : m_channels * sizeof(float);
    std::vector<const uint8_t*> planes;
    for (unsigned int c = 0; c < (m_planar ? m_channels : 1); ++c)
      planes.push_back(reinterpret_cast<const uint8_t*>(pcm.data() + c * CHUNK));
    while (!m_stop)
    {
      {
        std::lock_guard<std::mutex> l(m_lock);
        while (!m_stop && m_stream->GetSpace() >= CHUNK * frameSize)
        {
          for (unsigned int i = 0; i < CHUNK; ++i)
          {
            m_pattern(m_next + i, frame.data());
            for (unsigned int c = 0; c < m_channels; ++c)
              pcm[m_planar ? c * CHUNK + i : i * m_channels + c] = frame[c];
          }
          IAEStream::ExtData ext;
          ext.pts = NextPts();
          m_stream->AddData(planes.data(), 0, CHUNK, &ext);
          m_next += CHUNK;
        }
      }
      std::this_thread::sleep_for(2ms);
    }
  }
  double NextPts() const
  {
    return m_segments.back().second + (m_next - m_segments.back().first) * 1000.0 / RATE;
  }
  IAEStream* m_stream;
  bool m_planar;
  unsigned int m_channels;
  Pattern m_pattern;
  std::vector<std::pair<long, double>> m_segments; // from this frame on, this time
  long m_next{0};
  std::mutex m_lock;
  std::atomic<bool> m_stop{false};
  std::thread m_thread;
};

// What played: when, which frame of the stream, and against the video
struct Sounded
{
  double at; // ms
  double frame;
  double error; // ms of the film: positive, the sound ahead of the picture
};
struct Played
{
  std::vector<Sounded> heard;
  double firstAt = 0, lastAt = 0; // from when to when there is sound, as finely as it is read (ReadDolby())
  double longestSilentMs = 0; // without sound of the stream, between its first frame and its last one
  double First() const { return heard.empty() ? 1e9 : heard.front().at; }
};

std::vector<Piece> InOrder()
{
  std::vector<Piece> pieces = Device::Get().Pieces();
  std::stable_sort(pieces.begin(), pieces.end(),
                   [](const Piece& a, const Piece& b) { return a.playsAt < b.playsAt; });
  return pieces;
}

Played Read(Feeder& feeder, SpeedClock& clock, double from, double to)
{
  Played r;
  double silent = 0;
  for (const Piece& p : InOrder())
  {
    if (p.raw || p.frameSize < 8)
      continue;
    const size_t frames = p.data.size() / p.frameSize;
    for (size_t j = 0; j < frames; ++j)
    {
      const double at = p.playsAt + j * 1000.0 / p.rate;
      if (at < from || at >= to)
        continue;
      float left, right;
      memcpy(&left, &p.data[j * p.frameSize], 4);
      memcpy(&right, &p.data[j * p.frameSize + 4], 4);
      if (right < 0.01f)
      {
        silent += 1000.0 / p.rate;
        continue;
      }
      if (!r.heard.empty())
        r.longestSilentMs = std::max(r.longestSilentMs, silent);
      silent = 0;
      const double frame = static_cast<double>(left) / right * SCALE - 1;
      r.heard.push_back({at, frame, feeder.PtsOf(frame) - clock.At(at)});
    }
  }
  return r;
}

// As a receiver plays the Dolby Digital bursts, every 5 ms of them (Ramp())
Played ReadDolby(Feeder& feeder, SpeedClock& clock, double from, double to)
{
  AVCodecContext* c = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_AC3));
  EXPECT_GE(avcodec_open2(c, c->codec, nullptr), 0);
  AVPacket* packet = av_packet_alloc();
  AVFrame* f = av_frame_alloc();
  Played r;
  double soundedTo = 0, next = 0;
  // the bytes that the device was given, and when each piece of them plays
  std::vector<uint8_t> bytes;
  std::vector<std::pair<size_t, double>> times;
  for (const Piece& p : InOrder())
    if (p.raw)
    {
      times.emplace_back(bytes.size(), p.playsAt);
      bytes.insert(bytes.end(), p.data.begin(), p.data.end());
    }
  for (size_t i = 0; i + 8 <= bytes.size(); i += 4)
  {
    const auto word = [&](size_t at) { return bytes[at] | bytes[at + 1] << 8; };
    if (word(i) != 0xF872 || word(i + 2) != 0x4E1F || (word(i + 4) & 0x1F) != 1)
      continue;
    const size_t size = word(i + 6) / 8;
    if (i + 8 + size > bytes.size())
      break;
    av_new_packet(packet, static_cast<int>(size));
    for (size_t b = 0; b + 1 < size; b += 2)
      packet->data[b] = bytes[i + 9 + b], packet->data[b + 1] = bytes[i + 8 + b];
    auto piece = std::prev(std::upper_bound(times.begin(), times.end(), std::pair(i, 1e18)));
    const double at = piece->second + (i - piece->first) / 4 * 1000.0 / RATE;
    // (after a hole nothing is left of the frame before it)
    if (at > next + 1)
      avcodec_flush_buffers(c);
    next = at + 1536 * 1000.0 / RATE;
    if (avcodec_send_packet(c, packet) >= 0)
      while (avcodec_receive_frame(c, f) >= 0)
      {
        constexpr int STEP = RATE / 200;
        for (int s = 0; s + STEP <= f->nb_samples; s += STEP)
        {
          const double plays = at + (s + STEP / 2.0) * 1000.0 / RATE;
          double left = 0, right = 0, centre = 0;
          for (int k = s; k < s + STEP; ++k)
          {
            const float* const* data = reinterpret_cast<const float* const*>(f->extended_data);
            left += data[0][k] * data[0][k];
            right += data[1][k] * data[1][k];
            centre += data[2][k] * data[2][k];
          }
          if (plays < from || plays >= to || std::sqrt(right / STEP) < 0.05)
            continue;
          if (!r.heard.empty())
            r.longestSilentMs = std::max(r.longestSilentMs, plays - soundedTo - 1000.0 * STEP / RATE);
          soundedTo = plays;
          if (r.firstAt == 0)
            r.firstAt = plays - 500.0 * STEP / RATE;
          r.lastAt = plays + 500.0 * STEP / RATE;
          const double level = std::sqrt(left / right);
          if (std::fabs(std::fabs(level - std::sqrt(centre / right)) - 0.5) > 0.01)
            continue;
          // the frame of that level that is nearest to where the picture is
          r.heard.push_back({plays, 0, std::remainder(feeder.PtsInSecondOf(level * RATE) - clock.At(plays), 1000.0)});
        }
        av_frame_unref(f);
      }
    av_packet_unref(packet);
    i += size / 4 * 4;
  }
  av_frame_free(&f);
  av_packet_free(&packet);
  avcodec_free_context(&c);
  return r;
}

struct Range
{
  double least = 1e9, most = -1e9;
  double Worst() const { return std::max(std::fabs(least), std::fabs(most)); }
};
Range Errors(const Played& p, double from, double to = 1e18)
{
  Range r;
  for (const Sounded& h : p.heard)
    if (h.at >= from && h.at < to)
    {
      r.least = std::min(r.least, h.error);
      r.most = std::max(r.most, h.error);
    }
  return r;
}
} // namespace

struct EngineSpeed : EngineTest
{
  EngineSpeed() { m_hdmi = true; }
  void SetUp() override
  {
    KeepAlive(1);
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      TestLog().clear();
    }
    EngineTest::SetUp();
  }
  void TearDown() override
  {
    m_feeder.reset();
    EngineTest::TearDown();
    m_clock.reset();
    KeepAlive(0);
    // (what the engine said, of a test that failed)
    if (HasFailure())
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      for (auto& [level, line] : TestLog())
        printf("  log %s\n", line.c_str());
    }
  }
  // "Keep audio device alive": 1 minute is Kodi's default, 0 is "Off"
  static void KeepAlive(int minutes)
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, minutes);
  }
  void Make(double speed, bool planar = true, bool surround = false)
  {
    m_clock = std::make_unique<SpeedClock>();
    m_clock->SetSpeed(speed);
    AEAudioFormat f;
    f.m_dataFormat = planar ? AE_FMT_FLOATP : AE_FMT_FLOAT;
    f.m_sampleRate = RATE;
    f.m_channelLayout = CAEChannelInfo(surround ? AE_CH_LAYOUT_5_1 : AE_CH_LAYOUT_2_0);
    m_stream = m_ae->MakeStream(f, AESTREAM_FORCE_RESAMPLE | AESTREAM_PAUSED, m_clock.get());
    ASSERT_TRUE(m_stream);
    m_stream->SetResampleMode(1);
    m_feeder = std::make_unique<Feeder>(m_stream.get(), 10000, planar, surround ? 6 : 2, surround ? Ramp : Numbered);
  }
  // as VideoPlayer starts a video once the sound is cached (CVideoPlayer, SYNC_STARTING): its clock at
  // the pts after the last frame given, less the delay that the stream tells (and lateMs on, which it does not)
  void Start(double sinkBusyMs = 0, double engineHeldMs = 0, double lateMs = 0)
  {
    ASSERT_TRUE(WaitFor([&] { return m_stream->GetCacheTime() >= 0.75 * m_stream->GetCacheTotal(); }, 3000));
    if (sinkBusyMs > 0)
      ASSERT_NO_FATAL_FAILURE(KeepSinkBusy(sinkBusyMs));
    std::unique_lock<std::mutex> hold;
    const double next = m_feeder->Next(hold);
    std::optional<EngineHeld> held;
    if (engineHeldMs > 0)
      held.emplace(*m_ae);
    m_clock->Start(next - StartDelay(m_stream.get()) * 1000 + lateMs);
    m_stream->Resume();
    m_startedAt = NowMs();
    if (held)
      held->For(engineHeldMs);
  }
  // as a player that asks for the delay alone (IAEStream::GetDelay()), and so holds no silence of the output
  void StartByTheDelayAlone()
  {
    ASSERT_TRUE(WaitFor([&] { return m_stream->GetCacheTime() >= 0.75 * m_stream->GetCacheTotal(); }, 3000));
    std::unique_lock<std::mutex> hold;
    const double next = m_feeder->Next(hold);
    m_clock->Start(next - m_stream->GetDelay() * 1000);
    m_stream->Resume();
    m_startedAt = NowMs();
  }
  // from the first sound to now, in sync and without a hole
  void PlaysInSync(int ms, double within = IN_SYNC)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    const Played p = Read(*m_feeder, *m_clock, m_startedAt + 5, NowMs());
    EXPECT_LE(p.First() - m_startedAt, 350 * SLOWER);
    Say(p, m_startedAt);
    EXPECT_LE(Errors(p, m_startedAt).Worst(), within);
    EXPECT_LE(p.longestSilentMs, 1);
  }
  static void Say(const Played& p, double from)
  {
    const Range r = Errors(p, from);
    printf("  sound %+.1f to %+.1f ms from the picture (positive: ahead), longest silence %.1f ms\n", r.least, r.most,
           p.longestSilentMs);
  }
  std::unique_ptr<SpeedClock> m_clock;
  std::unique_ptr<Feeder> m_feeder;
  double m_startedAt = 0;
};
struct AtASpeed : EngineSpeed, testing::WithParamInterface<double>
{
};

// one speed from the start on
TEST_P(AtASpeed, StartsWhereThePictureIs)
{
  Make(GetParam());
  Start();
  PlaysInSync(3000);
}
// a seek, with silence kept in the output meanwhile, and with the output let go of
TEST_P(AtASpeed, SeeksWhereThePictureIs)
{
  Make(GetParam());
  Start();
  std::this_thread::sleep_for(1200ms);
  m_clock->Run(false);
  m_feeder->Seek(500000);
  Start();
  PlaysInSync(1500);
}
TEST_P(AtASpeed, SeeksWithTheOutputNotKept)
{
  KeepAlive(0);
  m_ae->OnSettingsChange();
  Make(GetParam());
  Start();
  std::this_thread::sleep_for(1200ms);
  m_clock->Run(false);
  m_feeder->Seek(500000);
  Start();
  // (an engine as slow as ThreadSanitizer makes it gives its first packet past the 25 ms that the output waits for it:
  // the output fills up with its silence, 200 ms, and the resampler takes some seconds to put that right)
  PlaysInSync(1500, SLOWER > 1 ? 210 : IN_SYNC);
}
// The same where nothing holds the silence of the output from the reading of the delay on: the sink itself waits for the
// first packet of the stream, which a tempo makes a few ms late, before it puts any more.
TEST_F(EngineSpeed, SeeksWithNobodyHoldingTheSilence)
{
  KeepAlive(0);
  m_ae->OnSettingsChange();
  Make(0.8);
  Start();
  for (int i = 1; i <= 3; ++i)
  {
    SCOPED_TRACE(i);
    std::this_thread::sleep_for(600ms);
    m_clock->Run(false);
    m_feeder->Seek(100000 * i);
    StartByTheDelayAlone();
    PlaysInSync(600);
  }
}
// A stopped output has a period of silence to put first, 50 ms, and the player starts its clock by it. The sink is
// late to hear that the stream goes on, and finds its first packet waiting: the period goes before it all the same.
TEST_F(EngineSpeed, SeeksWithAStoppedOutputThatIsLate)
{
  KeepAlive(0);
  m_ae->OnSettingsChange();
  Make(1.0);
  Start();
  for (int i = 1; i <= 5; ++i)
  {
    SCOPED_TRACE(i);
    std::this_thread::sleep_for(600ms);
    m_clock->Run(false);
    m_feeder->Seek(100000 * i);
    Start(12);
    PlaysInSync(400);
  }
}
// The engine is late to hear of the start, and a period of the silence that keeps the output going ends meanwhile: the
// next one would go before the sound, in no count of the player (a start 50 ms late, times the speed, that was left to
// the resampler: 3 starts of 18, on a loaded host). It waits for the sound; or, where the output runs low before that
// comes, it is taken back.
TEST_F(EngineSpeed, StartsWithTheEngineLateToHearOfIt)
{
  for (const double late : {ENGINE_LATE_MS, ENGINE_LATEST_MS})
  {
    SCOPED_TRACE(late);
    TearDown(), SetUp();
    Make(1.0);
    Start(0, late);
    PlaysInSync(1500);
  }
}
// a pause and a resume: the clock of the player keeps its speed while it stands still. None of the sound
// plays meanwhile, none of it is lost, and it goes on with the picture.
TEST_P(AtASpeed, PausesAndGoesOn)
{
  Make(GetParam());
  Start();
  std::this_thread::sleep_for(1500ms);
  const double paused = NowMs();
  m_clock->Run(false);
  m_stream->Pause();
  std::this_thread::sleep_for(600ms);
  const double resumed = NowMs();
  m_clock->Run(true);
  m_stream->Resume();
  std::this_thread::sleep_for(1500ms);
  const Played p = Read(*m_feeder, *m_clock, m_startedAt + 5, NowMs());
  Say(p, resumed);
  const auto first = std::find_if(p.heard.begin(), p.heard.end(), [&](const Sounded& h) { return h.at >= resumed; });
  ASSERT_TRUE(first != p.heard.begin() && first != p.heard.end());
  const Sounded& last = *std::prev(first);
  EXPECT_LE(last.at - paused, 30);
  EXPECT_LE(first->at - resumed, 30);
  EXPECT_NEAR((first->frame - last.frame) * 1000 / RATE, 0, 3 * GetParam());
  EXPECT_LE(Errors(p, resumed).Worst(), IN_SYNC);
}
// ten of them, two seconds in all. The stream is told of each one 30 ms after the picture stops, and 20 ms
// after it goes on, as a player that is busy does: a pause that is a few ms off is out by all ten at the end.
TEST_P(AtASpeed, PausesTenTimes)
{
  Make(GetParam());
  Start();
  std::this_thread::sleep_for(1000ms);
  for (int i = 0; i < 10; ++i)
  {
    m_clock->Run(false);
    std::this_thread::sleep_for(30ms);
    m_stream->Pause();
    std::this_thread::sleep_for(60ms);
    m_clock->Run(true);
    std::this_thread::sleep_for(20ms);
    m_stream->Resume();
    std::this_thread::sleep_for(100ms);
  }
  const double resumed = NowMs();
  std::this_thread::sleep_for(500ms);
  const Played p = Read(*m_feeder, *m_clock, m_startedAt + 5, NowMs());
  Say(p, resumed);
  EXPECT_LE(Errors(p, resumed).Worst(), IN_SYNC);
}
INSTANTIATE_TEST_SUITE_P(Speeds, AtASpeed, testing::Values(0.8, 1.0, 1.0427, 1.5));

// a stream in the format that the engine has inside: nothing to convert, and still a speed to follow
TEST_F(EngineSpeed, AStreamWithNothingToConvert)
{
  Make(1.5, false);
  Start();
  PlaysInSync(1500);
}
// the same at a speed that is not worth atempo ("Speed change threshold for atempo", 2 %): the resampler
// follows it, which nothing else in this stream asks for
TEST_F(EngineSpeed, AStreamWithNothingToConvertBelowTheThreshold)
{
  Make(1.018, false);
  Start();
  PlaysInSync(3000);
}
// "Place sound at its start" (audiooutput.hadesplacestart)
TEST_F(EngineSpeed, APlacedStart)
{
  setenv("HADES_PLACE", "1", 1);
  TearDown(), SetUp();
  unsetenv("HADES_PLACE");
  Make(1.5);
  Start();
  PlaysInSync(1500);
  EXPECT_EQ(1u, Logged("is placed at its start"));
}
// "Speed change threshold for atempo" at 0: every small correction is a change of the tempo, and what
// atempo is off by at each of them is still made up for (FFmpeg's yae_update(); until ffmpeg-9962 it was
// 40 ms after these 6 s, and went on)
TEST_F(EngineSpeed, CorrectionsByTheTempoAloneDoNotAddUp)
{
  m_atempoThreshold = 0;
  TearDown(), SetUp();
  Make(2.085);
  Start();
  PlaysInSync(6000);
}
// decoded sound encoded again for the receiver, in frames of 32 ms: it is as near the picture as decoded
// sound is, at each start, seek and pause (Kodi put it right by whole frames, so up to 16 ms off, another
// amount each time, and did not count the 256 samples, 5.3 ms, that the encoder puts before the sound)
constexpr double DOLBY_IN_SYNC = 3 * SLOWER;
struct EncodedToDolby : EngineSpeed
{
  void SetUp() override
  {
    EngineSpeed::SetUp();
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, AE_CH_LAYOUT_2_0);
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_AC3TRANSCODE, true);
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_EAC3PASSTHROUGH, false);
    m_ae->OnSettingsChange();
  }
  void TearDown() override
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(CSettings::SETTING_AUDIOOUTPUT_AC3TRANSCODE, false);
    EngineSpeed::TearDown();
  }
};
struct EncodedToDolbyAt : EncodedToDolby, testing::WithParamInterface<double>
{
};
TEST_P(EncodedToDolbyAt, StartsWhereThePictureIs)
{
  Make(GetParam(), true, true);
  Start();
  std::this_thread::sleep_for(2500ms);
  const Played p = ReadDolby(*m_feeder, *m_clock, m_startedAt + 5, NowMs());
  Say(p, m_startedAt);
  EXPECT_LE(p.First() - m_startedAt, 500);
  EXPECT_LE(Errors(p, m_startedAt).Worst(), GetParam() == 1.0 ? IN_SYNC : 50 * SLOWER);
  EXPECT_LE(Errors(p, m_startedAt + 2000).Worst(), GetParam() == 1.0 ? DOLBY_IN_SYNC : 35);
  EXPECT_LE(p.longestSilentMs, 10);
}
INSTANTIATE_TEST_SUITE_P(Speeds, EncodedToDolbyAt, testing::Values(1.0, 1.5));
// each start and each resume is somewhere else in the frame of the encoder
TEST_F(EncodedToDolby, EachSeekIsInItsPlace)
{
  Make(1.0, true, true);
  for (int i = 0; i < 6; ++i)
  {
    if (i > 0)
    {
      m_clock->Run(false);
      m_feeder->Seek(20000 + i * 5007.0);
    }
    Start();
    std::this_thread::sleep_for(1500ms);
    const Played p = ReadDolby(*m_feeder, *m_clock, m_startedAt + 5, NowMs());
    Say(p, m_startedAt);
    EXPECT_LE(Errors(p, m_startedAt).Worst(), DOLBY_IN_SYNC);
    EXPECT_LE(p.longestSilentMs, 10);
  }
}
// a sound that starts late leaves out what is past, to the sample too
TEST_F(EncodedToDolby, ALateStartIsInItsPlace)
{
  Make(1.0, true, true);
  Start(0, 0, 395.2); // (12 frames of the encoder and a third of one)
  std::this_thread::sleep_for(1500ms);
  const Played p = ReadDolby(*m_feeder, *m_clock, m_startedAt + 5, NowMs());
  Say(p, m_startedAt + 700);
  EXPECT_LE(Errors(p, m_startedAt + 700).Worst(), DOLBY_IN_SYNC);
}
// (without "Sync playback to display": with it, less than 200 ms is left to the resampler here as it is in
// decoded sound)
TEST_F(EncodedToDolby, EachResumeIsInItsPlace)
{
  Make(1.0, true, true);
  m_stream->SetResampleMode(0);
  Start();
  std::this_thread::sleep_for(1500ms);
  for (int i = 0; i < 6; ++i)
  {
    m_clock->Run(false);
    m_stream->Pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(120 + 37 * i));
    m_clock->Run(true);
    m_stream->Resume();
    const double resumed = NowMs();
    std::this_thread::sleep_for(1700ms);
    const Played p = ReadDolby(*m_feeder, *m_clock, resumed + 5, NowMs());
    Say(p, resumed + 1000);
    EXPECT_LE(Errors(p, resumed + 1000).Worst(), DOLBY_IN_SYNC);
  }
}
// the encoder says what it puts before the sound, in both formats
TEST_F(EncodedToDolby, TheEncoderSaysItsDelay)
{
  for (const auto type : {CAEStreamInfo::STREAM_TYPE_AC3, CAEStreamInfo::STREAM_TYPE_EAC3})
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_RAW;
    f.m_sampleRate = RATE;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_5_1);
    f.m_streamInfo.m_type = type;
    CAEEncoderFFmpeg encoder;
    ASSERT_TRUE(encoder.Initialize(f, true));
    EXPECT_EQ(1536u, encoder.GetFrames());
    EXPECT_NEAR(256.0 / RATE, encoder.GetDelay(0), 1e-9);
  }
}
// The end of a program does not fill the last frame of the encoder: it goes out with silence after it. A
// program of ms, and what of it is heard.
struct EncodedToDolbyEnds : EncodedToDolby, testing::WithParamInterface<int>
{
};
TEST_P(EncodedToDolbyEnds, NothingOfItsEndIsLost)
{
  const long frames = GetParam() * RATE / 1000;
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = RATE;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_5_1);
  m_stream = m_ae->MakeStream(f);
  ASSERT_TRUE(m_stream);
  std::vector<float> pcm(480 * 6);
  for (long n = 0; n < frames;)
  {
    if (m_stream->GetSpace() < pcm.size() * sizeof(float))
    {
      std::this_thread::sleep_for(2ms);
      continue;
    }
    for (int i = 0; i < 480; ++i)
      Ramp(n + i, pcm.data() + i * 6);
    const uint8_t* planes[1] = {reinterpret_cast<const uint8_t*>(pcm.data())};
    const unsigned int given = m_stream->AddData(planes, 0, static_cast<unsigned int>(std::min(480L, frames - n)), nullptr);
    n += given;
  }
  m_stream->Drain(true);
  m_stream.reset();
  std::this_thread::sleep_for(300ms);
  SpeedClock clock;
  clock.Start(0);
  Feeder none(nullptr, 0, false, 0, nullptr);
  const Played p = ReadDolby(none, clock, 0, 1e18);
  ASSERT_FALSE(p.heard.empty());
  printf("  %.1f ms of %d heard\n", p.lastAt - p.firstAt, GetParam());
  EXPECT_GE(p.lastAt - p.firstAt, GetParam() - 1);
  EXPECT_LE(p.lastAt - p.firstAt, GetParam() + 10);
}
INSTANTIATE_TEST_SUITE_P(Lengths, EncodedToDolbyEnds, testing::Values(500, 510, 520, 530));

// The speed changed while the video plays. What is in the buffers plays at the old speed, so the sound is
// off by some hundreds of ms at first: it is back with the picture after settles, for good, and on the way
// no more than past on the other side of it.
struct Change
{
  double before, after, settles, past;
};
void PrintTo(const Change& c, std::ostream* out)
{
  *out << c.before << " to " << c.after;
}
struct ChangesSpeed : EngineSpeed, testing::WithParamInterface<Change>
{
};
TEST_P(ChangesSpeed, TheSoundFollows)
{
  const Change c = GetParam();
  Make(c.before);
  Start();
  std::this_thread::sleep_for(1500ms);
  const double changed = NowMs();
  m_clock->SetSpeed(c.after);
  std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(c.settles + 1000));
  const Played p = Read(*m_feeder, *m_clock, changed, NowMs());
  const Range all = Errors(p, changed);
  double last = changed;
  for (const Sounded& h : p.heard)
    if (std::fabs(h.error) > 35)
      last = h.at;
  printf("  %+.1f to %+.1f ms from the picture, within 35 ms of it after %.0f ms\n", all.least, all.most, last - changed);
  EXPECT_LE(last - changed, c.settles);
  EXPECT_LE(c.after > c.before ? all.most : -all.least, c.past);
}
INSTANTIATE_TEST_SUITE_P(Speeds,
                         ChangesSpeed,
                         testing::Values(Change{1.5, 1.0, 900, IN_SYNC},
                                         Change{2.085, 1.0427, 900, IN_SYNC},
                                         Change{1.0427, 2.085, 6500, 50}));

// Fast forward: the clock runs on at 4 times, and then the player pauses the stream. That is no pause
// of the picture: nothing is kept, what plays after it is not what played before.
TEST_F(EngineSpeed, FastForwardKeepsNothing)
{
  Make(1.0);
  Start();
  std::this_thread::sleep_for(1500ms);
  m_clock->SetSpeed(4.0);
  std::this_thread::sleep_for(60ms);
  m_stream->Pause();
  std::this_thread::sleep_for(300ms);
  EXPECT_EQ(0u, Logged("are kept for the resume"));
  EXPECT_EQ(1u, Logged("is paused as before"));
}
// The same where the engine has just read the clock as it hears of the pause: at 4 times it has not
// run a millisecond more than time yet, and it was taken for the clock of a picture that had stopped
// (1 run of 18 of the test above, on a loaded host: 420 ms of sound were kept). Rewinding too.
struct NotAPause : EngineSpeed, testing::WithParamInterface<double>
{
};
TEST_P(NotAPause, KeepsNothingRightAfterAReading)
{
  Make(1.0);
  Start();
  std::this_thread::sleep_for(1000ms);
  m_clock->SetSpeed(GetParam());
  m_clock->ReadAtOnce();
  std::this_thread::sleep_for(60ms);
  m_stream->Pause();
  std::this_thread::sleep_for(300ms);
  EXPECT_EQ(0u, Logged("are kept for the resume"));
  EXPECT_EQ(1u, Logged("is paused as before"));
}
INSTANTIATE_TEST_SUITE_P(Speeds, NotAPause, testing::Values(4.0, 2.0, -4.0));
