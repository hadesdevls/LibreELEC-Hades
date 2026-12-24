// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Exercise Kodi's actual ALSA write, delay, rewind and drain code with a
// scripted playback device. No ALSA device is opened or library linked.
#include "sink.h"
#include "cores/AudioEngine/Utils/AEChannelInfo.cpp"
#include "cores/AudioEngine/Utils/AEPackIEC61937.cpp"

#include "cores/AudioEngine/Utils/AEBitstreamPacker.cpp"

#include <array>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace
{
using Bytes = std::vector<uint8_t>;
using namespace std::chrono_literals;

void Require(bool condition)
{
  if (!condition)
    throw std::logic_error("invalid device interaction");
}

unsigned int sleeps{};

// Synthetic errors and bounded positive returns. Each offset is relative
// to the original carrier. A successful prepare resets device positions.
struct Device
{
  const uint8_t* data{};
  unsigned int width{}, limit{}, period{}, cut{UINT_MAX}, shortWrite{UINT_MAX};
  int afterWrite{}, second{INT_MIN};
  int writeError{}, startError{}, resumeError{}, prepareError{}, delayError{};
  unsigned int faults{1}, startsLeft{1}, busy{}, calls{}, starts{}, states{}, prepares{}, resumes{};
  unsigned int drains{}, drops{}, closes{}, forwards{}, rewinds{}, delays{}, waits{};
  snd_pcm_sframes_t delay{}, rewindable{}, rewound{};
  snd_pcm_state_t state{SND_PCM_STATE_RUNNING}, prior{state};
  Bytes pending, wire;
  size_t epoch{};
  int Fault(int error)
  {
    if (error == -EPIPE)
      state = SND_PCM_STATE_XRUN;
    if (error == -ESTRPIPE)
    {
      prior = state;
      state = SND_PCM_STATE_SUSPENDED;
    }
    if (error == -ENODEV)
      state = SND_PCM_STATE_DISCONNECTED;
    return error;
  }
};

Device& Fake(snd_pcm_t* pcm)
{
  Require(pcm);
  return *reinterpret_cast<Device*>(pcm);
}
} // namespace

namespace KODI::TIME
{
inline void Sleep(std::chrono::milliseconds value)
{
  Require(value.count() == 1);
  ++sleeps;
}
} // namespace KODI::TIME

const char* snd_strerror(int) { return "device"; }

snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t* pcm, const void* buf, snd_pcm_uframes_t frames)
{
  auto& d = Fake(pcm);
  Require(++d.calls < 100000 && frames && frames <= d.period);
  const auto* p = static_cast<const uint8_t*>(buf);
  Require(p >= d.data && p <= d.data + d.limit * d.width);
  size_t delta = p - d.data;
  const auto pos = static_cast<unsigned int>(delta / d.width);
  Require(delta % d.width == 0 && pos + frames <= d.limit);
  switch (d.state)
  {
    case SND_PCM_STATE_PREPARED:
    case SND_PCM_STATE_RUNNING:
      break;
    case SND_PCM_STATE_XRUN:
      return -EPIPE;
    case SND_PCM_STATE_SUSPENDED:
      return -ESTRPIPE;
    case SND_PCM_STATE_DISCONNECTED:
      return -ENODEV;
    default:
      return -EBADFD;
  }

  if (d.prepares && d.second != INT_MIN && pos >= 42)
    return d.Fault(std::exchange(d.second, INT_MIN));
  if (d.faults && d.cut == pos)
  {
    --d.faults;
    return d.Fault(d.writeError);
  }
  if (d.faults && d.cut > pos)
    frames = std::min<snd_pcm_uframes_t>(frames, d.cut - pos);
  frames = std::min<snd_pcm_uframes_t>(frames, d.shortWrite);
  auto& target = d.state == SND_PCM_STATE_RUNNING ? d.wire : d.pending;
  target.insert(target.end(), p, p + d.width * frames);
  if (d.afterWrite)
    d.Fault(std::exchange(d.afterWrite, 0));
  return frames;
}

int snd_pcm_prepare(snd_pcm_t* pcm)
{
  auto& d = Fake(pcm);
  ++d.prepares;
  if (d.prepareError)
    return d.prepareError;
  if (d.state == SND_PCM_STATE_RUNNING)
    return -EBUSY;
  if (d.state == SND_PCM_STATE_DISCONNECTED)
    return -EBADFD;
  d.state = SND_PCM_STATE_PREPARED;
  d.epoch = d.wire.size();
  d.pending.clear();
  return 0;
}

int snd_pcm_start(snd_pcm_t* pcm)
{
  auto& d = Fake(pcm);
  ++d.starts;
  if (d.state == SND_PCM_STATE_SUSPENDED)
    return -ESTRPIPE;
  if (d.state == SND_PCM_STATE_DISCONNECTED)
    return -ENODEV;
  Require(d.state == SND_PCM_STATE_PREPARED && !d.pending.empty());
  if (d.startError && d.startsLeft)
  {
    --d.startsLeft;
    return d.Fault(d.startError);
  }
  d.wire.insert(d.wire.end(), d.pending.begin(), d.pending.end());
  d.pending.clear();
  d.state = SND_PCM_STATE_RUNNING;
  return 0;
}

snd_pcm_state_t snd_pcm_state(snd_pcm_t* pcm)
{
  auto& d = Fake(pcm);
  ++d.states;
  return d.state;
}

int snd_pcm_resume(snd_pcm_t* pcm)
{
  auto& d = Fake(pcm);
  Require(d.state == SND_PCM_STATE_SUSPENDED);
  if (++d.resumes > 20)
    throw std::runtime_error("unbounded resume");
  if (d.busy)
  {
    --d.busy;
    return -EAGAIN;
  }
  if (d.resumeError)
    return d.resumeError;
  d.state = d.prior;
  return 0;
}

int snd_pcm_delay(snd_pcm_t* pcm, snd_pcm_sframes_t* value)
{
  auto& d = Fake(pcm);
  ++d.delays;
  *value = d.delay;
  return d.delayError;
}

snd_pcm_sframes_t snd_pcm_forward(snd_pcm_t* pcm, snd_pcm_uframes_t count)
{
  Fake(pcm).forwards += count;
  return count;
}

snd_pcm_sframes_t snd_pcm_rewindable(snd_pcm_t* pcm) { return Fake(pcm).rewindable; }

snd_pcm_sframes_t snd_pcm_rewind(snd_pcm_t* pcm, snd_pcm_uframes_t count)
{
  Fake(pcm).rewinds += count;
  return Fake(pcm).rewound;
}

int snd_pcm_drain(snd_pcm_t* pcm)
{
  ++Fake(pcm).drains;
  Fake(pcm).state = SND_PCM_STATE_SETUP;
  return 0;
}

int snd_pcm_drop(snd_pcm_t* pcm)
{
  ++Fake(pcm).drops;
  Fake(pcm).pending.clear();
  Fake(pcm).state = SND_PCM_STATE_SETUP;
  return 0;
}

int snd_pcm_close(snd_pcm_t* pcm)
{
  ++Fake(pcm).closes;
  return 0;
}

namespace StringUtils
{
template<typename... T>
std::string Format(const char*, T&&...)
{
  return {};
}
} // namespace StringUtils

void AEDelayStatus::SetDelay(double value) { delay = value; }
CAESinkALSA::CAESinkALSA() : m_pcm(nullptr) {}
CAESinkALSA::~CAESinkALSA() { Deinitialize(); }
// Record the operation, ALSA error and its description before the next
// write. Ignore unrelated logs, including diagnostics during recovery.
struct DeviceLog
{
  static inline unsigned int count{};
  static inline std::string where, detail;
  static inline int error{};

  static void Record(const char* operation, int value, const char* reason)
  {
    ++count;
    where = operation;
    error = value;
    detail = reason;
  }

  template<typename... Args>
  static void Log(int level, const std::string& format, Args&&... args)
  {
    if constexpr (std::is_invocable_v<decltype(&Record), Args...>)
    {
      if (level == LOGWARNING && format.starts_with("CAESinkALSA::{}") &&
          format.find("snd_pcm_prepare") != std::string::npos)
        Record(std::forward<Args>(args)...);
    }
  }
};

// Include only the prepare step after hardware and software setup.
#define CLog DeviceLog
bool CAESinkALSA::Initialize(AEAudioFormat&, std::string&)
{
#include "prepare.inc"
  return true;
}

#include "sink.inc"
#undef CLog

namespace
{
struct Output
{
  Device d;
  CAESinkALSA sink;
  Output(unsigned int width, unsigned int period, bool encoded, bool be = false)
  {
    d.width = sink.m_format.m_frameSize = width;
    d.period = sink.m_originalPeriodSize = period;
    sink.m_format.m_dataFormat = be ? AE_FMT_S16BE : AE_FMT_S16LE;
    sink.m_format.m_sampleRate = 192000;
    sink.m_formatSampleRateMul = 1.0 / sink.m_format.m_sampleRate;
    sink.m_bufferSize = period * 4;
    sink.m_format.m_frames = ((AE_MIN_PERIODSIZE + period - 1) / period) * period;
    sink.m_passthrough = encoded;
    InitialState(SND_PCM_STATE_RUNNING);
    sink.m_pcm = reinterpret_cast<snd_pcm_t*>(&d);
  }

  void InitialState(snd_pcm_state_t state)
  {
    d.state = state;
    sink.m_started = state == SND_PCM_STATE_RUNNING;
  }

  // Same base pointer, maximum length, cumulative offset and retry limit
  // as CActiveAESink::OutputSamples. Count the engine's sleeps instead.
  bool Send(Bytes& bytes)
  {
    Require(bytes.size() % d.width == 0);
    d.data = bytes.data();
    uint8_t* data = bytes.data();
    const unsigned int frames = bytes.size() / d.width;
    unsigned int retry = 0;
    for (unsigned int done = 0; done < frames;)
    {
      const unsigned int request = std::min(frames - done, sink.m_format.m_frames);
      d.limit = done + request;
      const auto n = sink.AddPackets(&data, request, done);
      if (n > request)
        return false;
      if (!n)
      {
        ++d.waits;
        if (++retry > 4)
          return false;
        continue;
      }
      done += n;
      AEDelayStatus status;
      sink.GetDelay(status);
    }
    return d.pending.empty() && d.state == SND_PCM_STATE_RUNNING;
  }
};

struct Burst
{
  Bytes bytes;
  unsigned int width;
  unsigned int payload;
  unsigned int period{0};
  unsigned int Frames() const { return bytes.size() / width; }
  void Swap()
  {
    for (size_t n = 0; n < bytes.size(); n += 2)
      std::swap(bytes[n], bytes[n + 1]);
  }
  // Completion is measured against the data Kodi asked to transmit,
  // independently of the preamble parser used on a failed write.
  unsigned int Restart(unsigned int cut) const
  {
    if (period)
    {
      const auto start = cut - cut % period;
      return start + period <= Frames() ? start : cut;
    }
    return cut * width < payload ? 0 : cut;
  }
};

Bytes Signal(unsigned int size)
{
  Bytes bytes(size);
  for (unsigned int i = 0; i < size; ++i)
    bytes[i] = static_cast<uint8_t>((i * 37 + 17) ^ (i >> 4));
  return bytes;
}

#include "tail.inc"

CAEStreamInfo::DataType Type(unsigned int index)
{
  using I = CAEStreamInfo;
  constexpr std::array types = {
      I::STREAM_TYPE_AC3, I::STREAM_TYPE_EAC3, I::STREAM_TYPE_TRUEHD,
      I::STREAM_TYPE_DTS_512, I::STREAM_TYPE_DTS_512, I::STREAM_TYPE_DTSHD,
      I::STREAM_TYPE_DTSHD_MA, I::STREAM_TYPE_AC3, I::STREAM_TYPE_EAC3, I::STREAM_TYPE_TRUEHD,
      I::STREAM_TYPE_AC3};
  return types.at(index);
}

Burst Make(unsigned int index)
{
  Bytes bytes(MAX_IEC61937_PACKET);
  auto data = Signal(MAX_IEC61937_PACKET);
  unsigned int width = 4, payload = 0, period = 0;
  int n = 0;
  switch (index)
  {
    case 0:
      payload = 1792 + 8;
      n = CAEPackIEC61937::PackAC3(data.data(), 1792, bytes.data());
      break;
    case 1:
      payload = 1792 + 8;
      n = CAEPackIEC61937::PackEAC3(data.data(), 1792, bytes.data());
      break;
    case 2:
      width = 16;
      payload = 61424 + 8;
      std::copy(mat_end_code.begin(), mat_end_code.end(), data.begin() + 61432 - mat_end_code.size());
      n = CAEPackIEC61937::PackTrueHD(data.data(), 61432, bytes.data());
      break;
    case 3:
      payload = 1008 + 8;
      n = CAEPackIEC61937::PackDTS_512(data.data(), 1008, bytes.data(), false);
      break;
    case 4:
      payload = 2048;
      n = CAEPackIEC61937::PackDTS_512(data.data(), 2048, bytes.data(), false);
      break;
    case 5:
    case 6:
      width = index == 5 ? 4 : 16;
      payload = 3024;
      n = CAEPackIEC61937::PackDTSHD(data.data(), 3001, bytes.data(), index == 5 ? 2048 : 16384);
      break;
    case 7:
    case 8:
    case 9:
      width = index == 9 ? 16 : 4;
      period = index == 7 ? 3 : 4;
      n = CAEPackIEC61937::PackPause(bytes.data(), 13.007, width, 192000, period, 48000);
      break;
    case 10:
      n = 16384;
      break;
    default:
      throw std::logic_error("unknown packet");
  }
  Require(n > 0 && static_cast<unsigned int>(n) <= bytes.size());
  bytes.resize(n);
  return {std::move(bytes), width, payload, period};
}

unsigned int checks, failed;
void Check(bool ok, const char* name)
{
  ++checks;
  if (!ok)
    throw std::runtime_error(name);
}

template<class F>
void Group(const char* name, F test)
{
  checks = 0;
  try
  {
    test();
    Require(checks > 0);
    std::printf("PASS %s %u\n", name, checks);
  }
  catch (const std::runtime_error& e)
  {
    ++failed;
    std::printf("FAIL %s %u %s\n", name, checks, e.what());
  }
}

void Split(unsigned int index, bool be)
{
  auto burst = Make(index);
  if (be)
    burst.Swap();
  const Bytes before = burst.bytes;
  for (unsigned int cut = 1; cut < burst.Frames(); ++cut)
  {
    const unsigned int period = std::array<unsigned int, 4>{63, 256, 511, 9600}[cut % 4];
    Output out(burst.width, period, true, be);
    out.sink.m_format.m_streamInfo.m_type = Type(index);
    auto& d = out.d;
    d.cut = cut;
    d.writeError = -EPIPE;
    const bool complete = out.Send(burst.bytes);
    const auto at = cut * burst.width;
    const auto start = burst.Restart(cut) * burst.width;
    Check(complete && !d.faults && d.prepares == 1 && d.starts == 1, "restart");
    Check(d.epoch == at && std::equal(before.begin(), before.begin() + at, d.wire.begin()),
          "prefix");
    Check(std::equal(before.begin() + start, before.end(), d.wire.begin() + d.epoch, d.wire.end()),
          "burst");
    Check(!d.waits, "sleep");
  }
  Check(before == burst.bytes, "input");
}

void PCM()
{
  for (auto width : {3u, 4u, 8u, 24u, 32u})
  {
    Bytes bytes = Signal(733 * width);
    const Bytes before = bytes;
    for (auto err : {-EPIPE, -EINTR, -EAGAIN, 0})
      for (unsigned int cut = 0; cut < 733; ++cut)
      {
        Output out(width, 61, false);
        auto& d = out.d;
        d.shortWrite = 39;
        d.cut = cut;
        d.writeError = err;
        Check(out.Send(bytes) && d.wire == before && !d.faults, "PCM samples");
        Check(d.prepares == (err == -EPIPE) && d.starts == d.prepares, "PCM resets");
        Check(d.waits == 0 || err == 0 || err == -EAGAIN, "PCM sleep");
      }
    Check(bytes == before, "PCM input");
  }
}

void Interrupt()
{
  auto burst = Make(1);
  for (auto err : {-EINTR, -EAGAIN, -ESTRPIPE, 0})
    for (unsigned int cut : {0u, 1u, 64u, 256u, 301u, 6143u})
    {
      Output out(4, 64, true);
      auto& d = out.d;
      d.cut = cut;
      d.writeError = err;
      d.shortWrite = 53;
      Check(out.Send(burst.bytes) && d.wire == burst.bytes && !d.faults, "continuity");
      Check(!d.prepares && !d.starts, "unnecessary reset");
      Check(!d.waits || err == -EAGAIN || !err, "unnecessary sleep");
    }
}

void Start(bool encoded, int error)
{
  auto burst = Make(1);
  Output out(4, 64, encoded);
  auto& d = out.d;
  out.InitialState(SND_PCM_STATE_PREPARED);
  d.startError = error;
  Check(out.Send(burst.bytes) && d.wire == burst.bytes, "start data");
  Check(d.starts == 2 && d.prepares == (error == -EPIPE) && !d.waits, "start recovery");
}

void Broken()
{
  for (auto err : {-EPIPE, -ENODEV, -EINTR, -EAGAIN, -ESTRPIPE, 0})
  {
    auto burst = Make(1);
    Output out(4, 64, true);
    auto& d = out.d;
    d.cut = 83;
    d.faults = 1000;
    d.writeError = err;
    d.resumeError = -ENOSYS;
    Check(!out.Send(burst.bytes), "persistent error");
    Check(d.calls <= 32 && d.waits <= 5 && d.resumes < 10, "bounded");
    Check(!d.prepares || err == -EPIPE || err == -ESTRPIPE, "unexpected prepare");
  }
}

void Normal()
{
  for (unsigned int index = 0; index <= 10; ++index)
    for (auto p : {31u, 256u, 512u, 9600u})
    {
      auto burst = Make(index);
      Output out(burst.width, p, true);
      auto& d = out.d;
      out.InitialState(SND_PCM_STATE_PREPARED);
      Check(out.Send(burst.bytes) && d.wire == burst.bytes, "regular write");
      Check(d.calls == (burst.Frames() + p - 1) / p && d.states == d.calls,
            "extra device calls");
      Check(!sleeps && !d.waits && !d.prepares && !d.resumes && d.starts == 1, "extra recovery");
    }
}

void Delay(bool encoded)
{
  Output out(4, 9600, encoded);
  auto& d = out.d;
  AEDelayStatus status;
  Check(std::abs(out.sink.GetCacheTotal() - 0.2) < 1e-9, "cache");
  d.delay = 23040;
  out.sink.GetDelay(status);
  Check(std::abs(status.delay - 0.12) < 1e-9 && !d.forwards, "valid delay");
  d.delayError = -EPIPE;
  d.delay = -1536;
  out.sink.GetDelay(status);
  Check(status.delay == 0 && !d.forwards && !d.prepares, "delay error");
  d.delayError = 0;
  out.sink.GetDelay(status);
  Check(status.delay == 0 && d.forwards == 1536, "negative delay");
  d.rewindable = 704;
  d.rewound = 440;
  Check(out.sink.CanTakeBack() != encoded, "rewind capability");
  Check(out.sink.TakeBack(678) == (encoded ? 0 : 440) && d.rewinds == (encoded ? 0 : 512),
        "rewind");
  out.sink.Drain();
  Check(d.drains == 1 && d.prepares == 1, "drain");
  out.sink.Deinitialize();
  Check(d.closes == 1 && d.drops == 1, "close");
  out.sink.GetDelay(status);
  Check(!status.delay && d.delays == 3 && out.sink.AddPackets(nullptr, 1, 0) == INT_MAX,
        "closed device");
}

void Recovery()
{
  auto burst = Make(1);
  for (unsigned int cut : {0u, 1u, 255u, 256u, 449u, 450u, 451u, 6143u})
  {
    for (auto err : {-EPIPE, -ESTRPIPE})
    {
      Output out(4, 64, true);
      auto& d = out.d;
      d.cut = cut;
      d.writeError = err;
      d.resumeError = -ENOSYS;
      d.shortWrite = 55;
      Check(out.Send(burst.bytes) && d.prepares == 1 && d.starts == 1 && !d.waits,
            "immediate recovery");
      Check(d.resumes == (err == -ESTRPIPE) && d.epoch == cut * 4, "recovery path");
      const auto restart = burst.Restart(cut);
      Check(std::equal(burst.bytes.begin() + restart * 4, burst.bytes.end(),
                       d.wire.begin() + d.epoch, d.wire.end()), "recovery data");
    }
    Output suspended(4, 64, true);
    auto& d = suspended.d;
    d.cut = cut;
    d.writeError = -ESTRPIPE;
    d.busy = 2;
    Check(suspended.Send(burst.bytes) && d.wire == burst.bytes, "deferred resume");
    Check(!d.prepares && !d.starts && d.resumes == 3, "resume attempts");
  }
}

void Failure()
{
  auto burst = Make(1);
  for (bool start : {false, true})
  {
    for (auto err : {-ENODEV, -ESTRPIPE, -EPIPE})
    {
      Output out(4, 256, true);
      auto& d = out.d;
      if (start)
      {
        out.InitialState(SND_PCM_STATE_PREPARED);
        d.startError = err;
      }
      else
      {
        d.writeError = err;
        d.cut = 257;
      }
      d.prepareError = -EIO;
      d.resumeError = -ENOSYS;
      Check(!out.Send(burst.bytes) && !d.waits, "terminal error");
      Check(d.prepares == (err != -ENODEV) && d.calls == (start ? 1 : 3), "failed setup");
      Check(d.wire.size() == (start ? 0 : 257 * 4), "no suffix");
    }
    Output suspended(4, 256, true);
    auto& d = suspended.d;
    if (start)
    {
      suspended.InitialState(SND_PCM_STATE_PREPARED);
      d.startError = -ESTRPIPE;
    }
    else
    {
      d.writeError = -ESTRPIPE;
      d.cut = 256;
    }
    d.busy = 1000;
    Check(!suspended.Send(burst.bytes), "suspension timeout");
    Check(!d.prepares && d.resumes > 0 && d.resumes <= 5, "bounded resume");
  }

  Output out(4, 256, true);
  auto& d = out.d;
  out.InitialState(SND_PCM_STATE_PREPARED);
  d.startError = -EPIPE;
  d.startsLeft = 40;
  Check(!out.Send(burst.bytes) && d.wire.empty(), "repeated start error");
  Check(d.starts == 5 && d.prepares == 4, "bounded start");
}

void Repeated()
{
  auto burst = Make(1);
  for (unsigned int cut : {17u, 256u, 399u})
  {
    Output out(4, 63, true);
    auto& d = out.d;
    d.cut = cut;
    d.writeError = -EPIPE;
    d.faults = 2;
    d.startError = -EINTR;
    Check(out.Send(burst.bytes) && d.starts == 3 && d.prepares == 2 && !d.waits, "two recoveries");
    Check(d.epoch == cut * 8 &&
              std::equal(burst.bytes.begin(), burst.bytes.end(), d.wire.begin() + d.epoch, d.wire.end()),
          "complete after second reset");
  }
}

void Raced()
{
  auto burst = Make(1);
  for (bool running : {false, true})
  {
    Output out(4, 6144, true);
    auto& d = out.d;
    out.InitialState(running ? SND_PCM_STATE_RUNNING : SND_PCM_STATE_PREPARED);
    d.afterWrite = -ESTRPIPE;
    Check(out.Send(burst.bytes) && d.wire == burst.bytes, "resume after accepting data");
    Check(d.starts == !running && d.resumes == 1 && d.calls == 1, "resume only once");
  }
  Output out(4, 6144, true);
  out.InitialState(SND_PCM_STATE_PREPARED);
  out.d.afterWrite = -ENODEV;
  Check(!out.Send(burst.bytes) && out.d.wire.empty(), "disconnected on start");
}

void Replay()
{
  auto burst = Make(1);
  for (int second : {-EAGAIN, -EINTR, 0})
  {
    Output out(4, 64, true);
    auto& d = out.d;
    d.cut = 257;
    d.writeError = -EPIPE;
    d.second = second;
    d.shortWrite = 42;
    Check(out.Send(burst.bytes) && d.prepares == 1 && !d.waits, "previous period");
    Check(d.epoch == 257 * 4 &&
              std::equal(burst.bytes.begin(), burst.bytes.end(), d.wire.begin() + d.epoch, d.wire.end()),
          "replay interrupted");
  }
}

void Small()
{
  // Shorter than a pause period, exact period, then one or two zero frames.
  for (unsigned int frames = 2; frames <= 10; ++frames)
    for (unsigned int cut = 1; cut < frames; ++cut)
    {
      Bytes bytes(4 * frames);
      const auto n = CAEPackIEC61937::PackPause(bytes.data(), frames / 192.0, 4, 192000, 4, 48000);
      Require(n == static_cast<int>(bytes.size()));
      Output out(4, 256, true);
      out.sink.m_format.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_EAC3;
      auto& d = out.d;
      d.cut = cut;
      d.writeError = -EPIPE;
      const auto start = cut / 4 < frames / 4 ? cut - cut % 4 : cut;
      Check(out.Send(bytes) && d.epoch == cut * 4, "short pause");
      Check(std::equal(bytes.begin() + start * 4, bytes.end(), d.wire.begin() + d.epoch, d.wire.end()),
            "short pause length");
    }
}

void PositiveUnderrun()
{
  // ALSA can report a short write and an underrun together, including
  // exactly at a period boundary or during the final padding.
  for (unsigned int i = 0; i <= 10; ++i)
    for (bool encoded : {false, true})
    {
      auto burst = Make(i);
      for (const auto cut : {1u, 256u, 449u, 450u, burst.Frames() - 1})
      {
        Output out(burst.width, cut == 256 ? cut : burst.Frames(), encoded);
        out.sink.m_format.m_streamInfo.m_type = Type(i);
        auto& d = out.d;
        d.shortWrite = cut;
        d.afterWrite = -EPIPE;
        Check(out.Send(burst.bytes) && !d.waits, "short XRUN");
        const auto at = cut * burst.width;
        Check(d.epoch == at && d.prepares == 1 && d.starts == 1, "short recovery");
        Check(std::equal(burst.bytes.begin(), burst.bytes.begin() + at, d.wire.begin()),
              "short prefix");
        const auto from = (encoded ? burst.Restart(cut) : cut) * burst.width;
        Check(std::equal(burst.bytes.begin() + from, burst.bytes.end(), d.wire.begin() + at,
                         d.wire.end()), "short suffix");
      }
    }
}

void TerminalUnderrun()
{
  for (unsigned int i = 0; i <= 10; ++i)
    for (bool drain : {false, true})
    {
      auto burst = Make(i);
      Output out(burst.width, burst.Frames(), true);
      out.sink.m_format.m_streamInfo.m_type = Type(i);
      auto& d = out.d;
      d.afterWrite = -EPIPE;
      auto* data = burst.bytes.data();
      d.data = data;
      d.limit = burst.Frames();
      Check(out.sink.AddPackets(&data, d.limit, 0) == d.limit, "final count");
      Check(d.wire == burst.bytes && d.calls == 1 && d.prepares == 1 && !d.starts &&
                d.pending.empty() && d.state == SND_PCM_STATE_PREPARED, "final recovery");
      AEDelayStatus status;
      out.sink.GetDelay(status);
      Check(!status.delay && !d.forwards, "final delay");
      if (drain)
      {
        out.sink.Drain();
        Check(d.drains == 1 && d.prepares == 2 && d.wire == burst.bytes, "final drain");
      }
      else
      {
        Check(out.Send(burst.bytes) && d.starts == 1 && d.calls == 2 &&
                  std::equal(burst.bytes.begin(), burst.bytes.end(), d.wire.begin() + d.epoch,
                             d.wire.end()), "next packet");
      }
    }

  // A pause shorter than a whole IEC period may have only one carrier frame.
  Output single(4, 256, true);
  auto& d = single.d;
  d.afterWrite = -EPIPE;
  Bytes one(4);
  auto* data = one.data();
  d.data = data;
  d.limit = 1;
  Check(single.sink.AddPackets(&data, 1, 0) == 1 && d.wire == one && d.prepares == 1,
        "one silent frame");
  Check(single.sink.AddPackets(nullptr, 0, 1) == 0 && d.calls == 1, "no next frame");
}

void TerminalSuspend()
{
  auto burst = Make(1);
  for (bool encoded : {false, true})
    for (bool running : {false, true})
      for (int error : {0, -ENOSYS})
        for (unsigned int busy : {0u, 2u, 6u})
        {
          Output out(4, 6144, encoded);
          auto& d = out.d;
          out.InitialState(running ? SND_PCM_STATE_RUNNING : SND_PCM_STATE_PREPARED);
          d.afterWrite = -ESTRPIPE;
          d.resumeError = error;
          d.busy = busy;
          auto* data = burst.bytes.data();
          d.data = data;
          d.limit = burst.Frames();
          const auto before = sleeps;
          const auto result = out.sink.AddPackets(&data, d.limit, 0);
          Check(sleeps - before == std::min(3u, busy), "resume waits");
          Check(d.resumes == std::min(4u, busy + 1), "resume limit");
          if (busy > 3)
          {
            Check(result == INT_MAX && d.calls == 1 && !d.starts && !d.prepares, "timeout");
            out.sink.Deinitialize();
            Check(d.drops == 1 && d.closes == 1 && d.pending.empty(), "timeout close");
          }
          else
          {
            Check(result == d.limit && d.wire == burst.bytes && d.pending.empty(), "final data");
            Check(d.starts == !running && d.prepares == (error != 0) &&
                      d.calls == 1 + static_cast<unsigned int>(error && !running), "final start");
          }
        }

  for (int err : {-ESTRPIPE, -EAGAIN})
  {
    Output out(4, 6144, true);
    auto& d = out.d;
    out.InitialState(SND_PCM_STATE_PREPARED);
    d.startError = err;
    if (err == -ESTRPIPE)
      d.busy = 2;
    else
      d.startsLeft = 2;
    const auto before = sleeps;
    Check(out.Send(burst.bytes) && d.wire == burst.bytes && d.calls == 1, "held write");
    Check(sleeps - before == 2 && !d.waits && !d.prepares, "held waits");
    Check(err == -ESTRPIPE ? d.starts == 2 && d.resumes == 3 : d.starts == 3 && !d.resumes,
          "held attempts");
  }

  Output afterDrain(4, 6144, true);
  auto& d = afterDrain.d;
  afterDrain.sink.Drain();
  d.afterWrite = -ESTRPIPE;
  d.resumeError = -ENOSYS;
  Check(afterDrain.Send(burst.bytes) && d.wire == burst.bytes && !d.waits,
        "prepared after drain");
  Check(d.prepares == 2 && d.calls == 2 && d.starts == 1, "replayed unstarted write");
}

void MAT()
{
  auto burst = Make(2);
  for (bool be : {false, true})
  {
    if (be)
      burst.Swap();
    const auto& b = burst.bytes;
    const auto pd = be ? b[6] * 256 + b[7] : b[7] * 256 + b[6];
    Check(pd == 61424 && b.size() == 61440 && burst.Frames() == 3840, "MAT counts");
    Check(b[61430] == (be ? 0x97 : 0x11) && b[61431] == (be ? 0x11 : 0x97) &&
              std::all_of(b.begin() + 61432, b.end(), [](uint8_t v) { return v == 0; }),
          "MAT trailer");
    Output out(16, 3839, true, be);
    out.sink.m_format.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_TRUEHD;
    auto& d = out.d;
    d.afterWrite = -EPIPE;
    Check(out.Send(burst.bytes) && d.epoch == 61424 && d.starts == 1, "MAT last frame");
    Check(std::equal(b.begin(), b.end(), d.wire.begin() + d.epoch, d.wire.end()),
          "MAT recovery");
  }
}

#include "compare.inc"

void ApplyFormat(CAESinkALSA& output, AEAudioFormat format)
{
  CAESinkALSA::ALSAConfig outconfig{};
  outconfig.sampleRate = CAEBitstreamPacker::GetOutputRate(format.m_streamInfo);
  outconfig.periodSize = 256;
  outconfig.frameSize = CAEBitstreamPacker::GetOutputChannelMap(format.m_streamInfo).Count() * 2;
  outconfig.format = AE_FMT_S16LE;
  auto& m_format = output.m_format;
  auto& m_formatSampleRateMul = output.m_formatSampleRateMul;
#include "format.inc"
}

void Preparation(bool drain)
{
  const auto before = sleeps;
  auto burst = Make(1);
  for (int error : {0, -EIO, -EINTR})
    for (bool ready : {false, true})
      for (bool persistent : {false, true})
      {
        // A drain returns to SETUP. At open the hardware can already be
        // prepared, in which case a failing second prepare need not be fatal.
        if ((drain && ready) || (persistent && (!error || ready)))
          continue;
        Output out(4, 9600, true);
        auto& d = out.d;
        d.prepareError = error;
        DeviceLog::count = 0;
        bool ok = true;
        if (drain)
          out.sink.Drain();
        else
        {
          out.InitialState(ready ? SND_PCM_STATE_PREPARED : SND_PCM_STATE_SETUP);
          std::string device;
          ok = out.sink.Initialize(out.sink.m_format, device);
        }
        Check(ok && d.drains == drain && d.prepares == 1 && !d.calls && !d.starts && !d.states,
              "prepare only");
        Check(DeviceLog::count == static_cast<unsigned int>(error != 0) &&
                  (!error || (DeviceLog::where == (drain ? "Drain" : "Initialize") &&
                              DeviceLog::error == error && DeviceLog::detail == "device")),
              "prepare diagnostic");
        const bool retry = error && !ready;
        Check(d.state == (retry ? SND_PCM_STATE_SETUP : SND_PCM_STATE_PREPARED),
              "state after prepare");
        if (!persistent)
          d.prepareError = 0;
        uint8_t* data = burst.bytes.data();
        d.data = data;
        d.limit = burst.Frames();
        const auto n = out.sink.AddPackets(&data, d.limit, 0);
        Check(n == (persistent ? INT_MAX : d.limit), "write after prepare");
        Check(d.pending.empty() && (persistent ? d.wire.empty() : d.wire == burst.bytes),
              "output after prepare");
        Check(d.prepares == 1u + retry && d.calls == 1u + (retry && !persistent) &&
                  d.starts == !persistent && sleeps == before, "recovery after prepare");
        Check(DeviceLog::count == static_cast<unsigned int>(error != 0), "duplicate diagnostic");
      }
}

void Reopen()
{
  AEAudioFormat request;
  request.m_dataFormat = AE_FMT_RAW;
  request.m_sampleRate = request.m_streamInfo.m_sampleRate = 48000;
  request.m_streamInfo.m_channels = 2;
  request.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_AC3;
  for (auto i : {8u, 7u, 8u, 9u, 7u})
  {
    const AEAudioFormat previous = request;
    request.m_streamInfo.m_type = Type(i);
    Check(!CompareFormat(request, previous) && CompareFormat(request, request), "new stream");
    for (bool again : {false, true})
    {
      CAEBitstreamPacker packer;
      auto current = request;
      Check(packer.PackPause(current.m_streamInfo, 32.0, true) &&
                !packer.PackPause(current.m_streamInfo, 32.0, true), "fresh pause");
      Bytes data(packer.GetBuffer(), packer.GetBuffer() + packer.GetSize());
      const unsigned int width = i == 9 ? 16 : 4;
      const unsigned int frames = i == 7 ? 1536 : 6144;
      const unsigned int period = i == 7 ? 3 : 4;
      Check(data.size() == std::min<size_t>(MAX_IEC61937_PACKET, frames * width), "carrier");
      Output out(width, 256, true);
      ApplyFormat(out.sink, current);
      Check(out.sink.m_format.m_streamInfo.m_type == Type(i) &&
                out.sink.m_format.m_frameSize == width &&
                out.sink.m_format.m_sampleRate == (i == 7 ? 48000u : 192000u), "handoff");
      auto& d = out.d;
      d.cut = again ? 260 : 257;
      d.writeError = -EPIPE;
      const unsigned int start = (d.cut - d.cut % period) * width;
      Check(out.Send(data) && d.prepares == 1 && !d.waits, "pause restart");
      Check(std::equal(data.begin() + start, data.end(), d.wire.begin() + d.epoch, d.wire.end()),
            "fresh pause period");
    }
  }
}
} // namespace

int main()
{
  Group("healthy", Normal);
  for (unsigned int index = 0; index <= 10; ++index)
    for (bool be : {false, true})
    {
      const std::string name = "cut" + std::to_string(index) + (be ? "be" : "le");
      Group(name.c_str(), [=] { Split(index, be); });
    }
  Group("pcm", PCM);
  Group("interrupt", Interrupt);
  Group("start-iec", [] { Start(true, -EPIPE); });
  Group("start-pcm", [] { Start(false, -EPIPE); });
  Group("start-intr", [] { Start(true, -EINTR); });
  Group("start-suspend", [] { Start(true, -ESTRPIPE); });
  Group("persistent", Broken);
  Group("suspend-or-reset", Recovery);
  Group("fatal", Failure);
  Group("repeated", Repeated);
  Group("raced", Raced);
  Group("replay", Replay);
  Group("short-pause", Small);
  Group("delay-pcm", [] { Delay(false); });
  Group("delay-iec", [] { Delay(true); });
  Group("short-xrun", PositiveUnderrun);
  Group("final-xrun", TerminalUnderrun);
  Group("final-suspend", TerminalSuspend);
  Group("mat-tail", MAT);
  Group("new-format", Reopen);
  Group("prepare-open", [] { Preparation(false); });
  Group("prepare-drain", [] { Preparation(true); });
  std::printf("ALSA failures %u\n", failed);
  return failed ? 1 : 0;
}
