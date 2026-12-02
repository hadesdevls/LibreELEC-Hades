// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// TEST ONLY: Kodi's xbmc/pictures/HdrStill.cpp on the host. The first picture of a file (a HEIF or AVIF of one image
// item) decoded by FFmpeg, made a still by KODI::PICTURES::HDRSTILL::Make() with the options given, written to
// <out.mkv>; the decoded picture itself (yuv420p10le, rows packed) to <out.mkv>.src for the test to compare with.
// usage: hdrstill_make <in> <out.mkv> <max width> <max height> <orientation> <hold ms> <fps num> <fps den>
#include "HdrStill.h"

#include <cstdio>
#include <cstdlib>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
}

int main(int argc, char** argv)
{
  if (argc < 9)
    return 2;
  AVFormatContext* fc = nullptr;
  if (avformat_open_input(&fc, argv[1], nullptr, nullptr) < 0 || avformat_find_stream_info(fc, nullptr) < 0)
    return 1;
  const int vs = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  const AVCodec* codec = avcodec_find_decoder(fc->streams[vs]->codecpar->codec_id);
  AVCodecContext* dec = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(dec, fc->streams[vs]->codecpar);
  if (avcodec_open2(dec, codec, nullptr) < 0)
    return 1;
  AVPacket* pkt = av_packet_alloc();
  AVFrame* f = av_frame_alloc();
  int got = 0;
  while (!got && av_read_frame(fc, pkt) >= 0)
  {
    if (pkt->stream_index == vs)
      avcodec_send_packet(dec, pkt);
    av_packet_unref(pkt);
    got = avcodec_receive_frame(dec, f) == 0;
  }
  if (!got)
  {
    avcodec_send_packet(dec, nullptr);
    got = avcodec_receive_frame(dec, f) == 0;
  }
  if (!got)
    return 1;
  KODI::PICTURES::HDRSTILL::Options o;
  o.maxWidth = atoi(argv[3]);
  o.maxHeight = atoi(argv[4]);
  o.orientation = atoi(argv[5]);
  o.holdMs = atoll(argv[6]);
  o.fpsNum = atoi(argv[7]);
  o.fpsDen = atoi(argv[8]);
  std::vector<uint8_t> out;
  std::string why;
  int w = 0, h = 0;
  const bool ok = KODI::PICTURES::HDRSTILL::Make(f, o, out, why, &w, &h);
  printf("signal %s, %s %dx%d, %zu bytes%s%s\n", KODI::PICTURES::HDRSTILL::SignalName(KODI::PICTURES::HDRSTILL::SignalOf(f)),
         ok ? "made" : "NOT MADE", w, h, out.size(), ok ? "" : ": ", ok ? "" : why.c_str());
  if (!ok)
    return 3;
  FILE* m = fopen(argv[2], "wb");
  fwrite(out.data(), 1, out.size(), m);
  fclose(m);
  std::string src = std::string(argv[2]) + ".src";
  FILE* s = fopen(src.c_str(), "wb");
  for (int p = 0; p < 3; ++p)
  {
    const int pw = p ? f->width / 2 : f->width, ph = p ? f->height / 2 : f->height;
    for (int y = 0; y < ph; ++y)
      fwrite(f->data[p] + static_cast<ptrdiff_t>(y) * f->linesize[p], 2, pw, s);
  }
  fclose(s);
  printf("source %dx%d %s\n", f->width, f->height, av_get_pix_fmt_name(static_cast<AVPixelFormat>(f->format)));
  return 0;
}
