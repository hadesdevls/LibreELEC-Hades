// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Drive the sink's real protocol, state machine, packet pools, packer and statistics, one message
// at a time. The device can fail on an exact write, without a race against the engine's feeder.
#include "engine.h"

namespace
{
using namespace ActiveAE;
using Control = CSinkControlProtocol;
using Data = CSinkDataProtocol;
constexpr double GAP_MS = 640.0;

struct Stats : CEngineStats
{
  int Pending() const { return m_bufferedSamples; }
  bool Stopped() const { return m_sinkStopped; }
  bool Held() const { return m_silenceHeld; }
  double Own() const { return m_sinkOwnPending; }
  double Primes() const { return m_sinkPrimes; }
  auto Started() const { return m_sinkStartedAt; }
};

// An early failure and a real short write are deliberately different cases. In the former, even
// a successful AddPackets on the failed handle loses the sound when that handle is closed.
struct Trace
{
  Stats stats;
  enum class Fault { NONE, ERROR, ZERO, ALWAYS, NO_OPEN, NEW_FORMAT, GAP_AGAIN, MID_GAP, SHORT };
  Fault fault{Fault::NONE};
  int opens{0}, closes{0}, drains{0}, afterFailure{0}, failures{0}, zeroes{0};
  unsigned int partial{0};
  std::vector<std::pair<int, int>> heard;
  std::vector<unsigned int> leading;
  std::function<void()> onError;
  std::function<void()> onPacket;
  bool redirect{false};
  SteadyClock::time_point failedAt;
};

struct Output : IAESink
{
  explicit Output(Trace& t) : trace(t) {}
  const char* GetName() override { return "DIRECTED"; }
  bool Initialize(AEAudioFormat& format, std::string& device) override
  {
    ++trace.opens;
    if (trace.redirect)
      device = "other"; // Same format and requested name, different endpoint.
    if (trace.failures)
    {
      EXPECT_TRUE(trace.stats.Stopped());
      EXPECT_DOUBLE_EQ(trace.stats.Own(), 0);
      EXPECT_GT(trace.stats.Primes(), 0);
      if (trace.fault == Trace::Fault::NO_OPEN)
        return false;
      if (trace.fault == Trace::Fault::NEW_FORMAT)
        format.m_sampleRate = 44100;
    }
    raw = format.m_dataFormat == AE_FMT_RAW;
    format.m_dataFormat = raw ? AE_FMT_S16NE : AE_FMT_FLOAT;
    // One complete E-AC-3 burst or 4 ms of stereo PCM fits in a period.
    format.m_frames = raw ? 6144 : 192;
    format.m_frameSize = raw ? 4 : 8;
    rate = format.m_sampleRate;
    trace.leading.push_back(0);
    return true;
  }
  void Deinitialize() override { ++trace.closes; }
  double GetCacheTotal() override { return 1; }
  void GetDelay(AEDelayStatus& status) override { status.SetDelay(queued); }
  void Drain() override
  {
    EXPECT_FALSE(failed);
    ++trace.drains;
    queued = 0;
  }
  unsigned int AddPackets(uint8_t** data, unsigned int frames, unsigned int offset) override
  {
    using Fault = Trace::Fault;
    if (failed)
      ++trace.afterFailure;
    const uint8_t* bytes = *data + offset * (raw ? 4 : 8);
    const int id = raw ? (frames >= 3 && (bytes[4] & 31) == 21 ? bytes[8] : 0) : bytes[0];
    const auto fault = trace.fault;
    if (fault == Fault::SHORT && offset)
    {
      // Keep the original base, offer only the tail, and account for PCM frames immediately.
      // The carrier is counted as one packet until the whole burst has been accepted.
      EXPECT_EQ(*data, firstBase);
      EXPECT_EQ(offset, trace.partial);
      EXPECT_EQ(frames, trace.partial);
      EXPECT_EQ(trace.stats.Pending(), raw ? 2 : 144);
      EXPECT_EQ(trace.stats.Stopped(), raw);
    }
    if (!failed && (fault == Fault::ALWAYS ||
                    (fault == Fault::GAP_AGAIN && (!trace.failures || queued > 0)) ||
                    (fault == Fault::SHORT && offset > 0) ||
                    (fault == Fault::MID_GAP && !trace.failures && queued > 0) ||
                    (fault != Fault::NONE && fault != Fault::SHORT && fault != Fault::MID_GAP &&
                     !trace.failures)))
    {
      const bool zero = fault == Fault::ZERO;
      if (zero && ++trace.zeroes < 5)
        return 0;
      ++trace.failures;
      trace.failedAt = SteadyClock::now();
      failed = true;
      if (trace.onError)
        trace.onError();
      return zero ? 0 : frames + 1;
    }
    if (id)
    {
      if (trace.onPacket)
        trace.onPacket();
      trace.heard.emplace_back(trace.opens, id);
      if (fault == Fault::SHORT && !trace.partial)
      {
        firstBase = *data;
        trace.partial = frames / 2;
        frames = trace.partial;
      }
    }
    else
      trace.leading.back() += frames;
    queued += static_cast<double>(frames) / rate;
    return frames;
  }

  Trace& trace;
  const uint8_t* firstBase{nullptr};
  bool raw{false}, failed{false};
  unsigned int rate{0};
  double queued{0};
};

class BeforeSample : public testing::Test, public CActiveAESink
{
protected:
  using Fault = Trace::Fault;
  using Heard = std::vector<std::pair<int, int>>;
  BeforeSample() : CActiveAESink(nullptr) {}
  void TearDown() override
  {
    CloseSink(false);
    AE::CAESinkFactory::ClearSinks();
  }
  void Step(Actor::Protocol& port)
  {
    Actor::Message* msg = nullptr;
    ASSERT_TRUE(port.ReceiveOutMessage(&msg));
    int turns = 0;
    do
    {
      m_bStateMachineSelfTrigger = false;
      StateMachine(msg->signal, &port, msg);
      CountPriming();
    } while (m_bStateMachineSelfTrigger && ++turns < 5);
    msg->Release();
    ASSERT_FALSE(m_bStateMachineSelfTrigger) << "unbounded self-trigger";
  }
  void Send(Actor::Protocol& port, int signal, const void* data = nullptr, size_t size = 0)
  {
    ASSERT_TRUE(port.SendOutMessage(signal, data, size));
    Step(port);
  }
  void Answer(Actor::Protocol& port, int signal, CSampleBuffer* packet = nullptr)
  {
    Actor::Message* msg = nullptr;
    ASSERT_TRUE(port.ReceiveInMessage(&msg));
    EXPECT_EQ(msg->signal, signal);
    if (packet && msg->signal == signal)
    {
      CSampleBuffer* returned = nullptr;
      if (msg->data)
        memcpy(&returned, msg->data, sizeof(returned));
      EXPECT_EQ(returned, packet);
      if (returned == packet)
        returned->Return();
    }
    msg->Release();
  }
  void Open(bool passthrough)
  {
    AE::CAESinkFactory::ClearSinks();
    AE::AESinkRegEntry driver;
    driver.sinkName = "DIRECTED";
    driver.createFunc = [this](std::string& device, AEAudioFormat& format) -> std::unique_ptr<IAESink>
    {
      auto out = std::make_unique<Output>(t);
      if (!out->Initialize(format, device))
        return nullptr;
      return out;
    };
    AE::CAESinkFactory::RegisterSink(driver);
    // The initial state is the root. CONFIGURE enters IDLE, as on the sink's thread.
    m_state = 0;
    m_extAppFocused = true;
    m_streamNoise = false;
    m_extSilenceTimeout = 0ms;
    raw = passthrough;
    const std::string device = "DIRECTED:dev";
    SinkConfig config{};
    config.stats = &t.stats;
    config.device = &device;
    auto& f = config.format;
    f.m_sampleRate = 48000;
    f.m_dataFormat = raw ? AE_FMT_RAW : AE_FMT_FLOAT;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    f.m_frames = 192;
    f.m_frameSize = 8;
    if (raw)
    {
      f.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_EAC3;
      f.m_streamInfo.m_sampleRate = 48000;
      f.m_streamInfo.m_channels = 2;
      f.m_streamInfo.m_repeat = 1;
    }
    t.stats.Reset(48000, !raw);
    t.stats.SetCurrentSinkFormat(f);
    Send(m_controlPort, Control::CONFIGURE, &config, sizeof(config));
    Answer(m_controlPort, Control::ACC);
    ASSERT_TRUE(m_sink);
    ASSERT_EQ(t.opens, 1);
    ASSERT_EQ(NeedIecPack(), raw);
    EXPECT_FALSE(MatchesPcmOpening(0));
    auto opening = PcmOpening();
    ASSERT_EQ(static_cast<bool>(opening), !raw);
    if (opening)
    {
      EXPECT_TRUE(MatchesPcmOpening(opening->generation));
      EXPECT_EQ(opening->sampleRate, f.m_sampleRate);
      EXPECT_TRUE(opening->channels == f.m_channelLayout);
      EXPECT_TRUE(opening->MatchesRoute("DIRECTED:dev", "DIRECTED:dev"));
    }
    pool = std::make_unique<CActiveAEBufferPool>(f);
    ASSERT_TRUE(pool->Create(0));
  }
  void Resume()
  {
    const bool yes = true;
    Send(m_controlPort, Control::STREAMING, &yes, sizeof(yes));
    at = SteadyClock::now();
    SinkResumeGap gap{GAP_MS, at};
    Send(m_controlPort, Control::RESUMEGAP, &gap, sizeof(gap));
  }
  CSampleBuffer* Queue(int id, bool pause = false)
  {
    auto* packet = pool->GetFreeBuffer();
    auto& p = *packet->pkt;
    p.nb_samples = id ? 96 : 0;
    p.pause_burst_ms = pause ? 32.0 : 0.0;
    memset(p.data[0], id, p.nb_samples * (raw ? 1 : 8));
    t.stats.AddSamples(raw ? (id || pause) : p.nb_samples, {});
    EXPECT_TRUE(m_dataPort.SendOutMessage(Data::SAMPLE, &packet, sizeof(packet)));
    return packet;
  }
  void Done(int drained)
  {
    Send(m_dataPort, Data::DRAIN);
    Answer(m_dataPort, Data::ACC);
    EXPECT_EQ(t.drains, drained);
    Actor::Message* msg = nullptr;
    while (m_dataPort.ReceiveInMessage(&msg))
    {
      ADD_FAILURE() << "extra reply " << msg->signal;
      msg->Release();
    }
    EXPECT_EQ(t.stats.Pending(), 0);
    EXPECT_DOUBLE_EQ(t.stats.Own(), 0);
    EXPECT_FALSE(t.stats.Held());
    EXPECT_FALSE(m_resumeGap);
    EXPECT_TRUE(t.stats.Stopped());
    EXPECT_EQ(t.afterFailure, 0);
    EXPECT_EQ(pool->m_allSamples.size(), pool->m_freeSamples.size());
  }

  void Recover(bool passthrough, Fault fault, bool resume, bool suspended = false)
  {
    ASSERT_NO_FATAL_FAILURE(Open(passthrough));
    // Both packets are prepared for the original handle. Check at the first write and the
    // next, even when only the silence failed and the same SAMPLE is dispatched again.
    const auto before = PcmOpening();
    t.onPacket = [this, before]
    {
      auto current = PcmOpening();
      ASSERT_EQ(static_cast<bool>(current), !raw);
      if (before && current)
      {
        EXPECT_EQ(MatchesPcmOpening(before->generation), t.opens == 1);
        EXPECT_TRUE(MatchesPcmOpening(current->generation));
        EXPECT_TRUE(current->MatchesRoute("DIRECTED:dev",
                                          t.redirect ? "DIRECTED:other" : "DIRECTED:dev"));
        EXPECT_TRUE(before->MatchesRoute("DIRECTED:dev", "DIRECTED:dev"));
      }
    };
    if (suspended)
    {
      t.redirect = !raw;
      StateMachine(Control::TIMEOUT, nullptr, nullptr);
      CountPriming();
      ASSERT_FALSE(m_sink);
      EXPECT_FALSE(PcmOpening());
      if (before)
        EXPECT_FALSE(MatchesPcmOpening(before->generation));
    }
    if (resume)
      Resume();
    const int writesTo = 1 + suspended + (fault != Fault::NONE);
    t.fault = fault;
    if (resume && fault != Fault::MID_GAP)
      t.onError = [this]
      {
        EXPECT_TRUE(t.stats.Stopped()) << "a failed first write cannot start the clock";
        EXPECT_EQ(t.stats.Started(), SteadyClock::time_point{});
      };
    AEDelayStatus status;
    t.stats.GetDelayHoldingSilence(status);
    auto* first = Queue(65);
    auto* second = Queue(66);
    Step(m_dataPort);
    Answer(m_dataPort, Data::RETURNSAMPLE, first);
    EXPECT_EQ(t.stats.Pending(), raw ? 1 : 96);
    EXPECT_FALSE(t.stats.Held());
    EXPECT_FALSE(t.stats.Stopped());
    EXPECT_EQ(t.opens, writesTo);
    EXPECT_EQ(t.closes, writesTo - 1);
    EXPECT_EQ(t.failures, fault == Fault::NONE ? 0 : 1);
    EXPECT_EQ(t.zeroes, fault == Fault::ZERO ? 5 : 0);
    EXPECT_EQ(t.heard, (Heard{{writesTo, 65}}));
    ASSERT_FALSE(t.leading.empty());
    if (resume)
    {
      // Subtract the new period from the original gap, and account for time spent retrying.
      const auto rate = raw ? 192 : 48;
      const auto elapsed = std::chrono::duration<double, std::milli>(SteadyClock::now() - at).count();
      const auto leading = t.leading.back();
      const double lost = t.failures
                              ? std::chrono::duration<double, std::milli>(t.failedAt - at).count()
                              : 0;
      EXPECT_GE(leading + 1, (GAP_MS - elapsed) * rate);
      EXPECT_LE(leading, (GAP_MS - lost) * rate + 1);
      EXPECT_GT(leading, raw ? 6144u : 192u);
    }
    else
      EXPECT_EQ(t.leading.back(), raw ? 6144u : 192u);
    Step(m_dataPort);
    Answer(m_dataPort, Data::RETURNSAMPLE, second);
    EXPECT_EQ(t.heard, (Heard{{writesTo, 65}, {writesTo, 66}}));
    Done(1);
  }
  void Stop(Fault fault, bool passthrough, bool active = false)
  {
    ASSERT_NO_FATAL_FAILURE(Open(passthrough));
    if (active)
    {
      auto* prior = Queue(64);
      Step(m_dataPort);
      Answer(m_dataPort, Data::RETURNSAMPLE, prior);
      ASSERT_EQ(t.heard, (Heard{{1, 64}}));
      ASSERT_FALSE(t.stats.Stopped());
      t.heard.clear();
      Resume();
    }
    const auto started = t.stats.Started();
    t.fault = fault;
    AEDelayStatus status;
    t.stats.GetDelayHoldingSilence(status);
    auto* first = Queue(65);
    auto* second = Queue(66);
    Step(m_dataPort);
    Answer(m_dataPort, Data::OPENFAILED);
    Answer(m_dataPort, Data::RETURNSAMPLE, first);
    EXPECT_EQ(t.stats.Pending(), raw ? 1 : 96);
    EXPECT_TRUE(t.stats.Stopped());
    EXPECT_DOUBLE_EQ(t.stats.Primes(), 0);
    if (fault != Fault::GAP_AGAIN) // Here the new handle accepts its first period.
      EXPECT_EQ(t.stats.Started(), started);
    EXPECT_FALSE(t.stats.Held());
    EXPECT_FALSE(m_sink);
    EXPECT_FALSE(PcmOpening());
    Step(m_dataPort);
    Answer(m_dataPort, Data::RETURNSAMPLE, second);
    EXPECT_EQ(t.opens, 2);
    EXPECT_EQ(t.failures, (fault == Fault::ALWAYS || fault == Fault::GAP_AGAIN) ? 2 : 1);
    EXPECT_EQ(t.closes, fault == Fault::NO_OPEN ? 1 : 2);
    EXPECT_TRUE(t.heard.empty());
    Done(0); // in particular, zero pending before any engine reset
    t.stats.Reset(48000, !raw);
    EXPECT_EQ(t.stats.Pending(), 0);
  }

  void ShortWrite(bool passthrough)
  {
    ASSERT_NO_FATAL_FAILURE(Open(passthrough));
    const bool yes = true;
    Send(m_controlPort, Control::STREAMING, &yes, sizeof(yes));
    t.fault = Fault::SHORT;
    auto* first = Queue(65);
    auto* second = Queue(66);
    Step(m_dataPort);
    Answer(m_dataPort, Data::RETURNSAMPLE, first);
    EXPECT_EQ(t.partial, raw ? 3072u : 48u);
    EXPECT_EQ(t.failures, 1);
    EXPECT_EQ(t.stats.Pending(), raw ? 1 : 96);
    EXPECT_TRUE(t.stats.Stopped());
    EXPECT_EQ(t.opens, 1);
    EXPECT_FALSE(m_sink);
    EXPECT_FALSE(PcmOpening());
    AEDelayStatus delay;
    t.stats.GetDelay(delay);
    EXPECT_NEAR(delay.delay, raw ? 0.064 : 0.006, 1e-9);
    Step(m_dataPort);
    Answer(m_dataPort, Data::RETURNSAMPLE, second);
    EXPECT_EQ(t.heard, (Heard{{1, 65}, {2, 66}}));
    Done(1);
  }

  SteadyClock::time_point at;
  Trace t;
  bool raw{false};
  std::unique_ptr<CActiveAEBufferPool> pool;
};

TEST_F(BeforeSample, HealthyPcm) { Recover(false, Fault::NONE, false); }
TEST_F(BeforeSample, HealthyBursts) { Recover(true, Fault::NONE, true); }
TEST_F(BeforeSample, PcmGap) { Recover(false, Fault::ZERO, true); }
TEST_F(BeforeSample, BurstGap) { Recover(true, Fault::ERROR, true); }
TEST_F(BeforeSample, MidGap) { Recover(true, Fault::MID_GAP, true); }
TEST_F(BeforeSample, Idle) { Recover(true, Fault::ZERO, false); }
TEST_F(BeforeSample, Reopened) { Recover(false, Fault::ERROR, false, true); }
TEST_F(BeforeSample, NeverStarted) { Stop(Fault::ALWAYS, false); }
TEST_F(BeforeSample, Stopped) { Stop(Fault::ALWAYS, true, true); }
TEST_F(BeforeSample, SecondGapFailed) { Stop(Fault::GAP_AGAIN, false, true); }
TEST_F(BeforeSample, ReopenFailed) { Stop(Fault::NO_OPEN, true); }
TEST_F(BeforeSample, ChangedFormat) { Stop(Fault::NEW_FORMAT, false); }

TEST_F(BeforeSample, NoReplayAfterShortWrite) { ShortWrite(false); }
TEST_F(BeforeSample, NoReplayOfShortBurst) { ShortWrite(true); }

TEST_F(BeforeSample, SyncDrop)
{
  ASSERT_NO_FATAL_FAILURE(Open(true));
  t.fault = Fault::ERROR;
  auto* skipped = Queue(0);
  auto* second = Queue(66);
  Step(m_dataPort);
  Answer(m_dataPort, Data::RETURNSAMPLE, skipped);
  EXPECT_EQ(t.stats.Pending(), 1);
  EXPECT_EQ(t.opens, 2);
  EXPECT_TRUE(t.heard.empty());
  Step(m_dataPort);
  Answer(m_dataPort, Data::RETURNSAMPLE, second);
  EXPECT_EQ(t.heard, (Heard{{2, 66}}));
  Done(1);
}

TEST_F(BeforeSample, CountPauseButNotSyncDrop)
{
  ASSERT_NO_FATAL_FAILURE(Open(true));
  t.fault = Fault::ALWAYS;
  auto* pause = Queue(0, true);
  auto* skip = Queue(0);
  auto* tail = Queue(66);
  Step(m_dataPort);
  Answer(m_dataPort, Data::OPENFAILED);
  Answer(m_dataPort, Data::RETURNSAMPLE, pause);
  EXPECT_EQ(t.stats.Pending(), 1);
  Step(m_dataPort);
  Answer(m_dataPort, Data::RETURNSAMPLE, skip);
  EXPECT_EQ(t.stats.Pending(), 1);
  Step(m_dataPort);
  Answer(m_dataPort, Data::RETURNSAMPLE, tail);
  EXPECT_TRUE(t.heard.empty());
  Done(0);
}

TEST_F(BeforeSample, PauseWhilePriming)
{
  ASSERT_NO_FATAL_FAILURE(Open(false));
  t.fault = Fault::ERROR;
  t.onError = [this] { WantHold(); };
  auto* first = Queue(65);
  Step(m_dataPort);
  Answer(m_dataPort, Data::RETURNUNWRITTEN, first);
  EXPECT_EQ(t.heard.size(), 0u);
  EXPECT_EQ(t.closes, 1);
  EXPECT_EQ(t.stats.Pending(), 96); // held, not consumed
  Send(m_controlPort, Control::HOLDPCM);
  Answer(m_controlPort, Control::ACC);
  t.stats.Reset(48000, true); // HoldPcmStream owns the returned packet
  Done(1);
}
} // namespace
