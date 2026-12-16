// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): a synthetic Dolby Vision profile 8.1 stream with a
// level 5 block and no level 1 block, as HDR10+ made into Dolby Vision was reported to have (issue #36), through
// FFmpeg's demuxer, HEVC decoder and RPU parser and then the metadata serializer of the bridge, as Kodi takes it.
// The stream is made here: the pictures of an HDR10 stream (Matroska), each with an RPU NAL unit added at the end of
// its access unit (synth81_rpu.py writes it), and the decoder given the Dolby Vision configuration of profile 8.1, as
// a container gives it. The same pictures with the same RPU and an explicit level 1 block of the values that ETSI GS
// CCM 001 V1.1.1 6.2.2 infers (62, 3696, 1879) are the reference: every picture of the stream without level 1 has to
// be sent, with a level 1 block of those values made before its level 5 block, byte for byte the payload of the same
// picture of the reference; and the mapping to a display takes the source's range for it (no level 1 to read).
// Prints "picture" lines, "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: synth81_test <hdr10 .mkv> <rpu-nol1.bin> <rpu-l1.bin> <pictures>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_core.h"
#include "dvbridge_metadata.h"
#include "dvbridge_placebo.h"

#define MAXPIC 64

static int g_failures, g_checks;
static void Check(int ok, const char* what)
{
  ++g_checks;
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

struct pic
{
  void* meta; // the AVDOVIMetadata of the picture, copied as Kodi copies it (aligned)
  size_t bytes;
  int levels[8], count;
};

static size_t ReadAll(const char* path, uint8_t** out)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return 0;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  *out = malloc((size_t)n);
  const size_t got = fread(*out, 1, (size_t)n, f);
  fclose(f);
  return got == (size_t)n ? got : 0;
}

// the pictures of the stream with this RPU added to each access unit: their metadata as the decoder gave them
static int Decode(const char* mkv, const uint8_t* rpu, size_t rpuBytes, int want, struct pic* pics)
{
  AVFormatContext* fc = NULL;
  if (avformat_open_input(&fc, mkv, NULL, NULL) < 0 || avformat_find_stream_info(fc, NULL) < 0)
    return -1;
  const int si = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  if (si < 0 || fc->streams[si]->codecpar->codec_id != AV_CODEC_ID_HEVC)
    return -1;
  const AVCodecParameters* par = fc->streams[si]->codecpar;
  // the length of each NAL unit in a packet: hvcC's lengthSizeMinusOne + 1 (Matroska keeps hvcC)
  if (par->extradata_size < 23 || par->extradata[0] != 1)
    return -1;
  const int lengthSize = (par->extradata[21] & 3) + 1;
  const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_HEVC);
  AVCodecContext* dec = avcodec_alloc_context3(codec);
  if (!dec || avcodec_parameters_to_context(dec, par) < 0)
    return -1;
  // the Dolby Vision configuration of the stream, as its container gives it: profile 8, compatible with HDR10 (1)
  size_t cs = 0;
  AVDOVIDecoderConfigurationRecord* cfg = av_dovi_alloc(&cs);
  cfg->dv_version_major = 1;
  cfg->dv_profile = 8;
  cfg->dv_level = 6;
  cfg->rpu_present_flag = 1;
  cfg->el_present_flag = 0;
  cfg->bl_present_flag = 1;
  cfg->dv_bl_signal_compatibility_id = 1;
  if (!av_packet_side_data_add(&dec->coded_side_data, &dec->nb_coded_side_data, AV_PKT_DATA_DOVI_CONF, cfg, cs, 0))
    return -1;
  dec->thread_count = 4;
  if (avcodec_open2(dec, codec, NULL) < 0)
    return -1;
  AVPacket* in = av_packet_alloc();
  AVPacket* out = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  int got = 0, sent = 0, more = 1;
  while (more)
  {
    // a packet of the stream, its access unit with the RPU at its end; none left, or enough: the decoder drained
    const int r = sent < want ? av_read_frame(fc, in) : AVERROR_EOF;
    if (r >= 0 && in->stream_index != si)
    {
      av_packet_unref(in);
      continue;
    }
    if (r >= 0)
    {
      if (av_new_packet(out, in->size + lengthSize + (int)rpuBytes) < 0)
        return -1;
      memcpy(out->data, in->data, in->size);
      for (int k = 0; k < lengthSize; ++k)
        out->data[in->size + k] = (uint8_t)(rpuBytes >> (8 * (lengthSize - 1 - k)));
      memcpy(out->data + in->size + lengthSize, rpu, rpuBytes);
      out->pts = in->pts;
      out->dts = in->dts;
      out->flags = in->flags;
      av_packet_unref(in);
      const int s = avcodec_send_packet(dec, out);
      av_packet_unref(out);
      if (s < 0)
        return -1;
      ++sent;
    }
    else
    {
      avcodec_send_packet(dec, NULL);
      more = 0;
    }
    while (avcodec_receive_frame(dec, frame) >= 0)
    {
      if (got < want)
      {
        struct pic* p = &pics[got++];
        const AVFrameSideData* sd = av_frame_get_side_data(frame, AV_FRAME_DATA_DOVI_METADATA);
        if (sd)
        {
          p->bytes = sd->size;
          p->meta = aligned_alloc(64, (sd->size + 63) / 64 * 64);
          memcpy(p->meta, sd->data, sd->size);
          const AVDOVIMetadata* m = p->meta;
          for (int i = 0; i < m->num_ext_blocks && p->count < 8; ++i)
            p->levels[p->count++] = av_dovi_get_ext(m, i)->level;
        }
      }
      av_frame_unref(frame);
    }
  }
  av_frame_free(&frame);
  av_packet_free(&in);
  av_packet_free(&out);
  avcodec_free_context(&dec);
  avformat_close_input(&fc); // (the configuration record went with the decoder's side data, which owned it)
  return got;
}

static int Has(const struct pic* p, int level)
{
  for (int i = 0; i < p->count; ++i)
    if (p->levels[i] == level)
      return 1;
  return 0;
}

static const struct dvbridge_geometry RASTER = {3840, 2160, 0, 0, 3840, 2160};

// the payload of a picture sent: its bytes and its blocks; refused: 0
static unsigned Payload(struct dvbridge_context* ctx, const struct pic* p, double pts, uint8_t* payload,
                        struct dvbridge_reading* reading)
{
  struct dvbridge_candidate* c = dvbridge_prepare(ctx, p->meta, p->bytes, pts, RASTER, false);
  if (!c)
    return 0;
  unsigned count = 0, total = 0, off = 0;
  const uint32_t* w = dvbridge_packets(c, &count);
  for (unsigned i = 0; i < count; ++i)
  {
    uint8_t q[128];
    for (unsigned j = 0; j < 128; ++j)
      q[j] = (w[i * 32 + j / 4] >> (24 - 8 * (j % 4))) & 255;
    if (!i)
      total = q[3] << 8 | q[4];
    const unsigned start = i ? 3 : 5, room = i ? 121 : 119;
    for (unsigned j = 0; j < room && off < total && off < 2048; ++j)
      payload[off++] = q[start + j];
  }
  if (reading && !dvbridge_candidate_reading(c, reading))
    memset(reading, 0, sizeof(*reading));
  dvbridge_commit(ctx, c);
  dvbridge_candidate_destroy(c);
  return total;
}

int main(int argc, char** argv)
{
  if (argc != 5)
    return 2;
  uint8_t *nol1 = NULL, *l1 = NULL;
  const size_t nol1Bytes = ReadAll(argv[2], &nol1), l1Bytes = ReadAll(argv[3], &l1);
  const int want = atoi(argv[4]);
  if (!nol1Bytes || !l1Bytes || want < 1 || want > MAXPIC)
    return 2;
  static struct pic a[MAXPIC], b[MAXPIC];
  const int na = Decode(argv[1], nol1, nol1Bytes, want, a);
  const int nb = Decode(argv[1], l1, l1Bytes, want, b);
  char what[240];
  snprintf(what, sizeof what, "the stream without level 1: %d of %d pictures decoded; with it: %d", na, want, nb);
  Check(na == want && nb == want, what);
  const int n = na < nb ? na : nb;
  int withMeta = 0, asMade = 0, refAsMade = 0, sent = 0, same = 0, made = 0, noL1Read = 0, l1Read = 0;
  struct dvbridge_context* ca = dvbridge_create();
  struct dvbridge_context* cb = dvbridge_create();
  for (int i = 0; i < n; ++i)
  {
    withMeta += a[i].meta && b[i].meta;
    // FFmpeg gives the blocks of the RPU: 5 and 6 (no level 1), and 1, 5 and 6; in its own order (the blocks it keeps
    // from one RPU to the next, level 6 here, before the others: dovi_rpudec.c, ff_dovi_rpu_extension_is_static())
    asMade += a[i].count == 2 && Has(&a[i], 5) && Has(&a[i], 6) && !Has(&a[i], 1);
    refAsMade += b[i].count == 3 && Has(&b[i], 1) && Has(&b[i], 5) && Has(&b[i], 6);
    if (!a[i].meta || !b[i].meta)
      continue;
    uint8_t pa[2048], pb[2048];
    struct dvbridge_reading ra;
    const double pts = i / 24.0 * 1000000.0;
    const unsigned sa = Payload(ca, &a[i], pts, pa, &ra);
    const unsigned sb = Payload(cb, &b[i], pts, pb, NULL);
    sent += sa > 0;
    same += sa > 0 && sa == sb && !memcmp(pa, pb, sa);
    made += sa > 0 && ra.l1_none && ra.l1_made;
    // the mapping to a display: no level 1 to read in the stream without it (the source's range is taken)
    struct dvbridge_level1 la, lb;
    noL1Read += !dvbridge_level1_effective(a[i].meta, a[i].bytes, &la);
    l1Read += dvbridge_level1_effective(b[i].meta, b[i].bytes, &lb) && lb.l1[0] == 62 && lb.l1[1] == 3696 &&
              lb.l1[2] == 1879;
    if (i < 3)
      printf("picture %d: blocks of FFmpeg %d (levels %d %d), payload %u bytes (reference %u), level 1 none %d, "
             "made %d\n",
             i, a[i].count, a[i].levels[0], a[i].levels[1], sa, sb, sa ? ra.l1_none : -1, sa ? ra.l1_made : -1);
  }
  dvbridge_destroy(ca);
  dvbridge_destroy(cb);
  snprintf(what, sizeof what, "FFmpeg gave Dolby Vision metadata with every picture of both streams (%d of %d)",
           withMeta, n);
  Check(n > 0 && withMeta == n, what);
  snprintf(what, sizeof what, "the parsed RPU has levels 5 and 6 and no level 1 (%d of %d pictures); the reference "
           "1, 5 and 6 (%d)", asMade, n, refAsMade);
  Check(n > 0 && asMade == n && refAsMade == n, what);
  snprintf(what, sizeof what, "every picture without level 1 sent natively, not refused (%d of %d)", sent, n);
  Check(n > 0 && sent == n, what);
  snprintf(what, sizeof what, "the reading says no level 1, and a block of the inferred values made (%d of %d)", made,
           n);
  Check(n > 0 && made == n, what);
  snprintf(what, sizeof what, "each payload is byte for byte that of the same picture with an explicit level 1 block "
           "of 62, 3696, 1879 (%d of %d)", same, n);
  Check(n > 0 && same == n, what);
  snprintf(what, sizeof what, "the mapping to a display finds no level 1 to read (%d of %d), and reads the explicit "
           "one (%d)", noL1Read, n, l1Read);
  Check(n > 0 && noL1Read == n && l1Read == n, what);
  for (int i = 0; i < n; ++i)
  {
    free(a[i].meta);
    free(b[i].meta);
  }
  free(nol1);
  free(l1);
  printf("%d checks, %d failed\n", g_checks, g_failures);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
