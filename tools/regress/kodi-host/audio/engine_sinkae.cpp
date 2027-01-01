// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The player's audio sink (CAudioSinkAE) on the real engine: a packet that waits for room while
// the engine is suspended (the display reset as a video closes), and the close of the stream
#include "engine.h"
#include "engine_source.h"

#include "cores/AudioEngine/Utils/TrueHDTimes.h"
#include "cores/VideoPlayer/AudioSinkAE.h"
#include "cores/VideoPlayer/DVDClock.h"
#include "cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodec.h"
#include "cores/VideoPlayer/Interface/TimingConstants.h"

// (engine_services.cpp: what CServiceBroker::GetActiveAE() gives)
extern IAE* g_testActiveAE;

struct SinkAE : EngineTest
{
  SinkAE() { m_hdmi = true; }
  void SetUp() override
  {
    EngineTest::SetUp();
    g_testActiveAE = m_ae.get();
  }
  void TearDown() override
  {
    g_testActiveAE = nullptr;
    EngineTest::TearDown();
  }
};

namespace
{
DVDAudioFrame Frame(std::vector<float>& data)
{
  DVDAudioFrame frame{};
  frame.format.m_dataFormat = AE_FMT_FLOAT;
  frame.format.m_sampleRate = 48000;
  frame.format.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  frame.nb_frames = 4800;
  frame.framesize = 8;
  frame.planes = 1;
  data.assign(4800 * 2, 0.5f);
  frame.data[0] = reinterpret_cast<uint8_t*>(data.data());
  frame.duration = 0.1 * DVD_TIME_BASE;
  frame.pts = 0;
  frame.bits_per_sample = 32;
  return frame;
}
} // namespace

using HighRateVideo = SourceOutput<SinkAE>;

TEST_F(HighRateVideo, SamePcmFormatFromDifferentDecoders)
{
  CDVDClock clock;
  CAudioSinkAE sink(&clock);
  std::vector<float> data;
  DVDAudioFrame frame = Frame(data);
  frame.format.m_sampleRate = 352800;
  frame.nb_frames = 35280;
  data.assign(frame.nb_frames * 2, 0.5f);
  frame.data[0] = reinterpret_cast<uint8_t*>(data.data());
  auto play = [&](AVCodecID codec, unsigned int expected)
  {
    frame.format.m_streamInfo.m_pcmSource = PcmSourceForRate(codec, frame.format.m_sampleRate);
    ASSERT_FALSE(sink.IsValidFormat(frame));
    sink.Destroy(false);
    ASSERT_TRUE(sink.Create(frame, codec, false));
    ASSERT_TRUE(sink.IsValidFormat(frame));
    // The first packet of each new timeline has a presentation time of zero.
    clock.Discontinuity(0);
    for (int i = 0; i < 7; ++i)
    {
      frame.pts = i * frame.duration;
      // (the clock is started from the delay of the sound that is in, as the player does. Started before the first
      // packet, it was 504 ms ahead of the sound on a loaded host, for which the sync left out all of the 700 ms)
      if (i == 3)
      {
        clock.Discontinuity(frame.pts - sink.GetDelay());
        sink.Resume();
      }
      ASSERT_EQ(frame.nb_frames, sink.AddPackets(frame));
    }
    RequireSound(expected);
    sink.Drain();
  };
  ASSERT_NO_FATAL_FAILURE(play(AV_CODEC_ID_DSD_LSBF_PLANAR, 176400));
  ASSERT_NO_FATAL_FAILURE(play(AV_CODEC_ID_PCM_F32LE, 192000));
  sink.Destroy(true);
}

// The delay that the player starts its clock from. Its audio thread tells it the one of the last frame that it gave the
// stream (CVideoPlayerAudio, SYNC_WAITSYNC); the player reads it anew once the video is ready too, and from there on
// the output puts nothing more before the sound (CVideoPlayer, HandlePlaySpeed()). It is the delay to the time that the
// start message has, the one of that last frame (held: what the stream took of it). A Kodi from before 3.1 counts the
// frame too, and one from before 3.0.1 has only the first delay
template<typename Sink>
double ToldDelay(Sink& sink, double held)
{
  if constexpr (requires { sink.GetDelayToStart(held); })
    return sink.GetDelayToStart(held);
  else if constexpr (requires { sink.GetDelayToStart(); })
    return sink.GetDelayToStart();
  else
    return sink.GetDelay();
}
template<typename Sink>
double DelayAtTheStart(Sink& sink, double told)
{
  if constexpr (requires { sink.GetStartDelay(); })
    return sink.GetStartDelay().value_or(told);
  else
    return told;
}

// Where the sound starts, started as the player does it: its audio thread gives the stream sound to three quarters of
// its cache, and the player starts its clock once the video is ready too, some time later
struct StartOfTheClock : SinkAE
{
  static constexpr unsigned int FRAMES = 1024; // of AAC
  static constexpr double SCALE = 1048576.0;
  static void KeepAlive(int minutes)
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, minutes);
  }
  void SetUp() override
  {
    KeepAlive(1);
    SinkAE::SetUp();
  }
  void TearDown() override
  {
    SinkAE::TearDown();
    KeepAlive(0);
  }
  // how far ahead of the clock the sound plays a second after a start that waited waitMs for the video, ms
  template<typename Sink>
  double ErrorOfAStart(double waitMs)
  {
    CDVDClock clock;
    Sink sink(&clock);
    std::vector<float> data;
    DVDAudioFrame frame = Frame(data);
    frame.nb_frames = FRAMES;
    frame.duration = FRAMES * DVD_TIME_BASE / 48000.0;
    frame.pts = 10 * DVD_TIME_BASE;
    frame.hasTimestamp = true;
    if (!sink.Create(frame, AV_CODEC_ID_AAC, false))
      return NAN;
    long n = 0;
    const auto give = [&]
    {
      for (unsigned int i = 0; i < FRAMES; ++i, ++n)
      {
        data[2 * i] = static_cast<float>((n + 1) / SCALE);
        data[2 * i + 1] = 0.5f;
      }
      frame.framesOut = 0;
      frame.framesOut += sink.AddPackets(frame);
    };
    give();
    while (sink.GetCacheTime() < sink.GetCacheTotal() * 0.75)
    {
      frame.pts += frame.duration;
      give();
    }
    const double starttime = frame.pts;
    const double told = ToldDelay(sink, frame.duration);
    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(waitMs));
    clock.Discontinuity(starttime - DelayAtTheStart(sink, told));
    sink.Resume();
    const double end = NowMs() + 1000;
    while (NowMs() < end)
    {
      frame.pts += frame.duration;
      give();
    }
    // (the clock ran at 1 all along)
    const double clockMs = clock.GetClock() * 1000 / DVD_TIME_BASE, at = NowMs();
    double error = NAN;
    for (const Piece& p : Device::Get().Pieces())
      for (size_t i = 0; i + p.frameSize <= p.data.size() && p.playsAt <= at; i += p.frameSize)
      {
        float left, right;
        memcpy(&left, &p.data[i], sizeof(left));
        memcpy(&right, &p.data[i + sizeof(left)], sizeof(right));
        if (right > 0.25f)
          error = 10000 + (left * SCALE - 1) * 1000 / 48000 -
                  (clockMs - at + p.playsAt + static_cast<double>(i / p.frameSize) * 1000 / p.rate);
      }
    sink.Destroy(true);
    return error;
  }
};

// where the engine measured the first packet of each placed start, ms (positive: the sound ahead)
static std::vector<double> Placements()
{
  std::vector<double> v;
  const std::string text = "is placed at its start: ";
  std::lock_guard<std::mutex> l(TestLogLock());
  for (const auto& [level, line] : TestLog())
    if (const size_t at = line.find(text); at != std::string::npos)
      v.push_back(strtod(line.c_str() + at + text.size(), nullptr));
  return v;
}

// The output takes a period of silence (50 ms) after another while the stream waits: the delay of the start message is
// the one of its own moment, and the sound was as much as a period off the clock, ahead or late, by how long the video
// took to be ready. All of these waits start it at the same place
TEST_F(StartOfTheClock, DoesNotDependOnHowLongItWaited)
{
  double least = 1e9, most = -1e9;
  for (const double wait : {100.0, 113.0, 126.0, 139.0, 152.0})
  {
    TearDown(), SetUp();
    const double error = ErrorOfAStart<CAudioSinkAE>(wait);
    printf("STARTCLOCK the video ready %.0f ms after the audio: the sound plays %+.2f ms ahead of the clock\n", wait, error);
    ASSERT_FALSE(std::isnan(error)) << "no sound";
    least = std::min(least, error), most = std::max(most, error);
  }
  EXPECT_LE(most - least, 3.0 * SLOWER);
}

// The audio thread gives packets as the player has it; the stream is closed as
// CVideoPlayerAudio::CloseStream() closes it when the end is not played out
TEST_F(SinkAE, AStreamBeingClosedWhileTheEngineIsSuspended)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  CDVDClock clock;
  CAudioSinkAE sink(&clock);
  std::vector<float> data;
  DVDAudioFrame frame = Frame(data);
  ASSERT_TRUE(sink.Create(frame, AV_CODEC_ID_PCM_F32LE, false));
  m_ae->OnLostDisplay();
  ASSERT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
  std::atomic<bool> stop{false};
  std::atomic<int> calls{0};
  std::thread audio(
      [&]
      {
        while (!stop)
        {
          DVDAudioFrame f = frame;
          sink.AddPackets(f);
          ++calls;
        }
      });
  std::this_thread::sleep_for(300ms); // it waits in AddPackets() for room that does not come
  const double start = NowMs();
#ifdef HADES_ABORT_FOR_CLOSE
  sink.AbortForClose();
#endif
  stop = true;
  audio.join();
  const double took = NowMs() - start;
  printf("  the audio thread ended %.0f ms after the close, after %d packets\n", took, calls.load());
  EXPECT_LT(took, 200);
  const size_t deleted = Logged("audio stream deleted");
  sink.Destroy(true);
  m_ae->OnResetDisplay();
  // freed when the display is back (with the old code too, after FreeStream() failed)
  EXPECT_TRUE(WaitFor([&] { return Logged("audio stream deleted") > deleted; }, 3000));
}

#ifdef HADES_ABORT_FOR_CLOSE
// Closed between two packets: the next one takes nothing (AbortAddPackets() was undone by it);
// a stream made again takes packets as before
TEST_F(SinkAE, ClosedBetweenTwoPackets)
{
  CDVDClock clock;
  CAudioSinkAE sink(&clock);
  std::vector<float> data;
  DVDAudioFrame frame = Frame(data);
  ASSERT_TRUE(sink.Create(frame, AV_CODEC_ID_PCM_F32LE, false));
  sink.AbortForClose();
  const double start = NowMs();
  DVDAudioFrame f = frame;
  EXPECT_EQ(0u, sink.AddPackets(f));
  EXPECT_LT(NowMs() - start, 50);
  sink.Destroy(true);
  ASSERT_TRUE(sink.Create(frame, AV_CODEC_ID_PCM_F32LE, false));
  sink.Resume();
  f = frame;
  EXPECT_EQ(4800u, sink.AddPackets(f));
  sink.Destroy(true);
}
#endif

// The reference clock of the display, which the test has not: the clock of the host
#include "cores/VideoPlayer/VideoReferenceClock.h"
#include "windowing/VideoSync.h"
int64_t CurrentHostCounter(void);
CVideoReferenceClock::CVideoReferenceClock(bool alwaysRun)
  : CThread("RefClock"), m_alwaysRun(alwaysRun)
{
}
CVideoReferenceClock::~CVideoReferenceClock() = default;
int64_t CVideoReferenceClock::GetTime(bool)
{
  return CurrentHostCounter();
}
void CVideoReferenceClock::SetSpeed(double)
{
}
double CVideoReferenceClock::GetSpeed()
{
  return 1.0;
}
double CVideoReferenceClock::GetRefreshRate(double*)
{
  return -1;
}
bool CVideoReferenceClock::GetClockInfo(int&, double&, double&) const
{
  return false;
}
void CVideoReferenceClock::Process()
{
}

// The same zero in the player's running clock can mean two things. Either
// the stream really starts at zero, or no unit has a time yet. Start it,
// flush it and seek on the same device, as VideoPlayer does.
TEST_F(SinkAE, TrueHDWaitingForATimeAfterSeek)
{
  CDVDClock clock;
  CAudioSinkAE sink(&clock);
  DVDAudioFrame f{};
  std::vector<uint8_t> packet(61440);
  f.data[0] = packet.data();
  f.passthrough = true;
  f.format.m_dataFormat = AE_FMT_RAW;
  f.format.m_sampleRate = 48000;
  for (int i = 0; i < 8; ++i)
    f.format.m_channelLayout += AE_CH_RAW;
  auto& info = f.format.m_streamInfo;
  info.m_type = CAEStreamInfo::STREAM_TYPE_TRUEHD;
  info.m_sampleRate = 48000;
  info.m_channels = 8;
  info.m_repeat = 1;
  f.nb_frames = packet.size();
  f.planes = 1;
  f.bits_per_sample = 8;
  f.duration = DVD_MSEC_TO_TIME(info.GetDuration());
  ASSERT_TRUE(sink.Create(f, AV_CODEC_ID_TRUEHD, false));

  struct Place
  {
    unsigned untimed;
    double at;
    uint8_t tag;
  };
  for (const auto [untimed, at, tag] :
       {Place{0, 0, 0x55}, Place{1, 246000, 0x66}, Place{3, 5740000, 0x77},
        Place{0, 0, 0x44}, Place{100, 120000, 0x33}})
  {
    SCOPED_TRACE(at);
    if (tag != 0x55)
    {
      sink.Flush();
      sink.Pause();
      // (the demuxer takes longer to get to the new place than the output to stop, which has a pause burst to put
      // first from then on. Fed before that, on a loaded host, that burst was not in the delay yet, and the first
      // packet was left out for it)
      ASSERT_TRUE(WaitFor([&] { return sink.GetDelay() > 0; }, 1000)) << "the output did not stop";
      if (untimed == 3 || untimed == 100)
        std::this_thread::sleep_for(100ms);
    }
    const auto placements = Placements().size();
    const auto errors = Logged("large audio sync error");
    AE::CTrueHDTimes times;
    unsigned n = 0;
    std::fill(packet.begin(), packet.end(), tag);
    do
    {
      packet[10] = packet[11] = static_cast<uint8_t>(n);
      // The first packet can start between major syncs. The units
      // before the first complete one are skipped. No time is available
      // until a later packet supplies one.
      constexpr unsigned units = 24;
      const double unit = AE::CTrueHDTimes::UnitSeconds(info.m_sampleRate);
      const unsigned skipped = untimed > 0 ? 2 : 0;
      if (n == 0 && untimed)
        times.AddPacket(skipped + units * untimed, (at / 1000.0) - skipped * unit);
      if (n >= untimed)
        times.AddPacket(units, at / 1000.0 + n * units * unit);
      const auto firstUnit = times.AddUnit(skipped + n * units, 1, unit);
      for (unsigned i = 1; i < units; ++i)
        times.AddUnit(skipped + n * units + i, 1, unit);
      const auto time = times.TimeOf(firstUnit);
      ASSERT_EQ(time.has_value(), n >= untimed);
      f.hasTimestamp = time.has_value();
      f.pts = time ? *time * DVD_TIME_BASE : n * f.duration;
      ASSERT_EQ(sink.AddPackets(f), f.nb_frames);
      ASSERT_LT(++n, 64u);
    } while (sink.GetCacheTime() < 0.75 * sink.GetCacheTotal());
    // (from the time of the last packet that the stream took, as the player does it)
    const double start =
        DVD_MSEC_TO_TIME(at) + (n - 1) * f.duration - DelayAtTheStart(sink, ToldDelay(sink, f.duration));
    clock.Discontinuity(start);
    const double resume = NowMs();
    sink.Resume();

    int first = -1;
    double when = 0;
    const bool sent = WaitFor(
        [&]
        {
          for (const auto& p : Device::Get().Pieces())
            for (size_t i = 0; i + 12 <= p.data.size(); i += 2)
              if (p.data[i] == 0x72 && p.data[i + 1] == 0xf8 && p.data[i + 2] == 0x1f &&
                  p.data[i + 3] == 0x4e && (p.data[i + 4] & 31) != 3 && p.data[i + 8] == tag)
              {
                first = p.data[i + 10];
                when = p.playsAt + static_cast<double>(i / p.frameSize) * 1000 / p.rate;
                return true;
              }
          return false;
        },
        1000);
    const double offset = at - start / DVD_TIME_BASE * 1000 - (when - resume);
    // The output is stopped and starts with the resume: the sound is late by what the threads of the engine took to
    // hear of it, a tenth of a millisecond, or a few on a loaded host. A packet that the picture is past by more than
    // one millisecond is left out, and the next ones are in place (AE::SYNC::RawLanded()). Nothing else may be before
    // the sound: a burst that was not in the delay that the clock was started from is 20 ms of it
    double late = 0;
    for (const auto& p : Device::Get().Pieces())
      if (p.writtenAt >= resume)
      {
        late = p.writtenAt - resume;
        break;
      }
    const std::vector<double> placed = Placements();
    const double error = placed.size() > placements ? placed.back() : 0;
    const int past = error < -1.0 ? static_cast<int>(std::ceil(-error / info.GetDuration())) : 0;
    printf("TrueHD at %.0f ms, %u/%u untimed, first frame %d, offset %+.2f ms; the output started %.2f ms after the "
           "clock, and the first packet was measured at %+.2f ms\n",
           at, std::min(n, untimed), n, first, sent ? offset : 0.0, late, error);
    EXPECT_TRUE(sent);
    EXPECT_GE(error, -late - 0.5) << "something before the sound that was not in the delay";
    // (up to 3.0.1 the last packet was counted before its own time: every start and every seek was 20 ms ahead, and a
    // pause of that length went in front of the sound)
    EXPECT_LE(error, 0.5) << "the clock starts a packet early";
    EXPECT_EQ(first, past);
    if (sent)
      EXPECT_LT(std::abs(offset + first * info.GetDuration()), 5.0 + late);
    EXPECT_EQ(Logged("large audio sync error"), errors);
    EXPECT_EQ(placed.size(), placements + (untimed < n ? 1u : 0u));
    if (!sent)
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      for (const auto& [level, line] : TestLog())
        if (line.find("placed at its start") != std::string::npos)
          printf("  %s\n", line.c_str());
      break;
    }
  }
  sink.Destroy(false);
}
