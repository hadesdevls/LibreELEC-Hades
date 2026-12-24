// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Step the mixer with prepared stream buffers. No worker or wall clock chooses
// which packets are in the same mix, or how many frames the correction removes.
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAE.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEStream.h"
#include "cores/AudioEngine/Interfaces/AEResample.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>

#include <gtest/gtest.h>

namespace
{
using namespace ActiveAE;

constexpr int FRAMES = 96;
constexpr float FIRST = 0.125f;
constexpr float SECOND = 0.25f;

class Input final : public CActiveAEStream
{
public:
  Input(AEAudioFormat& format, unsigned int id, CActiveAE& engine)
    : CActiveAEStream(&format, id, &engine)
  {
    m_started = true;
    m_resampleMode = 0;
    m_syncState = CAESyncInfo::SYNC_OFF;
    m_fadingSamples = 0;
    // Supply packets at the output of the stream stages, with no player needing input.
    m_inputBuffers = std::make_unique<CActiveAEBufferPool>(format);
    m_processingBuffers =
        std::make_unique<CActiveAEStreamBuffers>(format, format, AE_QUALITY_MID);
  }

  bool Queue(CSampleBuffer* buffer, float value)
  {
    if (!buffer)
      return false;
    if (!m_prepared)
      m_prepared = m_processingBuffers->Create(10, false, false);
    if (!m_prepared)
      return false;
    auto& packet = *buffer->pkt;
    if (packet.max_nb_samples != FRAMES || !packet.data || !packet.data[0])
      return false;
    packet.nb_samples = FRAMES;
    for (int i = 0; i < packet.planes; ++i)
      std::fill_n(reinterpret_cast<float*>(packet.data[i]), FRAMES * 2 / packet.planes, value);
    m_processingBuffers->m_outputSamples.push_back(buffer);
    return true;
  }

  void Adjust(double ms)
  {
    m_pClock = std::make_unique<CActiveAEStreamClock>(nullptr);
    m_syncState = CAESyncInfo::SYNC_ADJUST;
    m_syncError.Flush(std::chrono::hours(1));
    m_syncError.Correction(ms);
    m_lastSyncError = ms;
  }

  void PauseFade()
  {
    m_fadeToPause = true;
    m_fadingTime = 1;
    m_fadingSamples = FRAMES / 2;
    m_fadingBase = 1.0f;
    m_fadingTarget = 0.0f;
  }

  void Park() { m_paused = true; }

  void Measure()
  {
    m_pClock = std::make_unique<CActiveAEStreamClock>(nullptr);
    m_syncState = CAESyncInfo::SYNC_MUTE;
    m_syncError.Flush(std::chrono::hours(1));
  }

  void Ready()
  {
    m_syncState = CAESyncInfo::SYNC_OFF;
    m_pClock.reset();
  }

  void Amplify()
  {
    m_amplify = 2.0f;
    m_limiter.SetAmplification(m_amplify);
  }

  void Fade()
  {
    m_fadingTime = 4;
    m_fadingSamples = 192;
    m_fadingBase = 1.0f;
    m_fadingTarget = 0.0f;
  }

  int FadeRemaining() const { return m_fadingSamples; }
  size_t Queued() const { return m_processingBuffers->m_outputSamples.size(); }
  const CSampleBuffer& NextBuffer() const { return *m_processingBuffers->m_outputSamples.front(); }

private:
  bool m_prepared{false};
};

class Mixer final : public CActiveAE
{
public:
  ~Mixer() override { m_streams.clear(); }

  bool Prepare(const AEAudioFormat& format, Input& first, Input& second)
  {
    m_settings = {};
    m_internalFormat = m_sinkFormat = format;
    m_targetBufferLevel = 0.2f;
    m_silenceBuffers = std::make_unique<CActiveAEBufferPool>(format);
    m_sinkBuffers =
        std::make_unique<CActiveAEBufferPoolResample>(format, format, AE_QUALITY_MID);
    m_streams = {&first, &second};
    return m_silenceBuffers->Create(10) && m_sinkBuffers->Create(10, false, false);
  }

  size_t Available() const { return m_silenceBuffers->m_freeSamples.size(); }

  CSampleBuffer* Step()
  {
    Actor::Message* msg = nullptr;
    if (!RunStages() || !m_sink.m_dataPort.ReceiveOutMessage(&msg))
      return nullptr;
    CSampleBuffer* out = nullptr;
    if (msg->signal == CSinkDataProtocol::SAMPLE && msg->data)
      std::memcpy(&out, msg->data, sizeof(out));
    msg->Release();
    return out;
  }
};

AEAudioFormat Stereo(AEDataFormat data)
{
  AEAudioFormat format{};
  format.m_dataFormat = data;
  format.m_sampleRate = 48000;
  format.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  format.m_frames = FRAMES;
  format.m_frameSize = 2 * sizeof(float);
  return format;
}

void ExpectSamples(const CSampleBuffer& buffer, int begin, int end, float value)
{
  const auto& packet = *buffer.pkt;
  ASSERT_EQ(FRAMES, packet.nb_samples);
  for (int p = 0; p < packet.planes; ++p)
  {
    const auto* samples = reinterpret_cast<const float*>(packet.data[p]);
    for (int i = begin * 2 / packet.planes; i < end * 2 / packet.planes; ++i)
      ASSERT_FLOAT_EQ(value, samples[i]);
  }
}
} // namespace

TEST(AudioMix, ShorterAfterSync)
{
  for (auto layout : {AE_FMT_FLOAT, AE_FMT_FLOATP})
  {
    for (int skip : {48, 96})
    {
      auto format = Stereo(layout);
      Mixer mixer;
      CActiveAEBufferPool pool(format);
      Input first(format, 1, mixer);
      Input second(format, 2, mixer);
      ASSERT_TRUE(pool.Create(10));
      ASSERT_TRUE(mixer.Prepare(format, first, second));
      ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
      ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), SECOND));
      second.Adjust(-skip / 48.0);
      second.Amplify();
      second.Fade();

      auto* out = mixer.Step();
      ASSERT_TRUE(out);
      EXPECT_EQ(192 - (FRAMES - skip), second.FadeRemaining());
      ExpectSamples(*out, FRAMES - skip, FRAMES, FIRST);
      out->Return();
    }
  }
}

TEST(AudioMix, LastFrameStillAmplified)
{
  auto format = Stereo(AE_FMT_FLOAT);
  Mixer mixer;
  CActiveAEBufferPool pool(format);
  Input first(format, 1, mixer);
  Input second(format, 2, mixer);
  ASSERT_TRUE(pool.Create(10));
  ASSERT_TRUE(mixer.Prepare(format, first, second));
  ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
  auto* tail = pool.GetFreeBuffer();
  ASSERT_TRUE(second.Queue(tail, SECOND));
  tail->pkt->nb_samples = 1;
  second.Amplify();

  auto* out = mixer.Step();
  ASSERT_TRUE(out);
  ExpectSamples(*out, 0, 1, FIRST + 2 * SECOND);
  out->Return();
}

TEST(AudioMix, DelayBehindAnotherStream)
{
  for (bool delayedFirst : {false, true})
  {
    auto format = Stereo(AE_FMT_FLOAT);
    Mixer mixer;
    CActiveAEBufferPool pool(format);
    Input first(format, 1, mixer);
    Input second(format, 2, mixer);
    ASSERT_TRUE(pool.Create(10));
    ASSERT_TRUE(mixer.Prepare(format, first, second));
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
    ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), SECOND));
    auto& delayed = delayedFirst ? first : second;
    delayed.Adjust(2.0);
    const size_t available = mixer.Available();
    ASSERT_GT(available, 0u);

    auto* out = mixer.Step();
    ASSERT_TRUE(out);
    EXPECT_EQ(1u, delayed.Queued());
    EXPECT_EQ(available - (delayedFirst ? 1 : 0), mixer.Available());
    ExpectSamples(*out, 0, FRAMES, delayedFirst ? SECOND : FIRST);
    out->Return();
    EXPECT_EQ(available, mixer.Available());
  }
}

// After a shorter first packet, the next mix must start on the exact
// remaining frame of the second input, without inserting a silent gap.
TEST(AudioMix, LongerSecondInputKeepsItsTimeAndSamples)
{
  for (auto layout : {AE_FMT_FLOAT, AE_FMT_FLOATP})
  {
    for (int skip : {1, 48, 95, 96})
    {
      for (bool gain : {false, true})
      {
        auto format = Stereo(layout);
        Mixer mixer;
        CActiveAEBufferPool pool(format);
        Input first(format, 1, mixer);
        Input second(format, 2, mixer);
        ASSERT_TRUE(pool.Create(10));
        ASSERT_TRUE(mixer.Prepare(format, first, second));
        if (gain)
          second.Amplify();
        const auto value = [](int frame, int speaker) {
          return static_cast<float>(frame + 1) / (speaker ? -1024.f : 1024.f);
        };
        int consumed = 0;
        for (int block = 0; block < 3; ++block)
        {
          auto* lead = pool.GetFreeBuffer();
          ASSERT_TRUE(first.Queue(lead, 0));
          lead->pkt->nb_samples = block == 0 ? FRAMES - skip : (block == 1 ? FRAMES : skip);
          if (block != 2)
          {
            auto* track = pool.GetFreeBuffer();
            ASSERT_TRUE(second.Queue(track, 0));
            track->timestamp = 1000 + block * 2.0 + 0.25;
            track->pkt_start_offset = 12;
            auto& pkt = *track->pkt;
            for (int i = 0; i < FRAMES; ++i)
              for (int ch = 0; ch < 2; ++ch)
                reinterpret_cast<float*>(pkt.data[ch % pkt.planes])[i * 2 / pkt.planes +
                                                                    ch / pkt.planes] =
                    value(block * FRAMES + i, ch);
          }
          auto* buf = mixer.Step();
          ASSERT_NE(nullptr, buf);
          const auto& packet = *buf->pkt;
          ASSERT_EQ(lead->pkt->nb_samples, packet.nb_samples);
          for (int i = 0; i < packet.nb_samples; ++i)
            for (int ch = 0; ch < 2; ++ch)
              ASSERT_FLOAT_EQ(value(consumed + i, ch) * (gain ? 2.f : 1.f),
                              reinterpret_cast<const float*>(
                                  packet.data[ch % packet.planes])[i * 2 / packet.planes +
                                                                  ch / packet.planes]);
          consumed += packet.nb_samples;
          buf->Return();
          ASSERT_EQ(block == 2 ? 0u : 1u, second.Queued());
          if (block != 2)
          {
            const auto& remaining = second.NextBuffer();
            ASSERT_TRUE(remaining.timestamp.has_value());
            EXPECT_NEAR(1000 + consumed / 48.0,
                        *remaining.timestamp - remaining.pkt_start_offset / 48.0, 1.e-9);
            EXPECT_EQ(skip, remaining.pkt->nb_samples);
          }
        }
        EXPECT_EQ(2 * FRAMES, consumed);
        EXPECT_EQ(pool.m_allSamples.size(), pool.m_freeSamples.size());
      }
    }
  }
}

TEST(AudioMix, SyncAndMixAdvanceTheSameSourceClock)
{
  for (auto layout : {AE_FMT_FLOAT, AE_FMT_FLOATP})
  {
    auto format = Stereo(layout);
    Mixer mixer;
    CActiveAEBufferPool pool(format);
    Input first(format, 1, mixer);
    Input second(format, 2, mixer);
    ASSERT_TRUE(pool.Create(10));
    ASSERT_TRUE(mixer.Prepare(format, first, second));
    auto* lead = pool.GetFreeBuffer();
    auto* track = pool.GetFreeBuffer();
    ASSERT_TRUE(first.Queue(lead, 0));
    ASSERT_TRUE(second.Queue(track, SECOND));
    lead->pkt->nb_samples = 24;
    second.Adjust(-1.0);
    track->timestamp = 0.25;
    track->pkt_start_offset = 12;
    auto* out = mixer.Step();
    ASSERT_NE(nullptr, out);
    ASSERT_EQ(24, out->pkt->nb_samples);
    out->Return();
    ASSERT_EQ(1u, second.Queued());
    const auto& tail = second.NextBuffer();
    EXPECT_EQ(24, tail.pkt->nb_samples);
    ASSERT_TRUE(tail.timestamp.has_value());
    EXPECT_NEAR(1.5, *tail.timestamp - tail.pkt_start_offset / 48.0, 1.e-9);
  }
}

TEST(AudioMix, ADiscontinuityStaysSeparateFromAFadingTail)
{
  for (auto layout : {AE_FMT_FLOAT, AE_FMT_FLOATP})
  {
    for (bool timed : {false, true})
    {
      auto format = Stereo(layout);
      Mixer mixer;
      CActiveAEBufferPool pool(format);
      Input first(format, 1, mixer);
      Input second(format, 2, mixer);
      ASSERT_TRUE(pool.Create(10));
      ASSERT_TRUE(mixer.Prepare(format, first, second));
      auto* lead = pool.GetFreeBuffer();
      auto* track = pool.GetFreeBuffer();
      auto* next = pool.GetFreeBuffer();
      ASSERT_TRUE(first.Queue(lead, 0));
      ASSERT_TRUE(second.Queue(track, SECOND));
      ASSERT_TRUE(second.Queue(next, -SECOND));
      lead->pkt->nb_samples = 48;
      if (timed)
        track->timestamp = 0.;
      next->timestamp = 900.;
      second.Fade();
      auto* out = mixer.Step();
      ASSERT_NE(nullptr, out);
      EXPECT_EQ(144, second.FadeRemaining());
      out->Return();
      EXPECT_EQ(2u, second.Queued());
      ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), 0));
      out = mixer.Step();
      ASSERT_NE(nullptr, out);
      EXPECT_EQ(96, second.FadeRemaining());
      ExpectSamples(*out, 48, 96, 0);
      out->Return();
      ASSERT_EQ(1u, second.Queued());
      EXPECT_EQ(next, &second.NextBuffer());
      EXPECT_EQ(FRAMES, next->pkt->nb_samples);
      EXPECT_EQ(900., next->timestamp);
      EXPECT_FALSE(track->mixTail);
    }
  }
}

TEST(AudioMix, ShortLeadStillUsesItsLimiter)
{
  for (auto layout : {AE_FMT_FLOAT, AE_FMT_FLOATP})
  {
    for (const int n : {1, 2})
    {
      auto format = Stereo(layout);
      Mixer mixer;
      CActiveAEBufferPool pool(format);
      Input first(format, 1, mixer);
      Input second(format, 2, mixer);
      ASSERT_TRUE(pool.Create(10));
      ASSERT_TRUE(mixer.Prepare(format, first, second));
      auto* lead = pool.GetFreeBuffer();
      ASSERT_TRUE(first.Queue(lead, FIRST));
      ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), 0.0f));
      lead->pkt->nb_samples = n;
      first.Amplify();

      auto* out = mixer.Step();
      ASSERT_TRUE(out);
      ASSERT_EQ(n, out->pkt->nb_samples);
      for (int p = 0; p < out->pkt->planes; ++p)
      {
        const auto* data = reinterpret_cast<const float*>(out->pkt->data[p]);
        for (int i = 0; i < 2 * n / out->pkt->planes; ++i)
          EXPECT_FLOAT_EQ(2 * FIRST, data[i]) << "Lead length " << n;
      }
      out->Return();
    }
  }
}

// Sync can mute a stream while the first input supplies only part of a
// period. The unplayed part must still be available when sync completes.
TEST(AudioMix, SyncMuteStopsAtTheEndOfThisMix)
{
  for (auto layout : {AE_FMT_FLOAT, AE_FMT_FLOATP})
  {
    for (int split : {1, 48, 95})
    {
      auto format = Stereo(layout);
      Mixer mixer;
      CActiveAEBufferPool pool(format);
      Input first(format, 1, mixer);
      Input second(format, 2, mixer);
      ASSERT_TRUE(pool.Create(10));
      ASSERT_TRUE(mixer.Prepare(format, first, second));
      auto* lead = pool.GetFreeBuffer();
      ASSERT_TRUE(first.Queue(lead, FIRST));
      lead->pkt->nb_samples = split;
      ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), SECOND));
      second.Measure();
      auto* out = mixer.Step();
      ASSERT_TRUE(out);
      ASSERT_EQ(split, out->pkt->nb_samples);
      for (int p = 0; p < out->pkt->planes; ++p)
      {
        const auto* samples = reinterpret_cast<const float*>(out->pkt->data[p]);
        for (int i = 0; i < split * 2 / out->pkt->planes; ++i)
          ASSERT_FLOAT_EQ(FIRST, samples[i]);
      }
      out->Return();
      ASSERT_EQ(1u, second.Queued());
      ASSERT_EQ(FRAMES - split, second.NextBuffer().pkt->nb_samples);
      second.Ready();
      ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
      ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), 0.0f));
      out = mixer.Step();
      ASSERT_TRUE(out);
      ExpectSamples(*out, 0, FRAMES - split, FIRST + SECOND);
      ExpectSamples(*out, FRAMES - split, FRAMES, FIRST);
      out->Return();
    }
  }
}

TEST(AudioMix, SyncMuteLeavesTheFramesKeptForResume)
{
  for (auto layout : {AE_FMT_FLOAT, AE_FMT_FLOATP})
  {
    auto format = Stereo(layout);
    Mixer mixer;
    CActiveAEBufferPool pool(format);
    Input first(format, 1, mixer);
    Input second(format, 2, mixer);
    ASSERT_TRUE(pool.Create(10));
    ASSERT_TRUE(mixer.Prepare(format, first, second));
    second.Park();
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
    first.Measure();
    first.PauseFade();
    auto* out = mixer.Step();
    ASSERT_TRUE(out);
    ASSERT_EQ(FRAMES / 2, out->pkt->nb_samples);
    ASSERT_EQ(1u, first.Queued());
    const auto& kept = *first.NextBuffer().pkt;
    ASSERT_EQ(FRAMES / 2, kept.nb_samples);
    for (int p = 0; p < kept.planes; ++p)
    {
      const auto* now = reinterpret_cast<const float*>(out->pkt->data[p]);
      const auto* later = reinterpret_cast<const float*>(kept.data[p]);
      for (int i = 0; i < FRAMES / kept.planes; ++i)
      {
        ASSERT_FLOAT_EQ(0.0f, now[i]);
        ASSERT_FLOAT_EQ(FIRST, later[i]);
      }
    }
    out->Return();
  }
}
