// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The music player's packet reader and raw decoder against the passthrough
// codec. Compare every byte with draining the same codec directly.
#include "DVDStreamInfo.h"
#include "cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecPassthrough.h"
#include "cores/VideoPlayer/DVDCodecs/DVDCodecs.h"
#include "utils/AudioCueCut.h"
#include "utils/log.h"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/crc.h>
}

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using Bytes = std::vector<uint8_t>;
using Packets = std::vector<Bytes>;
using Info = CAEStreamInfo;

void require(bool value, const std::string& text)
{
  if (!value)
    throw std::runtime_error(text);
}

// The same generated TrueHD units and DTS frames as the transport tests.
#include "samples.inc"

#include "status.inc"

struct Input
{
  bool eof = true;
  bool aborted = false;
  bool IsEOF() const { return eof; }
  bool Aborted() const { return aborted; }
};

struct Demux
{
  virtual ~Demux() = default;
  Packets packets;
  unsigned reads = 0;
  unsigned index = 0;
  unsigned wait = 0;
  unsigned discarded = 0;
  unsigned other = 0;
  bool timestamp = false;
  bool seekable = true;
  DemuxPacket* Read()
  {
    ++reads;
    if (wait)
    {
      --wait;
      return new DemuxPacket;
    }
    if (discarded)
    {
      --discarded;
      auto* p = new DemuxPacket;
      p->m_inputDropped = true;
      return p;
    }
    if (other)
    {
      --other;
      auto* p = new DemuxPacket;
      p->iStreamId = 1;
      return p;
    }
    if (index >= packets.size())
      return nullptr;
    auto* p = new DemuxPacket;
    auto& b = packets.at(index);
    p->iStreamId = 0;
    p->pData = b.data();
    p->iSize = b.size();
    if (timestamp)
    {
      p->pts = index * 100000.0;
      p->duration = 100000.0;
    }
    ++index;
    return p;
  }
  bool SeekTime(int, bool)
  {
    if (!seekable)
      return false;
    index = 0;
    return true;
  }
};

struct AVIOContext
{
  int error = 0;
};

struct CDVDDemuxFFmpeg : Demux
{
  std::mutex m_critSection;
  AVIOContext io;
  struct Format
  {
    AVIOContext* pb;
  } format{&io};
  Format* m_pFormatContext = &format;
  struct
  {
    int result = AVERROR_EOF;
  } m_pkt;
  bool aborted = false;
  bool Aborted() const { return aborted; }
  bool ReadEnded();
};

#include "ended.inc"

struct CDVDDemuxUtils
{
  static void FreeDemuxPacket(DemuxPacket* packet)
  {
    packet->pData = nullptr;
    delete packet;
  }
};

struct Codec
{
  CProcessInfo process;
  CDVDAudioCodecPassthrough codec;
  unsigned ends = 0;
  unsigned adds = 0;
  bool refuse = false;
  explicit Codec(Info::DataType type) : codec(process, type)
  {
    CDVDStreamInfo hints;
    hints.codec = type == Info::STREAM_TYPE_TRUEHD ? AV_CODEC_ID_TRUEHD
                  : type == Info::STREAM_TYPE_EAC3 ? AV_CODEC_ID_EAC3
                                                   : AV_CODEC_ID_DTS;
    if (hints.codec == AV_CODEC_ID_DTS)
      hints.profile = type == Info::STREAM_TYPE_DTSHD_MA ? AV_PROFILE_DTS_HD_MA : AV_PROFILE_DTS;
    CDVDCodecOptions options;
    require(codec.Open(hints, options), "open");
  }
  void GetData(DVDAudioFrame& frame) { codec.GetData(frame); }
  bool AddData(const DemuxPacket& p)
  {
    ++adds;
    return !refuse && codec.AddData(p);
  }
  void EndOfStream()
  {
    ++ends;
    codec.EndOfStream();
  }
  void Reset() { codec.Reset(); }
};

struct VideoPlayerCodec
{
  Demux* m_pDemuxer;
  Codec* m_pAudioCodec;
  Input* m_pInputStream;
  std::atomic<bool>* m_readAbort;
  int m_nAudioStream = 0;
  int64_t m_TotalTime = 1000;
  unsigned m_nDecodedLen = 0;
  DVDAudioFrame m_audioFrame{};
  bool m_rawEnded = false;
  double m_skipToPts = DVD_NOPTS_VALUE;
  bool m_skipDecodedOutput = false;
  bool m_checkCueOrigin{false};
  KODI::UTILS::AUDIO_TIME::CueCut* m_seekCue{nullptr};
  struct Converter
  {
    void Reset() {}
  } m_converter{};
  bool EndProbe()
  {
#include "stream.inc"
  }
  bool Seek(int64_t ms);
  bool PacketIsBeforeSeek(const DemuxPacket& packet);
  int ReadRaw(uint8_t** buffer, int* size);
};

#include "reader.inc"

struct CAudioDecoder
{
  VideoPlayerCodec* m_codec;
  KODI::UTILS::AUDIO_TIME::CueCut m_cue;
  std::mutex m_critSection;
  int m_status = STATUS_QUEUING;
  int m_rawBufferSize = 0;
  bool m_canPlay = true;
  bool m_eof = false;
  uint8_t* m_rawBuffer = nullptr;
  explicit CAudioDecoder(VideoPlayerCodec* c) : m_codec(c) {}
  uint8_t* GetRawData(int& size);
  int ReadSamples(int);
  int64_t Seek(int64_t ms);
  struct
  {
    void Clear() {}
  } m_pcmBuffer;
};

#include "decode.inc"

Packets reference(Info::DataType type, const Packets& chunks, bool finish)
{
  Codec c(type);
  Packets out;
  auto drain = [&]
  {
    for (int i = 0; i < 500; ++i)
    {
      DVDAudioFrame f{};
      c.GetData(f);
      if (!f.nb_frames)
        return;
      out.emplace_back(f.data[0], f.data[0] + f.nb_frames);
    }
    throw std::runtime_error("codec did not drain");
  };
  for (const auto& b : chunks)
  {
    DemuxPacket p;
    p.pData = const_cast<uint8_t*>(b.data());
    p.iSize = b.size();
    require(c.AddData(p), "add");
    drain();
  }
  if (finish)
  {
    c.EndOfStream();
    drain();
  }
  return out;
}

struct Player
{
  Codec codec;
  Input input;
  std::atomic<bool> abort{false};
  VideoPlayerCodec reader;
  explicit Player(Info::DataType type, Demux& source)
    : codec(type), reader{&source, &codec, &input, &abort}
  {
  }
  Packets receive()
  {
    CAudioDecoder audio(&reader);
    return receive(audio);
  }
  Packets receive(CAudioDecoder& audio)
  {
    Packets packets;
    for (unsigned count = 0; !audio.m_eof && count < 1000; ++count)
    {
      require(audio.ReadSamples(1024) != RET_ERROR, "read");
      int size = 0;
      if (auto* data = audio.GetRawData(size))
        packets.emplace_back(data, data + size);
    }
    require(audio.m_eof, "end");
    return packets;
  }
  int step()
  {
    int size = -1;
    uint8_t* data = nullptr;
    int result = reader.ReadRaw(&data, &size);
    require(!size && !data, "unexpected output");
    return result;
  }
};

Packets join(const Packets& packets)
{
  Bytes b;
  for (const auto& p : packets)
    b.insert(b.end(), p.begin(), p.end());
  return {b};
}

Packets generate(Info::DataType type, unsigned count)
{
  Packets chunks;
  if (type == Info::STREAM_TYPE_TRUEHD)
    count *= 24;
  for (unsigned i = 0; i < count; ++i)
  {
    if (type == Info::STREAM_TYPE_TRUEHD)
      chunks.push_back(unit(i, 65520 + i * 40, 0, 128, i % 16 == 0));
    else if (type == Info::STREAM_TYPE_EAC3)
    {
      Bytes b(128, 0);
      b[0] = 0x0b;
      b[1] = 0x77;
      b[3] = 63;
      b[4] = 0x34;
      b[5] = 0x80;
      b[36] = i + 1;
      chunks.push_back(std::move(b));
    }
    else
      chunks.push_back(synthetic(i + 1, 48000, 512, 1008,
                                 type == Info::STREAM_TYPE_DTSHD_MA ? 1040 : 0).bytes);
  }
  return chunks;
}

unsigned int groups = 0;
unsigned int failures = 0;

template<class F>
void check(const std::string& label, F test)
{
  ++groups;
  try
  {
    test();
    std::printf("PASS\t%s\n", label.c_str());
  }
  catch (const std::exception& e)
  {
    ++failures;
    std::printf("FAIL\t%s\t%s\n", label.c_str(), e.what());
  }
}

constexpr auto MAT = Info::STREAM_TYPE_TRUEHD;
constexpr auto HD = Info::STREAM_TYPE_DTSHD_MA;
constexpr auto CORE = Info::STREAM_TYPE_DTSHD_CORE;
constexpr auto EAC3 = Info::STREAM_TYPE_EAC3;

void ordinary()
{
  for (auto type : {MAT, CORE, HD, EAC3})
  {
    const std::string label =
        type == MAT ? "TrueHD" : type == HD ? "DTS-HD" : type == CORE ? "DTS" : "E-AC-3";
    for (unsigned n : {1, 2, 5})
      for (bool together : {false, true})
      {
        if (n == 1 && together)
          continue;
        check(label + " " + std::to_string(n) + (together ? " joined" : " separate"), [=]
        {
          Demux input;
          input.packets = generate(type, n);
          if (together)
            input.packets = join(input.packets);
          auto expected = reference(type, input.packets, true);
          require(expected.size() == n, "reference count");
          Player p(type, input);
          require(p.receive() == expected, "payload");
          require(input.reads == input.packets.size() + 1 && p.codec.adds == input.packets.size(),
                  "read count");
          require(p.step() == READ_EOF && p.codec.ends == 1 &&
                      input.reads == input.packets.size() + 1, "repeat end");
        });
      }
  }
}

void ends()
{
  auto one = join(generate(MAT, 1));
  const auto last = reference(MAT, one, true);
  require(last.size() == 1 && reference(MAT, one, false).empty(), "test needs a pending burst");
  auto pending = [&](const char* name, bool finish, auto setup)
  {
    check(name, [&]
    {
      CDVDDemuxFFmpeg ff;
      ff.packets = one;
      Player p(MAT, ff);
      setup(ff, p);
      require(p.receive() == (finish ? last : Packets{}), "end");
      require(p.codec.ends == (finish ? 1u : 0u), "end count");
    });
  };
  pending("reader canceled", false, [](auto&, auto& p) { p.abort = true; });
  pending("input aborted", false, [](auto&, auto& p) { p.input.aborted = true; });
  pending("demuxer aborted", false, [](auto& f, auto&) { f.aborted = true; });
  pending("demuxer error", false, [](auto& f, auto&) { f.m_pkt.result = AVERROR(EIO); });
  pending("stream error", false, [](auto& f, auto&) { f.io.error = AVERROR(EIO); });
  pending("retry is not the end", false, [](auto& f, auto&) { f.m_pkt.result = AVERROR(EAGAIN); });
  pending("no container", false, [](auto& f, auto&) { f.m_pFormatContext = nullptr; });
  pending("container end before input end", true, [](auto&, auto& p) { p.input.eof = false; });
  pending("container with no byte stream", true, [](auto& f, auto&) { f.format.pb = nullptr; });
  pending("end of byte stream", true, [](auto& f, auto&) { f.io.error = AVERROR_EOF; });

  check("unconfirmed input end", [&]
  {
    Demux input;
    input.packets = one;
    Player p(MAT, input);
    p.input.eof = false;
    require(p.receive().empty() && p.codec.ends == 0, "early end");
  });
  check("empty file", []
  {
    Demux input;
    Player p(CORE, input);
    require(p.receive().empty() && p.codec.ends == 1 && input.reads == 1, "empty");
  });
  check("truncated extension", []
  {
    Demux input;
    input.packets = generate(HD, 1);
    input.packets[0].pop_back();
    Player p(HD, input);
    require(p.receive().empty(), "partial");
  });
}

void progress()
{
  check("retry without blocking", []
  {
    CDVDDemuxFFmpeg ff;
    ff.packets = generate(HD, 1);
    ff.wait = 2;
    Player p(HD, ff);
    require(p.step() == READ_SUCCESS && ff.reads == 1 && !p.codec.ends, "first retry");
    require(p.step() == READ_SUCCESS && ff.reads == 2 && !p.codec.ends, "second retry");
    require(p.receive() == ff.packets && p.codec.adds == 1 && ff.reads == 4, "retry payload");
  });
  check("other stream and dropped input", []
  {
    Demux input;
    input.discarded = 1;
    input.other = 1;
    input.packets = generate(HD, 1);
    Player p(HD, input);
    int size = 0;
    uint8_t* data = nullptr;
    require(p.reader.ReadRaw(&data, &size) == READ_SUCCESS && data && size > 0 &&
                Bytes(data, data + size) == input.packets[0] && input.reads == 3 &&
                p.codec.adds == 1, "first read");
  });
  check("seek after end", []
  {
    Demux input;
    input.packets = generate(HD, 2);
    input.timestamp = true;
    Player p(HD, input);
    // A request may arrive after the decoder has reached the end but
    // before the player has retired this stream. Use the same decoder.
    CAudioDecoder audio(&p.reader);
    require(p.receive(audio) == input.packets && p.codec.ends == 1 &&
                audio.m_status == STATUS_ENDED, "before seek");
    require(audio.Seek(120) && audio.m_status == STATUS_PLAYING && !audio.m_eof, "resume state");
    require(p.receive(audio) == Packets{input.packets[1]} && p.codec.ends == 2, "after seek");

    // Repeat before polling the final output buffer.
    require(audio.Seek(120) && audio.ReadSamples(1024) == RET_SUCCESS, "seek");
    int size = 0;
    require(audio.GetRawData(size) && size > 0 && audio.ReadSamples(1024) == RET_SLEEP &&
                audio.m_status == STATUS_ENDING, "ending");
    input.seekable = false;
    require(!audio.Seek(0) && audio.m_status == STATUS_ENDING && audio.m_eof, "failed seek");
    input.seekable = true;
    require(audio.Seek(0) && audio.m_status == STATUS_PLAYING && !audio.m_eof, "resume ending");
    require(p.receive(audio) == input.packets && p.codec.ends == 4, "new data");
  });
  check("track change", []
  {
    Demux input;
    input.packets = generate(CORE, 1);
    Player p(CORE, input);
    require(p.receive() == input.packets, "first track");
    Codec next(HD);
    p.reader.m_pAudioCodec = &next;
    input.index = 0;
    input.packets = generate(HD, 2);
    require(p.reader.EndProbe(), "probe");
    require(p.receive() == input.packets && next.ends == 1, "next track");
  });
  check("seek discards queued bursts", []
  {
    Demux input;
    input.packets = join(generate(HD, 5));
    Player p(HD, input);
    int size = 0;
    uint8_t* data = nullptr;
    require(p.reader.ReadRaw(&data, &size) == READ_SUCCESS && data && size > 0 &&
                Bytes(data, data + size) == generate(HD, 1).front(), "first burst");
    require(p.reader.Seek(0), "seek");
    input.packets = {synthetic(33, 48000, 512, 1008, 1040).bytes};
    require(p.receive() == input.packets, "stale burst");
  });
  check("refused input", []
  {
    Demux input;
    input.packets = generate(HD, 1);
    Player p(HD, input);
    p.codec.refuse = true;
    require(p.step() == READ_ERROR && p.codec.ends == 0, "not accepted");
  });
  check("split sync frame", []
  {
    Demux input;
    auto all = join(generate(EAC3, 2));
    const auto& b = all.front();
    input.packets = {Bytes(b.begin(), b.begin() + 55), Bytes(b.begin() + 55, b.end())};
    Player p(EAC3, input);
    require(p.receive() == generate(EAC3, 2), "split payload");
  });
}
} // namespace

int main()
{
  ordinary();
  ends();
  progress();
  std::printf("groups=%u failures=%u\n", groups, failures);
  return groups != 40 || failures ? 1 : 0;
}
