/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2027 LibreELEC Hades
 *
 * dtsx.c: what FFmpeg gives for the streams of dtsx_make.py (ffmpeg-9998-45), to the bit: the heights of the standard
 * presentation of DTS:X on their own and the 7.1 bed without them, or, unless asked for 7.1.4, the bed
 * as it is coded, which is what FFmpeg gave before. The folder of the streams is in DTSX_DIR.
 */
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failed;

static void check(int ok, const char *what, const char *name)
{
  checks++;
  if (!ok)
  {
    failed++;
    printf("FAIL: %s: %s\n", name, what);
  }
}

typedef struct Want
{
  int32_t *data;
  size_t count;
} Want;

static Want load(const char *dir, const char *name, const char *ext)
{
  Want w = {0};
  char path[1024];
  snprintf(path, sizeof(path), "%s/%s.%s", dir, name, ext);
  FILE *f = fopen(path, "rb");
  if (!f)
  {
    printf("FAIL: no %s\n", path);
    exit(2);
  }
  fseek(f, 0, SEEK_END);
  w.count = (size_t)ftell(f) / 4;
  rewind(f);
  w.data = malloc(w.count * 4 + 4);
  if (!w.data || fread(w.data, 4, w.count, f) != w.count)
    exit(2);
  fclose(f);
  return w;
}

/* Decodes <dir>/<name>.dts. Of each sample: as many channels as were given, and what was in them. */
typedef struct Got
{
  int32_t *data;    /* interleaved, twelve to a sample */
  uint8_t *chans;   /* of each sample */
  size_t samples;
  int wrong_layout; /* frames whose speakers are not 7.1 or 7.1.4 by name */
  int profile;
} Got;

static Got decode(const char *dir, const char *name, const char *downmix, int flush_at)
{
  Got g = {0};
  char path[1024];
  snprintf(path, sizeof(path), "%s/%s.dts", dir, name);
  AVFormatContext *fc = NULL;
  const AVCodec *dec = avcodec_find_decoder(AV_CODEC_ID_DTS);
  if (!dec || avformat_open_input(&fc, path, NULL, NULL) < 0)
  {
    printf("FAIL: %s does not open\n", path);
    exit(2);
  }
  AVCodecContext *c = avcodec_alloc_context3(dec);
  c->thread_count = 1;
  if (downmix)
    av_opt_set(c, "downmix", downmix, AV_OPT_SEARCH_CHILDREN);
  if (avcodec_open2(c, dec, NULL) < 0)
    exit(2);
  const AVChannelLayout bed = AV_CHANNEL_LAYOUT_7POINT1, all = AV_CHANNEL_LAYOUT_7POINT1POINT4_BACK;
  AVPacket *p = av_packet_alloc();
  AVFrame *f = av_frame_alloc();
  size_t room = 0;
  int n = 0, r, end = 0;
  while (!end)
  {
    r = av_read_frame(fc, p);
    end = r < 0;
    if (!end && n++ == flush_at)
      avcodec_flush_buffers(c);
    if (avcodec_send_packet(c, end ? NULL : p) < 0)
      check(0, "a packet is refused", name);
    av_packet_unref(p);
    while (avcodec_receive_frame(c, f) >= 0)
    {
      const int ch = f->ch_layout.nb_channels;
      if (av_channel_layout_compare(&f->ch_layout, ch == 8 ? &bed : &all) || f->format != AV_SAMPLE_FMT_S32P)
        g.wrong_layout++;
      if (g.samples + f->nb_samples > room)
      {
        room = (g.samples + f->nb_samples) * 2;
        g.data = realloc(g.data, room * 12 * 4);
        g.chans = realloc(g.chans, room);
        if (!g.data || !g.chans)
          exit(2);
      }
      for (int i = 0; i < f->nb_samples; i++, g.samples++)
      {
        g.chans[g.samples] = (uint8_t)ch;
        for (int k = 0; k < 12; k++)
          g.data[g.samples * 12 + k] = k < ch && ch <= 12 ? ((int32_t *)f->extended_data[k])[i] : 0;
      }
    }
  }
  g.profile = c->profile;
  av_packet_free(&p);
  av_frame_free(&f);
  avcodec_free_context(&c);
  avformat_close_input(&fc);
  return g;
}

/* whether the samples from <from> to <to> of what was given are those of the file, in <ch> channels */
static int same(const Got *g, const Want *w, int ch, size_t from, size_t to, size_t shift)
{
  if (to > g->samples)
    return 0;
  for (size_t i = from; i < to; i++)
  {
    if (g->chans[i] != ch || (i - shift + 1) * ch > w->count)
      return 0;
    if (memcmp(g->data + i * 12, w->data + (i - shift) * ch, ch * 4))
      return 0;
  }
  return 1;
}

int main(void)
{
  const char *dir = getenv("DTSX_DIR");
  if (!dir)
    return 2;
  av_log_set_level(AV_LOG_FATAL);
  /* of each stream: whether it has heights to give */
  static const struct
  {
    const char *name;
    int heights;
  } kinds[] = {{"x24", 1}, {"x20", 1}, {"x16", 1}, {"badtable24", 1}, {"cut24", 1}, {"plain24", 0}, {"imax24", 0}};
  for (size_t k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++)
  {
    const char *n = kinds[k].name;
    Want bed = load(dir, n, "bed"), twelve = load(dir, n, "twelve");
    const size_t samples = bed.count / 8;
    /* for the headphones: all there is */
    Got g = decode(dir, n, "7.1.4", -1);
    check(g.samples == samples, "asked for 7.1.4: as many samples as were coded", n);
    check(!g.wrong_layout, "asked for 7.1.4: the speakers by their names", n);
    check(same(&g, kinds[k].heights ? &twelve : &bed, kinds[k].heights ? 12 : 8, 0, samples, 0),
          kinds[k].heights ? "the heights on their own and the bed without them" : "the bed as coded", n);
    free(g.data);
    free(g.chans);
    /* for speakers, and for whoever only looks at the track: the bed of the disc */
    g = decode(dir, n, NULL, -1);
    check(g.samples == samples, "asked for nothing: as many samples as were coded", n);
    check(!g.wrong_layout, "asked for nothing: the speakers by their names", n);
    check(same(&g, &bed, 8, 0, samples, 0), "asked for nothing: the bed as coded", n);
    free(g.data);
    free(g.chans);
    g = decode(dir, n, "7.1", -1);
    check(g.samples == samples && same(&g, &bed, 8, 0, samples, 0), "asked for 7.1: the same", n);
    free(g.data);
    free(g.chans);
    /* after a jump, from the first packet on */
    g = decode(dir, n, "7.1.4", 40);
    check(same(&g, kinds[k].heights ? &twelve : &bed, kinds[k].heights ? 12 : 8, 40 * 512, samples, 0),
          "after a flush: as without it", n);
    free(g.data);
    free(g.chans);
    free(bed.data);
    free(twelve.data);
  }
  /* an extension that begins in the middle, and one that ends: the speakers do not come and go */
  {
    Want bed = load(dir, "plain24", "bed"), twelve = load(dir, "x24", "twelve");
    const size_t half = bed.count / 8;
    Got g = decode(dir, "plain24-x24", "7.1.4", -1);
    check(same(&g, &bed, 8, 0, half, 0), "before the extension: the bed in 7.1", "plain24-x24");
    check(same(&g, &twelve, 12, half, 2 * half, half), "from it on: the twelve", "plain24-x24");
    free(g.data);
    free(g.chans);
    g = decode(dir, "x24-plain24", "7.1.4", -1);
    check(same(&g, &twelve, 12, 0, half, 0), "the twelve", "x24-plain24");
    int ok = g.samples == 2 * half;
    for (size_t i = half; ok && i < 2 * half; i++)
    {
      ok = g.chans[i] == 12 && !memcmp(g.data + i * 12, bed.data + (i - half) * 8, 8 * 4);
      for (int c = 8; c < 12; c++)
        ok = ok && !g.data[i * 12 + c];
    }
    check(ok, "after it: the bed as coded, and nothing above", "x24-plain24");
    free(g.data);
    free(g.chans);
    free(bed.data);
    free(twelve.data);
  }
  printf("DTSX %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed != 0;
}
