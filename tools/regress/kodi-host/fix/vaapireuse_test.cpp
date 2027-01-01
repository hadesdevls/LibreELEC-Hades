/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * vaapireuse_test.cpp: whether the VA-API decoder is kept for a new sequence of a stream
 * (VAAPI::StreamSurfaceKind() of VAAPIStreamFormat.h, with libavutil of the FFmpeg of the recipe built for the host),
 * on the codec contexts that get_format() is called with: HEVC with the software format of the new sequence in
 * pix_fmt, AV1, VP9 and H.264 with the hardware format of the last answer there, and in every one sw_pix_fmt set by
 * ff_get_format(). A sequence of another depth (AV1 Main of 8 and 10 bits, HEVC Main 10 of 8 bits) or another chroma
 * is not one for the same surfaces, whatever pix_fmt or the hints say; one of the same is. And in the source
 * (KODI_TREE): CDecoder::Reuse() refuses another kind, and Open() keeps the kind of the stream with its depth.
 * Also run the output and return methods on a simulated surface pool.
 * Prints FAIL lines and "ALL PASSED: n of n" last.
 */
#include "cores/VideoPlayer/DVDCodecs/Video/VAAPIStreamFormat.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int g_checks = 0, g_failed = 0;

void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// a codec context as get_format() sees it
AVCodecContext Ask(AVPixelFormat pixFmt, AVPixelFormat swPixFmt, int hintBits = 0)
{
  AVCodecContext c{};
  c.pix_fmt = pixFmt;
  c.sw_pix_fmt = swPixFmt;
  c.bits_per_raw_sample = hintBits;
  return c;
}

std::string Read(const std::string& rel)
{
  std::ifstream f(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

std::string Body(const std::string& text, const std::string& head)
{
  const size_t a = text.find(head);
  const size_t b = a == std::string::npos ? a : text.find("\n}\n", a);
  return b == std::string::npos ? "" : text.substr(a, b - a);
}
} // namespace

#include "vaapi_output_test.h"
#include "vaapi_vpp_test.h"
#include "vaapi_copy_test.h"

int main()
{
  using VAAPI::StreamSurfaceKind;
  // ---- what the decoder was opened for: an 8-bit 4:2:0 AV1 sequence (pix_fmt the software format the first time)
  const VAAPI::SurfaceKind opened = StreamSurfaceKind(Ask(AV_PIX_FMT_YUV420P, AV_PIX_FMT_YUV420P, 8));
  Need(opened.depth == 8 && opened.chromaWidth == 1 && opened.chromaHeight == 1, "8 bits, 4:2:0");
  Need(std::string(VAAPI::ChromaName(opened)) == "4:2:0", "... said 4:2:0");

  // ---- AV1, VP9, H.264: the hardware format of the last answer in pix_fmt, the hints of 8 bits
  Need(!(StreamSurfaceKind(Ask(AV_PIX_FMT_VAAPI, AV_PIX_FMT_YUV420P10LE, 8)) == opened),
       "a 10-bit sequence of the same profile (AV1 Main), pix_fmt the last answer, hints of 8 bits: another kind");
  Need(StreamSurfaceKind(Ask(AV_PIX_FMT_VAAPI, AV_PIX_FMT_YUV420P10LE, 8)).depth == 10,
       "... of 10 bits, as the surfaces would have to be");
  Need(StreamSurfaceKind(Ask(AV_PIX_FMT_VAAPI, AV_PIX_FMT_YUV420P, 0)) == opened,
       "an 8-bit 4:2:0 sequence again (a new size, new references): the same kind, the decoder kept");

  // ---- HEVC: the software format of the new sequence in pix_fmt
  const VAAPI::SurfaceKind main10 = StreamSurfaceKind(Ask(AV_PIX_FMT_YUV420P10LE, AV_PIX_FMT_YUV420P10LE, 10));
  Need(!(StreamSurfaceKind(Ask(AV_PIX_FMT_YUV420P, AV_PIX_FMT_YUV420P, 10)) == main10),
       "an 8-bit sequence of HEVC Main 10 after a 10-bit one: another kind");

  // ---- the chroma
  Need(!(StreamSurfaceKind(Ask(AV_PIX_FMT_VAAPI, AV_PIX_FMT_YUV444P, 8)) == opened) &&
           std::string(VAAPI::ChromaName(StreamSurfaceKind(Ask(AV_PIX_FMT_VAAPI, AV_PIX_FMT_YUV444P)))) == "4:4:4",
       "a 4:4:4 sequence of the same depth: another kind");
  Need(!(StreamSurfaceKind(Ask(AV_PIX_FMT_VAAPI, AV_PIX_FMT_YUV422P10LE)) == main10),
       "a 4:2:2 sequence of the same depth: another kind");

  // ---- in the source
  const std::string va = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/VAAPI.cpp");
  const std::string reuse = Body(va, "bool CDecoder::Reuse(AVCodecContext* avctx, const enum AVPixelFormat fmt)");
  const size_t kind = reuse.find("if (const VAAPI::SurfaceKind kind = VAAPI::StreamSurfaceKind(*avctx); kind != m_streamKind)");
  const size_t refs = reuse.find("avctx->hw_frames_ctx = av_buffer_ref(m_framesRef.get());");
  Need(kind != std::string::npos && refs != std::string::npos && kind < refs &&
           reuse.find("return false;", kind) < refs,
       "VAAPI.cpp: Reuse() refuses a sequence of another kind before it hands the surfaces on");
  const std::string open = Body(va, "bool CDecoder::Open(AVCodecContext* avctx, AVCodecContext* mainctx");
  Need(open.find("m_vaapiConfig.bitDepth = VAAPI::StreamBitDepth(*avctx);\n") != std::string::npos &&
           open.find("m_streamKind = VAAPI::StreamSurfaceKind(*avctx);") != std::string::npos,
       "VAAPI.cpp: Open() keeps the kind of the stream, its depth the one the surfaces are made for");

  SurfaceCopyTest::CheckCopy();
  OutputTest::CheckSurfaces();
  OutputTest::CheckReturns();
  OutputTest::VppTest::CheckFields();
  OutputTest::VppTest::CheckEnd();
  OutputTest::VppTest::CheckSwitch();

  if (g_failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
