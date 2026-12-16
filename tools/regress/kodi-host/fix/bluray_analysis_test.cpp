/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  bluray_analysis_test <folder of bluray_analysis_gen.py>: what CDVDDemuxFFmpeg tells FFmpeg of the streams of a
 *  Blu-ray clip before avformat_find_stream_info() (BlurayAnalysis.h of the Kodi tree), with FFmpeg of the
 *  LibreELEC tree (its patches, -F0) built for the host:
 *    - the plane of the PG streams by the rule of the discs (1920x1080 for 2160p);
 *    - the start of a stream taken from the start of a clip is the start of the first packet FFmpeg's demuxer gives
 *      of it, also where the clip begins in the middle of a PES packet;
 *    - the rate libavcodec's parser reads in the header of H.264 and HEVC, and whether the first picture is a plain
 *      frame (a doubled or tripled picture, a field, a frame shown top field first, are not);
 *    - given before the analysis as Kodi gives them (Kodi's probesize of 10 MB), the plane and the rate leave
 *      FFmpeg's r_frame_rate, avg_frame_rate and av_guess_frame_rate() as they are without them, in H.264 at
 *      23.976, 24, 25, 50 and 59.94, and the analysis reads less of the clip; the rate, in HEVC at 23.976 and 50
 *      (clips whose slices are not coded video: what the analysis reads of them says nothing);
 *    - a wrong rate given would change av_guess_frame_rate() (the reason the rate is given only where the header
 *      declares it), and it is not given: a header with another rate, with no rate, a doubled picture, interlaced
 *      video.
 *  Prints "ok:" or "FAIL:" for each check and "ALL PASSED: n of n" at the end.
 */

#include "cores/VideoPlayer/DVDDemuxers/BlurayAnalysis.h"

extern "C"
{
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
}

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace KODI::BLURAYANALYSIS;

namespace
{
int g_checks = 0;
int g_fails = 0;
std::string g_dir;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
    ++g_fails;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
}

std::string Q(AVRational r)
{
  return std::to_string(r.num) + "/" + std::to_string(r.den);
}

bool SameQ(AVRational a, AVRational b)
{
  return a.num == b.num && a.den == b.den;
}

std::string Path(const char* name)
{
  return g_dir + "/" + name + ".m2ts";
}

std::vector<uint8_t> Start(const std::string& path, size_t size)
{
  std::vector<uint8_t> data(size);
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f)
    return {};
  data.resize(std::fread(data.data(), 1, size, f));
  std::fclose(f);
  return data;
}

// ------------------------------------------------------------------------------------- reading as Kodi does

struct Counted
{
  FILE* file{nullptr};
  int64_t read{0};
};

int ReadPacket(void* opaque, uint8_t* buf, int size)
{
  auto* c = static_cast<Counted*>(opaque);
  const int got = static_cast<int>(std::fread(buf, 1, static_cast<size_t>(size), c->file));
  if (got <= 0)
    return AVERROR_EOF;
  c->read += got;
  return got;
}

int64_t SeekPacket(void* opaque, int64_t offset, int whence)
{
  auto* c = static_cast<Counted*>(opaque);
  if (whence == AVSEEK_SIZE)
  {
    const long at = std::ftell(c->file);
    std::fseek(c->file, 0, SEEK_END);
    const long end = std::ftell(c->file);
    std::fseek(c->file, at, SEEK_SET);
    return end;
  }
  return std::fseek(c->file, offset, whence & ~AVSEEK_FORCE) ? -1 : std::ftell(c->file);
}

struct Opened
{
  Counted counted;
  AVFormatContext* format{nullptr};

  explicit Opened(const std::string& path)
  {
    counted.file = std::fopen(path.c_str(), "rb");
    if (!counted.file)
      return;
    format = avformat_alloc_context();
    // (the input stream's reads of a disc: 6144 bytes, ten aligned units at a time)
    auto* buffer = static_cast<uint8_t*>(av_malloc(6144 * 10));
    format->pb = avio_alloc_context(buffer, 6144 * 10, 0, &counted, ReadPacket, nullptr, SeekPacket);
    if (avformat_open_input(&format, nullptr, av_find_input_format("mpegts"), nullptr) < 0)
      format = nullptr;
  }
  ~Opened()
  {
    if (format)
    {
      AVIOContext* pb = format->pb;
      avformat_close_input(&format);
      if (pb)
      {
        av_freep(&pb->buffer);
        avio_context_free(&pb);
      }
    }
    if (counted.file)
      std::fclose(counted.file);
  }
};

struct Analysis
{
  bool ok{false};
  int64_t bytes{0};
  AVRational r{0, 1};
  AVRational avg{0, 1};
  AVRational guess{0, 1};
  int pgWidth{0};
  int pgHeight{0};
};

// avformat_find_stream_info() as CDVDDemuxFFmpeg::Open() runs it for a disc (probesize 10 MB), with the plane of the
// PG streams and the rate of the video given before it as TellBlurayStreams() gives them, where asked
Analysis Analyse(const char* name, Size plane, Rate rate)
{
  Analysis a;
  Opened o(Path(name));
  if (!o.format)
    return a;
  av_opt_set_int(o.format, "probesize", 10000000, 0);
  for (unsigned int i = 0; i < o.format->nb_streams; ++i)
  {
    AVStream* s = o.format->streams[i];
    if (s->codecpar->codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE && s->codecpar->width == 0 && plane.width > 0)
    {
      s->codecpar->width = plane.width;
      s->codecpar->height = plane.height;
    }
    if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && rate.Known())
      s->r_frame_rate = s->avg_frame_rate = AVRational{rate.num, rate.den};
  }
  a.ok = avformat_find_stream_info(o.format, nullptr) >= 0;
  a.bytes = o.counted.read;
  for (unsigned int i = 0; i < o.format->nb_streams; ++i)
  {
    AVStream* s = o.format->streams[i];
    if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
    {
      a.r = s->r_frame_rate;
      a.avg = s->avg_frame_rate;
      a.guess = av_guess_frame_rate(o.format, s, nullptr);
    }
    else if (s->codecpar->codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE)
    {
      a.pgWidth = s->codecpar->width;
      a.pgHeight = s->codecpar->height;
    }
  }
  return a;
}

// the first packet FFmpeg's demuxer gives of the stream with this PID (no analysis: as it reads it)
std::vector<uint8_t> FirstPacket(const std::string& path, int pid)
{
  Opened o(path);
  if (!o.format)
    return {};
  AVPacket* packet = av_packet_alloc();
  std::vector<uint8_t> out;
  for (int n = 0; n < 2000 && av_read_frame(o.format, packet) >= 0; ++n)
  {
    const bool it = o.format->streams[packet->stream_index]->id == pid;
    if (it)
      out.assign(packet->data, packet->data + packet->size);
    av_packet_unref(packet);
    if (it)
      break;
  }
  av_packet_free(&packet);
  return out;
}

// ------------------------------------------------------------------------------------------------ the checks

void Planes()
{
  struct
  {
    int format;
    int width;
    int height;
  } const want[] = {{0, 0, 0},       {1, 720, 480},   {2, 720, 576},   {3, 720, 480},  {4, 1920, 1080},
                    {5, 1280, 720},  {6, 1920, 1080}, {7, 720, 576},   {8, 1920, 1080}, {9, 0, 0}};
  for (const auto& w : want)
  {
    const Size s = PgPlane(w.format);
    Check(s.width == w.width && s.height == w.height,
          "the PG plane of video format " + std::to_string(w.format) + " is " + std::to_string(w.width) + "x" +
              std::to_string(w.height) + " (" + std::to_string(s.width) + "x" + std::to_string(s.height) + ")");
  }
  for (int f = 0; f <= 9; ++f)
  {
    const bool progressive = f == 3 || f == 5 || f == 6 || f == 7 || f == 8;
    Check(Progressive(f) == progressive,
          "video format " + std::to_string(f) + (progressive ? " is progressive" : " is not progressive"));
  }
}

void StreamStart()
{
  // a clip that begins in the middle of a PES packet of the video: its start is that of the next PES packet
  std::vector<uint8_t> clip;
  auto packet = [&clip](int pid, bool pusi, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> p(192, 0xFF);
    p[0] = p[1] = p[2] = p[3] = 0;
    p[4] = 0x47;
    p[5] = static_cast<uint8_t>((pusi ? 0x40 : 0) | (pid >> 8));
    p[6] = static_cast<uint8_t>(pid & 0xFF);
    const size_t stuffing = 184 - payload.size();
    if (stuffing)
    {
      p[7] = 0x30;
      p[8] = static_cast<uint8_t>(stuffing - 1);
      if (stuffing > 1)
        p[9] = 0;
    }
    else
      p[7] = 0x10;
    std::memcpy(p.data() + 4 + 4 + stuffing, payload.data(), payload.size());
    clip.insert(clip.end(), p.begin(), p.end());
  };
  packet(0x1011, false, std::vector<uint8_t>(184, 0x11));
  packet(0x1100, true, {0, 0, 1, 0xBD, 0, 0, 0x80, 0x80, 5, 0x21, 0, 1, 0, 1, 0xAA});
  std::vector<uint8_t> pes{0, 0, 1, 0xE0, 0, 0, 0x80, 0xC0, 10, 0x31, 0, 1, 0, 1, 0x11, 0, 1, 0, 1};
  const std::vector<uint8_t> body{0, 0, 0, 1, 9, 0x10, 0, 0, 0, 1, 0x67, 0x64};
  pes.insert(pes.end(), body.begin(), body.end());
  packet(0x1011, true, pes);
  packet(0x1011, false, std::vector<uint8_t>(184, 0x22));
  std::vector<uint8_t> want(body);
  want.insert(want.end(), 184, 0x22);
  std::vector<uint8_t> got = StartOfStream(clip.data(), clip.size(), 0x1011, 1 << 20);
  Check(got == want, "a clip that begins in the middle of a PES packet: the stream's start is that of the next one, "
                     "without its PES header (" + std::to_string(got.size()) + " bytes of " +
                         std::to_string(want.size()) + ")");
  got = StartOfStream(clip.data(), clip.size(), 0x1011, 5);
  Check(got.size() == 5 && std::equal(got.begin(), got.end(), want.begin()), "at most as many bytes as asked for");
  Check(StartOfStream(clip.data(), clip.size(), 0x1200, 1 << 20).empty(), "nothing of a PID the clip does not carry");
  clip[4 + 192] = 0x46;
  Check(StartOfStream(clip.data(), clip.size(), 0x1011, 1 << 20).empty(),
        "nothing where the clip is not a stream of 192-byte packets");
  Check(StartOfStream(clip.data(), 100, 0x1011, 1 << 20).empty(), "nothing of less than a packet");
}

struct RateClip
{
  const char* name;
  Rate rate;
  int format;
};

void Rates()
{
  const RateClip clips[] = {{"h264-23976", {24000, 1001}, 6},
                            {"h264-24", {24, 1}, 6},
                            {"h264-25", {25, 1}, 6},
                            {"h264-50", {50, 1}, 5},
                            {"h264-5994", {60000, 1001}, 5}};
  for (const RateClip& c : clips)
  {
    const std::string at = std::string(c.name) + ": ";
    const std::vector<uint8_t> start = Start(Path(c.name), CLIP_START_BYTES);
    const std::vector<uint8_t> stream = StartOfStream(start.data(), start.size(), 0x1011, STREAM_START_BYTES);
    const std::vector<uint8_t> first = FirstPacket(Path(c.name), 0x1011);
    Check(stream.size() == std::min(STREAM_START_BYTES, first.size()) && !stream.empty() &&
              std::equal(stream.begin(), stream.end(), first.begin()),
          at + "the start of the stream read from the start of the clip is that of FFmpeg's first packet of it (" +
              std::to_string(stream.size()) + " bytes)");
    const Header header = ReadHeader(AV_CODEC_ID_H264, stream);
    Check(SameRate(header.rate, c.rate) && header.plainFrame,
          at + "the header declares " + std::to_string(c.rate.num) + "/" + std::to_string(c.rate.den) +
              " and the first picture is a plain frame (" + std::to_string(header.rate.num) + "/" +
              std::to_string(header.rate.den) + ", plain " + std::to_string(header.plainFrame) + ")");
    Check(GiveRate(c.format, c.rate, header), at + "the playlist's rate is given");
    Check(!GiveRate(4, c.rate, header), at + "not for interlaced video (1080i)");

    const Size plane = PgPlane(c.format);
    const Analysis without = Analyse(c.name, {}, {});
    const Analysis with = Analyse(c.name, plane, c.rate);
    Check(without.ok && with.ok, at + "FFmpeg's analysis ends without an error, with and without");
    Check(SameQ(with.r, without.r) && SameQ(with.avg, without.avg) && SameQ(with.guess, without.guess),
          at + "r_frame_rate, avg_frame_rate and av_guess_frame_rate() as without (" + Q(with.r) + " " + Q(with.avg) +
              " " + Q(with.guess) + "; without " + Q(without.r) + " " + Q(without.avg) + " " + Q(without.guess) + ")");
    Check(SameRate({without.guess.num, without.guess.den}, c.rate),
          at + "the rate FFmpeg gives Kodi is the clip's (" + Q(without.guess) + ")");
    Check(with.bytes < without.bytes, at + "the analysis reads less: " + std::to_string(with.bytes) + " bytes, " +
                                          std::to_string(without.bytes) + " without");
    Check(without.pgWidth == 0 && with.pgWidth == plane.width && with.pgHeight == plane.height,
          at + "a PG stream whose first display set is after the analysis: no size without, its plane with (" +
              std::to_string(without.pgWidth) + "x" + std::to_string(without.pgHeight) + ", " +
              std::to_string(with.pgWidth) + "x" + std::to_string(with.pgHeight) + ")");
    std::printf("BYTES %s %lld %lld\n", c.name, static_cast<long long>(without.bytes),
                static_cast<long long>(with.bytes));
  }

  // a wrong rate given would change the rate FFmpeg gives Kodi: why it is given only where the header declares it
  const Analysis right = Analyse("h264-23976", {}, {});
  const Analysis wrong = Analyse("h264-23976", {}, {24, 1});
  Check(!SameQ(wrong.guess, right.guess),
        "given 24 for a stream of 23.976, av_guess_frame_rate() would change (" + Q(wrong.guess) + ", " +
            Q(right.guess) + " without)");
  const std::vector<uint8_t> start = Start(Path("h264-23976"), CLIP_START_BYTES);
  const Header header =
      ReadHeader(AV_CODEC_ID_H264, StartOfStream(start.data(), start.size(), 0x1011, STREAM_START_BYTES));
  Check(!GiveRate(6, {24, 1}, header), "a playlist that says 24 for a stream whose header says 23.976: not given");
  Check(!GiveRate(6, {24000, 1001}, Header{{24000, 1001}, false}), "a picture that is not a plain frame: not given");
  Check(ReadHeader(AV_CODEC_ID_VC1, std::vector<uint8_t>(64, 0)).rate.num == 0, "nothing read for VC-1");
  Check(ReadHeader(AV_CODEC_ID_H264, {}).rate.num == 0, "nothing read of no bytes");
}

void Headers()
{
  struct
  {
    const char* name;
    AVCodecID codec;
    Rate rate; // none: no rate
    bool plain;
    int format;
  } const cases[] = {
      {"h264-novui", AV_CODEC_ID_H264, {}, false, 6},
      {"h264-double", AV_CODEC_ID_H264, {60000, 1001}, false, 5},
      {"h264-picframe", AV_CODEC_ID_H264, {24000, 1001}, true, 6},
      {"h264-topbottom", AV_CODEC_ID_H264, {24000, 1001}, false, 6},
      {"h264-field", AV_CODEC_ID_H264, {30000, 1001}, false, 4},
      {"hevc-novui", AV_CODEC_ID_HEVC, {}, false, 8},
      {"hevc-double", AV_CODEC_ID_HEVC, {60000, 1001}, false, 8},
      {"hevc-field", AV_CODEC_ID_HEVC, {24000, 1001}, false, 8},
      {"hevc-picframe", AV_CODEC_ID_HEVC, {24000, 1001}, true, 8},
  };
  for (const auto& c : cases)
  {
    const std::string at = std::string(c.name) + ": ";
    const std::vector<uint8_t> start = Start(Path(c.name), CLIP_START_BYTES);
    const Header header =
        ReadHeader(c.codec, StartOfStream(start.data(), start.size(), 0x1011, STREAM_START_BYTES));
    const std::string read = std::to_string(header.rate.num) + "/" + std::to_string(header.rate.den) + ", plain " +
                             std::to_string(header.plainFrame);
    if (!c.rate.Known())
      Check(!header.rate.Known(), at + "no rate read (" + read + ")");
    else
      Check(SameRate(header.rate, c.rate) && header.plainFrame == c.plain,
            at + "the header's " + std::to_string(c.rate.num) + "/" + std::to_string(c.rate.den) + ", " +
                (c.plain ? "a plain frame" : "not a plain frame") + " (" + read + ")");
    const Rate playlist = c.rate.Known() ? c.rate : Rate{24000, 1001};
    Check(GiveRate(c.format, playlist, header) == c.plain,
          at + (c.plain ? "the playlist's rate is given" : "the playlist's rate is not given"));
  }
}
void HevcRates()
{
  const RateClip clips[] = {{"hevc-23976", {24000, 1001}, 8}, {"hevc-50", {50, 1}, 8}};
  for (const RateClip& c : clips)
  {
    const std::string at = std::string(c.name) + ": ";
    const std::vector<uint8_t> start = Start(Path(c.name), CLIP_START_BYTES);
    const Header header =
        ReadHeader(AV_CODEC_ID_HEVC, StartOfStream(start.data(), start.size(), 0x1011, STREAM_START_BYTES));
    Check(SameRate(header.rate, c.rate) && header.plainFrame && GiveRate(c.format, c.rate, header),
          at + "the header declares " + std::to_string(c.rate.num) + "/" + std::to_string(c.rate.den) +
              ", a plain frame: the playlist's rate is given");
    const Analysis without = Analyse(c.name, {}, {});
    const Analysis with = Analyse(c.name, {}, c.rate);
    Check(without.ok && with.ok && SameQ(with.r, without.r) && SameQ(with.avg, without.avg) &&
              SameQ(with.guess, without.guess) && SameRate({without.guess.num, without.guess.den}, c.rate),
          at + "r_frame_rate, avg_frame_rate and av_guess_frame_rate() as without, the clip's (" + Q(with.r) + " " +
              Q(with.avg) + " " + Q(with.guess) + "; without " + Q(without.r) + " " + Q(without.avg) + " " +
              Q(without.guess) + ")");
  }
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::printf("usage: bluray_analysis_test <folder of the clips>\n");
    return 2;
  }
  g_dir = argv[1];
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  av_log_set_level(AV_LOG_QUIET);
  Planes();
  StreamStart();
  Rates();
  Headers();
  HevcRates();
  if (g_fails)
    std::printf("FAILED: %d of %d\n", g_fails, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_fails ? 1 : 0;
}
