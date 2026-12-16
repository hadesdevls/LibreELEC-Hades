// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image).
// 1. Which trim block of the Dolby Vision metadata the trim pass of the bridge takes for a display
// (dvbridge_trim_select(), dvbridge_placebo.c): a level 2 block for the display's peak first; where there is none, a
// level 8 block (content mapping v4.0) whose target is that peak, the target read from the level 10 block of its
// index or, without one, from the predefined targets that are published (dvbridge_trim_l8_preset_nits()); a target
// known neither way, two blocks for one target and a block for another display taken by none; in metadata of content
// mapping v4.0 (a level 254 block) no level 2 block, as a licensed decoder takes none there. The metadata are made
// here with FFmpeg's av_dovi_metadata_alloc(), a level 1 block and the trim blocks of each case; nothing is drawn.
// 2. What the codes of a block mean (dvbridge_trim_decode()): level 2 as ETSI TS 103 572 (4) to (8) give them, over
// the whole of PQ; level 8 with twice the range for slope, offset and power, over the range of PQ from black to the
// block's target.
// 3. The reference of the pass (dvbridge_trim_apply(), what the GLSL is tested against in trims_gpu_test.c) against
// what a licensed decoder made of the same blocks (trims_core_points.h): its tone table with one trim, at the inputs
// of its table without, for targets of 100, 1000 and 1202 cd/m2; level 8 with the decoder's black as the bottom of
// its range (the bridge maps black to 0). trims_core_points.h is not in the tree: it is a private input found by its
// SHA256 (inputs-dvbridge-trims.tsv), linked by run-dvbridge-render.sh.
// Prints "case", "decode" and "core" lines, "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: trims_test
#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "dvbridge_placebo.h"
#include "dvbridge_trims.h"
#include "trims_core_points.h"

static int g_failures;
static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

// a block of the case: its level (2, 8, 10, or 254: the metadata are of content mapping v4.0), the target (level 2:
// its target_max_PQ as cd/m2; levels 8 and 10: target_display_index), level 10's maximum and minimum (cd/m2; a maximum
// of 0 writes a maximum code at or below the minimum's) and the first code of the five trims (the others 2048)
struct block
{
  int level;
  unsigned target;
  double max_nits, min_nits;
  unsigned slope;
};
struct the_case
{
  const char* name;
  float peak;          // the display's
  struct block b[6];   // up to six, ended by level 0
  int found;           // whether a block must be taken
  unsigned level;      // ... of this level
  unsigned slope;      // ... with this first code
  unsigned blocks;     // the blocks listed
};

static AVDOVIMetadata* Make(const struct the_case* c, size_t* size)
{
  AVDOVIMetadata* m = av_dovi_metadata_alloc(size);
  if (!m)
    return NULL;
  int n = 0;
  AVDOVIDmData* l1 = av_dovi_get_ext(m, n++);
  l1->level = 1;
  l1->l1.min_pq = 62;
  l1->l1.avg_pq = 2000;
  l1->l1.max_pq = 3696;
  for (int i = 0; i < 6 && c->b[i].level; ++i)
  {
    const struct block* b = &c->b[i];
    AVDOVIDmData* e = av_dovi_get_ext(m, n++);
    e->level = (uint8_t)b->level;
    if (b->level == 2)
    {
      e->l2.target_max_pq = (uint16_t)dvbridge_trim_pq12((double)b->target);
      e->l2.trim_slope = (uint16_t)b->slope;
      e->l2.trim_offset = e->l2.trim_power = e->l2.trim_chroma_weight = e->l2.trim_saturation_gain = 2048;
      e->l2.ms_weight = 2048;
    }
    else if (b->level == 8)
    {
      e->l8.target_display_index = (uint8_t)b->target;
      e->l8.trim_slope = (uint16_t)b->slope;
      e->l8.trim_offset = e->l8.trim_power = e->l8.trim_chroma_weight = e->l8.trim_saturation_gain = 2048;
      e->l8.ms_weight = 2048;
    }
    else if (b->level == 10)
    {
      e->l10.target_display_index = (uint8_t)b->target;
      e->l10.target_min_pq = (uint16_t)dvbridge_trim_pq12(b->min_nits);
      e->l10.target_max_pq =
          b->max_nits > 0.0 ? (uint16_t)dvbridge_trim_pq12(b->max_nits) : e->l10.target_min_pq;
    }
    else if (b->level == 254)
    {
      e->l254.dm_mode = 0;
      e->l254.dm_version_index = 2;
    }
  }
  m->num_ext_blocks = n;
  return m;
}

static int Near(double a, double b, double tol)
{
  return fabs(a - b) <= tol;
}

// 2. the codes of a block of each level
static void Decode(void)
{
  const unsigned target = dvbridge_trim_pq12(1000.0);
  const unsigned code[5] = {2867, 2253, 2867, 2458, 2458};
  struct dvbridge_trim t2, t8, x;
  memset(&t2, 0, sizeof t2);
  memset(&t8, 0, sizeof t8);
  const bool r2 = dvbridge_trim_decode(&t2, 2, target, code);
  const bool r8 = dvbridge_trim_decode(&t8, 8, target, code);
  for (int i = 0; i < 2; ++i)
  {
    const struct dvbridge_trim* t = i ? &t8 : &t2;
    printf("decode level %u: S %.6f O %+.6f P %.6f CW %+.6f SG %+.6f, range %.6f..%.6f, active %d\n", t->level,
           t->gain, t->offset, t->power, t->chroma, t->saturation, t->range_lo, t->range_hi, t->active);
  }
  Check(r2 && t2.level == 2 && t2.active && Near(t2.gain, 2867 / 4096.0 + 0.5, 1e-6) &&
            Near(t2.offset, 2253 / 4096.0 - 0.5, 1e-6) && Near(t2.power, 2867 / 4096.0 + 0.5, 1e-6) &&
            Near(t2.chroma, 2458 / 4096.0 - 0.5, 1e-6) && Near(t2.saturation, 2458 / 4096.0 - 0.5, 1e-6) &&
            t2.range_lo == 0.0f && t2.range_hi == 1.0f,
        "decode level 2: TS 103 572 (4) to (8), over the whole of PQ");
  Check(r8 && t8.level == 8 && t8.active && Near(t8.gain, 1.0 + 819 / 2048.0, 1e-6) &&
            Near(t8.offset, 205 / 2048.0, 1e-6) && Near(t8.power, 1.0 + 819 / 2048.0, 1e-6) &&
            t8.chroma == t2.chroma && t8.saturation == t2.saturation && t8.range_lo == 0.0f &&
            Near(t8.range_hi, target / 4095.0, 1e-7),
        "decode level 8: twice the range of slope, offset and power, over black (0) to the target");
  const unsigned zero_power[5] = {2048, 2048, 0, 2048, 2048}, over[5] = {4096, 2048, 2048, 2048, 2048};
  Check(!dvbridge_trim_decode(&x, 8, target, zero_power) && dvbridge_trim_decode(&x, 2, target, zero_power) &&
            !dvbridge_trim_decode(&x, 2, target, over) && !dvbridge_trim_decode(&x, 3, target, code) &&
            !dvbridge_trim_decode(&x, 8, 0, code),
        "decode: refused a power of 0 in level 8 (in level 2 that code is 0.5), a code over 12 bits, another level, "
        "a level 8 target of 0");
}

// 3. the reference against the decoder's tables: within 1.5 codes of 12-bit PQ (the tables hold whole codes; the
// model's worst at any point is 1.28)
static void Core(void)
{
  const double luma[3] = {0.2627, 0.6780, 0.0593}; // not used: no chroma on these greys
  for (size_t k = 0; k < sizeof(kCoreSegments) / sizeof(*kCoreSegments); ++k)
  {
    const struct core_segment* s = &kCoreSegments[k];
    struct dvbridge_trim t;
    memset(&t, 0, sizeof t);
    const bool read = dvbridge_trim_decode(&t, s->level, s->target, s->code);
    if (s->level == 8)
      t.range_lo = (float)(s->black / 4095.0);
    double worst = 0.0;
    unsigned at = 0;
    for (unsigned i = 0; i < s->count; ++i)
    {
      const struct core_point* p = &kCorePoints[s->first + i];
      const double y3 = (double)t.target_nits;
      const double e = dvbridge_trim_pq_to_nits(p->y0 / 4095.0) / y3;
      const double in[3] = {e, e, e};
      double out[3];
      dvbridge_trim_apply(&t, luma, false, in, out);
      const double y = dvbridge_trim_nits_to_pq(out[0] * y3) * 4095.0;
      if (fabs(y - p->y) > worst)
      {
        worst = fabs(y - p->y);
        at = p->y0;
      }
    }
    printf("core %s: level %u, target %u, codes %u %u %u: %u points, worst %.2f codes (at %u)\n", s->name, s->level,
           s->target, s->code[0], s->code[1], s->code[2], s->count, worst, at);
    char what[160];
    snprintf(what, sizeof what, "core %s: the reference within 1.5 codes of the decoder's table", s->name);
    Check(read && worst <= 1.5, what);
  }
}

int main(void)
{
  static const struct the_case cases[] = {
      // level 2 alone, as before: the block for the display
      {"l2-for-1000", 1000, {{2, 1000, 0, 0, 2100}, {2, 600, 0, 0, 2200}}, 1, 2, 2100, 2},
      // level 8 alone, its target a published preset (48: 1000 cd/m2, P3; 27: 600 cd/m2)
      {"l8-preset-48", 1000, {{8, 48, 0, 0, 2300}, {8, 27, 0, 0, 2400}}, 1, 8, 2300, 2},
      {"l8-preset-27", 600, {{8, 48, 0, 0, 2300}, {8, 27, 0, 0, 2400}}, 1, 8, 2400, 2},
      // both for the display: level 2 goes first
      {"l2-before-l8", 1000, {{8, 48, 0, 0, 2300}, {2, 1000, 0, 0, 2100}}, 1, 2, 2100, 2},
      // level 2 for another display only: level 8 is taken; both listed
      {"l2-other-l8", 1000, {{2, 600, 0, 0, 2200}, {8, 48, 0, 0, 2300}}, 1, 8, 2300, 2},
      // an index that is no preset: its level 10 block gives the target
      {"l8-l10-index", 1000, {{10, 200, 1000, 0.005, 0}, {8, 200, 0, 0, 2500}}, 1, 8, 2500, 1},
      // ... and without it, not known: not taken, not listed
      {"l8-unknown-index", 1000, {{8, 200, 0, 0, 2500}}, 0, 0, 0, 0},
      // a level 10 block for the index takes the place of the preset: 48 said to be for 600 cd/m2 here
      {"l8-l10-over-preset", 600, {{10, 48, 600, 0.005, 0}, {8, 48, 0, 0, 2600}}, 1, 8, 2600, 1},
      {"l8-l10-over-preset-1000", 1000, {{10, 48, 600, 0.005, 0}, {8, 48, 0, 0, 2600}}, 0, 0, 0, 1},
      // a level 10 block whose maximum is not above its minimum is not read: the preset is
      {"l8-l10-invalid", 1000, {{10, 48, 0, 0.005, 0}, {8, 48, 0, 0, 2700}}, 1, 8, 2700, 1},
      // two level 8 blocks for one target (48 and 49 are both 1000 cd/m2): none
      {"l8-tie", 1000, {{8, 48, 0, 0, 2300}, {8, 49, 0, 0, 2400}}, 0, 0, 0, 2},
      // a level 8 block for another display only: none
      {"l8-other", 2000, {{8, 48, 0, 0, 2300}}, 0, 0, 0, 1},
      // the neutral block: found, nothing to draw
      {"l8-neutral", 1000, {{8, 48, 0, 0, 2048}}, 1, 8, 2048, 1},
      // content mapping v4.0: a level 2 block for the display is listed and not taken, alone or with level 8
      {"cm40-l2", 1000, {{2, 1000, 0, 0, 2100}, {254, 0, 0, 0, 0}}, 0, 0, 0, 1},
      {"cm40-l2-l8", 1000, {{2, 1000, 0, 0, 2100}, {8, 48, 0, 0, 2300}, {254, 0, 0, 0, 0}}, 1, 8, 2300, 2},
  };
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
  {
    const struct the_case* c = &cases[k];
    size_t size = 0;
    AVDOVIMetadata* m = Make(c, &size);
    struct dvbridge_trim t;
    memset(&t, 0xA5, sizeof t);
    const bool read = m && dvbridge_trim_select(m, size, c->peak, &t);
    printf("case %s: display %.0f cd/m2: read %d, found %d, level %u, target %u, codes %u %u %u %u %u, active %d, "
           "blocks %u\n",
           c->name, c->peak, read, t.found, t.level, t.target_pq, t.code[0], t.code[1], t.code[2], t.code[3],
           t.code[4], t.active, t.blocks);
    char what[240];
    if (c->found)
      snprintf(what, sizeof what, "%s: the level %u block with slope %u taken, %u blocks listed", c->name, c->level,
               c->slope, c->blocks);
    else
      snprintf(what, sizeof what, "%s: no block taken, %u blocks listed", c->name, c->blocks);
    const bool ok = read && t.blocks == c->blocks &&
                    (c->found ? t.found && t.level == c->level && t.code[0] == c->slope &&
                                    t.active == (c->slope != DVBRIDGE_TRIM_NEUTRAL)
                              : !t.found && !t.active && t.level == 0);
    Check(ok, what);
    av_free(m);
  }
  Decode();
  Core();
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
