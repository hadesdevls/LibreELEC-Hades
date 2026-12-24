#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""Emit a C++ test of the key frames around a picture (CDVDDemuxFFmpeg::KeyFramesAround()).

The method is the code of the tree. The files are made by the test with FFmpeg's muxers: Matroska and MP4, with a
key frame every second, every five and every ten, pictures shown later than they are decoded or not, and sound
stored up to a second and a half before its pictures. For the time of every seventh picture, what the method says
is compared with where av_seek_frame() goes, asked as CDVDDemuxFFmpeg::SeekTime() asks it: the key frame before
and its distance, the one after and its distance, and that nothing is read before the place it gives.
"""
from pathlib import Path
import sys

source = (Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp').read_text()
start = source.index('bool CDVDDemuxFFmpeg::KeyFramesAround(')
method = source[start:source.index('\n}\n', start) + 3]

print(r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
extern "C"
{
#include <libavformat/avformat.h>
}
#include "cores/VideoPlayer/PlayFromPicture.h"

struct CDVDDemuxFFmpeg
{
  std::recursive_mutex m_critSection;
  AVFormatContext* m_pFormatContext = nullptr;
  bool m_checkTransportStream = false;
  int m_seekStream = -1;
  bool KeyFramesAround(double time, KODI::VIDEOPLAYER::PLAY_FROM_PICTURE::KeyFrames& keys);
};
''' + method + r'''
static int checks = 0, failed = 0;
static void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok) { ++failed; std::printf("FAIL: %d %s\n", checks, what.c_str()); }
}

constexpr int FPS = 25, SECONDS = 40;
struct Kind { const char* format; int group; int later; double soundBefore; };

// a film of 40 s: a key frame every `group` pictures, shown `later` pictures after it is decoded
static bool Make(const std::string& file, const Kind& kind)
{
  AVFormatContext* out = nullptr;
  if (avformat_alloc_output_context2(&out, nullptr, kind.format, file.c_str()) < 0)
    return false;
  AVStream* v = avformat_new_stream(out, nullptr);
  AVStream* a = avformat_new_stream(out, nullptr);
  v->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
  v->codecpar->codec_id = AV_CODEC_ID_MPEG4;
  v->codecpar->width = 320;
  v->codecpar->height = 180;
  v->codecpar->video_delay = kind.later;
  v->time_base = {1, FPS};
  v->avg_frame_rate = {FPS, 1};
  a->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
  a->codecpar->codec_id = AV_CODEC_ID_MP3;
  a->codecpar->sample_rate = 48000;
  a->codecpar->frame_size = 1152;
  av_channel_layout_default(&a->codecpar->ch_layout, 2);
  a->time_base = {1, 48000};
  if (avio_open(&out->pb, file.c_str(), AVIO_FLAG_WRITE) < 0 || avformat_write_header(out, nullptr) < 0)
    return false;
  AVPacket* p = av_packet_alloc();
  int64_t sound = 0;
  bool written = true;
  const auto write = [&](AVStream* st, int64_t dts, int64_t pts, int64_t duration, bool key, AVRational tb, int size)
  {
    av_new_packet(p, size);
    std::fill(p->data, p->data + size, static_cast<uint8_t>(0x55));
    p->stream_index = st->index;
    p->dts = dts;
    p->pts = pts;
    p->duration = duration;
    p->flags = key ? AV_PKT_FLAG_KEY : 0;
    av_packet_rescale_ts(p, tb, st->time_base);
    written &= av_write_frame(out, p) >= 0;
    av_packet_unref(p);
  };
  for (int n = 0; n < FPS * SECONDS; ++n)
  {
    for (; sound * 1152.0 / 48000 <= static_cast<double>(n) / FPS + kind.soundBefore && sound * 1152 < 48000 * SECONDS; ++sound)
      write(a, sound * 1152, sound * 1152, 1152, true, {1, 48000}, 768);
    const int in = n % kind.group;
    const bool key = in == 0;
    // with pictures shown two later: decoded P B B, shown B B P (what is left of a group, as it is decoded)
    int64_t shown = n;
    if (kind.later == 2 && in && in <= (kind.group - 1) / 3 * 3)
      shown = in % 3 == 1 ? n + 2 : n - 1;
    write(v, n - kind.later, shown, 1, key, {1, FPS}, key ? 20000 : 3000 + n % 500);
  }
  written &= av_write_trailer(out) >= 0;
  avio_closep(&out->pb);
  avformat_free_context(out);
  av_packet_free(&p);
  return written;
}

int main(int, char** argv)
{
  av_log_set_level(AV_LOG_FATAL);
  const std::vector<Kind> kinds = {
      {"matroska", 25, 0, 0.1}, {"matroska", 125, 2, 0.1}, {"matroska", 250, 2, 0.5},
      {"mp4", 25, 0, 0.1},      {"mp4", 25, 2, 0.5},       {"mp4", 125, 2, 1.5},     {"mp4", 250, 1, 1.0}};
  for (const Kind& kind : kinds)
  {
    char name[80];
    std::snprintf(name, sizeof(name), "%s, a key frame every %d pictures, shown %d later, sound %.1f s before", kind.format,
                  kind.group, kind.later, kind.soundBefore);
    const std::string file = std::string(argv[1]) + "/film." + kind.format;
    CDVDDemuxFFmpeg d;
    if (!Make(file, kind) || avformat_open_input(&d.m_pFormatContext, file.c_str(), nullptr, nullptr) < 0 ||
        avformat_find_stream_info(d.m_pFormatContext, nullptr) < 0)
    {
      Check(false, std::string("no file: ") + name);
      continue;
    }
    AVFormatContext* x = d.m_pFormatContext;
    AVPacket* p = av_packet_alloc();
    const double tb = av_q2d(x->streams[0]->time_base), start = x->start_time / 1e6;
    // where the seek goes: the time of its first key frame, and the first byte read
    const auto seek = [&](double ms, bool back, double& key, int64_t& first)
    {
      if (av_seek_frame(x, -1, static_cast<int64_t>(ms) * 1000 + x->start_time, back ? AVSEEK_FLAG_BACKWARD : 0) < 0)
        return false;
      first = INT64_MAX;
      key = NAN;
      for (int n = 0; n < 400 && av_read_frame(x, p) >= 0; ++n)
      {
        if (std::isnan(key) && p->stream_index == 0 && (p->flags & AV_PKT_FLAG_KEY))
          key = p->pts * tb - start;
        if (p->pos >= 0)
          first = std::min(first, p->pos);
        av_packet_unref(p);
      }
      return !std::isnan(key);
    };
    double key;
    int64_t first;
    seek(0, true, key, first); // (the cues of a Matroska file are read at its first seek)
    int times = 0, before = 0, after = 0, afterThere = 0, early = 0;
    for (int n = 3; n < FPS * (SECONDS - 1); n += 7)
    {
      const double ms = 1000.0 * n / FPS, at = static_cast<int64_t>(ms) / 1000.0;
      KODI::VIDEOPLAYER::PLAY_FROM_PICTURE::KeyFrames keys;
      ++times;
      const bool known = d.KeyFramesAround(ms, keys);
      if (known && seek(ms, true, key, first))
      {
        before += std::fabs(at - key - keys.before) < 0.5 / FPS;
        early += first < keys.beforePos;
      }
      const bool next = seek(ms, false, key, first) && key >= at - 0.5 / FPS;
      afterThere += next;
      after += next && std::fabs(key - at - keys.after) < 0.5 / FPS && keys.afterPos > 0;
    }
    std::printf("%s: of %d pictures, the key frame before %d, the one after %d of %d, read before its place %d\n", name, times,
                before, after, afterThere, early);
    Check(before == times, std::string("the key frame before: ") + name);
    Check(after == afterThere && after > times / 2, std::string("the key frame after: ") + name);
    Check(early == 0, std::string("read before its place: ") + name);
    KODI::VIDEOPLAYER::PLAY_FROM_PICTURE::KeyFrames keys;
    d.m_checkTransportStream = true;
    Check(!d.KeyFramesAround(5000, keys) && keys.before < 0, std::string("a transport stream has no index: ") + name);
    d.m_checkTransportStream = false;
    Check(!d.KeyFramesAround(-1, keys), std::string("before the start: ") + name);
    d.m_seekStream = 1;
    Check(!d.KeyFramesAround(5000, keys), std::string("the sound has no key frames: ") + name);
    av_packet_free(&p);
    avformat_close_input(&d.m_pFormatContext);
    std::remove(file.c_str());
  }
  std::printf("PLAYKEYS: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
''')
