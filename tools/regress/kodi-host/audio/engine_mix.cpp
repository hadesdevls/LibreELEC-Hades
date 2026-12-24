// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Step the mixer with prepared stream buffers. No worker or wall clock chooses
// which packets are in the same mix, or how many frames the correction removes.
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAE.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAESound.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEStream.h"
#include "cores/AudioEngine/Interfaces/AEResample.h"
#include "settings/HadesPcmEditor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <thread>
#include <utility>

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

  void Synced()
  {
    m_pClock = std::make_unique<CActiveAEStreamClock>(nullptr);
    m_syncState = CAESyncInfo::SYNC_INSYNC;
    m_syncError.Flush(std::chrono::seconds(1));
    m_rawClockRead = AE::PTPAUSE::ClockRead{std::chrono::steady_clock::now(), 0};
  }

  bool Held() const { return m_rawHold && m_rawHold->pcm; }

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

  // As when the user applies the filters of a file, before or while it plays.
  bool Equalize(const std::string& text, bool playing = false)
  {
    using namespace AE::PEQ;
    ConfigureEqualizer();
    auto file = Import(text);
    auto* filters = std::get_if<Filters>(&file);
    if (!filters || !Equalizer().Set(Equalizer().Get().session,
                                     {std::make_shared<const Filters>(std::move(*filters)), true}))
      return false;
    if (!playing)
      Equalizer().Exchange(m_filters, false);
    return true;
  }

  // Without an encoder, what it would be given goes on to the device.
  bool Encode(bool on)
  {
    m_mode = on ? MODE_TRANSCODE : MODE_PCM;
    m_encoderBuffers = std::make_unique<CActiveAEBufferPool>(m_internalFormat);
    ConfigureEqualizer();
    return m_encoderBuffers->Create(10);
  }

  bool Device(const AEAudioFormat& device)
  {
    m_sinkFormat = device;
    m_sinkBuffers =
        std::make_unique<CActiveAEBufferPoolResample>(m_internalFormat, device, AE_QUALITY_MID);
    return m_sinkBuffers->Create(10, true, false);
  }

  void Volume(float level, bool muted)
  {
    m_sinkHasVolume = false;
    m_muted = muted;
    m_volumeScaled = level;
  }

  void KeepForShutdown(CSampleBuffer* original)
  {
    m_sinkBuffers->m_outputSamples.push_back(original);
  }

  void Notify(CActiveAESound& sound) { m_sounds_playing.push_back({&sound, 0}); }
  int Notified() const
  {
    return m_sounds_playing.empty() ? -1 : m_sounds_playing.front().samples_played;
  }

  bool Pause(Input& input, const std::function<void(Actor::Message*)>& reply)
  {
    m_streams = {&input};
    m_state = 8; // AE_TOP_CONFIGURED_PLAY in ActiveAE.cpp.
    std::jthread sink([&](std::stop_token stop) {
      while (!stop.stop_requested())
      {
        Actor::Message* request = nullptr;
        if (m_sink.m_controlPort.ReceiveOutMessage(&request))
        {
          if (request->signal == CSinkControlProtocol::HOLDPCM)
            reply(request);
          request->Release();
          return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    });
    input.Synced();
    return HoldPcmStream(&input) && input.Held();
  }

  bool Resume(Input& input)
  {
    if (!ResumePcmStream(&input))
      return false;
    Actor::Message* gap = nullptr;
    if (!m_sink.m_controlPort.ReceiveOutMessage(&gap))
      return false;
    const bool resuming = gap->signal == CSinkControlProtocol::RESUMEGAP;
    gap->Release();
    return resuming;
  }

  CSampleBuffer* Step() { return RunStages() ? Copy() : nullptr; }

  CSampleBuffer* Copy()
  {
    Actor::Message* msg = nullptr;
    if (!m_sink.m_dataPort.ReceiveOutMessage(&msg))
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

float Sample(const CSoundPacket& packet, int frame, int channel)
{
  const auto* samples = reinterpret_cast<const float*>(packet.data[channel % packet.planes]);
  return samples[(2 * frame + channel) / packet.planes];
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

TEST(AudioMix, NotificationsAndMasterVolumeFollowTheFilters)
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
    ASSERT_TRUE(mixer.Equalize("Channel: L\nPreamp: -6 dB"));
    CActiveAESound sound("", &mixer);
    const auto config = pool.m_allSamples.front()->pkt->config;
    sound.InitSound(false, config, FRAMES * 2);
    auto& gui = *sound.GetSound(false);
    ASSERT_EQ(FRAMES * 2, gui.max_nb_samples);
    gui.nb_samples = FRAMES * 2;
    for (int p = 0; p < gui.planes; ++p)
      std::fill_n(reinterpret_cast<float*>(gui.data[p]), FRAMES * 4 / gui.planes, SECOND);
    sound.SetConverted(true);
    sound.SetVolume(0.5f);
    mixer.Notify(sound);
    for (bool muted : {false, true})
    {
      mixer.Volume(0.5f, muted);
      ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
      auto* out = mixer.Step();
      ASSERT_TRUE(out);
      EXPECT_EQ(muted ? -1 : FRAMES, mixer.Notified());
      const float level = muted ? 0.0f : 0.5f;
      for (int i = 0; i < FRAMES; ++i)
      {
        ASSERT_NEAR(level * (FIRST * std::pow(10.0, -0.3) + SECOND / 2),
                    Sample(*out->pkt, i, 0), 1.e-7);
        ASSERT_EQ(level * (FIRST + SECOND / 2), Sample(*out->pkt, i, 1));
      }
      out->Return();
    }
  }
}

TEST(AudioMix, ProgramEndsBeforeSyncPadding)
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
    ASSERT_TRUE(mixer.Equalize("Preamp: -12 dB\nFilter: ON PK Fc 1500 Hz Gain 3 dB Q 1"));
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
    first.Adjust(2.0);
    auto* one = pool.GetFreeBuffer();
    ASSERT_TRUE(second.Queue(one, SECOND));
    one->pkt->nb_samples = 1;
    auto* out = mixer.Step();
    ASSERT_TRUE(out);
    ASSERT_EQ(FRAMES, out->pkt->nb_samples);
    EXPECT_GT(Sample(*out->pkt, 0, 0), 0.f);
    EXPECT_LT(Sample(*out->pkt, 0, 0), SECOND);
    for (int i = 1; i < FRAMES; ++i)
      ASSERT_EQ(0.f, Sample(*out->pkt, i, 0));
    out->Return();
    first.Park();
    ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), SECOND));
    second.Measure();
    out = mixer.Step();
    ASSERT_TRUE(out);
    ExpectSamples(*out, 0, FRAMES, 0.f);
    out->Return();
    second.Ready();
    // A zero in the recording itself carries the response of the filter.
    ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), 0.f));
    out = mixer.Step();
    ASSERT_TRUE(out);
    EXPECT_GT(std::abs(Sample(*out->pkt, 0, 0)), 0.0001f);
    out->Return();
  }
}

// The device limits a decoded peak above full scale. The filters stay on for
// it and for the rest of the packet, however short.
TEST(AudioMix, PeaksAndShortPacketsKeepTheFilters)
{
  for (auto layout : {AE_FMT_FLOAT, AE_FMT_FLOATP})
  {
    auto format = Stereo(layout);
    auto sink = Stereo(AE_FMT_S16NE);
    sink.m_frameSize = 4;
    Mixer mixer;
    CActiveAEBufferPool pool(format);
    Input first(format, 1, mixer);
    Input second(format, 2, mixer);
    ASSERT_TRUE(pool.Create(10));
    ASSERT_TRUE(mixer.Prepare(format, first, second));
    ASSERT_TRUE(mixer.Device(sink));
    second.Park();
    ASSERT_TRUE(mixer.Equalize("Channel: L\nPreamp: -6 dB"));
    for (const int length : {1, 95, FRAMES})
      for (const float peak : {FIRST, 1.25f, 2.5f, -2.5f})
      {
        auto* src = pool.GetFreeBuffer();
        ASSERT_TRUE(first.Queue(src, FIRST));
        auto& packet = *src->pkt;
        packet.nb_samples = length;
        const int at = length / 2;
        for (int ch = 0; ch < 2; ++ch)
          reinterpret_cast<float*>(packet.data[ch % packet.planes])[(2 * at + ch) / packet.planes] =
              peak;
        auto* out = mixer.Step();
        ASSERT_TRUE(out);
        ASSERT_EQ(length, out->pkt->nb_samples);
        ASSERT_EQ(AV_SAMPLE_FMT_S16, out->pkt->config.fmt);
        const auto* samples = reinterpret_cast<const int16_t*>(out->pkt->data[0]);
        for (int i = 0; i < length; ++i)
        {
          const double value = 32768 * (i == at ? peak : FIRST);
          ASSERT_NEAR(std::clamp(value * std::pow(10.0, -0.3), -32768.0, 32767.0), samples[2 * i], 1);
          ASSERT_NEAR(std::clamp(value, -32768.0, 32767.0), samples[2 * i + 1], 1);
        }
        out->Return();
      }
  }
}

// Where the preamp is not enough, the choice carries the volume that the user
// agreed to lower. The loudest tone then reaches full scale and no more.
TEST(AudioMix, ABoostPlaysWithTheVolumeLowered)
{
  auto format = Stereo(AE_FMT_FLOAT);
  Mixer mixer;
  CActiveAEBufferPool pool(format);
  Input first(format, 1, mixer);
  Input second(format, 2, mixer);
  ASSERT_TRUE(pool.Create(10));
  ASSERT_TRUE(mixer.Prepare(format, first, second));
  second.Park();
  ASSERT_TRUE(mixer.Equalize("Filter: ON PK Fc 1000 Hz Gain 6 dB Q 1"));
  float loudest = 0;
  for (int block = 0; block < 40; ++block)
  {
    auto* in = pool.GetFreeBuffer();
    ASSERT_TRUE(first.Queue(in, 0));
    for (int i = 0; i < FRAMES; ++i)
      for (int ch = 0; ch < 2; ++ch)
        reinterpret_cast<float*>(in->pkt->data[0])[2 * i + ch] =
            std::sin(2 * M_PI * 1000 * (block * FRAMES + i) / 48000);
    auto* out = mixer.Step();
    ASSERT_TRUE(out);
    for (int i = 0; i < FRAMES && block >= 20; ++i)
      loudest = std::max(loudest, std::abs(Sample(*out->pkt, i, 0)));
    out->Return();
  }
  EXPECT_NEAR(1, loudest, 0.005);
}

// Sound that is encoded for the receiver goes out as it does without an
// equalizer, and so does PCM once the user turns it off.
TEST(AudioMix, OnlyPcmWithTheEqualizerOnIsFiltered)
{
  auto format = Stereo(AE_FMT_FLOAT);
  Mixer mixer;
  CActiveAEBufferPool pool(format);
  Input first(format, 1, mixer);
  Input second(format, 2, mixer);
  ASSERT_TRUE(pool.Create(10));
  ASSERT_TRUE(mixer.Prepare(format, first, second));
  second.Park();
  const auto left = [&](float value) {
    float sample = 0;
    EXPECT_TRUE(first.Queue(pool.GetFreeBuffer(), value));
    auto* out = mixer.Step();
    EXPECT_TRUE(out);
    if (out)
    {
      sample = Sample(*out->pkt, FRAMES / 2, 0);
      out->Return();
    }
    return sample;
  };
  auto& control = mixer.Equalizer();
  EXPECT_EQ(FIRST, left(FIRST));
  ASSERT_TRUE(mixer.Equalize("Preamp: -6 dB"));
  const float filtered = left(FIRST);
  EXPECT_NEAR(FIRST * std::pow(10.0, -0.3), filtered, 1.e-7);
  ASSERT_TRUE(control.Get().output);
  EXPECT_EQ(48000u, control.Get().output->sampleRate);
  EXPECT_EQ((std::vector<AEChannel>{AE_CH_FL, AE_CH_FR}), control.Get().output->speakers);

  ASSERT_TRUE(mixer.Encode(true));
  EXPECT_FALSE(control.Get().output);
  EXPECT_EQ(SECOND, left(SECOND));
  ASSERT_TRUE(mixer.Encode(false));
  EXPECT_EQ(filtered, left(FIRST));
  ASSERT_TRUE(control.Set(control.Get().session, {control.Get().choice.filters, false}));
  EXPECT_LT(left(FIRST), filtered + 0.001f);
  for (int block = 1; block < 10; ++block)
    left(FIRST);
  EXPECT_EQ(FIRST, left(FIRST));
}

namespace
{
// Stop after a short write and take back part of it. Capture only the frames
// that the device actually plays.
class PartialDevice final : public IAESink
{
public:
  explicit PartialDevice(unsigned int frameSize) : stride(frameSize) {}
  const char* GetName() override { return "PartialDevice"; }
  bool Initialize(AEAudioFormat&, std::string&) override { return true; }
  void Deinitialize() override {}
  double GetCacheTotal() override { return 0.01; }
  void GetDelay(AEDelayStatus& delay) override
  {
    delay.SetDelay(full ? GetCacheTotal() : 0);
    delay.maxcorrection = 0; // The test device advances only on explicit writes.
  }
  bool CanTakeBack() override { return true; }
  unsigned int TakeBack(unsigned int frames) override
  {
    const unsigned int n = std::min(frames, 31u);
    if (heard.size() < n * stride)
      return 0;
    heard.resize(heard.size() - n * stride);
    full = false;
    return n;
  }

  unsigned int AddPackets(uint8_t** data, unsigned int frames, unsigned int offset) override
  {
    const unsigned int n = afterWrite ? std::min(frames, 37u) : frames;
    heard.insert(heard.end(), data[0] + offset * stride, data[0] + (offset + n) * stride);
    if (afterWrite)
      std::exchange(afterWrite, {})();
    return n;
  }

  const unsigned int stride;
  bool full{false};
  std::vector<uint8_t> heard;
  std::function<void()> afterWrite;
};

class PauseWriter final : public CActiveAESink
{
public:
  explicit PauseWriter(const AEAudioFormat& format) : CActiveAESink(nullptr)
  {
    m_stats = &m_testStats;
    m_stats->Reset(48000, true);
    m_stats->SetCurrentSinkFormat(format);
    m_stats->AddSamples(4 * FRAMES, {});
    m_sinkFormat = m_requestedFormat = format;
    m_device = "PCM";
    m_canTakeBack = true;
    m_written.Reset(format.m_frameSize, 2 * FRAMES);
    m_sink = std::make_unique<PartialDevice>(format.m_frameSize);
  }

  PartialDevice& Device() { return static_cast<PartialDevice&>(*m_sink); }

  void Play(CSampleBuffer* buffer)
  {
    if (!m_sampleOfSilence.pkt)
    {
      m_sampleOfSilence.pkt = std::make_unique<CSoundPacket>(buffer->pkt->config, FRAMES);
      m_sampleOfSilence.pkt->nb_samples = FRAMES;
    }
    OutputSamples(buffer);
    buffer->Return();
  }

  void Reply(Actor::Message* request) { HoldPcm(request); }

private:
  CEngineStats m_testStats;
};
} // namespace

// What a pause keeps was already filtered. It plays to its end as it was made,
// and what the user changed meanwhile starts with the next sound.
TEST(AudioMix, APauseKeepsTheSoundAsItWasMade)
{
  for (const auto type : {AE_FMT_FLOAT, AE_FMT_S16NE})
    for (const bool leave : {false, true})
    {
      SCOPED_TRACE(testing::Message() << "type " << type << ", another user " << leave);
      auto format = Stereo(AE_FMT_FLOAT);
      auto sink = Stereo(type);
      if (type == AE_FMT_S16NE)
        sink.m_frameSize = 4;
      PauseWriter writer(sink);
      auto& device = writer.Device();
      Mixer mixer;
      CActiveAEBufferPool pool(format);
      Input first(format, 1, mixer);
      Input second(format, 2, mixer);
      ASSERT_TRUE(pool.Create(10));
      ASSERT_TRUE(mixer.Prepare(format, first, second));
      if (type != AE_FMT_FLOAT)
        ASSERT_TRUE(mixer.Device(sink));
      second.Park();
      ASSERT_TRUE(mixer.Equalize("Preamp: -6 dB"));
      const auto step = [&](float value) {
        EXPECT_TRUE(first.Queue(pool.GetFreeBuffer(), value));
        return mixer.Step();
      };
      const auto bytes = [&](const CSampleBuffer& buffer) {
        const auto* data = buffer.pkt->data[0];
        return std::vector<uint8_t>(data, data + buffer.pkt->nb_samples * device.stride);
      };
      auto* played = step(FIRST);
      auto* queued = step(SECOND);
      ASSERT_TRUE(played && queued);
      auto mixed = bytes(*played);
      const auto rest = bytes(*queued);
      mixed.insert(mixed.end(), rest.begin(), rest.end());
      device.afterWrite = [&] {
        device.full = true;
        writer.WantHold();
      };
      writer.Play(played);
      mixer.KeepForShutdown(queued);
      ASSERT_TRUE(mixer.Pause(first, [&](Actor::Message* request) { writer.Reply(request); }));
      ASSERT_EQ((37 - 31) * device.stride, device.heard.size());

      if (leave)
        mixer.Equalizer().Leave();
      else
        ASSERT_TRUE(mixer.Equalize("Preamp: -12 dB", true));
      // (with more to play than the few frames kept, or the next sound would be placed by its time)
      ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
      ASSERT_TRUE(mixer.Resume(first));
      while (auto* buffer = mixer.Copy())
        writer.Play(buffer);
      EXPECT_EQ(mixed, device.heard);

      // The pause took nothing from the passage to the new level.
      for (int block = 0; block <= 10; ++block)
      {
        auto* next = block ? step(FIRST) : mixer.Step();
        ASSERT_TRUE(next);
        const double level = FIRST * (block ? leave ? 1 : std::pow(10.0, -0.6) : std::pow(10.0, -0.3));
        if (block == 0 || block == 10)
          EXPECT_NEAR(level, type == AE_FMT_FLOAT
                                 ? Sample(*next->pkt, 0, 0)
                                 : reinterpret_cast<const int16_t*>(next->pkt->data[0])[0] / 32768.0,
                      type == AE_FMT_FLOAT ? 1.e-7 : 1 / 32768.0);
        next->Return();
      }
    }
}

namespace
{
using namespace AE::PEQ;
using EDITOR::Action;

// The dialogs of the equalizer, answered by a test.
struct LocalPicker
{
  Control& control;
  Action choice{Action::IMPORT};
  std::string contents{"Channel: L\nPreamp: -6 dB\nFilter 1: ON PK Fc 500 Hz Gain -3 dB Q 1"};
  std::function<void()> interrupt;
  bool present{true};
  bool cancelRead{false};
  bool apply{true};
  std::vector<Action> actions;
  bool offered{false};
  bool disk{true};
  Choice saved;
  std::string whose{"nobody"};
  bool give{false};
  int gives{0}, menus{0};
  int loads{0}, reviews{0}, reports{0}, neutral{0}, saves{0}, unsaved{0};

  explicit LocalPicker(Control& owner) : control(owner) {}
  Control* Engine() const { return present ? &control : nullptr; }
  std::optional<Action> Choose(const std::vector<Action>& items, const Control::State&)
  {
    actions = items;
    // (a menu that opens again and again is closed)
    return ++menus % 100 ? std::optional(choice) : std::nullopt;
  }
  std::string Pick() const { return "/local.txt"; }
  std::optional<ImportResult> Load(const std::string&)
  {
    ++loads;
    if (cancelRead)
      return {};
    return Import(contents);
  }
  void Report(const ImportResult&) { ++reports; }
  void Neutral() { ++neutral; }
  void NotSaved() { ++unsaved; }
  bool Save(const Control::Change& now)
  {
    ++saves;
    if (disk)
    {
      saved = now.choice;
      whose = now.whose;
    }
    return disk;
  }
  bool Give(const Control::State&)
  {
    ++gives;
    return give;
  }
  bool Review(const Filters&, const Control::State&, bool offer)
  {
    ++reviews;
    offered = offer;
    if (interrupt)
      interrupt();
    return apply;
  }
};
} // namespace

TEST(AudioMix, EqualizerAsksBeforeItApplies)
{
  Mixer mixer;
  auto& control = mixer.Equalizer();
  LocalPicker ui(control);
  const auto edit = [&](Action action) {
    ui.choice = action;
    EDITOR::Edit(ui);
    return control.Get().choice;
  };
  // Only what makes sense is offered, and nothing else is accepted.
  for (const auto action : {Action::UNDO, Action::VIEW, Action::ENABLE, Action::DISABLE})
    EXPECT_EQ(Choice{}, edit(action));
  EXPECT_EQ(std::vector<Action>{Action::IMPORT}, ui.actions);
  EXPECT_EQ(0, ui.loads);

  ui.cancelRead = true;
  EXPECT_EQ(Choice{}, edit(Action::IMPORT));
  EXPECT_EQ(0, ui.reviews);
  ui.cancelRead = false;
  ui.apply = false;
  EXPECT_EQ(Choice{}, edit(Action::IMPORT));
  EXPECT_EQ(1, ui.reviews);
  EXPECT_FALSE(control.Pending());
  EXPECT_EQ(0, ui.saves);
  ui.apply = true;
  const auto first = edit(Action::IMPORT);
  EXPECT_TRUE(ui.offered);
  ASSERT_TRUE(first.on && first.filters);
  EXPECT_EQ(ui.contents, first.filters->text);
  EXPECT_DOUBLE_EQ(-6, first.filters->profile.For(AE_CH_FL).preDb);
  EXPECT_DOUBLE_EQ(0, first.filters->profile.For(AE_CH_FR).preDb);
  EXPECT_EQ(first, ui.saved);

  EXPECT_EQ(first, edit(Action::VIEW));
  EXPECT_FALSE(ui.offered);
  EXPECT_EQ((std::vector<Action>{Action::IMPORT, Action::VIEW, Action::DISABLE, Action::UNDO}),
            ui.actions);
  EXPECT_EQ(3, ui.loads);
  ui.contents = "Channel: R\nPreamp: -9 dB";
  const auto second = edit(Action::IMPORT);
  ASSERT_TRUE(second.filters);
  EXPECT_NE(first.filters, second.filters);
  ui.contents += "\nBogus";
  EXPECT_EQ(second, edit(Action::IMPORT));
  EXPECT_EQ(1, ui.reports);
  // A file that changes nothing is neither applied nor taken for a failure.
  const int reviews = ui.reviews;
  ui.contents = "Preamp: 0 dB\nFilter: OFF PK Fc 100 Hz Gain 3 dB Q 1";
  EXPECT_EQ(second, edit(Action::IMPORT));
  EXPECT_EQ(1, ui.neutral);
  EXPECT_EQ(reviews, ui.reviews);
  EXPECT_EQ(1, ui.reports);

  EXPECT_EQ(first, edit(Action::UNDO));
  const Choice off{first.filters, false};
  EXPECT_EQ(off, edit(Action::DISABLE));
  EXPECT_EQ(first, edit(Action::ENABLE));
  EXPECT_EQ((std::vector<Action>{Action::IMPORT, Action::VIEW, Action::ENABLE, Action::UNDO}),
            ui.actions);
  EXPECT_EQ(off, edit(Action::UNDO));
  // Each change is saved once, and what only shows something is not.
  EXPECT_EQ(off, ui.saved);
  EXPECT_EQ(6, ui.saves);
  edit(Action::VIEW);
  EXPECT_EQ(6, ui.saves);
  EXPECT_EQ(0, ui.unsaved);
  ui.disk = false;
  EXPECT_EQ(first, edit(Action::ENABLE));
  EXPECT_EQ(1, ui.unsaved);
  EXPECT_EQ(off, ui.saved);
}

// One output with its own: from the general one or from a file, kept apart, and back.
TEST(AudioMix, EqualizerOfOneOutput)
{
  Mixer mixer;
  auto& control = mixer.Equalizer();
  LocalPicker ui(control);
  const auto edit = [&](Action action) {
    ui.choice = action;
    EDITOR::Edit(ui);
    return control.Get();
  };
  const Place tv{"tv", "TV"}, phones{"phones", "Headphones"};
  // Nothing to have apart where the output is not known.
  control.Move({});
  EXPECT_EQ(Choice{}, edit(Action::SEPARATE).choice);
  EXPECT_EQ(std::vector<Action>{Action::IMPORT}, ui.actions);
  EXPECT_EQ(0, ui.loads);
  control.Move(phones);
  EXPECT_EQ(Choice{}, edit(Action::GENERAL).choice);
  EXPECT_EQ((std::vector<Action>{Action::IMPORT, Action::SEPARATE}), ui.actions);

  // Without a general one, with a file; and only once it is accepted.
  ui.apply = false;
  EXPECT_FALSE(edit(Action::SEPARATE).own);
  EXPECT_EQ(0, ui.saves);
  ui.apply = true;
  auto state = edit(Action::SEPARATE);
  EXPECT_TRUE(state.own && state.choice.on);
  EXPECT_EQ(phones.key, ui.whose);
  EXPECT_EQ(state.choice, ui.saved);
  EXPECT_EQ(2, ui.loads);
  const auto own = state.choice;
  // The other outputs have none.
  control.Move(tv);
  EXPECT_EQ(Choice{}, control.Get().choice);
  // Each menu changes the filters that it showed.
  ui.contents = "Preamp: -9 dB";
  const auto general = edit(Action::IMPORT).choice;
  ASSERT_TRUE(general.filters);
  EXPECT_EQ("", ui.whose);
  control.Move(phones);
  EXPECT_EQ(own, control.Get().choice);

  // Back to the general one, asked first, and with a way back.
  state = edit(Action::GENERAL);
  EXPECT_EQ((std::vector<Action>{Action::IMPORT, Action::VIEW, Action::DISABLE, Action::UNDO,
                                 Action::GENERAL}),
            ui.actions);
  EXPECT_EQ(1, ui.gives);
  EXPECT_EQ(own, state.choice);
  ui.give = true;
  state = edit(Action::GENERAL);
  EXPECT_FALSE(state.own);
  EXPECT_EQ(general, state.choice);
  EXPECT_EQ(phones.key, ui.whose);
  EXPECT_EQ(Choice{}, ui.saved); // No filters: its file goes.
  EXPECT_EQ(own, edit(Action::UNDO).choice);
  EXPECT_EQ(phones.key, ui.whose);
  EXPECT_EQ(own, ui.saved);
  edit(Action::GENERAL);

  // With a general one, a copy, and the menu again to change it.
  const int loads = ui.loads, saves = ui.saves;
  state = edit(Action::SEPARATE);
  EXPECT_TRUE(state.own);
  EXPECT_EQ(general, state.choice);
  EXPECT_EQ(Action::GENERAL, ui.actions.back());
  EXPECT_EQ(loads, ui.loads);
  EXPECT_EQ(saves + 1, ui.saves);
  EXPECT_FALSE(edit(Action::DISABLE).choice.on);
  EXPECT_EQ(phones.key, ui.whose);
  control.Move(tv);
  EXPECT_TRUE(control.Get().choice.on);
  // A copy that could not be saved is said.
  ui.disk = false;
  EXPECT_TRUE(edit(Action::SEPARATE).own);
  EXPECT_EQ(1, ui.unsaved);
  ui.disk = true;
  edit(Action::GENERAL);

  // The sound goes to another output while a file is reviewed: the change is
  // still for the one that the menu showed.
  control.Move(phones);
  ui.interrupt = [&] { control.Move(tv); };
  ui.contents = "Preamp: -12 dB";
  state = edit(Action::IMPORT);
  EXPECT_EQ(phones.key, ui.whose);
  EXPECT_EQ(general, state.choice);
  control.Move(phones);
  EXPECT_DOUBLE_EQ(-12, control.Get().choice.filters->profile.For(AE_CH_FL).preDb);
}

TEST(AudioMix, EqualizerRejectsLateResults)
{
  for (const bool sameEngine : {false, true})
    for (const auto action : {Action::IMPORT, Action::DISABLE, Action::UNDO})
    {
      Mixer mixer;
      auto& control = mixer.Equalizer();
      ASSERT_TRUE(mixer.Equalize("Preamp: -6 dB"));
      const auto before = control.Get().choice;
      LocalPicker ui(control);
      // The user signs out, or Kodi closes, with a question still open.
      struct Late : LocalPicker
      {
        using LocalPicker::LocalPicker;
        std::function<void()> leave;
        std::optional<Action> Choose(const std::vector<Action>& items, const Control::State& state)
        {
          leave();
          return LocalPicker::Choose(items, state);
        }
      } late(control);
      late.choice = action;
      late.leave = [&] {
        if (sameEngine)
          control.Leave();
        else
          late.present = false;
      };
      EDITOR::Edit(late);
      EXPECT_EQ(sameEngine ? Choice{} : before, control.Get().choice);
      EXPECT_EQ(0, late.reports + late.saves);

      // The same after a file was read, reviewed and accepted.
      ui.interrupt = [&] {
        control.Leave();
        ui.present = sameEngine;
      };
      EDITOR::Edit(ui);
      EXPECT_EQ(1, ui.reviews);
      EXPECT_EQ(Choice{}, control.Get().choice);
      EXPECT_FALSE(control.Get().previous);
      EXPECT_EQ(0, ui.saves);
    }
}
