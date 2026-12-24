/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Seek inside decoded FLAC frames through the music player's own read loop.
 *  No input files or audio device. The source is interleaved signed 16-bit PCM.
 */
#include "cores/VideoPlayer/Interface/TimingConstants.h"
#include "utils/AudioPlaybackTime.h"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mem.h>
}

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using Bytes = std::vector<uint8_t>;
#include "status.inc"

void Require(bool ok, const char* text)
{
  if (!ok)
    throw std::runtime_error(text);
}

template<typename T, void (*Release)(T**)>
struct Free
{
  void operator()(T* p) const { Release(&p); }
};

using Context = std::unique_ptr<AVCodecContext, Free<AVCodecContext, avcodec_free_context>>;
using Frame = std::unique_ptr<AVFrame, Free<AVFrame, av_frame_free>>;
using Packet = std::unique_ptr<AVPacket, Free<AVPacket, av_packet_free>>;

struct Flac
{
  unsigned int rate;
  int channels;
  int block;
  Bytes pcm;
  Bytes stream;
  explicit Flac(unsigned int sampleRate, int count = 2) : rate(sampleRate), channels(count)
  {
    const AVCodec* enc = avcodec_find_encoder(AV_CODEC_ID_FLAC);
    Context codec(avcodec_alloc_context3(enc));
    Require(enc && codec, "FLAC encoder");
    codec->sample_fmt = AV_SAMPLE_FMT_S16;
    codec->sample_rate = rate;
    codec->time_base = {1, static_cast<int>(rate)};
    av_channel_layout_default(&codec->ch_layout, channels);
    Require(avcodec_open2(codec.get(), enc, nullptr) == 0 && codec->extradata_size == 34,
            "FLAC encoder parameters");
    block = codec->frame_size;
    Require(block > 0, "FLAC block size");
    // A last STREAMINFO block followed by real frames, all in memory.
    stream = {'f', 'L', 'a', 'C', 0x80, 0, 0, 34};
    stream.insert(stream.end(), codec->extradata, codec->extradata + 34);
    Packet packet(av_packet_alloc());
    Frame frame(av_frame_alloc());
    Require(packet && frame, "allocate input");
    frame->format = AV_SAMPLE_FMT_S16;
    frame->sample_rate = rate;
    frame->nb_samples = block;
    Require(av_channel_layout_copy(&frame->ch_layout, &codec->ch_layout) == 0 &&
                av_frame_get_buffer(frame.get(), 0) == 0,
            "allocate samples");
    for (int b = 0; b <= 12; ++b)
    {
      if (b < 12)
      {
        if (b == 11)
          frame->nb_samples = block / 2 + 17;
        Require(av_frame_make_writable(frame.get()) == 0, "writable samples");
        frame->pts = b * block;
        auto* data = reinterpret_cast<int16_t*>(frame->data[0]);
        for (int i = 0; i < frame->nb_samples; ++i)
          for (int ch = 0; ch < channels; ++ch)
          {
            const unsigned int n = static_cast<unsigned int>(frame->pts + i);
            *data++ = static_cast<int16_t>(((n * (2 * ch + 1)) ^ (n >> (ch + 1))) + 101 * ch);
          }
        const auto size = 2 * channels * frame->nb_samples;
        pcm.insert(pcm.end(), frame->data[0], frame->data[0] + size);
      }
      Require(avcodec_send_frame(codec.get(), b < 12 ? frame.get() : nullptr) == 0, "encode");
      for (;;)
      {
        const int r = avcodec_receive_packet(codec.get(), packet.get());
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
          break;
        Require(r == 0, "encoded frame");
        if (packet->size > 0)
          stream.insert(stream.end(), packet->data, packet->data + packet->size);
        av_packet_unref(packet.get());
      }
    }
  }
};

struct Input
{
  const Bytes& data;
  size_t pos{0};
  static int Read(void* opaque, uint8_t* dst, int max)
  {
    auto& in = *static_cast<Input*>(opaque);
    const size_t n = std::min(in.data.size() - in.pos, static_cast<size_t>(max));
    if (!n)
      return AVERROR_EOF;
    std::memcpy(dst, in.data.data() + in.pos, n);
    in.pos += n;
    return static_cast<int>(n);
  }
};

struct DemuxPacket
{
  AVPacket* av;
  double pts;
  double dts;
  double duration;
  int iStreamId{0};
  int iSideDataElems{0};
};

struct CDVDDemuxUtils
{
  static void FreeDemuxPacket(DemuxPacket* p) { delete p; }
};

struct Demux
{
  std::vector<Packet> packets;
  AVRational clock{};
  size_t index{0};
  bool success{true};
  size_t preroll{1};
  bool missing{false};
  bool dtsOnly{false};
  int sideData{0};
  double fraction{0};
  double extra{0};

  explicit Demux(const Flac& source)
  {
    Input input{source.stream};
    auto* buffer = static_cast<unsigned char*>(av_malloc(4096));
    Require(buffer != nullptr, "allocate input buffer");
    AVIOContext* io = avio_alloc_context(buffer, 4096, 0, &input, Input::Read, nullptr, nullptr);
    AVFormatContext* av = avformat_alloc_context();
    Require(io && av, "allocate format");
    av->pb = io;
    av->flags |= AVFMT_FLAG_CUSTOM_IO;
    const AVInputFormat* fmt = av_find_input_format("flac");
    Require(fmt && avformat_open_input(&av, nullptr, fmt, nullptr) == 0, "open FLAC stream");
    Require(avformat_find_stream_info(av, nullptr) >= 0 && av->nb_streams == 1 &&
                av->streams[0]->codecpar->codec_id == AV_CODEC_ID_FLAC,
            "FLAC stream");
    clock = av->streams[0]->time_base;
    for (;;)
    {
      Packet packet(av_packet_alloc());
      Require(packet != nullptr, "allocate packet");
      const int r = av_read_frame(av, packet.get());
      if (r == AVERROR_EOF)
        break;
      Require(r == 0, "demux FLAC packet");
      packets.push_back(std::move(packet));
    }
    avformat_close_input(&av);
    av_freep(&io->buffer);
    avio_context_free(&io);
    Require(packets.size() == 12 && clock.num == 1 && clock.den == static_cast<int>(source.rate),
            "packet count and time base");
    for (size_t i = 0; i < packets.size(); ++i)
      Require(packets[i]->pts == static_cast<int64_t>(i) * source.block &&
                  packets[i]->duration == (i == 11 ? source.block / 2 + 17 : source.block),
              "absolute timestamps and duration");
  }

  // Seek to an earlier packet just as a file index can do. Packet bytes,
  // timestamps and durations all come from libavformat.
  bool SeekTime(int time, bool back)
  {
    Require(back, "backward seek");
    const int64_t sample = static_cast<int64_t>(time) * clock.den / 1000;
    index = 0;
    while (index + 1 < packets.size() && packets[index + 1]->pts <= sample)
      ++index;
    index -= std::min(index, preroll);
    return success;
  }

  DemuxPacket* Read()
  {
    if (index >= packets.size())
      return nullptr;
    auto* packet = packets[index++].get();
    const double pts = DVD_SEC_TO_TIME(static_cast<double>(packet->pts) / clock.den) + fraction;
    return new DemuxPacket{packet, missing || dtsOnly ? DVD_NOPTS_VALUE : pts,
                           missing ? DVD_NOPTS_VALUE : pts,
                           DVD_SEC_TO_TIME(static_cast<double>(packet->duration) / clock.den) + extra,
                           0, sideData};
  }
};

// The frame converter for equal rates and matching interleaved formats
// returns the samples of the frame and its byte count without mixing.
struct Format
{
  unsigned int m_sampleRate;
};
struct Audio
{
  unsigned int nb_frames{};
  Format format{};
  const uint8_t* samples{};
  bool hasDownmix{};
  double centerMixLevel{};
  double surroundMixLevel{};
  bool passthrough{};
};

struct Codec
{
  Context decoder;
  Frame frame{av_frame_alloc()};
  unsigned int channels;
  unsigned int accepted{0};
  explicit Codec(const Flac& source) : channels(source.channels)
  {
    const AVCodec* dec = avcodec_find_decoder(AV_CODEC_ID_FLAC);
    decoder.reset(avcodec_alloc_context3(dec));
    Require(dec && decoder && frame, "FLAC decoder");
    decoder->extradata = static_cast<uint8_t*>(av_mallocz(34 + AV_INPUT_BUFFER_PADDING_SIZE));
    Require(decoder->extradata != nullptr, "decoder data");
    std::memcpy(decoder->extradata, source.stream.data() + 8, 34);
    decoder->extradata_size = 34;
    Require(avcodec_open2(decoder.get(), dec, nullptr) == 0, "open FLAC decoder");
  }
  void Reset() { avcodec_flush_buffers(decoder.get()); }
  bool AddData(const DemuxPacket& p)
  {
    ++accepted;
    AVPacket packet{};
    packet.data = p.av->data;
    packet.size = p.av->size;
    packet.pts = p.pts == DVD_NOPTS_VALUE ? AV_NOPTS_VALUE : static_cast<int64_t>(p.pts);
    packet.dts = p.dts == DVD_NOPTS_VALUE ? AV_NOPTS_VALUE : static_cast<int64_t>(p.dts);
    Require(avcodec_send_packet(decoder.get(), &packet) == 0, "send FLAC packet");
    return true;
  }
  void GetData(Audio& out)
  {
    out = {};
    const int ret = avcodec_receive_frame(decoder.get(), frame.get());
    if (ret == AVERROR(EAGAIN))
      return;
    Require(ret == 0 && frame->format == AV_SAMPLE_FMT_S16 &&
                frame->ch_layout.nb_channels == static_cast<int>(channels),
            "decode interleaved FLAC");
    out.nb_frames = frame->nb_samples;
    out.format.m_sampleRate = frame->sample_rate;
    out.samples = frame->data[0];
  }
};

struct Converter
{
  unsigned int stride;
  void Reset() {}
  void SetDownmixLevels(double, double) {}
  bool Convert(const Audio& frame, const uint8_t*& data, size_t& bytes)
  {
    data = frame.samples;
    bytes = static_cast<size_t>(frame.nb_frames) * stride;
    return bytes != 0;
  }
};

// No downmix or gain adjustment.
struct CSettings
{
  static constexpr int SETTING_AUDIOOUTPUT_HADESDOWNMIXLEVELS = 0;
  static constexpr int SETTING_AUDIOOUTPUT_HADESCENTRELEVEL = 1;
  CSettings* GetSettings() { return this; }
  bool GetBool(int) { return false; }
  double GetNumber(int) { return 0; }
};
struct CServiceBroker
{
  static CSettings* GetSettingsComponent()
  {
    static CSettings settings;
    return &settings;
  }
};
namespace KODI::AE::DOWNMIX
{
bool MusicLevels(bool, double, double, bool, double, double&, double&) { return false; }
}
constexpr int LOGINFO = 0;
struct CLog
{
  template<typename... T>
  static void Log(T&&...) {}
};

struct VideoPlayerCodec
{
  Demux* m_pDemuxer;
  Codec* m_pAudioCodec;
  Format m_format;
  Converter m_converter;
  bool m_flac{true};
  int m_bitsPerSample{16};
  int m_channels{2};
  int m_nAudioStream{0};
  bool m_rawEnded{false};
  bool m_skipDecodedOutput{false};
  double m_skipToPts{DVD_NOPTS_VALUE};
  const uint8_t* m_decoded{nullptr};
  size_t m_nDecodedLen{0};
  Audio m_audioFrame{};
  bool m_hasDownmixLevels{false};
  double m_downmixCentre{M_SQRT1_2};
  double m_downmixSurround{M_SQRT1_2};
  double m_downmixCentreSaid{-1.0};
  double m_downmixSurroundSaid{-1.0};
  bool Seek(int64_t iSeekTime);
  bool PacketIsBeforeSeek(const DemuxPacket& packet);
  int ReadPCM(uint8_t* pBuffer, size_t size, size_t* actualsize);
};

#include "seek.inc"

struct Fixture
{
  Flac input;
  Demux demux;
  Codec codec;
  const unsigned int stride;
  VideoPlayerCodec reader;

  Fixture(unsigned int rate, int channels)
    : input(rate, channels),
      demux(input),
      codec(input),
      stride(2 * channels),
      reader{&demux, &codec, {rate}, {stride}}
  {
    reader.m_channels = channels;
  }

  // Read to the end, splitting samples between calls. Check every byte
  // and the exact length against the source before compression.
  bool From(int ms, size_t first)
  {
    Require(reader.Seek(ms) == demux.success, "seek result");
    const auto start = first * stride;
    Require(start < input.pcm.size(), "seek inside the file");
    size_t pos = start;
    for (size_t calls = 0; calls <= input.pcm.size(); ++calls)
    {
      std::array<uint8_t, 997> part{};
      size_t size = 0;
      const int status = reader.ReadPCM(part.data(), part.size(), &size);
      if (status == READ_EOF)
        return pos == input.pcm.size();
      Require(status == READ_SUCCESS && size <= part.size(), "read PCM");
      if (size > input.pcm.size() - pos || std::memcmp(input.pcm.data() + pos, part.data(), size))
        return false;
      pos += size;
    }
    throw std::runtime_error("missing end of file");
  }

  bool Positions()
  {
    bool exact = true;
    const int boundary = static_cast<int>(input.block * 1000LL / input.rate);
    const int last = static_cast<int>((input.pcm.size() / stride - 1) * 1000 / input.rate);
    for (int ms : {0, 1, boundary - 1, boundary, boundary + 1, 127, last - 1, last, 2})
    {
      const size_t first = static_cast<uint64_t>(ms) * input.rate / 1000;
      if (!From(ms, first))
      {
        std::printf("position %d ms at %u Hz, expected sample %zu\n", ms, input.rate, first);
        exact = false;
      }
    }
    return exact;
  }
};

unsigned int checked = 0;
unsigned int failed = 0;

void Check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  ++checked;
  if (!ok)
    ++failed;
}

void Run()
{
  for (unsigned int rate : {44100u, 48000u, 88200u, 96000u, 176400u, 192000u, 352800u})
    Check(Fixture(rate, 2).Positions(), "stereo " + std::to_string(rate));
  Check(Fixture(48000, 1).Positions(), "mono");
  Check(Fixture(48000, 6).Positions(), "six channels");

  Fixture f(48000, 2);
  constexpr size_t target = 127 * 48;
  const auto start = static_cast<size_t>(f.input.block);
  Require(start < target && target < 2 * start, "test inside the second packet");
  f.demux.dtsOnly = true;
  Check(f.From(127, target) && f.codec.accepted == 12, "DTS with a full packet of preroll");
  f.demux.dtsOnly = false;
  f.demux.preroll = 0;

  // Interrupt a read with bytes still buffered in the previous frame.
  Require(f.reader.Seek(1), "initial seek");
  std::array<uint8_t, 11> partial{};
  size_t size = 0;
  Require(f.reader.ReadPCM(partial.data(), partial.size(), &size) == READ_SUCCESS &&
              size == partial.size() && f.reader.m_nDecodedLen > 0,
          "partly consumed frame");
  Check(f.From(127, target), "replace a partly consumed frame");

  // Leave the old packet boundary intact unless all timing evidence agrees.
  f.demux.missing = true;
  Check(f.From(127, start), "no timestamps");
  f.demux.missing = false;
  f.demux.success = false;
  Check(f.From(127, start), "rejected seek");
  f.demux.success = true;
  f.reader.m_flac = false;
  Check(f.From(127, start), "other codec");
  f.reader.m_flac = true;
  f.demux.sideData = 1;
  Check(f.From(127, start), "side data");
  f.demux.sideData = 0;
  f.demux.fraction = 5;
  Check(f.From(127, start), "fractional timestamp");
  f.demux.fraction = 0;
  f.demux.extra = 100;
  Check(f.From(127, start), "different duration");
  f.demux.extra = 0;
  f.reader.m_format.m_sampleRate = 44100;
  Check(f.From(127, start), "sample rate change");
  f.reader.m_format.m_sampleRate = 48000;
  f.reader.m_channels = 1;
  Check(f.From(127, start), "different frame size");
  f.reader.m_channels = 2;
  Check(f.From(127, target), "seek after fallback");
  Check(f.From(0, 0), "return to start");
}
} // namespace

int main()
{
  try
  {
    Run();
    if (checked != 21)
      return 2;
    std::printf("FLAC SEEK %s (%u failed)\n", failed ? "FAILED" : "PASSED", failed);
    return failed ? 1 : 0;
  }
  catch (const std::exception& error)
  {
    std::fprintf(stderr, "Incomplete FLAC test: %s\n", error.what());
    return 2;
  }
}
