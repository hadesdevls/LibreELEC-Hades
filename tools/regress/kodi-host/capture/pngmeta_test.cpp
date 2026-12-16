// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// pngmeta_test.cpp: the PNG of an HDR screenshot as LibreELEC Hades writes it. The colour metadata of a capture with
// its mastering display and content light level (guilib/ImageHdrMetadata.h of the Kodi tree: WithHdrMetadata(),
// AttachHdrSideData()) on a frame of 16-bit RGB (RGB48BE, as CFFmpegImage::CreateThumbnailFromSurface() gives an
// opaque 16-bit capture), encoded by FFmpeg's PNG encoder with the patches of the image (ffmpeg-9340: the primaries of
// mDCV at their offsets). The chunks byte by byte: IHDR at 16 bits RGB, cICP 9/16/0/1, mDCV with each value at its
// place, cLLI, all before IDAT; HLG with neither, SDR with its sRGB chunk and neither, a capture without them without
// them, a mastering display without its luminance or a light level of 0 and 0 not written, and the values kept within
// what the chunks hold. Built against FFmpeg without ffmpeg-9340 it must fail on five values of mDCV. Prints ok:/FAIL:
// lines and "PNGMETA-TEST ALL PASSED" or "PNGMETA-TEST FAILED (n)".

// Kodi's own iimage.h as it is (IImage::SetColorMetadata() has an empty default body with a named parameter): its
// warning is not this test's, so only that header is read without it; ImageHdrMetadata.h is built with every warning
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "guilib/iimage.h"
#pragma GCC diagnostic pop

#include "guilib/ImageHdrMetadata.h"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace H = KODI::GUILIB::IMAGE_HDR;

static int g_failed = 0;

static void Check(bool ok, const std::string& what)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what.c_str());
  if (!ok)
    ++g_failed;
}

struct Chunk
{
  std::string type;
  std::vector<uint8_t> data;
};

static uint32_t Be32(const uint8_t* p)
{
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

static unsigned Be16(const std::vector<uint8_t>& d, size_t at)
{
  return at + 1 < d.size() ? (unsigned(d[at]) << 8) | d[at + 1] : 0xFFFFFFFFu;
}

// The frame that Kodi gives FFmpeg's PNG encoder for an opaque 16-bit capture, tagged as
// CreateThumbnailFromSurface() tags it, with the side data of AttachHdrSideData()
static std::vector<Chunk> Write(const ImageColorMetadata& color, const std::string& what)
{
  std::vector<Chunk> chunks;
  const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_PNG);
  if (!codec)
  {
    Check(false, what + ": FFmpeg has its PNG encoder");
    return chunks;
  }
  AVCodecContext* ctx = avcodec_alloc_context3(codec);
  ctx->width = 8;
  ctx->height = 2;
  ctx->pix_fmt = AV_PIX_FMT_RGB48BE;
  ctx->time_base = AVRational{1, 25};
  AVFrame* frame = av_frame_alloc();
  AVPacket* packet = av_packet_alloc();
  std::vector<uint8_t> png;
  if (avcodec_open2(ctx, codec, nullptr) >= 0)
  {
    frame->width = 8;
    frame->height = 2;
    frame->format = AV_PIX_FMT_RGB48BE;
    if (av_frame_get_buffer(frame, 0) >= 0)
    {
      for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 8 * 6; ++x)
          frame->data[0][y * frame->linesize[0] + x] = static_cast<uint8_t>(x * 5 + y * 3);
      if (color.primaries >= 0)
        frame->color_primaries = static_cast<AVColorPrimaries>(color.primaries);
      if (color.transfer >= 0)
        frame->color_trc = static_cast<AVColorTransferCharacteristic>(color.transfer);
      if (color.range >= 0)
        frame->color_range = static_cast<AVColorRange>(color.range);
      Check(H::AttachHdrSideData(frame, color), what + ": AttachHdrSideData() makes its side data");
      if (avcodec_send_frame(ctx, frame) >= 0 && avcodec_receive_packet(ctx, packet) >= 0)
        png.assign(packet->data, packet->data + packet->size);
    }
  }
  av_packet_free(&packet);
  av_frame_free(&frame);
  avcodec_free_context(&ctx);
  static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  const bool isPng = png.size() > 8 && std::equal(signature, signature + 8, png.begin());
  Check(isPng, what + ": FFmpeg writes a PNG");
  size_t i = isPng ? 8 : png.size();
  while (i + 12 <= png.size())
  {
    const uint32_t length = Be32(&png[i]);
    if (i + 12 + length > png.size())
      break;
    chunks.push_back({std::string(png.begin() + i + 4, png.begin() + i + 8),
                      std::vector<uint8_t>(png.begin() + i + 8, png.begin() + i + 8 + length)});
    i += 12 + length;
  }
  return chunks;
}

static const Chunk* Find(const std::vector<Chunk>& chunks, const std::string& type)
{
  for (const Chunk& c : chunks)
    if (c.type == type)
      return &c;
  return nullptr;
}

static bool BeforeImage(const std::vector<Chunk>& chunks, const std::string& type)
{
  for (const Chunk& c : chunks)
  {
    if (c.type == "IDAT")
      return false;
    if (c.type == type)
      return true;
  }
  return false;
}

// A mastering display as a decoder gives it (chromaticities in 0.00002, luminance in 0.0001 cd/m2), with values that a
// coarser unit would change
static AVMasteringDisplayMetadata Display(bool luminance)
{
  AVMasteringDisplayMetadata d{};
  const int xy[4][2] = {{35401, 14599}, {8501, 39849}, {6551, 2299}, {15637, 16451}};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 2; ++j)
      d.display_primaries[i][j] = AVRational{xy[i][j], 50000};
  d.white_point[0] = AVRational{xy[3][0], 50000};
  d.white_point[1] = AVRational{xy[3][1], 50000};
  d.max_luminance = AVRational{1000, 1};
  d.min_luminance = AVRational{50, 10000};
  d.has_primaries = 1;
  d.has_luminance = luminance ? 1 : 0;
  return d;
}

static ImageColorMetadata Tag(int primaries, int transfer, int range)
{
  ImageColorMetadata c;
  c.primaries = primaries;
  c.transfer = transfer;
  c.range = range;
  return c;
}

int main()
{
  const AVMasteringDisplayMetadata display = Display(true);
  AVContentLightMetadata light{};
  light.MaxCLL = 1000;
  light.MaxFALL = 400;

  // a PQ capture with both, as WriteCapture() gives it
  {
    const ImageColorMetadata color = H::WithHdrMetadata(
        Tag(AVCOL_PRI_BT2020, AVCOL_TRC_SMPTE2084, AVCOL_RANGE_JPEG), true, display, true, light);
    Check(color.hasMastering && color.hasLight, "PQ: WithHdrMetadata() keeps the mastering display and light level");
    const std::vector<Chunk> chunks = Write(color, "PQ");
    const Chunk* ihdr = Find(chunks, "IHDR");
    Check(ihdr && ihdr->data.size() == 13 && Be32(&ihdr->data[0]) == 8 && Be32(&ihdr->data[4]) == 2 &&
              ihdr->data[8] == 16 && ihdr->data[9] == 2,
          "PQ: IHDR 8x2, 16 bits, RGB");
    const Chunk* cicp = Find(chunks, "cICP");
    Check(cicp && cicp->data == std::vector<uint8_t>{9, 16, 0, 1} && BeforeImage(chunks, "cICP"),
          "PQ: cICP 9/16/0/1 (BT.2020, PQ, RGB, full range), before the image");
    const Chunk* mdcv = Find(chunks, "mDCV");
    Check(mdcv && mdcv->data.size() == 24 && BeforeImage(chunks, "mDCV"), "PQ: mDCV of 24 bytes, before the image");
    const std::vector<uint8_t> none;
    const std::vector<uint8_t>& m = mdcv ? mdcv->data : none;
    const char* names[8] = {"red x", "red y", "green x", "green y", "blue x", "blue y", "white x", "white y"};
    const unsigned want[8] = {35401, 14599, 8501, 39849, 6551, 2299, 15637, 16451};
    for (int i = 0; i < 8; ++i)
      Check(Be16(m, 2 * i) == want[i], std::string("PQ: mDCV ") + names[i] + " " + std::to_string(want[i]) +
                                           " (" + std::to_string(Be16(m, 2 * i)) + ")");
    Check(m.size() == 24 && Be32(&m[16]) == 10000000u, "PQ: mDCV highest luminance 1000 cd/m2");
    Check(m.size() == 24 && Be32(&m[20]) == 50u, "PQ: mDCV lowest luminance 0.005 cd/m2");
    const Chunk* clli = Find(chunks, "cLLI");
    Check(clli && clli->data.size() == 8 && Be32(&clli->data[0]) == 10000000u &&
              Be32(&clli->data[4]) == 4000000u && BeforeImage(chunks, "cLLI"),
          "PQ: cLLI MaxCLL 1000, MaxFALL 400 cd/m2, before the image");
  }
  // HLG and SDR: neither
  {
    const ImageColorMetadata color = H::WithHdrMetadata(
        Tag(AVCOL_PRI_BT2020, AVCOL_TRC_ARIB_STD_B67, AVCOL_RANGE_JPEG), true, display, true, light);
    const std::vector<Chunk> chunks = Write(color, "HLG");
    const Chunk* cicp = Find(chunks, "cICP");
    Check(cicp && cicp->data == std::vector<uint8_t>{9, 18, 0, 1}, "HLG: cICP 9/18/0/1");
    Check(!Find(chunks, "mDCV"), "HLG: no mDCV");
    Check(!Find(chunks, "cLLI"), "HLG: no cLLI");
  }
  {
    const ImageColorMetadata color = H::WithHdrMetadata(
        Tag(AVCOL_PRI_BT709, AVCOL_TRC_IEC61966_2_1, AVCOL_RANGE_JPEG), true, display, true, light);
    const std::vector<Chunk> chunks = Write(color, "sRGB");
    Check(Find(chunks, "sRGB") && !Find(chunks, "cICP") && !Find(chunks, "mDCV") && !Find(chunks, "cLLI"),
          "sRGB: its sRGB chunk, and no cICP, mDCV or cLLI");
  }
  // PQ without them, with a mastering display that has no luminance, with a light level of 0 and 0
  {
    const ImageColorMetadata color = H::WithHdrMetadata(
        Tag(AVCOL_PRI_BT2020, AVCOL_TRC_SMPTE2084, AVCOL_RANGE_JPEG), false, display, false, light);
    const std::vector<Chunk> chunks = Write(color, "PQ without metadata");
    Check(Find(chunks, "cICP") && !Find(chunks, "mDCV") && !Find(chunks, "cLLI"),
          "PQ without metadata: cICP, and no mDCV or cLLI");
  }
  {
    AVContentLightMetadata zero{};
    const ImageColorMetadata color = H::WithHdrMetadata(
        Tag(AVCOL_PRI_BT2020, AVCOL_TRC_SMPTE2084, AVCOL_RANGE_JPEG), true, Display(false), true, zero);
    const std::vector<Chunk> chunks = Write(color, "PQ, no luminance and a light level of 0 and 0");
    Check(!Find(chunks, "mDCV"), "PQ: a mastering display without its luminance is not written");
    Check(!Find(chunks, "cLLI"), "PQ: a light level of 0 and 0 (not known) is not written");
  }
  // the values within what the chunks hold
  Check(H::InUnits(2.0, 1.0, 50000).num == 50000 && H::InUnits(-0.5, 1.0, 50000).num == 0,
        "InUnits(): a chromaticity within 0 and 1");
  Check(H::InUnits(std::nan(""), 1.0, 50000).num == 0, "InUnits(): not a number is 0");
  Check(H::InUnits(20000.0, 10000.0, 10000).num == 100000000, "InUnits(): a luminance within 10000 cd/m2");

  std::printf("PNGMETA-TEST %s\n", g_failed ? ("FAILED (" + std::to_string(g_failed) + ")").c_str() : "ALL PASSED");
  return g_failed ? 1 : 0;
}
