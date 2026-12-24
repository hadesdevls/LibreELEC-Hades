/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Seek inside decoded FLAC and WavPack frames through the music player's own read loop.
 *  No input files or audio device. Sources are interleaved 16- or 24-bit PCM.
 */
#include "cores/VideoPlayer/Interface/TimingConstants.h"
#include "utils/AudioPlaybackTime.h"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/mem.h>
#include <libavutil/samplefmt.h>
}

#include <algorithm>
#include <array>
#include <cerrno>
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

struct Source
{
  AVCodecID id;
  unsigned int rate;
  int channels;
  AVSampleFormat format;
  unsigned int width;
  int block;
  Bytes pcm;
  Bytes stream;
  Source(AVCodecID codecId, unsigned int sampleRate, int count, int bits, bool knownSize)
    : id(codecId),
      rate(sampleRate),
      channels(count),
      format(bits == 24 ? AV_SAMPLE_FMT_S32 : AV_SAMPLE_FMT_S16),
      width(av_get_bytes_per_sample(format))
  {
    if (id == AV_CODEC_ID_WAVPACK)
      format = av_get_planar_sample_fmt(format);
    const AVCodec* enc = avcodec_find_encoder(id);
    Context codec(avcodec_alloc_context3(enc));
    Require(enc && codec, "lossless encoder");
    codec->sample_fmt = format;
    codec->bits_per_raw_sample = bits;
    codec->sample_rate = rate;
    codec->time_base = {1, static_cast<int>(rate)};
    av_channel_layout_default(&codec->ch_layout, channels);
    Require(avcodec_open2(codec.get(), enc, nullptr) == 0, "open lossless encoder");
    block = codec->frame_size;
    Require(block > 0, "encoder block size");
    if (id == AV_CODEC_ID_FLAC)
    {
      // A last STREAMINFO block followed by real frames, all in memory.
      Require(codec->extradata_size == 34, "FLAC encoder parameters");
      stream = {'f', 'L', 'a', 'C', 0x80, 0, 0, 34};
      stream.insert(stream.end(), codec->extradata, codec->extradata + 34);
    }
    int smallest = INT_MAX;
    int largest = 0;
    Packet packet(av_packet_alloc());
    Frame frame(av_frame_alloc());
    Require(packet && frame, "allocate input");
    frame->format = format;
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
        const auto begin = pcm.size();
        const auto size = width * channels * frame->nb_samples;
        pcm.resize(begin + size);
        auto* data = pcm.data() + begin;
        for (int i = 0; i < frame->nb_samples; ++i)
          for (int ch = 0; ch < channels; ++ch)
          {
            const unsigned int n = static_cast<unsigned int>(frame->pts + i);
            const uint32_t value = ((n * (2 * ch + 1)) ^ (n >> (ch + 1))) + 101 * ch;
            if (bits == 24)
            {
              // FFmpeg stores signed 24-bit PCM in the high bits of a 32-bit word.
              const uint32_t word = (value * 0x10d9u) << 8;
              std::memcpy(data, &word, sizeof(word));
            }
            else
            {
              const auto word = static_cast<uint16_t>(value);
              std::memcpy(data, &word, sizeof(word));
            }
            if (id == AV_CODEC_ID_WAVPACK)
              std::memcpy(frame->data[ch] + i * width, data, width);
            data += width;
          }
        if (id == AV_CODEC_ID_FLAC)
          std::memcpy(frame->data[0], pcm.data() + begin, size);
      }
      Require(avcodec_send_frame(codec.get(), b < 12 ? frame.get() : nullptr) == 0, "encode");
      for (;;)
      {
        const int r = avcodec_receive_packet(codec.get(), packet.get());
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
          break;
        Require(r == 0, "encoded frame");
        if (packet->size > 0)
        {
          smallest = std::min(smallest, packet->size);
          largest = std::max(largest, packet->size);
          stream.insert(stream.end(), packet->data, packet->data + packet->size);
        }
        av_packet_unref(packet.get());
      }
    }
    if (id == AV_CODEC_ID_WAVPACK)
    {
      // A seekable .wv stores the stream length in its first block.
      Require(stream.size() >= 32, "WavPack header");
      const size_t samples = pcm.size() / (width * channels);
      for (unsigned int i = 0; i < 4; ++i)
        stream[12 + i] = static_cast<uint8_t>(samples >> (8 * i));
      return;
    }

    // Set the actual frame bounds, or leave both unknown as permitted
    // for streaming encoders. Preserve all the other STREAMINFO fields.
    Require(largest > 0 && largest < (1 << 24), "encoded size");
    for (unsigned int i = 0; i < 3; ++i)
    {
      stream[14 - i] = knownSize ? static_cast<uint8_t>(smallest >> (i * 8)) : 0;
      stream[17 - i] = knownSize ? static_cast<uint8_t>(largest >> (i * 8)) : 0;
    }
    // The streaming encoder did not know the length at open time. Finish
    // the low 36 bits of STREAMINFO just as a seekable output would.
    const uint64_t total = pcm.size() / (width * channels);
    stream[21] = (stream[21] & 0xf0) | ((total >> 32) & 15);
    for (unsigned int i = 0; i < 4; ++i)
      stream[25 - i] = static_cast<uint8_t>(total >> (i * 8));
  }
};

struct Input
{
  const Bytes& data;
  size_t pos{0};
  static int64_t Seek(void* opaque, int64_t offset, int whence)
  {
    auto& in = *static_cast<Input*>(opaque);
    const auto size = static_cast<int64_t>(in.data.size());
    whence &= ~AVSEEK_FORCE;
    if (whence == AVSEEK_SIZE)
      return size;
    if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END)
      return AVERROR(EINVAL);
    int64_t base = 0;
    if (whence == SEEK_END)
      base = size;
    else if (whence == SEEK_CUR)
      base = static_cast<int64_t>(in.pos);
    if (offset < -base || offset > size - base)
      return AVERROR(EINVAL);
    in.pos = static_cast<size_t>(base + offset);
    return base + offset;
  }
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
  const uint8_t* pData;
  int iSize;
};

struct CDVDDemuxUtils
{
  static void FreeDemuxPacket(DemuxPacket* p) { delete p; }
};

struct Stream
{
  Input input;
  AVIOContext* io{nullptr};
  AVFormatContext* av{nullptr};

  explicit Stream(const Source& source) : input{source.stream} {}
  Stream(const Stream&) = delete;
  Stream& operator=(const Stream&) = delete;
  ~Stream()
  {
    avformat_close_input(&av);
    if (io)
      av_freep(&io->buffer);
    avio_context_free(&io);
  }
};

struct Demux
{
  Stream stream;
  Packet current;
  bool useIndex{false};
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

  explicit Demux(const Source& source, bool seekable) : stream(source), useIndex(seekable)
  {
    auto* buffer = static_cast<unsigned char*>(av_malloc(4096));
    Require(buffer != nullptr, "allocate input buffer");
    AVIOContext*& io = stream.io;
    io = avio_alloc_context(buffer, 4096, 0, &stream.input, Input::Read, nullptr,
                            seekable ? Input::Seek : nullptr);
    if (!io)
      av_free(buffer);
    AVFormatContext*& av = stream.av;
    av = avformat_alloc_context();
    Require(io && av, "allocate format");
    av->pb = io;
    av->flags |= AVFMT_FLAG_CUSTOM_IO;
    const auto* fmt = av_find_input_format(source.id == AV_CODEC_ID_FLAC ? "flac" : "wv");
    Require(fmt && avformat_open_input(&av, nullptr, fmt, nullptr) == 0, "open lossless stream");
    Require(avformat_find_stream_info(av, nullptr) >= 0 && av->nb_streams == 1 &&
                av->streams[0]->codecpar->codec_id == source.id,
            "lossless stream");
    clock = av->streams[0]->time_base;
    if (seekable)
    {
      Require(av->duration > 0 && io->seekable && av->start_time == 0, "seekable stream");
      current.reset(av_packet_alloc());
      Require(current != nullptr, "allocate indexed packet");
      return;
    }
    for (;;)
    {
      Packet packet(av_packet_alloc());
      Require(packet != nullptr, "allocate packet");
      const int r = av_read_frame(av, packet.get());
      if (r == AVERROR_EOF)
        break;
      Require(r == 0, "demux packet");
      packets.push_back(std::move(packet));
    }
    Require(packets.size() == 12 && clock.num == 1 && clock.den == static_cast<int>(source.rate),
            "packet count and time base");
    for (size_t i = 0; i < packets.size(); ++i)
      Require(packets[i]->pts == static_cast<int64_t>(i) * source.block &&
                  packets[i]->duration == (i == 11 ? source.block / 2 + 17 : source.block),
              "absolute timestamps and duration");
  }

  // Exercise the real demuxer on seekable input. The buffered path also
  // forces one packet of preroll and lets us test incomplete timestamps.
  bool SeekTime(int time, bool back)
  {
    Require(back, "backward seek");
    if (useIndex)
      return av_seek_frame(stream.av, -1, static_cast<int64_t>(time) * (AV_TIME_BASE / 1000),
                           AVSEEK_FLAG_BACKWARD) >= 0;
    const int64_t sample = static_cast<int64_t>(time) * clock.den / 1000;
    index = 0;
    while (index + 1 < packets.size() && packets[index + 1]->pts <= sample)
      ++index;
    index -= std::min(index, preroll);
    return success;
  }

  DemuxPacket* Read()
  {
    AVPacket* packet = nullptr;
    if (useIndex)
    {
      packet = current.get();
      av_packet_unref(packet);
      const int result = av_read_frame(stream.av, packet);
      if (result == AVERROR_EOF)
        return nullptr;
      Require(result == 0 && packet->pts != AV_NOPTS_VALUE && packet->duration > 0,
              "read after seek");
      sideData = packet->side_data_elems;
    }
    else
    {
      if (index >= packets.size())
        return nullptr;
      packet = packets[index++].get();
    }
    const double pts = DVD_SEC_TO_TIME(static_cast<double>(packet->pts) / clock.den) + fraction;
    const double duration = DVD_SEC_TO_TIME(static_cast<double>(packet->duration) / clock.den);
    return new DemuxPacket{packet, missing || dtsOnly ? DVD_NOPTS_VALUE : pts,
                           missing ? DVD_NOPTS_VALUE : pts,
                           duration + extra, 0, sideData, packet->data, packet->size};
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
  AVSampleFormat format;
  unsigned int accepted{0};
  Bytes interleaved;
  Codec(const Source& source, const AVCodecParameters& params)
    : channels(source.channels), format(source.format)
  {
    const AVCodec* dec = avcodec_find_decoder(source.id);
    decoder.reset(avcodec_alloc_context3(dec));
    Require(dec && decoder && frame, "lossless decoder");
    Require(avcodec_parameters_to_context(decoder.get(), &params) == 0, "decoder parameters");
    Require(avcodec_open2(decoder.get(), dec, nullptr) == 0 && decoder->delay == 0,
            "open decoder without delay");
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
    Require(avcodec_send_packet(decoder.get(), &packet) == 0, "send packet");
    return true;
  }
  void GetData(Audio& out)
  {
    out = {};
    const int ret = avcodec_receive_frame(decoder.get(), frame.get());
    if (ret == AVERROR(EAGAIN))
      return;
    Require(ret == 0 && frame->format == format &&
                frame->ch_layout.nb_channels == static_cast<int>(channels),
            "decode lossless frame");
    out.nb_frames = frame->nb_samples;
    out.format.m_sampleRate = frame->sample_rate;
    out.samples = frame->data[0];
    if (av_sample_fmt_is_planar(format))
    {
      const size_t width = av_get_bytes_per_sample(format);
      interleaved.resize(channels * width * out.nb_frames);
      auto* dst = interleaved.data();
      for (unsigned int i = 0; i < out.nb_frames; ++i)
        for (unsigned int ch = 0; ch < channels; ++ch)
        {
          std::memcpy(dst, frame->data[ch] + i * width, width);
          dst += width;
        }
      out.samples = interleaved.data();
    }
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
  AVCodecID m_seekCodec{AV_CODEC_ID_NONE};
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
  Source input;
  Demux demux;
  Codec codec;
  const unsigned int stride;
  VideoPlayerCodec reader;

  Fixture(unsigned int rate,
          int channels,
          bool seekable = false,
          int bits = 16,
          bool knownSize = true,
          AVCodecID id = AV_CODEC_ID_FLAC)
    : input(id, rate, channels, bits, knownSize),
      demux(input, seekable),
      codec(input, *demux.stream.av->streams[0]->codecpar),
      stride(input.width * channels),
      reader{&demux, &codec, {rate}, {stride}}
  {
    reader.m_seekCodec = id;
    reader.m_channels = channels;
    reader.m_bitsPerSample = 8 * input.width;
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

  for (unsigned int rate : {44100u, 48000u, 88200u, 96000u, 176400u, 192000u, 352800u})
    Check(Fixture(rate, 2, true).Positions(), "libavformat " + std::to_string(rate));
  Check(Fixture(48000, 1, true).Positions(), "libavformat mono");
  Check(Fixture(48000, 6, true).Positions(), "libavformat six channels");

  Check(Fixture(44100, 2, true, 24).Positions(), "24-bit stereo 44100");
  Check(Fixture(192000, 2, true, 24).Positions(), "24-bit stereo 192000");
  Check(Fixture(96000, 6, true, 24).Positions(), "24-bit six channels 96000");

  Check(Fixture(192000, 8, true, 24).Positions(), "24-bit eight channels 192000");
  Check(Fixture(192000, 8, true, 16).Positions(), "16-bit eight channels 192000");
  Check(Fixture(96000, 6, true, 24, false).Positions(), "24-bit unknown frame size");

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
  f.reader.m_seekCodec = AV_CODEC_ID_AAC;
  Check(f.From(127, start), "other codec");
  f.reader.m_seekCodec = AV_CODEC_ID_FLAC;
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

  Check(Fixture(44100, 1, true, 16, true, AV_CODEC_ID_WAVPACK).Positions(), "WavPack mono");
  Check(Fixture(44100, 2, true, 16, true, AV_CODEC_ID_WAVPACK).Positions(), "WavPack CD");
  Check(Fixture(48000, 2, true, 16, true, AV_CODEC_ID_WAVPACK).Positions(), "WavPack stereo");
  Check(Fixture(96000, 6, true, 24, true, AV_CODEC_ID_WAVPACK).Positions(),
        "WavPack 24-bit six channels");
  Check(Fixture(192000, 2, true, 24, true, AV_CODEC_ID_WAVPACK).Positions(),
        "WavPack 24-bit stereo");

  // CUE index 00:00:54 is exactly 720 ms. Start one packet earlier than
  // the packet containing this sample, with only the decode timestamp.
  Fixture w(44100, 2, false, 16, true, AV_CODEC_ID_WAVPACK);
  Require(w.input.block == 22050, "half-second WavPack blocks");
  w.demux.dtsOnly = true;
  Check(w.From(720, 31752) && w.codec.accepted == 12, "WavPack cue with preroll");

  w.demux.sideData = 1;
  Check(w.From(720, 22050), "WavPack side data");
  w.demux.sideData = 0;
  w.demux.fraction = DVD_SEC_TO_TIME(1.0 / w.input.rate);
  Check(w.From(720, 22050), "WavPack clock one sample late");
  w.demux.fraction = 0;
  w.demux.extra = DVD_SEC_TO_TIME(1.0 / w.input.rate);
  Check(w.From(720, 22050), "WavPack packet count mismatch");
  w.demux.extra = 0;

  // Work on a copy of the second block header. Only test eligibility,
  // never pass the modified blocks to the decoder.
  const auto& block = w.demux.packets.at(1);
  std::array<uint8_t, 32> header{};
  Require(block->size >= static_cast<int>(header.size()), "WavPack header in packet");
  std::memcpy(header.data(), block->data, header.size());
  const double time = DVD_MSEC_TO_TIME(500);
  DemuxPacket p{nullptr, time, time, time, 0, 0, header.data(), static_cast<int>(header.size())};
  const auto eligible = [&]() { return IsWavPackPCM(p, p.pts, w.input.rate); };
  Require(eligible(), "original WavPack header");
  header[27] |= 0x80;
  Check(!eligible(), "WavPack DSD");
  header[27] &= 0x7f;
  header[24] |= 0x08;
  Check(!eligible(), "WavPack hybrid");
  header[24] &= 0xf7;
  header[25] &= 0xf7;
  Check(!eligible(), "WavPack continuation block");
  header[25] |= 0x08;
  header[10] = 1;
  Check(!eligible(), "WavPack extended index");
  header[10] = 0;
  header[20] ^= 0x01;
  Check(!eligible(), "WavPack block count mismatch");
  header[20] ^= 0x01;
  header[0] = 0;
  Check(!eligible(), "WavPack missing signature");
  header[0] = 'w';
  p.iSize = 31;
  Check(!eligible(), "WavPack incomplete header");
  p.iSize = 32;
  p.pData = nullptr;
  Check(!eligible(), "WavPack missing header");
}
} // namespace

int main()
{
  try
  {
    Run();
    if (checked != 53)
      return 2;
    std::printf("LOSSLESS SEEK %s (%u failed)\n", failed ? "FAILED" : "PASSED", failed);
    return failed ? 1 : 0;
  }
  catch (const std::exception& error)
  {
    std::fprintf(stderr, "Incomplete lossless test: %s\n", error.what());
    return 2;
  }
}
