// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The real music decoder, ring and player queue, with a numbered source and a short-writing sink.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <vector>

#include "AudioDecoder.h"
#include "cores/AudioEngine/Utils/DialnormChange.h"

namespace
{
constexpr int AE_FMT_RAW = 1;
constexpr int LOGERROR = 1, LOGINFO = 2, LOGWARNING = 3;
struct CLog
{
  template<typename... Args> static void Log(Args...) {}
};

struct IAEStream
{
  struct ExtData
  {
    bool hasDownmix;
    float centerMixLevel, surroundMixLevel;
  };
  unsigned int space = 0, limit = 0, stride = 0;
  int calls = 0;
  bool valid = true;
  std::vector<uint8_t> bytes;
  unsigned int GetSpace() const { return space; }
  unsigned int AddData(const uint8_t* const* data, unsigned int off, unsigned int frames,
                       const ExtData* ext)
  {
    ++calls;
    const unsigned int taken = std::min(limit, frames);
    valid &= off == 0 && ext && ext->hasDownmix && ext->centerMixLevel == 0.25f &&
             ext->surroundMixLevel == 0.5f && frames * stride <= space;
    bytes.insert(bytes.end(), *data, *data + taken * stride);
    return taken;
  }
};

int started = 0;
std::optional<KODI::AE::DialnormChange> published;
struct CServiceBroker
{
  static CServiceBroker GetDataCacheCore() { return {}; }
  void SetPlayerAudioStarted(int ticket, bool yes) { started += ticket == 8 && yes; }
  void SetAudioDialnormSent(int ticket, std::optional<KODI::AE::DialnormChange> change)
  {
    if (ticket == 8)
      published = change;
  }
};
struct AudioTime
{
  static int PacketFrames(int, int) { return 0; }
};
} // namespace

struct AEAudioFormat
{
  struct
  {
    unsigned int count;
    unsigned int Count() const { return count; }
  } m_channelLayout;
  struct
  {
    int GetDuration() const { return 0; }
    int m_sampleRate;
  } m_streamInfo;
  unsigned int m_sampleRate = 48000;
  int m_dataFormat = 0;
};

class ICodec
{
public:
  AEAudioFormat m_format{};
  int m_bitsPerSample = 0;
  int64_t m_TotalTime = 10000;
  size_t capacity = 0, requested = 0, read = 0;
  int result = READ_SUCCESS;
  std::vector<uint8_t> input;
  bool Seek(int64_t) { return true; }
  int GetCacheLevel() const { return 12; }
  bool GetDownmixLevels(float& center, float& surround) const
  {
    center = 0.25f;
    surround = 0.5f;
    return true;
  }
  int ReadRaw(uint8_t**, int*) { return READ_ERROR; }
  std::optional<KODI::AE::DialnormChange> RawDialnorm() const
  {
    return KODI::AE::DialnormChange{-25, -31};
  }
  int ReadPCM(uint8_t* dest, size_t size, size_t* got)
  {
    requested = size;
    if (size > capacity)
      return READ_ERROR;
    *got = std::min(size, input.size() - read);
    if (*got)
      std::memcpy(dest, input.data() + read, *got);
    read += *got;
    return result;
  }
};

#include "decoder.inc"

namespace
{
struct StreamInfo
{
  IAEStream* m_stream{};
  AEAudioFormat m_audioFormat{};
  CAudioDecoder m_decoder;
  unsigned int m_bytesPerSample = 0, m_framesSent = 0;
  int64_t m_pcmFramesLeft = -1;
  bool m_outputAccepted = false, m_started = true;
  int m_outputTicket = 8;
  std::optional<KODI::AE::DialnormChange> m_rawDialnorm;
};
struct PAPlayer
{
  struct
  {
    std::atomic<int> m_cacheLevel{};
  } m_playerGUIData;
  bool QueueData(StreamInfo*);
};
#include "queue.inc"

struct Playback
{
  PAPlayer player;
  IAEStream sink;
  StreamInfo si;
  CAudioDecoder& decoder = si.m_decoder;
  ICodec* src = new ICodec;
  Playback(unsigned int channels, unsigned int width, unsigned int frames, bool wrap = false)
  {
    started = 0;
    si.m_stream = &sink;
    si.m_bytesPerSample = width;
    si.m_audioFormat.m_channelLayout.count = channels;
    src->m_format = si.m_audioFormat;
    src->m_bitsPerSample = width * 8;
    src->capacity = sizeof(decoder.m_pcmPacket);
    decoder.m_codec = src;
    sink.stride = channels * width;
    src->input.resize(frames * sink.stride);
    for (size_t i = 0; i < src->input.size(); ++i)
      src->input[i] = static_cast<uint8_t>((i * 47 + i / 251) % 251);
    decoder.SetStatus(STATUS_PLAYING);
    const unsigned int size = static_cast<unsigned int>(src->input.size() + 3 * sink.stride);
    if (!decoder.m_pcmBuffer.Create(size))
      std::abort();
    if (wrap && frames > 1)
    {
      const unsigned int prime = (frames - 1) * sink.stride;
      if (!decoder.m_pcmBuffer.WriteData(reinterpret_cast<const char*>(src->input.data()), prime) ||
          !decoder.m_pcmBuffer.SkipBytes(prime))
        std::abort();
    }
    sink.space = size;
    sink.limit = frames;
  }
  bool fill()
  {
    src->result = READ_EOF;
    return decoder.ReadSamples(PACKET_SIZE) == RET_SUCCESS && src->read == src->input.size();
  }
  bool send(unsigned int limit)
  {
    sink.limit = limit;
    return player.QueueData(&si);
  }
};

bool packet(unsigned int channels, unsigned int width, bool wrap)
{
  const unsigned int frames = PACKET_SIZE / channels;
  Playback p(channels, width, frames, wrap);
  return p.fill() && p.src->requested == frames * p.sink.stride &&
         p.decoder.GetDataSize() == frames * channels && p.send(frames) &&
         p.si.m_framesSent == frames && p.sink.bytes == p.src->input &&
         p.sink.valid && started == 1 && p.decoder.GetStatus() == STATUS_ENDED;
}

bool tail(unsigned int channels, unsigned int width, unsigned int frames)
{
  Playback p(channels, width, frames);
  p.decoder.SetStatus(STATUS_QUEUING);
  if (!p.fill() || p.decoder.GetDataSize() != frames * channels ||
      p.decoder.GetStatus() == STATUS_ENDED)
    return false;
  p.sink.space = p.sink.stride - 1;
  if (!p.send(1) || p.sink.calls || started)
    return false;
  p.sink.space = frames * p.sink.stride;
  return p.send(frames) && p.sink.bytes == p.src->input && p.sink.valid &&
         p.decoder.GetStatus() == STATUS_ENDED && started == 1;
}

bool partial(unsigned int channels, unsigned int width, bool wrap, unsigned int first)
{
  Playback p(channels, width, 43, wrap);
  p.si.m_pcmFramesLeft = 23;
  if (!p.fill() || !p.send(first) || p.si.m_framesSent != first ||
      p.si.m_pcmFramesLeft != 23 - first || started != (first != 0) ||
      p.decoder.GetStatus() == STATUS_ENDED)
    return false;
  if (!p.send(0) || !p.send(23) || p.si.m_framesSent != 23 || p.si.m_pcmFramesLeft != 0 ||
      p.decoder.GetDataSize() != 20 * channels || p.sink.bytes.size() != 23 * p.sink.stride ||
      started != 1)
    return false;
  // Adjacent track, same decoder. An empty or short write must leave the next frame intact.
  p.si.m_pcmFramesLeft = -1;
  if (!p.send(8) || p.decoder.GetStatus() == STATUS_ENDED || !p.send(12))
    return false;
  return p.si.m_framesSent == 43 && p.sink.bytes == p.src->input && p.sink.valid &&
         p.decoder.GetStatus() == STATUS_ENDED && started == 1;
}

bool seek(unsigned int channels, unsigned int width)
{
  Playback p(channels, width, 32, true);
  if (!p.fill() || !p.send(5) || !p.decoder.Seek(100) || p.decoder.GetDataSize() ||
      p.decoder.GetStatus() != STATUS_PLAYING)
    return false;
  const auto first = p.sink.bytes;
  std::reverse(p.src->input.begin(), p.src->input.end());
  p.src->read = 0;
  if (!p.fill() || !p.send(32))
    return false;
  auto expected = first;
  expected.insert(expected.end(), p.src->input.begin(), p.src->input.end());
  return p.sink.valid && p.sink.bytes == expected && started == 1;
}
// At 8 kHz, tick 1 is frame 106, not frame 104 (13 ms). Make the first
// packet end between them, then alternate full, short and empty writes.
bool cue(unsigned int channels, unsigned int width, bool wrap, bool chapter)
{
  Playback p(channels, width, 400, wrap);
  auto& cut = p.decoder.m_cue;
  p.si.m_pcmFramesLeft = 104;
  const auto stride = p.sink.stride;
  if (!cut.Begin({1, 2}, 13, 8000, stride, p.decoder.m_pcmBuffer.getSize()) ||
      !cut.Inspect(13000, 125, 8000, 1, stride, 0) ||
      p.decoder.ReadSamples(channels) != RET_SUCCESS || !p.send(1) || p.sink.calls)
    return false;

  if (cut.Inspect(13125, 49875, 8000, 399, 399 * stride, 0) || !p.fill() ||
      !p.send(0) || p.si.m_pcmFramesLeft != 107 || !p.send(16) || !p.send(400) ||
      p.si.m_pcmFramesLeft || p.si.m_framesSent != 107)
    return false;

  p.si.m_pcmFramesLeft = 216;
  using Indices = KODI::UTILS::AUDIO_TIME::CueIndices;
  cut.Continue(chapter ? Indices{} : Indices{2, 4}, 53, p.si.m_pcmFramesLeft);
  if (p.si.m_pcmFramesLeft != (chapter ? 211 : 213) || !p.send(400) || p.si.m_pcmFramesLeft)
    return false;

  p.si.m_pcmFramesLeft = -1;
  cut.Continue({4, 0}, 0, p.si.m_pcmFramesLeft);
  const auto begin = p.src->input.begin() + 2 * stride;
  return p.send(400) && p.si.m_framesSent == 398 && p.decoder.GetStatus() == STATUS_ENDED &&
         p.sink.valid && started == 1 &&
         std::equal(begin, p.src->input.end(), p.sink.bytes.begin(), p.sink.bytes.end());
}

bool abandoned(unsigned int channels, unsigned int width, bool seekAway)
{
  Playback p(channels, width, 1);
  auto& cut = p.decoder.m_cue;
  const auto stride = p.sink.stride;
  if (cut.Begin({1, 2}, 13, 8000, stride, 2 * stride) ||
      !cut.Begin({1, 2}, 13, 8000, stride, 3 * stride) ||
      !cut.Inspect(13000, 125, 8000, 1, stride, 0))
    return false;
  if (seekAway && (!p.decoder.Seek(0) || cut.Pending()))
    return false;
  return p.fill() && p.send(1) && !cut.Pending() && p.sink.bytes == p.src->input &&
         p.decoder.GetStatus() == STATUS_ENDED;
}

// A source can end during the initial read. The opening loop must observe
// the end without a second read or a write to the output driver.
bool emptyCue(unsigned int channels, unsigned int width)
{
  Playback p(channels, width, 0);
  auto& cut = p.decoder.m_cue;
  if (!cut.Begin({0, 1}, 0, p.src->m_format.m_sampleRate, p.sink.stride,
                 p.decoder.m_pcmBuffer.getSize()))
    return false;
  p.decoder.SetStatus(STATUS_QUEUING);
  p.src->result = READ_EOF;
  if (p.decoder.GetDataSize() || p.decoder.ReadSamples(PACKET_SIZE) != RET_SLEEP ||
      p.decoder.GetDataSize() || p.decoder.GetStatus() != STATUS_ENDED || p.sink.calls)
    return false;

  p.decoder.Destroy();
  return !cut.Pending() && p.decoder.GetStatus() == STATUS_NO_FILE && !started;
}

// Two consecutive CD ticks, played from the start on one decoder.
// The next track must still start at sample 588 after a short write.
bool firstTwo(unsigned int channels, unsigned int width, bool wrap)
{
  constexpr unsigned int tick = 588;
  Playback p(channels, width, 2 * tick, wrap);
  auto& cut = p.decoder.m_cue;
  p.src->m_format.m_sampleRate = p.si.m_audioFormat.m_sampleRate = 44100;
  p.si.m_pcmFramesLeft = 573;
  if (!cut.Begin({0, 1}, 0, 44100, p.sink.stride, p.decoder.m_pcmBuffer.getSize()) ||
      cut.Inspect(0, 2.0 * DVD_TIME_BASE / 75, 44100, 2 * tick, p.src->input.size(), 0) ||
      !cut.Pending())
    return false;

  const unsigned int packet = PACKET_SIZE / channels;
  for (unsigned int i = 0; i < 2 * tick; i += packet)
  {
    if (i + packet >= 2 * tick)
      p.src->result = READ_EOF;
    if (p.decoder.ReadSamples(PACKET_SIZE) != RET_SUCCESS)
      return false;
  }
  if (!p.send(340) || !p.send(2 * tick) || p.si.m_pcmFramesLeft ||
      p.si.m_framesSent != tick || p.sink.bytes.size() != tick * p.sink.stride ||
      p.decoder.GetStatus() == STATUS_ENDED)
    return false;
  p.si.m_pcmFramesLeft = 573;
  cut.Continue({1, 2}, 26, p.si.m_pcmFramesLeft);
  return p.send(340) && p.send(2 * tick) && !p.si.m_pcmFramesLeft &&
         p.si.m_framesSent == 2 * tick && p.sink.bytes == p.src->input &&
         p.decoder.GetStatus() == STATUS_ENDED && p.sink.valid && started == 1;
}

} // namespace

int main()
{
  for (bool playing : {false, true})
    for (unsigned int writable : {2u, 4u})
    {
      Playback p(1, 1, 4);
      p.si.m_audioFormat.m_dataFormat = AE_FMT_RAW;
      p.si.m_started = playing;
      p.decoder.m_rawBuffer = p.src->input.data();
      p.decoder.m_rawBufferSize = 4;
      published.reset();
      if (p.send(writable) != (writable == 4) ||
          p.si.m_rawDialnorm.has_value() != (writable == 4) ||
          published.has_value() != (playing && writable == 4) ||
          (published && published != p.src->RawDialnorm()))
      {
        std::printf("FAIL raw audio priming or short write\n");
        return 1;
      }
    }

  unsigned int large = 0, shortTrack = 0, retry = 0, jump = 0, track = 0;
  for (unsigned int channels : {1, 2, 3, 4, 5, 6, 7, 8})
    for (unsigned int width : {1, 2, 3, 4, 8})
    {
      for (bool wrap : {false, true})
      {
        large += !packet(channels, width, wrap);
        track += !cue(channels, width, wrap, false);
        track += !cue(channels, width, wrap, true);
        track += !abandoned(channels, width, wrap);
        track += !firstTwo(channels, width, wrap);
        for (unsigned int first : {0, 1, 9, 22, 23})
          retry += !partial(channels, width, wrap, first);
      }
      for (unsigned int n : {1, 7, 17})
        shortTrack += !tail(channels, width, n);
      jump += !seek(channels, width);
      track += !emptyCue(channels, width);
    }
  std::printf("PCM failures: packets %u/80, short %u/120, writes %u/400, seeks %u/40, CUE %u/360\n",
              large, shortTrack, retry, jump, track);
  return large || shortTrack || retry || jump || track;
}
