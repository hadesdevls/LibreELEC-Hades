// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Real decoder, stream selection, sample widths, layouts, and ring. The
// simulated demuxer can replace streams during a probe, just as on seek.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "AudioDecoder.h"
#include "AEAudioFormat.h"

struct CAEUtil
{
  static unsigned int DataFormatToBits(AEDataFormat format);
};

namespace
{
unsigned int calls, failures;
size_t largest;
void* RingAllocation(size_t bytes)
{
  ++calls;
  largest = std::max(bytes, largest);
  if (failures)
  {
    --failures;
    return nullptr;
  }
  // The overflow cases must never make a large real allocation.
  return bytes <= 4 * 1024 * 1024 ? std::malloc(bytes) : nullptr;
}

constexpr int LOGERROR = 1, LOGINFO = 2, LOGWARNING = 3, LOGDEBUG = 4;
struct CLog
{
  template<class... Args> static void Log(Args...) {}
};
struct CSettings
{
  enum { SETTING_CACHEAUDIO_INTERNET, SETTING_CACHE_HARDDISK,
         SETTING_CACHEAUDIO_DVDROM, SETTING_CACHEAUDIO_LAN };
  int GetInt(int) { return 0; }
};
struct CServiceBroker
{
  static CServiceBroker* GetSettingsComponent()
  {
    static CServiceBroker broker;
    return &broker;
  }
  std::shared_ptr<CSettings> GetSettings() { return std::make_shared<CSettings>(); }
};
struct URIUtils
{
  static bool IsHD(const std::string&) { return true; }
  static bool IsOnDVD(const std::string&) { return false; }
  static bool IsOnLAN(const std::string&) { return false; }
};
enum class SourceType { LOCAL, OPTICAL_DISC };
struct ReplayGain
{
  enum { ALBUM, TRACK };
  bool Valid() const { return false; }
  ReplayGain Get(int) const { return {}; }
  void Set(int, ReplayGain) {}
};
struct Tag
{
  ReplayGain GetReplayGain() const { return {}; }
  void SetReplayGain(ReplayGain) {}
  int GetDuration() const { return 0; }
};
} // namespace

class CFileItem
{
public:
  bool IsHD() const { return true; }
  bool IsOnDVD() const { return false; }
  SourceType GetDriveType() const { return SourceType::LOCAL; }
  std::string GetPath() const { return {}; }
  std::string GetDynPath() const { return {}; }
  bool HasMusicInfoTag() const { return false; }
  const Tag* GetMusicInfoTag() const { return &tag; }
  Tag tag;
};

class ICodec
{
public:
  virtual ~ICodec() = default;
  virtual int GetStreamCount() const { return 1; }
  virtual bool SetStream(int) { return false; }
  bool Init(const CFileItem&, unsigned int) { return true; }
  void SetReadAbort(const std::atomic<bool>*) {}
  void SetTotalTime(int64_t time) { m_TotalTime = time; }
  bool Seek(int64_t time) { return time >= 0 && time <= m_TotalTime; }
  int ReadPCM(uint8_t* data, size_t bytes, size_t* actual)
  {
    std::memset(data, 42, bytes);
    *actual = bytes;
    return READ_SUCCESS;
  }
  int ReadRaw(uint8_t** data, int* bytes)
  {
    *data = packet;
    *bytes = sizeof(packet);
    return READ_SUCCESS;
  }
  uint8_t packet[3]{12, 34, 56};
  int m_bitsPerSample = 16, m_bitsPerCodedSample = 16;
  int64_t m_TotalTime = 10000;
  AEAudioFormat m_format;
  Tag m_tag;
};

struct CodecFactory
{
  static inline ICodec* next;
  static ICodec* CreateCodecDemux(const CFileItem&, unsigned int)
  {
    return std::exchange(next, nullptr);
  }
};

enum class StreamType { AUDIO };
struct CDemuxStreamAudio
{
  int64_t demuxerId;
  int uniqueId;
  StreamType type{StreamType::AUDIO};
};
struct Demux
{
  // The last two tracks are otherwise indistinguishable.
  CDemuxStreamAudio a{91, 8}, b{91, 11}, c{91, 9};
  std::vector<CDemuxStreamAudio*> tracks{&a, &b, &c};
  auto GetStreams() const { return tracks; }
};

class VideoPlayerCodec : public ICodec
{
public:
  enum class SwitchResult { OK, NOT_STARTED, FAILED };
  Demux demux;
  Demux* m_pDemuxer = &demux;
  int m_nAudioStream = demux.a.uniqueId;
  std::function<SwitchResult(VideoPlayerCodec&, int)> probe;
  SwitchResult SwitchToStream(CDemuxStreamAudio* stream, CDemuxStreamAudio*)
  {
    m_nAudioStream = stream->uniqueId;
    m_TotalTime = 123;
    return probe ? probe(*this, stream->uniqueId) : SwitchResult::OK;
  }
  int GetStreamCount() const override;
  bool SetStream(int) override;
  CDemuxStreamAudio* GetAudioStream(int) const;
  std::vector<CDemuxStreamAudio*> GetAudioStreams() const;
  std::optional<std::pair<int64_t, int>> GetStreamId(int, bool) const;
};

#include "open.inc"

namespace
{
using Result = VideoPlayerCodec::SwitchResult;
struct Checks
{
  int failed = 0, total = 0;
  void operator()(const char* what, bool ok)
  {
    ++total;
    if (!ok)
    {
      std::fprintf(stderr, "PCM buffer: %s\n", what);
      ++failed;
    }
  }
} opens, switches, restores, raw;

void Format(ICodec& c, AEDataFormat format, int bits, unsigned int rate = 48000)
{
  c.m_format = {};
  c.m_format.m_channelLayout = AE_CH_LAYOUT_2_0;
  c.m_format.m_sampleRate = rate;
  c.m_format.m_dataFormat = format;
  c.m_bitsPerSample = bits;
}

bool Open(CAudioDecoder& d, ICodec* c, int index = 0, int fail = 0)
{
  calls = largest = 0;
  failures = fail;
  CodecFactory::next = c;
  return d.Create({}, 0, index);
}

bool Closed(CAudioDecoder& d)
{
  return !d.IsUsable() && !d.GetCodec() && !d.m_pcmBuffer.getSize() &&
         !d.m_rawBufferSize && d.GetStatus() == STATUS_NO_FILE && d.ReadSamples(2) == RET_SLEEP;
}

bool Plays(CAudioDecoder& d, int index, unsigned int rate, unsigned int bytes,
           int64_t total = 10000)
{
  return d.IsUsable() && d.GetStreamIndex() == index && d.TotalTime() == total &&
         d.GetFormat().m_sampleRate == rate && d.m_pcmBuffer.getSize() == bytes &&
         d.m_startThresholdBytes == bytes / 10 && d.Seek(total / 2) &&
         d.ReadSamples(8) == RET_SUCCESS && d.m_pcmBuffer.getMaxReadSize() == 16;
}

VideoPlayerCodec* Player()
{
  auto* c = new VideoPlayerCodec;
  Format(*c, AE_FMT_S16NE, 16);
  return c;
}

void OpenTests()
{
  CAudioDecoder d;
  auto invalid = [&](const char* label, int bits, unsigned int rate, AEDataFormat fmt = AE_FMT_S16NE)
  {
    auto* c = new ICodec;
    Format(*c, fmt, bits, rate);
    opens(label, !Open(d, c) && Closed(d) && !calls);
  };
  invalid("zero rate", 16, 0);
  invalid("zero width", 0, 48000);
  invalid("negative width", -16, 48000);
  invalid("partial byte", 17, 48000);
  invalid("unknown format", 16, 48000, AE_FMT_INVALID);
  invalid("width differs from format", 8, 48000);
  invalid("padded 24-bit samples in a three-byte slot", 24, 48000, AE_FMT_S24NE4);
  invalid("ring size wraps to zero", 16, 1u << 29);
  invalid("ring size wraps to eight", 16, (1u << 29) + 1);
  invalid("packet would wrap a ring offset", 16, (1u << 29) - 1);
  invalid("maximum rate", 16, std::numeric_limits<unsigned int>::max());
  auto* empty = Player();
  empty->m_format.m_channelLayout.Reset();
  opens("zero channels", !Open(d, empty) && Closed(d) && !calls);
  opens("allocation failed", !Open(d, Player(), 0, 1) && calls == 1 && Closed(d));
  opens("preferred allocation failed", !Open(d, Player(), 1, 1) && calls == 1 && Closed(d));
  for (auto [fmt, width] : {std::pair{AE_FMT_U8, 8}, {AE_FMT_S16NE, 16}, {AE_FMT_S24NE3, 24},
                           {AE_FMT_S24NE4, 32}, {AE_FMT_FLOAT, 32}, {AE_FMT_DOUBLE, 64}})
  {
    auto* c = new ICodec;
    Format(*c, fmt, width);
    opens("valid width", Open(d, c) && calls == 1 && largest == size_t(24000 * width) &&
          d.m_pcmBuffer.getSize() == largest && d.IsUsable());
  }
  auto* plain = new ICodec;
  Format(*plain, AE_FMT_S16NE, 16);
  opens("single-stream decoder", Open(d, plain) && !d.SetStream(1) && calls == 1 &&
        Plays(d, 0, 48000, 384000));
  opens("missing preference", Open(d, Player(), 4) && Plays(d, 0, 48000, 384000));
  opens("preferred track", Open(d, Player(), 1) && calls == 1 && Plays(d, 1, 48000, 384000, 123));
}

void SwitchTests()
{
  CAudioDecoder d;
  auto* c = Player();
  c->probe = [](auto& codec, int id)
  {
    Format(codec, AE_FMT_S16NE, 16, id == 9 ? 96000 : 48000);
    return Result::OK;
  };
  switches("same-size reuse", Open(d, c) && Plays(d, 0, 48000, 384000) && d.SetStream(1) &&
           !d.m_pcmBuffer.getMaxReadSize() && calls == 1 && Plays(d, 1, 48000, 384000));
  calls = 0;
  switches("different size", d.SetStream(2) && calls == 1 && Plays(d, 2, 96000, 768000));
  switches("out-of-range index", !d.SetStream(4) && Plays(d, 2, 96000, 768000));
  switches("return to first", d.SetStream(0) && Plays(d, 0, 48000, 384000));

  auto* bad = Player();
  bad->probe = [](auto& codec, int id)
  {
    Format(codec, AE_FMT_S16NE, 16, id == 9 ? 0 : 48000);
    return Result::OK;
  };
  switches("invalid format", Open(d, bad) && !d.SetStream(2) && calls == 1 &&
           Plays(d, 0, 48000, 384000));

  // No probe has run, so there is nothing to restore or give up
  auto* unclear = Player();
  unclear->demux.b.uniqueId = unclear->demux.a.uniqueId;
  bool probed = false;
  unclear->probe = [&](auto&, int)
  {
    probed = true;
    return Result::OK;
  };
  switches("playing stream not identified", Open(d, unclear) && !d.SetStream(2) && !probed &&
           Plays(d, 0, 48000, 384000));

  auto* replace = Player();
  replace->probe = [](auto& codec, int id)
  {
    if (id == 9)
      ++codec.demux.c.demuxerId;
    return Result::OK;
  };
  switches("changed target identity", Open(d, replace) && !d.SetStream(2) &&
           Plays(d, 0, 48000, 384000));
}

void RestoreTests()
{
  CAudioDecoder d;
  auto attempt = [&](const char* what, auto change, bool recover = false, int fail = 1)
  {
    auto* c = Player();
    int probes = 0;
    c->probe = [&](auto& codec, int id)
    {
      ++probes;
      Format(codec, AE_FMT_S16NE, 16, id == 8 ? 96000 : 48000);
      if (probes == 1)
        return Result::OK; // first open prefers the second stream
      return change(codec, probes);
    };
    const bool opened = Open(d, c, 1);
    d.SetTotalTime(10000); // a cue track can override the demuxer duration
    failures = fail;
    const bool rejected = opened && !d.SetStream(0);
    restores(what, rejected && probes >= 2 &&
             (recover ? (probes == 3 && Plays(d, 1, 48000, 384000)) : Closed(d)));
  };
  const auto unchanged = [](auto&, int) { return Result::OK; };
  attempt("reallocate old queue", unchanged, true);
  attempt("both allocations failed", unchanged, false, 2);
  attempt("old stream cannot reopen", [](auto&, int n)
          { return n == 3 ? Result::NOT_STARTED : Result::OK; });
  attempt("old rate differs", [](auto& c, int n)
          { if (n == 3) ++c.m_format.m_sampleRate; return Result::OK; });
  attempt("old width differs", [](auto& c, int n)
          { if (n == 3) c.m_bitsPerSample = 32; return Result::OK; });
  attempt("old coded width differs", [](auto& c, int n)
          { if (n == 3) c.m_bitsPerCodedSample = 24; return Result::OK; });
  attempt("old layout differs", [](auto& c, int n)
          {
            const AEChannel reverse[] = {AE_CH_FR, AE_CH_FL, AE_CH_NULL};
            if (n == 3)
              c.m_format.m_channelLayout = reverse;
            return Result::OK;
          });
  attempt("different original PCM source", [](auto& c, int n)
          {
            if (n == 3)
              c.m_format.m_streamInfo.m_pcmSource = CAEStreamInfo::PcmSource::DSD64;
            return Result::OK;
          });
  attempt("identical streams swapped during probe", [](auto& c, int n)
          { if (n == 2) std::swap(c.demux.tracks[1], c.demux.tracks[2]); return Result::OK; });
  attempt("identical streams swapped on recovery", [](auto& c, int n)
          { if (n == 3) std::swap(c.demux.tracks[1], c.demux.tracks[2]); return Result::OK; });
  attempt("different demuxer, same unique ID", [](auto& c, int n)
          { if (n == 3) ++c.demux.b.demuxerId; return Result::OK; });
  attempt("duplicate unique ID", [](auto& c, int n)
          { if (n == 3) c.demux.c.uniqueId = c.demux.b.uniqueId; return Result::OK; });
  attempt("carrier rate differs", [](auto& c, int n)
          { if (n == 3) ++c.m_format.m_streamInfo.m_sampleRate; return Result::OK; });
  attempt("DTS samples differ", [](auto& c, int n)
          { if (n == 3) ++c.m_format.m_streamInfo.m_dtsSamples; return Result::OK; });
  attempt("DTS period differs", [](auto& c, int n)
          { if (n == 3) ++c.m_format.m_streamInfo.m_dtsPeriod; return Result::OK; });
  attempt("previous stream gone", [](auto& c, int n)
          { if (n == 2) c.demux.tracks.resize(1); return Result::OK; });
  attempt("wrong stream active", [](auto& c, int n)
          { if (n == 3) c.m_nAudioStream = 9; return Result::OK; });
  attempt("failed probe restored by codec", [](auto&, int n)
          { return n == 2 ? Result::FAILED : Result::OK; }, true, 0);
  attempt("codec restored incompatible format", [](auto& c, int n)
          { if (n == 3) ++c.m_format.m_sampleRate; return n == 2 ? Result::FAILED : Result::OK; },
          false, 0);
}

void RawTests()
{
  CAudioDecoder d;
  auto* c = Player();
  Format(*c, AE_FMT_RAW, 8);
  c->probe = [](auto& codec, int id)
  {
    Format(codec, id == 8 ? AE_FMT_RAW : AE_FMT_S16NE, id == 8 ? 8 : 16);
    return Result::OK;
  };
  auto packet = [&]
  {
    int bytes = -1;
    if (d.ReadSamples(8) != RET_SUCCESS)
      return false;
    auto* data = d.GetRawData(bytes);
    return data && bytes == 3 && !std::memcmp(data, "\x0c\x22\x38", 3) && !d.GetRawData(bytes);
  };
  raw("raw opens without PCM", Open(d, c, 0, 1) && !calls && packet());
  raw("restore raw after PCM allocation failure", !d.SetStream(1) && d.IsUsable() &&
      d.GetStreamIndex() == 0 && d.TotalTime() == 10000 && !d.m_pcmBuffer.getSize() && packet());
  raw("raw to PCM", d.ReadSamples(8) == RET_SUCCESS && d.SetStream(1) && !d.m_rawBufferSize &&
      Plays(d, 1, 48000, 384000));
  raw("PCM to raw", d.SetStream(0) && !d.m_pcmBuffer.getSize() && packet());
  raw("destroy drops borrowed raw packet", d.ReadSamples(8) == RET_SUCCESS &&
      (d.Destroy(), Closed(d)));
}
} // namespace

int main()
{
  OpenTests();
  SwitchTests();
  RestoreTests();
  RawTests();
  std::printf("PCM buffer failures: opens %d/%d, switches %d/%d, restoration %d/%d, raw %d/%d\n",
              opens.failed, opens.total, switches.failed, switches.total, restores.failed,
              restores.total, raw.failed, raw.total);
  return opens.failed || switches.failed || restores.failed || raw.failed;
}
