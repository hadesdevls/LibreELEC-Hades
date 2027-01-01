// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// mkv_language.c: the language of the tracks of a Matroska file, and of an MP4 one, with FFmpeg's libavformat, for the stage
// mkvlang of run-ffmpeg.sh (ffmpeg-9964). What the demuxers say of tracks with Language, LanguageBCP47, both or none (with
// an extended language tag, 'elng', or without it), in files that this test writes element by element; and what the muxer
// of Matroska writes, read back with the same demuxer.
#include <libavformat/avformat.h>
#include <libavutil/mem.h>

#include <stdio.h>
#include <string.h>

static int g_checks, g_failed;

static void check(int ok, const char *what, const char *got, const char *want)
{
  g_checks++;
  if (ok)
    return;
  g_failed++;
  printf("FAIL: %s: %s, not %s\n", what, got ? got : "none", want ? want : "none");
}
static void same(const char *got, const char *want, const char *what)
{
  check(got && want ? !strcmp(got, want) : got == want, what, got, want);
}

// ---- a file of one track
typedef struct
{
  uint8_t b[2048];
  int n;
} Bytes;
static void put(Bytes *to, unsigned id, const void *data, int size)
{
  for (int shift = 24; shift >= 0; shift -= 8)
    if (id >> shift)
      to->b[to->n++] = (uint8_t)(id >> shift);
  to->b[to->n++] = (uint8_t)(0x40 | size >> 8);
  to->b[to->n++] = (uint8_t)size;
  memcpy(to->b + to->n, data, (size_t)size);
  to->n += size;
}
static void put_text(Bytes *to, unsigned id, const char *text)
{
  if (text)
    put(to, id, text, (int)strlen(text));
}
static void put_number(Bytes *to, unsigned id, uint8_t number)
{
  put(to, id, &number, 1);
}
static void put_bytes(Bytes *to, unsigned id, const Bytes *of)
{
  put(to, id, of->b, of->n);
}
static Bytes file_with(const char *language, const char *bcp47)
{
  Bytes head = {0}, audio = {0}, track = {0}, tracks = {0}, info = {0}, cluster = {0}, segment = {0}, file = {0};
  static const uint8_t rate[4] = {0x47, 0x3B, 0x80, 0}; // 48000 as a float
  static const uint8_t block[8] = {0x81, 0, 0, 0x80, 1, 2, 3, 4};

  put_text(&head, 0x4282, "matroska");
  put_bytes(&file, 0x1A45DFA3, &head);
  put(&audio, 0xB5, rate, 4);
  put_number(&audio, 0x9F, 2);
  put_number(&audio, 0x6264, 16);
  put_number(&track, 0xD7, 1);
  put_number(&track, 0x73C5, 1);
  put_number(&track, 0x83, 2);
  put_text(&track, 0x86, "A_PCM/INT/LIT");
  put_text(&track, 0x22B59D, bcp47);
  put_text(&track, 0x22B59C, language);
  put_bytes(&track, 0xE1, &audio);
  put_bytes(&tracks, 0xAE, &track);
  put(&info, 0x2AD7B1, "\x0F\x42\x40", 3);
  put_bytes(&segment, 0x1549A966, &info);
  put_bytes(&segment, 0x1654AE6B, &tracks);
  put_number(&cluster, 0xE7, 0);
  put(&cluster, 0xA3, block, 8);
  put_bytes(&segment, 0x1F43B675, &cluster);
  put_bytes(&file, 0x18538067, &segment);
  return file;
}

// ---- an MP4 file of one track: boxes with their size before them
static int box_begin(Bytes *to, const char *name)
{
  const int at = to->n;
  to->n += 4;
  memcpy(to->b + to->n, name, 4);
  to->n += 4;
  return at;
}
static void box_end(Bytes *to, int at)
{
  const unsigned size = (unsigned)(to->n - at);
  for (int i = 0; i < 4; i++)
    to->b[at + i] = (uint8_t)(size >> (24 - 8 * i));
}
static void put_n(Bytes *to, unsigned value, int bytes)
{
  for (int i = bytes - 1; i >= 0; i--)
    to->b[to->n++] = (uint8_t)(value >> 8 * i);
}
static void zeros(Bytes *to, int bytes)
{
  to->n += bytes; // (the file is of zeros)
}
// a box of version 0 that has only its head and numbers of four bytes
static void small_box(Bytes *to, const char *name, int count, unsigned a, unsigned b, unsigned c, unsigned d)
{
  const unsigned numbers[] = {a, b, c, d};
  const int at = box_begin(to, name);
  zeros(to, 4);
  for (int i = 0; i < count; i++)
    put_n(to, numbers[i], 4);
  box_end(to, at);
}
static Bytes mp4_with(const char *language, const char *tag, int size)
{
  Bytes f = {0};
  int moov, trak, mdia, minf, stbl, stsd, entry, at;

  at = box_begin(&f, "ftyp");
  memcpy(f.b + f.n, "isom\0\0\2\0isom", 12);
  f.n += 12;
  box_end(&f, at);
  at = box_begin(&f, "mdat"); // one sample of sound, at byte 28
  zeros(&f, 4);
  box_end(&f, at);
  moov = box_begin(&f, "moov");
  at = box_begin(&f, "mvhd");
  zeros(&f, 12);
  put_n(&f, 48000, 4);
  put_n(&f, 1, 4);
  zeros(&f, 80);
  box_end(&f, at);
  trak = box_begin(&f, "trak");
  at = box_begin(&f, "tkhd");
  put_n(&f, 1, 4);
  zeros(&f, 8);
  put_n(&f, 1, 4);
  zeros(&f, 68);
  box_end(&f, at);
  mdia = box_begin(&f, "mdia");
  at = box_begin(&f, "mdhd");
  zeros(&f, 12);
  put_n(&f, 48000, 4);
  put_n(&f, 1, 4);
  put_n(&f, (unsigned)((language[0] - 0x60) << 10 | (language[1] - 0x60) << 5 | (language[2] - 0x60)), 2);
  zeros(&f, 2);
  box_end(&f, at);
  if (tag)
  {
    at = box_begin(&f, "elng");
    zeros(&f, 4);
    memcpy(f.b + f.n, tag, (size_t)size);
    f.n += size;
    box_end(&f, at);
  }
  at = box_begin(&f, "hdlr");
  zeros(&f, 8);
  memcpy(f.b + f.n, "soun", 4);
  f.n += 4;
  zeros(&f, 13);
  box_end(&f, at);
  minf = box_begin(&f, "minf");
  stbl = box_begin(&f, "stbl");
  stsd = box_begin(&f, "stsd");
  zeros(&f, 4);
  put_n(&f, 1, 4);
  entry = box_begin(&f, "sowt");
  zeros(&f, 6);
  put_n(&f, 1, 2);
  zeros(&f, 8);
  put_n(&f, 2, 2);
  put_n(&f, 16, 2);
  zeros(&f, 4);
  put_n(&f, 48000u << 16, 4);
  box_end(&f, entry);
  box_end(&f, stsd);
  small_box(&f, "stts", 3, 1, 1, 1, 0);
  small_box(&f, "stsc", 4, 1, 1, 1, 1);
  small_box(&f, "stsz", 2, 4, 1, 0, 0);
  small_box(&f, "stco", 2, 1, 28, 0, 0);
  box_end(&f, stbl);
  box_end(&f, minf);
  box_end(&f, mdia);
  box_end(&f, trak);
  box_end(&f, moov);
  return f;
}

// ---- what the demuxer says of it
typedef struct
{
  const uint8_t *b;
  int n, at;
} Reader;
static int read_some(void *opaque, uint8_t *to, int size)
{
  Reader *from = opaque;
  const int left = from->n - from->at;

  if (!left)
    return AVERROR_EOF;
  if (size > left)
    size = left;
  memcpy(to, from->b + from->at, (size_t)size);
  from->at += size;
  return size;
}
static void said_by(const char *format, const uint8_t *bytes, int size, const char *language, const char *bcp47,
                    const char *of)
{
  Reader from = {bytes, size, 0};
  AVFormatContext *in = avformat_alloc_context();
  AVIOContext *io = avio_alloc_context(av_malloc(4096), 4096, 0, &from, read_some, NULL, NULL);
  char what[160];

  in->pb = io;
  if (avformat_open_input(&in, NULL, av_find_input_format(format), NULL) < 0 || in->nb_streams != 1)
    check(0, of, "not opened", "one track");
  else
  {
    const AVDictionary *tags = in->streams[0]->metadata;
    const AVDictionaryEntry *entry = av_dict_get(tags, "language", NULL, 0);
    snprintf(what, sizeof what, "%s: language", of);
    same(entry ? entry->value : NULL, language, what);
    entry = av_dict_get(tags, "language_bcp47", NULL, 0);
    snprintf(what, sizeof what, "%s: language_bcp47", of);
    same(entry ? entry->value : NULL, bcp47, what);
  }
  avformat_close_input(&in);
  av_freep(&io->buffer);
  avio_context_free(&io);
}
static void said(const uint8_t *bytes, int size, const char *language, const char *bcp47, const char *of)
{
  said_by("matroska", bytes, size, language, bcp47, of);
}

// ---- what the muxer writes
static void written(const char *format, const char *language, const char *bcp47, const char *after,
                    const char *bcp47_after)
{
  AVFormatContext *out = NULL;
  uint8_t *bytes = NULL;
  char what[160], wrote[4] = "";
  int size = 0, ok, elements = 0, names = 0;
  // (the head of a key picture of VP8, which nothing here decodes)
  uint8_t picture[] = {0x10, 0, 0, 0x9D, 1, 0x2A, 16, 0, 16, 0, 0, 0};
  AVPacket *packet = av_packet_alloc();
  AVStream *st;

  snprintf(what, sizeof what, "%s of %s and %s", format, language ? language : "none", bcp47 ? bcp47 : "none");
  avformat_alloc_output_context2(&out, NULL, format, NULL);
  st = avformat_new_stream(out, NULL);
  st->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
  st->codecpar->codec_id = AV_CODEC_ID_VP8;
  st->codecpar->width = st->codecpar->height = 16;
  st->time_base = (AVRational){1, 1000};
  av_dict_set(&st->metadata, "language", language, 0);
  av_dict_set(&st->metadata, "language_bcp47", bcp47, 0);
  packet->data = picture;
  packet->size = sizeof picture;
  packet->pts = packet->dts = 0;
  packet->flags = AV_PKT_FLAG_KEY;
  ok = avio_open_dyn_buf(&out->pb) >= 0 && avformat_write_header(out, NULL) >= 0 && av_write_frame(out, packet) >= 0 &&
       av_write_trailer(out) >= 0;
  size = avio_close_dyn_buf(out->pb, &bytes);
  check(ok, what, "not written", "written");
  for (int i = 0; i + 14 <= size; i++)
  {
    elements += !memcmp(bytes + i, "\x22\xB5\x9D", 3);
    names += !memcmp(bytes + i, "LANGUAGE_BCP47", 14);
    if (!memcmp(bytes + i, "\x22\xB5\x9C", 3) && bytes[i + 3] == 0x83)
      memcpy(wrote, bytes + i + 4, 3);
  }
  // (Language is there always, for who does not read the other)
  same(wrote, after ? after : "und", what);
  check(elements == !!bcp47_after, what, elements ? "an element" : "no element", bcp47_after ? "one" : "none");
  check(!names, what, "a SimpleTag", "none");
  said(bytes, size, after, bcp47_after, what);
  av_free(bytes);
  av_packet_free(&packet);
  avformat_free_context(out);
}

int main(void)
{
  static const struct
  {
    const char *language, *bcp47, *said, *said_bcp47;
  } files[] = {
      // files without the element, as ever
      {NULL, NULL, "eng", NULL},
      {"spa", NULL, "spa", NULL},
      {"und", NULL, NULL, NULL},
      {"fre-ca", NULL, "fre-ca", NULL},
      // both, saying the same: Language as the file has it
      {"spa", "es-419", "spa", "es-419"},
      {"spa", "es-ES", "spa", "es-ES"},
      {"por", "pt-BR", "por", "pt-BR"},
      {"chi", "zh-Hant", "chi", "zh-Hant"},
      {"zho", "zh-Hant-TW", "zho", "zh-Hant-TW"},
      {"fra", "fr-CA", "fra", "fr-CA"},
      {"fre", "fr", "fre", "fr"},
      {"slv", "sl-rozaj-biske-1994", "slv", "sl-rozaj-biske-1994"},
      {"spa", "ES-mx", "spa", "ES-mx"},
      {"spa", "spa-MX", "spa", "spa-MX"},
      // they contradict each other, or Language is not there: the tag rules
      {"eng", "es-MX", "spa", "es-MX"},
      {"spa", "de-CH", "ger", "de-CH"},
      {NULL, "es-MX", "spa", "es-MX"},
      {NULL, "en-GB", "eng", "en-GB"},
      {"und", "pt-PT", "por", "pt-PT"},
      {NULL, "zh-Hant", "chi", "zh-Hant"},
      {"eng", "zu-ZA", "zul", "zu-ZA"},
      {"spa", "und", NULL, NULL},
      {NULL, "und", NULL, NULL},
      // a language without a code of ISO 639-2: Language is of one near to it, but not its default value
      {"chi", "yue", "chi", "yue"},
      {"chi", "yue-Hant-HK", "chi", "yue-Hant-HK"},
      {NULL, "yue", NULL, "yue"},
      {"eng", "yue", NULL, "yue"},
      {"mis", "x-home", "mis", "x-home"},
      // what is no tag
      {"spa", "", "spa", NULL},
      {"spa", "es_419", "spa", NULL},
      {"spa", "de-", "spa", NULL},
      {"spa", "-de", "spa", NULL},
      {"spa", "de--DE", "spa", NULL},
      {"spa", "German dub", "spa", NULL},
      {"spa", "germanlanguage", "spa", NULL},
      {"spa", "de-austrian1901", "spa", NULL},
      {"spa", "419", "spa", NULL},
      {"spa", "de\xC3\xB1", "spa", NULL},
  };

  static const struct
  {
    const char *language, *tag;
    int size; // of the text, with the zero at its end if it is there
    const char *said, *said_bcp47;
  } mp4s[] = {
      // files without the box, as ever
      {"spa", NULL, 0, "spa", NULL},
      {"und", NULL, 0, "und", NULL},
      // both, saying the same: the media header as it is, with its code of terminology
      {"spa", "es-419", 7, "spa", "es-419"},
      {"por", "pt-BR", 6, "por", "pt-BR"},
      {"zho", "zh-Hant", 8, "zho", "zh-Hant"},
      {"deu", "de-AT", 6, "deu", "de-AT"},
      {"fre", "fr-CA", 6, "fre", "fr-CA"},
      // they contradict each other: the tag rules
      {"und", "es-MX", 6, "spa", "es-MX"},
      {"eng", "de-CH", 6, "deu", "de-CH"},
      {"eng", "zh-Hans", 8, "zho", "zh-Hans"},
      // a language without a code of ISO 639-2
      {"zho", "yue-HK", 7, "zho", "yue-HK"},
      {"und", "yue", 4, "und", "yue"},
      // no zero at its end; and nothing, or something that is no tag
      {"spa", "es-419", 6, "spa", "es-419"},
      {"spa", "", 1, "spa", NULL},
      {"spa", "", 0, "spa", NULL},
      {"spa", "und", 4, "spa", NULL},
      {"spa", "German dub", 11, "spa", NULL},
      {"spa", "de_AT", 6, "spa", NULL},
  };

  av_log_set_level(AV_LOG_FATAL);
  for (size_t i = 0; i < sizeof mp4s / sizeof *mp4s; i++)
  {
    const Bytes file = mp4_with(mp4s[i].language, mp4s[i].tag, mp4s[i].size);
    char of[96];
    snprintf(of, sizeof of, "MP4, %s and %s (%d)", mp4s[i].language, mp4s[i].tag ? mp4s[i].tag : "none", mp4s[i].size);
    said_by("mov", file.b, file.n, mp4s[i].said, mp4s[i].said_bcp47, of);
  }
  for (size_t i = 0; i < sizeof files / sizeof *files; i++)
  {
    const Bytes file = file_with(files[i].language, files[i].bcp47);
    char of[96];
    snprintf(of, sizeof of, "%s and %s", files[i].language ? files[i].language : "none",
             files[i].bcp47 ? files[i].bcp47 : "none");
    said(file.b, file.n, files[i].said, files[i].said_bcp47, of);
  }

  written("matroska", NULL, NULL, NULL, NULL);
  written("matroska", "spa", NULL, "spa", NULL);
  written("matroska", "spa", "es-419", "spa", "es-419");
  written("matroska", "fra", "fr-CA", "fra", "fr-CA");
  written("matroska", NULL, "es-419", "spa", "es-419");
  written("matroska", "und", "es-419", "spa", "es-419");
  written("matroska", "chi", "yue", "chi", "yue");
  written("matroska", NULL, "yue", NULL, "yue");
  written("matroska", "por", "es-419", "por", NULL); // the language was changed: the tag is of the one before
  written("matroska", "spa", "es_419", "spa", NULL);
  written("webm", "spa", "es-419", "spa", NULL);
  written("webm", NULL, NULL, NULL, NULL);

  printf("MKV-LANGUAGE %s: %d checks, %d failed\n", g_failed ? "FAILED" : "PASSED", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
