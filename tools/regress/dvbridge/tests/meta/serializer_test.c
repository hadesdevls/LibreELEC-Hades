// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test of the Dolby Vision metadata serializer of Kodi's dvbridge (dvbridge_core.c, dvbridge_metadata.h,
// mpv_dvbridge_cm4.h) and of the readability check of dvbridge_placebo.c, without any GL: prepare, commit
// and reset sequences with metadata made here, the margins of level 5, the transport packets read back
// byte by byte (CRC, header, payload), the scene refresh flag and the metadata id.
//
// Each check says what it is about. The runner (tools/regress/dvbridge/run-dvbridge-meta.sh) proves them with
// mutants of the bridge, each of which takes out one thing that the checks protect.
//
// Every frame prepared prints a line "BYTES <n> ..." with the size and a CRC of its payload, or "refused": the runner
// compares those lines with a reference (ref/meta/serializer-bytes.txt), so that a change shows every payload that it
// changes, and only those.
//
// With a bridge that leaves aside the level 5 offsets that fit no reading of the picture (it defines
// DVBRIDGE_DV_L5_NO_PICTURE), such a frame is made with the place of the picture and is not refused: the two checks of
// the refusal check that instead, and section 10 checks it closely (the reading says so and why, the payload is byte
// for byte that of the frame with a level 5 block of the place, it holds for the rest of the video, other offsets in
// that video are read as their own). No BYTES line is added or taken away by those checks, so that the payloads stay
// comparable line by line.
//
// Where the RPU has no level 5 block and the picture fills the raster, none is sent (the bridge defines
// DVBRIDGE_SENT_NO_L5); section 10 and the checks of the offsets that fit no reading say so. A bridge that sent a
// level 5 block of zeros there gives BYTES lines 13 bytes longer in the frames of that case only.
//
// With a bridge that can send every frame as the first picture of a scene (it defines DVBRIDGE_REFRESH_ALL:
// advancedsettings.xml, video/dvscenerefreshall), section 12 checks that switch; its frames are the last BYTES lines.
//
// With a bridge that sends Hades' own metadata at most at the source display (DVBRIDGE_OWN_METADATA:
// dvbridge_set_own_metadata()), section 15 checks that, and that an RPU of the video goes as it is; it prints no BYTES
// line.
//
// With a bridge that has the form of the metadata (DVBRIDGE_FORM: dvbridge_set_form()), its last section checks that form
// against what a licensed core sent, byte for byte, and each part of it alone; it prints no BYTES line. Each form of
// the level 5 block is then prepared on the same 192 frames, a line "FORMS <n> ..." for each, which the runner compares
// with ref/meta/form-bytes.txt, the bytes of the bridge of 3.0.1. With one that can be told the bars measured in the
// picture (DVBRIDGE_MEASURED_AREA), section 18 checks the form that sends them, and that no other reads them.
//
// With a bridge that can take a scene up, brighter than mastered (DVBRIDGE_BRIGHTER: dvbridge_set_brighter()), its
// section checks the level 1 block sent against the curve written again from its definition, the trims left out,
// level 3 sent with no offsets, the cases left as they are and why, and the curve that the pixels are given; it
// prints no BYTES line. With the shape of that curve too (DVBRIDGE_BRIGHTER_SHAPE: dvbridge_set_brighter_shape(), where
// it starts and how much of its rise it gives), section 17 checks the default shape byte for byte, every start and
// share held back against the curve written again from its definition, and no curve above the default's.
//
// With a bridge that sends the first of two level 2 blocks for one target and leaves the other out
// (DVBRIDGE_L2_REPEATED: such a frame was refused), its section checks the payload against that of the first block
// alone, blocks of other targets sent as before, and a frame malformed besides still refused; it prints no BYTES line,
// and section 9 leaves out the refusal it checked before.
//
// Usage: serializer_test (exit 0 when every check passed)
#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_core.h"
#include "dvbridge_metadata.h"
#if __has_include("dvbridge_guimask.h")
#include "dvbridge_guimask.h"
#endif
#include "dvbridge_placebo.h"

static int g_failures, g_checks, g_frames;

static void Check(int ok, const char* what)
{
  ++g_checks;
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

// ---------------------------------------------------------------- metadata made here
struct md
{
  AVDOVIMetadata* m;
  size_t size;
};

static struct md NewMetadata(void)
{
  struct md d = {0};
  d.m = av_dovi_metadata_alloc(&d.size);
  if (!d.m)
    abort();
  AVDOVIRpuDataHeader* h = av_dovi_get_header(d.m);
  h->rpu_type = 2;
  h->rpu_format = 18;
  h->vdr_rpu_profile = 1;
  h->bl_bit_depth = 10;
  h->el_bit_depth = 10;
  h->vdr_bit_depth = 12;
  h->coef_log2_denom = 23;
  h->disable_residual_flag = 1;
  AVDOVIDataMapping* map = av_dovi_get_mapping(d.m);
  for (int c = 0; c < 3; ++c)
  {
    map->curves[c].num_pivots = 2;
    map->curves[c].pivots[0] = 0;
    map->curves[c].pivots[1] = 1023;
    map->curves[c].mapping_idc[0] = AV_DOVI_MAPPING_POLYNOMIAL;
    map->curves[c].poly_order[0] = 1;
    map->curves[c].poly_coef[0][1] = 1 << 23;
  }
  AVDOVIColorMetadata* color = av_dovi_get_color(d.m);
  color->signal_eotf = 65535;
  color->signal_bit_depth = 12;
  color->source_min_pq = 62;
  color->source_max_pq = 3696;
  for (int i = 0; i < 9; ++i)
  {
    color->ycc_to_rgb_matrix[i] = (AVRational){i % 4 == 0, 1};
    color->rgb_to_lms_matrix[i] = (AVRational){i % 4 == 0, 1};
  }
  for (int i = 0; i < 3; ++i)
    color->ycc_to_rgb_offset[i] = (AVRational){0, 1};
  d.m->num_ext_blocks = 0;
  return d;
}

static AVDOVIDmData* Add(struct md* d, int level)
{
  AVDOVIDmData* e = av_dovi_get_ext(d->m, d->m->num_ext_blocks++);
  memset(e, 0, sizeof(*e));
  e->level = level;
  return e;
}

static void AddL1(struct md* d, int min, int avg, int max)
{
  AVDOVIDmData* e = Add(d, 1);
  e->l1.min_pq = min;
  e->l1.avg_pq = avg;
  e->l1.max_pq = max;
}

static void AddL2(struct md* d, int target)
{
  AVDOVIDmData* e = Add(d, 2);
  e->l2.target_max_pq = target;
  e->l2.trim_slope = 2048;
  e->l2.trim_offset = 2048;
  e->l2.trim_power = 2048;
  e->l2.trim_chroma_weight = 2048;
  e->l2.trim_saturation_gain = 2048;
  e->l2.ms_weight = 2048;
}

static void AddL5(struct md* d, int l, int r, int t, int b)
{
  AVDOVIDmData* e = Add(d, 5);
  e->l5.left_offset = l;
  e->l5.right_offset = r;
  e->l5.top_offset = t;
  e->l5.bottom_offset = b;
}

static void AddRaw(struct md* d, int level, const uint8_t* bytes, unsigned length)
{
  AVDOVIDmData* e = Add(d, level);
  e->dvbridge_raw_magic = 0x41424456;
  e->dvbridge_original_length = length;
  memcpy(e->dvbridge_original_bytes, bytes, length);
}

static void Free(struct md* d)
{
  av_free(d->m);
  d->m = NULL;
}

// ---------------------------------------------------------------- the transport, read back
struct frame
{
  int ok;
  unsigned count, size, id, refresh;
  unsigned margins[4];
  unsigned l5[4];        // the level 5 block of the payload
  int hasL5;
  uint8_t payload[2048];
  int crcs, headers;     // packets whose CRC holds, and whose header bytes are right
  unsigned blocks[40];   // levels of the extension blocks in the payload
  unsigned numBlocks;
  uint8_t l11[4];
  int hasL11;
};

static unsigned PacketByte(const uint32_t* words, unsigned packet, unsigned j)
{
  return (words[packet * 32 + j / 4] >> (24 - 8 * (j % 4))) & 255;
}

static struct frame Read(const struct dvbridge_candidate* c)
{
  struct frame f;
  memset(&f, 0, sizeof(f));
  if (!c)
    return f;
  const uint32_t* w = dvbridge_packets(c, &f.count);
  dvbridge_active_area(c, f.margins);
  unsigned off = 0, total = 0;
  for (unsigned i = 0; i < f.count; ++i)
  {
    uint8_t p[128];
    for (unsigned j = 0; j < 128; ++j)
      p[j] = PacketByte(w, i, j);
    f.crcs += dvbridge_dv_crc(p, 128) == 0;
    const unsigned type = f.count == 1 ? 0 : i == 0 ? 1 : i + 1 == f.count ? 3 : 2;
    f.headers += (p[0] >> 6) == type && (p[1] >> 4) == (p[1] & 15);
    f.id = p[1] & 15;
    if (!i)
      total = p[3] << 8 | p[4];
    const unsigned start = i ? 3 : 5, room = i ? 121 : 119;
    for (unsigned j = 0; j < room && off < total; ++j)
      f.payload[off++] = p[start + j];
  }
  f.size = total;
  f.refresh = f.payload[1];
  // the extension blocks
  unsigned pos = 71;
  const unsigned blocks = f.payload[70];
  for (unsigned b = 0; b < blocks && pos + 5 <= total && f.numBlocks < 40; ++b)
  {
    const unsigned length = (unsigned)f.payload[pos] << 24 | f.payload[pos + 1] << 16 | f.payload[pos + 2] << 8 |
                            f.payload[pos + 3];
    const unsigned level = f.payload[pos + 4];
    f.blocks[f.numBlocks++] = level;
    if (level == 5 && length == 8)
    {
      f.hasL5 = 1;
      for (int k = 0; k < 4; ++k)
        f.l5[k] = f.payload[pos + 5 + 2 * k] << 8 | f.payload[pos + 6 + 2 * k];
    }
    if (level == 11 && length == 4)
    {
      f.hasL11 = 1;
      memcpy(f.l11, f.payload + pos + 5, 4);
    }
    pos += 5 + length;
  }
  f.ok = 1;
  return f;
}

static int Full(const struct frame* f)
{
  return f->ok && f->crcs == (int)f->count && f->headers == (int)f->count && f->size > 70;
}

static const struct dvbridge_geometry RASTER = {3840, 2160, 0, 0, 3840, 2160};

// prepare one frame and read it back; commit it when asked
static struct frame Frame(struct dvbridge_context* ctx, const struct md* d, double pts, struct dvbridge_geometry g,
                          int commit)
{
  struct dvbridge_candidate* c = dvbridge_prepare(ctx, d->m, d->size, pts, g, false);
  struct frame f = Read(c);
  if (c && commit && !dvbridge_commit(ctx, c))
    f.ok = 0;
  dvbridge_candidate_destroy(c);
  if (f.ok)
    printf("BYTES %d size %u packets %u crc %08x\n", ++g_frames, f.size, f.count,
           (unsigned)dvbridge_dv_crc(f.payload, f.size));
  else
    printf("BYTES %d refused\n", ++g_frames);
  return f;
}

static void Margins(const char* what, struct dvbridge_geometry g, int l, int r, int t, int b, const unsigned want[4],
                    const char* why)
{
  struct dvbridge_context* ctx = dvbridge_create();
  struct md d = NewMetadata();
  AddL1(&d, 62, 1000, 3000);
  if (l >= 0)
    AddL5(&d, l, r, t, b);
  struct frame f = Frame(ctx, &d, 0, g, 1);
  char line[512];
  if (want)
  {
    snprintf(line, sizeof line,
             "margins, %s (picture %dx%d at %d,%d %dx%d, offsets %d %d %d %d): %u %u %u %u, level 5 block %u %u %u %u; "
             "want %u %u %u %u (%s)",
             what, g.source_width, g.source_height, g.x, g.y, g.width, g.height, l, r, t, b, f.margins[0],
             f.margins[1], f.margins[2], f.margins[3], f.l5[0], f.l5[1], f.l5[2], f.l5[3], want[0], want[1], want[2],
             want[3], why);
    Check(Full(&f) && f.hasL5 && !memcmp(f.margins, want, 16) && !memcmp(f.l5, want, 16), line);
  }
  else
  {
    snprintf(line, sizeof line, "margins, %s (offsets %d %d %d %d): the frame is refused (%s)", what, l, r, t, b, why);
    Check(!f.ok, line);
  }
  if (want)
  {
    struct dvbridge_candidate* c = dvbridge_prepare(ctx, d.m, d.size, 1000000, g, false);
    struct dvbridge_reading reading;
    if (c && dvbridge_candidate_reading(c, &reading))
      printf("      reading: l5_master %d, as given %u %u %u %u, margins %u %u %u %u\n", reading.l5_master,
             reading.as_given[0], reading.as_given[1], reading.as_given[2], reading.as_given[3], reading.margins[0],
             reading.margins[1], reading.margins[2], reading.margins[3]);
    dvbridge_candidate_destroy(c);
  }
  Free(&d);
  dvbridge_destroy(ctx);
}

// ---------------------------------------------------------------- content mapping v4.0
// Raw bytes of the blocks of the v4.0 part (and level 4), as the RPU codes them and dvbridge_cm4_wire()
// takes them (the lengths of dovi_tool, main 41dae646: level8.rs, cmv40.rs)
static const uint8_t L3[5] = {0x80, 0x08, 0x00, 0x80, 0x00};     // three 12-bit offsets, 4 bits of padding
static const uint8_t L4[3] = {0x12, 0x34, 0x56};                 // two 12-bit values
static const uint8_t L9_17[17] = {255, 0x80, 0x00, 0x40, 0x00, 0x20, 0x00, 0x10, 0x00,
                                  0x08, 0x00, 0x04, 0x00, 0x02, 0x00, 0x01, 0x00}; // primaries given
static const uint8_t L9_1[1] = {2};                              // a primaries index
static const uint8_t L11[4] = {1, 0x00, 0, 0};
static const uint8_t L254[2] = {0, 2};

// a level 8 block of `length` bytes of a target display index t (bytes after the index: a pattern)
static void AddL8(struct md* d, uint8_t t, unsigned length)
{
  uint8_t b[32] = {0};
  b[0] = t;
  for (unsigned j = 1; j < length && j < sizeof(b); ++j)
    b[j] = (uint8_t)(0x11 * j);
  if (length == 12)
    b[11] &= 0xF0; // (92 bits of fields: the last 4 are padding, 0)
  AddRaw(d, 8, b, length);
}

// a level 10 block of 21 bytes (primaries given: the index, byte 4, is 255) or of 5
static void AddL10(struct md* d, uint8_t t, unsigned length)
{
  uint8_t b[21] = {t, 0x40, 0x00, 0x80, length == 21 ? 255 : 1};
  for (unsigned j = 5; j < length; ++j)
    b[j] = (uint8_t)(0x10 + j);
  AddRaw(d, 10, b, length);
}

// the metadata of one frame with dovi_tool's most blocks (cmv29.rs: eight level 2; cmv40.rs: five level 8,
// four level 10, and levels 3, 9, 11, 254), and level 4: a payload of 583 bytes, 256 of them the v2.9 part
static struct md Maxima(int with40)
{
  struct md d = NewMetadata();
  AddL1(&d, 62, 1000, 3000);
  for (int t = 0; t < 8; ++t)
    AddL2(&d, 1000 + 300 * t);
  AddRaw(&d, 4, L4, 3);
  AddL5(&d, 0, 0, 276, 276);
  if (with40)
  {
    AddRaw(&d, 3, L3, 5);
    for (int t = 0; t < 5; ++t)
      AddL8(&d, (uint8_t)(t + 1), 25);
    AddRaw(&d, 9, L9_17, 17);
    for (int t = 0; t < 4; ++t)
      AddL10(&d, (uint8_t)(t + 1), 21);
    AddRaw(&d, 11, L11, 4);
    AddRaw(&d, 254, L254, 2);
  }
  return d;
}

// whether the payload of a frame carries a block of the v4.0 part
static int HasV40(const struct frame* f)
{
  for (unsigned b = 0; b < f->numBlocks; ++b)
  {
    const unsigned l = f->blocks[b];
    if (l == 3 || (l >= 8 && l <= 11) || l == 254)
      return 1;
  }
  return 0;
}

static int SamePayload(const struct frame* a, const struct frame* b)
{
  return a->ok && b->ok && a->size == b->size && !memcmp(a->payload, b->payload, a->size);
}

// ---------------------------------------------------------------- the reason of a refusal
// Why a frame is refused, as dvbridge_prepare_transport() says it; NULL when the frame is made, "" when it is
// refused and no reason is given (the bridge before gave none)
static const char* Why(struct dvbridge_context* ctx, const struct md* d, struct dvbridge_geometry g)
{
  const char* why = NULL;
  struct dvbridge_candidate* c = dvbridge_prepare_why(ctx, d->m, d->size, 0, g, false, false, &why);
  const int made = c != NULL;
  dvbridge_candidate_destroy(c);
  return made ? NULL : why ? why : "";
}

static void Refused(const char* what, struct dvbridge_context* ctx, const struct md* d, struct dvbridge_geometry g,
                    const char* word)
{
  const char* why = Why(ctx, d, g);
  char line[512];
  snprintf(line, sizeof line, "%s: refused, and why: \"%s\"", what, why ? why : "(made)");
  Check(why && strstr(why, word) != NULL, line);
}

#ifdef DVBRIDGE_DV_L5_OF_PICTURE
// Read both the mask and the level 5 block on the wire. Do not add BYTES lines to the reference stream.
static int L5Matches(const struct dvbridge_candidate* c, unsigned height, int ignored)
{
  const struct frame f = Read(c);
  const unsigned expected[4] = {0, 0, height, height};
  struct dvbridge_reading r;
  return Full(&f) && f.hasL5 && !memcmp(f.l5, expected, sizeof(expected)) &&
         !memcmp(f.margins, expected, sizeof(expected)) && dvbridge_candidate_reading(c, &r) &&
         (r.l5_ignored != NULL) == ignored;
}

static void L5PendingTests(void)
{
  struct md d = NewMetadata();
  AddL1(&d, 62, 1000, 3000);
  AddL5(&d, 0, 0, 276, 276);
  struct dvbridge_context* ctx = dvbridge_create();
  dvbridge_set_cm40_video(ctx, 7, false, NULL);
  const struct dvbridge_geometry crop = {3840, 1608, 0, 276, 3840, 1608};
  const unsigned offsets[4] = {0, 0, 276, 276};

  // The measurement arrives after preparing a frame but before presenting it. It applies from the next frame.
  for (int on = 1; on >= 0; --on)
  {
    dvbridge_l5_of_picture(ctx, 7, !on);
    struct dvbridge_candidate* c = dvbridge_prepare(ctx, d.m, d.size, (1 - on) * 100000, crop, false);
    dvbridge_l5_of_picture(ctx, 7, on);
    int presented = L5Matches(c, on ? 276 : 552, 0) && dvbridge_commit(ctx, c);
    dvbridge_candidate_destroy(c);
    c = dvbridge_prepare(ctx, d.m, d.size, (1 - on) * 100000 + 40000, crop, false);
    Check(presented && L5Matches(c, on ? 552 : 276, 0),
          on ? "level 5: a late measurement adds the inner bars to the next frame"
             : "level 5: a late reversal restores all 1608 rows on the next frame");
    dvbridge_candidate_destroy(c);
  }

  for (int on = 1; on >= 0; --on)
  {
    dvbridge_ignore_l5(ctx, 7, offsets, on ? NULL : "picture across the bars");
    struct dvbridge_candidate* c = dvbridge_prepare(ctx, d.m, d.size, (3 - on) * 100000, RASTER, false);
    dvbridge_ignore_l5(ctx, 7, offsets, on ? "picture across the bars" : NULL);
    int presented = L5Matches(c, on ? 276 : 0, !on) && dvbridge_commit(ctx, c);
    dvbridge_candidate_destroy(c);
    c = dvbridge_prepare(ctx, d.m, d.size, (3 - on) * 100000 + 40000, RASTER, false);
    Check(presented && L5Matches(c, on ? 0 : 276, on),
          on ? "level 5: a late decision to ignore the offsets survives presentation"
             : "level 5: a late decision to take the offsets again survives presentation");
    dvbridge_candidate_destroy(c);
  }

  dvbridge_ignore_l5(ctx, 7, offsets, NULL);
  // A view inside the top bar has no active samples. This says nothing about later views of this video.
  const struct dvbridge_geometry bar = {3840, 2160, 0, 0, 3840, 2160, {0, 0, 3840, 240}};
  struct dvbridge_candidate* c = dvbridge_prepare(ctx, d.m, d.size, 400000, bar, false);
  int presented = L5Matches(c, 0, 1) && dvbridge_commit(ctx, c);
  dvbridge_candidate_destroy(c);
  c = dvbridge_prepare(ctx, d.m, d.size, 440000, RASTER, false);
  Check(presented && L5Matches(c, 276, 0), "level 5: restoring the full view restores its active area");
  dvbridge_candidate_destroy(c);
  dvbridge_destroy(ctx);
  Free(&d);
}
#endif

// ---------------------------------------------------------------- the form of the metadata (dvbridge_set_form())
// With a bridge that has it (DVBRIDGE_FORM): what a licensed core sends, read on the user's Amlogic player with Dolby's
// own core (its "reversed md_reg3" of the first frame of two captures, 24 November 2026), byte for
// byte from the RPUs of those frames (their "original md_buf") with the licensed form asked for; and each part of the
// form alone, against Hades' own. No BYTES line is printed here, so that the payloads of the sections above stay
// comparable with ref/meta/serializer-bytes.txt line by line.
#ifdef DVBRIDGE_FORM
// the fields of an extension block packed as an RPU has them: most significant bit first, zero bits to a whole byte
static unsigned PackFields(uint8_t* out, const unsigned* values, const unsigned* widths, unsigned n)
{
  unsigned bit = 0;
  memset(out, 0, 32);
  for (unsigned k = 0; k < n; ++k)
    for (unsigned b = widths[k]; b-- > 0; ++bit)
      if (values[k] >> b & 1)
        out[bit / 8] |= (uint8_t)(0x80 >> (bit % 8));
  return (bit + 7) / 8;
}

static void AddPacked(struct md* d, int level, const unsigned* values, const unsigned* widths, unsigned n)
{
  uint8_t raw[32];
  const unsigned length = PackFields(raw, values, widths, n);
  AddRaw(d, level, raw, length);
}

static void AddL2Values(struct md* d, const unsigned v[7])
{
  AVDOVIDmData* e = Add(d, 2);
  e->l2.target_max_pq = v[0];
  e->l2.trim_slope = v[1];
  e->l2.trim_offset = v[2];
  e->l2.trim_power = v[3];
  e->l2.trim_chroma_weight = v[4];
  e->l2.trim_saturation_gain = v[5];
  e->l2.ms_weight = (int16_t)v[6];
}

// the colour metadata of an RPU, its matrices in the units of the RPU (13, 28 and 14 fractional bits)
static void SetColour(struct md* d, const int ycc[9], const unsigned off[3], const int lms[9], int space, int min,
                      int max)
{
  AVDOVIColorMetadata* c = av_dovi_get_color(d->m);
  for (int i = 0; i < 9; ++i)
  {
    c->ycc_to_rgb_matrix[i] = (AVRational){ycc[i], 8192};
    c->rgb_to_lms_matrix[i] = (AVRational){lms[i], 16384};
  }
  for (int i = 0; i < 3; ++i)
    c->ycc_to_rgb_offset[i] = (AVRational){(int)off[i], 1 << 28};
  c->signal_color_space = space;
  c->source_min_pq = min;
  c->source_max_pq = max;
}

static int Hex(const char* hex, uint8_t* out)
{
  int n = 0;
  for (; hex[0] && hex[1]; hex += 2)
  {
    unsigned v;
    if (sscanf(hex, "%2x", &v) != 1)
      return -1;
    out[n++] = (uint8_t)v;
  }
  return n;
}

// the second frame of a stream (the first refreshes the scene; the captured frames do not) in a transport, read back
static struct frame Second(struct dvbridge_context* ctx, const struct md* d, struct dvbridge_geometry g, int source)
{
  struct dvbridge_candidate* c = dvbridge_prepare_transport(ctx, d->m, d->size, 0, g, false, source);
  if (c)
    dvbridge_commit(ctx, c);
  dvbridge_candidate_destroy(c);
  c = dvbridge_prepare_transport(ctx, d->m, d->size, 41708, g, false, source);
  struct frame f = Read(c);
  dvbridge_candidate_destroy(c);
  return f;
}

static void BlocksText(const struct frame* f, char* out, size_t size)
{
  size_t at = 0;
  out[0] = 0;
  for (unsigned i = 0; i < f->numBlocks && at < size; ++i)
    at += (size_t)snprintf(out + at, size - at, "%s%u", i ? " " : "", f->blocks[i]);
}

// the payload of a block of the level given (the nth of that level) in a frame read back; its length, or -1
static int BlockOf(const struct frame* f, unsigned level, unsigned nth, const uint8_t** at)
{
  unsigned pos = 71;
  for (unsigned b = 0; b < f->numBlocks && pos + 5 <= f->size; ++b)
  {
    const unsigned length = (unsigned)f->payload[pos] << 24 | f->payload[pos + 1] << 16 |
                            f->payload[pos + 2] << 8 | f->payload[pos + 3];
    if (f->payload[pos + 4] == level && !nth--)
    {
      *at = f->payload + pos + 5;
      return (int)length;
    }
    pos += 5 + length;
  }
  return -1;
}

// the RPU of the first frame of the profile 5 capture (cap-p5-20261124T162808Z.txt): content mapping v4.0
static struct md P5Rpu(void)
{
  static const int ycc[9] = {8192, 799, 1681, 8192, -933, 1091, 8192, 267, -5545};
  static const int lms[9] = {17081, -349, -349, -349, 17081, -349, -349, -349, 17081};
  static const unsigned off[3] = {0, 1u << 27, 1u << 27};
  static const unsigned l2a[7] = {0x821, 0x600, 0x803, 0x4bb, 0x800, 0x78f, 0x800};
  static const unsigned l2b[7] = {0xb23, 0x7c1, 0x82d, 0x77f, 0x800, 0x7f4, 0x800};
  static const unsigned l2c[7] = {0xc07, 0x800, 0x802, 0x801, 0x800, 0x800, 0x800};
  static const unsigned w12x2[2] = {12, 12}, l4[2] = {0x100, 0x180};
  static const unsigned w12x3[3] = {12, 12, 12}, l3[3] = {0x835, 0x800, 0x505};
  static const unsigned w8[7] = {8, 12, 12, 12, 12, 12, 12}, l8[7] = {1, 0x7ee, 0x87e, 0x800, 0x800, 0x78f, 0x800};
  static const uint8_t l9[1] = {0}, l254[2] = {0, 2}, l11[4] = {1, 0, 0, 0};
  struct md d = NewMetadata();
  SetColour(&d, ycc, off, lms, 2, 7, 3079);
  AddL1(&d, 0x00c, 0x6d3, 0xbb3);
  AddL2Values(&d, l2a);
  AddL2Values(&d, l2b);
  AddL2Values(&d, l2c);
  AddPacked(&d, 4, l4, w12x2, 2);
  AddL5(&d, 0, 0, 0, 0);
  Add(&d, 6); // level 6 (never sent)
  AddPacked(&d, 3, l3, w12x3, 3);
  AddPacked(&d, 8, l8, w8, 7);
  AddRaw(&d, 9, l9, 1);
  AddRaw(&d, 254, l254, 2);
  AddRaw(&d, 11, l11, 4);
  return d;
}

// the RPU of the first frame of Top Gun: Maverick (cap-maverick-20261124T164325Z.txt): profile 7, content mapping v2.9
static struct md MaverickRpu(void)
{
  static const int ycc[9] = {9574, 0, 13802, 9574, -1540, -5348, 9574, 17610, 0};
  static const int lms[9] = {7222, 8771, 390, 2654, 12430, 1300, 0, 422, 15962};
  static const unsigned off[3] = {1u << 24, 1u << 27, 1u << 27};
  static const unsigned l2[7] = {0x821, 0x70c, 0x82b, 0x723, 0x800, 0x714, 0x000};
  static const unsigned w12x2[2] = {12, 12}, l4[2] = {0x28a, 0x192};
  struct md d = NewMetadata();
  SetColour(&d, ycc, off, lms, 0, 7, 3079);
  AddL1(&d, 0x00c, 0x333, 0x83c);
  AddL2Values(&d, l2);
  AddPacked(&d, 4, l4, w12x2, 2);
  AddL5(&d, 0, 0, 0, 0);
  Add(&d, 6);
  return d;
}

static const unsigned LICENSED = DVBRIDGE_FORM_LEVEL_ORDER | DVBRIDGE_FORM_L254_ZERO | DVBRIDGE_FORM_L3_NEUTRAL;

static void Captured(const char* what, struct md (*rpu)(void), const char* want_hex)
{
  uint8_t want[512];
  const int n = Hex(want_hex, want);
  struct md d = rpu();
  struct dvbridge_context* ctx = dvbridge_create();
  dvbridge_set_form(ctx, DVBRIDGE_L5_NONE, LICENSED);
  const struct frame f = Second(ctx, &d, RASTER, 2);
  int first = -1;
  for (int i = 0; i < n && i < (int)f.size && first < 0; ++i)
    if (f.payload[i] != want[i])
      first = i;
  char blocks[160], line[512];
  BlocksText(&f, blocks, sizeof blocks);
  snprintf(line, sizeof line,
           "the licensed form, %s: the payload of %u bytes (blocks %s) byte for byte what the licensed core sent (%d "
           "bytes)%s",
           what, f.size, blocks, n, first < 0 && (int)f.size == n ? "" : ", it is not");
  Check(Full(&f) && (int)f.size == n && first < 0, line);
  if (first >= 0)
    printf("      first byte that differs: %d (0x%02x, want 0x%02x)\n", first, f.payload[first], want[first]);
  // Hades' own form of the same frame is another payload (the default does not change)
  struct dvbridge_context* own = dvbridge_create();
  const struct frame g = Second(own, &d, RASTER, 2);
  BlocksText(&g, blocks, sizeof blocks);
  snprintf(line, sizeof line, "the licensed form, %s: Hades' own form is another payload (blocks %s, a level 5 block)",
           what, blocks);
  Check(Full(&g) && (g.size != f.size || memcmp(g.payload, f.payload, f.size)) && g.hasL5, line);
  dvbridge_destroy(own);
  dvbridge_destroy(ctx);
  Free(&d);
}

#ifdef DVBRIDGE_L5_ZERO
// Read the packets from both transports. Only the eight offset bytes of a
// level 5 block may differ. The packet ID and CRC are checked by Read().
static int WholeAreaOnly(const struct dvbridge_candidate* normal, const struct dvbridge_candidate* whole,
                         int expectArea)
{
  struct frame reference = Read(normal);
  const struct frame sent = Read(whole);
  const uint8_t* block = NULL;
  unsigned offsets[4];
  if (!Full(&reference) || !Full(&sent) || reference.count != sent.count ||
      reference.hasL5 != expectArea || sent.hasL5 != expectArea ||
      memcmp(reference.margins, sent.margins, sizeof(sent.margins)) ||
      dvbridge_sent_blocks(whole, NULL, 0, offsets) != (int)sent.numBlocks)
    return 0;
  if (expectArea)
  {
    if (BlockOf(&reference, 5, 0, &block) != 8)
      return 0;
    for (int i = 0; i < 4; ++i)
      if (sent.l5[i] || offsets[i])
        return 0;
    memset(reference.payload + (block - reference.payload), 0, 8);
  }
  else if (offsets[0] != DVBRIDGE_SENT_NO_L5)
    return 0;
  return SamePayload(&reference, &sent);
}

static void WholeAreaTests(void)
{
  // A frame without level 5. The player adds a block only when it adds bars.
  // Keep that distinction through a restart, including on a 1080p output.
  struct md plain = NewMetadata();
  AddL1(&plain, 62, 1000, 3000);
  int placed = 1;
  for (int small = 0; small <= 1; ++small)
  {
    struct dvbridge_context* normal = dvbridge_create();
    struct dvbridge_context* whole = dvbridge_create();
    dvbridge_set_form(whole, DVBRIDGE_L5_ZERO, 0);
    dvbridge_reset(whole);
    const int w = small ? 1920 : 3840, h = small ? 1080 : 2160;
    placed &= dvbridge_set_raster(normal, w, h) && dvbridge_set_raster(whole, w, h);
    for (int bars = 0; bars <= 1; ++bars)
    {
      const int y = bars * (small ? 140 : 280);
      const struct dvbridge_geometry g = {3840, bars ? 1600 : 2160, 0, y, w, h - 2 * y};
      struct dvbridge_candidate* a = dvbridge_prepare(normal, plain.m, plain.size, 0, g, false);
      struct dvbridge_candidate* b = dvbridge_prepare(whole, plain.m, plain.size, 0, g, false);
      const struct frame before = Read(a);
      placed &= WholeAreaOnly(a, b, bars) && (!bars || (before.l5[2] == (unsigned)y &&
                                                       before.l5[3] == (unsigned)y));
      dvbridge_candidate_destroy(a);
      dvbridge_candidate_destroy(b);
    }
    dvbridge_destroy(normal);
    dvbridge_destroy(whole);
  }
  Free(&plain);
  Check(placed, "full frame: keep a missing level 5 absent, signal zero offsets for bars added by the player");

  // Use changing margins and an overlay with three representations of the picture.
  // The level 5 values fit both rasters and the other levels span multiple packets.
  struct md d = NewMetadata();
  static const int ycc[9] = {8192, 0, 0, 0, 8192, 0, 0, 0, 8192};
  static const unsigned off[3] = {0, 1u << 27, 1u << 27};
  static const int lms[9] = {16384, 0, 0, 0, 16384, 0, 0, 0, 16384};
  SetColour(&d, ycc, off, lms, 2, 62, 3696);
  AddL1(&d, 62, 1000, 3000);
  AddL2(&d, 3079);
  AddL5(&d, 12, 16, 276, 278);
  Add(&d, 6);
  AddL8(&d, 1, 25);
  AddRaw(&d, 11, L11, 4);
  AddRaw(&d, 254, L254, 2);
  static const unsigned levels[] = {1, 2, 5, 8, 11, 254};
  int expanded = 1;
  int precise = 1;
  for (int source = 0; source <= 2; ++source)
    for (int small = 0; small <= 1; ++small)
    {
      const int w = small ? 1920 : 3840, h = small ? 1080 : 2160;
      const struct dvbridge_geometry g = {3840, 2160, 0, 0, w, h};
      struct dvbridge_context* normal = dvbridge_create();
      struct dvbridge_context* whole = dvbridge_create();
      dvbridge_set_form(whole, DVBRIDGE_L5_ZERO, 0);
      precise &= dvbridge_set_raster(normal, w, h) && dvbridge_set_raster(whole, w, h);
      unsigned last = 0;
      for (int i = 0; i < 4; ++i)
      {
        const double pts = 40000.0 * (i > 1 ? i - 1 : i);
        av_dovi_get_ext(d.m, 2)->l5.top_offset = i == 3 ? 240 : 276;
        struct dvbridge_candidate* a = dvbridge_prepare_transport(normal, d.m, d.size, pts, g, false, source);
        struct dvbridge_candidate* b = dvbridge_prepare_transport(whole, d.m, d.size, pts, g, false, source);
        if (i == 2)
        {
          const unsigned reach[4] = {0, 0, 12, 0};
          precise &= dvbridge_candidate_cover_reach(a, 4, reach, NULL) &&
                     dvbridge_candidate_cover_reach(b, 4, reach, NULL);
        }
        const struct frame sent = Read(b);
        const struct frame automatic = Read(a);
        if (i <= 2)
          expanded &= dvbridge_l5_expanded(a, automatic.l5) == (i == 2) &&
                      !dvbridge_l5_expanded(b, sent.l5);
        precise &= WholeAreaOnly(a, b, 1) && sent.count > 1 && sent.numBlocks == 6 &&
                   !memcmp(sent.blocks, levels, sizeof(levels)) && (i < 2 || sent.id == last) &&
                   dvbridge_commit(normal, a) && dvbridge_commit(whole, b);
        last = sent.id;
        dvbridge_candidate_destroy(a);
        dvbridge_candidate_destroy(b);
      }
      dvbridge_destroy(normal);
      dvbridge_destroy(whole);
    }
  Free(&d);
  Check(expanded, "L5 reading: only a drawn edge expands the area at 1080p and 2160p, never fixed offsets");
  Check(precise, "full frame: only level 5 offsets change, stable through a pause, an overlay and changing bars");
}
#endif

static void FormTests(void)
{
  // 1. the two captures, byte for byte (the header of the IPT tunnel, the blocks, their order and values)
  Captured("profile 5, content mapping v4.0 (level 5 and 6 left out, level 254 0000, the blocks by level)", P5Rpu,
           "00002002031f06912002fc5b04432002010bea5700000000080000000800000042b8fea4fea4fea442b8fea4fea4fea442b8"
           "ffff00000000000000000c02010100070c07002a0a0000000601000c0bb306d30000000e0208210600080304bb0800078f0800"
           "0000000e020b2307c1082d077f080007f408000000000e020c070800080208010800080008000000000603083508000505000000"
           "0404010001800000000d080107ee087e08000800078f0800000000010900000000040b0100000000000002fe0000");
  Captured("Top Gun: Maverick, profile 7, content mapping v2.9 (a neutral level 3 added, no level 5)", MaverickRpu,
           "00002002031f06912002fc5b04432002010bea5700000000080000000800000042b8fea4fea4fea442b8fea4fea4fea442b8"
           "ffff00000000000000000c02010100070c07002a040000000601000c083c03330000000e020821070c082b072308000714000000"
           "000006030800080008000000000404028a0192");

  char line[512], blocks[160];
  // 2. each part alone; Hades' own first
  struct md p5 = P5Rpu();
  struct dvbridge_context* ctx = dvbridge_create();
  struct frame own = Second(ctx, &p5, RASTER, 1);
  BlocksText(&own, blocks, sizeof blocks);
  const uint8_t* b254 = NULL;
  const int n254 = BlockOf(&own, 254, 0, &b254);
  snprintf(line, sizeof line, "Hades' own form: the blocks in the order of their rank, the v2.9 part first (%s; want 1 2 2 2 4 5 3 8 9 11 254), "
           "level 254 as the RPU has it (0002)", blocks);
  Check(Full(&own) && !strcmp(blocks, "1 2 2 2 4 5 3 8 9 11 254") && n254 == 2 && b254[0] == 0 && b254[1] == 2, line);
  dvbridge_destroy(ctx);

  ctx = dvbridge_create();
  dvbridge_set_form(ctx, DVBRIDGE_L5_PLACED, DVBRIDGE_FORM_LEVEL_ORDER);
  struct frame ordered = Second(ctx, &p5, RASTER, 1);
  struct dvbridge_candidate* c = dvbridge_prepare_transport(ctx, p5.m, p5.size, 83416, RASTER, false, 1);
  struct dvbridge_reading r;
  memset(&r, 0, sizeof r);
  const int read = c && dvbridge_candidate_reading(c, &r);
  uint8_t sent[40];
  unsigned area[4];
  const int count = dvbridge_sent_blocks(c, sent, 40, area);
  dvbridge_candidate_destroy(c);
  BlocksText(&ordered, blocks, sizeof blocks);
  // the same blocks, each with the same bytes, in another order
  int same = Full(&ordered) && ordered.size == own.size && ordered.numBlocks == own.numBlocks;
  for (unsigned level = 0; level < 256 && same; ++level)
    for (unsigned k = 0; k < 8; ++k)
    {
      const uint8_t *a = NULL, *b = NULL;
      const int la = BlockOf(&own, level, k, &a), lb = BlockOf(&ordered, level, k, &b);
      same &= la == lb && (la < 0 || !memcmp(a, b, (size_t)la));
    }
  snprintf(line, sizeof line, "the blocks in the order of their level: %s (want 1 2 2 2 3 4 5 8 9 11 254), each block "
           "byte for byte Hades' own; the reading says so (%d), the player information reads %d blocks back", blocks,
           r.level_order, count);
  Check(same && !strcmp(blocks, "1 2 2 2 3 4 5 8 9 11 254") && read && r.level_order && count == 11 &&
            sent[4] == 3 && sent[10] == 254,
        line);
  dvbridge_destroy(ctx);

  ctx = dvbridge_create();
  dvbridge_set_form(ctx, DVBRIDGE_L5_PLACED, DVBRIDGE_FORM_L254_ZERO);
  struct frame zero = Second(ctx, &p5, RASTER, 1);
  b254 = NULL;
  const int z254 = BlockOf(&zero, 254, 0, &b254);
  BlocksText(&zero, blocks, sizeof blocks);
  snprintf(line, sizeof line, "level 254 with version 0: %02x%02x (want 0000), the rest as Hades' own (%s)",
           z254 == 2 ? b254[0] : 0xff, z254 == 2 ? b254[1] : 0xff, blocks);
  Check(Full(&zero) && z254 == 2 && b254[0] == 0 && b254[1] == 0 && zero.size == own.size &&
            !memcmp(zero.payload, own.payload, (size_t)(b254 - zero.payload)),
        line);
  // ... and in the default v4.0 part, where it is added
  struct md m29 = MaverickRpu();
  dvbridge_set_cm40_default(ctx, true);
  struct frame added = Second(ctx, &m29, RASTER, 1);
  b254 = NULL;
  const int a254 = BlockOf(&added, 254, 0, &b254);
  snprintf(line, sizeof line, "level 254 with version 0 in the default v4.0 part: %02x%02x (want 0000)",
           a254 == 2 ? b254[0] : 0xff, a254 == 2 ? b254[1] : 0xff);
  Check(Full(&added) && a254 == 2 && b254[0] == 0 && b254[1] == 0, line);
  dvbridge_destroy(ctx);

  // 3. the neutral level 3: content mapping v2.9 only, a display that reads v4.0 only, one level 3 only
  ctx = dvbridge_create();
  dvbridge_set_form(ctx, DVBRIDGE_L5_PLACED, DVBRIDGE_FORM_L3_NEUTRAL);
  struct frame n29 = Second(ctx, &m29, RASTER, 1);
  const uint8_t* b3 = NULL;
  const int l3 = BlockOf(&n29, 3, 0, &b3);
  static const uint8_t neutral[6] = {0x08, 0x00, 0x08, 0x00, 0x08, 0x00};
  BlocksText(&n29, blocks, sizeof blocks);
  struct frame n40 = Second(ctx, &p5, RASTER, 1);
  const uint8_t* b3b = NULL;
  const int second3 = BlockOf(&n40, 3, 1, &b3b);
  dvbridge_set_display_management(ctx, 2);
  struct frame dm2 = Second(ctx, &m29, RASTER, 1);
  dvbridge_set_display_management(ctx, 4);
  dvbridge_set_cm40_default(ctx, true);
  struct frame withdef = Second(ctx, &m29, RASTER, 1);
  const uint8_t* b3c = NULL;
  const int twice = BlockOf(&withdef, 3, 1, &b3c);
  snprintf(line, sizeof line, "a neutral level 3: added to content mapping v2.9 (%s, level 3 %s), not to v4.0 (a "
           "second level 3: %s), not for display management 2 (%s), not twice with the default v4.0 part (%s)",
           blocks, l3 == 6 && !memcmp(b3, neutral, 6) ? "0800 0800 0800" : "wrong",
           second3 >= 0 ? "yes" : "no", BlockOf(&dm2, 3, 0, &b3b) >= 0 ? "added" : "none",
           twice >= 0 ? "twice" : "once");
  Check(Full(&n29) && l3 == 6 && !memcmp(b3, neutral, 6) && Full(&n40) && second3 < 0 && n40.size == own.size &&
            Full(&dm2) && BlockOf(&dm2, 3, 0, &b3b) < 0 && Full(&withdef) && twice < 0,
        line);
  dvbridge_destroy(ctx);
  Free(&m29);

  // 4. the level 5 block: the four forms, with bars inside the picture, drawn over, and bars of the player around a
  // picture whose RPU has a level 5 block of zeros, or none
  struct md bars = NewMetadata();
  AddL1(&bars, 62, 1000, 3000);
  AddL5(&bars, 0, 0, 276, 276);
  struct md zeros = NewMetadata();
  AddL1(&zeros, 62, 1000, 3000);
  AddL5(&zeros, 0, 0, 0, 0);
  struct md none = NewMetadata();
  AddL1(&none, 62, 1000, 3000);
  const struct dvbridge_geometry SCOPE = {3840, 1600, 0, 280, 3840, 1600};
  static const char* names[4] = {"Hades' own", "as in the video", "not sent", "Hades' own, none made"};
  static const int forms[4] = {DVBRIDGE_L5_PLACED, DVBRIDGE_L5_AS_GIVEN, DVBRIDGE_L5_NONE, DVBRIDGE_L5_UNMADE};
  // what each form sends (-1: no block) for: bars, bars drawn over (every edge), a 3840x1600 picture placed at row 280
  // with a level 5 block of zeros, and the same without a level 5 block
  static const int want[4][4][4] = {
      {{0, 0, 276, 276}, {0, 0, 0, 0}, {0, 0, 280, 280}, {0, 0, 280, 280}},
      {{0, 0, 276, 276}, {0, 0, 276, 276}, {0, 0, 0, 0}, {-1, -1, -1, -1}},
      {{-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}},
      {{0, 0, 276, 276}, {0, 0, 0, 0}, {0, 0, 280, 280}, {-1, -1, -1, -1}},
  };
  static const unsigned margins[4][4] = {{0, 0, 276, 276}, {0, 0, 276, 276}, {0, 0, 280, 280}, {0, 0, 280, 280}};
  for (int k = 0; k < 4; ++k)
  {
    ctx = dvbridge_create();
    dvbridge_set_form(ctx, forms[k], 0);
    dvbridge_reset(ctx); // (kept through a reset: the user's)
    int ok = 1;
    char got[256];
    size_t at = 0;
    for (int s = 0; s < 4; ++s)
    {
      const struct md* d = s == 3 ? &none : s == 2 ? &zeros : &bars;
      const struct dvbridge_geometry g = s >= 2 ? SCOPE : RASTER;
      struct dvbridge_candidate* cand = dvbridge_prepare_transport(ctx, d->m, d->size, 0, g, false, 0);
      if (cand && s == 1)
        ok &= dvbridge_candidate_cover(cand, 15);
      const struct frame f = Read(cand);
      unsigned sentl5[4] = {0};
      const int blocksBack = dvbridge_sent_blocks(cand, NULL, 0, sentl5);
      dvbridge_candidate_destroy(cand);
      const int has = want[k][s][0] >= 0;
      ok &= Full(&f) && f.hasL5 == has && blocksBack >= 0 && !memcmp(f.margins, margins[s], 16);
      for (int j = 0; j < 4 && has; ++j)
        ok &= f.l5[j] == (unsigned)want[k][s][j] && sentl5[j] == (unsigned)want[k][s][j];
      ok &= has || sentl5[0] == DVBRIDGE_SENT_NO_L5;
      at += (size_t)snprintf(got + at, sizeof got - at, "%s%s", s ? "; " : "",
                             f.hasL5 ? "" : "none");
      if (f.hasL5)
        at += (size_t)snprintf(got + at, sizeof got - at, "%u %u %u %u", f.l5[0], f.l5[1], f.l5[2], f.l5[3]);
    }
    snprintf(line, sizeof line, "level 5, %s: bars of 276 / drawn over / scope with a block of zeros / without: %s; the "
             "blanking margins the film's in each", names[k], got);
    Check(ok, line);
    dvbridge_destroy(ctx);
  }
  Free(&bars);
  Free(&zeros);
  Free(&none);
  Free(&p5);
}
#endif

#ifdef DVBRIDGE_FORM
// Every form of the level 5 block on the same frames: with offsets of the film, of zeros, of 2.40:1 in a frame of an odd
// placement, and with none; drawn whole, placed, on a raster of 1920x1080 and through a view; with things drawn over the
// bars, and drawn again (a pause); in the converted and the source transports. A line "FORMS <n> ..." for each, which
// the runner compares with those of the bridge before 3.1 (ref/meta/form-bytes.txt): a form added changes no other.
// bars: measured bars given to the context besides (dvbridge_set_measured_area()), which no form of before reads.
#define FORM_FRAMES 768
struct sent_frame
{
  unsigned size, id;
  uint8_t payload[512];
};
static struct md FormFilm(void) // (a film that the source transport carries as it is)
{
  static const int ycc[9] = {8192, 0, 0, 0, 8192, 0, 0, 0, 8192}, lms[9] = {16384, 0, 0, 0, 16384, 0, 0, 0, 16384};
  static const unsigned off[3] = {0, 1u << 27, 1u << 27};
  struct md d = NewMetadata();
  SetColour(&d, ycc, off, lms, 2, 62, 3696);
  AddL1(&d, 62, 1000, 3000);
  AddL2(&d, 3079);
  return d;
}
static int FormSweep(int form, const unsigned* bars, struct sent_frame* out)
{
  static const int offsets[4][4] = {{0, 0, 276, 276}, {0, 0, 0, 0}, {12, 16, 276, 278}, {-1, 0, 0, 0}};
  struct dvbridge_geometry g[4] = {{3840, 2160, 0, 0, 3840, 2160}, {3840, 1600, 0, 280, 3840, 1600},
                                   {1920, 1080, 480, 270, 2880, 1620}, {3840, 2160, 0, 0, 3840, 2160}};
  g[3].view[0] = 480;
  g[3].view[1] = 270;
  g[3].view[2] = 3360;
  g[3].view[3] = 1890;
  int n = 0;
  for (int small = 0; small < 2; ++small)
    for (int k = 0; k < 4; ++k)
      for (int s = 0; s < 4; ++s)
      {
        struct md d = FormFilm();
        if (offsets[k][0] >= 0)
          AddL5(&d, offsets[k][0], offsets[k][1], offsets[k][2], offsets[k][3]);
        AddRaw(&d, 11, L11, 4);
        AddRaw(&d, 254, L254, 2);
        struct dvbridge_context* ctx = dvbridge_create();
        dvbridge_set_form(ctx, form, 0);
        struct dvbridge_geometry at = g[s];
        if (small)
        {
          dvbridge_set_raster(ctx, 1920, 1080);
          at.x /= 2, at.y /= 2, at.width /= 2, at.height /= 2;
        }
#ifdef DVBRIDGE_MEASURED_AREA
        dvbridge_set_measured_area(ctx, bars);
#endif
        // two pictures, the second drawn over, drawn again, a third with the source transport, and one more
        for (int i = 0; i < 6; ++i)
        {
          struct dvbridge_candidate* c =
              dvbridge_prepare_transport(ctx, d.m, d.size, 40000.0 * (i > 2 ? i - 1 : i), at, false, i >= 4 ? 1 : 0);
          const unsigned reach[4] = {0, 0, 40, 90};
          if (c && (i == 1 || i == 2))
            dvbridge_candidate_cover_reach(c, 4u | 8u | DVBRIDGE_DV_COVER_MEASURED, reach, NULL);
          const struct frame f = Read(c);
          if (c)
            dvbridge_commit(ctx, c);
          dvbridge_candidate_destroy(c);
          if (n < FORM_FRAMES)
          {
            out[n].size = Full(&f) && f.size <= sizeof out[n].payload ? f.size : 0;
            out[n].id = f.id;
            memcpy(out[n].payload, f.payload, out[n].size);
          }
          ++n;
        }
        dvbridge_destroy(ctx);
        Free(&d);
      }
  (void)bars;
  return n;
}

static int SameSweep(const struct sent_frame* a, const struct sent_frame* b, int n, int (*which)(int))
{
  int same = 0;
  for (int i = 0; i < n; ++i)
    if (!which || which(i))
      same += a[i].size && a[i].size == b[i].size && a[i].id == b[i].id && !memcmp(a[i].payload, b[i].payload, a[i].size);
  return same;
}
static int HasL5(int i) { return i / 24 % 4 != 3; }

static void FormBytes(void)
{
  static struct sent_frame a[FORM_FRAMES], b[FORM_FRAMES];
  static const char* const names[5] = {"Hades' own", "as in the video", "not sent", "none made", "zero margins"};
  static const unsigned bars[4] = {0, 0, 276, 276};
  char line[300];
  int line_n = 0;
  for (int form = DVBRIDGE_L5_PLACED; form <= DVBRIDGE_L5_ZERO; ++form)
  {
    const int n = FormSweep(form, NULL, a);
    for (int i = 0; i < n; ++i)
      printf("FORMS %d form %d size %u id %u crc %08x\n", ++line_n, form, a[i].size, a[i].id,
             a[i].size ? dvbridge_dv_crc(a[i].payload, a[i].size) : 0);
    const int m = FormSweep(form, bars, b);
    snprintf(line, sizeof line, "level 5, %s: %d of %d frames are the same bytes with measured bars given to it", names[form],
             SameSweep(a, b, n, NULL), n);
    Check(n == 192 && m == n && SameSweep(a, b, n, NULL) == n, line);
  }
}
#endif

#ifdef DVBRIDGE_MEASURED_AREA
// 18. A film without a level 5 block that is sent the bars measured in its picture (DVBRIDGE_L5_MEASURED,
// dvbridge_set_measured_area()). No BYTES line.
static struct frame Measured(struct dvbridge_context* ctx, const struct md* d, double pts, struct dvbridge_geometry g,
                             const unsigned bars[4], unsigned cover, const unsigned reach[4], int source,
                             unsigned area[4], bool* drawn, struct dvbridge_reading* r)
{
  dvbridge_set_measured_area(ctx, bars);
  struct dvbridge_candidate* c = dvbridge_prepare_transport(ctx, d->m, d->size, pts, g, false, source);
  if (c && cover)
    dvbridge_candidate_cover_reach(c, cover, reach, NULL);
  const struct frame f = Read(c);
  memset(r, 0, sizeof *r);
  memset(area, 0, 4 * sizeof *area);
  if (c)
  {
    dvbridge_candidate_reading(c, r);
    dvbridge_sent_area(c, area);
    unsigned sent[4];
    *drawn = dvbridge_sent_blocks(c, NULL, 0, sent) > 0 && dvbridge_l5_expanded(c, sent);
    dvbridge_commit(ctx, c);
  }
  dvbridge_candidate_destroy(c);
  return f;
}
static int L5Is(const struct frame* f, unsigned l, unsigned r, unsigned t, unsigned b)
{
  return Full(f) && f->hasL5 && f->l5[0] == l && f->l5[1] == r && f->l5[2] == t && f->l5[3] == b;
}
static int MarginsAre(const struct frame* f, unsigned l, unsigned r, unsigned t, unsigned b)
{
  return f->margins[0] == l && f->margins[1] == r && f->margins[2] == t && f->margins[3] == b;
}

static void MeasuredAreaTests(void)
{
  char line[400];
  static const unsigned BARS[4] = {0, 0, 276, 276}, NONE[4] = {0};
  static struct sent_frame placed[FORM_FRAMES], own[FORM_FRAMES];

  // the frames that have a level 5 block: byte for byte as with Hades' own form, whatever is measured; without the
  // measurement given (Hades' own metadata, 3D), every frame so
  int n = FormSweep(DVBRIDGE_L5_PLACED, NULL, placed);
  FormSweep(DVBRIDGE_L5_MEASURED, BARS, own);
  snprintf(line, sizeof line, "level 5 measured: %d of 144 frames that have a level 5 block are the bytes of Hades' own form",
           SameSweep(placed, own, n, HasL5));
  Check(SameSweep(placed, own, n, HasL5) == 144, line);
  FormSweep(DVBRIDGE_L5_MEASURED, NULL, own);
  snprintf(line, sizeof line, "level 5 measured, nothing given: %d of %d frames are the bytes of Hades' own form",
           SameSweep(placed, own, n, NULL), n);
  Check(SameSweep(placed, own, n, NULL) == n, line);

  struct md d = FormFilm();
  struct dvbridge_context* ctx = dvbridge_create();
  dvbridge_set_form(ctx, DVBRIDGE_L5_MEASURED, 0);
  dvbridge_reset(ctx);
  unsigned area[4];
  bool drawn = false;
  struct dvbridge_reading r;
  struct frame f = Measured(ctx, &d, 0, RASTER, NONE, 0, NULL, 0, area, &drawn, &r);
  const unsigned blocks = f.numBlocks;
  Check(L5Is(&f, 0, 0, 0, 0) && MarginsAre(&f, 0, 0, 0, 0) && r.l5_measured && !r.l5_none && !r.l5_left_out,
        "level 5 measured, no bars yet: a block that says the whole picture");
  f = Measured(ctx, &d, 40000, RASTER, BARS, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 276, 276) && r.l5_measured && f.numBlocks == blocks, "level 5 measured: the bars of the picture");
  Check(MarginsAre(&f, 0, 0, 0, 0) && area[2] == 276 && area[3] == 276 && !drawn,
        "... and nothing is painted black for them: the blanking margins are those of the place");
  const unsigned id = f.id;

  // drawn over: the edge goes out as far as it reaches, as with the area of a film, and comes back
  const unsigned reach[4] = {0, 0, 0, 80};
  f = Measured(ctx, &d, 80000, RASTER, BARS, 8u | DVBRIDGE_DV_COVER_MEASURED, reach, 0, area, &drawn, &r);
  Check(Full(&f) && f.hasL5 && f.l5[2] == 276 && f.l5[3] < 276 - 80 && f.l5[3] >= 276 - 80 - DVBRIDGE_DV_REACH_STEP && drawn &&
            area[3] == 276 && f.id != id,
        "... drawn over at the bottom: that edge alone goes out, as far as it is drawn");
  unsigned back = 0;
  for (int i = 0; i < 400; ++i)
  {
    f = Measured(ctx, &d, 120000 + 40000.0 * i, RASTER, BARS, 0, NULL, 0, area, &drawn, &r);
    back = f.l5[3];
  }
  Check(back == 276 && !drawn, "... and is back with nothing over it");

  // the same picture again: the same packets and id; other bars: another id
  struct frame again = Measured(ctx, &d, 120000 + 40000.0 * 399, RASTER, BARS, 0, NULL, 0, area, &drawn, &r);
  Check(SamePayload(&f, &again) && again.id == f.id, "... the picture drawn again (a pause) is the same frame");
  static const unsigned LOWER[4] = {0, 0, 68, 68};
  f = Measured(ctx, &d, 120000 + 40000.0 * 400, RASTER, LOWER, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 68, 68) && f.id != again.id, "... other bars are another area, with an id of its own");
  dvbridge_reset(ctx);

  // where the picture is placed: smaller than the raster, HD, through a view, on a 1920x1080 output, source transport
  const struct dvbridge_geometry SCOPE = {3840, 1600, 0, 280, 3840, 1600}, HD = {1920, 1080, 0, 0, 3840, 2160},
                                 PART = {3840, 2160, 480, 270, 2880, 1620};
  f = Measured(ctx, &d, 0, SCOPE, NONE, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 280, 280) && MarginsAre(&f, 0, 0, 280, 280) && r.l5_measured,
        "a picture without bars of its own, placed in the raster: its place");
  static const unsigned HALF[4] = {0, 0, 138, 138}, SIDES[4] = {480, 480, 0, 0};
  f = Measured(ctx, &d, 40000, HD, HALF, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 276, 276), "bars of a 1920x1080 picture: in rows of the raster");
  f = Measured(ctx, &d, 80000, PART, BARS, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 480, 480, 270 + 207, 270 + 207) && MarginsAre(&f, 480, 480, 270, 270),
        "bars of a picture drawn smaller: at its place, and only the place is painted black");
  f = Measured(ctx, &d, 120000, RASTER, SIDES, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 480, 480, 0, 0), "bars at the sides");
  struct dvbridge_geometry zoom = RASTER;
  zoom.view[1] = 276;
  zoom.view[2] = 3840;
  zoom.view[3] = 1884;
  f = Measured(ctx, &d, 160000, zoom, BARS, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 0, 0) && MarginsAre(&f, 0, 0, 0, 0), "a view that leaves the bars out: the whole raster");
  zoom.view[1] = 138;
  zoom.view[3] = 2022;
  f = Measured(ctx, &d, 200000, zoom, BARS, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 158, 158), "... that shows a half of them: that half");
  static const unsigned ALL[4] = {0, 0, 1080, 1080};
  f = Measured(ctx, &d, 240000, RASTER, ALL, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 0, 0) && r.l5_measured, "bars that leave no picture: the whole of it, and the frame is sent");
  f = Measured(ctx, &d, 280000, RASTER, BARS, 0, NULL, 1, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 276, 276), "in the source transport too");
  dvbridge_set_raster(ctx, 1920, 1080);
  const struct dvbridge_geometry FHD = {3840, 2160, 0, 0, 1920, 1080};
  f = Measured(ctx, &d, 320000, FHD, BARS, 0, NULL, 0, area, &drawn, &r);
  Check(L5Is(&f, 0, 0, 138, 138) && !drawn, "on an output of 1920x1080: in its own rows");
  dvbridge_destroy(ctx);
  Free(&d);
}
#endif

#ifdef DVBRIDGE_OWN_METADATA
// 15. Hades' own metadata (dvbridge_set_own_metadata(): HDR10+ sent as Dolby Vision, HDR10 or HLG measured): the
// maximum of the level 1 block sent at most at the source display's (source_max_PQ), not below 2081, the average
// below it; an RPU of the video as it is. No BYTES line.
static int SentL1(struct dvbridge_context* ctx, const struct md* d, unsigned l1[3], struct dvbridge_reading* r,
                  uint32_t* crc)
{
  struct dvbridge_candidate* c = dvbridge_prepare(ctx, d->m, d->size, 0.0, RASTER, false);
  const struct frame f = Read(c);
  const uint8_t* at = NULL;
  int ok = Full(&f) && BlockOf(&f, 1, 0, &at) == 6 && dvbridge_candidate_reading(c, r);
  if (ok)
    for (int k = 0; k < 3; ++k)
      l1[k] = (unsigned)at[2 * k] << 8 | at[2 * k + 1];
  // Read the actual bytes independently above, including capped and corrected scenes.
  int reported[3] = {-1, -1, -1};
  unsigned area[4];
  ok = ok && dvbridge_sent_detail(c, NULL, 0, area, reported) == (int)f.numBlocks &&
       reported[0] == (int)l1[0] && reported[1] == (int)l1[2] && reported[2] == (int)l1[1];
  *crc = ok ? dvbridge_dv_crc(f.payload, f.size) : 0;
  ok = ok && dvbridge_commit(ctx, c);
  dvbridge_candidate_destroy(c);
  return ok;
}

static void OwnMetadataTests(void)
{
  static const struct
  {
    int own, source_max, min, avg, max;
    unsigned want[3], capped[2]; // want: the level 1 block sent, min, max, avg (its order)
    const char* what;
  } cases[] = {
      {1, 3696, 0, 3000, 3900, {0, 3696, 3000}, {3900, 3696},
       "Hades' own metadata, a scene above the source display: its maximum sent at the source display's"},
      {1, 3696, 0, 3800, 3900, {0, 3696, 3695}, {3900, 3696}, "... and an average above it: sent just below it"},
      {1, 3079, 0, 2247, 3083, {0, 3079, 2247}, {3083, 3079},
       "... end credits at 1010 cd/m2 on a master of 1000 (3083 on 3079)"},
      {1, 3696, 0, 1000, 3000, {0, 3000, 1000}, {0, 0}, "... a scene within the source display: as it is"},
      {1, 3696, 0, 1000, 3696, {0, 3696, 1000}, {0, 0}, "... a scene at the source display: as it is"},
      {1, 2000, 0, 1000, 2500, {0, 2081, 1000}, {2500, 2081},
       "... a source display under 2081: the maximum sent at 2081, the lowest that dovi_tool makes"},
      {0, 3696, 0, 3000, 3900, {0, 3900, 3000}, {0, 0}, "an RPU of the video, above the source display: as it is"},
  };
  char line[512];
  for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i)
  {
    struct dvbridge_context* ctx = dvbridge_create();
    dvbridge_set_own_metadata(ctx, cases[i].own);
    struct md d = NewMetadata();
    av_dovi_get_color(d.m)->source_max_pq = cases[i].source_max;
    AddL1(&d, cases[i].min, cases[i].avg, cases[i].max);
    unsigned l1[3] = {0};
    struct dvbridge_reading r;
    uint32_t crc;
    const int ok = SentL1(ctx, &d, l1, &r, &crc);
    snprintf(line, sizeof line, "%s: level 1 sent %u %u %u (want %u %u %u), reading %u %u (want %u %u)",
             cases[i].what, l1[0], l1[1], l1[2], cases[i].want[0], cases[i].want[1], cases[i].want[2],
             r.l1_capped[0], r.l1_capped[1], cases[i].capped[0], cases[i].capped[1]);
    Check(ok && !memcmp(l1, cases[i].want, sizeof l1) && r.l1_capped[0] == cases[i].capped[0] &&
              r.l1_capped[1] == cases[i].capped[1],
          line);
    // the metadata of the frame are not changed: Low-Latency, where Hades maps the picture, reads them
    const AVDOVIDmData* e = av_dovi_get_ext(d.m, 0);
    snprintf(line, sizeof line, "%s: the level 1 block of the metadata stays %d %d %d", cases[i].what, cases[i].min,
             cases[i].avg, cases[i].max);
    Check(e->l1.min_pq == cases[i].min && e->l1.avg_pq == cases[i].avg && e->l1.max_pq == cases[i].max, line);
    if (!cases[i].capped[0] && cases[i].own)
    {
      // the payload of a frame that is not lowered is that of the same frame as an RPU of the video, byte for byte
      struct dvbridge_context* rpu = dvbridge_create();
      unsigned l1b[3];
      struct dvbridge_reading rb;
      uint32_t crcb;
      const int okb = SentL1(rpu, &d, l1b, &rb, &crcb);
      snprintf(line, sizeof line, "%s: the payload is that of the same frame as an RPU of the video (%08x, %08x)",
               cases[i].what, (unsigned)crc, (unsigned)crcb);
      Check(ok && okb && crc == crcb, line);
      dvbridge_destroy(rpu);
    }
    if (i == 0)
    {
      // kept through a reset (a new stream) and from frame to frame: it is the context's, set for each frame
      dvbridge_reset(ctx);
      const int again = SentL1(ctx, &d, l1, &r, &crc);
      Check(again && l1[1] == 3696, "Hades' own metadata: still so after a reset and a committed frame");
      dvbridge_set_own_metadata(ctx, false);
      const int off = SentL1(ctx, &d, l1, &r, &crc);
      Check(off && l1[1] == 3900 && !r.l1_capped[0],
            "Hades' own metadata: a frame set as an RPU of the video after them goes as it is");
    }
    Free(&d);
    dvbridge_destroy(ctx);
  }
}
#endif

#ifdef DVBRIDGE_DV_COVER_GUESS
// 14. (issue #40) a frame of the scope picture (bars of 280 at the top and the bottom) prepared at pts, its level 5
// block taken out to cover (0: nothing drawn), committed; its level 5 offsets read back (top, bottom); no BYTES line
static int Covered14(struct dvbridge_context* ctx, const struct md* d, double pts, unsigned cover, unsigned tb[2])
{
  const struct dvbridge_geometry scope = {3840, 1600, 0, 280, 3840, 1600};
  struct dvbridge_candidate* c = dvbridge_prepare(ctx, d->m, d->size, pts, scope, false);
  int ok = c && (!cover || dvbridge_candidate_cover(c, cover));
  const struct frame f = Read(c);
  ok = ok && Full(&f) && f.hasL5 && dvbridge_commit(ctx, c);
  dvbridge_candidate_destroy(c);
  tb[0] = f.l5[2];
  tb[1] = f.l5[3];
  return ok;
}
#ifdef DVBRIDGE_SEEKED
// ... the same, with the renderer's queue emptied (dvbridge_seeked()) told as Kodi may tell it: seek 1, before the
// frame is prepared; 2, after it is prepared and before its commit; 0, not
static int Covered14Seek(struct dvbridge_context* ctx, const struct md* d, double pts, unsigned cover, int seek,
                         unsigned tb[2])
{
  if (seek == 1)
    dvbridge_seeked(ctx);
  const struct dvbridge_geometry scope = {3840, 1600, 0, 280, 3840, 1600};
  struct dvbridge_candidate* c = dvbridge_prepare(ctx, d->m, d->size, pts, scope, false);
  int ok = c && (!cover || dvbridge_candidate_cover(c, cover));
  const struct frame f = Read(c);
  if (seek == 2)
    dvbridge_seeked(ctx);
  ok = ok && Full(&f) && f.hasL5 && dvbridge_commit(ctx, c);
  dvbridge_candidate_destroy(c);
  tb[0] = f.l5[2];
  tb[1] = f.l5[3];
  return ok;
}
#endif
#endif

#ifdef DVBRIDGE_BLACK_STEP
// 15. (issue #37, after 1.3) the black adjustment of standard output (dvbridge_set_black_step()): a frame prepared and
// committed with a step (no BYTES line: the payloads of the reference stay those of the frames before)
// (and why the last frame got no level 2 block of its own, where it moved none and got none: what kodi.log says)
static const char* g_blackNone;
static struct frame Black(struct dvbridge_context* ctx, const struct md* d, double pts, int step)
{
  dvbridge_set_black_step(ctx, step);
  struct dvbridge_candidate* c = dvbridge_prepare(ctx, d->m, d->size, pts, RASTER, false);
  struct dvbridge_reading reading;
  g_blackNone = c && dvbridge_candidate_reading(c, &reading) ? reading.black_l2_none : "(no reading)";
  struct frame f = Read(c);
  if (c && !dvbridge_commit(ctx, c))
    f.ok = 0;
  dvbridge_candidate_destroy(c);
  return f;
}

// the 12-bit field at byte j of a block's payload for the display (two bytes, the high one first)
static unsigned Field(const uint8_t* block, unsigned j)
{
  return (unsigned)block[j] << 8 | block[j + 1];
}

// the payload of b is that of a, but for the two bytes at each of the offsets of want (positions in the payload) and
// for the metadata id and the CRC that a changed payload takes (the header bytes before the blocks are compared
// whole: an id that goes on from frame to frame is in the packet header, not in the payload)
static int OnlyAt(const struct frame* a, const struct frame* b, const unsigned* want, unsigned n)
{
  if (!a->ok || !b->ok || a->size != b->size)
    return 0;
  for (unsigned i = 0; i < a->size; ++i)
  {
    int allowed = 0;
    for (unsigned k = 0; k < n; ++k)
      allowed |= i == want[k] || i == want[k] + 1;
    if (!allowed && a->payload[i] != b->payload[i])
      return 0;
  }
  return 1;
}

static void BlackStepTests(void)
{
  char line[512];
  // a: levels 1, 2 (two targets, one near the top of the range), 5 and the v4.0 part with a level 8 block
  struct md a = NewMetadata();
  AddL1(&a, 62, 1000, 3000);
  AddL2(&a, 2081);
  const unsigned high[7] = {3079, 2048, 4000, 2048, 2048, 2048, 2048};
  AddL2Values(&a, high);
  AddL5(&a, 0, 0, 0, 0);
  AddL8(&a, 1, 25);
  // b: levels 1 and 5 only (no trims)
  struct md b = NewMetadata();
  AddL1(&b, 62, 1000, 3000);
  AddL5(&b, 0, 0, 0, 0);
  // c: levels 1 and 5 and a level 8 block, no level 2
  struct md c = NewMetadata();
  AddL1(&c, 62, 1000, 3000);
  AddL5(&c, 0, 0, 0, 0);
  AddL8(&c, 1, 25);
  const double s = 1000000.0;

  // ---- 0, the default: the payload of a context never set
  {
    struct dvbridge_context* never = dvbridge_create();
    struct dvbridge_context* zero = dvbridge_create();
    dvbridge_set_cm40(never, DVBRIDGE_CM40_AS_GIVEN, 2850);
    dvbridge_set_cm40(zero, DVBRIDGE_CM40_AS_GIVEN, 2850);
    const struct md* all[3] = {&a, &b, &c};
    int same = 1;
    for (int k = 0; k < 3; ++k)
    {
      struct dvbridge_candidate* p = dvbridge_prepare(never, all[k]->m, all[k]->size, 0, RASTER, false);
      const struct frame f0 = Read(p);
      dvbridge_candidate_destroy(p);
      const struct frame f1 = Black(zero, all[k], 0, 0);
      same &= Full(&f0) && SamePayload(&f0, &f1) && f0.count == f1.count;
      dvbridge_destroy(zero);
      zero = dvbridge_create();
      dvbridge_set_cm40(zero, DVBRIDGE_CM40_AS_GIVEN, 2850);
    }
    Check(same, "black step 0: the payload of every frame is byte for byte that of a bridge without the setting");
    dvbridge_destroy(never);
    dvbridge_destroy(zero);
  }

  // ---- a step: only trim_offset of each level 2 block and of the level 8 block, clamped; the packets still whole
  {
    const int steps[3] = {-16, 200, -2100};
    for (int k = 0; k < 3; ++k)
    {
      struct dvbridge_context* x0 = dvbridge_create();
      struct dvbridge_context* x1 = dvbridge_create();
      dvbridge_set_cm40(x0, DVBRIDGE_CM40_AS_GIVEN, 2850);
      dvbridge_set_cm40(x1, DVBRIDGE_CM40_AS_GIVEN, 2850);
      const struct frame f0 = Black(x0, &a, 0, 0);
      const struct frame f1 = Black(x1, &a, 0, steps[k]);
      const uint8_t *l2a = NULL, *l2b = NULL, *l8 = NULL, *m2a = NULL, *m2b = NULL, *m8 = NULL;
      const int ok = BlockOf(&f0, 2, 0, &l2a) == 14 && BlockOf(&f0, 2, 1, &l2b) == 14 && BlockOf(&f0, 8, 0, &l8) > 4 &&
                     BlockOf(&f1, 2, 0, &m2a) == 14 && BlockOf(&f1, 2, 1, &m2b) == 14 && BlockOf(&f1, 8, 0, &m8) > 4;
      const int step = steps[k] < -2048 ? -2048 : steps[k]; // (the bridge takes -2048..2047)
      int want2a = (int)Field(l2a ? l2a : f0.payload, 4) + step, want2b = (int)Field(l2b ? l2b : f0.payload, 4) + step,
          want8 = (int)Field(l8 ? l8 : f0.payload, 3) + step;
      want2a = want2a < 0 ? 0 : want2a > 4095 ? 4095 : want2a;
      want2b = want2b < 0 ? 0 : want2b > 4095 ? 4095 : want2b;
      want8 = want8 < 0 ? 0 : want8 > 4095 ? 4095 : want8;
      const unsigned at[3] = {ok ? (unsigned)(l2a + 4 - f0.payload) : 0, ok ? (unsigned)(l2b + 4 - f0.payload) : 0,
                              ok ? (unsigned)(l8 + 3 - f0.payload) : 0};
      const int right = ok && Full(&f1) && f1.count == f0.count && OnlyAt(&f0, &f1, at, 3) &&
                        Field(m2a, 4) == (unsigned)want2a && Field(m2b, 4) == (unsigned)want2b &&
                        Field(m8, 3) == (unsigned)want8;
      snprintf(line, sizeof line,
               "black step %+d: only trim_offset moves, in both level 2 blocks (%u -> %u, %u -> %u) and the level 8 "
               "block (%u -> %u), clamped to 0..4095; packets and CRCs whole",
               steps[k], ok ? Field(l2a, 4) : 0, ok ? Field(m2a, 4) : 0, ok ? Field(l2b, 4) : 0, ok ? Field(m2b, 4) : 0,
               ok ? Field(l8, 3) : 0, ok ? Field(m8, 3) : 0);
      Check(right, line);
      dvbridge_destroy(x0);
      dvbridge_destroy(x1);
    }
  }

  // ---- a frame that sends no trims: a neutral level 2 block for the display's peak, with the offset only; none with
  // 0, none where the peak is not known, none where the video's level 8 block carries the step
  {
    struct dvbridge_context* x = dvbridge_create();
    dvbridge_set_cm40(x, DVBRIDGE_CM40_AS_GIVEN, 2850);
    const struct frame f0 = Black(x, &b, 0, 0);
    const struct frame f1 = Black(x, &b, 0.04 * s, -16);
    const uint8_t* l2 = NULL;
    const int len = BlockOf(&f1, 2, 0, &l2);
    const unsigned want[7] = {2850, 2048, 2032, 2048, 2048, 2048, 2048};
    int same = len == 14;
    for (unsigned j = 0; same && j < 7; ++j)
      same = Field(l2, 2 * j) == want[j];
    Check(Full(&f1) && f1.numBlocks == f0.numBlocks + 1 && f1.blocks[0] == 1 && f1.blocks[1] == 2 &&
              f1.blocks[2] == 5 && same,
          "black step -16, a frame without trims: a level 2 block for the display's peak (2850) added after level 1 "
          "and before level 5, every trim 2048 but the offset 2032");
    Check(BlockOf(&f0, 2, 0, &l2) < 0, "black step 0, a frame without trims: no level 2 block added");
    Black(x, &b, 0.08 * s, -16);
    Check(!g_blackNone, "black step -16, a level 2 block added: no reason for none");
    struct dvbridge_context* unknown = dvbridge_create();
    const struct frame f2 = Black(unknown, &b, 0, -16);
    Check(Full(&f2) && f2.numBlocks == f0.numBlocks && BlockOf(&f2, 2, 0, &l2) < 0,
          "black step -16, the display's peak not known: no level 2 block added");
    Check(g_blackNone && strstr(g_blackNone, "peak is not known"),
          "black step -16, the display's peak not known: that is the reason given");
    // a frame whose level 5 block has no level 1 block before it in the RPU (the level 1 block inferred, 13.): no level
    // 2 block, and the reason is that, not the peak, which is known
    {
      struct md n1 = NewMetadata();
      AddL5(&n1, 0, 0, 0, 0);
      struct dvbridge_context* w = dvbridge_create();
      dvbridge_set_cm40(w, DVBRIDGE_CM40_AS_GIVEN, 2850);
      const struct frame f6 = Black(w, &n1, 0, -16);
      Check(f6.ok && BlockOf(&f6, 2, 0, &l2) < 0 && g_blackNone && strstr(g_blackNone, "no level 1 block"),
            "black step -16, a frame with no level 1 block of its own, the peak known: none added, and the reason "
            "given is the missing level 1 block, not the peak");
      dvbridge_destroy(w);
      Free(&n1);
    }
    struct dvbridge_context* y = dvbridge_create();
    dvbridge_set_cm40(y, DVBRIDGE_CM40_AS_GIVEN, 2850);
    const struct frame f3 = Black(y, &c, 0, -16);
    const uint8_t* l8 = NULL;
    Check(Full(&f3) && BlockOf(&f3, 2, 0, &l2) < 0 && BlockOf(&f3, 8, 0, &l8) > 4,
          "black step -16, a frame with a level 8 block and no level 2 for a display of v4.0: the level 8 block carries "
          "it, no level 2 block added");
    // a display of display management 2 (v2.9 only): the level 8 block left out, the level 2 block added
    struct dvbridge_context* z = dvbridge_create();
    dvbridge_set_cm40(z, DVBRIDGE_CM40_AS_GIVEN, 2850);
    dvbridge_set_display_management(z, 2);
    const struct frame f4 = Black(z, &c, 0, -16);
    Check(Full(&f4) && BlockOf(&f4, 8, 0, &l8) < 0 && BlockOf(&f4, 2, 0, &l2) == 14 && Field(l2, 4) == 2032,
          "black step -16, the same frame for a display of v2.9: its level 8 block left out, a level 2 block added");
    // the trims left out (videoscreen.hadesdvnotrims): the step still reaches the display, by the level 2 block made
    struct dvbridge_context* t = dvbridge_create();
    dvbridge_set_cm40(t, DVBRIDGE_CM40_AS_GIVEN, 2850);
    dvbridge_set_trims(t, false);
    const struct frame f5 = Black(t, &a, 0, -16);
    Check(Full(&f5) && BlockOf(&f5, 8, 0, &l8) < 0 && BlockOf(&f5, 2, 0, &l2) == 14 && Field(l2, 0) == 2850 &&
              Field(l2, 4) == 2032 && BlockOf(&f5, 2, 1, &l2) < 0,
          "black step -16 with the trims left out: the video's trims stay out, one neutral level 2 block with the offset");
    dvbridge_destroy(x);
    dvbridge_destroy(unknown);
    dvbridge_destroy(y);
    dvbridge_destroy(z);
    dvbridge_destroy(t);
  }
  Free(&a);
  Free(&b);
  Free(&c);
}
#endif

#ifdef DVBRIDGE_L2_REPEATED
// ---------------------------------------------------------------- two level 2 blocks for one target
// ETSI TS 103 572 4.3 allows no two level 2 blocks of one target_max_PQ. A licensed decoder applies the first of them
// alone (measured in 2.0 at 100, 1000 and 1202 cd/m2, in either order); the bridge sends the first and leaves the
// other out, where it refused the frame (and two seconds of such frames ended native output for the video). In the
// other direction, blocks of different targets (one code apart too) go as before, and a frame refused for what is
// malformed besides is still refused with them. No BYTES line is printed here.
struct sent
{
  struct frame f;
  unsigned repeated; // the reading's l2_repeated
  struct dvbridge_reading r;
  const char* why;   // why the frame was refused (NULL: made)
};

static struct sent Sent(const struct md* d)
{
  struct sent s;
  memset(&s, 0, sizeof(s));
  struct dvbridge_context* ctx = dvbridge_create();
  struct dvbridge_candidate* c = dvbridge_prepare_why(ctx, d->m, d->size, 0, RASTER, false, false, &s.why);
  s.f = Read(c);
  struct dvbridge_reading r;
  memset(&r, 0, sizeof(r));
  if (c && dvbridge_candidate_reading(c, &r))
    s.repeated = r.l2_repeated;
  s.r = r;
  if (c)
    s.why = NULL;
  dvbridge_candidate_destroy(c);
  dvbridge_destroy(ctx);
  return s;
}

// both made, and the same payload byte for byte
static int SameSent(const struct sent* a, const struct sent* b)
{
  return Full(&a->f) && Full(&b->f) && SamePayload(&a->f, &b->f);
}

static unsigned Level2s(const struct sent* a)
{
  unsigned n = 0;
  for (unsigned i = 0; i < a->f.numBlocks; ++i)
    n += a->f.blocks[i] == 2;
  return n;
}

// the metadata of a level 1 block, the level 2 blocks given (ended by NULL), and a level 5 block where l5
static struct sent Of(int l5, const unsigned* a, const unsigned* b, const unsigned* c)
{
  struct md d = NewMetadata();
  AddL1(&d, 62, 1000, 3000);
  const unsigned* blocks[3] = {a, b, c};
  for (int i = 0; i < 3 && blocks[i]; ++i)
    AddL2Values(&d, blocks[i]);
  if (l5)
    AddL5(&d, 0, 0, 0, 0);
  const struct sent s = Sent(&d);
  Free(&d);
  return s;
}

static void L2RepeatedTests(void)
{
  // A and B for 100 cd/m2 (2081), C for 1000 (3079), N one code above A's target
  static const unsigned A[7] = {2081, 2300, 2048, 2048, 2048, 2048, 2048};
  static const unsigned B[7] = {2081, 2048, 2048, 2400, 2048, 2048, 2048};
  static const unsigned C[7] = {3079, 2200, 2048, 2048, 2048, 2048, 2048};
  static const unsigned N[7] = {2082, 2100, 2048, 2048, 2048, 2048, 2048};
  const struct sent a = Of(0, A, NULL, NULL), b = Of(0, B, NULL, NULL), ac = Of(0, A, C, NULL);
  const struct sent a5 = Of(1, A, NULL, NULL);
  char line[512];
  // in one direction: sent, the first, the other left out
  const struct sent ab = Of(0, A, B, NULL), ba = Of(0, B, A, NULL), acb = Of(0, A, C, B), ab5 = Of(1, A, B, NULL);
  snprintf(line, sizeof line, "two level 2 blocks for one target (A, B): sent (%s), the payload that of A alone byte "
           "for byte, %u block left out (it was refused)", ab.why ? ab.why : "made", ab.repeated);
  Check(SameSent(&ab, &a) && ab.repeated == 1 && Level2s(&ab) == 1, line);
  snprintf(line, sizeof line, "two level 2 blocks for one target (B, A): sent (%s), the payload that of B alone byte "
           "for byte, %u block left out", ba.why ? ba.why : "made", ba.repeated);
  Check(SameSent(&ba, &b) && ba.repeated == 1 && Level2s(&ba) == 1, line);
  snprintf(line, sizeof line, "two level 2 blocks for one target with one of another target between them (A, C, B): "
           "the payload that of A and C, in their order (%u left out)", acb.repeated);
  Check(SameSent(&acb, &ac) && acb.repeated == 1 && Level2s(&acb) == 2, line);
  snprintf(line, sizeof line, "two level 2 blocks for one target and a level 5 block after them: the payload that of "
           "A with the level 5 block (%u left out)", ab5.repeated);
  Check(SameSent(&ab5, &a5) && ab5.repeated == 1 && ab5.f.hasL5, line);
  // in the other, as before: blocks of different targets, one code apart too, all sent; nothing left out of a frame
  // without a repeated target
  const struct sent an = Of(0, A, N, NULL);
  snprintf(line, sizeof line, "level 2 blocks for targets one code apart (2081, 2082): both sent (%u level 2 blocks, "
           "%u left out), not the payload of either alone", Level2s(&an), an.repeated);
  Check(Full(&an.f) && Level2s(&an) == 2 && an.repeated == 0 && !SameSent(&an, &a), line);
  Check(Full(&a.f) && a.repeated == 0 && Full(&ac.f) && ac.repeated == 0 && Level2s(&ac) == 2,
        "level 2 blocks of different targets: all sent, none left out");
  // a frame still refused for what is malformed besides (a value over 12 bits), with them
  struct md d = NewMetadata();
  AddL1(&d, 62, 1000, 4096);
  AddL2Values(&d, A);
  AddL2Values(&d, B);
  AddL5(&d, 0, 0, 0, 0);
  const struct sent l1l1 = Sent(&d);
  Free(&d);
  snprintf(line, sizeof line, "a level 1 block over 12 bits with two level 2 blocks for one target: still refused "
           "(\"%s\")", l1l1.why ? l1l1.why : "(made)");
  Check(!l1l1.f.ok && l1l1.why && strstr(l1l1.why, "over 12 bits"), line);
}

#ifdef DVBRIDGE_L1_L5_FIRST
// (3.1) level 1 and level 5 blocks that contradict each other or themselves: the first of a level is sent and the others
// left out, and a level 1 block whose minimum is above its maximum is as none: in each case the payload is, byte for byte,
// that of the metadata without what is left out. Each of these frames was refused. The metadata are given by the blocks:
// l1 (min, avg, max) and l5 (left, right, top, bottom), n1 and n5 of them.
static struct sent First(const int (*l1)[3], int n1, const unsigned* l2, const int (*l5)[4], int n5, int l5first)
{
  struct md d = NewMetadata();
  for (int pass = 0; pass < 2; ++pass)
  {
    if ((pass == 0) == !l5first)
    {
      for (int i = 0; i < n1; ++i)
        AddL1(&d, l1[i][0], l1[i][1], l1[i][2]);
      if (l2)
        AddL2Values(&d, l2);
    }
    else
      for (int i = 0; i < n5; ++i)
        AddL5(&d, l5[i][0], l5[i][1], l5[i][2], l5[i][3]);
  }
  const struct sent s = Sent(&d);
  Free(&d);
  return s;
}

// metadata whose only block is of level 6, which is never sent (without any block they are not of a display's)
static struct sent OnlyLevel6(void)
{
  struct md d = NewMetadata();
  AVDOVIDmData* e = av_dovi_get_ext(d.m, d.m->num_ext_blocks++);
  memset(e, 0, sizeof(*e));
  e->level = 6;
  const struct sent s = Sent(&d);
  Free(&d);
  return s;
}

static void L1L5FirstTests(void)
{
  static const unsigned T100[7] = {2081, 2300, 2048, 2048, 2048, 2048, 2048};
  static const int A[1][3] = {{62, 1000, 3000}}, AB[2][3] = {{62, 1000, 3000}, {10, 500, 2000}},
                   AAB[3][3] = {{62, 1000, 3000}, {62, 1000, 3000}, {10, 500, 2000}}, X[1][3] = {{3000, 1000, 62}},
                   XA[2][3] = {{3000, 1000, 62}, {62, 1000, 3000}}, AX[2][3] = {{62, 1000, 3000}, {3000, 1000, 62}},
                   EQ[1][3] = {{1000, 1000, 1000}};
  static const int F[1][4] = {{0, 0, 276, 276}}, FG[2][4] = {{0, 0, 276, 276}, {0, 0, 0, 0}},
                   GF[2][4] = {{0, 0, 0, 0}, {0, 0, 276, 276}}, G[1][4] = {{0, 0, 0, 0}};
  struct
  {
    const char* what;
    struct sent of, as;
    unsigned l1, l5;
    int impossible;
  } k[] = {
    {"two level 1 blocks: the first", First(AB, 2, NULL, F, 1, 0), First(A, 1, NULL, F, 1, 0), 1, 0, 0},
    {"... without a level 5 block", First(AB, 2, NULL, NULL, 0, 0), First(A, 1, NULL, NULL, 0, 0), 1, 0, 0},
    {"... with trims", First(AB, 2, T100, F, 1, 0), First(A, 1, T100, F, 1, 0), 1, 0, 0},
    {"three level 1 blocks: the first", First(AAB, 3, NULL, F, 1, 0), First(A, 1, NULL, F, 1, 0), 2, 0, 0},
    {"two level 1 blocks after the level 5 one: the first", First(AB, 2, NULL, F, 1, 1), First(A, 1, NULL, F, 1, 0), 1, 0,
     0},
    {"two level 5 blocks: the first (bars)", First(A, 1, NULL, FG, 2, 0), First(A, 1, NULL, F, 1, 0), 0, 1, 0},
    {"two level 5 blocks: the first (no bars)", First(A, 1, T100, GF, 2, 0), First(A, 1, T100, G, 1, 0), 0, 1, 0},
    {"two of each", First(AB, 2, NULL, FG, 2, 0), First(A, 1, NULL, F, 1, 0), 1, 1, 0},
    {"a level 1 block whose minimum is above its maximum: as none", First(X, 1, NULL, F, 1, 0),
     First(NULL, 0, NULL, F, 1, 0), 0, 0, 1},
    {"... without a level 5 block", First(X, 1, NULL, NULL, 0, 0), OnlyLevel6(), 0, 0, 1},
    {"... with trims", First(X, 1, T100, F, 1, 0), First(NULL, 0, T100, F, 1, 0), 0, 0, 1},
    {"... and a sound one after it: as none, as every reader takes the first", First(XA, 2, NULL, F, 1, 0),
     First(NULL, 0, NULL, F, 1, 0), 1, 0, 1},
    {"a sound one and one of those after it: the first", First(AX, 2, NULL, F, 1, 0), First(A, 1, NULL, F, 1, 0), 1, 0, 0},
  };
  char line[512];
  for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); ++i)
  {
    snprintf(line, sizeof line, "%s: sent (%s), the payload that of the metadata without the rest, byte for byte",
             k[i].what, k[i].of.why ? k[i].of.why : "made");
    Check(SameSent(&k[i].of, &k[i].as), line);
    snprintf(line, sizeof line, "%s: the reading says %u level 1 and %u level 5 left out, impossible %d", k[i].what,
             k[i].of.r.l1_repeated, k[i].of.r.l5_repeated, k[i].of.r.l1_impossible);
    Check(k[i].of.r.l1_repeated == k[i].l1 && k[i].of.r.l5_repeated == k[i].l5 &&
              k[i].of.r.l1_impossible == k[i].impossible && !(k[i].impossible && k[i].of.r.l1_none),
          line);
    Check(!k[i].as.r.l1_repeated && !k[i].as.r.l5_repeated && !k[i].as.r.l1_impossible,
          "... and nothing of the metadata without it");
  }
  const struct sent eq = First(EQ, 1, NULL, F, 1, 0), x = First(X, 1, NULL, F, 1, 0);
  Check(Full(&eq.f) && !eq.r.l1_impossible && eq.f.numBlocks == 2 && eq.f.blocks[0] == 1 && !eq.r.l1_made,
        "a level 1 block of one value (black, or a flat colour) is a scene: sent");
  Check(x.r.l1_made && x.f.numBlocks == 2 && x.f.blocks[0] == 1,
        "with an impossible one, a level 1 block of the source display's range goes before the level 5 one (6.2.2)");
}
#endif
#endif

#ifdef DVBRIDGE_BRIGHTER
// 16. (2.0) brighter than mastered in standard output (dvbridge_set_brighter(), videoscreen.hadesdvbrighter): the level
// 1 block of a scene taken up, the trims left out, level 3 sent with no offsets, and the curve that the pixels are
// given (dvbridge_brighter_curve()), against the curve written again here from its definition: the one of "Brighter
// than mastered" (expand_inverse() of dvbridge_placebo.c) in 12-bit PQ codes, with the display's peak p:
//   S the scene's level 1 maximum with its level 3 offsets (SMPTE ST 2094-10:2021 6.1.6 to 6.1.9, or level 1 alone
//   where the sums do not keep 0 <= min < avg < max <= 1); T = S + s (p - S) in cd/m2, s the smoothstep of S from 100
//   to 400 cd/m2; K halfway between the average (10 cd/m2 at least, S at most) and S, or 10 cd/m2 with the mid-tones;
//   only a scene above 100 cd/m2 and below p, with T 2 codes or more above S and S 2 or more above K.
// (No BYTES line: the payloads of the reference stay those of the frames before.)
static double BrightNits(double v)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double p = pow(v, 1.0 / m2);
  return 10000.0 * pow(fmax(p - c1, 0.0) / (c2 - c3 * p), 1.0 / m1);
}

static unsigned BrightCode(double nits)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double y = pow(nits / 10000.0, m1);
  return (unsigned)floor(4095.0 * pow((c1 + c2 * y) / (1.0 + c3 * y), m2) + 0.5);
}

// the curve (K, S, T) and the level 1 block sent (min, max, avg) for a scene of level 1 (mn, av, mx) and level 3
// offsets o (2048: none; NULL: no level 3) on a display of peak p, mastered on a display of maximum src (T at most
// that); 0 where the scene is not taken up
static int BrightExpectedOf(unsigned mn, unsigned av, unsigned mx, const unsigned* o, unsigned p, unsigned src,
                            int midtones, unsigned curve[3], unsigned l1[3])
{
  if (o)
  {
    const double a = mn / 4095.0 + ((int)o[0] - 2048) / 2048.0, b = mx / 4095.0 + ((int)o[1] - 2048) / 2048.0,
                 v = av / 4095.0 + ((int)o[2] - 2048) / 2048.0;
    if (0.0 <= a && a < v && v < b && b <= 1.0)
    {
      mn = (unsigned)floor(4095.0 * a + 0.5);
      mx = (unsigned)floor(4095.0 * b + 0.5);
      av = (unsigned)floor(4095.0 * v + 0.5);
    }
  }
  av = av < mn ? mn : av > mx ? mx : av;
  const double s = BrightNits(mx / 4095.0), peak = BrightNits(p / 4095.0);
  if (!p || s <= 100.0 || s >= peak - 0.01)
    return 0;
  double w = fmin((s - 100.0) / 300.0, 1.0);
  w = w * w * (3.0 - 2.0 * w);
  unsigned t = BrightCode(s + w * (peak - s));
  t = t > p ? p : t;
  if (t > src)
  {
    t = src;
    if (t < mx + 2)
      return 0;
  }
  const unsigned ten = BrightCode(10.0);
  const unsigned a = av < ten ? ten : av > mx ? mx : av;
  const unsigned k = midtones ? ten : a + (mx - a) / 2;
  if (t < mx + 2 || mx < k + 2)
    return 0;
  curve[0] = k;
  curve[1] = mx;
  curve[2] = t;
  // (the values of the block on the curve: dvbridge_brighter_code(), whose rounding is checked below against the
  // curve itself)
  l1[0] = dvbridge_brighter_code(mn, k, mx, t);
  l1[1] = t;
  l1[2] = dvbridge_brighter_code(av, k, mx, t);
  return 1;
}

// ... of a scene mastered on the display of NewMetadata() (4000 cd/m2)
static int BrightExpected(unsigned mn, unsigned av, unsigned mx, const unsigned* o, unsigned p, int midtones,
                          unsigned curve[3], unsigned l1[3])
{
  return BrightExpectedOf(mn, av, mx, o, p, 3696, midtones, curve, l1);
}

static void AddL3(struct md* d, unsigned mn, unsigned mx, unsigned av)
{
  const uint8_t b[5] = {(uint8_t)(mn >> 4), (uint8_t)((mn & 15) << 4 | mx >> 8), (uint8_t)(mx & 255), (uint8_t)(av >> 4),
                        (uint8_t)((av & 15) << 4)};
  AddRaw(d, 3, b, 5);
  AVDOVIDmData* e = av_dovi_get_ext(d->m, d->m->num_ext_blocks - 1);
  e->l3.min_pq_offset = mn;
  e->l3.max_pq_offset = mx;
  e->l3.avg_pq_offset = av;
}

// a frame of d prepared (not committed) with brighter in mode, its reading and its curve
static struct frame Bright(struct dvbridge_context* ctx, const struct md* d, int mode, struct dvbridge_reading* r,
                           unsigned curve[3], int* has)
{
  dvbridge_set_brighter(ctx, mode);
  struct dvbridge_candidate* c = dvbridge_prepare(ctx, d->m, d->size, 0, RASTER, false);
  memset(r, 0, sizeof(*r));
  if (c)
    dvbridge_candidate_reading(c, r);
  *has = dvbridge_brighter_curve(c, curve);
  struct frame f = Read(c);
  dvbridge_candidate_destroy(c);
  return f;
}

// the blocks of f, but for those of the levels left out (2, 8, 10), are those of g in their order, each with the same
// bytes, but for levels 1 and 3
static int SameOtherBlocks(const struct frame* f, const struct frame* g)
{
  unsigned seen[256] = {0};
  unsigned j = 0;
  for (unsigned i = 0; i < g->numBlocks; ++i)
  {
    const unsigned l = g->blocks[i];
    const unsigned nth = seen[l]++;
    if (l == 2 || l == 8 || l == 10)
      continue;
    if (j >= f->numBlocks || f->blocks[j++] != l)
      return 0;
    if (l == 1 || l == 3)
      continue;
    const uint8_t *a, *b;
    const int la = BlockOf(f, l, nth, &a), lb = BlockOf(g, l, nth, &b);
    if (la < 0 || la != lb || memcmp(a, b, (size_t)la))
      return 0;
  }
  return j == f->numBlocks;
}

static int HasLevel(const struct frame* f, unsigned level)
{
  for (unsigned i = 0; i < f->numBlocks; ++i)
    if (f->blocks[i] == level)
      return 1;
  return 0;
}

static int L1Is(const struct frame* f, const unsigned l1[3])
{
  const uint8_t* at;
  return BlockOf(f, 1, 0, &at) == 6 && Field(at, 0) == l1[0] && Field(at, 2) == l1[1] && Field(at, 4) == l1[2];
}

static void BrighterTests(void)
{
  char line[512];
  const unsigned P = 3079; // 1000 cd/m2
  const unsigned o3[3] = {2048, 2148, 2048};
  // a: levels 1 (339 cd/m2 with its level 3), 2 (two targets), 5, and the v4.0 part with 3, 8, 9, 10, 11, 254
  struct md a = NewMetadata();
  AddL1(&a, 62, 1600, 2400);
  AddL2(&a, 2081);
  AddL2(&a, 3079);
  AddL5(&a, 0, 0, 0, 0);
  AddL3(&a, o3[0], o3[1], o3[2]);
  AddL8(&a, 1, 25);
  AddRaw(&a, 9, L9_1, 1);
  AddL10(&a, 1, 5);
  AddRaw(&a, 11, L11, 4);
  AddRaw(&a, 254, L254, 2);
  // a0: a with a level 3 block of no offsets (what a taken up sends in its place)
  struct md a0 = NewMetadata();
  AddL1(&a0, 62, 1600, 2400);
  AddL2(&a0, 2081);
  AddL2(&a0, 3079);
  AddL5(&a0, 0, 0, 0, 0);
  AddL3(&a0, 2048, 2048, 2048);
  AddL8(&a0, 1, 25);
  AddRaw(&a0, 9, L9_1, 1);
  AddL10(&a0, 1, 5);
  AddRaw(&a0, 11, L11, 4);
  AddRaw(&a0, 254, L254, 2);
  // dark: a night, its brightest 85 cd/m2; over: brighter than the display; bad3: a level 3 that 6.1.9 does not take
  // (its maximum past 1); nol1: no level 1 block
  struct md dark = NewMetadata();
  AddL1(&dark, 62, 900, 2000);
  AddL2(&dark, 2081);
  AddL5(&dark, 0, 0, 0, 0);
  struct md over = NewMetadata();
  AddL1(&over, 62, 1600, 3200);
  AddL2(&over, 2081);
  AddL5(&over, 0, 0, 0, 0);
  struct md bad3 = NewMetadata();
  AddL1(&bad3, 62, 1600, 2400);
  AddL5(&bad3, 0, 0, 0, 0);
  AddL3(&bad3, 2048, 4000, 2048);
  struct md nol1 = NewMetadata();
  AddL2(&nol1, 2081);
  AddL5(&nol1, 0, 0, 0, 0);
  const struct md* all[5] = {&a, &dark, &over, &bad3, &nol1};
  struct dvbridge_reading r;
  unsigned curve[3], want[3], l1[3];
  int has;

  // ---- off, the default: the payload of a context never set, for every one of them
  {
    int same = 1;
    for (int k = 0; k < 5; ++k)
    {
      struct dvbridge_context* never = dvbridge_create();
      struct dvbridge_context* off = dvbridge_create();
      dvbridge_set_cm40(never, DVBRIDGE_CM40_AS_GIVEN, P);
      dvbridge_set_cm40(off, DVBRIDGE_CM40_AS_GIVEN, P);
      struct dvbridge_candidate* p = dvbridge_prepare(never, all[k]->m, all[k]->size, 0, RASTER, false);
      const struct frame f0 = Read(p);
      dvbridge_candidate_destroy(p);
      const struct frame f1 = Bright(off, all[k], DVBRIDGE_BRIGHTER_OFF, &r, curve, &has);
      same &= Full(&f0) && SamePayload(&f0, &f1) && !has && !r.bright_none && !r.bright_left_out && !r.bright_l3;
      dvbridge_destroy(never);
      dvbridge_destroy(off);
    }
    Check(same, "brighter than mastered off: the payload of a context never set, for five kinds of metadata, no curve");
  }

  struct dvbridge_context* ctx = dvbridge_create();
  dvbridge_set_cm40(ctx, DVBRIDGE_CM40_AS_GIVEN, P);
  const struct frame off = Bright(ctx, &a, DVBRIDGE_BRIGHTER_OFF, &r, curve, &has);
  const struct frame off0 = Bright(ctx, &a0, DVBRIDGE_BRIGHTER_OFF, &r, curve, &has);

  // ---- highlights: the scene taken up
  {
    const struct frame f = Bright(ctx, &a, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    const int expected = BrightExpected(62, 1600, 2400, o3, P, 0, want, l1);
    const uint8_t *l3, *l3n;
    const int n3 = BlockOf(&f, 3, 0, &l3), n3n = BlockOf(&off0, 3, 0, &l3n);
    snprintf(line, sizeof(line),
             "brighter, highlights: a scene of 339 cd/m2 on a display of 1000: curve %u %u %u (expected %u %u %u), the "
             "level 1 sent on it, the trims left out (%u blocks), level 3 with no offsets, every other block as without",
             curve[0], curve[1], curve[2], want[0], want[1], want[2], r.bright_left_out);
    Check(expected && has && !memcmp(curve, want, sizeof(want)) && Full(&f) && L1Is(&f, l1) && !HasLevel(&f, 2) &&
              !HasLevel(&f, 8) && !HasLevel(&f, 10) && n3 >= 0 && n3 == n3n && !memcmp(l3, l3n, (size_t)n3) &&
              SameOtherBlocks(&f, &off) && r.brighter == DVBRIDGE_BRIGHTER_HIGHLIGHTS &&
              !memcmp(r.bright, want, sizeof(want)) && r.bright_left_out == 4 && r.bright_l3 && !r.bright_none,
          line);
    // the level 1 sent is the scene's on the curve of its pixels: T, and the minimum and average where they are
    Check(l1[1] == want[2] && l1[0] == 62 && l1[2] == 1600 && want[1] == 2600,
          "brighter, highlights: the maximum sent is T, the minimum and the average below the knee stay");
  }
  // ---- mid-tones: from 10 cd/m2, the average taken up too
  {
    const struct frame f = Bright(ctx, &a, DVBRIDGE_BRIGHTER_MIDTONES, &r, curve, &has);
    const int expected = BrightExpected(62, 1600, 2400, o3, P, 1, want, l1);
    snprintf(line, sizeof(line), "brighter, mid-tones: knee %u (10 cd/m2: %u), the average sent %u (was 1600)",
             curve[0], BrightCode(10.0), l1[2]);
    Check(expected && has && !memcmp(curve, want, sizeof(want)) && want[0] == BrightCode(10.0) && L1Is(&f, l1) &&
              l1[2] > 1600 && r.brighter == DVBRIDGE_BRIGHTER_MIDTONES && r.bright_left_out == 4,
          line);
  }
  // ---- not taken up: the same payload as off, and why
  {
    struct
    {
      const struct md* d;
      unsigned peak;
      const char* why;
      const char* what;
    } cases[] = {
        {&dark, P, "100 cd/m2", "a scene of 85 cd/m2"},
        {&over, P, "peak", "a scene brighter than the display"},
        {&a, 0, "not known", "the display's peak not known"},
        {&nol1, P, "level 1", "no level 1 block"},
    };
    for (unsigned k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
    {
      struct dvbridge_context* x = dvbridge_create();
      dvbridge_set_cm40(x, DVBRIDGE_CM40_AS_GIVEN, cases[k].peak);
      const struct frame f0 = Bright(x, cases[k].d, DVBRIDGE_BRIGHTER_OFF, &r, curve, &has);
      const struct frame f = Bright(x, cases[k].d, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
      snprintf(line, sizeof(line), "brighter, not taken up: %s: as off, no curve, why: %s", cases[k].what,
               r.bright_none ? r.bright_none : "(none said)");
      Check(f0.ok && SamePayload(&f0, &f) && !has && r.bright_none && strstr(r.bright_none, cases[k].why) &&
                !r.bright_left_out,
            line);
      dvbridge_destroy(x);
    }
    // the menus (Dolby Vision for the menus): never, and nothing said
    struct dvbridge_context* x = dvbridge_create();
    dvbridge_set_cm40(x, DVBRIDGE_CM40_AS_GIVEN, P);
    dvbridge_set_cm40_video(x, 0, true, NULL);
    const struct frame f0 = Bright(x, &a, DVBRIDGE_BRIGHTER_OFF, &r, curve, &has);
    const struct frame f = Bright(x, &a, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    Check(f0.ok && SamePayload(&f0, &f) && !has && !r.bright_none,
          "brighter, not taken up: a frame of the menus, as off, nothing said");
    dvbridge_destroy(x);
  }
  // ---- the display it was mastered on: T at most its maximum (source_max_PQ, as the header sends it), and a scene
  // at that maximum (or less than 2 codes below it) not taken up
  {
    struct md lo = NewMetadata(), at = NewMetadata();
    AddL1(&lo, 62, 1600, 2400);
    AddL2(&lo, 2081);
    AddL5(&lo, 0, 0, 0, 0);
    AddL3(&lo, o3[0], o3[1], o3[2]);
    av_dovi_get_color(lo.m)->source_max_pq = 3000;
    AddL1(&at, 62, 1600, 2400);
    AddL2(&at, 2081);
    AddL5(&at, 0, 0, 0, 0);
    AddL3(&at, o3[0], o3[1], o3[2]);
    av_dovi_get_color(at.m)->source_max_pq = 2601;
    struct dvbridge_context* x = dvbridge_create();
    dvbridge_set_cm40(x, DVBRIDGE_CM40_AS_GIVEN, P);
    const struct frame f = Bright(x, &lo, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    const int expected = BrightExpectedOf(62, 1600, 2400, o3, P, 3000, 0, want, l1);
    snprintf(line, sizeof(line),
             "brighter: a scene of 339 cd/m2 mastered on a display of PQ 3000 (about 800 cd/m2), on one of 1000: curve "
             "%u %u %u (expected %u %u %u), its top at the maximum of the display it was mastered on",
             curve[0], curve[1], curve[2], want[0], want[1], want[2]);
    Check(expected && has && !memcmp(curve, want, sizeof(want)) && want[2] == 3000 && Full(&f) && L1Is(&f, l1) &&
              !r.bright_none,
          line);
    const struct frame g0 = Bright(x, &at, DVBRIDGE_BRIGHTER_OFF, &r, curve, &has);
    const struct frame g = Bright(x, &at, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    snprintf(line, sizeof(line),
             "brighter, not taken up: a scene 1 code below the maximum of the display it was mastered on: as off, no "
             "curve, why: %s",
             r.bright_none ? r.bright_none : "(none said)");
    Check(g0.ok && SamePayload(&g0, &g) && !has && r.bright_none && strstr(r.bright_none, "mastered on") &&
              !BrightExpectedOf(62, 1600, 2400, o3, P, 2601, 0, want, l1),
          line);
    dvbridge_destroy(x);
    Free(&lo);
    Free(&at);
  }
  // ---- a level 3 block that 6.1.9 does not take: level 1 alone
  {
    struct dvbridge_context* x = dvbridge_create();
    dvbridge_set_cm40(x, DVBRIDGE_CM40_AS_GIVEN, P);
    Bright(x, &bad3, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    const int expected = BrightExpected(62, 1600, 2400, NULL, P, 0, want, l1);
    Check(expected && has && !memcmp(curve, want, sizeof(want)) && want[1] == 2400,
          "brighter: a level 3 whose sums 6.1.9 does not take: the curve of level 1 alone");
    dvbridge_destroy(x);
  }
  // ---- with the trims left out anyway, with the black step, for a display of display management 2, after a reset
  {
    struct dvbridge_context* x = dvbridge_create();
    dvbridge_set_cm40(x, DVBRIDGE_CM40_AS_GIVEN, P);
    BrightExpected(62, 1600, 2400, o3, P, 0, want, l1);
    dvbridge_set_trims(x, false);
    const struct frame f1 = Bright(x, &a, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    Check(has && L1Is(&f1, l1) && !HasLevel(&f1, 2) && !r.bright_left_out,
          "brighter with the trims left out by their setting: none counted as left out by it");
    dvbridge_set_trims(x, true);
    dvbridge_set_black_step(x, 16);
    const struct frame f2 = Bright(x, &a, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    const uint8_t* l2;
    Check(has && L1Is(&f2, l1) && r.black_l2_added && BlockOf(&f2, 2, 0, &l2) == 14 && Field(l2, 0) == P &&
              Field(l2, 4) == 2064 && BlockOf(&f2, 2, 1, &l2) < 0 && !HasLevel(&f2, 8),
          "brighter with the black step: the video's trims out, the neutral level 2 block of the step for the display");
    dvbridge_set_black_step(x, 0);
    dvbridge_set_display_management(x, 2);
    const struct frame f3 = Bright(x, &a, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    Check(has && L1Is(&f3, l1) && !HasLevel(&f3, 3) && !HasLevel(&f3, 2) && r.bright_left_out == 2 && !r.bright_l3,
          "brighter for display management 2: the same level 1 (level 3 folded in), no v4.0 part, its two level 2 "
          "blocks counted");
    dvbridge_set_display_management(x, 4);
    dvbridge_reset(x);
    const struct frame f4 = Bright(x, &a, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    dvbridge_set_brighter(x, DVBRIDGE_BRIGHTER_HIGHLIGHTS);
    dvbridge_reset(x);
    struct dvbridge_candidate* p = dvbridge_prepare(x, a.m, a.size, 0, RASTER, false);
    unsigned kept[3];
    const int still = dvbridge_brighter_curve(p, kept);
    dvbridge_candidate_destroy(p);
    Check(has && L1Is(&f4, l1) && still && !memcmp(kept, want, sizeof(want)),
          "brighter is kept through a new stream (dvbridge_reset()): the user's");
    dvbridge_destroy(x);
  }
  // ---- the curve of the pixels: for the curves above and others, every 12-bit code
  {
    const unsigned curves[][3] = {{1913, 2600, 3060}, {1227, 2600, 3060}, {1227, 2082, 2200}, {2000, 2600, 4095},
                                  {100, 102, 104}, {256, 3760, 3761}};
    int ok = 1;
    double worst = 0.0;
    for (unsigned c = 0; c < sizeof(curves) / sizeof(*curves); ++c)
    {
      const unsigned k = curves[c][0], s = curves[c][1], t = curves[c][2];
      unsigned prev = 0;
      for (unsigned y = 0; y < 4096; ++y)
      {
        const unsigned v = dvbridge_brighter_code(y, k, s, t);
        ok &= v >= y && v >= prev && v <= (y > t ? y : t);
        if (y <= k)
          ok &= v == y;
        if (y >= s)
          ok &= v == (y > t ? y : t);
        if (y > k && y < s)
        {
          const double u = (double)(y - k) / (s - k), exact = y + (t - s) * u * u;
          worst = fmax(worst, fabs(v - exact));
        }
        prev = v;
      }
      ok &= dvbridge_brighter_code(s, k, s, t) == t;
    }
    // t <= s or s <= k: nothing
    for (unsigned y = 0; y < 4096; y += 7)
      ok &= dvbridge_brighter_code(y, 1000, 2000, 2000) == y && dvbridge_brighter_code(y, 2000, 2000, 3000) == y;
    snprintf(line, sizeof(line),
             "the curve of the pixels (dvbridge_brighter_code()), every code of six curves: never lower, never "
             "decreasing, at most T or the code itself, the code up to the knee, T at S, %.3f code from the curve at "
             "most (0.5625 the bound of its rounding)",
             worst);
    Check(ok && worst < 0.5625, line);
    // ... and as codes of the transports: 2 codes of 12-bit PQ move at least one code of each (dvbridge_brighter_code_of())
    int moves = 1;
    for (unsigned c = 0; c + 2 < 4096; ++c)
      moves &= dvbridge_brighter_code_of(c + 2, 256, 3504.0) > dvbridge_brighter_code_of(c, 256, 3504.0) &&
               dvbridge_brighter_code_of(c + 2, 256, 4096.0 / (9574 / 8192.0)) >
                   dvbridge_brighter_code_of(c, 256, 4096.0 / (9574 / 8192.0)) &&
               dvbridge_brighter_code_of(c + 2, 0, 4096.0) > dvbridge_brighter_code_of(c, 0, 4096.0);
    Check(moves && dvbridge_brighter_code_of(4095, 256, 3504.0) == 3760 && dvbridge_brighter_code_of(0, 256, 3504.0) == 256,
          "the curve as codes of a transport: black at black, PQ 1 at black + scale, two 12-bit PQ codes at least one "
          "code of every transport");
  }
  dvbridge_destroy(ctx);
  Free(&a);
  Free(&a0);
  Free(&dark);
  Free(&over);
  Free(&bad3);
  Free(&nol1);
}
#endif

#if defined(DVBRIDGE_BRIGHTER) && defined(DVBRIDGE_BRIGHTER_SHAPE)
// 17. (2.0) where brighter than mastered starts and how much of its rise it gives (dvbridge_set_brighter_shape(),
// videoscreen.hadesdvbrighterstart and videoscreen.hadesdvbrighteramount), against the curve written again here from
// its definition: the start L from 100 to 1000 cd/m2 in steps of 50 and the share h of the rise held back from 0 to
// 100 % in steps of 5 (the nearest step, halfway the one above; past an end, that end), T = S + (1 - h) s (p - S) in
// cd/m2, s the smoothstep of S from L to 4 L; a scene at most L, or one with all of its rise held back, not taken up.
// In one direction, the shape at its default (never set, 0 0, 100 0, and values that are taken to those) gives the
// payload of before, byte for byte; in the other, every start and share moves the curve as its definition says, and
// none takes a scene above the curve of the default: not its top, not its level 1, not the code of any pixel.
static int ShapeStep(int v, int lo, int hi, int step)
{
  if (v <= lo)
    return lo;
  if (v >= hi)
    return hi;
  return lo + ((v - lo) * 2 + step) / (2 * step) * step;
}

static int BrightExpectedShaped(unsigned mn, unsigned av, unsigned mx, unsigned p, int midtones, int start, int held,
                                unsigned curve[3], unsigned l1[3])
{
  av = av < mn ? mn : av > mx ? mx : av;
  const double from = ShapeStep(start, 100, 1000, 50), share = (100 - ShapeStep(held, 0, 100, 5)) / 100.0;
  const double s = BrightNits(mx / 4095.0), peak = BrightNits(p / 4095.0);
  if (!p || s >= peak - 0.01 || s <= from || share <= 0.0)
    return 0;
  double w = fmin((s - from) / (3.0 * from), 1.0);
  w = w * w * (3.0 - 2.0 * w);
  unsigned t = BrightCode(s + w * share * (peak - s));
  t = t > p ? p : t;
  if (t > 3696) // (the display it was mastered on, NewMetadata())
  {
    t = 3696;
    if (t < mx + 2)
      return 0;
  }
  const unsigned ten = BrightCode(10.0);
  const unsigned a = av < ten ? ten : av > mx ? mx : av;
  const unsigned k = midtones ? ten : a + (mx - a) / 2;
  if (t < mx + 2 || mx < k + 2)
    return 0;
  curve[0] = k;
  curve[1] = mx;
  curve[2] = t;
  l1[0] = dvbridge_brighter_code(mn, k, mx, t);
  l1[1] = t;
  l1[2] = dvbridge_brighter_code(av, k, mx, t);
  return 1;
}

// a frame of a scene (level 1 62, av, mx; level 2 for 100 cd/m2; level 5) prepared on a display of peak p with the
// shape start, held (none: never set), in mode
static struct frame Shaped(unsigned av, unsigned mx, unsigned p, int mode, int shaped, int start, int held,
                           struct dvbridge_reading* r, unsigned curve[3], int* has)
{
  struct md d = NewMetadata();
  AddL1(&d, 62, av, mx);
  AddL2(&d, 2081);
  AddL5(&d, 0, 0, 0, 0);
  struct dvbridge_context* x = dvbridge_create();
  dvbridge_set_cm40(x, DVBRIDGE_CM40_AS_GIVEN, p);
  if (shaped)
    dvbridge_set_brighter_shape(x, start, held);
  const struct frame f = Bright(x, &d, mode, r, curve, has);
  dvbridge_destroy(x);
  Free(&d);
  return f;
}

static void BrighterShapeTests(void)
{
  char line[640];
  static const unsigned peaks[2] = {3079, 3338};                                            // 1000, about 1500 cd/m2
  static const unsigned maxes[] = {1900, 2081, 2200, 2400, 2600, 2750, 2900, 3000, 3070}; // 70 to 990 cd/m2
  static const unsigned avgs[] = {1200, 1600};
  static const int modes[2] = {DVBRIDGE_BRIGHTER_HIGHLIGHTS, DVBRIDGE_BRIGHTER_MIDTONES};
  struct dvbridge_reading r;
  unsigned curve[3], c0[3], want[3], l1[3], d1[3], dc[3];
  int has, has0;

  // ---- in one direction: the default shape, and values taken to it, byte for byte
  {
    static const int defaults[][2] = {{0, 0}, {100, 0}, {124, 2}, {50, -10}, {-5, 0}};
    int same = 1, frames = 0, taken = 0;
    for (size_t pk = 0; pk < 2; ++pk)
      for (size_t m = 0; m < 2; ++m)
        for (size_t i = 0; i < sizeof(maxes) / sizeof(*maxes); ++i)
          for (size_t a = 0; a < 2; ++a)
          {
            const struct frame f0 = Shaped(avgs[a], maxes[i], peaks[pk], modes[m], 0, 0, 0, &r, c0, &has0);
            taken += has0;
            for (size_t k = 0; k < sizeof(defaults) / sizeof(*defaults); ++k)
            {
              const struct frame f = Shaped(avgs[a], maxes[i], peaks[pk], modes[m], 1, defaults[k][0],
                                            defaults[k][1], &r, curve, &has);
              same &= Full(&f0) && SamePayload(&f0, &f) && has == has0 && (!has || !memcmp(curve, c0, sizeof(c0)));
              ++frames;
            }
          }
    snprintf(line, sizeof line,
             "shape at its default (never set; 0 0; 100 0; 124 2; 50 -10; -5 0): %d frames, the payload and the curve "
             "of a shape never set, byte for byte (%d scenes of the 72 taken up)",
             frames, taken);
    Check(same && taken > 0, line);
  }

  // ---- in the other: every start and share as the definition says, never above the default's curve
  {
    static const int starts[] = {100, 150, 200, 250, 300, 400, 500, 600, 800, 1000, 75, 5000, 175};
    static const int helds[] = {0, 5, 25, 50, 75, 95, 100, 2, 3, 98, 150};
    int cases = 0, taken = 0, lower = 0, wrong = 0, above = 0, unlike_off = 0;
    char first[200] = "";
    for (size_t pk = 0; pk < 2; ++pk)
      for (size_t m = 0; m < 2; ++m)
        for (size_t i = 0; i < sizeof(maxes) / sizeof(*maxes); ++i)
        {
          const unsigned av = 1600 < maxes[i] ? 1600 : maxes[i] - 300;
          const struct frame off = Shaped(av, maxes[i], peaks[pk], DVBRIDGE_BRIGHTER_OFF, 0, 0, 0, &r, c0, &has0);
          const int def = BrightExpectedShaped(62, av, maxes[i], peaks[pk], m, 0, 0, dc, d1);
          for (size_t s = 0; s < sizeof(starts) / sizeof(*starts); ++s)
            for (size_t h = 0; h < sizeof(helds) / sizeof(*helds); ++h)
            {
              ++cases;
              const struct frame f = Shaped(av, maxes[i], peaks[pk], modes[m], 1, starts[s], helds[h], &r, curve, &has);
              const int expected =
                  BrightExpectedShaped(62, av, maxes[i], peaks[pk], m, starts[s], helds[h], want, l1);
              const int ok = expected == has && (!has || (!memcmp(curve, want, sizeof(want)) && L1Is(&f, l1)));
              if (!ok && !wrong++)
                snprintf(first, sizeof first, "max %u peak %u %s start %d held %d: %s %u %u %u, expected %s %u %u %u",
                         maxes[i], peaks[pk], m ? "mid-tones" : "highlights", starts[s], helds[h],
                         has ? "taken" : "not", curve[0], curve[1], curve[2], expected ? "taken" : "not", want[0],
                         want[1], want[2]);
              if (!has)
              {
                unlike_off += !SamePayload(&off, &f);
                continue;
              }
              ++taken;
              lower += def && curve[2] < dc[2];
              // never above the default: taken up only where it is, its top, its level 1 and every code of a pixel
              int up = !def || curve[2] > dc[2] || curve[0] != dc[0];
              const uint8_t* at;
              up |= BlockOf(&f, 1, 0, &at) != 6 || Field(at, 0) > d1[0] || Field(at, 2) > d1[1] || Field(at, 4) > d1[2];
              for (unsigned y = 0; y < 4096 && !up; ++y)
              {
                const unsigned v = dvbridge_brighter_code(y, curve[0], curve[1], curve[2]);
                up |= v > dvbridge_brighter_code(y, dc[0], dc[1], dc[2]) || v < y;
              }
              above += up;
            }
        }
    snprintf(line, sizeof line,
             "shape, %d cases (13 starts, 11 shares held back, 9 scenes, 2 modes, 2 displays): %d taken up, every "
             "curve and level 1 as its definition says (%d not%s%s)",
             cases, taken, wrong, wrong ? ": " : "", first);
    Check(cases == 13 * 11 * 9 * 2 * 2 && taken > 0 && !wrong, line);
    snprintf(line, sizeof line,
             "shape: none above the default's curve (taken up only where the default is, its top, its level 1 and "
             "the code of every pixel at most the default's, never below the picture's): %d above, %d of %d lower",
             above, lower, taken);
    Check(!above && lower > 0, line);
    snprintf(line, sizeof line, "shape: a scene that it does not take up goes as with the option off (%d not)",
             unlike_off);
    Check(!unlike_off, line);
  }

  // ---- each control moves what it says: a scene of 339 cd/m2 (average 1600) on a display of 1000
  {
    const double sn = BrightNits(2600 / 4095.0);
    Shaped(1600, 2600, 3079, DVBRIDGE_BRIGHTER_HIGHLIGHTS, 0, 0, 0, &r, c0, &has0);
    Shaped(1600, 2600, 3079, DVBRIDGE_BRIGHTER_HIGHLIGHTS, 1, 300, 0, &r, curve, &has);
    snprintf(line, sizeof line,
             "start 300 cd/m2: the scene of 339 taken up less (to %.0f cd/m2, %.0f by default), above its own",
             has ? BrightNits(curve[2] / 4095.0) : 0.0, has0 ? BrightNits(c0[2] / 4095.0) : 0.0);
    Check(has0 && has && curve[2] < c0[2] && curve[2] >= 2602, line);
    Shaped(1600, 2600, 3079, DVBRIDGE_BRIGHTER_HIGHLIGHTS, 1, 350, 0, &r, curve, &has);
    snprintf(line, sizeof line, "start 350 cd/m2: the scene of 339 not taken up (%s)",
             r.bright_none ? r.bright_none : "(none said)");
    Check(!has && r.bright_none && strstr(r.bright_none, "where more brightness starts"), line);
    Shaped(1600, 2600, 3079, DVBRIDGE_BRIGHTER_HIGHLIGHTS, 1, 100, 50, &r, curve, &has);
    const double half = sn + 0.5 * (BrightNits(c0[2] / 4095.0) - sn), got = has ? BrightNits(curve[2] / 4095.0) : 0.0;
    const double code = BrightNits((curve[2] + 1) / 4095.0) - BrightNits((curve[2] - 1) / 4095.0);
    snprintf(line, sizeof line,
             "half of the rise: the scene of 339 taken to %.1f cd/m2, half way to the default's %.1f is %.1f (within "
             "a code, %.1f)",
             got, BrightNits(c0[2] / 4095.0), half, code);
    Check(has && fabs(got - half) <= code, line);
    Shaped(1600, 2600, 3079, DVBRIDGE_BRIGHTER_HIGHLIGHTS, 1, 100, 100, &r, curve, &has);
    snprintf(line, sizeof line, "none of the rise: the scene of 339 not taken up (%s)",
             r.bright_none ? r.bright_none : "(none said)");
    Check(!has && r.bright_none && strstr(r.bright_none, "held back"), line);
  }

  // ---- kept through a reset, as the mode is
  {
    struct md d = NewMetadata();
    AddL1(&d, 62, 1600, 2600);
    AddL2(&d, 2081);
    AddL5(&d, 0, 0, 0, 0);
    struct dvbridge_context* x = dvbridge_create();
    dvbridge_set_cm40(x, DVBRIDGE_CM40_AS_GIVEN, 3079);
    dvbridge_set_brighter_shape(x, 100, 50);
    Bright(x, &d, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, c0, &has0);
    dvbridge_reset(x);
    Bright(x, &d, DVBRIDGE_BRIGHTER_HIGHLIGHTS, &r, curve, &has);
    BrightExpectedShaped(62, 1600, 2600, 3079, 0, 100, 50, want, l1);
    Check(has0 && has && !memcmp(c0, curve, sizeof(c0)) && !memcmp(curve, want, sizeof(want)),
          "shape: kept through a reset of the context, as the mode is");
    dvbridge_destroy(x);
    Free(&d);
  }
}
#endif

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0);
  printf("serializer test, %s bridge\n",
         "the new"
  );

  // ============================================================ 1. level 5 and the margins
  {
    const unsigned a[4] = {0, 0, 276, 276};
    Margins("a 3840x2160 picture with its bars", RASTER, 0, 0, 276, 276, a, "as before");
    const unsigned b[4] = {0, 0, 280, 280};
    Margins("a crop of exactly the bars, offsets of the master kept", (struct dvbridge_geometry){3840, 1600, 0, 280, 3840, 1600},
            0, 0, 280, 280, b, "only the place of the picture; no real row black");
    Margins("the same crop scaled down to 1920x800", (struct dvbridge_geometry){1920, 800, 0, 280, 3840, 1600}, 0, 0, 280,
            280, b, "only the place of the picture");
    const unsigned d[4] = {0, 0, 276, 276};
    Margins("a 1920x1080 downscale of a 2.39:1 master, offsets of the master", (struct dvbridge_geometry){1920, 1080, 0, 0, 3840, 2160},
            0, 0, 276, 276, d, "the bars of the master, not twice them");
    const unsigned e[4] = {0, 0, 138, 138};
    Margins("a 1920x1080 picture whose RPU is of its own size", (struct dvbridge_geometry){1920, 1080, 0, 0, 3840, 2160}, 0, 0,
            138, 138, e,
            "ambiguous with the case above: the smaller reading, half of the bars left to the picture's own black");
    Margins("a 3840x1600 crop whose RPU has bars of its own", (struct dvbridge_geometry){3840, 1600, 0, 280, 3840, 1600}, 0, 0,
            40, 40, b, "ambiguous with a crop into the picture: the smaller reading");
    const unsigned g[4] = {0, 0, 270, 270};
    Margins("a crop that left 6 rows of the bars", (struct dvbridge_geometry){3840, 1620, 0, 270, 3840, 1620}, 0, 0, 276, 276,
            g, "where it was cropped is not known: the lower bound, 0 of the picture");
    const unsigned h[4] = {0, 0, 276, 276};
    Margins("a 1280x536 encode, offsets of the master that do not fit it", (struct dvbridge_geometry){1280, 536, 0, 276, 3840, 1608},
            0, 0, 276, 276, h, "taken as those of the master instead of refusing the frame");
    const unsigned i[4] = {480, 480, 0, 0};
    Margins("a 2880x2160 crop of a pillarboxed master", (struct dvbridge_geometry){2880, 2160, 480, 0, 2880, 2160}, 480, 480, 0,
            0, i, "only the place of the picture");
    const unsigned j[4] = {0, 0, 280, 280};
    Margins("a crop without a level 5 block", (struct dvbridge_geometry){3840, 1600, 0, 280, 3840, 1600}, -1, 0, 0, 0, j,
            "the place of the picture, as before");
#ifdef DVBRIDGE_DV_L5_NO_PICTURE
    const unsigned k[4] = {0, 0, 0, 0};
    Margins("offsets that leave no picture", RASTER, 0, 0, 1080, 1080, k,
            "left aside for the video: the place of the picture, as without a level 5 block");
#else
    Margins("offsets that leave no picture", RASTER, 0, 0, 1080, 1080, NULL, "as before");
#endif
  }

  // ============================================================ 2. packets: 4 bytes to a word, up to 512 bytes
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct md d = NewMetadata();
    AddL1(&d, 62, 1000, 3000);
    AddL5(&d, 0, 0, 276, 276);
    struct frame f = Frame(ctx, &d, 0, RASTER, 1);
    char line[256];
    snprintf(line, sizeof line, "a frame with L1 and L5: %u bytes in %u packet(s), CRC and header right in %d", f.size, f.count,
             f.crcs);
    Check(Full(&f) && f.size == 95 && f.count == 1, line);
    Free(&d);
    // 21 trims of level 2: 494 bytes, five packets (the old bridge took 482 at most)
    d = NewMetadata();
    AddL1(&d, 62, 1000, 3000);
    for (int t = 0; t < 21; ++t)
      AddL2(&d, 1000 + 50 * t);
    AddL5(&d, 0, 0, 276, 276);
    f = Frame(ctx, &d, 41708, RASTER, 1);
    snprintf(line, sizeof line,
             "494 bytes of payload: %u packets, CRC right in %d, header right in %d, %u blocks read back",
             f.count, f.crcs, f.headers, f.numBlocks);
    Check(Full(&f) && f.size == 494 && f.count == 5 && f.numBlocks == 23 && f.hasL5 && f.l5[2] == 276, line);
    // + L254 + L11 = 510 bytes: still taken
    const uint8_t l254[2] = {0, 2}, l11[4] = {1, 0, 0, 0}, l4[3] = {0x12, 0x34, 0x56};
    AddRaw(&d, 254, l254, 2);
    AddRaw(&d, 11, l11, 4);
    f = Frame(ctx, &d, 2 * 41708, RASTER, 1);
    snprintf(line, sizeof line, "510 bytes of payload: %u packets, %u bytes read back", f.count, f.size);
    Check(Full(&f) && f.size == 510 && f.count == 5, line);
    // + L4: 519 bytes, more than CCM 001 allows. It was refused (and 24 such frames in 2 s took native
    // output away); now the v4.0 part (levels 254 and 11) is left out: 503 bytes, the v2.9 part whole
    AddRaw(&d, 4, l4, 3);
    f = Frame(ctx, &d, 3 * 41708, RASTER, 1);
    snprintf(line, sizeof line,
             "519 bytes with the v4.0 part: sent without it (%u bytes, %u blocks, v4.0 blocks in it: %d)", f.size,
             f.numBlocks, HasV40(&f));
    Check(Full(&f) && f.size == 503 && f.numBlocks == 24 && !HasV40(&f) && f.hasL5, line);
    Free(&d);
    // 22 trims: 513 bytes, refused
    d = NewMetadata();
    AddL1(&d, 62, 1000, 3000);
    for (int t = 0; t < 22; ++t)
      AddL2(&d, 1000 + 50 * t);
    AddL5(&d, 0, 0, 276, 276);
    f = Frame(ctx, &d, 4 * 41708, RASTER, 1);
    Check(!f.ok, "513 bytes of payload: refused");
    Free(&d);
    dvbridge_destroy(ctx);
  }

  // ============================================================ 3. reset, failures and the metadata id
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct md a = NewMetadata(), b = NewMetadata();
    AddL1(&a, 62, 1000, 3000);
    AddL1(&b, 62, 1200, 3200);
    const double P = 41708; // 23.976 frames a second, in microseconds
    dvbridge_set_frame_period(ctx, P);
    struct frame f1 = Frame(ctx, &a, 0, RASTER, 1);
    struct frame f2 = Frame(ctx, &a, P, RASTER, 1);
    struct frame f3 = Frame(ctx, &b, 2 * P, RASTER, 1);
    char line[256];
    snprintf(line, sizeof line, "ids %u %u %u, refresh %u %u %u", f1.id, f2.id, f3.id, f1.refresh, f2.refresh, f3.refresh);
    // (the payload of the second frame differs from the first in the refresh flag: a new id)
    Check(f1.ok && f2.ok && f3.ok && f1.id == 0 && f2.id == 1 && f3.id == 2 && f1.refresh == 1 && f2.refresh == 0 &&
              f3.refresh == 0,
          "the first frame refreshes; the id changes with the payload only");
    printf("      %s\n", line);
    struct frame same = Frame(ctx, &b, 3 * P, RASTER, 1);
    Check(same.ok && same.id == f3.id, "the same payload again keeps the id");
    // a frame that is prepared and not presented (not committed), and one that cannot be prepared
    struct frame lost = Frame(ctx, &a, 4 * P, RASTER, 0);
    // (a level 1 block over 12 bits: not tunnel eligible. Before 1.3 this was an RPU without a level 1 block, which ETSI
    // GS CCM 001 6.2.2 allows and the serializer now sends: section 13; and before 3.1 one whose minimum is above its
    // maximum, sent since as without it)
    struct md bad = NewMetadata();
    AddL1(&bad, 62, 1000, 4096);
    struct frame refused = Frame(ctx, &bad, 4 * P, RASTER, 0);
    // the same picture drawn again and presented: it carries on from the last presented frame
    struct frame f4 = Frame(ctx, &b, 4 * P, RASTER, 1);
    snprintf(line, sizeof line, "after a frame not presented and one refused: id %u (was %u), refresh %u", f4.id, f3.id,
             f4.refresh);
    Check(lost.ok && !refused.ok && f4.ok && f4.id == f3.id && f4.refresh == 0,
          "a frame that was not presented changes nothing: the next one keeps the id and the scene (same time)");
    printf("      %s\n", line);
    // a new stream: refresh, and the id goes on (it went back to 0)
    dvbridge_reset(ctx);
    struct frame f5 = Frame(ctx, &b, 0, RASTER, 1);
    snprintf(line, sizeof line, "after a reset: id %u (the last one presented was %u), refresh %u", f5.id, f4.id, f5.refresh);
    Check(f5.ok && f5.refresh == 1 && f5.id == ((f4.id + 1) & 15),
          "a new stream refreshes the scene and takes the next id, never one the display may still hold");
    printf("      %s\n", line);
    // sixteen resets in a row: the id runs through all 16 values and back
    unsigned seen = 0, id = f5.id;
    for (int k = 0; k < 16; ++k)
    {
      dvbridge_reset(ctx);
      struct frame f = Frame(ctx, &b, 0, RASTER, 1);
      seen |= 1u << f.id;
      Check(f.ok && f.id == ((id + 1) & 15), k ? "      ... and so on" : "each reset takes the next id");
      id = f.id;
    }
    Check(seen == 0xffff, "the ids of 16 streams in a row are all 16");
    Free(&a);
    Free(&b);
    Free(&bad);
    dvbridge_destroy(ctx);
  }

  // ============================================================ 6. the gap between presented frames
  {
    const double P = 41708;
    struct md a = NewMetadata();
    AddL1(&a, 62, 1000, 3000); // scene_refresh_flag 0 in the RPU
    char line[256];
    // with the period of the stream
    struct dvbridge_context* ctx = dvbridge_create();
    dvbridge_set_frame_period(ctx, P);
    double t = 0;
    Frame(ctx, &a, t, RASTER, 1);
    int spurious = 0;
    for (int k = 0; k < 10; ++k)
      spurious += Frame(ctx, &a, t += P, RASTER, 1).refresh;
    struct frame drop = Frame(ctx, &a, t += 2 * P, RASTER, 1); // one frame missing: 83 ms
    struct frame after = Frame(ctx, &a, t += P, RASTER, 1);
    snprintf(line, sizeof line, "24p: 10 frames in a row refresh %d times; one frame missing (83 ms): refresh %u; the next %u",
             spurious, drop.refresh, after.refresh);
    Check(!spurious && drop.refresh == 1 && after.refresh == 0,
          "at 24 frames a second a frame that was not shown refreshes the scene (the 0.1 s rule did not)");
    printf("      %s\n", line);
    // the same at 60 frames a second
    dvbridge_destroy(ctx);
    ctx = dvbridge_create();
    const double Q = 16683;
    dvbridge_set_frame_period(ctx, Q);
    t = 0;
    Frame(ctx, &a, t, RASTER, 1);
    spurious = 0;
    for (int k = 0; k < 10; ++k)
      spurious += Frame(ctx, &a, t += Q, RASTER, 1).refresh;
    drop = Frame(ctx, &a, t += 2 * Q, RASTER, 1);
    Check(!spurious && drop.refresh == 1, "... and at 60 frames a second (33 ms)");
    dvbridge_destroy(ctx);
    // timestamps of a 23.976 stream in milliseconds (41 and 42 ms): no refresh
    ctx = dvbridge_create();
    dvbridge_set_frame_period(ctx, P);
    t = 0;
    Frame(ctx, &a, t, RASTER, 1);
    spurious = 0;
    for (int k = 1; k <= 48; ++k)
      spurious += Frame(ctx, &a, floor(k * P / 1000) * 1000, RASTER, 1).refresh;
    Check(!spurious, "timestamps rounded to milliseconds do not refresh");
    dvbridge_destroy(ctx);
    // a frame rate that is half of the real one (period too short): never a refresh of its own making
    ctx = dvbridge_create();
    dvbridge_set_frame_period(ctx, P / 2);
    t = 0;
    Frame(ctx, &a, t, RASTER, 1);
    spurious = 0;
    for (int k = 0; k < 40; ++k)
      spurious += Frame(ctx, &a, t += P, RASTER, 1).refresh;
    snprintf(line, sizeof line, "a period half of the real one: %d of 40 frames refreshed", spurious);
    Check(!spurious, "a period that the gaps do not bear out is not taken (the 0.1 s rule holds)");
    printf("      %s\n", line);
    dvbridge_destroy(ctx);
    // a period twice the real one (too long): the 0.1 s rule still refreshes after 125 ms
    ctx = dvbridge_create();
    dvbridge_set_frame_period(ctx, 2 * P);
    t = 0;
    Frame(ctx, &a, t, RASTER, 1);
    spurious = 0;
    for (int k = 0; k < 10; ++k)
      spurious += Frame(ctx, &a, t += P, RASTER, 1).refresh;
    struct frame g125 = Frame(ctx, &a, t += 3 * P, RASTER, 1);
    Check(!spurious && g125.refresh == 1, "a period that is too long does not take away a refresh of the 0.1 s rule");
    dvbridge_destroy(ctx);
    // frames missing all the time (every gap two frames): no refresh of its own making, as before
    ctx = dvbridge_create();
    dvbridge_set_frame_period(ctx, P);
    t = 0;
    Frame(ctx, &a, t, RASTER, 1);
    spurious = 0;
    for (int k = 0; k < 40; ++k)
      spurious += Frame(ctx, &a, t += 2 * P, RASTER, 1).refresh;
    snprintf(line, sizeof line, "every second frame missing: %d of 40 frames refreshed", spurious);
    Check(spurious == 0, "with frames missing all the time the period is not taken (as before: no refresh)");
    printf("      %s\n", line);
    dvbridge_destroy(ctx);
    // the price: a frame missing in the very first gap of a stream goes by the 0.1 s rule
    ctx = dvbridge_create();
    dvbridge_set_frame_period(ctx, P);
    Frame(ctx, &a, 0, RASTER, 1);
    struct frame first = Frame(ctx, &a, 2 * P, RASTER, 1);
    Check(first.refresh == 0, "(known limit) a frame missing in the first gap of a stream does not refresh");
    dvbridge_destroy(ctx);
    // without a period: the 0.1 s rule, as before
    ctx = dvbridge_create();
    t = 0;
    Frame(ctx, &a, t, RASTER, 1);
    struct frame d83 = Frame(ctx, &a, t += 2 * P, RASTER, 1);
    struct frame d125 = Frame(ctx, &a, t += 3 * P, RASTER, 1);
    Check(d83.refresh == 0 && d125.refresh == 1, "without a period: a gap of more than 0.1 s refreshes, as before");
    // a repeat keeps the flag of the frame repeated; going back refreshes
    struct frame rep = Frame(ctx, &a, t, RASTER, 1);
    struct frame back = Frame(ctx, &a, t - P, RASTER, 1);
    Check(rep.refresh == d125.refresh && back.refresh == 1, "a repeated frame keeps its flag; a frame earlier than the last refreshes");
    dvbridge_destroy(ctx);
    Free(&a);
  }

  // ============================================================ 4. level 11
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct
    {
      uint8_t b[4];
      int taken;
      const char* what;
    } cases[] = {
        {{1, 0x00, 0, 0}, 1, "content type 1, whitepoint 0"},
        {{1, 0x01, 0, 0}, 1, "whitepoint 1 (bits 0-3 of byte 1, as dovi_tool has it)"},
        {{1, 0x07, 0, 0}, 1, "whitepoint 7"},
        {{1, 0x18, 0, 0}, 1, "reference mode (bit 4) and whitepoint 8"},
        {{2, 0xe0, 0, 0}, 1, "bits 5-7 of byte 1"},
        {{1, 0x00, 0x5a, 0}, 1, "byte 2 not 0 (free)"},
        // (these two refused the frame, and 24 refused frames in 2 s took native output away: now the v4.0
        // part, which level 11 is of, is left out of the frame, and the frame is sent)
        {{1, 0x00, 0, 1}, 0, "byte 3 not 0: not sent, and the frame is sent without the v4.0 part"},
        {{16, 0x00, 0, 0}, 0, "content type 16: not sent, and the frame is sent without the v4.0 part"},
    };
    for (unsigned k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
    {
      struct md d = NewMetadata();
      AddL1(&d, 62, 1000, 3000);
      AddRaw(&d, 11, cases[k].b, 4);
      // (one that is not taken is not committed: the next case sees the stream as it was)
      struct frame f = Frame(ctx, &d, k * 41708, RASTER, cases[k].taken);
      char line[256];
      snprintf(line, sizeof line, "level 11 %02x %02x %02x %02x, %s", cases[k].b[0], cases[k].b[1], cases[k].b[2],
               cases[k].b[3], cases[k].what);
      Check(cases[k].taken ? Full(&f) && f.hasL11 && !memcmp(f.l11, cases[k].b, 4) : Full(&f) && !f.hasL11, line);
      Free(&d);
    }
    dvbridge_destroy(ctx);
  }

  // ============================================================ 5. reserved levels
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct md plain = NewMetadata(), with = NewMetadata();
    AddL1(&plain, 62, 1000, 3000);
    AddL1(&with, 62, 1000, 3000);
    Add(&with, 7);
    Add(&with, 12);
    Add(&with, 200);
    struct frame a = Frame(ctx, &plain, 0, RASTER, 0);
    struct frame b = Frame(ctx, &with, 0, RASTER, 0);
    Check(a.ok && b.ok && a.size == b.size && !memcmp(a.payload, b.payload, a.size),
          "blocks of reserved levels (7, 12, 200) are left out, not a reason to refuse the frame: the payload is the "
          "one without them");
    struct dvbridge_candidate* c = dvbridge_prepare(ctx, with.m, with.size, 0, RASTER, false);
    struct dvbridge_reading reading;
    Check(c && dvbridge_candidate_reading(c, &reading) && reading.skipped == 3 && reading.skipped_level == 7,
          "... and the reading says how many (3) and the first level (7)");
    dvbridge_candidate_destroy(c);
    Free(&plain);
    Free(&with);
    dvbridge_destroy(ctx);
  }

  // ============================================================ 7. readable, and eligible for the tunnel
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct md d = NewMetadata(); // no extension blocks at all
    d.m->ext_block_offset = d.size + 4096; // where nothing is: not read when there are no blocks
    struct dvbridge_color color;
    struct dvbridge_hdr10_static fixed;
    const int readable = dvbridge_dv_readable(d.m, d.size);
    const int mapped = dvbridge_map_color(&color, d.m, d.size, false, NULL);
    const int hdr10 = dvbridge_hdr10_static(&fixed, d.m, d.size);
    struct frame f = Frame(ctx, &d, 0, RASTER, 0);
    char line[256];
    snprintf(line, sizeof line, "an RPU without extension blocks: readable %d, mapped %d, HDR10 levels %d (%u cd/m2), tunnel %d",
             readable, mapped, hdr10, hdr10 ? fixed.max_luminance : 0, f.ok);
    Check(readable && mapped && hdr10 && !f.ok,
          "an RPU without display management blocks can be reconstructed (output as HDR10) and is not sent natively");
    printf("      %s\n", line);
    d.m->num_ext_blocks = 1;
    Check(!dvbridge_dv_readable(d.m, d.size), "... while a block where the metadata does not reach is still refused");
    d.m->num_ext_blocks = -1;
    Check(!dvbridge_dv_readable(d.m, d.size), "... and so is a negative number of blocks");
    Free(&d);
    dvbridge_destroy(ctx);
  }

  // ============================================================ 8. a v4.0 part that cannot be carried
  // It was: the frame refused (and 24 refused frames in 2 s take native output away for the title). Now: the
  // v2.9 part alone, the same bytes as the metadata without the v4.0 part, for the rest of the stream.
  {
    const double P = 41708;
    struct
    {
      int level;
      uint8_t bytes[32];
      unsigned length;
      int kept; // the decoder kept its bytes (it does up to 32)
      const char* why; // a word of the reason
      const char* what;
    } cases[] = {
        {8, {1, 0x11, 0x22}, 11, 1, "length", "a level 8 block of 11 bytes (a length that dovi_tool does not know)"},
        {8, {1, 0x11, 0x22}, 26, 1, "length", "a level 8 block of 26 bytes"},
        {8, {0}, 40, 0, "not kept", "a level 8 block of 40 bytes, whose bytes the decoder does not keep"},
        {3, {0x80, 0x08, 0x00, 0x80, 0x01}, 5, 1, "length", "a level 3 block whose padding is not 0"},
        {10, {1, 0x40, 0x00, 0x80, 7}, 21, 1, "length", "a level 10 block of 21 bytes without primaries"},
        {9, {3}, 17, 1, "length", "a level 9 block of 17 bytes without primaries"},
        {254, {0, 2, 0}, 3, 1, "length", "a level 254 block of 3 bytes"},
    };
    for (unsigned k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
    {
      struct md bad = NewMetadata(), plain = NewMetadata();
      AddL1(&bad, 62, 1000, 3000);
      AddL2(&bad, 2081);
      AddL5(&bad, 0, 0, 276, 276);
      if (cases[k].kept)
        AddRaw(&bad, cases[k].level, cases[k].bytes, cases[k].length);
      else
      {
        AVDOVIDmData* e = Add(&bad, cases[k].level);
        e->dvbridge_original_length = cases[k].length; // (and no magic: FFmpeg kept no bytes)
      }
      AddRaw(&bad, 11, L11, 4); // a good block of the v4.0 part, after the one that is not
      AddL1(&plain, 62, 1000, 3000);
      AddL2(&plain, 2081);
      AddL5(&plain, 0, 0, 276, 276);
      struct dvbridge_context* ctx = dvbridge_create();
      struct dvbridge_context* ref = dvbridge_create();
      struct frame f = Frame(ctx, &bad, 0, RASTER, 0);
      struct frame want = Frame(ref, &plain, 0, RASTER, 0);
      char line[512];
      snprintf(line, sizeof line, "%s: the frame is sent (%u bytes) with the v2.9 part only (v4.0 blocks: %d), "
               "the bytes of the metadata without the v4.0 part", cases[k].what, f.size, HasV40(&f));
      Check(Full(&f) && !HasV40(&f) && SamePayload(&f, &want), line);
      struct dvbridge_candidate* c = dvbridge_prepare(ctx, bad.m, bad.size, 0, RASTER, false);
      struct dvbridge_reading r;
      const int read = c && dvbridge_candidate_reading(c, &r);
      snprintf(line, sizeof line, "... and the reading says so: %u blocks left out, a level %u block of %u bytes: %s",
               read ? r.cm40_dropped : 0, read ? r.cm40_level : 0, read ? r.cm40_length : 0,
               read && r.cm40_why ? r.cm40_why : "(no reason)");
      Check(read && r.cm40_dropped == 2 && r.cm40_level == (unsigned)cases[k].level &&
                r.cm40_length == cases[k].length && r.cm40_why && strstr(r.cm40_why, cases[k].why),
            line);
      dvbridge_candidate_destroy(c);
      dvbridge_destroy(ctx);
      dvbridge_destroy(ref);
      Free(&bad);
      Free(&plain);
    }

    // dovi_tool's most blocks: 583 bytes on the wire, more than the 512 of CCM 001
    {
      struct dvbridge_context* ctx = dvbridge_create();
      struct dvbridge_context* ref = dvbridge_create();
      struct md all = Maxima(1), v29 = Maxima(0);
      struct frame f = Frame(ctx, &all, 0, RASTER, 1);
      struct frame want = Frame(ref, &v29, 0, RASTER, 1);
      char line[512];
      snprintf(line, sizeof line, "dovi_tool's most blocks (583 bytes with the v4.0 part): sent with the v2.9 part, "
               "%u bytes in %u packets, %u blocks (the same as without the v4.0 part: %d)", f.size, f.count, f.numBlocks,
               SamePayload(&f, &want));
      Check(Full(&f) && f.size == 256 && f.numBlocks == 11 && !HasV40(&f) && SamePayload(&f, &want), line);
      struct dvbridge_candidate* c = dvbridge_prepare(ctx, all.m, all.size, P, RASTER, false);
      struct dvbridge_reading r;
      const int read = c && dvbridge_candidate_reading(c, &r);
      // (the frame before was committed: the part is left out from it on, all 13 blocks of it here)
      snprintf(line, sizeof line, "... the reading: %u blocks left out; the block that showed it: level %u, %u bytes: %s",
               read ? r.cm40_dropped : 0, read ? r.cm40_level : 0, read ? r.cm40_length : 0,
               read && r.cm40_why ? r.cm40_why : "(no reason)");
      Check(read && r.cm40_dropped == 13 && r.cm40_level == 10 && r.cm40_length == 21 && r.cm40_why &&
                strstr(r.cm40_why, "512"),
            line);
      dvbridge_candidate_destroy(c);
      // the same metadata in a stream whose frames had it all before: the first that does not fit takes the
      // whole v4.0 part out (none of its blocks stays), and the v2.9 part is never touched
      Free(&all);
      Free(&v29);
      dvbridge_destroy(ctx);
      dvbridge_destroy(ref);
    }

    // a usual v4.0 part (five level 2, three level 8 of 12 bytes, levels 3, 9, 11 and 254): sent as before
    {
      struct dvbridge_context* ctx = dvbridge_create();
      struct md d = NewMetadata();
      AddL1(&d, 62, 1000, 3000);
      for (int t = 0; t < 5; ++t)
        AddL2(&d, 1000 + 300 * t);
      AddL5(&d, 0, 0, 276, 276);
      AddRaw(&d, 3, L3, 5);
      for (int t = 0; t < 3; ++t)
        AddL8(&d, (uint8_t)(t + 1), 12);
      AddRaw(&d, 9, L9_1, 1);
      AddRaw(&d, 11, L11, 4);
      AddRaw(&d, 254, L254, 2);
      struct frame f = Frame(ctx, &d, 0, RASTER, 1);
      char line[256];
      snprintf(line, sizeof line, "a usual v4.0 part: sent with it, %u bytes, %u blocks", f.size, f.numBlocks);
      Check(Full(&f) && HasV40(&f) && f.numBlocks == 14 && f.size == 283, line);
      Free(&d);
      dvbridge_destroy(ctx);
    }

    // for the rest of the stream: a frame whose v4.0 part could be carried is sent without it, until a reset
    {
      struct dvbridge_context* ctx = dvbridge_create();
      dvbridge_set_frame_period(ctx, P);
      struct md bad = NewMetadata(), good = NewMetadata();
      AddL1(&bad, 62, 1000, 3000);
      AddL5(&bad, 0, 0, 276, 276);
      const uint8_t l8[11] = {1};
      AddRaw(&bad, 8, l8, 11);
      AddL1(&good, 62, 1000, 3000);
      AddL5(&good, 0, 0, 276, 276);
      AddRaw(&good, 11, L11, 4);
      struct frame f1 = Frame(ctx, &bad, 0, RASTER, 1);
      struct frame f2 = Frame(ctx, &good, P, RASTER, 1);
      struct frame f3 = Frame(ctx, &good, 2 * P, RASTER, 1);
      Check(f1.ok && f2.ok && f3.ok && !HasV40(&f2) && !HasV40(&f3) && !f2.hasL11,
            "after a frame whose v4.0 part could not be carried, the next ones of the stream go without it too "
            "(no switching between the two mappings)");
      struct dvbridge_candidate* c = dvbridge_prepare(ctx, good.m, good.size, 3 * P, RASTER, false);
      struct dvbridge_reading r;
      const int read = c && dvbridge_candidate_reading(c, &r);
      Check(read && r.cm40_dropped == 1 && r.cm40_level == 8 && r.cm40_length == 11 && r.cm40_why,
            "... their reading says that their v4.0 part is left out, and of which block it began");
      dvbridge_candidate_destroy(c);
      dvbridge_reset(ctx);
      struct frame f4 = Frame(ctx, &good, 0, RASTER, 1);
      Check(f4.ok && HasV40(&f4) && f4.hasL11, "a new stream (a reset) sends its v4.0 part again");
      Free(&bad);
      Free(&good);
      dvbridge_destroy(ctx);
    }

    // a frame that is not presented (not committed) changes nothing: the next one carries its v4.0 part
    {
      struct dvbridge_context* ctx = dvbridge_create();
      struct md bad = NewMetadata(), good = NewMetadata();
      AddL1(&bad, 62, 1000, 3000);
      const uint8_t l8[11] = {1};
      AddRaw(&bad, 8, l8, 11);
      AddL1(&good, 62, 1000, 3000);
      AddRaw(&good, 11, L11, 4);
      struct frame lost = Frame(ctx, &bad, 0, RASTER, 0);
      struct frame next = Frame(ctx, &good, 0, RASTER, 1);
      Check(lost.ok && next.ok && HasV40(&next),
            "a frame not presented leaves the stream as it was: the next frame sends its v4.0 part");
      Free(&bad);
      Free(&good);
      dvbridge_destroy(ctx);
    }

    // a display of display management 2: the v4.0 part is left out for it, as before, and not as "dropped"
    {
      struct dvbridge_context* ctx = dvbridge_create();
      dvbridge_set_display_management(ctx, 2);
      struct md bad = NewMetadata();
      AddL1(&bad, 62, 1000, 3000);
      const uint8_t l8[11] = {1};
      AddRaw(&bad, 8, l8, 11);
      AddRaw(&bad, 11, L11, 4);
      struct dvbridge_candidate* c = dvbridge_prepare(ctx, bad.m, bad.size, 0, RASTER, false);
      struct dvbridge_reading r;
      const int read = c && dvbridge_candidate_reading(c, &r);
      Check(read && r.cm40_left_out == 2 && r.cm40_dropped == 0,
            "for a display of display management 2 the v4.0 part is left out for the display, not dropped");
      dvbridge_candidate_destroy(c);
      Free(&bad);
      dvbridge_destroy(ctx);
    }

    // level 4 is of the v2.9 part: one that cannot be carried still refuses the frame (it is never dropped)
    {
      struct dvbridge_context* ctx = dvbridge_create();
      struct md d = NewMetadata();
      AddL1(&d, 62, 1000, 3000);
      const uint8_t l4[2] = {1, 2};
      AddRaw(&d, 4, l4, 2);
      AddRaw(&d, 11, L11, 4);
      struct frame f = Frame(ctx, &d, 0, RASTER, 0);
      Check(!f.ok, "a level 4 block of 2 bytes (of the v2.9 part) still refuses the frame");
      Free(&d);
      dvbridge_destroy(ctx);
    }
  }

  // ============================================================ 9. each refusal says why
  // (kodi.log writes it, CDVBridgeGLES::LogRefusal(); it was: no word of which check failed)
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct md d;
#define CASE(build, what, word)                                                                                  \
  do                                                                                                             \
  {                                                                                                              \
    d = NewMetadata();                                                                                           \
    build;                                                                                                       \
    Refused(what, ctx, &d, RASTER, word);                                                                        \
    Free(&d);                                                                                                    \
  } while (0)
#ifndef DVBRIDGE_L1_L5_FIRST
    CASE((AddL1(&d, 62, 1000, 3000), AddL1(&d, 62, 1000, 3000), AddL5(&d, 0, 0, 0, 0)), "two level 1 blocks",
         "two level 1 blocks");
    CASE((AddL1(&d, 62, 1000, 3000), AddL1(&d, 62, 1000, 3000)), "two level 1 blocks and no level 5",
         "two level 1 blocks");
    CASE(AddL1(&d, 3000, 1000, 62), "a level 1 block whose minimum is above its maximum", "minimum is above");
#endif
    CASE(AddL1(&d, 62, 1000, 4096), "a value of the level 1 block over 12 bits", "over 12 bits");
#ifndef DVBRIDGE_L2_REPEATED
    CASE((AddL1(&d, 62, 1000, 3000), AddL2(&d, 2081), AddL2(&d, 2081)), "two level 2 blocks of one target",
         "same target");
#endif
#ifndef DVBRIDGE_L1_L5_FIRST
    CASE((AddL1(&d, 62, 1000, 3000), AddL5(&d, 0, 0, 0, 0), AddL5(&d, 0, 0, 10, 10)), "two level 5 blocks",
         "two level 5 blocks");
#endif
#ifndef DVBRIDGE_DV_L1_INFERRED
    CASE(AddL5(&d, 0, 0, 0, 0), "a level 5 block without a level 1 block", "without a level 1 block");
    CASE(AddL2(&d, 2081), "no level 1 block", "no level 1 block");
#endif
#ifdef DVBRIDGE_DV_L5_NO_PICTURE
    {
      d = NewMetadata();
      AddL1(&d, 62, 1000, 3000);
      AddL5(&d, 0, 0, 1080, 1080);
      const char* why = Why(ctx, &d, RASTER);
      char line[512];
      snprintf(line, sizeof line,
               "level 5 offsets that leave no picture: made, not refused (left aside for the video): \"%s\"",
               why ? why : "(made)");
      Check(why == NULL, line);
      Free(&d);
    }
#else
    CASE((AddL1(&d, 62, 1000, 3000), AddL5(&d, 0, 0, 1080, 1080)), "level 5 offsets that leave no picture",
         "leave no picture");
#endif
    CASE((AddL1(&d, 62, 1000, 3000), ({
            for (int t = 0; t < 22; ++t)
              AddL2(&d, 1000 + 50 * t);
          }),
          AddL5(&d, 0, 0, 276, 276)),
         "22 level 2 blocks (513 bytes)", "over 512");
    CASE((AddL1(&d, 62, 1000, 3000), av_dovi_get_color(d.m)->signal_eotf = 0), "a signal EOTF of 0",
         "signal_eotf");
    CASE((AddL1(&d, 62, 1000, 3000), av_dovi_get_color(d.m)->signal_color_space = 1), "signal colour space 1",
         "signal_color_space");
    CASE((AddL1(&d, 62, 1000, 3000), av_dovi_get_color(d.m)->signal_eotf_param0 = 7), "a parameter of the EOTF",
         "parameters of the signal EOTF");
    CASE((AddL1(&d, 62, 1000, 3000), av_dovi_get_color(d.m)->source_min_pq = 4000), "a source display upside down",
         "source display");
    CASE((void)0, "an RPU without extension blocks", "no display management blocks");
    CASE((AddL1(&d, 62, 1000, 3000), AddRaw(&d, 4, (const uint8_t[]){1, 2}, 2)), "a level 4 block of 2 bytes",
         "level 4 block of a length");
    CASE(AddL1(&d, 0, 1000, 5000), "a level 1 maximum of 5000", "over 12 bits");
    CASE((AddL1(&d, 62, 1000, 3000), av_dovi_get_header(d.m)->disable_residual_flag = 0),
         "a FEL residual that the picture was not drawn with", "residual of the enhancement layer");
    CASE((AddL1(&d, 62, 1000, 3000), d.m->num_ext_blocks = 40), "more blocks than FFmpeg has room for",
         "do not read as FFmpeg");
#undef CASE
    d = NewMetadata();
    AddL1(&d, 62, 1000, 3000);
    Refused("a picture drawn at an odd column", ctx, &d, (struct dvbridge_geometry){1920, 1080, 1, 0, 1920, 1080},
            "odd column");
    Refused("a picture not drawn at its own shape", ctx, &d, (struct dvbridge_geometry){1920, 1080, 0, 0, 3840, 1600},
            "own shape");
    Check(Why(ctx, &d, RASTER) == NULL, "a frame that is made has no reason");
    Free(&d);
    dvbridge_destroy(ctx);
  }

  // ============================================================ 10. the level 5 block made for the raster
  // (where the RPU has none) goes where an RPU's own goes: at the end of the v2.9 part, before the v4.0 part.
  // It went after the v4.0 part.
  {
    struct
    {
      struct dvbridge_geometry g;
      const char* what;
    } cases[] = {{RASTER, "the raster"},
                 {(struct dvbridge_geometry){3840, 1600, 0, 280, 3840, 1600}, "a 3840x1600 picture at row 280"}};
    for (unsigned k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
    {
      const unsigned top = cases[k].g.y, bottom = 2160 - cases[k].g.y - cases[k].g.height;
      struct md made = NewMetadata(), own = NewMetadata();
      AddL1(&made, 62, 1000, 3000);
      AddRaw(&made, 3, L3, 5);
      AddRaw(&made, 11, L11, 4);
      AddL1(&own, 62, 1000, 3000);
      AddL5(&own, 0, 0, 0, 0); // (offsets of the picture: the margins are its place)
      AddRaw(&own, 3, L3, 5);
      AddRaw(&own, 11, L11, 4);
      struct dvbridge_context* a = dvbridge_create();
      struct dvbridge_context* b = dvbridge_create();
      struct frame fm = Frame(a, &made, 0, cases[k].g, 1);
      struct frame fo = Frame(b, &own, 0, cases[k].g, 1);
      char line[512];
      snprintf(line, sizeof line, "%s, no level 5 block and a v4.0 part: blocks sent %u %u %u %u, the level 5 "
               "block %u %u %u %u, the bytes of an RPU whose own level 5 block is the picture's place: %s", cases[k].what,
               fm.blocks[0], fm.blocks[1], fm.blocks[2], fm.blocks[3], fm.l5[0], fm.l5[1], fm.l5[2], fm.l5[3],
               SamePayload(&fm, &fo) ? "yes" : "no");
      if (top || bottom)
        Check(Full(&fm) && fm.numBlocks == 4 && fm.blocks[0] == 1 && fm.blocks[1] == 5 && fm.blocks[2] == 3 &&
                  fm.blocks[3] == 11 && fm.l5[2] == top && fm.l5[3] == bottom && SamePayload(&fm, &fo),
              line);
      else // (the raster, no level 5 block in the RPU: none is sent, and the v4.0 part follows level 1)
        Check(Full(&fm) && fm.numBlocks == 3 && fm.blocks[0] == 1 && fm.blocks[1] == 3 && fm.blocks[2] == 11 &&
                  !fm.hasL5 && fo.hasL5 && !SamePayload(&fm, &fo),
              line);
      Free(&made);
      Free(&own);
      dvbridge_destroy(a);
      dvbridge_destroy(b);
    }
    // without a v4.0 part, or for a display of display management 2 (which is sent none), it is the last block,
    // as it was
    struct md v29 = NewMetadata();
    AddL1(&v29, 62, 1000, 3000);
    AddL2(&v29, 2081);
    struct dvbridge_context* c = dvbridge_create();
    struct frame f = Frame(c, &v29, 0, (struct dvbridge_geometry){3840, 1600, 0, 280, 3840, 1600}, 1);
    Check(Full(&f) && f.numBlocks == 3 && f.blocks[2] == 5 && f.l5[2] == 280,
          "without a v4.0 part the made level 5 block (of the bars of a picture placed with them) is the last");
    // (no Frame(), which would add a BYTES line; Read() reads the candidate the same way)
    struct dvbridge_candidate* c2 = dvbridge_prepare(c, v29.m, v29.size, 41708, RASTER, false);
    struct frame f2 = Read(c2);
    dvbridge_candidate_destroy(c2);
    Check(Full(&f2) && f2.numBlocks == 2 && !f2.hasL5,
          "... and on the raster, without a level 5 block in the RPU, none is made");
    Free(&v29);
    dvbridge_destroy(c);
  }

#ifdef DVBRIDGE_DV_L5_NO_PICTURE
  // ============================================================ 10. level 5 offsets that fit no reading (left aside for the video)
  // (no Frame(): it would add BYTES lines; Read() reads the candidate the same way)
  {
    printf("level 5 offsets that fit no reading: left aside for the video (the bridge defines DVBRIDGE_DV_L5_NO_PICTURE)\n");
    struct dvbridge_context* a = dvbridge_create();
    struct dvbridge_context* b = dvbridge_create();
    struct md wrong = NewMetadata();
    AddL1(&wrong, 62, 1000, 3000);
    AddL5(&wrong, 0, 0, 1080, 1080);
    struct md none = NewMetadata();
    AddL1(&none, 62, 1000, 3000);
    AddL5(&none, 0, 0, 0, 0); // (the RPU has a level 5 block: the one sent is the place's, as for offsets 0)
    struct md fit = NewMetadata();
    AddL1(&fit, 62, 1000, 3000);
    AddL5(&fit, 0, 0, 276, 276);
    char line[640];
    // the first frame: made, the reading says the offsets were left aside and why, and keeps the offsets given
    struct dvbridge_candidate* c = dvbridge_prepare(a, wrong.m, wrong.size, 0, RASTER, false);
    struct frame fw = Read(c);
    struct dvbridge_reading r;
    memset(&r, 0, sizeof r);
    const int hasReading = c && dvbridge_candidate_reading(c, &r);
    const unsigned zero[4] = {0, 0, 0, 0}, given[4] = {0, 0, 1080, 1080};
    snprintf(line, sizeof line,
             "fit no reading: the frame is made (%d), margins %u %u %u %u and level 5 block %u %u %u %u (want 0 0 0 0), "
             "the reading keeps the offsets %u %u %u %u and says they were left aside: \"%s\"",
             fw.ok, fw.margins[0], fw.margins[1], fw.margins[2], fw.margins[3], fw.l5[0], fw.l5[1], fw.l5[2], fw.l5[3],
             r.l5[0], r.l5[1], r.l5[2], r.l5[3], r.l5_ignored ? r.l5_ignored : "(not said)");
    Check(Full(&fw) && fw.hasL5 && !memcmp(fw.margins, zero, 16) && !memcmp(fw.l5, zero, 16) && hasReading &&
              !memcmp(r.l5, given, 16) && !memcmp(r.margins, zero, 16) && r.l5_ignored &&
              strstr(r.l5_ignored, "fit no reading") != NULL,
          line);
    if (c && !dvbridge_commit(a, c))
      Check(0, "fit no reading: the first frame commits");
    dvbridge_candidate_destroy(c);
    // byte for byte the frame of the same metadata with a level 5 block of the place of the picture (the frame
    // without a level 5 block sent the place too where the bridge made one; it sends none now)
    c = dvbridge_prepare(b, none.m, none.size, 0, RASTER, false);
    struct frame fn = Read(c);
    dvbridge_candidate_destroy(c);
    snprintf(line, sizeof line,
             "fit no reading: the payload is that of the frame with a level 5 block of the place (sizes %u and %u, the same: %s)",
             fw.size, fn.size, SamePayload(&fw, &fn) ? "yes" : "no");
    Check(SamePayload(&fw, &fn), line);
    // for the rest of the video: a later frame with the same offsets, the same
    c = dvbridge_prepare(a, wrong.m, wrong.size, 1000000, RASTER, false);
    struct frame fw2 = Read(c);
    memset(&r, 0, sizeof r);
    const int hasReading2 = c && dvbridge_candidate_reading(c, &r);
    if (c && !dvbridge_commit(a, c))
      fw2.ok = 0;
    dvbridge_candidate_destroy(c);
    snprintf(line, sizeof line,
             "fit no reading: a later frame of the video with them, made the same (%d, margins %u %u %u %u, said: %s)",
             fw2.ok, fw2.margins[0], fw2.margins[1], fw2.margins[2], fw2.margins[3], r.l5_ignored ? "yes" : "no");
    Check(Full(&fw2) && !memcmp(fw2.margins, zero, 16) && hasReading2 && r.l5_ignored != NULL &&
              SamePayload(&fw2, &fn),
          line);
    // other offsets in that video are read as their own (the decision is of one value of the offsets, 4166f50)
    c = dvbridge_prepare(a, fit.m, fit.size, 2000000, RASTER, false);
    struct frame ff = Read(c);
    memset(&r, 0, sizeof r);
    const int hasReading3 = c && dvbridge_candidate_reading(c, &r);
    dvbridge_candidate_destroy(c);
    const unsigned bars[4] = {0, 0, 276, 276};
    snprintf(line, sizeof line,
             "fit no reading: offsets that fit, later in that video, are taken (margins %u %u %u %u, want 0 0 276 276; "
             "left aside: %s)",
             ff.margins[0], ff.margins[1], ff.margins[2], ff.margins[3], r.l5_ignored ? "yes" : "no");
    Check(Full(&ff) && !memcmp(ff.margins, bars, 16) && !memcmp(ff.l5, bars, 16) && hasReading3 && !r.l5_ignored,
          line);
    Free(&wrong);
    Free(&none);
    Free(&fit);
    dvbridge_destroy(a);
    dvbridge_destroy(b);
  }
#endif

#ifdef DVBRIDGE_DV_L5_OF_PICTURE
  // ============================================================ 11. the level 5 offsets of an HD video read as its own
  // Where the measurement of native output found the band between the two readings of an HD picture black
  // (dvbridge_l5check.h), the video's offsets are read as offsets of its picture (dvbridge_l5_of_picture()): the
  // display is sent the whole bars. A 1920x1080 picture placed on the 3840x2160 raster, offsets 0 0 138 138 (2.39:1
  // bars of its own size): 138 sent without the decision (the smaller reading, as section 1), 276 with it, the payload
  // byte for byte that of a 3840x2160 picture with offsets 276; taken back, 138 again; of the video only (another
  // video reads its offsets as before), through dvbridge_reset(); never for a 3840x2160 picture (one reading: the
  // same bytes either way); and only where the offsets fit the picture as its own.
  // (no Frame(): it would add BYTES lines; Read() reads the candidate the same way)
  {
    printf("level 5 offsets of an HD video read as its own, where measured (the bridge defines DVBRIDGE_DV_L5_OF_PICTURE)\n");
    const struct dvbridge_geometry HD = {1920, 1080, 0, 0, 3840, 2160};
    struct md hd = NewMetadata();
    AddL1(&hd, 62, 1000, 3000);
    AddL5(&hd, 0, 0, 138, 138);
    struct md uhd = NewMetadata();
    AddL1(&uhd, 62, 1000, 3000);
    AddL5(&uhd, 0, 0, 276, 276);
    const unsigned half[4] = {0, 0, 138, 138}, whole[4] = {0, 0, 276, 276};
    char line[640];
    struct dvbridge_reading r;
    // read as before: 138
    struct dvbridge_context* a = dvbridge_create();
    struct dvbridge_candidate* c = dvbridge_prepare(a, hd.m, hd.size, 0, HD, false);
    struct frame f0 = Read(c);
    memset(&r, 0, sizeof r);
    int has = c && dvbridge_candidate_reading(c, &r);
    dvbridge_candidate_destroy(c);
    snprintf(line, sizeof line,
             "HD of its own, not measured: level 5 block %u %u %u %u (want 0 0 138 138), read as its own: %d (want 0)",
             f0.l5[0], f0.l5[1], f0.l5[2], f0.l5[3], r.l5_picture);
    Check(Full(&f0) && f0.hasL5 && !memcmp(f0.l5, half, 16) && !memcmp(f0.margins, half, 16) && has &&
              !r.l5_picture && r.l5_master,
          line);
    // measured: 276, the reading says so, and the payload is that of the UHD picture with its bars of 276
    dvbridge_l5_of_picture(a, 0, true);
    c = dvbridge_prepare(a, hd.m, hd.size, 0, HD, false);
    struct frame f1 = Read(c);
    memset(&r, 0, sizeof r);
    has = c && dvbridge_candidate_reading(c, &r);
    dvbridge_candidate_destroy(c);
    struct dvbridge_context* u = dvbridge_create();
    c = dvbridge_prepare(u, uhd.m, uhd.size, 0, RASTER, false);
    struct frame fu = Read(c);
    dvbridge_candidate_destroy(c);
    snprintf(line, sizeof line,
             "HD of its own, measured: level 5 block %u %u %u %u and margins %u %u %u %u (want 0 0 276 276), read as its "
             "own: %d, from the master: %d; the payload of the UHD picture with bars of 276: %s",
             f1.l5[0], f1.l5[1], f1.l5[2], f1.l5[3], f1.margins[0], f1.margins[1], f1.margins[2], f1.margins[3],
             r.l5_picture, r.l5_master, SamePayload(&f1, &fu) ? "yes" : "no");
    Check(Full(&f1) && f1.hasL5 && !memcmp(f1.l5, whole, 16) && !memcmp(f1.margins, whole, 16) && has &&
              r.l5_picture && !r.l5_master && SamePayload(&f1, &fu),
          line);
    // kept through a reset (it is of the video), and not for another video
    dvbridge_reset(a);
    c = dvbridge_prepare(a, hd.m, hd.size, 0, HD, false);
    struct frame f2 = Read(c);
    dvbridge_candidate_destroy(c);
    dvbridge_set_cm40_video(a, 7, false, NULL);
    c = dvbridge_prepare(a, hd.m, hd.size, 1000000, HD, false);
    struct frame f3 = Read(c);
    dvbridge_candidate_destroy(c);
    snprintf(line, sizeof line,
             "HD of its own, measured for its video: after a reset %u %u (want 276 276); another video %u %u (want 138 138)",
             f2.l5[2], f2.l5[3], f3.l5[2], f3.l5[3]);
    Check(Full(&f2) && !memcmp(f2.l5, whole, 16) && Full(&f3) && !memcmp(f3.l5, half, 16), line);
    // taken back for its video: 138 again
    dvbridge_set_cm40_video(a, 0, false, NULL);
    dvbridge_l5_of_picture(a, 0, false);
    c = dvbridge_prepare(a, hd.m, hd.size, 2000000, HD, false);
    struct frame f4 = Read(c);
    dvbridge_candidate_destroy(c);
    snprintf(line, sizeof line, "HD of its own, taken back: level 5 block %u %u %u %u (want 0 0 138 138)", f4.l5[0],
             f4.l5[1], f4.l5[2], f4.l5[3]);
    Check(Full(&f4) && !memcmp(f4.l5, half, 16), line);
    // a UHD picture: one reading, byte for byte the same with the decision
    struct dvbridge_context* v = dvbridge_create();
    dvbridge_l5_of_picture(v, 0, true);
    c = dvbridge_prepare(v, uhd.m, uhd.size, 0, RASTER, false);
    struct frame fv = Read(c);
    memset(&r, 0, sizeof r);
    has = c && dvbridge_candidate_reading(c, &r);
    dvbridge_candidate_destroy(c);
    snprintf(line, sizeof line, "UHD with the decision: the same payload as without it (%s), read as its own said: %d (want 0)",
             SamePayload(&fv, &fu) ? "yes" : "no", r.l5_picture);
    Check(SamePayload(&fv, &fu) && has && !r.l5_picture, line);
    // offsets that do not fit the picture as its own (a 1280x536 encode with the master's 276): the master's reading
    // still, decided or not
    const struct dvbridge_geometry small = {1280, 536, 0, 276, 3840, 1608};
    c = dvbridge_prepare(v, uhd.m, uhd.size, 1000000, small, false);
    struct frame fs = Read(c);
    dvbridge_candidate_destroy(c);
    snprintf(line, sizeof line, "offsets that do not fit the picture as its own, with the decision: %u %u (want 276 276)",
             fs.l5[2], fs.l5[3]);
    Check(Full(&fs) && !memcmp(fs.l5, whole, 16), line);
    Free(&hd);
    Free(&uhd);
    dvbridge_destroy(a);
    dvbridge_destroy(u);
    dvbridge_destroy(v);
  }
  L5PendingTests();
#endif

#ifdef DVBRIDGE_REFRESH_ALL
  // ============================================================ 12. every frame the first picture of a scene
  // (a comparison on a display, off by default): scene_refresh_flag 1 in every frame whatever the RPU says, the rest
  // of the payload as without it; a scene whose metadata do not change keeps its metadata id; kept by a reset; off,
  // the flag of the RPU again
  {
    const double P = 41708;
    struct md a = NewMetadata(), b = NewMetadata();
    AddL1(&a, 62, 1000, 3000); // scene_refresh_flag 0 in the RPU
    AddL2(&a, 2081);
    AddL5(&a, 0, 0, 276, 276);
    AddL1(&b, 62, 1200, 3200);
    char line[256];
    struct dvbridge_context* plain = dvbridge_create();
    struct dvbridge_context* all = dvbridge_create();
    dvbridge_set_frame_period(plain, P);
    dvbridge_set_frame_period(all, P);
    dvbridge_set_refresh_all(all, true);
    double t = 0;
    struct frame p0 = Frame(plain, &a, t, RASTER, 1);
    struct frame a0 = Frame(all, &a, t, RASTER, 1);
    int ones = 0, zeros = 0, sameRest = 1;
    unsigned id = a0.id;
    int idKept = 1;
    for (int k = 0; k < 10; ++k)
    {
      t += P;
      struct frame p = Frame(plain, &a, t, RASTER, 1);
      struct frame f = Frame(all, &a, t, RASTER, 1);
      ones += Full(&f) && f.refresh == 1;
      zeros += Full(&p) && p.refresh == 0;
      // the payload with the switch is the one without it but for the flag (byte 1)
      sameRest = sameRest && p.size == f.size && !memcmp(p.payload, f.payload, 1) &&
                 !memcmp(p.payload + 2, f.payload + 2, f.size - 2);
      idKept = idKept && f.id == id;
    }
    snprintf(line, sizeof line, "with the switch: %d of 10 frames whose RPU says 0 sent with 1; without it: %d of 10 with 0",
             ones, zeros);
    Check(Full(&a0) && Full(&p0) && a0.refresh == 1 && ones == 10 && zeros == 10, line);
    Check(sameRest, "the payload with the switch is the one without it, but for scene_refresh_flag");
    Check(idKept, "a scene whose metadata do not change keeps its metadata id with the switch (the payload is the same)");
    // other metadata: a new id, and the flag 1 still
    struct frame nb = Frame(all, &b, t += P, RASTER, 1);
    Check(Full(&nb) && nb.refresh == 1 && nb.id == ((id + 1) & 15), "... new metadata take the next id, sent with 1");
    // a repeat keeps 1
    struct frame rep = Frame(all, &b, t, RASTER, 1);
    Check(Full(&rep) && rep.refresh == 1 && rep.id == nb.id, "a repeated frame keeps the flag 1 and the id");
    // a new stream keeps the switch
    dvbridge_reset(all);
    Frame(all, &a, 0, RASTER, 1);
    struct frame r1 = Frame(all, &a, P, RASTER, 1);
    snprintf(line, sizeof line, "after a reset: the second frame of the stream sent with %u (want 1)", r1.refresh);
    Check(Full(&r1) && r1.refresh == 1, line);
    // off again: the RPU's flag from the next frame on
    dvbridge_set_refresh_all(all, false);
    struct frame off = Frame(all, &a, 2 * P, RASTER, 1);
    snprintf(line, sizeof line, "the switch off again: the next frame sent with %u (want the RPU's 0)", off.refresh);
    Check(Full(&off) && off.refresh == 0, line);
    printf("      %s\n", line);
    Free(&a);
    Free(&b);
    dvbridge_destroy(plain);
    dvbridge_destroy(all);
  }
#endif

#ifdef DVBRIDGE_DV_L1_INFERRED
  // ============================================================ 13. metadata without a level 1 block (issue #36)
  // ETSI GS CCM 001 V1.1.1 6.2.2: an absent level 1 block is inferred from the source display (min_PQ source_min_PQ,
  // max_PQ source_max_PQ, avg_PQ (source_min_PQ + source_max_PQ)/2), and a level 5 block follows at least one level 1
  // or 2 block. Such frames are sent (they were refused, and the video went out as HDR10): as the RPU has them where
  // they keep that order, else with a level 1 block of the inferred values just before the level 5 block. That block
  // makes the payload of an RPU whose level 1 block says what the absence says, byte for byte.
  {
    const struct dvbridge_geometry SCOPE13 = {3840, 1600, 0, 280, 3840, 1600};
    struct dvbridge_context* ctx = dvbridge_create();
    char line[320];
    // the levels of a frame as "1 5", and whether its level 1 block holds the inferred values (62, 3696, 1879)
#define LEVELS13(f, out)                                                                                         \
  do                                                                                                             \
  {                                                                                                              \
    out[0] = 0;                                                                                                  \
    for (unsigned i_ = 0; i_ < (f).numBlocks; ++i_)                                                              \
      snprintf(out + strlen(out), sizeof(out) - strlen(out), "%s%u", i_ ? " " : "", (f).blocks[i_]);           \
  } while (0)
    struct
    {
      const char* what;
      int l2, l5, l6, trimsOff, scope;
      const char* want; // the levels sent
      int inferred;     // a level 1 block of the inferred values is the first block
    } cases[] = {
        {"level 2 and level 5, no level 1", 1, 1, 0, 0, 0, "2 5", 0},
        {"level 5 alone", 0, 1, 0, 0, 0, "1 5", 1},
        {"level 5 and level 6 (the HDR10 one, not sent), no level 1 or 2", 0, 1, 1, 0, 0, "1 5", 1},
        {"level 2 and level 5 with the trims left out", 1, 1, 0, 1, 0, "1 5", 1},
        {"level 2 alone, the picture fills the raster (no level 5 made)", 1, 0, 0, 0, 0, "2", 0},
        {"level 2 alone, the picture with bars (a level 5 made)", 1, 0, 0, 0, 1, "2 5", 0},
        {"level 6 alone, the picture with bars (a level 5 made)", 0, 0, 1, 0, 1, "1 5", 1},
        {"level 6 alone, the picture fills the raster", 0, 0, 1, 0, 0, "", 0},
    };
    for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
    {
      struct md d = NewMetadata();
      if (cases[k].l6)
        Add(&d, 6);
      if (cases[k].l2)
        AddL2(&d, 2081);
      if (cases[k].l5)
        AddL5(&d, 0, 0, 0, 0);
      dvbridge_reset(ctx);
      dvbridge_set_trims(ctx, !cases[k].trimsOff);
      const struct dvbridge_geometry g = cases[k].scope ? SCOPE13 : RASTER;
      struct dvbridge_candidate* c = dvbridge_prepare(ctx, d.m, d.size, 0, g, false);
      struct frame f = Read(c);
      struct dvbridge_reading r = {0};
      const int read = c && dvbridge_candidate_reading(c, &r);
      char got[64];
      LEVELS13(f, got);
      int inferredBytes = 0;
      if (f.numBlocks && f.blocks[0] == 1)
      {
        static const uint8_t want[11] = {0, 0, 0, 6, 1, 0, 62, 0x0e, 0x70, 0x07, 0x57};
        inferredBytes = !memcmp(f.payload + 71, want, sizeof(want));
      }
      snprintf(line, sizeof line, "%s: sent (%s), the levels \"%s\" (want \"%s\")%s; no level 1 block read: %d",
               cases[k].what, c ? "made" : "refused", got, cases[k].want,
               cases[k].inferred ? (inferredBytes ? ", a level 1 block 62 3696 1879 first" : ", NO inferred block")
                                 : "",
               read && r.l1_none);
      Check(c && Full(&f) && !strcmp(got, cases[k].want) && inferredBytes == cases[k].inferred && read && r.l1_none &&
                r.l1_made == cases[k].inferred,
            line);
      dvbridge_candidate_destroy(c);
      Free(&d);
    }
    dvbridge_set_trims(ctx, true);
    // the payload made with the inferred block is the one of an RPU whose level 1 block has those values
    {
      struct md a = NewMetadata(), b = NewMetadata();
      AddL5(&a, 0, 0, 276, 276);
      AddL1(&b, 62, 1879, 3696);
      AddL5(&b, 0, 0, 276, 276);
      dvbridge_reset(ctx);
      struct frame fa = Frame(ctx, &a, 0, RASTER, 0);
      dvbridge_reset(ctx);
      struct frame fb = Frame(ctx, &b, 0, RASTER, 0);
      Check(Full(&fa) && Full(&fb) && fa.size == fb.size && !memcmp(fa.payload + 2, fb.payload + 2, fa.size - 2),
            "a level 5 block without a level 1 block: the payload of the same RPU with a level 1 block of the inferred "
            "values, byte for byte");
      Free(&a);
      Free(&b);
    }
    // with a level 1 block: nothing of this (no level 1 block made, the reading says it has one)
    {
      struct md a = NewMetadata();
      AddL1(&a, 62, 1000, 3000);
      AddL5(&a, 0, 0, 0, 0);
      dvbridge_reset(ctx);
      struct dvbridge_candidate* c = dvbridge_prepare(ctx, a.m, a.size, 0, RASTER, false);
      struct dvbridge_reading r = {0};
      const int read = c && dvbridge_candidate_reading(c, &r);
      struct frame f = Read(c);
      Check(read && !r.l1_none && !r.l1_made && f.numBlocks == 2 && f.blocks[0] == 1 && f.blocks[1] == 5,
            "with a level 1 block: sent as it is, the reading says it has one and none was made");
      dvbridge_candidate_destroy(c);
      Free(&a);
    }
#ifndef DVBRIDGE_L1_L5_FIRST
    // what is still refused: two level 1 blocks (the blocks are taken in the order of their level, so a level 2
    // block that the RPU has after its level 5 one goes before it, as before)
    {
      struct md d = NewMetadata();
      AddL1(&d, 62, 1000, 3000);
      AddL1(&d, 62, 1000, 3000);
      AddL5(&d, 0, 0, 0, 0);
      Refused("two level 1 blocks, still", ctx, &d, RASTER, "two level 1 blocks");
      Free(&d);
    }
#endif
#undef LEVELS13
    dvbridge_destroy(ctx);
  }
#endif

#ifdef DVBRIDGE_DV_COVER_GUESS
  // 14. (issue #40) what is drawn over the picture of a frame presented a frame ahead, whose drawing is not measured
  // yet: its edges are supposed (DVBRIDGE_DV_COVER_GUESS) and let go as soon as a measurement comes
  // (DVBRIDGE_DV_COVER_MEASURED); a measured edge is held 2 s as before; a cover of neither (the callers before) as
  // before
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct md d = NewMetadata();
    AddL1(&d, 62, 1000, 3000);
    AddL5(&d, 0, 0, 0, 0);
    const unsigned G = DVBRIDGE_DV_COVER_GUESS, M = DVBRIDGE_DV_COVER_MEASURED;
    const double s = 1000000.0; // a second in the units of the presentation times
    // (time in seconds, cover, the top and bottom offsets that the display is to be sent)
    static const struct
    {
      double t;
      unsigned cover, top, bottom;
      const char* what;
    } steps[] = {
        {0.00, 0, 280, 280, "nothing drawn: the film's area"},
        {0.04, 16 + 12, 0, 0, "the drawing of a new GUI supposed over both bars: both taken out"},
        {0.08, 16 + 12, 0, 0, "... still supposed"},
        {0.13, 32 + 0, 280, 280, "its mask back, nothing over the bars (a subtitle inside the picture): both let go at once"},
        {0.17, 32 + 0, 280, 280, "... and the same while it stays"},
        {0.21, 16 + 12, 0, 0, "another GUI supposed over both bars"},
        {1.21, 0, 0, 0, "nothing drawn a second later: what was supposed is held as a measurement is"},
        {2.30, 0, 280, 280, "over 2 s later: let go"},
        {2.34, 32 + 8, 280, 0, "measured over the bottom bar: the bottom edge taken out"},
        {2.38, 16 + 4, 0, 0, "the top supposed as well"},
        {2.42, 32 + 0, 280, 0, "measured, nothing over the bars: the top let go; the bottom, measured, held"},
        {4.50, 0, 280, 280, "over 2 s after the bottom was measured: let go"},
        {4.54, 12, 0, 0, "a cover of neither bit (the callers before): taken out"},
        {4.58, 32 + 0, 0, 0, "... and held as before: a measurement lets go only what was supposed"},
        {6.70, 0, 280, 280, "over 2 s later: let go"},
        {6.74, 16 + 12, 0, 0, "supposed again"},
        {5.00, 0, 280, 280, "a video that goes back: nothing supposed is held from after it"},
    };
    int ok = 1;
    char line[512];
    for (unsigned i = 0; i < sizeof(steps) / sizeof(*steps); ++i)
    {
      unsigned tb[2] = {9999, 9999};
      const unsigned cover = (steps[i].cover & 16 ? G : 0) | (steps[i].cover & 32 ? M : 0) | (steps[i].cover & 15);
      const int done = Covered14(ctx, &d, steps[i].t * s, cover, tb);
      const int right = done && tb[0] == steps[i].top && tb[1] == steps[i].bottom;
      snprintf(line, sizeof line, "level 5 over what is drawn, %.2f s: %s (top %u, bottom %u; want %u, %u)", steps[i].t,
               steps[i].what, tb[0], tb[1], steps[i].top, steps[i].bottom);
      Check(right, line);
      ok &= right;
    }
    Check(ok, "level 5 over what is drawn: a measurement lets go at once of the edges supposed before it, and only those");
    Free(&d);
    dvbridge_destroy(ctx);
  }
#endif
#ifdef DVBRIDGE_COVER_EDGES
  // 14b. the edges whose bars a box of the raster reaches into (dvbridge_cover_edges())
  {
    static const unsigned scope[4] = {0, 0, 276, 276}, pillar[4] = {200, 200, 0, 0}, none[4] = {0, 0, 0, 0};
    static const struct
    {
      const unsigned* margins;
      int box[4];
      unsigned want;
      const char* what;
    } cases[] = {
        {scope, {0, 800, 3840, 1000}, 0, "a subtitle inside the picture"},
        {scope, {100, 1800, 3740, 1885}, 8, "a subtitle that reaches a row into the bottom bar"},
        {scope, {100, 1800, 3740, 1884}, 0, "a subtitle that ends on the last row of the picture"},
        {scope, {3000, 275, 3800, 400}, 4, "a notice that reaches a row into the top bar"},
        {scope, {3000, 276, 3800, 400}, 0, "a notice from the first row of the picture"},
        {scope, {0, 0, 3840, 2160}, 12, "the whole raster"},
        {scope, {5, 5, 5, 9}, 0, "an empty box"},
        {pillar, {0, 0, 3840, 2160}, 3, "the whole raster over pillar bars"},
        {pillar, {199, 900, 300, 1000}, 1, "a box a column into the left bar"},
        {pillar, {3640, 900, 3641, 1000}, 2, "a box a column into the right bar"},
        {none, {0, 0, 3840, 2160}, 0, "the whole raster, no bars"},
    };
    int ok = 1;
    char line[512];
    for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i)
    {
      const unsigned got = dvbridge_cover_edges(cases[i].margins, cases[i].box);
      snprintf(line, sizeof line, "edges of a box: %s: %u (want %u)", cases[i].what, got, cases[i].want);
      Check(got == cases[i].want, line);
      ok &= got == cases[i].want;
    }
    (void)ok;
  }
#endif
#ifdef DVBRIDGE_GUIMASK_H
  // 14c. the box of the raster from the tile mask of a GUI texture (dvbridge_guimask_raster_box()): a texture of 1920
  // x 1080 (120 x 68 tiles), its row 0 the bottom of the screen; marked as dvbridge_guimask_poll() marks it (each
  // drawn tile with the eight around it)
  {
    static uint8_t tiles[120 * 68];
    const unsigned C = 120, R = 68;
    struct
    {
      int col, row; // the drawn tile (row of the texture), -1: none
      int want[4];
      int has;
      const char* what;
    } cases[] = {
        {60, 0, {1918, 2126, 1954, 2160}, 1, "a tile on the texture's first row: the raster's bottom"},
        {60, 67, {1918, 0, 1954, 18}, 1, "a tile on its last row: the raster's top"},
        {0, 30, {0, 1166, 34, 1202}, 1, "a tile on its first column"},
        {-1, -1, {0, 0, 0, 0}, 0, "nothing drawn"},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i)
    {
      memset(tiles, 0, sizeof tiles);
      if (cases[i].col >= 0)
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx)
          {
            const int x = cases[i].col + dx, y = cases[i].row + dy;
            if (x >= 0 && x < (int)C && y >= 0 && y < (int)R)
              tiles[y * C + x] = 1;
          }
      int box[4] = {-1, -1, -1, -1};
      const int has = dvbridge_guimask_raster_box(tiles, C, R, 1920, 1080, box);
      const int right = has == cases[i].has && (!has || !memcmp(box, cases[i].want, sizeof box));
      char line[512];
      snprintf(line, sizeof line, "the raster box of a GUI mask: %s: %d %d %d %d (want %d %d %d %d)", cases[i].what,
               box[0], box[1], box[2], box[3], cases[i].want[0], cases[i].want[1], cases[i].want[2], cases[i].want[3]);
      Check(right, line);
    }
    int box[4];
    tiles[0] = 1;
    Check(!dvbridge_guimask_raster_box(tiles, 119, R, 1920, 1080, box),
          "the raster box of a GUI mask: a mask of another size than the texture's is not taken");
  }
#endif

#if defined(DVBRIDGE_DV_COVER_SUBTITLES) && defined(DVBRIDGE_DV_COVER_GUESS)
  // 14d. (issue #40, after 1.3) subtitles that keep coming over a bar: the second line within 30 s of the one before
  // holds that bar in the area sent until none has come for 30 s, the subtitles are turned off or changed, or the video
  // goes back; the first line, and what else is drawn, as before (2 s); subtitles inside the picture never open a bar
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct md d = NewMetadata();
    AddL1(&d, 62, 1000, 3000);
    AddL5(&d, 0, 0, 0, 0);
    const unsigned M = DVBRIDGE_DV_COVER_MEASURED, S = DVBRIDGE_DV_COVER_SUBTITLES, GONE = DVBRIDGE_DV_SUBTITLES_GONE;
    const double s = 1000000.0;
    // (time in seconds, cover: 1 a subtitle over the bottom bar, 2 one inside the picture, 3 the OSD over the bottom
    // bar, 4 the subtitles turned off; the top and bottom offsets that the display is to be sent)
    static const struct
    {
      double t;
      int what;
      unsigned top, bottom;
      const char* say;
    } steps[] = {
        {0.00, 0, 280, 280, "nothing drawn: the film's area"},
        {1.00, 1, 280, 0, "a first line in the bottom bar: the bottom taken out"},
        {1.04, 1, 280, 0, "... while it is shown"},
        {4.00, 0, 280, 280, "over 2 s after it: let go, as before"},
        {6.00, 1, 280, 0, "a second line within 30 s of the first: taken out"},
        {6.04, 1, 280, 0, "... while it is shown"},
        {9.00, 0, 280, 0, "between the lines: held for the subtitles (it was let go 2 s after each line)"},
        {30.00, 0, 280, 0, "24 s without one: still held"},
        {36.10, 0, 280, 280, "over 30 s without one: let go"},
        {37.00, 1, 280, 0, "a line after that: taken out, as a first one"},
        {40.00, 0, 280, 280, "... and let go 2 s after it: the one before was over 30 s before"},
        {41.00, 1, 280, 0, "another within 30 s: held again"},
        {44.00, 0, 280, 0, "... between the lines"},
        {44.04, 4, 280, 280, "the subtitles turned off: let go at once"},
        {45.00, 2, 280, 280, "a line inside the picture: no bar opened"},
        {46.00, 2, 280, 280, "... nor by a second one"},
        {47.00, 3, 280, 0, "the OSD over the bottom bar: taken out"},
        {47.50, 0, 280, 0, "..."},
        {48.00, 3, 280, 0, "the OSD again"},
        {50.10, 0, 280, 280, "over 2 s after it: let go, the OSD is not held as subtitles are"},
        {51.00, 1, 280, 0, "a line"},
        {52.00, 0, 280, 0, "..."},
        {53.00, 1, 280, 0, "a second one: held"},
        {20.00, 0, 280, 280, "a video that goes back: nothing held from after it"},
    };
    int ok = 1;
    char line[512];
    for (unsigned i = 0; i < sizeof(steps) / sizeof(*steps); ++i)
    {
      unsigned tb[2] = {9999, 9999};
      const unsigned cover = steps[i].what == 1   ? M | 8 | 8 * S
                             : steps[i].what == 2 ? M
                             : steps[i].what == 3 ? M | 8
                             : steps[i].what == 4 ? GONE
                                                  : 0;
      const int done = Covered14(ctx, &d, steps[i].t * s, cover, tb);
      const int right = done && tb[0] == steps[i].top && tb[1] == steps[i].bottom;
      snprintf(line, sizeof line, "level 5 and subtitles over a bar, %.2f s: %s (top %u, bottom %u; want %u, %u)",
               steps[i].t, steps[i].say, tb[0], tb[1], steps[i].top, steps[i].bottom);
      Check(right, line);
      ok &= right;
    }
    Check(ok, "level 5 and subtitles over a bar: held while they keep coming, let go after 30 s without, when turned off "
              "or when the video goes back; the first line and the OSD as before; none inside the picture opens it");
    Free(&d);
    dvbridge_destroy(ctx);
  }
#endif

#if defined(DVBRIDGE_DV_COVER_SUBTITLES) && defined(DVBRIDGE_SEEKED)
  // 14e. (issue #40, 2.0) subtitles over a bar and seeks (a check from an outside report: the level 5 area sent must
  // not change between the lines, nor just after a seek): a seek (the renderer's queue emptied, dvbridge_seeked())
  // that lets a held bar go (back, or on past 30 s from the last line) arms it again, and the first line within 30 s
  // of the seek holds it at once, as a second line does; a seek into a part without lines lets it go, and a line 30 s
  // after the seek is a first one; a skip on within 30 s keeps it held; subtitles turned off arm nothing. The frame of
  // the seek is the first after it that goes back or on by 1 s or more: a frame chosen before the queue was emptied
  // (on by a frame) is not, and a seek told while a frame is prepared (before its commit) is left for the frames after
  // it; frames far apart with no seek told are playback (14d). Forced lines of picture subtitles (Kodi draws them with
  // the subtitles off, as the same box): a line over 30 s after the one before is a first one, a group is held.
  {
    struct dvbridge_context* ctx = dvbridge_create();
    struct md d = NewMetadata();
    AddL1(&d, 62, 1000, 3000);
    AddL5(&d, 0, 0, 0, 0);
    const unsigned M = DVBRIDGE_DV_COVER_MEASURED, S = DVBRIDGE_DV_COVER_SUBTITLES, GONE = DVBRIDGE_DV_SUBTITLES_GONE;
    const double s = 1000000.0;
    // (time in seconds, cover: 1 a subtitle over the bottom bar, 4 the subtitles turned off or changed; the seek told:
    // 1 before the frame is prepared, 2 after it is prepared and before its commit; the top and bottom offsets that
    // the display is to be sent)
    static const struct
    {
      double t;
      int what, seek;
      unsigned top, bottom;
      const char* say;
    } steps[] = {
        {0.00, 0, 0, 280, 280, "nothing drawn: the film's area"},
        {1.00, 1, 0, 280, 0, "a first line: taken out"},
        {4.00, 0, 0, 280, 280, "over 2 s after it: let go"},
        {6.00, 1, 0, 280, 0, "a second line within 30 s: taken out"},
        {9.00, 0, 0, 280, 0, "between the lines: held"},
        {3.00, 0, 1, 280, 280, "a seek back: let go at once, as before"},
        {4.00, 1, 0, 280, 0, "the first line after it: taken out"},
        {4.04, 1, 0, 280, 0, "... while it is shown"},
        {7.50, 0, 0, 280, 0, "3.5 s after it: still held, the subtitles are on (it was let go 2 s after it, and taken "
                             "out again with the next line)"},
        {9.00, 1, 0, 280, 0, "the next line: held"},
        {12.00, 0, 0, 280, 0, "between the lines: held"},
        {100.00, 0, 1, 280, 280, "a seek on, past 30 s from the last line: let go at once, as before"},
        {101.00, 1, 0, 280, 0, "the first line after it: taken out"},
        {105.00, 0, 0, 280, 0, "4 s after it: still held"},
        {115.00, 0, 1, 280, 0, "a skip on of 10 s, within 30 s of the last line: still held, as before"},
        {300.00, 0, 1, 280, 280, "a seek on into a part without lines: let go at once"},
        {331.00, 1, 0, 280, 0, "a line 31 s after the seek: taken out, as a first one"},
        {334.00, 0, 0, 280, 280, "... and let go 2 s after it, as a first one"},
        {336.00, 1, 0, 280, 0, "another within 30 s: held"},
        {338.50, 4, 0, 280, 280, "the subtitles turned off, past the 2 s of the line: let go at once"},
        {339.50, 0, 0, 280, 280, "..."},
        {200.00, 0, 1, 280, 280, "a seek back after that: nothing held, nothing armed"},
        {201.00, 1, 0, 280, 0, "a line (subtitles on again): taken out, as a first one"},
        {204.00, 0, 0, 280, 280, "... and let go 2 s after it"},
        {240.00, 1, 0, 280, 0, "a forced line 39 s after the one before: a first one"},
        {243.00, 0, 0, 280, 280, "... let go 2 s after it"},
        {280.00, 1, 0, 280, 0, "another forced line 40 s later: a first one"},
        {283.00, 0, 0, 280, 280, "... let go 2 s after it"},
        {285.00, 1, 0, 280, 0, "a forced line 5 s after it (a group): held"},
        {290.00, 0, 0, 280, 0, "... between the lines of the group"},
        {290.04, 0, 1, 280, 0, "a seek told, and a frame chosen before it (on by a frame): not the frame of the seek, "
                               "still held"},
        {400.00, 0, 0, 280, 280, "the frame of the seek, past 30 s from the last line: let go at once"},
        {401.00, 1, 0, 280, 0, "the first line after it: taken out"},
        {405.00, 0, 0, 280, 0, "4 s after it: held, the seek was not taken by the frame before it"},
        {405.04, 0, 2, 280, 0, "a seek told while a frame was prepared, before its commit: still held"},
        {500.00, 0, 0, 280, 280, "the frame of that seek: let go at once"},
        {501.00, 1, 0, 280, 0, "the first line after it: taken out"},
        {505.00, 0, 0, 280, 0, "4 s after it: held, the seek was not lost with the commit of the frame before"},
    };
    int ok = 1;
    char line[512];
    for (unsigned i = 0; i < sizeof(steps) / sizeof(*steps); ++i)
    {
      unsigned tb[2] = {9999, 9999};
      const unsigned cover = steps[i].what == 1 ? M | 8 | 8 * S : steps[i].what == 4 ? GONE : 0;
      const int done = Covered14Seek(ctx, &d, steps[i].t * s, cover, steps[i].seek, tb);
      const int right = done && tb[0] == steps[i].top && tb[1] == steps[i].bottom;
      snprintf(line, sizeof line, "level 5, subtitles over a bar and seeks, %.2f s: %s (top %u, bottom %u; want %u, %u)",
               steps[i].t, steps[i].say, tb[0], tb[1], steps[i].top, steps[i].bottom);
      Check(right, line);
      ok &= right;
    }
    Check(ok, "level 5, subtitles over a bar and seeks: after a seek the first line holds the bar at once; a seek into a "
              "part without lines lets it go; the frame of a seek is the first after it that jumps; forced lines as "
              "subtitles");
    Free(&d);
    dvbridge_destroy(ctx);
  }
#endif

#if defined(DVBRIDGE_COVER_REACH) && defined(DVBRIDGE_DV_COVER_SUBTITLES)
  // 14f. (3.0) how far the area goes over a bar with something drawn in it: to the end of its line, not to the end of
  // the bar, and without a change of the area for each line (dvbridge_candidate_cover_reach())
  {
    // how far a rectangle reaches into the bars above and below
    static const struct
    {
      unsigned margins[4];
      int box[4];
      unsigned top, bottom;
    } boxes[] = {
        {{0, 0, 280, 280}, {900, 1900, 2900, 1960}, 0, 80},
        {{0, 0, 280, 280}, {900, 200, 2900, 260}, 80, 0},
        {{0, 0, 280, 280}, {900, 1700, 2900, 1880}, 0, 0},
        {{0, 0, 280, 280}, {0, 0, 3840, 2160}, 280, 280},
        {{0, 0, 280, 280}, {0, -40, 3840, 2300}, 280, 280},
        {{0, 0, 280, 280}, {900, 1960, 900, 2000}, 0, 0},
        {{480, 480, 0, 0}, {300, 1960, 3500, 2060}, 0, 0},
    };
    int ok = 1;
    char line[512];
    for (unsigned i = 0; i < sizeof(boxes) / sizeof(*boxes); ++i)
    {
      unsigned reach[4] = {9, 9, 9, 9};
      dvbridge_cover_reach(boxes[i].margins, boxes[i].box, reach);
      ok &= !reach[0] && !reach[1] && reach[2] == boxes[i].top && reach[3] == boxes[i].bottom;
    }
    Check(ok, "level 5, how far a box reaches into the bars: the rows above and below, within the raster; never the "
              "bars at the sides");
    struct dvbridge_context* ctx = dvbridge_create();
    struct md d = NewMetadata();
    AddL1(&d, 62, 1000, 3000);
    AddL5(&d, 0, 0, 0, 0);
    const unsigned M = DVBRIDGE_DV_COVER_MEASURED, S = DVBRIDGE_DV_COVER_SUBTITLES, G = DVBRIDGE_DV_COVER_GUESS;
    const double s = 1000000.0;
    // (time in seconds; what: 1 a line in the bottom bar down to row 1880 + rows, 2 the OSD over all of it with that
    // line, 3 the OSD alone, 4 the OSD supposed (not measured yet), 0 nothing; the bottom offset to be sent)
    static const struct
    {
      double t;
      int what;
      unsigned rows, bottom;
      const char* say;
    } steps[] = {
        {0.00, 0, 0, 280, "nothing drawn: the film's area"},
        {1.00, 1, 100, 152, "a line down to 100 rows in the bar: taken out to it, the rest of the bar left out"},
        {1.04, 1, 88, 152, "... one without a descending letter: the same area"},
        {4.00, 0, 0, 280, "over 2 s after it: let go"},
        {5.00, 1, 82, 152, "a second line, shorter: the bar is held from here, at the furthest of the two"},
        {8.00, 0, 0, 152, "between the lines: as they left it"},
        {9.00, 1, 82, 152, "a third: no change"},
        {12.00, 1, 160, 88, "one of two rows, further down: out to it"},
        {15.00, 0, 0, 88, "... and it stays there between the lines"},
        {16.00, 1, 84, 88, "a short one again: no change"},
        {17.00, 2, 84, 0, "the OSD over all of the bar: the whole bar"},
        {18.00, 1, 84, 0, "the OSD gone, a line still there: held 2 s, as anything drawn"},
        {19.10, 1, 84, 88, "... and back to the lines after them"},
        {20.00, 0, 0, 88, "between the lines"},
        {21.00, 4, 0, 0, "the OSD supposed, not measured yet: the whole bar"},
        {21.04, 1, 84, 88, "measured, and it was a line: back at once"},
        {52.00, 0, 0, 280, "over 30 s without a line: the film's area"},
        {53.00, 1, 84, 184, "a line after that: out to it, not to the furthest of those before"},
        {54.00, 1, 250, 0, "a line that leaves less than a step of the bar: the whole bar"},
    };
    ok = 1;
    for (unsigned i = 0; i < sizeof(steps) / sizeof(*steps); ++i)
    {
      const struct dvbridge_geometry scope = {3840, 1600, 0, 280, 3840, 1600};
      struct dvbridge_candidate* c = dvbridge_prepare(ctx, d.m, d.size, steps[i].t * s, scope, false);
      const int w = steps[i].what;
      const unsigned reach[4] = {0, 0, 0, w == 1 ? steps[i].rows : w ? 280 : 0};
      const unsigned subs[4] = {0, 0, 0, w == 1 || w == 2 ? steps[i].rows : 0};
      const unsigned cover = w == 1 || w == 2 ? M | 8 | 8 * S : w == 3 ? M | 8 : w == 4 ? G | 8 : 0;
      int done = c && (!cover || dvbridge_candidate_cover_reach(c, cover, reach, subs));
      const struct frame f = Read(c);
      done = done && Full(&f) && f.hasL5 && dvbridge_commit(ctx, c);
      dvbridge_candidate_destroy(c);
      const int right = done && f.l5[2] == 280 && f.l5[3] == steps[i].bottom;
      snprintf(line, sizeof line, "level 5, the area to the end of the line in a bar, %.2f s: %s (bottom %u; want %u)",
               steps[i].t, steps[i].say, f.l5[3], steps[i].bottom);
      Check(right, line);
      ok &= right;
    }
    Check(ok, "level 5, the area to the end of the line in a bar: one area for lines of the same rows, the furthest of "
              "them while they keep coming, the whole bar only for what fills it");
    // twenty lines of one and two rows, one every 3 s: the area changes at most three times (it opens, is held from the
    // second, and goes out once to the two rows)
    unsigned last = 280, times = 0;
    dvbridge_destroy(ctx);
    ctx = dvbridge_create();
    for (int i = 0; i < 20 * 72; ++i)
    {
      const struct dvbridge_geometry scope = {3840, 1600, 0, 280, 3840, 1600};
      struct dvbridge_candidate* c = dvbridge_prepare(ctx, d.m, d.size, i * s / 24.0, scope, false);
      const int number = i / 72, shown = i % 72 < 40;
      const unsigned rows = (number % 3 == 2 ? 150u : 84u) + (unsigned)(number % 4) * 3u;
      const unsigned reach[4] = {0, 0, 0, shown ? rows : 0};
      if (c && shown)
        dvbridge_candidate_cover_reach(c, M | 8 | 8 * S, reach, reach);
      const struct frame f = Read(c);
      if (c)
        dvbridge_commit(ctx, c);
      dvbridge_candidate_destroy(c);
      if (f.l5[3] != last)
        ++times;
      last = f.l5[3];
    }
    snprintf(line, sizeof line, "level 5, twenty lines of one and two rows in a bar, one every 3 s: the area changes %u "
             "times (want 1 to 3), and ends at %u (want 88)", times, last);
    Check(times >= 1 && times <= 3 && last == 88, line);
    Free(&d);
    dvbridge_destroy(ctx);
  }
#endif

#ifdef DVBRIDGE_BLACK_STEP
  BlackStepTests();
#endif

#ifdef DVBRIDGE_OWN_METADATA
  OwnMetadataTests();
#endif

#ifdef DVBRIDGE_FORM
  FormTests();
#ifdef DVBRIDGE_L5_ZERO
  WholeAreaTests();
#endif
  FormBytes();
#endif

#ifdef DVBRIDGE_MEASURED_AREA
  MeasuredAreaTests();
#endif

#ifdef DVBRIDGE_BRIGHTER
  BrighterTests();
#endif

#if defined(DVBRIDGE_BRIGHTER) && defined(DVBRIDGE_BRIGHTER_SHAPE)
  BrighterShapeTests();
#endif

#ifdef DVBRIDGE_L2_REPEATED
  L2RepeatedTests();
#ifdef DVBRIDGE_L1_L5_FIRST
  L1L5FirstTests();
#endif
#endif

  printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "ALL PASSED");
  return g_failures != 0;
}
