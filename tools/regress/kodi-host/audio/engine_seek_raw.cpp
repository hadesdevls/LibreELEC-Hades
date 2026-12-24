// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// What a receiver gets after a seek of a passthrough stream, started and seeked as the player
// does it (the stream made paused, fed to three quarters of its cache, the clock started at the pts after the last
// packet less the delay that the stream tells; a seek stops the clock, flushes and pauses the stream, and starts it
// again as at a start). While the sync measures the stream again, its first packets go out as pauses. With the device
// kept alive (Kodi's default, a minute) the sink sends zeros while nothing streams, and Kodi then sent those pauses as
// zeros too, until the first frame (the packer read "nothing packed yet" off the first byte of its last pause, and
// re-used a pause of the same length whatever it was asked for): half a second of zeros, which a receiver takes for
// the end of the stream, right before the sound of the new place. Once the stream streams again, the receiver gets
// pause bursts up to its first frame, as with the device not kept alive. And while the stream waits for its new
// place (the demuxer's time, the stream paused after its flush) the silence goes out as pause bursts too
// (PLACEWAIT): from the sound before the seek to the sound after it, nothing but pause bursts.
#include "engine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
struct Format
{
  const char* name;
  CAEStreamInfo::DataType type;
  int channels;
  size_t size; // bytes of a packet
  double ms; // its time
};
const Format FORMATS[] = {{"AC-3", CAEStreamInfo::STREAM_TYPE_AC3, 2, 2560, 32},
                          {"E-AC-3", CAEStreamInfo::STREAM_TYPE_EAC3, 2, 1792, 32},
                          {"DTS", CAEStreamInfo::STREAM_TYPE_DTS_512, 2, 2012, 512 / 48.0},
                          {"TrueHD", CAEStreamInfo::STREAM_TYPE_TRUEHD, 8, 61440, 20}};
// how far off the clock the first frame of a start may play (as a landed stream in engine_sync_raw.cpp, whose
// starts land at their time)
constexpr double ON_TIME_MS = 5.0;

enum class Kind
{
  ZEROS,
  PAUSE,
  OLD,
  NEW,
  OTHER
};
// what a piece the device was given is: a burst of the stream before the seek (its packets are 0x55) or after it
// (0x66), pause bursts, or zeros
Kind KindOf(const Piece& p)
{
  for (size_t i = 0; i + 10 <= p.data.size(); i += 2)
    if (p.data[i] == 0x72 && p.data[i + 1] == 0xF8 && p.data[i + 2] == 0x1F &&
        p.data[i + 3] == 0x4E)
    {
      if ((p.data[i + 4] & 0x1F) == 3)
        return Kind::PAUSE;
      return p.data[i + 8] == 0x66 ? Kind::NEW : p.data[i + 8] == 0x55 ? Kind::OLD : Kind::OTHER;
    }
  return std::all_of(p.data.begin(), p.data.end(), [](uint8_t b) { return b == 0; }) ? Kind::ZEROS
                                                                                     : Kind::OTHER;
}
} // namespace

struct SeekRaw : EngineTest
{
  SeekRaw() { m_hdmi = true; }
  void Use(int keepAliveMinutes)
  {
    TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, keepAliveMinutes);
    SetUp();
    m_keepAlive = keepAliveMinutes;
  }
  int m_keepAlive = 0;
  void TearDown() override
  {
    EngineTest::TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
  }

  // gives the stream packets of `fill` from pts on, for ms, or (ms < 0) until it holds three quarters of its cache;
  // returns the pts after the last one. Each packet carries its number (m_next on) after its first two bytes of
  // payload.
  double Feed(const Format& f, uint8_t fill, double pts, double ms)
  {
    std::vector<uint8_t> packet(f.size, fill);
    // (each byte of the number twice: the payload goes out in 16-bit words of the other byte order; a MAT frame
    // of TrueHD comes with the room for the header of its burst, 8 bytes)
    const size_t at = f.type == CAEStreamInfo::STREAM_TYPE_TRUEHD ? 8 : 0;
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
      for (int b = 0; b < 3; ++b)
        packet[at + 2 + 2 * b] = packet[at + 3 + 2 * b] = static_cast<uint8_t>(m_next >> (8 * b));
      const uint8_t* planes[1] = {packet.data()};
      IAEStream::ExtData ext;
      ext.pts = pts;
      unsigned done = 0;
      while (done < f.size && NowMs() < end + 1000)
      {
        done += m_stream->AddData(planes, done, static_cast<unsigned>(f.size - done),
                                  done ? nullptr : &ext);
        if (done < f.size)
          std::this_thread::sleep_for(1ms);
      }
      pts += f.ms;
      ++m_next;
    }
    return pts;
  }

  // (refillMs: the demuxer's time to the new place, while the stream waits paused)
  void SeekAndCheck(const Format& f, double refillMs = 0)
  {
    SCOPED_TRACE(f.name);
    FakeClock clock;
    clock.Set(10000, false);
    AEAudioFormat format;
    format.m_dataFormat = AE_FMT_RAW;
    format.m_sampleRate = 48000;
    for (int i = 0; i < f.channels; ++i)
      format.m_channelLayout += AE_CH_RAW;
    format.m_streamInfo.m_type = f.type;
    format.m_streamInfo.m_sampleRate = 48000;
    format.m_streamInfo.m_channels = f.channels;
    format.m_streamInfo.m_repeat = 1;
    m_stream = m_ae->MakeStream(format, AESTREAM_PAUSED, &clock);
    ASSERT_TRUE(m_stream);

    // the start, as the player makes it, and a second of sound
    double pts = Feed(f, 0x55, 10000, -1);
    clock.Set(pts - StartDelay(m_stream.get()) * 1000, true);
    m_stream->Resume();
    pts = Feed(f, 0x55, pts, 1000);

    // the seek
    Device& d = Device::Get();
    int flushes;
    {
      std::lock_guard<std::mutex> l(d.lock);
      flushes = d.flushes;
    }
    const double seekAt = NowMs();
    clock.Run(false);
    m_stream->Flush();
    m_stream->Pause();
    // With the device kept alive, the demuxer takes at least as long as the sink takes to write once after the
    // flush (a period, 50 ms here; a seek of the demuxer takes longer), so that what the sink sends while the
    // stream waits is in what the receiver gets whatever the load of the host. Fed at once, on a loaded host the
    // sink had written nothing before the new place came: no pause burst between the two places, the new one
    // right after the old one, as it may be.
    if (m_keepAlive > 0)
    {
      bool wrote = false;
      for (const double end = NowMs() + 2000; !wrote && NowMs() < end;)
      {
        {
          std::lock_guard<std::mutex> l(d.lock);
          wrote = d.flushes > flushes &&
                  std::any_of(d.pieces.begin(), d.pieces.end(),
                              [&](const Piece& p) { return p.writtenAt >= d.flushedAt; });
        }
        if (!wrote)
          std::this_thread::sleep_for(1ms);
      }
      ASSERT_TRUE(wrote) << "the sink wrote nothing after the seek, with the device kept alive";
    }
    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(refillMs));
    const uint32_t firstOfPlace = m_next;
    pts = Feed(f, 0x66, 60000, -1);
    clock.Set(pts - StartDelay(m_stream.get()) * 1000, true);
    m_stream->Resume();
    Feed(f, 0x66, pts, 1200);

    auto pieces = Device::Get().Pieces();
    std::sort(pieces.begin(), pieces.end(),
              [](const Piece& a, const Piece& b) { return a.playsAt < b.playsAt; });
    double oldEnd = -1;
    size_t firstNew = pieces.size();
    for (size_t i = 0; i < pieces.size(); ++i)
    {
      const Kind k = KindOf(pieces[i]);
      if (k == Kind::OLD)
        oldEnd = pieces[i].playsAt + pieces[i].ms;
      else if (k == Kind::NEW)
      {
        firstNew = i;
        break;
      }
      EXPECT_NE(Kind::OTHER, k) << "a piece that is neither a burst, pause bursts nor zeros";
    }
    ASSERT_GT(oldEnd, seekAt - 1000) << "the stream was not heard before the seek";
    ASSERT_LT(firstNew, pieces.size()) << "the stream was not heard after the seek";
    EXPECT_LT(pieces[firstNew].playsAt - seekAt, 1500) << "the new place is heard too late";

    // from the end of the sound before the seek to the first frame after it: once there are pause bursts (the
    // stream streams again), nothing but pause bursts, and pause bursts right before the frame. A pause shorter
    // than one repetition period of IEC 61937 goes out as that many frames of zeros, which the standard allows
    // between bursts (CAEPackIEC61937::PackPause()): no gap that a receiver takes for the end of the stream, and
    // counted apart (seen once in 12 runs on the simulated device: 2 frames of TrueHD, 10 us, right before the
    // first frame of the new place).
    const size_t period = f.type == CAEStreamInfo::STREAM_TYPE_TRUEHD || f.type == CAEStreamInfo::STREAM_TYPE_EAC3 ? 4 : 3;
    const auto isBurst = [&](size_t i)
    {
      const Kind k = KindOf(pieces[i]);
      return k == Kind::PAUSE || k == Kind::OLD || k == Kind::NEW;
    };
    const auto isStuffing = [&](size_t i)
    {
      return KindOf(pieces[i]) == Kind::ZEROS && pieces[i].frameSize > 0 &&
             pieces[i].data.size() / pieces[i].frameSize < period && i > 0 && i + 1 < pieces.size() &&
             isBurst(i - 1) && isBurst(i + 1);
    };
    double zerosMs = 0, zerosAfterBurstsMs = 0, burstsMs = 0, stuffingMs = 0;
    for (size_t i = 0; i < firstNew; ++i)
    {
      if (pieces[i].playsAt + pieces[i].ms <= oldEnd)
        continue;
      const Kind k = KindOf(pieces[i]);
      if (k == Kind::PAUSE)
        burstsMs += pieces[i].ms;
      else if (isStuffing(i))
        stuffingMs += pieces[i].ms;
      else if (k == Kind::ZEROS)
      {
        zerosMs += pieces[i].ms;
        if (burstsMs > 0)
          zerosAfterBurstsMs += pieces[i].ms;
      }
    }
    // the first packet heard at the new place, by its number, and where it plays against the clock (set at the
    // resume): printed (engine_sync_raw.cpp checks where a seek lands)
    uint32_t firstHeard = UINT32_MAX;
    double firstErrMs = 0;
    const Piece& p = pieces[firstNew];
    for (size_t i = 0; i + 16 <= p.data.size() && firstHeard == UINT32_MAX; i += 2)
      if (p.data[i] == 0x72 && p.data[i + 1] == 0xF8 && p.data[i + 2] == 0x1F && p.data[i + 3] == 0x4E &&
          (p.data[i + 4] & 0x1F) != 3 && p.data[i + 8] == 0x66 && p.data[i + 9] == 0x66)
      {
        firstHeard = (p.data[i + 10] | p.data[i + 12] << 8 | p.data[i + 14] << 16) - firstOfPlace;
        firstErrMs = 60000 + firstHeard * f.ms -
                     clock.At(p.playsAt + static_cast<double>(i / p.frameSize) * 1000 / p.rate);
      }
    printf("SEEKRAW %s, the demuxer %.0f ms: from the sound before the seek to the sound after it, %.1f ms of "
           "zeros and %.1f ms of pause bursts (zeros after the first pause burst %.1f ms); the new place is heard "
           "%.1f ms after the seek, from its packet %u, %+.2f ms against the clock\n",
           f.name, refillMs, zerosMs, burstsMs, zerosAfterBurstsMs, pieces[firstNew].playsAt - seekAt, firstHeard,
           firstErrMs);
    if (stuffingMs > 0)
      printf("SEEKRAW %s: %.4f ms of zeros shorter than a period of IEC 61937 between bursts\n", f.name, stuffingMs);
    EXPECT_GT(burstsMs, 0.0) << "no pause burst before the sound of the new place";
    EXPECT_EQ(0.0, zerosMs) << "zeros between the sound before the seek and the sound after it";
    EXPECT_EQ(0.0, zerosAfterBurstsMs) << "zeros after the pause bursts of the stream";
    ASSERT_GT(firstNew, 0u);
    size_t before = firstNew - 1;
    while (before > 0 && isStuffing(before))
      --before;
    EXPECT_EQ(Kind::PAUSE, KindOf(pieces[before])) << "the frame of the new place comes after zeros";
    m_stream.reset();
  }

  uint32_t m_next = 0; // the number of the next packet Feed() gives
};

// the device kept alive, as Kodi has it by default
TEST_F(SeekRaw, PauseBurstsBeforeTheNewPlaceWithTheDeviceKeptAlive)
{
  for (const Format& f : FORMATS)
  {
    Use(1);
    SeekAndCheck(f);
  }
}

// the device kept alive, and the demuxer 300 ms to the new place (longer than the device holds): the sink feeds it
// silence while the stream waits, and that silence goes out as pause bursts, as at a pause that kept its packets
TEST_F(SeekRaw, PauseBurstsWhileTheStreamWaitsForItsNewPlace)
{
  for (const Format& f : FORMATS)
  {
    Use(1);
    SeekAndCheck(f, 300);
  }
}

// and not kept alive (it was right there before)
TEST_F(SeekRaw, PauseBurstsBeforeTheNewPlaceWithTheDeviceNotKeptAlive)
{
  Use(0);
  SeekAndCheck(FORMATS[3]);
}

// A join of a Blu-ray with a cut (connection condition 1), the next stream of the input, or another track chosen by
// the user: the player closes the stream of its audio as CVideoPlayerAudio does (played out, or flushed where it is not
// in sync), frees it, and makes one of the same format once it has its first frame. Freed as not the end
// (CloseStreamForNext(), CAudioSinkAE::Destroy(false)), the output stays as it is in between, also once the device
// played out what it held: opened again for the sound of the interface (PCM 2.0) and then for the bursts once more, a
// receiver locks on twice and loses the start of the next stream. Freed as the end (the playback is over,
// Destroy(true)), the output goes back to the interface once the device played out what it held, as Kodi has it.
struct JoinRaw : SeekRaw
{
  struct Seen
  {
    int opens = 0; // the output opened again between the two streams
    int pcmOpens = 0; // of them, for PCM
    int pcmPieces = 0; // PCM the device was given after the close
    double heard = -1; // when the next stream sounded, after the close (ms)
  };
  Seen Join(const Format& f, bool drained, bool end, int gapMs)
  {
    SCOPED_TRACE(f.name);
    SCOPED_TRACE(drained ? "played out" : "flushed");
    Seen seen;
    FakeClock clock;
    clock.Set(10000, false);
    AEAudioFormat format;
    format.m_dataFormat = AE_FMT_RAW;
    format.m_sampleRate = 48000;
    for (int i = 0; i < f.channels; ++i)
      format.m_channelLayout += AE_CH_RAW;
    format.m_streamInfo.m_type = f.type;
    format.m_streamInfo.m_sampleRate = 48000;
    format.m_streamInfo.m_channels = f.channels;
    format.m_streamInfo.m_repeat = 1;
    m_stream = m_ae->MakeStream(format, AESTREAM_PAUSED, &clock);
    EXPECT_TRUE(m_stream);
    if (!m_stream)
      return seen;
    double pts = Feed(f, 0x55, 10000, -1);
    clock.Set(pts - StartDelay(m_stream.get()) * 1000, true);
    m_stream->Resume();
    Feed(f, 0x55, pts, 400);
    Device& d = Device::Get();
    int opens;
    size_t rawOpens;
    {
      std::lock_guard<std::mutex> l(d.lock);
      opens = d.opens;
      rawOpens = d.rawOpens.size();
    }
    // the stream ends
    if (drained)
      m_stream->Drain(true);
    else
      m_stream->Flush();
    m_stream.get_deleter().setFinish(end);
    m_stream.reset();
    const double closedAt = NowMs();
    std::this_thread::sleep_for(std::chrono::milliseconds(gapMs));
    // the next one
    m_stream = m_ae->MakeStream(format, AESTREAM_PAUSED, &clock);
    EXPECT_TRUE(m_stream);
    if (!m_stream)
      return seen;
    m_next = 0;
    clock.Run(false);
    pts = Feed(f, 0x66, 60000, -1);
    clock.Set(pts - StartDelay(m_stream.get()) * 1000, true);
    m_stream->Resume();
    Feed(f, 0x66, pts, 300);
    {
      std::lock_guard<std::mutex> l(d.lock);
      seen.opens = d.opens - opens;
      for (size_t i = rawOpens; i < d.rawOpens.size(); ++i)
        seen.pcmOpens += !d.rawOpens[i];
    }
    for (const Piece& p : d.Pieces())
    {
      if (p.writtenAt >= closedAt && !p.raw)
        ++seen.pcmPieces;
      if (KindOf(p) == Kind::NEW && (seen.heard < 0 || p.playsAt - closedAt < seen.heard))
        seen.heard = p.playsAt - closedAt;
    }
    printf("JOINRAW %s, %s, freed as %s, the next stream %d ms later: the output opened %d times in between (%d "
           "for PCM), %d pieces of PCM; the next stream heard %.1f ms after the close\n",
           f.name, drained ? "played out" : "flushed", end ? "the end" : "not the end", gapMs, seen.opens,
           seen.pcmOpens, seen.pcmPieces, seen.heard);
    m_stream.reset();
    return seen;
  }
};

// (700 ms: longer than what the device holds, 200 ms, so that the output would have gone back to the interface had
// the stream been freed as the end)
TEST_F(JoinRaw, TheOutputStaysForTheNextStream)
{
  for (const Format& f : FORMATS)
    for (bool drained : {true, false})
    {
      SCOPED_TRACE(f.name);
      SCOPED_TRACE(drained ? "played out" : "flushed");
      Use(1);
      const Seen seen = Join(f, drained, false, 700);
      EXPECT_EQ(0, seen.opens) << "the output was opened again between the two streams";
      EXPECT_EQ(0, seen.pcmPieces) << "the output played PCM between the two streams";
      EXPECT_GE(seen.heard, 0.0) << "the next stream was not heard";
    }
}

TEST_F(JoinRaw, TheOutputGoesBackToTheInterfaceAtTheEnd)
{
  Use(1);
  const Seen seen = Join(FORMATS[0], false, true, 700);
  EXPECT_GE(seen.pcmOpens, 1) << "the output did not go back to the sound of the interface";
  EXPECT_GE(seen.heard, 0.0) << "the next stream was not heard";
}

// The start of a passthrough stream on an output that was stopped (the first stream of the engine), started as the
// player does it: before its first frame the receiver gets what the sink sends while the stream waits for its time.
// As Kodi has it, zeros: nothing was packed yet on that output. With the receiver woken
// (audiooutput.hadeswakereceiver, off by default), pause bursts of the format in their place. Either way the first
// frame heard is the first packet the player gave, at its time against the clock.
//
// The clock is set once the output has filled the device with its silence, right after the sink started its next
// write of it: a period of the stream before the one after. A write of silence that starts between the clock's start
// and the engine's measure of the first packet (CActiveAE::StartError()) goes out before that packet and is in no
// delay that the player read: the packet is late by it, and the engine rightly leaves it out, the receiver woken or
// not. Set in the middle of the first fill (seen in the whole run of the audio tests with AddressSanitizer, DTS with
// the receiver woken: the clock 0.1 ms before the sink's 14th write of silence, one every 0.16 ms), the start lost its
// first packet, 10.67 ms; alone, the test had filled the device 5 to 8 ms before the clock, and passed. What the test
// checks, what goes out before the frame and that waking the receiver does not move it, does not depend on that.
struct StartRaw : SeekRaw
{
  void Wake(bool on)
  {
    TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESWAKERECEIVER, on);
    SetUp();
  }
  void TearDown() override
  {
    SeekRaw::TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESWAKERECEIVER, false);
  }

  struct Before
  {
    double zerosMs = 0;
    double burstsMs = 0;
    double firstMs = -1; // when the first frame plays, from the clock's start
    Kind last = Kind::OTHER; // what plays right before it
    uint32_t firstPacket = UINT32_MAX; // its number
    double firstErrMs = 1e300; // where it plays against the clock (positive: the sound ahead)
    std::vector<std::string> log; // what the engine said of the start
    std::string writes; // what the device took from 1 ms before the resume to the first frame
  };

  // waits until the output has filled the device with its silence (the sink's next write waits for room) and the sink
  // has just started its next write of it (the delay that the stream tells goes up by a period of the stream): true
  // then, false if not within 2 s
  bool AfterASinkWrite(const Format& f)
  {
    Device& d = Device::Get();
    const double end = NowMs() + 2000;
    for (bool full = false; !full;)
    {
      {
        std::lock_guard<std::mutex> l(d.lock);
        full = d.endsAt - NowMs() > d.bufferMs - f.ms;
      }
      if (!full && NowMs() > end)
        return false;
      if (!full)
        std::this_thread::sleep_for(100us);
    }
    for (double last = m_stream->GetDelay() * 1000; NowMs() < end;)
    {
      std::this_thread::sleep_for(100us);
      const double now = m_stream->GetDelay() * 1000;
      if (now > last + f.ms / 2)
        return true;
      last = now;
    }
    return false;
  }
  Before StartOf(const Format& f)
  {
    Before b;
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      TestLog().clear();
    }
    FakeClock clock;
    clock.Set(10000, false);
    AEAudioFormat format;
    format.m_dataFormat = AE_FMT_RAW;
    format.m_sampleRate = 48000;
    for (int i = 0; i < f.channels; ++i)
      format.m_channelLayout += AE_CH_RAW;
    format.m_streamInfo.m_type = f.type;
    format.m_streamInfo.m_sampleRate = 48000;
    format.m_streamInfo.m_channels = f.channels;
    format.m_streamInfo.m_repeat = 1;
    m_stream = m_ae->MakeStream(format, AESTREAM_PAUSED, &clock);
    EXPECT_TRUE(m_stream);
    if (!m_stream)
      return b;

    m_next = 0;
    const double pts = Feed(f, 0x55, 10000, -1);
    const bool settled = AfterASinkWrite(f);
    EXPECT_TRUE(settled) << "the output did not fill the device with its silence, or wrote no more of it";
    if (!settled)
    {
      m_stream.reset();
      return b;
    }
    clock.Set(pts - StartDelay(m_stream.get()) * 1000, true);
    const double startedAt = NowMs();
    m_stream->Resume();
    Feed(f, 0x55, pts, 800);
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      for (auto& [level, line] : TestLog())
        if (line.find("SyncStream") != std::string::npos)
          b.log.push_back(line);
    }

    auto pieces = Device::Get().Pieces();
    std::sort(pieces.begin(), pieces.end(),
              [](const Piece& a, const Piece& c) { return a.playsAt < c.playsAt; });
    size_t first = pieces.size();
    for (size_t i = 0; i < pieces.size(); ++i)
    {
      const Kind k = KindOf(pieces[i]);
      if (k == Kind::OLD)
      {
        first = i;
        break;
      }
      EXPECT_NE(Kind::OTHER, k) << "a piece that is neither a burst, pause bursts nor zeros";
      if (k == Kind::PAUSE)
        b.burstsMs += pieces[i].ms;
      else if (k == Kind::ZEROS)
        b.zerosMs += pieces[i].ms;
    }
    EXPECT_LT(first, pieces.size()) << "the stream was not heard";
    if (first < pieces.size())
    {
      b.firstMs = pieces[first].playsAt - startedAt;
      if (first > 0)
        b.last = KindOf(pieces[first - 1]);
    }
    static const char* const KINDS[] = {"zeros", "pause", "frame", "frame", "other"};
    for (size_t i = 0; i < pieces.size() && i <= first; ++i)
      if (pieces[i].writtenAt >= startedAt - 1)
      {
        char one[48];
        snprintf(one, sizeof(one), " %s %+.3f", KINDS[static_cast<int>(KindOf(pieces[i]))],
                 pieces[i].writtenAt - startedAt);
        b.writes += one;
      }
    // the first packet heard, by its number, and where its burst plays against the clock (set once, before the
    // resume)
    for (const Piece& p : pieces)
    {
      for (size_t i = 0; i + 16 <= p.data.size() && b.firstPacket == UINT32_MAX; i += 2)
        if (p.data[i] == 0x72 && p.data[i + 1] == 0xF8 && p.data[i + 2] == 0x1F && p.data[i + 3] == 0x4E &&
            (p.data[i + 4] & 0x1F) != 3 && p.data[i + 8] == 0x55 && p.data[i + 9] == 0x55)
        {
          b.firstPacket = p.data[i + 10] | p.data[i + 12] << 8 | p.data[i + 14] << 16;
          const double at = p.playsAt + static_cast<double>(i / p.frameSize) * 1000 / p.rate;
          b.firstErrMs = 10000 + b.firstPacket * f.ms - clock.At(at);
        }
      if (b.firstPacket != UINT32_MAX)
        break;
    }
    m_stream.reset();
    return b;
  }
};

TEST_F(StartRaw, PauseBurstsBeforeTheFirstFrameWithTheReceiverWoken)
{
  for (const Format& f : FORMATS)
  {
    SCOPED_TRACE(f.name);
    Wake(false);
    const Before kodi = StartOf(f);
    Wake(true);
    const Before woken = StartOf(f);
    printf("STARTRAW %s: before the first frame on a stopped output, as Kodi %.1f ms of zeros and %.1f ms of pause "
           "bursts (the frame, packet %u, %.1f ms after the resume, %+.2f ms against the clock); with the receiver "
           "woken %.1f ms of zeros and %.1f ms of pause bursts (packet %u, %.1f ms after the resume, %+.2f ms "
           "against the clock)\n",
           f.name, kodi.zerosMs, kodi.burstsMs, kodi.firstPacket, kodi.firstMs, kodi.firstErrMs, woken.zerosMs,
           woken.burstsMs, woken.firstPacket, woken.firstMs, woken.firstErrMs);
    // as Kodi has it: zeros only
    EXPECT_GT(kodi.zerosMs, 0.0);
    EXPECT_EQ(0.0, kodi.burstsMs);
    // woken: pause bursts and no zeros, right up to the frame, which comes no later
    EXPECT_EQ(0.0, woken.zerosMs) << "zeros before the first frame with the receiver woken";
    EXPECT_GT(woken.burstsMs, 0.0);
    EXPECT_EQ(Kind::PAUSE, woken.last) << "the first frame comes after zeros";
    EXPECT_GE(woken.firstMs, 0.0);
    // and either way the first frame is the first packet the player gave, at its time against the clock: waking
    // the receiver changes what goes out before it, not when it plays. (How long after the resume that is depends
    // on how much silence the device holds when the first packet comes, which the load of the machine moves: the
    // clock was set from that delay, so it is the measure.)
    for (const Before* b : {&kodi, &woken})
    {
      const char* which = b == &kodi ? "as Kodi has it" : "with the receiver woken";
      EXPECT_EQ(0u, b->firstPacket) << which << ": the beginning of the stream was not heard";
      // (where it was not, what the engine said of the start: whether it left packets out as late)
      if (b->firstPacket != 0u)
      {
        for (const std::string& line : b->log)
          printf("STARTRAW %s, %s: %s\n", f.name, which, line.c_str());
        printf("STARTRAW %s, %s: what the device took from 1 ms before the resume to the first frame (ms from the "
               "resume):%s\n",
               f.name, which, b->writes.c_str());
      }
      EXPECT_LT(std::fabs(b->firstErrMs), ON_TIME_MS) << which << ": the first frame is off its time";
    }
  }
}
