// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The real audio engine (CActiveAE, CActiveAESink, their streams, buffers and threads) on a simulated device
#pragma once
#include "hostcounter.h"
#include "ServiceBroker.h"
#include "cores/AudioEngine/AESinkFactory.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAE.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEStream.h"
#include "cores/AudioEngine/Interfaces/AESink.h"
#include "cores/AudioEngine/Interfaces/AEStream.h"
#include "cores/AudioEngine/Utils/AEStreamData.h"
#include "cores/AudioEngine/Utils/AEUtil.h"
#include "cores/AudioEngine/Utils/PackerMAT.h"
#include "settings/SettingsComponent.h"
#include "utils/log.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

// a file that a test writes: next to the test's own program, in the folder that the harness gives each test
inline std::string TestFile(const std::string& name)
{
  const std::string self = std::filesystem::read_symlink("/proc/self/exe").string();
  return self.substr(0, self.rfind('/') + 1) + name;
}

using namespace std::chrono_literals;
using SteadyClock = std::chrono::steady_clock;

inline double NowMs()
{
  return std::chrono::duration<double, std::milli>(SteadyClock::now().time_since_epoch()).count();
}

// Orders one right after the other, faster and faster than a person gives them: the next one comes while the last
// one is still on its way to the output, before its sound is heard or before its sync is measured
// {ms of sound, ms of pause}
inline const std::vector<std::pair<int, int>> RAPID_PAUSES = {
    {250, 150}, {100, 80}, {100, 80}, {100, 80}, {100, 80}, {120, 90}, {60, 40}, {30, 30}, {15, 15}, {5, 5},
    {0, 0},     {1, 20},   {20, 1},   {100, 10}, {10, 100}, {3, 60},   {60, 3},  {0, 40},  {40, 0},  {33, 33}};
// ms of sound after each seek; 0: the next seek comes before the player has filled its cache again
inline const std::vector<int> RAPID_SEEKS = {400, 150, 0, 60, 30, 0, 0, 250, 10, 100, 0, 50, 20, 0, 80, 120};
// ThreadSanitizer makes each step of the engine several times slower, and its run is there for the races: the times of
// the quick orders have three times the room in it. The run with AddressSanitizer is the one that holds them
#ifdef __SANITIZE_THREAD__
constexpr double SLOWER = 3.0;
#else
constexpr double SLOWER = 1.0;
#endif
// the slowest that an order may take to reach the output, ms (the host loaded: scheduling)
constexpr double REACTION_MAX_MS = 20.0 * SLOWER;

// What the device was given, and when each piece of it plays
struct Piece
{
  double playsAt; // ms
  double ms;
  std::vector<uint8_t> data;
  unsigned rate, frameSize;
  bool raw;
  double writtenAt = 0; // when the device was given it
};

struct Device
{
  std::mutex lock;
  std::condition_variable wake;
  // how it behaves
  std::atomic<int> failOpens{0};
  std::atomic<int> openMs{0};
  std::atomic<int> enumerateMs{0};
  std::atomic<double> bufferMs{200};
  std::atomic<int> periodMs{50};
  std::atomic<double> stepMs{0}; // the position it reports moves in steps of this
  std::atomic<double> hiddenMs{0}; // and it plays this much later than it says
  std::atomic<int> failWrites{0};
  // its first write after a flush lands this much later (ms): the sink's thread switched out on a
  // loaded host
  std::atomic<double> lateAfterFlushMs{0};
  std::atomic<bool> lateNext{false};
  // a flush leaves it what it holds, which plays out, as ALSA (IAESink::Flush() is of the sinks that take the stream
  // unpacked)
  std::atomic<bool> keepsAtFlush{false};
  // how long the next change of its volume keeps the sink (ms), once: what the engine sends it meanwhile waits, as on
  // a host that is late to run its thread (EngineTest::KeepSinkBusy())
  std::atomic<double> busyMs{0};
  // what the sink's thread does as it flushes the device, once, before the sink answers the flush; and until when the
  // next change of its volume keeps the sink then, a second at most (EngineTest::SinkTakesThePauseAfterItsFlush())
  std::function<void()> onFlush; // (under the lock)
  std::function<bool()> busyUntil; // (of the sink's thread)
  // the most room that a write found missing in it (ms), and so waited for in it: a sink that waits
  // for room itself (PCM on an output that gives back, CActiveAESink::WaitForRoom()) leaves none
  // missing
  std::atomic<double> roomWaitMaxMs{0};
  // it gives back what it has not played (as ALSA), but the newest keepMs it holds
  std::atomic<bool> takeBack{true};
  std::atomic<double> keepMs{1.0};
  std::atomic<bool> onlyListed{false}; // it opens under its own name alone, not under any
  std::atomic<bool> alsoListed{false}; // "phones" is in the list too
  bool hdmi = false;
  std::atomic<unsigned> refusesRate{0}; // it opens at 48 kHz instead
  bool acceptPcm16 = false; // otherwise, the simulated device always converts PCM to float
  // it gives back the device with parameters added, as ALSA gives back the name of what it opened
  // ("hdmi:CARD=HDMI,DEV=1,AES0=0x06,AES1=0x82,AES2=0x00,AES3=0x09" for "hdmi:CARD=HDMI,DEV=1")
  std::atomic<bool> renames{false};
  // what it has
  bool open = false;
  AEAudioFormat format;
  int opens = 0, tries = 0, flushes = 0, takenBack = 0;
  std::string device; // the name it was last opened with
  std::vector<std::string> asked; // the name of each open that succeeded
  std::vector<bool> rawOpens; // and whether it was for bursts
  double endsAt = 0; // when what it was given has played
  double flushedAt = 0; // when it was last flushed
  std::vector<Piece> pieces;

  static Device& Get()
  {
    static Device d;
    return d;
  }
  void Clear()
  {
    std::lock_guard<std::mutex> l(lock);
    pieces.clear();
  }
  std::vector<Piece> Pieces()
  {
    std::lock_guard<std::mutex> l(lock);
    return pieces;
  }
  int Opens()
  {
    std::lock_guard<std::mutex> l(lock);
    return opens;
  }
};

// waits until the device has at least that much left to play
inline bool WaitDeviceHolds(double ms)
{
  for (const double end = NowMs() + 2000; NowMs() < end; std::this_thread::sleep_for(std::chrono::milliseconds(1)))
  {
    std::lock_guard<std::mutex> l(Device::Get().lock);
    if (Device::Get().endsAt - NowMs() >= ms)
      return true;
  }
  return false;
}
inline bool Sounds(const Piece& p)
{
  if (p.raw)
  {
    // an IEC 61937 burst with a payload: Pa Pb, and not a pause (type 3) nor zeros
    for (size_t i = 0; i + 6 <= p.data.size(); i += 2)
      if (p.data[i] == 0x72 && p.data[i + 1] == 0xF8 && p.data[i + 2] == 0x1F && p.data[i + 3] == 0x4E)
        return (p.data[i + 4] & 0x1F) != 3;
    return false;
  }
  for (size_t i = 0; i + 4 <= p.data.size(); i += 4)
  {
    float f;
    memcpy(&f, &p.data[i], 4);
    if (std::fabs(f) > 0.01f)
      return true;
  }
  return false;
}

class FakeSink : public IAESink
{
public:
  const char* GetName() override { return m_name; }
  const char* m_name = "FAKE";
  bool Initialize(AEAudioFormat& format, std::string& device) override
  {
    Device& d = Device::Get();
    std::this_thread::sleep_for(std::chrono::milliseconds(d.openMs));
    std::lock_guard<std::mutex> l(d.lock);
    d.tries++;
    if (d.failOpens > 0)
    {
      --d.failOpens;
      return false;
    }
    if (d.onlyListed && device != "dev")
      return false;
    m_raw = format.m_dataFormat == AE_FMT_RAW;
    d.device = device;
    d.asked.push_back(device);
    d.rawOpens.push_back(m_raw);
    if (d.renames)
      device += ",AES0=0x06,AES3=0x02";
    if (m_raw || (d.acceptPcm16 && format.m_dataFormat == AE_FMT_S16NE))
      format.m_dataFormat = AE_FMT_S16NE;
    else
      format.m_dataFormat = AE_FMT_FLOAT;
    if (!m_raw && format.m_sampleRate == d.refusesRate)
      format.m_sampleRate = 48000;
    format.m_frames = format.m_sampleRate * d.periodMs / 1000;
    format.m_frameSize = format.m_channelLayout.Count() * (CAEUtil::DataFormatToBits(format.m_dataFormat) >> 3);
    m_format = format;
    d.format = format;
    d.open = true;
    d.opens++;
    d.endsAt = 0;
    return true;
  }
  void Deinitialize() override
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    d.open = false;
    d.endsAt = 0;
  }
  double GetCacheTotal() override { return Device::Get().bufferMs / 1000; }
  void SetVolume(float) override
  {
    if (const double ms = Device::Get().busyMs.exchange(0); ms > 0)
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms));
    if (const auto until = std::exchange(Device::Get().busyUntil, {}))
      for (const double end = NowMs() + 1000; !until() && NowMs() < end;)
        std::this_thread::sleep_for(std::chrono::microseconds(100));
  }
  unsigned int AddPackets(uint8_t** data, unsigned int frames, unsigned int offset) override
  {
    Device& d = Device::Get();
    if (d.failWrites > 0)
    {
      --d.failWrites;
      return 0;
    }
    const double ms = frames * 1000.0 / m_format.m_sampleRate;
    if (d.lateNext.exchange(false))
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(d.lateAfterFlushMs.load()));
    // waits for room
    for (;;)
    {
      double wait;
      {
        std::lock_guard<std::mutex> l(d.lock);
        wait = d.endsAt - NowMs() + ms - d.bufferMs;
        if (wait > d.roomWaitMaxMs)
          d.roomWaitMaxMs = wait;
      }
      if (wait <= 0)
        break;
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(std::min(wait, 10.0)));
    }
    std::lock_guard<std::mutex> l(d.lock);
    const double now = NowMs();
    const double at = std::max(now, d.endsAt);
    Piece p{at + d.hiddenMs, ms, {}, m_format.m_sampleRate, m_format.m_frameSize, m_raw};
    p.writtenAt = now;
    p.data.assign(data[0] + offset * m_format.m_frameSize, data[0] + (offset + frames) * m_format.m_frameSize);
    d.pieces.push_back(std::move(p));
    d.endsAt = at + ms;
    return frames;
  }
  void GetDelay(AEDelayStatus& status) override
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    double ms = std::max(0.0, d.endsAt - NowMs());
    if (d.stepMs > 0)
      ms = std::ceil(ms / d.stepMs) * d.stepMs;
    status.SetDelay(ms / 1000);
  }
  void Drain() override
  {
    double left;
    {
      Device& d = Device::Get();
      std::lock_guard<std::mutex> l(d.lock);
      left = d.endsAt - NowMs();
    }
    if (left > 0)
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(left));
  }
  // IAESink::CanTakeBack() and TakeBack() of a pause of PCM that keeps its sound,
  // PcmPause.h; not marked override, as the trees before it have neither
  bool CanTakeBack() { return Device::Get().takeBack && !m_raw; }
  unsigned int TakeBack(unsigned int frames)
  {
    Device& d = Device::Get();
    if (!d.takeBack || m_raw || frames == 0)
      return 0;
    std::lock_guard<std::mutex> l(d.lock);
    const double rate = m_format.m_sampleRate;
    const double from = std::max(d.endsAt - frames * 1000.0 / rate, NowMs() + d.keepMs);
    if (from >= d.endsAt)
      return 0;
    const auto taken = static_cast<unsigned int>(std::floor((d.endsAt - from) * rate / 1000 + 1e-6));
    if (taken == 0)
      return 0;
    const double cut = d.endsAt - taken * 1000.0 / rate;
    while (!d.pieces.empty())
    {
      Piece& p = d.pieces.back();
      const double start = p.playsAt - d.hiddenMs;
      if (start >= cut - 1e-6)
      {
        d.pieces.pop_back();
        continue;
      }
      if (start + p.ms > cut)
      {
        const auto keep = static_cast<size_t>(std::lround((cut - start) * p.rate / 1000));
        p.data.resize(keep * p.frameSize);
        p.ms = keep * 1000.0 / p.rate;
      }
      break;
    }
    d.endsAt = cut;
    d.takenBack += static_cast<int>(taken);
    return taken;
  }
  void Flush() override
  {
    Device& d = Device::Get();
    std::unique_lock<std::mutex> l(d.lock);
    d.flushes++;
    d.lateNext = d.lateAfterFlushMs > 0;
    const double now = NowMs();
    d.flushedAt = now;
    if (d.keepsAtFlush)
      return;
    // what had not played never plays
    while (!d.pieces.empty() && d.pieces.back().playsAt >= now)
      d.pieces.pop_back();
    // (nor the rest of what was playing)
    if (!d.pieces.empty())
    {
      Piece& p = d.pieces.back();
      const auto played = static_cast<size_t>((now - p.playsAt) * p.rate / 1000);
      if (p.frameSize && played < p.data.size() / p.frameSize)
      {
        p.data.resize(played * p.frameSize);
        p.ms = played * 1000.0 / p.rate;
      }
    }
    d.endsAt = 0;
    const auto onFlush = std::exchange(d.onFlush, {});
    l.unlock();
    if (onFlush)
      onFlush();
  }

private:
  AEAudioFormat m_format;
  bool m_raw = false;
};

// What a test adds to the device as it is listed (its display's audio data)
inline std::function<void(CAEDeviceInfo&)>& DeviceExtra()
{
  static std::function<void(CAEDeviceInfo&)> extra;
  return extra;
}

inline void FillDevice(AEDeviceInfoList& list, bool)
{
  std::this_thread::sleep_for(std::chrono::milliseconds(Device::Get().enumerateMs));
  CAEDeviceInfo info;
  info.m_deviceName = "dev";
  info.m_displayName = "Fake";
  info.m_deviceType = Device::Get().hdmi ? AE_DEVTYPE_HDMI : AE_DEVTYPE_PCM;
  info.m_channels = CAEChannelInfo(AE_CH_LAYOUT_7_1);
  info.m_sampleRates = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
  info.m_dataFormats = {AE_FMT_FLOAT, AE_FMT_S16NE, AE_FMT_RAW};
  info.m_streamTypes = {CAEStreamInfo::STREAM_TYPE_AC3,        CAEStreamInfo::STREAM_TYPE_EAC3,
                        CAEStreamInfo::STREAM_TYPE_DTSHD_CORE, CAEStreamInfo::STREAM_TYPE_DTS_512,
                        CAEStreamInfo::STREAM_TYPE_DTS_1024,   CAEStreamInfo::STREAM_TYPE_DTS_2048,
                        CAEStreamInfo::STREAM_TYPE_DTSHD,      CAEStreamInfo::STREAM_TYPE_DTSHD_MA,
                        CAEStreamInfo::STREAM_TYPE_TRUEHD};
  info.m_wantsIECPassthrough = true;
  if (DeviceExtra())
    DeviceExtra()(info);
  list.push_back(info);
  if (Device::Get().alsoListed) // (another one, that onlyListed does not let open)
  {
    info.m_deviceName = "phones";
    list.push_back(info);
  }
}

// The clock of a player: stands still until it is started
class FakeClock : public IAEClockCallback
{
public:
  double GetClock() override
  {
    // every slowEvery-th read takes slowMs before it reads the time, as one does whose thread is
    // switched out there on a loaded machine
    if (const int every = slowEvery; every > 0 && m_reads++ % every == 0)
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(slowMs.load()));
    std::lock_guard<std::mutex> l(m_lock);
    return m_running ? m_value + NowMs() - m_since : m_value;
  }
  std::atomic<int> slowEvery{0};
  std::atomic<double> slowMs{0};
  double GetClockSpeed() override { return 1.0; }
  void Set(double value, bool running)
  {
    std::lock_guard<std::mutex> l(m_lock);
    m_value = value;
    m_since = NowMs();
    m_running = running;
  }
  void Run(bool run)
  {
    const double value = GetClock();
    Set(value, run);
  }
  //! what it said at that time (NowMs()), with no change since
  double At(double t)
  {
    std::lock_guard<std::mutex> l(m_lock);
    return m_running ? m_value + t - m_since : m_value;
  }

private:
  std::mutex m_lock;
  double m_value{0}, m_since{0};
  bool m_running{false};
  std::atomic<unsigned> m_reads{0};
};

// The delay that the player starts its clock from (IAEStream::GetStartDelay(); the trees before it have GetDelay())
template<typename Stream>
double StartDelay(Stream* stream)
{
  if constexpr (requires { stream->GetStartDelay(); })
    return stream->GetStartDelay();
  else
    return stream->GetDelay();
}

// The engine hears of no order while this is there, and the output runs on: its thread switched out, on a loaded host
class EngineHeld
{
public:
  explicit EngineHeld(ActiveAE::CActiveAE& ae) : m_port(Engine::Port(ae)) { m_port.Lock(); }
  ~EngineHeld() { m_port.Unlock(); }
  void For(double ms) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms)); }

private:
  struct Engine : ActiveAE::CActiveAE
  {
    static ActiveAE::CActiveAEControlProtocol& Port(ActiveAE::CActiveAE& ae) { return ae.*(&Engine::m_controlPort); }
  };
  ActiveAE::CActiveAEControlProtocol& m_port;
};
// How long it is held between the reading of the delay and the resume that it hears of, ms: past the end of a period of
// the output (50), so that there is one that would start meanwhile, and past all but the last of what the output holds
constexpr double ENGINE_LATE_MS = 60, ENGINE_LATEST_MS = 185;

class EngineTest : public testing::Test
{
protected:
  void SetUp() override
  {
    Device& d = Device::Get();
    {
      std::lock_guard<std::mutex> l(d.lock);
      d.pieces.clear();
      d.opens = d.tries = d.flushes = d.takenBack = 0;
      d.endsAt = 0;
      d.flushedAt = 0;
      d.asked.clear();
      d.rawOpens.clear();
      d.acceptPcm16 = false;
      d.onFlush = {};
      d.busyUntil = {};
    }
    d.renames = false;
    d.failOpens = 0;
    d.openMs = 0;
    d.enumerateMs = 0;
    d.bufferMs = 200;
    d.periodMs = 50;
    d.stepMs = 0;
    d.hiddenMs = 0;
    d.failWrites = 0;
    d.lateAfterFlushMs = 0;
    d.keepsAtFlush = false;
    d.lateNext = false;
    d.busyMs = 0;
    d.roomWaitMaxMs = 0;
    d.takeBack = true;
    d.keepMs = 1.0;
    d.hdmi = m_hdmi;
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, "FAKE:dev");
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGHDEVICE, "FAKE:dev");
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, AE_CH_LAYOUT_7_1);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, AE_CONFIG_AUTO);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 48000);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_GUISOUNDMODE, 2);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_PROCESSQUALITY, AE_QUALITY_MID);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_ATEMPOTHRESHOLD, m_atempoThreshold);
    s->SetBool("audiooutput.hadesplacestart", getenv("HADES_PLACE") != nullptr);
    for (auto id : {CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGH, CSettings::SETTING_AUDIOOUTPUT_AC3PASSTHROUGH,
                    CSettings::SETTING_AUDIOOUTPUT_EAC3PASSTHROUGH, CSettings::SETTING_AUDIOOUTPUT_DTSPASSTHROUGH,
                    CSettings::SETTING_AUDIOOUTPUT_DTSHDPASSTHROUGH, CSettings::SETTING_AUDIOOUTPUT_TRUEHDPASSTHROUGH})
      s->SetBool(id, true);
    AE::CAESinkFactory::ClearSinks();
    AE::AESinkRegEntry entry;
    entry.sinkName = "FAKE";
    entry.createFunc = [](std::string& device, AEAudioFormat& format) -> std::unique_ptr<IAESink>
    {
      auto sink = std::make_unique<FakeSink>();
      if (!sink->Initialize(format, device))
        return nullptr;
      return sink;
    };
    entry.enumerateFunc = FillDevice;
    AE::CAESinkFactory::RegisterSink(entry);
    m_ae = std::make_unique<ActiveAE::CActiveAE>();
    m_ae->Start();
    if (const char* ms = getenv("HADES_ROOM_MS"))
      ASSERT_TRUE(DelayingRoom(atof(ms)));
  }
  void TearDown() override
  {
    if (getenv("HADES_PLACE"))
      printf("PLACED %zu\n", Logged("placed at its start"));
    m_stream.reset();
    m_ae->Shutdown();
    m_ae.reset();
  }

  void MakePcm(bool paused, IAEClockCallback* clock = nullptr)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = 48000;
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    m_stream = m_ae->MakeStream(f, paused ? AESTREAM_PAUSED : 0, clock);
    ASSERT_TRUE(m_stream);
  }
  // gives it sound for a time, without waiting more than that
  void FeedPcm(int ms, float value = 0.5f, double pts = -1)
  {
    std::vector<float> data(48 * 10 * 2, value);
    const double end = NowMs() + ms;
    int fed = 0;
    while (NowMs() < end && fed < ms)
    {
      const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
      if (m_stream->GetSpace() < 480 * 8)
      {
        std::this_thread::sleep_for(5ms);
        continue;
      }
      IAEStream::ExtData ext;
      if (pts >= 0)
        ext.pts = pts + fed;
      m_stream->AddData(planes, 0, 480, &ext);
      fed += 10;
    }
  }
  // A room correction that only delays the sound. Each sample goes on saying which one it is, so a test
  // that knows what plays when holds with it too: HADES_ROOM_MS=170 runs all of them that way.
  bool DelayingRoom(double ms)
  {
    using namespace AE::ROOM;
    Room room{"delay", {}, 0};
    for (const unsigned int rate : {44100, 48000, 96000})
    {
      std::vector<float> filter(static_cast<size_t>(ms * rate / 1000) + 1);
      filter.back() = 1;
      room.versions.push_back({rate, {std::move(filter)}, {{AE_CH_NULL, AE_CH_NULL, 0}}});
    }
    auto& control = m_ae->Room();
    return control.Set(control.Get().session, {std::make_shared<const Room>(std::move(room)), true})
        .has_value();
  }
  bool WaitFor(const std::function<bool()>& what, int ms)
  {
    const double end = NowMs() + ms;
    while (NowMs() < end)
    {
      if (what())
        return true;
      std::this_thread::sleep_for(5ms);
    }
    return what();
  }
  bool Heard()
  {
    const double now = NowMs();
    for (const Piece& p : Device::Get().Pieces())
      if (Sounds(p) && p.playsAt <= now)
        return true;
    return false;
  }
  struct Engine : ActiveAE::CActiveAE
  {
    static ActiveAE::CActiveAESink& Sink(ActiveAE::CActiveAE& ae) { return ae.*(&Engine::m_sink); }
  };
  // After its next flush the sink writes nothing until it has taken the flush that comes next, the one of the pause
  // that follows a seek. Which of the two is first, its own silence or that order, is otherwise up to the host (the
  // order, in 3 runs of 4)
  void SinkTakesThePauseAfterItsFlush()
  {
    struct Port : Actor::Protocol
    {
      static bool FlushIsLast(Actor::Protocol& p)
      {
        std::unique_lock l(p.*(&Port::criticalSection));
        const auto& orders = p.*(&Port::outMessages);
        return !orders.empty() && orders.back()->signal == ActiveAE::CSinkControlProtocol::FLUSH;
      }
    };
    Actor::Protocol& orders = Engine::Sink(*m_ae).m_controlPort;
    std::lock_guard<std::mutex> l(Device::Get().lock);
    Device::Get().onFlush = [&orders]
    {
      float volume = 1;
      Device::Get().busyUntil = [&orders] { return Port::FlushIsLast(orders); };
      orders.SendOutMessage(ActiveAE::CSinkControlProtocol::VOLUME, &volume, sizeof(volume));
    };
  }
  // the sink takes nothing of what it is sent from here on, for ms
  void KeepSinkBusy(double ms)
  {
    float volume = 1;
    Device::Get().busyMs = ms;
    Engine::Sink(*m_ae).m_controlPort.SendOutMessage(ActiveAE::CSinkControlProtocol::VOLUME, &volume, sizeof(volume));
    const double end = NowMs() + 1000;
    while (Device::Get().busyMs > 0 && NowMs() < end)
      std::this_thread::yield();
    ASSERT_EQ(Device::Get().busyMs, 0);
  }
  static size_t Logged(const std::string& text)
  {
    std::lock_guard<std::mutex> l(TestLogLock());
    size_t n = 0;
    for (auto& [level, line] : TestLog())
      n += line.find(text) != std::string::npos;
    return n;
  }

  bool m_hdmi{false};
  int m_atempoThreshold{2}; // the default of Kodi: a smaller change of the speed goes to the resampler
  std::unique_ptr<ActiveAE::CActiveAE> m_ae;
  IAE::StreamPtr m_stream;
};
