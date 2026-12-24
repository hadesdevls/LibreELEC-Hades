// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Step the mixer with prepared stream buffers. No worker or wall clock chooses
// which packets are in the same mix, or how many frames the correction removes.
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAE.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEPcmMix.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAESound.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEStream.h"
#include "cores/AudioEngine/Interfaces/AEResample.h"
#include "cores/AudioEngine/Utils/AEPeqProfile.h"
#include "settings/HadesPcmEditor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <sstream>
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

  void Effect(std::unique_ptr<CPcmMix> processor) { ReplacePcmMix(std::move(processor)); }

  CPcmControl& Controls(const CActiveAESink& sink)
  {
    m_pcmControl = std::make_unique<CPcmControl>(sink);
    return PcmControl();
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
std::unique_ptr<CPcmMix> Profile(const AEAudioFormat& input,
                                 const AEAudioFormat& device,
                                 const std::string& text = "Channel: L\nPreamp: -6 dB")
{
  using namespace AE::PEQ;
  Selection choice;
  choice.Bind(Output{0, 17, 48000, {AE_CH_FL, AE_CH_FR}});
  std::istringstream file(text);
  const auto parsed = choice.Begin()->Load(file, text.size());
  auto* candidate = std::get_if<Import::Candidate>(&parsed);
  if (!candidate || !choice.Confirm(*candidate))
    return {};
  return CPcmMix::Prepare(choice, input, device, AE_QUALITY_MID, 10);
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

namespace
{
class TwoWrites final : public IAESink
{
public:
  explicit TwoWrites(std::atomic<uint64_t>& opening) : m_opening(opening) {}
  const char* GetName() override { return "TwoWrites"; }
  bool Initialize(AEAudioFormat&, std::string&) override { return true; }
  void Deinitialize() override {}
  double GetCacheTotal() override { return 0.1; }
  void GetDelay(AEDelayStatus& delay) override { delay.SetDelay(0); }

  unsigned int AddPackets(uint8_t** data, unsigned int frames, unsigned int offset) override
  {
    if (!frames)
      return 0;
    const unsigned int count = offset ? frames : frames / 2;
    if (offset + count > FRAMES || offset != heard.size())
      return frames + 1;
    for (unsigned int i = 0; i < count; ++i)
      heard.push_back(reinterpret_cast<float*>(data[0])[2 * (offset + i)]);
    m_opening.store(18);
    return count;
  }

  std::vector<float> heard;

private:
  std::atomic<uint64_t>& m_opening;
};

class Writer final : public CActiveAESink
{
public:
  Writer() : CActiveAESink(nullptr) {}

  void Check(CSampleBuffer* packet, const AEAudioFormat& format)
  {
    m_stats = &m_testStats;
    m_stats->Reset(48000, true);
    m_stats->SetCurrentSinkFormat(format);
    m_stats->AddSamples(FRAMES, {});
    m_sinkFormat = m_requestedFormat = format;
    m_pcmGeneration.store(17);
    auto device = std::make_unique<TwoWrites>(m_pcmGeneration);
    auto* capture = device.get();
    m_sink = std::move(device);
    OutputSamples(packet);
    ASSERT_EQ(FRAMES, capture->heard.size());
    for (int frame = 0; frame < FRAMES; ++frame)
      ASSERT_NEAR(FIRST * (frame < FRAMES / 2 ? std::pow(10.0, -0.3) : 1.0),
                  capture->heard[frame], 1.e-7);
  }

private:
  CEngineStats m_testStats;
};
} // namespace

TEST(AudioMix, OpeningIsCheckedAgainAfterAShortWrite)
{
  auto format = Stereo(AE_FMT_FLOAT);
  Mixer mixer;
  CActiveAEBufferPool pool(format);
  Input first(format, 1, mixer);
  Input second(format, 2, mixer);
  ASSERT_TRUE(pool.Create(10));
  ASSERT_TRUE(mixer.Prepare(format, first, second));
  second.Park();
  auto effect = Profile(format, format);
  ASSERT_TRUE(effect);
  mixer.Effect(std::move(effect));
  ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
  auto* out = mixer.Step();
  ASSERT_TRUE(out);
  ASSERT_TRUE(out->HasPcmPair());
  Writer writer;
  writer.Check(out, format);
  ExpectSamples(*out, 0, FRAMES, FIRST);
  out->Return();
}

TEST(AudioMix, DeviceChangeAndDisableRecoverTheOriginal)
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
    auto effect = Profile(format, format);
    ASSERT_TRUE(effect);
    auto& owned = *effect;
    const auto count = owned.m_freeSamples.size();
    mixer.Effect(std::move(effect));
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
    auto* out = mixer.Step();
    ASSERT_TRUE(out);
    ASSERT_TRUE(out->HasPcmPair());
    ASSERT_EQ(count - 1, owned.m_freeSamples.size());
    const auto& processed = out->ForPcmWrite(17);
    EXPECT_NEAR(FIRST * std::pow(10.0, -0.3), Sample(processed, 0, 0), 1.e-7);
    EXPECT_EQ(FIRST, Sample(processed, 0, 1));
    EXPECT_EQ(out->pkt.get(), &out->ForPcmWrite(18));
    EXPECT_EQ(out->pkt.get(), &out->ForPcmWrite(0));
    ExpectSamples(*out, 0, FRAMES, FIRST);
    auto* held = out->Acquire();
    out->Return();
    EXPECT_EQ(count - 1, owned.m_freeSamples.size());
    mixer.Effect({});
    EXPECT_EQ(held->pkt.get(), &held->ForPcmWrite(17));
    held->Return();
    EXPECT_EQ(count, owned.m_freeSamples.size());
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), SECOND));
    out = mixer.Step();
    ASSERT_TRUE(out);
    EXPECT_FALSE(out->HasPcmPair());
    ExpectSamples(*out, 0, FRAMES, SECOND);
    out->Return();
  }
}

TEST(AudioMix, BothVersionsShareNotificationsAndMasterVolume)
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
    auto effect = Profile(format, format);
    ASSERT_TRUE(effect);
    mixer.Effect(std::move(effect));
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
      ASSERT_TRUE(out->HasPcmPair());
      EXPECT_EQ(muted ? -1 : FRAMES, mixer.Notified());
      const float level = muted ? 0.0f : 0.5f;
      const float expected = level * (FIRST + SECOND / 2);
      ExpectSamples(*out, 0, FRAMES, expected);
      const auto& other = out->ForPcmWrite(17);
      for (int i = 0; i < FRAMES; ++i)
      {
        ASSERT_NEAR(level * (FIRST * std::pow(10.0, -0.3) + SECOND / 2),
                    Sample(other, i, 0), 1.e-7);
        ASSERT_EQ(expected, Sample(other, i, 1));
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
    auto effect = Profile(format, format, "Preamp: -12 dB\nFilter: ON PK Fc 1500 Hz Gain 3 dB Q 1");
    ASSERT_TRUE(effect);
    mixer.Effect(std::move(effect));
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
    first.Adjust(2.0);
    auto* one = pool.GetFreeBuffer();
    ASSERT_TRUE(second.Queue(one, SECOND));
    one->pkt->nb_samples = 1;
    auto* out = mixer.Step();
    ASSERT_TRUE(out);
    ASSERT_EQ(FRAMES, out->pkt->nb_samples);
    ASSERT_TRUE(out->HasPcmPair());
    const auto& other = out->ForPcmWrite(17);
    EXPECT_GT(Sample(other, 0, 0), 0.f);
    for (int i = 1; i < FRAMES; ++i)
      ASSERT_EQ(0.f, Sample(other, i, 0));
    out->Return();
    first.Park();
    ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), SECOND));
    second.Measure();
    out = mixer.Step();
    ASSERT_TRUE(out);
    EXPECT_FALSE(out->HasPcmPair());
    ExpectSamples(*out, 0, FRAMES, 0.f);
    out->Return();
    second.Ready();
    ASSERT_TRUE(second.Queue(pool.GetFreeBuffer(), 0.f));
    out = mixer.Step();
    ASSERT_TRUE(out);
    ASSERT_TRUE(out->HasPcmPair());
    EXPECT_GT(std::abs(Sample(out->ForPcmWrite(17), 0, 0)), 0.0001f);
    ExpectSamples(*out, 0, FRAMES, 0.f);
    out->Return();
  }
}

TEST(AudioMix, PairedDeviceFormatKeepsFramePositions)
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
    auto effect = Profile(format, sink);
    ASSERT_TRUE(effect);
    mixer.Effect(std::move(effect));
    for (int length : {1, 95, 96})
    {
      auto* src = pool.GetFreeBuffer();
      ASSERT_TRUE(first.Queue(src, FIRST));
      src->pkt->nb_samples = length;
      auto* out = mixer.Step();
      ASSERT_TRUE(out);
      ASSERT_EQ(length, out->pkt->nb_samples);
      ASSERT_TRUE(out->HasPcmPair());
      const auto& other = out->ForPcmWrite(17);
      ASSERT_EQ(AV_SAMPLE_FMT_S16, other.config.fmt);
      ASSERT_EQ(length, other.nb_samples);
      auto* regular = reinterpret_cast<const int16_t*>(out->pkt->data[0]);
      auto* filtered = reinterpret_cast<const int16_t*>(other.data[0]);
      for (int i = 0; i < length; ++i)
      {
        ASSERT_NEAR(4096, regular[2 * i], 1);
        ASSERT_NEAR(2053, filtered[2 * i], 1);
        ASSERT_EQ(regular[2 * i + 1], filtered[2 * i + 1]);
      }
      out->Return();
    }
    sink.m_sampleRate = 44100;
    EXPECT_FALSE(Profile(format, sink));
    sink.m_sampleRate = 48000;
    sink.m_dataFormat = AE_FMT_RAW;
    EXPECT_FALSE(Profile(format, sink));
    EXPECT_FALSE(Profile(format, format, "Preamp: 0 dB"));
  }
}

TEST(AudioMix, PendingPcmReturnsBeforeItsPoolCloses)
{
  for (bool replaced : {false, true})
  {
    auto format = Stereo(AE_FMT_FLOAT);
    CActiveAEBufferPool pool(format);
    ASSERT_TRUE(pool.Create(10));
    const auto available = pool.m_freeSamples.size();
    {
      Mixer mixer;
      Input first(format, 1, mixer);
      Input second(format, 2, mixer);
      ASSERT_TRUE(mixer.Prepare(format, first, second));
      second.Park();
      auto effect = Profile(format, format);
      ASSERT_TRUE(effect);
      mixer.Effect(std::move(effect));
      ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
      auto* out = mixer.Step();
      ASSERT_TRUE(out);
      ASSERT_TRUE(out->HasPcmPair());
      mixer.KeepForShutdown(out);
      if (replaced)
        mixer.Effect({});
    }
    EXPECT_EQ(available, pool.m_freeSamples.size());
  }
}

namespace
{
class Opening final : public CActiveAESink
{
public:
  Opening() : CActiveAESink(nullptr) {}
  void Set(uint64_t number, const AEAudioFormat& format)
  {
    m_pcmGeneration.store(0);
    m_pcmOpening.store(std::make_shared<const SinkPcmOpening>(number, "PCM", "PCM", format));
    m_pcmGeneration.store(number);
  }
};

AE::PEQ::Import::Result ReadChoice(const CPcmControl::Ticket& ticket,
                                  const std::string& text = "Channel: L\nPreamp: -6 dB")
{
  if (!ticket)
    return AE::PEQ::InputError::UNREADABLE;
  std::istringstream input(text);
  return ticket->Load(input, text.size());
}

bool ApplyChoice(CPcmControl& owner, int account = 0,
                 const std::string& text = "Channel: L\nPreamp: -6 dB")
{
  auto ticket = owner.Begin(account);
  const auto result = ReadChoice(ticket, text);
  auto* candidate = std::get_if<AE::PEQ::Import::Candidate>(&result);
  return candidate && owner.Confirm(account, ticket, *candidate);
}
} // namespace

namespace
{
// Stop after a short write, take back part of it and leave another whole
// packet queued. Capture only the frames the device actually consumes.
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
    const unsigned int n = std::min(frames, rewind);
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
  unsigned int rewind{31};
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
    PublishPcmOpening(m_device);
    m_sink = std::make_unique<PartialDevice>(format.m_frameSize);
  }

  PartialDevice& Device() { return static_cast<PartialDevice&>(*m_sink); }
  void Reopen() { PublishPcmOpening(m_device); }

  void Silence()
  {
    m_sampleOfSilence.pkt->nb_samples = 24;
    std::memset(m_sampleOfSilence.pkt->data[0], 0, 24 * Device().stride);
    OutputSamples(&m_sampleOfSilence);
    m_sampleOfSilence.pkt->nb_samples = FRAMES;
  }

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

TEST(AudioMix, PausePreservesTheSelectedSignal)
{
  enum class Change
  {
    NONE, DISABLE, REOPEN, REPLACE, LOGOUT, OFF, NO_REWIND, MID_REOPEN, MID_DISABLE, PREFIX, QUEUED
  };
  for (const auto type : {AE_FMT_FLOAT, AE_FMT_S16NE})
    for (const auto change : {Change::NONE, Change::DISABLE, Change::REOPEN, Change::REPLACE,
                              Change::LOGOUT, Change::OFF, Change::NO_REWIND, Change::MID_REOPEN,
                              Change::MID_DISABLE, Change::PREFIX, Change::QUEUED})
    {
      SCOPED_TRACE(static_cast<int>(change));
      SCOPED_TRACE(static_cast<int>(type));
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
      auto& owner = mixer.Controls(writer);
      owner.Publish(format, sink, AE_QUALITY_MID, 10);
      const auto output = owner.Bind(0);
      ASSERT_TRUE(output);
      std::vector<uint8_t> original, processed;
      if (change == Change::PREFIX)
      {
        // Wrap the tail. Of the 73 frames returned, 12 precede the choice,
        // 24 are the device's own silence and the last 37 are processed.
        for (int i = 0; i < 2; ++i)
        {
          ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), -FIRST));
          auto* dry = mixer.Step();
          ASSERT_NE(nullptr, dry);
          writer.Play(dry);
        }
        original = processed = device.heard;
        writer.Silence();
        device.rewind = 73;
      }
      if (change != Change::OFF)
        ASSERT_TRUE(ApplyChoice(owner));
      if (change == Change::NO_REWIND)
        device.rewind = 0;
      for (int block = 0; block < 2; ++block)
      {
        auto* in = pool.GetFreeBuffer();
        ASSERT_TRUE(first.Queue(in, 0));
        for (int frame = 0; frame < FRAMES; ++frame)
        {
          const float value = (block * FRAMES + frame + 1) / 1024.f;
          reinterpret_cast<float*>(in->pkt->data[0])[2 * frame] = value;
          reinterpret_cast<float*>(in->pkt->data[0])[2 * frame + 1] = -value;
        }
        auto* out = mixer.Step();
        ASSERT_NE(nullptr, out);
        ASSERT_EQ(change != Change::OFF, out->HasPcmPair());
        const auto bytes = FRAMES * device.stride;
        const auto* dry = out->pkt->data[0];
        const auto* wet = out->ForPcmWrite(output->opening).data[0];
        original.insert(original.end(), dry, dry + bytes);
        processed.insert(processed.end(), wet, wet + bytes);
        if (!block && change == Change::QUEUED)
          writer.Play(out);
        else if (!block)
        {
          const auto previous = device.heard.size();
          device.afterWrite = [&] {
            device.full = true;
            writer.WantHold();
          };
          writer.Play(out);
          ASSERT_EQ(previous + 37 * device.stride, device.heard.size());
        }
        else
          mixer.KeepForShutdown(out);
      }
      ASSERT_EQ(change == Change::OFF, original == processed);
      ASSERT_TRUE(mixer.Pause(first, [&](Actor::Message* request) { writer.Reply(request); }));
      const auto alreadyPlayed = change == Change::PREFIX ? 2 * FRAMES - 12
                                 : change == Change::QUEUED ? FRAMES
                                                            : 37 - device.rewind;
      ASSERT_EQ(alreadyPlayed * device.stride, device.heard.size());
      unsigned int selected = alreadyPlayed;
      switch (change)
      {
        case Change::REPLACE:
          // What was kept has the version it was made with to its end.
          ASSERT_TRUE(ApplyChoice(owner, 0, "Channel: R\nPreamp: -12 dB"));
          selected = processed.size() / device.stride;
          break;
        case Change::DISABLE:
          ASSERT_TRUE(owner.Disable(0));
          break;
        case Change::LOGOUT:
          owner.LeaveProfile();
          break;
        case Change::REOPEN:
          writer.Reopen();
          break;
        case Change::MID_REOPEN:
          device.afterWrite = [&] { writer.Reopen(); };
          selected += 37;
          break;
        case Change::MID_DISABLE:
          device.afterWrite = [&] { EXPECT_TRUE(owner.Disable(0)); };
          selected += 37;
          break;
        default:
          selected = processed.size() / device.stride;
          break;
      }
      ASSERT_TRUE(mixer.Resume(first));
      while (auto* buffer = mixer.Copy())
        writer.Play(buffer);
      ASSERT_EQ(processed.size(), device.heard.size());
      for (size_t frame = 0; frame < processed.size() / device.stride; ++frame)
      {
        const auto& expected = frame < selected ? processed : original;
        const auto at = frame * device.stride;
        ASSERT_EQ(0, std::memcmp(device.heard.data() + at, expected.data() + at, device.stride))
            << "frame " << frame;
      }
    }
}

namespace
{
using AE::PEQ::EDITOR::Action;

struct LocalPicker
{
  CPcmControl& control;
  Action choice{Action::IMPORT};
  std::vector<Action> actions;
  std::string contents{"Channel: L\nPreamp: -6 dB\nFilter 1: ON PK Fc 500 Hz Gain -3 dB Q 1"};
  std::function<void()> interrupt;
  bool cancelRead{false};
  bool apply{true};
  bool current{true};
  bool inspect{false};
  int changed{0};
  int reports{0};
  int neutral{0};
  int previews{0};
  int loads{0};
  CPcmControl::Ticket last;

  explicit LocalPicker(CPcmControl& owner) : control(owner) {}
  bool SameOwner() const { return true; }
  CPcmControl* Current(const AE::PEQ::Output& output) const
  {
    return current && control.IsCurrent(output) ? &control : nullptr;
  }
  std::optional<Action> Choose(const std::vector<Action>& items, const AE::PEQ::Output&, bool enabled)
  {
    actions = items;
    EXPECT_EQ(enabled, std::find(items.begin(), items.end(), Action::INSPECT) != items.end());
    return choice;
  }
  std::string Pick() const { return "/local.txt"; }
  void Changed() { ++changed; }
  void Report(const AE::PEQ::Import::Result&) { ++reports; }
  void Neutral() { ++neutral; }
  std::optional<AE::PEQ::Import::Result> Load(CPcmControl::Ticket ticket, const std::string&)
  {
    last = ticket;
    ++loads;
    if (cancelRead)
      return {};
    return ReadChoice(ticket, contents);
  }
  bool Review(const AE::PEQ::Output& output, const AE::PEQ::Preview& view, bool offer)
  {
    ++previews;
    inspect = !offer;
    EXPECT_EQ(output.layout.size(), view.profile.channels.size());
    for (size_t i = 0; i < std::min(output.layout.size(), view.profile.channels.size()); ++i)
      EXPECT_EQ(output.layout[i], view.profile.channels[i].speaker);
    if (interrupt)
      interrupt();
    return apply;
  }
};
} // namespace

TEST(AudioMix, EqualizerRequiresCurrentPreview)
{
  Opening sink;
  CPcmControl control(sink);
  auto format = Stereo(AE_FMT_FLOAT);
  sink.Set(1, format);
  control.Publish(format, format, AE_QUALITY_MID, 10);
  const auto output = control.Bind(0);
  ASSERT_TRUE(output);
  LocalPicker ui(control);
  const auto edit = [&] { AE::PEQ::EDITOR::Edit(ui, *output); };
  ui.choice = Action::UNDO;
  edit();
  EXPECT_EQ(std::vector<Action>{Action::IMPORT}, ui.actions);
  EXPECT_EQ(0, ui.changed);
  EXPECT_EQ(0, ui.loads);

  ui.choice = Action::IMPORT;
  ui.cancelRead = true;
  edit();
  ASSERT_TRUE(ui.last);
  EXPECT_FALSE(control.Cancel(ui.last));
  EXPECT_FALSE(control.Pending());
  EXPECT_EQ(0, ui.previews);
  ui.cancelRead = false;
  ui.apply = false;
  edit();
  EXPECT_EQ(1, ui.previews);
  EXPECT_FALSE(control.Selected(0));
  EXPECT_FALSE(control.Pending());
  EXPECT_FALSE(control.Cancel(ui.last));
  ui.apply = true;
  edit();
  ASSERT_EQ(2, ui.previews);
  const auto first = control.Selected(0);
  ASSERT_TRUE(first);
  EXPECT_DOUBLE_EQ(-6, first->profile.channels.at(0).preDb);
  EXPECT_EQ(1u, first->profile.channels.at(0).effects.size());
  EXPECT_EQ(0u, first->profile.channels.at(1).effects.size());

  ui.choice = Action::INSPECT;
  edit();
  EXPECT_TRUE(ui.inspect);
  EXPECT_EQ(first, control.Selected(0));
  EXPECT_EQ(3, ui.loads);
  ui.choice = Action::IMPORT;
  ui.contents = "Channel: R\nPreamp: -9 dB";
  edit();
  auto second = control.Selected(0);
  ASSERT_TRUE(second);
  EXPECT_NE(first, second);
  EXPECT_DOUBLE_EQ(-9, second->profile.channels.at(1).preDb);
  ui.contents = "Channel: R\nPreamp: -9 dB\nBogus";
  edit();
  EXPECT_EQ(1, ui.reports);
  EXPECT_EQ(second, control.Selected(0));
  EXPECT_FALSE(control.Cancel(ui.last));
  // A file that changes nothing is neither applied nor taken for a failure.
  const int previews = ui.previews;
  ui.contents = "Preamp: 0 dB\nFilter: OFF PK Fc 100 Hz Gain 3 dB Q 1";
  edit();
  EXPECT_EQ(1, ui.neutral);
  EXPECT_EQ(previews, ui.previews);
  EXPECT_EQ(1, ui.reports);
  EXPECT_EQ(second, control.Selected(0));
  ui.choice = Action::UNDO;
  edit();
  EXPECT_EQ(first, control.Selected(0));
  ui.choice = Action::DISABLE;
  edit();
  EXPECT_FALSE(control.Selected(0));
  ui.choice = Action::UNDO;
  edit();
  EXPECT_EQ((std::vector<Action>{Action::IMPORT, Action::UNDO}), ui.actions);
  EXPECT_EQ(first, control.Selected(0));
  EXPECT_EQ(0, ui.changed);
}

TEST(AudioMix, EqualizerRejectsLateResults)
{
  for (int change = 0; change < 3; ++change)
  {
    SCOPED_TRACE(change);
    Opening sink;
    CPcmControl control(sink);
    auto format = Stereo(AE_FMT_FLOAT);
    sink.Set(101, format);
    control.Publish(format, format, AE_QUALITY_MID, 10);
    const auto output = control.Bind(0);
    ASSERT_TRUE(output);
    LocalPicker ui(control);
    ui.interrupt = [&] {
      if (!change)
        ui.current = false; // A different profile directory even with the same account.
      else if (change == 1)
        control.LeaveProfile();
      else
        sink.Set(102, format);
    };
    AE::PEQ::EDITOR::Edit(ui, *output);
    EXPECT_EQ(1, ui.previews);
    EXPECT_EQ(1, ui.changed);
    EXPECT_EQ(0, ui.reports);
    EXPECT_FALSE(control.Selected(0));
    EXPECT_FALSE(control.Cancel(ui.last));
    ASSERT_TRUE(control.Bind(0));
    EXPECT_FALSE(control.Selected(0));
    EXPECT_FALSE(control.CanUndo(0));
  }
}

TEST(AudioMix, ImportBelongsToOneAccountAndOpening)
{
  Opening sink;
  CPcmControl owner(sink);
  auto format = Stereo(AE_FMT_FLOAT);
  sink.Set(1, format);
  EXPECT_FALSE(owner.Bind(0));
  owner.Publish(format, format, AE_QUALITY_MID, 10);
  EXPECT_FALSE(owner.Bind(-1));
  const auto route = owner.Bind(0);
  ASSERT_TRUE(route);
  EXPECT_EQ(1u, route->opening);
  EXPECT_EQ(48000u, route->sampleRate);
  EXPECT_EQ((std::vector<AEChannel>{AE_CH_FL, AE_CH_FR}), route->layout);
  const auto ticket = owner.Begin(0);
  const auto file = ReadChoice(ticket);
  auto* preview = std::get_if<AE::PEQ::Import::Candidate>(&file);
  ASSERT_TRUE(preview);
  EXPECT_FALSE(owner.Confirm(1, ticket, *preview));
  EXPECT_FALSE(owner.Pending());
  ASSERT_TRUE(owner.Bind(1));
  EXPECT_FALSE(owner.Confirm(1, ticket, *preview));
  ASSERT_TRUE(owner.Bind(0));
  EXPECT_FALSE(owner.Confirm(0, ticket, *preview));
  auto queued = owner.Begin(0);
  auto old = ReadChoice(queued);
  auto* prior = std::get_if<AE::PEQ::Import::Candidate>(&old);
  ASSERT_TRUE(prior);
  sink.Set(2, format);
  EXPECT_FALSE(owner.Confirm(0, queued, *prior));
  EXPECT_FALSE(owner.Begin(0));
  ASSERT_TRUE(owner.Bind(0));
  EXPECT_FALSE(owner.Confirm(0, queued, *prior));
  ASSERT_TRUE(ApplyChoice(owner));
  EXPECT_FALSE(owner.Selected(1));
  EXPECT_FALSE(owner.Disable(1));
  EXPECT_FALSE(owner.Undo(1));
  EXPECT_TRUE(owner.Selected(0));
  EXPECT_TRUE(owner.CanUndo(0));
  owner.Unbind();
  EXPECT_FALSE(owner.Selected(0));
  EXPECT_FALSE(owner.CanUndo(0));
  ASSERT_TRUE(owner.Bind(0));
  EXPECT_FALSE(owner.Undo(0));
  EXPECT_FALSE(owner.Selected(0));
}

TEST(AudioMix, OnlyAUsablePcmRouteAcceptsAChoice)
{
  Opening sink;
  CPcmControl owner(sink);
  const auto format = Stereo(AE_FMT_FLOATP);
  owner.Publish(format, format, AE_QUALITY_MID, 10);
  EXPECT_FALSE(owner.Bind(0));
  auto other = format;
  other.m_sampleRate = 44100;
  sink.Set(3, other);
  EXPECT_FALSE(owner.Bind(0));
  other = format;
  other.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_5_1);
  sink.Set(4, other);
  EXPECT_FALSE(owner.Bind(0));
  sink.Set(5, format);
  ASSERT_TRUE(owner.Bind(0));
  ASSERT_TRUE(ApplyChoice(owner));
  const auto original = owner.Selected(0);
  ASSERT_TRUE(original);
  owner.Publish(format, format, AE_QUALITY_MID, 10);
  EXPECT_EQ(original, owner.Selected(0));
  EXPECT_FALSE(ApplyChoice(owner, 0, "Preamp: 0 dB"));
  EXPECT_EQ(original, owner.Selected(0));
  ASSERT_TRUE(owner.Disable(0));
  EXPECT_FALSE(owner.Selected(0));
  ASSERT_TRUE(owner.Undo(0));
  EXPECT_EQ(original, owner.Selected(0));
  EXPECT_FALSE(owner.Undo(0));
  auto raw = format;
  raw.m_dataFormat = AE_FMT_RAW;
  owner.Publish(format, raw, AE_QUALITY_MID, 10);
  EXPECT_FALSE(owner.Selected(0));
  EXPECT_FALSE(owner.Bind(0));
  owner.Publish(format, format, AE_QUALITY_MID, 10);
  EXPECT_FALSE(owner.Selected(0));
  ASSERT_TRUE(owner.Bind(0));
  EXPECT_FALSE(owner.CanUndo(0));
  owner.Withdraw();
  EXPECT_FALSE(owner.Begin(0));
}

TEST(AudioMix, SwitchingProfilesRevokesQueuedSound)
{
  auto format = Stereo(AE_FMT_FLOAT);
  Opening sink;
  sink.Set(7, format);
  Mixer mixer;
  CActiveAEBufferPool pool(format);
  Input first(format, 1, mixer);
  Input second(format, 2, mixer);
  ASSERT_TRUE(pool.Create(10));
  ASSERT_TRUE(mixer.Prepare(format, first, second));
  second.Park();
  auto& owner = mixer.Controls(sink);
  owner.Publish(format, format, AE_QUALITY_MID, 10);
  ASSERT_TRUE(owner.Bind(0));
  ASSERT_TRUE(ApplyChoice(owner));
  ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
  auto* out = mixer.Step();
  ASSERT_TRUE(out);
  EXPECT_NEAR(FIRST * std::pow(10.0, -0.3), Sample(out->ForPcmWrite(7), 0, 0), 1.e-7);
  EXPECT_FALSE(owner.Pending());
  ASSERT_TRUE(owner.Bind(9));
  EXPECT_EQ(out->pkt.get(), &out->ForPcmWrite(7));
  ASSERT_TRUE(ApplyChoice(owner, 9, "Channel: R\nPreamp: -12 dB"));
  ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), SECOND));
  auto* other = mixer.Step();
  ASSERT_TRUE(other);
  EXPECT_EQ(SECOND, Sample(other->ForPcmWrite(7), 0, 0));
  EXPECT_NEAR(SECOND * std::pow(10.0, -0.6), Sample(other->ForPcmWrite(7), 0, 1), 1.e-7);
  ASSERT_TRUE(owner.Disable(9));
  EXPECT_EQ(other->pkt.get(), &other->ForPcmWrite(7));
  for (int i = 0; i < 8; ++i)
  {
    ASSERT_TRUE(ApplyChoice(owner, 9));
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
    auto* dry = mixer.Step();
    ASSERT_TRUE(dry);
    EXPECT_EQ(dry->pkt.get(), &dry->ForPcmWrite(7));
    dry->Return();
  }
  EXPECT_TRUE(owner.Pending());
  out->Return();
  other->Return();
  ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
  auto* current = mixer.Step();
  ASSERT_TRUE(current);
  EXPECT_NEAR(FIRST * std::pow(10.0, -0.3), Sample(current->ForPcmWrite(7), 0, 0), 1.e-7);
  EXPECT_FALSE(owner.Pending());
  owner.Unbind();
  EXPECT_EQ(current->pkt.get(), &current->ForPcmWrite(7));
  current->Return();
}

// The device still has to play what was mixed with the version in use. The
// original of those packets can be much louder than both versions.
TEST(AudioMix, ReplacingAFilterKeepsWhatIsQueued)
{
  for (const bool twice : {false, true})
  {
    auto format = Stereo(AE_FMT_FLOAT);
    Opening sink;
    sink.Set(7, format);
    Mixer mixer;
    CActiveAEBufferPool pool(format);
    Input first(format, 1, mixer);
    Input second(format, 2, mixer);
    ASSERT_TRUE(pool.Create(10));
    ASSERT_TRUE(mixer.Prepare(format, first, second));
    second.Park();
    auto& owner = mixer.Controls(sink);
    owner.Publish(format, format, AE_QUALITY_MID, 10);
    ASSERT_TRUE(owner.Bind(0));
    ASSERT_TRUE(ApplyChoice(owner, 0, "Preamp: -20 dB"));
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
    auto* queued = mixer.Step();
    ASSERT_TRUE(queued);
    // An answer that the mixer never took does not count as the version in use.
    if (twice)
      ASSERT_TRUE(ApplyChoice(owner, 0, "Preamp: -3 dB"));
    ASSERT_TRUE(ApplyChoice(owner, 0, "Preamp: -26 dB"));
    EXPECT_NEAR(FIRST * std::pow(10.0, -1.0), Sample(queued->ForPcmWrite(7), 0, 0), 1.e-7);
    ASSERT_TRUE(first.Queue(pool.GetFreeBuffer(), FIRST));
    auto* next = mixer.Step();
    ASSERT_TRUE(next);
    EXPECT_NEAR(FIRST * std::pow(10.0, -1.3), Sample(next->ForPcmWrite(7), 0, 0), 1.e-7);
    EXPECT_NEAR(FIRST * std::pow(10.0, -1.0), Sample(queued->ForPcmWrite(7), 0, 0), 1.e-7);
    // Turning the equalizer off or signing out withdraws both at once.
    if (twice)
      ASSERT_TRUE(owner.Disable(0));
    else
      owner.LeaveProfile();
    EXPECT_EQ(queued->pkt.get(), &queued->ForPcmWrite(7));
    EXPECT_EQ(next->pkt.get(), &next->ForPcmWrite(7));
    queued->Return();
    next->Return();
  }
}

// The integer output limits a decoded peak above full scale. It must not
// return the rest of the period to the level before the preamp.
TEST(AudioMix, DecodedPeaksKeepTheFilter)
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
    auto effect = Profile(format, sink);
    ASSERT_TRUE(effect);
    mixer.Effect(std::move(effect));
    for (const float peak : {FIRST, 1.25f, 2.5f})
    {
      auto* src = pool.GetFreeBuffer();
      ASSERT_TRUE(first.Queue(src, FIRST));
      auto& packet = *src->pkt;
      for (int ch = 0; ch < 2; ++ch)
        reinterpret_cast<float*>(packet.data[ch % packet.planes])[(2 * 40 + ch) / packet.planes] =
            peak;
      auto* out = mixer.Step();
      ASSERT_TRUE(out);
      ASSERT_TRUE(out->HasPcmPair()) << "peak " << peak;
      const auto* samples = reinterpret_cast<const int16_t*>(out->ForPcmWrite(17).data[0]);
      for (int i = 0; i < FRAMES; ++i)
      {
        const double value = i == 40 ? peak : FIRST;
        ASSERT_NEAR(std::min(32767.0, 32768 * value * std::pow(10.0, -0.3)), samples[2 * i], 1);
        ASSERT_NEAR(std::min(32767.0, 32768 * value), samples[2 * i + 1], 1);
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
  auto effect = Profile(format, format, "Filter: ON PK Fc 1000 Hz Gain 6 dB Q 1");
  ASSERT_TRUE(effect);
  mixer.Effect(std::move(effect));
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
    ASSERT_TRUE(out->HasPcmPair());
    for (int i = 0; i < FRAMES && block >= 20; ++i)
      loudest = std::max(loudest, std::abs(Sample(out->ForPcmWrite(17), i, 0)));
    out->Return();
  }
  EXPECT_NEAR(1, loudest, 0.005);
}

extern IAE* g_testActiveAE;

TEST(AudioMix, LoginCannotReuseAnUnfinishedImport)
{
  auto format = Stereo(AE_FMT_FLOAT);
  Opening sink;
  sink.Set(31, format);
  Mixer mixer;
  auto& owner = mixer.Controls(sink);
  owner.Publish(format, format, AE_QUALITY_MID, 10);
  ASSERT_TRUE(owner.Bind(0));
  ASSERT_TRUE(ApplyChoice(owner));
  auto ticket = owner.Begin(0);
  auto file = ReadChoice(ticket);
  const auto* preview = std::get_if<AE::PEQ::Import::Candidate>(&file);
  ASSERT_TRUE(preview);
  auto* previous = g_testActiveAE;
  g_testActiveAE = &mixer;
  AE::PEQ::LeaveProfile();
  g_testActiveAE = previous;
  EXPECT_FALSE(owner.Selected(0));
  EXPECT_FALSE(owner.CanUndo(0));
  EXPECT_FALSE(owner.Confirm(0, ticket, *preview));
  ASSERT_TRUE(owner.Bind(0));
  EXPECT_FALSE(owner.Confirm(0, ticket, *preview));
  EXPECT_FALSE(owner.CanUndo(0));
  EXPECT_FALSE(owner.Selected(0));
  EXPECT_TRUE(ApplyChoice(owner));
  EXPECT_TRUE(owner.Selected(0));
}
