// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The threads of a video that only the processor decodes (SoftwareThreads.h): what each decoder is given, and real
// ProRes, DNxHD and FFV1 pictures decoded that way, the same as with one thread, the first one at once where the
// pictures come in slices. And when CDVDVideoCodecFFmpeg gives them, in the source.
#include "cores/VideoPlayer/DVDCodecs/Video/SoftwareThreads.h"

#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

extern "C"
{
#include <libavutil/opt.h>
}

using KODI::VIDEO::SoftwareThreads;

namespace
{
int checks, failed;

void Check(bool good, const std::string& what)
{
  ++checks;
  if (good)
    return;
  ++failed;
  printf("FAIL: %s\n", what.c_str());
}

SoftwareThreads Of(AVCodecID id, int capabilities, int cpus)
{
  AVCodec codec{};
  codec.id = id;
  codec.capabilities = capabilities;
  return SoftwareThreads::Of(&codec, cpus);
}

void TestWhat()
{
  constexpr int BOTH = AV_CODEC_CAP_SLICE_THREADS | AV_CODEC_CAP_FRAME_THREADS;
  constexpr int EITHER = FF_THREAD_FRAME | FF_THREAD_SLICE;
  for (const AVCodecID id : {AV_CODEC_ID_PRORES, AV_CODEC_ID_PRORES_RAW, AV_CODEC_ID_DNXHD, AV_CODEC_ID_DVVIDEO,
                             AV_CODEC_ID_V210, AV_CODEC_ID_HQX})
  {
    const std::string name = avcodec_get_name(id);
    const SoftwareThreads eight = Of(id, BOTH, 8);
    Check(eight.count == 8 && eight.type == FF_THREAD_SLICE, name + ": the threads work on the same picture");
    Check(Of(id, BOTH, 32).count == 16 && Of(id, BOTH, 1).count == 1 && Of(id, BOTH, 0).count == 1,
          name + ": from 1 to 16 threads");
    const SoftwareThreads frames = Of(id, AV_CODEC_CAP_FRAME_THREADS, 8);
    Check(frames.count == 12 && frames.type == EITHER, name + ": a decoder that cannot is not asked to");
  }
  // One slice is enough for an encoder of these, and the one of HEVC's decoder is as it always was
  for (const AVCodecID id : {AV_CODEC_ID_FFV1, AV_CODEC_ID_JPEG2000, AV_CODEC_ID_UTVIDEO, AV_CODEC_ID_APV,
                             AV_CODEC_ID_HEVC, AV_CODEC_ID_H264, AV_CODEC_ID_MPEG4})
  {
    const std::string name = avcodec_get_name(id);
    const SoftwareThreads eight = Of(id, BOTH, 8);
    Check(eight.count == 12 && eight.type == EITHER, name + ": a picture for each thread");
    Check(Of(id, BOTH, 4).count == 6 && Of(id, BOTH, 32).count == 16 && Of(id, BOTH, 1).count == 1 &&
              Of(id, BOTH, 0).count == 1,
          name + ": half as many again as the processor has, 16 at most");
  }
  Check(Of(AV_CODEC_ID_AV1, AV_CODEC_CAP_OTHER_THREADS, 8).count == 12, "libdav1d is told how many");
  Check(Of(AV_CODEC_ID_VP6A, AV_CODEC_CAP_SLICE_THREADS, 8).count == 12, "slices alone");
  Check(Of(AV_CODEC_ID_CINEPAK, 0, 8).count == 1, "a decoder without threads has one");
}

struct Film
{
  std::vector<AVPacket*> packets;
  AVCodecParameters* parameters{avcodec_parameters_alloc()};

  ~Film()
  {
    for (AVPacket* packet : packets)
      av_packet_free(&packet);
    avcodec_parameters_free(&parameters);
  }
};

constexpr int WIDTH = 1920, HEIGHT = 1080, PICTURES = 20;

//! Pictures of their own each, of a decoder's many slices or of a single one (FFV1)
bool Make(const char* encoder, Film& film)
{
  const AVCodec* codec = avcodec_find_encoder_by_name(encoder);
  AVCodecContext* made = codec ? avcodec_alloc_context3(codec) : nullptr;
  if (!made)
    return false;
  const bool ffv1 = codec->id == AV_CODEC_ID_FFV1;
  made->width = WIDTH;
  made->height = HEIGHT;
  made->time_base = {1, 24};
  made->pix_fmt = AV_PIX_FMT_YUV422P10;
  made->thread_count = 4;
  made->thread_type = FF_THREAD_FRAME;
  if (codec->id == AV_CODEC_ID_DNXHD)
    av_opt_set(made->priv_data, "profile", "dnxhr_hqx", 0);
  if (ffv1)
  {
    made->level = 1; // the format's first, of one slice
    made->thread_count = 1;
  }
  bool good = avcodec_open2(made, codec, nullptr) >= 0;
  AVFrame* frame = av_frame_alloc();
  AVPacket* packet = av_packet_alloc();
  for (int picture = 0; good && picture <= PICTURES; ++picture)
  {
    if (picture < PICTURES)
    {
      frame->width = WIDTH;
      frame->height = HEIGHT;
      frame->format = AV_PIX_FMT_YUV422P10;
      frame->pts = picture;
      good = av_frame_get_buffer(frame, 0) >= 0;
      unsigned int random = 17u + picture;
      for (int plane = 0; good && plane < 3; ++plane)
        for (int y = 0; y < HEIGHT; ++y)
        {
          auto* line = reinterpret_cast<uint16_t*>(frame->data[plane] + y * frame->linesize[plane]);
          for (int x = 0; x < (plane ? WIDTH / 2 : WIDTH); ++x)
          {
            random = random * 1103515245u + 12345u;
            line[x] = static_cast<uint16_t>(200 + ((x + y + 40 * picture) & 511) + ((random >> 16) & 15));
          }
        }
    }
    good = good && avcodec_send_frame(made, picture < PICTURES ? frame : nullptr) >= 0;
    av_frame_unref(frame);
    while (good && avcodec_receive_packet(made, packet) >= 0)
      film.packets.push_back(av_packet_clone(packet)), av_packet_unref(packet);
  }
  good = good && avcodec_parameters_from_context(film.parameters, made) >= 0;
  av_packet_free(&packet);
  av_frame_free(&frame);
  avcodec_free_context(&made);
  return good && film.packets.size() == static_cast<size_t>(PICTURES);
}

struct Seen
{
  std::vector<size_t> pictures;
  int packetsToFirst{0};
  int active{0};
  int threads{0};
};

Seen Decode(const Film& film, const SoftwareThreads& threads)
{
  Seen seen;
  const AVCodec* codec = avcodec_find_decoder(film.parameters->codec_id);
  AVCodecContext* context = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(context, film.parameters);
  context->thread_count = threads.count;
  context->thread_type = threads.type;
  if (avcodec_open2(context, codec, nullptr) < 0)
    return seen;
  seen.active = context->active_thread_type;
  seen.threads = context->thread_count;
  AVFrame* frame = av_frame_alloc();
  for (size_t packet = 0; packet <= film.packets.size(); ++packet)
  {
    avcodec_send_packet(context, packet < film.packets.size() ? film.packets[packet] : nullptr);
    while (avcodec_receive_frame(context, frame) >= 0)
    {
      if (seen.pictures.empty())
        seen.packetsToFirst = static_cast<int>(packet) + 1;
      std::string bytes;
      for (int plane = 0; plane < 3; ++plane)
        for (int y = 0; y < frame->height; ++y)
          bytes.append(reinterpret_cast<const char*>(frame->data[plane] + y * frame->linesize[plane]),
                       (plane ? frame->width / 2 : frame->width) * 2);
      seen.pictures.push_back(std::hash<std::string>{}(bytes));
    }
  }
  av_frame_free(&frame);
  avcodec_free_context(&context);
  return seen;
}

void TestPictures()
{
  const struct
  {
    const char* encoder;
    int type;
  } films[] = {{"prores_ks", FF_THREAD_SLICE}, {"dnxhd", FF_THREAD_SLICE}, {"ffv1", FF_THREAD_FRAME}};
  for (const auto& [encoder, type] : films)
  {
    Film film;
    if (!Make(encoder, film))
    {
      Check(false, std::string(encoder) + ": no film to decode");
      continue;
    }
    const AVCodec* codec = avcodec_find_decoder(film.parameters->codec_id);
    const std::string name = codec->name;
    const Seen one = Decode(film, SoftwareThreads{});
    const Seen many = Decode(film, SoftwareThreads::Of(codec, 4));
    Check(one.pictures.size() == PICTURES && one.pictures.front() != one.pictures.back(), name + ": decoded");
    Check(many.pictures == one.pictures, name + ": the same pictures as with one thread");
    Check(many.active == type && many.threads == (type == FF_THREAD_SLICE ? 4 : 6), name + ": its threads work");
    Check(many.packetsToFirst == (type == FF_THREAD_SLICE ? 1 : 6), name + ": the first picture after " +
                                                                        std::to_string(many.packetsToFirst));
  }
}

//! No card decodes for an FFmpeg built without any
void TestOnly()
{
  Check(SoftwareThreads::Only(avcodec_find_decoder(AV_CODEC_ID_PRORES)), "ProRes: only the processor");
}

void TestSource()
{
  std::ifstream file(std::string(KODI_TREE) +
                     "/xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp");
  const std::string source{std::istreambuf_iterator<char>(file), {}};
  const auto says = [&source](const std::string& text) {
    const size_t first = source.find(text);
    return first != std::string::npos && source.find(text, first + 1) == std::string::npos;
  };
  Check(says("KODI::VIDEO::SoftwareThreads::Only(pCodec) && std::string_view(pCodec->name) != \"av1\";"),
        "the decoder is asked, but the one of AV1 that only drives a card");
  Check(says("    if (m_decoderState == STATE_NONE && !onlySoftware)\n    {\n      m_decoderState = STATE_HW_SINGLE;"),
        "a decoder that a card can help is tried with it first, and no other");
  Check(says("KODI::VIDEO::SoftwareThreads::Of(\n          pCodec, CServiceBroker::GetCPUInfo()->GetCPUCount());\n"
             "      m_pCodecContext->thread_count = threads.count;\n"
             "      m_pCodecContext->thread_type = threads.type;\n      m_decoderState = STATE_SW_MULTI;"),
        "the threads reach FFmpeg");
}
} // namespace

int main()
{
  av_log_set_level(AV_LOG_ERROR);
  TestWhat();
  TestPictures();
  TestOnly();
  TestSource();
  printf("THREADS %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed != 0;
}
