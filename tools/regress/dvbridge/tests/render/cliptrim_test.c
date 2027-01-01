// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the clip trim of level 8 in the mapping of Dolby
// Vision to a display (dvbridge_level1_clip() and dvbridge_display_mapping() of dvbridge_placebo.c; dvbridge_trims.h
// says what is taken and why), against the rule computed apart here in double precision, and through libplacebo's own
// table of the tone curve (pl_tone_map_generate(), with the parameters as libplacebo's colour mapping sets them):
// - in one direction nothing changes: no clip trim (2048, or 0 where FFmpeg read none), a code below 2048 (also in
//   one block of a blend), the trims of the mapping off, metadata without a level 254 block, a block for the target
//   at 2048 among others, the nearest block below at 2048 and a farther one with a code, a block whose target is not
//   known, two blocks of the nearest target, a source no brighter than the display or than the block above, a scene
//   already at 4095: the clip is 0, and the tone table is that of the mapping without it, bit for bit;
// - in the other, the first block for the display's target moves the scene's brightest by one 12-bit PQ code for each
//   code above 2048; else the nearest block below the target and the nearest above it by (Tu - T) / (Tu - Tb) and
//   (T - Tb) / (Tu - Tb) of the code of each, the source's peak S as the top where no block is above, and the
//   nearest block
//   above whole where none is below; never past 4095. The tone table is then that of a scene whose brightest is there.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: cliptrim_test
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <libplacebo/colorspace.h>
#include <libplacebo/shaders/colorspace.h>
#include <libplacebo/tone_mapping.h>

#include "dvbridge_core.h"
#include "dvbridge_placebo.h"

static int g_failures, g_checks;
static void Check(int ok, const char* id, const char* what)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, what);
  ++g_checks;
  if (!ok)
    ++g_failures;
}

#define LUT_MAX 1024

// SMPTE ST 2084, apart from the bridge's
static double Pq(double nits)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double y = pow(nits / 10000.0, m1);
  return pow((c1 + c2 * y) / (1.0 + c3 * y), m2);
}
static unsigned Pq12(double nits)
{
  return (unsigned)floor(Pq(nits) * 4095.0 + 0.5);
}

// a level 8 block: its target_display_index and clip_trim; a level 10 block of that index with target_max_pq l10
// where l10 is set
struct Block
{
  unsigned index, clip, l10;
};
#define MAX_BLOCKS 4
struct Scene
{
  const char* name;
  unsigned max, avg; // level 1 (its minimum 0)
  unsigned source;   // source_max_pq
  int cm40;          // a level 254 block
  int blocks;
  struct Block block[MAX_BLOCKS];
  int l3max; // a level 3 block with this max offset (codes of 2048 less 2048), where set
};

// the target of a block (12-bit PQ), apart from the bridge: its level 10 block, else the peak published for its
// preset (100, 600, 1000 and 2000 cd/m2 for the indices used here)
static unsigned TargetOf(const struct Block* b)
{
  if (b->l10)
    return b->l10;
  switch (b->index)
  {
    case 1:
      return Pq12(100.0);
    case 27:
      return Pq12(600.0);
    case 48:
    case 49:
      return Pq12(1000.0);
    case 37:
      return Pq12(2000.0);
  }
  return 0;
}

static AVDOVIMetadata* Metadata(const struct Scene* s, size_t* size)
{
  AVDOVIMetadata* m = av_dovi_metadata_alloc(size);
  if (!m)
    return NULL;
  av_dovi_get_color(m)->source_min_pq = 62;
  av_dovi_get_color(m)->source_max_pq = s->source;
  int n = 0;
  AVDOVIDmData* e = av_dovi_get_ext(m, n++);
  e->level = 1;
  e->l1.min_pq = 0;
  e->l1.max_pq = s->max;
  e->l1.avg_pq = s->avg;
  if (s->l3max)
  {
    e = av_dovi_get_ext(m, n++);
    e->level = 3;
    e->l3.min_pq_offset = 2048;
    e->l3.max_pq_offset = 2048 + s->l3max;
    e->l3.avg_pq_offset = 2048;
  }
  for (int i = 0; i < s->blocks; ++i)
  {
    e = av_dovi_get_ext(m, n++);
    e->level = 8;
    e->l8.target_display_index = s->block[i].index;
    e->l8.trim_slope = e->l8.trim_offset = e->l8.trim_power = 2048;
    e->l8.trim_chroma_weight = e->l8.trim_saturation_gain = e->l8.ms_weight = 2048;
    e->l8.target_mid_contrast = 2048;
    e->l8.clip_trim = s->block[i].clip;
    if (s->block[i].l10)
    {
      e = av_dovi_get_ext(m, n++);
      e->level = 10;
      e->l10.target_display_index = s->block[i].index;
      e->l10.target_max_pq = s->block[i].l10;
      e->l10.target_min_pq = 0;
      e->l10.target_primary_index = 2;
    }
  }
  if (s->cm40)
  {
    e = av_dovi_get_ext(m, n++);
    e->level = 254;
    e->l254.dm_mode = 0;
    e->l254.dm_version_index = 2;
  }
  m->num_ext_blocks = n;
  return m;
}

struct Made
{
  float lut[LUT_MAX];
  float max_pq_y;
};

// the mapping of the scene (level1: NULL for none) and the table of its tone curve, as l1min_test.c makes it
static void Make(const struct dvbridge_hdr10_mapping* m, unsigned max, unsigned avg,
                 const struct dvbridge_level1* level1, struct Made* out)
{
  static const int size[3] = {48, 32, 256};
  struct pl_color_space source = {.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ};
  source.hdr.max_pq_y = max / 4095.0f;
  source.hdr.avg_pq_y = avg / 4095.0f;
  struct pl_color_space target;
  struct pl_color_map_params params;
  dvbridge_display_mapping(m, size, &source, &target, &params, level1);
  out->max_pq_y = source.hdr.max_pq_y;
  pl_color_space_infer_map(&source, &target);
  struct pl_tone_map_params tone = {
      .function = params.tone_mapping_function,
      .constants = params.tone_constants,
      .input_scaling = PL_HDR_PQ,
      .output_scaling = PL_HDR_PQ,
      .lut_size = params.lut_size ? params.lut_size : pl_color_map_default_params.lut_size,
      .hdr = source.hdr,
  };
  pl_color_space_nominal_luma_ex(pl_nominal_luma_params(.color = &source, .metadata = params.metadata,
                                                        .scaling = tone.input_scaling, .out_min = &tone.input_min,
                                                        .out_max = &tone.input_max, .out_avg = &tone.input_avg));
  pl_color_space_nominal_luma_ex(pl_nominal_luma_params(.color = &target, .metadata = PL_HDR_METADATA_HDR10,
                                                        .scaling = tone.output_scaling, .out_min = &tone.output_min,
                                                        .out_max = &tone.output_max));
  pl_tone_map_params_infer(&tone);
  if (fabsf(tone.input_max - tone.output_max) < 1e-6f)
    tone.output_max = tone.input_max;
  if (fabsf(tone.input_min - tone.output_min) < 1e-6f)
    tone.output_min = tone.input_min;
  const float black = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, PL_COLOR_HDR_BLACK);
  if (tone.input_min <= black)
    tone.input_min = 0.0f;
  if (tone.output_min <= black)
    tone.output_min = 0.0f;
  if (!params.inverse_tone_mapping)
    tone.input_max = fmaxf(tone.input_max, tone.output_max);
  if (tone.lut_size > LUT_MAX)
    tone.lut_size = LUT_MAX;
  memset(out->lut, 0, sizeof(out->lut));
  pl_tone_map_generate(out->lut, &tone);
}

struct Display
{
  const char* name;
  int sdr;
  float peak;
  int trims;
};

static struct dvbridge_hdr10_mapping MappingOf(const struct Display* d)
{
  struct dvbridge_hdr10_mapping m;
  if (d->sdr)
  {
    m = dvbridge_sdr_mapping_custom(d->peak, 2.4f, NULL);
  }
  else
  {
    memset(&m, 0, sizeof(m));
    m.enabled = true;
    m.peak = d->peak;
    m.gamut = DVBRIDGE_HDR10_GAMUT_BT2020;
    m.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
  }
  m.trims = d->trims;
  return m;
}

enum Kind
{
  OWN,   // the block for the display's target, whole
  BELOW, // the nearest block below, the source's peak above: (S - T) / (S - Tb)
  BLEND, // the nearest below and the nearest above: (Tu - T) / (Tu - Tb) and (T - Tb) / (Tu - Tb)
  ABOVE, // the nearest block above, none below: whole
};

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  static const struct Display hdr = {"hdr1000", 0, 1000.0f, 1}, hdr_off = {"hdr1000-trims-off", 0, 1000.0f, 0},
                              ll = {"ll1202", 0, 1202.3f, 1}, sdr = {"sdr100", 1, 100.0f, 1},
                              sdr_off = {"sdr100-trims-off", 1, 100.0f, 0};
  const unsigned t1202 = Pq12(1202.3), t2000 = Pq12(2000.0), t3000 = Pq12(3000.0);
  // the brightest moved: its display, the scene, the rule, the blocks taken (first; second, -1 where one)
  struct Moved
  {
    const struct Display* d;
    struct Scene s;
    enum Kind kind;
    int first, second;
    const char* what;
  };
  const struct Moved moved[] = {
      {&hdr, {"own48-x2000", 3388, 1227, 3696, 1, 1, {{48, 2176, 0}}, 0}, OWN, 0, -1,
       "the block for 1000 cd/m2 (preset 48), +128 at a scene of 2000 cd/m2: one code for each"},
      {&hdr, {"own48-x4000", 3696, 1227, 3696, 1, 1, {{48, 2304, 0}}, 0}, OWN, 0, -1,
       "the block for 1000 cd/m2, +256 at a scene of 4000 cd/m2"},
      {&hdr, {"own48-x600", 2851, 1227, 3696, 1, 1, {{48, 2304, 0}}, 0}, OWN, 0, -1,
       "the block for 1000 cd/m2, +256 at a scene of 600 cd/m2 (taken above the display's peak)"},
      {&hdr, {"own48-clamp", 4000, 1227, 3696, 1, 1, {{48, 2304, 0}}, 0}, OWN, 0, -1,
       "the block for 1000 cd/m2, +256 at a scene of 4000 (code): the brightest stops at 4095"},
      {&hdr, {"own48-l3", 3388, 1227, 3696, 1, 1, {{48, 2176, 0}}, 64}, OWN, 0, -1,
       "the block for 1000 cd/m2, +128 at a scene whose level 3 adds 64 (of 2048) to its brightest"},
      {&hdr, {"own20-l10", 3388, 1227, 3696, 1, 1, {{20, 2112, 3079}}, 0}, OWN, 0, -1,
       "a block of index 20 whose level 10 block is for 1000 cd/m2, +64"},
      {&hdr, {"own-first-of-two", 3388, 1227, 3696, 1, 2, {{48, 2176, 0}, {49, 2304, 0}}, 0}, OWN, 0, -1,
       "two blocks for 1000 cd/m2 (presets 48 and 49): the first, +128"},
      {&hdr, {"own-among-others", 3388, 1227, 3696, 1, 3, {{1, 2304, 0}, {27, 2240, 0}, {48, 2176, 0}}, 0}, OWN, 2,
       -1, "blocks for 100, 600 and 1000 cd/m2: the one for 1000, +128, whole, and no other"},
      {&hdr, {"below1-x2000", 3388, 1227, 3696, 1, 1, {{1, 2176, 0}}, 0}, BELOW, 0, -1,
       "the one block, for 100 cd/m2, +128, a source of 4000 cd/m2: (S - T) / (S - Tb) of it"},
      {&hdr, {"below1-x4000", 3696, 1227, 3696, 1, 1, {{1, 2304, 0}}, 0}, BELOW, 0, -1,
       "the one block, for 100 cd/m2, +256, a source of 4000 cd/m2"},
      {&hdr, {"below-nearest-of-two", 3388, 1227, 3696, 1, 2, {{1, 2304, 0}, {27, 2176, 0}}, 0}, BELOW, 1, -1,
       "blocks for 100 (+256) and 600 cd/m2 (+128), none above: the one for 600 by (S - T) / (S - Tb)"},
      {&hdr, {"blend-1-37", 3388, 1227, 3696, 1, 2, {{1, 2176, 0}, {37, 2048, 0}}, 0}, BLEND, 0, 1,
       "blocks for 100 (+128) and 2000 cd/m2 (2048): (Tu - T) / (Tu - Tb) of the one below"},
      {&hdr, {"blend-27-37", 3696, 1227, 3696, 1, 2, {{27, 2048, 0}, {37, 2304, 0}}, 0}, BLEND, 0, 1,
       "blocks for 600 (2048) and 2000 cd/m2 (+256): (T - Tb) / (Tu - Tb) of the one above"},
      {&hdr, {"blend-37-1-reversed", 3388, 1227, 3696, 1, 2, {{37, 2048, 0}, {1, 2176, 0}}, 0}, BLEND, 1, 0,
       "blocks for 2000 (2048) and 100 cd/m2 (+128), in that order: the same blend"},
      {&hdr, {"blend-27-37-both", 3388, 1227, 3696, 1, 2, {{27, 2176, 0}, {37, 2112, 0}}, 0}, BLEND, 0, 1,
       "blocks for 600 (+128) and 2000 cd/m2 (+64): the blend of the two codes"},
      {&hdr, {"above37", 3388, 1227, 3696, 1, 1, {{37, 2304, 0}}, 0}, ABOVE, 0, -1,
       "the one block, for 2000 cd/m2 (preset 37), +256, none below: whole"},
      {&hdr, {"above-nearest-of-two", 3388, 1227, 3696, 1, 2, {{37, 2176, 0}, {20, 2304, t3000}}, 0}, ABOVE, 0, -1,
       "blocks for 2000 (+128) and 3000 cd/m2 (+256, level 10), none below: the one for 2000, whole"},
      {&ll, {"below1-x2000", 3388, 1227, 3696, 1, 1, {{1, 2176, 0}}, 0}, BELOW, 0, -1,
       "Low-Latency at 1202 cd/m2: the one block, for 100 cd/m2, +128, a source of 4000 cd/m2"},
      {&ll, {"below48-x4000", 3696, 1227, 3696, 1, 1, {{48, 2304, 0}}, 0}, BELOW, 0, -1,
       "Low-Latency: the one block, for 1000 cd/m2, +256, a source of 4000 cd/m2"},
      {&ll, {"own20-l10", 3388, 1227, 3696, 1, 1, {{20, 2176, t1202}}, 0}, OWN, 0, -1,
       "Low-Latency: a block of index 20 whose level 10 block is for its 1202 cd/m2, +128"},
      {&ll, {"below-nearest-of-three", 3388, 1227, 3696, 1, 3, {{1, 2304, 0}, {27, 2240, 0}, {48, 2176, 0}}, 0},
       BELOW, 2, -1, "Low-Latency, blocks for 100, 600 and 1000 cd/m2 (+256, +192, +128): the one for 1000"},
      {&ll, {"blend-48-37", 3388, 1227, 3696, 1, 2, {{48, 2176, 0}, {37, 2048, 0}}, 0}, BLEND, 0, 1,
       "Low-Latency, blocks for 1000 (+128) and 2000 cd/m2 (2048): (Tu - T) / (Tu - Tb) of the one below"},
      {&ll, {"blend-1-37-both", 3388, 1227, 3696, 1, 2, {{1, 2304, 0}, {37, 2304, 0}}, 0}, BLEND, 0, 1,
       "Low-Latency, blocks for 100 and 2000 cd/m2, +256 in both: the blend of the two codes"},
      {&sdr, {"own1-x450", 2724, 1227, 3079, 1, 1, {{1, 2258, 0}}, 0}, OWN, 0, -1,
       "SDR with its trims on: the block for 100 cd/m2, +210, a scene of 450 cd/m2"},
      {&sdr, {"above-nearest-of-two", 3079, 1227, 3079, 1, 2, {{27, 2176, 0}, {48, 2048, 0}}, 0}, ABOVE, 0, -1,
       "SDR with its trims on: blocks for 600 (+128) and 1000 cd/m2 (2048), a source of 1000: the one for 600"},
  };
  struct Same
  {
    const struct Display* d;
    struct Scene s;
    const char* what;
  };
  const struct Same same[] = {
      {&hdr, {"none-neutral", 3388, 1227, 3696, 1, 1, {{48, 2048, 0}}, 0}, "a clip trim of 2048"},
      {&hdr, {"none-absent", 3388, 1227, 3696, 1, 1, {{48, 0, 0}}, 0},
       "no clip trim (0, as FFmpeg leaves a block too short to carry one)"},
      {&hdr, {"none-negative", 3388, 1227, 3696, 1, 1, {{48, 1920, 0}}, 0}, "a code below 2048 (-128)"},
      {&hdr, {"none-negative-below", 3388, 1227, 3696, 1, 1, {{1, 1792, 0}}, 0},
       "a code below 2048 (-256) in the one block, for 100 cd/m2"},
      {&hdr, {"none-blend-negative", 3388, 1227, 3696, 1, 2, {{27, 2176, 0}, {37, 1920, 0}}, 0},
       "blocks for 600 (+128) and 2000 cd/m2 (-128): a code below 2048 in the blend"},
      {&hdr, {"none-blend-absent", 3388, 1227, 3696, 1, 2, {{27, 2176, 0}, {37, 0, 0}}, 0},
       "blocks for 600 (+128) and 2000 cd/m2 (no clip trim, 0): a block of the blend without one"},
      {&hdr, {"none-below-farther", 3388, 1227, 3696, 1, 2, {{1, 2176, 0}, {27, 2048, 0}}, 0},
       "blocks for 100 (+128) and 600 cd/m2 (2048): the nearest below has none, the farther is not taken"},
      {&hdr,
       {"none-own-neutral-among-others", 3388, 1227, 3696, 1, 4, {{1, 2176, 0}, {27, 2176, 0}, {48, 2048, 0},
                                                                  {37, 2176, 0}}, 0},
       "blocks for 100, 600 and 2000 cd/m2 (+128) and one for 1000 (2048): the one for the target, none"},
      {&hdr_off, {"none-trims-off", 3388, 1227, 3696, 1, 1, {{48, 2304, 0}}, 0},
       "the trims of the mapping off (+256 for its target)"},
      {&hdr_off, {"none-trims-off-below", 3388, 1227, 3696, 1, 1, {{1, 2304, 0}}, 0},
       "the trims of the mapping off (+256, the one block below)"},
      {&sdr_off, {"none-trims-off-sdr", 2724, 1227, 3079, 1, 1, {{1, 2258, 0}}, 0},
       "SDR with its trims off, as by default (+210 for its target)"},
      {&hdr, {"none-no-cm40", 3388, 1227, 3696, 0, 1, {{48, 2304, 0}}, 0},
       "metadata without a level 254 block (+256 for the target)"},
      {&hdr, {"none-source-1000", 2720, 1227, 3079, 1, 1, {{1, 2258, 0}}, 0},
       "the one block, for 100 cd/m2, +210, a source of 1000 cd/m2 on a display of 1000"},
      {&ll, {"none-source-1000", 2720, 1227, 3079, 1, 1, {{1, 2258, 0}}, 0},
       "Low-Latency: the one block, for 100 cd/m2, +210, a source of 1000 cd/m2"},
      {&hdr, {"none-unknown-target", 3388, 1227, 3696, 1, 1, {{20, 2304, 0}}, 0},
       "the one block of index 20 and no level 10 block for it: its target not known"},
      {&hdr, {"none-unknown-with-known", 3388, 1227, 3696, 1, 2, {{1, 2176, 0}, {20, 2176, 0}}, 0},
       "a block for 100 cd/m2 (+128) and one of index 20 with no level 10 block: a target not known"},
      {&hdr, {"none-tie-above", 3388, 1227, 3696, 1, 2, {{37, 2176, 0}, {20, 2304, t2000}}, 0},
       "two blocks for 2000 cd/m2 (preset 37, +128; index 20 with level 10, +256), none below"},
      {&ll, {"none-tie-below", 3388, 1227, 3696, 1, 2, {{48, 2176, 0}, {49, 2304, 0}}, 0},
       "Low-Latency, two blocks for 1000 cd/m2 (presets 48 and 49, +128 and +256)"},
      {&hdr, {"none-above-at-source", 3300, 1227, 3388, 1, 1, {{37, 2176, 0}}, 0},
       "the one block, for 2000 cd/m2, +128, a source of 2000 cd/m2"},
      {&hdr, {"none-blend-above-source", 3300, 1227, 3388, 1, 2, {{1, 2176, 0}, {37, 2048, 0}}, 0},
       "blocks for 100 (+128) and 2000 cd/m2, a source of 2000 cd/m2"},
      {&sdr, {"none-above-farther", 3079, 1227, 3079, 1, 2, {{27, 2048, 0}, {48, 2176, 0}}, 0},
       "SDR with its trims on: blocks for 600 (2048) and 1000 cd/m2 (+128): the farther is not taken"},
      {&hdr, {"none-at-4095", 4095, 1227, 4095, 1, 1, {{48, 2304, 0}}, 0}, "a scene already at 4095 (+256)"},
  };
  char id[200], what[700];
  static struct Made with, without, plain;

  for (size_t i = 0; i < sizeof(moved) / sizeof(*moved); ++i)
  {
    const struct Moved* c = &moved[i];
    const struct Scene* s = &c->s;
    const struct dvbridge_hdr10_mapping m = MappingOf(c->d);
    size_t size = 0;
    AVDOVIMetadata* md = Metadata(s, &size);
    struct dvbridge_level1 l1;
    const int read = md && dvbridge_level1_effective(md, size, &l1);
    struct dvbridge_level1 l1_plain = l1;
    if (read)
      dvbridge_level1_clip(md, size, &m, &l1);
    // the rule, apart: T the display's target, S the source's peak, Tb and Tu the targets of the blocks taken
    const double t = Pq12(c->d->peak) / 4095.0, src = s->source / 4095.0;
    const struct Block* b0 = &s->block[c->first];
    const struct Block* b1 = c->second >= 0 ? &s->block[c->second] : NULL;
    double w0 = 1.0, w1 = 0.0;
    if (c->kind == BELOW)
    {
      const double tb = TargetOf(b0) / 4095.0;
      w0 = (src - t) / (src - tb);
    }
    else if (c->kind == BLEND)
    {
      const double tb = TargetOf(b0) / 4095.0, tu = TargetOf(b1) / 4095.0;
      w0 = (tu - t) / (tu - tb);
      w1 = (t - tb) / (tu - tb);
    }
    const unsigned code0 = b0->clip, code1 = b1 ? b1->clip : 0;
    double add = w0 * ((double)code0 - 2048.0) / 4095.0;
    if (b1)
      add += w1 * ((double)code1 - 2048.0) / 4095.0;
    const double room = 1.0 - (double)l1.max;
    const double expect = add < room ? add : room;
    snprintf(id, sizeof(id), "clip-%s-%s", c->d->name, s->name);
    snprintf(what, sizeof(what),
             "%s: codes %u %u, shares %.6f %.6f (expected %u %u, %.6f %.6f), adds %.7f (expected %.7f, %.2f codes) "
             "to the brightest %.1f",
             c->what, l1.clip_code[0], l1.clip_code[1], (double)l1.clip_weight[0], (double)l1.clip_weight[1], code0,
             code1, w0, w1, (double)l1.clip, expect, expect * 4095.0, (double)l1.max * 4095.0);
    const bool from_l10 = b0->l10 || (b1 && b1->l10);
    Check(read && l1.clip_code[0] == code0 && l1.clip_code[1] == code1 && fabs(l1.clip_weight[0] - w0) < 1e-6 &&
              fabs(l1.clip_weight[1] - w1) < 1e-6 && fabs(l1.clip - expect) < 2e-7 && l1.clip > 0.0f &&
              l1.clip_l10 == from_l10,
          id, what);
    // the mapping reads the brightest moved, and its table is that of a scene whose brightest is there
    Make(&m, s->max, s->avg, read ? &l1 : NULL, &with);
    snprintf(id, sizeof(id), "map-%s-%s", c->d->name, s->name);
    const float top = fminf(l1.max + l1.clip, 1.0f);
    snprintf(what, sizeof(what), "the mapping starts from the brightest %.2f (level 1 with level 3 and the clip: %.2f)",
             (double)with.max_pq_y * 4095.0, ((double)l1.max + (double)l1.clip) * 4095.0);
    Check(with.max_pq_y == top && top <= 1.0f, id, what);
    struct dvbridge_level1 there = l1_plain;
    there.max = top;
    there.applied = 1;
    there.avg = l1.avg;
    Make(&m, s->max, s->avg, &there, &plain);
    double worst = 0.0;
    for (int k = 0; k < LUT_MAX; ++k)
      worst = fmax(worst, fabs((double)with.lut[k] - (double)plain.lut[k]));
    snprintf(id, sizeof(id), "table-%s-%s", c->d->name, s->name);
    snprintf(what, sizeof(what), "its tone table is that of the scene with its brightest there: largest difference %.9f",
             worst);
    Check(worst == 0.0, id, what);
    // ... and not that of the scene without the clip
    Make(&m, s->max, s->avg, &l1_plain, &without);
    worst = 0.0;
    for (int k = 0; k < LUT_MAX; ++k)
      worst = fmax(worst, fabs((double)with.lut[k] - (double)without.lut[k]));
    snprintf(id, sizeof(id), "moves-%s-%s", c->d->name, s->name);
    snprintf(what, sizeof(what), "the table without the clip differs: largest difference %.6f", worst);
    Check(worst > 0.0, id, what);
    av_free(md);
  }

  for (size_t i = 0; i < sizeof(same) / sizeof(*same); ++i)
  {
    const struct Same* c = &same[i];
    const struct dvbridge_hdr10_mapping m = MappingOf(c->d);
    size_t size = 0;
    AVDOVIMetadata* md = Metadata(&c->s, &size);
    struct dvbridge_level1 l1;
    const int read = md && dvbridge_level1_effective(md, size, &l1);
    const struct dvbridge_level1 l1_plain = l1;
    if (read)
      dvbridge_level1_clip(md, size, &m, &l1);
    snprintf(id, sizeof(id), "same-%s-%s", c->d->name, c->s.name);
    snprintf(what, sizeof(what), "%s: nothing taken (codes %u %u, shares %.6f %.6f, adds %.7f)", c->what,
             l1.clip_code[0], l1.clip_code[1], (double)l1.clip_weight[0], (double)l1.clip_weight[1],
             (double)l1.clip);
    Check(read && l1.clip_code[0] == 0 && l1.clip_code[1] == 0 && l1.clip_weight[0] == 0.0f &&
              l1.clip_weight[1] == 0.0f && l1.clip == 0.0f && !l1.clip_l10,
          id, what);
    Make(&m, c->s.max, c->s.avg, &l1, &with);
    Make(&m, c->s.max, c->s.avg, &l1_plain, &without);
    snprintf(id, sizeof(id), "table-same-%s-%s", c->d->name, c->s.name);
    Check(with.max_pq_y == without.max_pq_y && !memcmp(with.lut, without.lut, sizeof(with.lut)), id,
          "the tone table of the mapping is that without level 8, bit for bit");
    av_free(md);
  }


  // Level 10 can give targets one PQ code apart. The nearest two on either
  // side decide the tie, regardless of the order in which the blocks arrived.
  {
    const unsigned targets[][3] = {{2800, 2801, 2802}, {3300, 3301, 3302},
                                  {2790, 2800, 2802}, {3300, 3302, 3312}};
    const int permutations[][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2},
                                   {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    const struct dvbridge_hdr10_mapping m = MappingOf(&hdr);
    for (int c = 0; c < 4; ++c)
    {
      const int below = c % 2 == 0;
      const int ambiguous = c < 2;
      const int nearest = below ? 2 : 0;
      const unsigned code = 2176 + nearest * 32;
      const double share = below ? (3696.0 - Pq12(hdr.peak)) / (3696.0 - targets[c][nearest]) : 1.0;
      const double expected = ambiguous ? 0.0 : share * (code - 2048.0) / 4095.0;
      for (int p = 0; p < 6; ++p)
      {
        struct Scene s = {"order", 3388, 1227, 3696, 1, 3, {{0}}, 0};
        for (int j = 0; j < 3; ++j)
        {
          const int part = permutations[p][j];
          s.block[j] = (struct Block){20 + part, 2176 + part * 32, targets[c][part]};
        }
        size_t len = 0;
        AVDOVIMetadata* md = Metadata(&s, &len);
        struct dvbridge_level1 l1 = {0};
        const int read = md && dvbridge_level1_effective(md, len, &l1);
        const struct dvbridge_level1 l1_plain = l1;
        if (read)
          dvbridge_level1_clip(md, len, &m, &l1);
        const char* side = below ? "below" : "above";
        if (ambiguous)
          snprintf(id, sizeof(id), "same-hdr1000-none-tie-%s-order-%d", side, p);
        else
          snprintf(id, sizeof(id), "clip-hdr1000-%s-nearest-order-%d", side, p);
        snprintf(what, sizeof(what), "targets %u %u %u: %.5f PQ codes, wanted %.5f",
                 s.block[0].l10, s.block[1].l10, s.block[2].l10,
                 (double)l1.clip * 4095, expected * 4095);
        Check(read && fabs(l1.clip - expected) < 2e-7 && l1.clip_l10 == !ambiguous &&
                  l1.clip_code[0] == (ambiguous ? 0 : code) && l1.clip_code[1] == 0 &&
                  fabs(l1.clip_weight[0] - (ambiguous ? 0.0 : share)) < 1e-6 &&
                  l1.clip_weight[1] == 0.0f, id, what);
        if (ambiguous)
        {
          Make(&m, s.max, s.avg, &l1, &with);
          Make(&m, s.max, s.avg, &l1_plain, &without);
          snprintf(id, sizeof(id), "table-same-hdr1000-none-tie-%s-order-%d", side, p);
          Check(with.max_pq_y == without.max_pq_y && !memcmp(with.lut, without.lut, sizeof(with.lut)),
                id, "an ambiguous target leaves the tone table byte for byte unchanged");
        }
        av_free(md);
      }
    }
  }

  // Compare a repeated neighbor to the original block alone, and a conflicting pair to a known tie
  // (same target, different clip). Keep the original order, weights and tone table in both directions.
  for (int side = 0; side < 2; ++side)
  {
    const struct Display* d = side ? &hdr : &ll;
    const struct dvbridge_hdr10_mapping m = MappingOf(d);
    const unsigned pq = side ? 3388 : 2851;
    const char* cases[] = {"single", "different-clip", "alias", "repeat", "vector", "white", "unknown", "minimum"};
    struct dvbridge_level1 ref[2] = {{0}};
    struct Made table[2] = {0};
    for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
    {
      const struct Scene s = {"repeat", 3388, 1227, 3696, 1, k ? 2 : 1,
                              {{20, 2176, pq}, {k == 3 ? 20u : 21u, k == 1 ? 2304u : 2176u, pq}}, 0};
      size_t len = 0;
      AVDOVIMetadata* md = Metadata(&s, &len);
      struct dvbridge_level1 l1 = {0};
      snprintf(id, sizeof(id), "neighbor-%s-%s", d->name, cases[k]);
      if (!md || !dvbridge_level1_effective(md, len, &l1))
      {
        Check(0, id, "cannot read the scene");
        av_free(md);
        break;
      }
      for (int i = 0; i < s.blocks; ++i)
      {
        AVDOVIDmData* a = av_dovi_get_ext(md, 1 + i * 2);
        AVDOVIDmData* b = av_dovi_get_ext(md, 2 + i * 2);
        // Seven neutral 12-bit controls and a clip code, then six saturation and six hue fields.
        const unsigned int clip = a->l8.clip_trim;
        const uint8_t l8[25] = {a->l8.target_display_index, 128, 8, 0, 128, 8, 0, 128, 8, 0, 128,
                                clip >> 8, clip & 255, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128};
        b->l10.target_primary_index = 255;
        const uint8_t l10[21] = {b->l10.target_display_index, pq >> 4, (pq & 15) << 4, 0, 255,
                                 132, 208, 64, 16, 51, 36, 120, 89, 34, 49, 16, 84, 61, 9, 64, 66};
        a->dvbridge_raw_magic = b->dvbridge_raw_magic = 0x41424456;
        a->dvbridge_original_length = sizeof(l8);
        b->dvbridge_original_length = sizeof(l10);
        memcpy(a->dvbridge_original_bytes, l8, sizeof(l8));
        memcpy(b->dvbridge_original_bytes, l10, sizeof(l10));
        if (i && k == 4)
          a->dvbridge_original_bytes[24] ^= 1;
        if (i && k == 5)
          b->dvbridge_original_bytes[20] ^= 1;
        if (i && k == 6)
          a->dvbridge_raw_magic = 0;
        if (i && k == 7)
          b->l10.target_min_pq = b->dvbridge_original_bytes[3] = 1;
      }
      dvbridge_level1_clip(md, len, &m, &l1);
      Make(&m, s.max, s.avg, &l1, &with);
      av_free(md);
      if (k < 2)
      {
        ref[k] = l1;
        table[k] = with;
        if (!k)
          Check(l1.clip > 0 && l1.clip_code[0] == 2176 && l1.clip_l10, id, "the single neighbor moves the peak");
        continue;
      }
      const int tie = k >= 4;
      const struct dvbridge_level1* expected = &ref[tie];
      Check(l1.clip == expected->clip && l1.clip_l10 == expected->clip_l10 &&
                !memcmp(l1.clip_code, expected->clip_code, sizeof(l1.clip_code)) &&
                !memcmp(l1.clip_weight, expected->clip_weight, sizeof(l1.clip_weight)) &&
                with.max_pq_y == table[tie].max_pq_y && !memcmp(with.lut, table[tie].lut, sizeof(with.lut)),
            id, tie ? "the same mapping as a real tie" : "the same mapping as the single neighbor");
    }
  }

  // no mapping, no metadata: nothing set, nothing read
  {
    struct dvbridge_level1 l1 = {.clip_l10 = true, .clip_code = {7, 7},
                                 .clip_weight = {1.0f, 1.0f}, .clip = 0.5f};
    const struct dvbridge_hdr10_mapping m = MappingOf(&hdr);
    dvbridge_level1_clip(NULL, 0, &m, &l1);
    Check(l1.clip_code[0] == 0 && l1.clip_code[1] == 0 && l1.clip_weight[0] == 0.0f && l1.clip_weight[1] == 0.0f &&
              l1.clip == 0.0f && !l1.clip_l10,
          "none-no-metadata", "no metadata: the clip of level 1 is cleared to none");
  }

  printf("checks: %d\n", g_checks);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
