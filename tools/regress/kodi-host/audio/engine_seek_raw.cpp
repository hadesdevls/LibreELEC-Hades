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
// pause bursts up to its first frame, as with the device not kept alive.
#include "engine.h"

#include <algorithm>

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
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
  }

  // gives the stream packets of `fill` from pts on, for ms, or (ms < 0) until it holds three quarters of its cache;
  // returns the pts after the last one
  double Feed(const Format& f, uint8_t fill, double pts, double ms)
  {
    std::vector<uint8_t> packet(f.size, fill);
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
    }
    return pts;
  }

  void SeekAndCheck(const Format& f)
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
    clock.Set(pts - m_stream->GetDelay() * 1000, true);
    m_stream->Resume();
    pts = Feed(f, 0x55, pts, 1000);

    // the seek
    const double seekAt = NowMs();
    clock.Run(false);
    m_stream->Flush();
    m_stream->Pause();
    pts = Feed(f, 0x66, 60000, -1);
    clock.Set(pts - m_stream->GetDelay() * 1000, true);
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
    // stream streams again), nothing but pause bursts, and pause bursts right before the frame
    double zerosMs = 0, zerosAfterBurstsMs = 0, burstsMs = 0;
    for (size_t i = 0; i < firstNew; ++i)
    {
      if (pieces[i].playsAt + pieces[i].ms <= oldEnd)
        continue;
      const Kind k = KindOf(pieces[i]);
      if (k == Kind::PAUSE)
        burstsMs += pieces[i].ms;
      else if (k == Kind::ZEROS)
      {
        zerosMs += pieces[i].ms;
        if (burstsMs > 0)
          zerosAfterBurstsMs += pieces[i].ms;
      }
    }
    printf("SEEKRAW %s: from the sound before the seek to the sound after it, %.1f ms of zeros and "
           "%.1f ms of pause "
           "bursts (zeros after the first pause burst %.1f ms); the new place is heard %.1f ms "
           "after the seek\n",
           f.name, zerosMs, burstsMs, zerosAfterBurstsMs, pieces[firstNew].playsAt - seekAt);
    EXPECT_GT(burstsMs, 0.0) << "no pause burst before the sound of the new place";
    EXPECT_EQ(0.0, zerosAfterBurstsMs) << "zeros after the pause bursts of the stream";
    ASSERT_GT(firstNew, 0u);
    EXPECT_EQ(Kind::PAUSE, KindOf(pieces[firstNew - 1]))
        << "the frame of the new place comes after zeros";
    m_stream.reset();
  }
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

// and not kept alive (it was right there before)
TEST_F(SeekRaw, PauseBurstsBeforeTheNewPlaceWithTheDeviceNotKeptAlive)
{
  Use(0);
  SeekAndCheck(FORMATS[3]);
}

// The start of a passthrough stream on an output that was stopped (the first stream of the engine), started as the
// player does it: before its first frame the receiver gets the sink's silence and the packets that the sync turns into
// pauses while it measures. As Kodi has it, zeros: nothing was packed yet on that output. With the receiver woken
// (audiooutput.hadeswakereceiver, off by default), pause bursts of the format in their place, and the first frame no
// later.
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
  };
  Before StartOf(const Format& f)
  {
    Before b;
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

    const double pts = Feed(f, 0x55, 10000, -1);
    clock.Set(pts - m_stream->GetDelay() * 1000, true);
    const double startedAt = NowMs();
    m_stream->Resume();
    Feed(f, 0x55, pts, 800);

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
           "bursts (the frame at %.1f ms); with the receiver woken %.1f ms of zeros and %.1f ms of pause bursts (the "
           "frame at %.1f ms)\n",
           f.name, kodi.zerosMs, kodi.burstsMs, kodi.firstMs, woken.zerosMs, woken.burstsMs, woken.firstMs);
    // as Kodi has it: zeros only
    EXPECT_GT(kodi.zerosMs, 0.0);
    EXPECT_EQ(0.0, kodi.burstsMs);
    // woken: pause bursts and no zeros, right up to the frame, which comes no later
    EXPECT_EQ(0.0, woken.zerosMs) << "zeros before the first frame with the receiver woken";
    EXPECT_GT(woken.burstsMs, 0.0);
    EXPECT_EQ(Kind::PAUSE, woken.last) << "the first frame comes after zeros";
    EXPECT_GE(woken.firstMs, 0.0);
    EXPECT_LT(woken.firstMs, kodi.firstMs + 50) << "the first frame comes later with the receiver woken";
  }
}
