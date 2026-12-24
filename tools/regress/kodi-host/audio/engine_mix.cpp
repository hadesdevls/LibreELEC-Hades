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
    if (!buffer || !m_processingBuffers->Create(10, false, false))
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
