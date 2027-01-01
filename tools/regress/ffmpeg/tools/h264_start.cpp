/*
 * Copyright (C) 2026 LibreELEC Hades
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <cassert>
#include <cstdlib>
#include <initializer_list>
#include <string_view>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace
{
enum Result
{
  VC_BUFFER,
  DISPLAY
};

struct CDropControl
{
  enum { VALID };
  int m_state{VALID};
  double m_diffPTS{40000.0};
};

struct Player
{
  bool m_started{false};
  bool m_multiview{false};
  bool m_interlaced{false};
  int m_iLastKeyframe{0};
  CDropControl m_dropCtrl;
  struct
  {
    bool GetVideoInterlaced() const { return false; }
    void SetVideoInterlaced(bool) {}
  } m_processInfo;

  void Packet()
  {
#include "history.inc"
  }

  Result Step(AVCodecContext* m_pCodecContext, AVFrame* m_pDecodedFrame)
  {
#include "start.inc"
    return DISPLAY;
  }
};

void CheckGuards(const AVCodec* decoder)
{
  AVFrame* frame = av_frame_alloc();
  AVCodecContext* ctx = avcodec_alloc_context3(decoder);
  assert(frame && ctx);
  auto wait = [&](bool stereo = false)
  {
    Player player;
    player.m_multiview = stereo;
    frame->pict_type = AV_PICTURE_TYPE_P;
    assert(player.Step(ctx, frame) == VC_BUFFER && !player.m_started);
  };
  frame->flags = AV_FRAME_FLAG_DISCARD;
  wait();
  frame->flags = AV_FRAME_FLAG_CORRUPT;
  wait();
  frame->decode_error_flags = FF_DECODE_ERROR_MISSING_REFERENCE;
  wait();
  ctx->flags |= AV_CODEC_FLAG_OUTPUT_CORRUPT;
  wait();
  ctx->flags &= ~AV_CODEC_FLAG_OUTPUT_CORRUPT;
  ctx->flags2 |= AV_CODEC_FLAG2_SHOW_ALL;
  wait();
  ctx->flags2 &= ~AV_CODEC_FLAG2_SHOW_ALL;
  wait(true);
  const AVCodec* saved = ctx->codec;
  ctx->codec = nullptr;
  wait();
  ctx->codec = avcodec_find_decoder(AV_CODEC_ID_HEVC);
  assert(ctx->codec);
  wait();
  ctx->codec = saved;
  ctx->codec_id = AV_CODEC_ID_HEVC;
  wait();
  ctx->codec_id = AV_CODEC_ID_AV1;
  Player av1;
  assert(av1.Step(ctx, frame) == DISPLAY && av1.m_started);
  ctx->codec_id = AV_CODEC_ID_H264;
  av_frame_free(&frame);
  avcodec_free_context(&ctx);
}

// At 59.94 fps the six-second I-picture fallback needs more packets than
// the seek history can hold. Exercise the start decision before VAAPI sees
// a picture. Never treat a damaged or skipped picture as recovery.
void CheckFastStart(const AVCodec* decoder)
{
  AVFrame* frame = av_frame_alloc();
  AVCodecContext* ctx = avcodec_alloc_context3(decoder);
  assert(frame && ctx);
  for (const auto type : {AV_PICTURE_TYPE_P, AV_PICTURE_TYPE_I})
  {
    Player player;
    player.m_dropCtrl.m_diffPTS = 16682.0;
    for (int i = 0; i < 420; ++i)
    {
      player.Packet();
      frame->format = AV_PIX_FMT_VAAPI;
      frame->width = 1280;
      frame->height = 720;
      frame->pict_type = type;
      frame->decode_error_flags = FF_DECODE_ERROR_MISSING_REFERENCE;
      assert(player.Step(ctx, frame) == VC_BUFFER && !player.m_started);
    }
    const int history = player.m_iLastKeyframe;
    assert(history > 0 && history < static_cast<int>(6000000 / player.m_dropCtrl.m_diffPTS));
    frame->format = AV_PIX_FMT_VAAPI;
    frame->width = 1280;
    frame->height = 720;
    frame->pict_type = type;
    assert(!frame->decode_error_flags && !(frame->flags & AV_FRAME_FLAG_KEY));
    assert(player.Step(ctx, frame) == DISPLAY && player.m_started);
    assert(player.m_iLastKeyframe == history);
    av_frame_unref(frame);
  }
  av_frame_free(&frame);
  avcodec_free_context(&ctx);
}

void CheckPicture(const AVFrame& frame, int index)
{
  assert(frame.height == 32 && frame.width == 32 && frame.format == AV_PIX_FMT_YUV420P);
  assert(!(frame.flags & AV_FRAME_FLAG_CORRUPT) && frame.decode_error_flags == 0);
  for (int plane = 0; plane < 3; ++plane)
  {
    const int side = plane ? 8 : 16;
    for (int y = 0; y < side * 2; ++y)
      for (int x = 0; x < side * 2; ++x)
      {
        const int cell = 2 * (y / side) + x / side;
        const int val = plane == 0 ? 30 + index % 180 + cell * 4
                                   : (plane == 1 ? 92 + cell * 11 : 117 + index % 20);
        assert(frame.data[plane][y * frame.linesize[plane] + x] == val);
      }
  }
}
} // namespace

int main(int argc, char** argv)
{
  const AVCodec* decoder = avcodec_find_decoder(AV_CODEC_ID_H264);
  assert(decoder && std::string_view(decoder->name) == "h264");
  if (argc == 1)
  {
    CheckGuards(decoder);
    CheckFastStart(decoder);
    return 0;
  }
  assert(argc == 6);
  const int count = std::atoi(argv[5]);
  assert(count == 24 || count == 420);
  const int first = std::atoi(argv[3]);
  AVCodecContext* ctx = avcodec_alloc_context3(decoder);
  AVFormatContext* format{nullptr};
  AVFrame* frame = av_frame_alloc();
  AVPacket* packet = av_packet_alloc();
  assert(ctx && frame && packet);
  av_log_set_level(AV_LOG_ERROR);
  assert(avformat_open_input(&format, argv[1], nullptr, nullptr) == 0);
  assert(avformat_find_stream_info(format, nullptr) >= 0);
  const int stream = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  assert(stream >= 0);
  assert(avcodec_parameters_to_context(ctx, format->streams[stream]->codecpar) == 0);
  ctx->thread_count = std::atoi(argv[2]);
  assert(avcodec_open2(ctx, decoder, nullptr) == 0);

  Player player;
  if (count == 420)
  {
    // Measured startup spacing on a 59.94 fps channel. Verify transport timestamps below.
    player.m_dropCtrl.m_diffPTS = 16682.0;
  }
  int64_t initialPts = AV_NOPTS_VALUE;
  int packets = 0;
  int shown = 0;
  int keys = 0;
  auto receive = [&](bool eof)
  {
    for (;;)
    {
      const int ret = avcodec_receive_frame(ctx, frame);
      if (ret < 0)
      {
        assert(ret == (eof ? AVERROR_EOF : AVERROR(EAGAIN)));
        return;
      }
      assert(shown < count - first);
      CheckPicture(*frame, first + shown);
      const bool key = (frame->flags & AV_FRAME_FLAG_KEY) != 0;
      if (key)
        ++keys;
      const int history = player.m_iLastKeyframe;
      assert(player.Step(ctx, frame) == DISPLAY && player.m_started);
      if (!key)
        assert(history == player.m_iLastKeyframe);
      ++shown;
      av_frame_unref(frame);
    }
  };
  int ret;
  while ((ret = av_read_frame(format, packet)) >= 0)
  {
    if (packet->stream_index == stream)
    {
      assert(avcodec_send_packet(ctx, packet) == 0);
      if (count == 420)
      {
        if (packets == 0)
          initialPts = packet->pts;
        assert(initialPts != AV_NOPTS_VALUE && packet->pts != AV_NOPTS_VALUE);
        const auto timeBase = format->streams[stream]->time_base;
        const auto ticks = av_rescale_q(packets, AVRational{1001, 60000}, timeBase);
        assert(std::abs(packet->pts - initialPts - ticks) <= 1);
      }
      ++packets;
      player.Packet();
      receive(false);
    }
    av_packet_unref(packet);
  }
  assert(ret == AVERROR_EOF);
  assert(avcodec_send_packet(ctx, nullptr) == 0);
  receive(true);
  assert(packets == count && shown == count - first && keys == std::atoi(argv[4]));
  assert(player.m_started == (first < count));
  av_packet_free(&packet);
  av_frame_free(&frame);
  avcodec_free_context(&ctx);
  avformat_close_input(&format);
}
