// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image).
// 1. Which trim block of the Dolby Vision metadata the trim pass of the bridge takes for a display
// (dvbridge_trim_select(), dvbridge_placebo.c): a level 2 block for the display's peak first; where there is none, a
// level 8 block (content mapping v4.0) whose target is that peak, the target read from the level 10 block of its
// index or, without one, from the predefined targets that are published (dvbridge_trim_l8_preset_nits()); a target
// known neither way, two level 2 blocks either side of the display's peak and a block for another display taken by
// none; of two level 2 blocks for one target, the first in the order of the metadata; of several level 8 blocks for
// the display (within one code), the first, whatever their primaries and not the nearest (as a licensed decoder took
// them, measured in 2.0); in metadata of content mapping v4.0 (a level
// 254 block) no level 2 block, as a licensed decoder takes none there. The metadata are made here with FFmpeg's
// av_dovi_metadata_alloc(), a level 1 block and the trim blocks of each case; nothing is drawn.
// 2. What the codes of a block mean (dvbridge_trim_decode()): level 2 as ETSI TS 103 572 (4) to (8) give them, over
// the whole of PQ; level 8 with twice the range for slope, offset and power, over the range of PQ from black to the
// block's target.
// 3. The reference of the pass (dvbridge_trim_apply(), what the GLSL is tested against in trims_gpu_test.c) against
// what a licensed decoder made of the same blocks (trims_core_points.h): its tone table with one trim, at the inputs
// of its table without, for targets of 100, 1000 and 1202 cd/m2; level 8 with the decoder's black as the bottom of
// its range (the bridge maps black to 0). trims_core_points.h is not in the tree: it is a private input found by its
// SHA256 (inputs-dvbridge-trims.tsv), linked by run-dvbridge-render.sh.
// 4. Level 1 with level 3 as the mapping takes it (dvbridge_level1_effective(), dvbridge_core.h): a minimum that its
// offset takes below 0 taken as 0, the rest of the block kept (as the licensed decoder, measured in 2.0); the minimum
// above 0 kept as the sum; a block whose sums break ST 2094-10 6.1.9 otherwise refused as before (a black shot, an
// average above the maximum).
// 5. The colour of the reference (dvbridge_trim_apply()) by the output: SDR, a chroma weight moves the intensity of
// IPT-PQ by CW times the saturation and nothing else (computed here on its own, from BT.709 and DCI-P3 to CIE XYZ and
// the cones), greys stay where they are, what leaves the gamut comes back with its hue, and no step along a ramp of
// 12 bits, dark and saturated ones too; Low-Latency, equation (9) of ST 2094-10 as before; HDR10, none.
// Prints "case", "decode", "core" and "colour" lines, "ok:"/"FAIL:" lines and "PASSED|FAILED".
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
// of 0 writes a maximum code at or below the minimum's) and the first code of the five trims (the others 2048); a
// level 10 block's maximum, or a level 2 block's target, as a code where max_code is not 0
struct block
{
  int level;
  unsigned target;
  double max_nits, min_nits;
  unsigned slope;
  unsigned max_code;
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
  bool target_l10;     // the chosen target came from level 10, not a preset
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
      e->l2.target_max_pq = b->max_code ? (uint16_t)b->max_code : (uint16_t)dvbridge_trim_pq12((double)b->target);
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
      e->l10.target_max_pq = b->max_code ? (uint16_t)b->max_code
                             : b->max_nits > 0.0 ? (uint16_t)dvbridge_trim_pq12(b->max_nits)
                                                 : e->l10.target_min_pq;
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

// 4. level 1 with level 3: <case> <level 1 min, max, avg> <level 3 min, max, avg offsets (codes)> <taken> <min,
// max, avg expected in codes of 4095, where taken>
static void Level3(void)
{
  static const struct
  {
    const char* name;
    unsigned l1[3];
    unsigned l3[3];
    bool applied;
    double min, max, avg;
  } cases[] = {
      // the decoder's: a min offset that takes the minimum below 0 with an avg offset: the avg offset taken
      {"min-below-0-avg", {0, 3696, 1227}, {1984, 2048, 2112}, true, 0.0, 3696.0, 1227.0 + 64.0 * 4095.0 / 2048.0},
      // the min offset alone: taken, the same values as level 1
      {"min-below-0", {0, 3696, 1227}, {1984, 2048, 2048}, true, 0.0, 3696.0, 1227.0},
      // a minimum that stays above 0: the sum
      {"min-above-0", {62, 3696, 1227}, {2032, 2048, 2048}, true, 62.0 - 16.0 * 4095.0 / 2048.0, 3696.0, 1227.0},
      // a minimum taken far below 0: 0
      {"min-far-below-0", {62, 3696, 1227}, {1024, 2048, 2048}, true, 0.0, 3696.0, 1227.0},
      // as before: a black shot (the maximum brought to 0) and an average above the maximum are refused
      {"black-shot", {0, 2081, 1229}, {2048, 1007, 1434}, false, 0, 0, 0},
      {"avg-over-max", {0, 2081, 1229}, {2048, 2048, 2600}, false, 0, 0, 0},
      // a neutral block: taken, level 1 as it is
      {"neutral", {62, 3696, 1227}, {2048, 2048, 2048}, true, 62.0, 3696.0, 1227.0},
  };
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
  {
    size_t size = 0;
    AVDOVIMetadata* m = av_dovi_metadata_alloc(&size);
    if (!m)
    {
      Check(0, "level3: no metadata");
      return;
    }
    AVDOVIDmData* l1 = av_dovi_get_ext(m, 0);
    l1->level = 1;
    l1->l1.min_pq = (uint16_t)cases[k].l1[0];
    l1->l1.max_pq = (uint16_t)cases[k].l1[1];
    l1->l1.avg_pq = (uint16_t)cases[k].l1[2];
    AVDOVIDmData* l3 = av_dovi_get_ext(m, 1);
    l3->level = 3;
    l3->l3.min_pq_offset = (uint16_t)cases[k].l3[0];
    l3->l3.max_pq_offset = (uint16_t)cases[k].l3[1];
    l3->l3.avg_pq_offset = (uint16_t)cases[k].l3[2];
    m->num_ext_blocks = 2;
    struct dvbridge_level1 e;
    memset(&e, 0xA5, sizeof e);
    const bool read = dvbridge_level1_effective(m, size, &e);
    printf("level3 %s: read %d, level3 %d, applied %d, min %.4f max %.4f avg %.4f\n", cases[k].name, read, e.level3,
           e.applied, e.min * 4095.0, e.max * 4095.0, e.avg * 4095.0);
    char what[200];
    bool ok = read && e.level3 && e.applied == cases[k].applied;
    if (cases[k].applied)
    {
      ok = ok && Near(e.min * 4095.0, cases[k].min, 0.01) && Near(e.max * 4095.0, cases[k].max, 0.01) &&
           Near(e.avg * 4095.0, cases[k].avg, 0.01) && e.min >= 0.0f;
      snprintf(what, sizeof what, "level3 %s: taken, min %.2f max %.2f avg %.2f", cases[k].name, cases[k].min,
               cases[k].max, cases[k].avg);
    }
    else
    {
      ok = ok && e.min == cases[k].l1[0] / 4095.0f && e.max == cases[k].l1[1] / 4095.0f &&
           e.avg == cases[k].l1[2] / 4095.0f;
      snprintf(what, sizeof what, "level3 %s: refused, level 1 alone", cases[k].name);
    }
    Check(ok, what);
    av_free(m);
  }
}

// 3. the reference against the decoder's tables: within 1.5 codes of 12-bit PQ (the tables hold whole codes; the
// model's worst at any point is 1.28)
static void Core(void)
{
  const struct dvbridge_trim_space none = {0}; // not used: no colour on these greys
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
      dvbridge_trim_apply(&t, &none, DVBRIDGE_TRIM_COLOR_NONE, in, out);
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

// 5. the colour, against IPT-PQ computed here: linear RGB in cd/m2 to I, P, T and the least of the three L'M'S'
static void Cones(const double rgb2xyz[9], const double c[3], double k[3])
{
  double x[3], l[3];
  for (int r = 0; r < 3; ++r)
    x[r] = rgb2xyz[3 * r] * c[0] + rgb2xyz[3 * r + 1] * c[1] + rgb2xyz[3 * r + 2] * c[2];
  l[0] = 0.4002 * x[0] + 0.7075 * x[1] - 0.0807 * x[2];
  l[1] = -0.2280 * x[0] + 1.1500 * x[1] + 0.0612 * x[2];
  l[2] = 0.9184 * x[2];
  for (int i = 0; i < 3; ++i)
    k[i] = 0.96 * l[i] + 0.02 * l[(i + 1) % 3] + 0.02 * l[(i + 2) % 3];
}
static void Ipt(const double rgb2xyz[9], const double c[3], double o[4])
{
  double k[3];
  Cones(rgb2xyz, c, k);
  for (int i = 0; i < 3; ++i)
    k[i] = dvbridge_trim_nits_to_pq(k[i]);
  o[0] = 0.4 * k[0] + 0.4 * k[1] + 0.2 * k[2];
  o[1] = 4.455 * k[0] - 4.851 * k[1] + 0.396 * k[2];
  o[2] = 0.8056 * k[0] + 0.3572 * k[1] - 1.1628 * k[2];
  o[3] = fmin(k[0], fmin(k[1], k[2]));
}
// the linear RGB (cd/m2) of a colour with d more in each L'M'S', which is d more in I and the same P and T
static void Moved(const double rgb2xyz[9], const double c[3], double d, double o[3])
{
  double m[9], back[9], k[3];
  for (int i = 0; i < 3; ++i)
  {
    const double one[3] = {i == 0, i == 1, i == 2};
    Cones(rgb2xyz, one, k);
    for (int r = 0; r < 3; ++r)
      m[3 * r + i] = k[r];
  }
  dvbridge_trim_inverse(m, back);
  Cones(rgb2xyz, c, k);
  for (int i = 0; i < 3; ++i)
    k[i] = dvbridge_trim_pq_to_nits(dvbridge_trim_nits_to_pq(k[i]) + d);
  for (int r = 0; r < 3; ++r)
    o[r] = back[3 * r] * k[0] + back[3 * r + 1] * k[1] + back[3 * r + 2] * k[2];
}

static void Colour(void)
{
  // IEC 61966-2-1 and SMPTE RP 431-2 with D65, to XYZ
  static const double kXyz[2][9] = {
      {0.4123908, 0.3575843, 0.1804808, 0.2126390, 0.7151687, 0.0721923, 0.0193308, 0.1191948, 0.9505322},
      {0.4865709, 0.2656677, 0.1982173, 0.2289746, 0.6917385, 0.0792869, 0.0, 0.0451134, 1.0439444}};
  static const float kXy[2][8] = {{0.640f, 0.330f, 0.300f, 0.600f, 0.150f, 0.060f, 0.3127f, 0.3290f},
                                  {0.680f, 0.320f, 0.265f, 0.690f, 0.150f, 0.060f, 0.3127f, 0.3290f}};
  static const unsigned kWeight[] = {377, 982, 1638, 2458, 2976, 3686};
  double law = 0, hue = 0, grey = 0, back = 0, over = 0, step = 0, sg = 0, b3 = 0, none = 0;
  unsigned inside = 0, outside = 0, black = 0;
  for (int g = 0; g < 2; ++g)
  {
    struct dvbridge_trim_space s;
    if (!dvbridge_trim_space(kXy[g], kXy[g], &s))
    {
      Check(0, "colour: the space of the display");
      return;
    }
    for (size_t w = 0; w < sizeof(kWeight) / sizeof(*kWeight); ++w)
    {
      struct dvbridge_trim t, gain;
      memset(&t, 0, sizeof t);
      memset(&gain, 0, sizeof gain);
      const unsigned code[5] = {2048, 2048, 2048, kWeight[w], 2048}, both[5] = {2048, 2048, 2048, kWeight[w], 2458};
      dvbridge_trim_decode(&t, 2, dvbridge_trim_pq12(100.0), code);
      dvbridge_trim_decode(&gain, 2, dvbridge_trim_pq12(100.0), both);
      const double cw = kWeight[w] / 4096.0 - 0.5, y3 = (double)t.target_nits;
      for (int n = 0; n < 17 * 17 * 17; ++n)
      {
        const double v[3] = {pow(n % 17 / 16.0, 2.4), pow(n / 17 % 17 / 16.0, 2.4), pow(n / 289 / 16.0, 2.4)};
        double o[3], a[3], b[3], p[4], q[4];
        dvbridge_trim_apply(&t, &s, DVBRIDGE_TRIM_COLOR_IPT, v, o);
        for (int i = 0; i < 3; ++i)
        {
          a[i] = v[i] * y3;
          b[i] = o[i] * y3;
          over = fmax(over, fmax(o[i] - 1.0, -o[i]));
        }
        Ipt(kXyz[g], a, p);
        Ipt(kXyz[g], b, q);
        const double sat = hypot(p[1], p[2]), high = fmax(o[0], fmax(o[1], o[2]));
        double e[3];
        Moved(kXyz[g], a, cw * sat, e);
        if (n % 17 == n / 17 % 17 && n % 17 == n / 289)
          for (int i = 0; i < 3; ++i)
            grey = fmax(grey, fabs(o[i] - v[i]));
        else if (p[3] + cw * sat <= 0) // a cone would go below black: there is no such colour, it ends in black
          ++black;
        else if (fmin(e[0], fmin(e[1], e[2])) >= 0 && fmax(e[0], fmax(e[1], e[2])) <= y3)
        {
          ++inside;
          law = fmax(law, fmax(fabs(q[0] - p[0] - cw * sat), hypot(q[1] - p[1], q[2] - p[2])));
        }
        else if (sat > 0.05 && hypot(q[1], q[2]) > 0.01)
        {
          ++outside;
          hue = fmax(hue, fabs(remainder(atan2(q[2], q[1]) - atan2(p[2], p[1]), 2 * M_PI)) * 180.0 / M_PI);
          back = high < 1.0 - 1e-9 ? fmax(back, fabs(q[0] - fmax(0.0, p[0] + cw * sat))) : back;
        }
        // the saturation gain is (9) on what the chroma weight left, without the weight in it
        dvbridge_trim_apply(&gain, &s, DVBRIDGE_TRIM_COLOR_IPT, v, a);
        const double y = s.luma[0] * o[0] + s.luma[1] * o[1] + s.luma[2] * o[2];
        // Low-Latency: (9) with the weight; HDR10: the pixel as it came
        double ll[3], hdr[3];
        dvbridge_trim_apply(&gain, &s, DVBRIDGE_TRIM_COLOR_B3, v, ll);
        dvbridge_trim_apply(&gain, &s, DVBRIDGE_TRIM_COLOR_NONE, v, hdr);
        const double yv = s.luma[0] * v[0] + s.luma[1] * v[1] + s.luma[2] * v[2];
        for (int i = 0; i < 3; ++i)
        {
          const double f = o[i] > 0 && y > 0 ? o[i] * pow(o[i] / y, 2458 / 4096.0 - 0.5) : o[i];
          const double l = v[i] > 0 && yv > 0 ? v[i] * pow((1 + cw) * v[i] / yv, 2458 / 4096.0 - 0.5) : v[i];
          sg = fmax(sg, fabs(a[i] - f));
          b3 = fmax(b3, fabs(ll[i] - l));
          none = fmax(none, fabs(hdr[i] - v[i]));
        }
      }
      // a ramp of 12-bit codes of one channel, the others at a share of it: no colour moves by much more from one
      // code to the next than it did before (in IPT-PQ, codes of 12 bits)
      for (int m = 0; m < 24; ++m)
      {
        double was[4] = {0}, came[4] = {0};
        for (int c = 0; c <= 4095; ++c)
        {
          const double top = pow(c / 4095.0, 2.4), side = m / 6 == 0 ? 0 : m / 6 == 1 ? 0.002 : m / 6 == 2 ? 0.05 : 0.4;
          double v[3], o[3], a[3], b[3], p[4], q[4];
          for (int i = 0; i < 3; ++i)
            v[i] = (((m % 6 + 1) >> i) & 1) ? top : side * top;
          dvbridge_trim_apply(&t, &s, DVBRIDGE_TRIM_COLOR_IPT, v, o);
          for (int i = 0; i < 3; ++i)
          {
            a[i] = v[i] * y3;
            b[i] = o[i] * y3;
          }
          Ipt(kXyz[g], a, p);
          Ipt(kXyz[g], b, q);
          if (c)
            step = fmax(step, 4095.0 * (hypot(q[0] - was[0], hypot(q[1] - was[1], q[2] - was[2])) -
                                        2.0 * hypot(p[0] - came[0], hypot(p[1] - came[1], p[2] - came[2]))));
          memcpy(was, q, sizeof was);
          memcpy(came, p, sizeof came);
        }
      }
    }
  }
  printf("colour: %u colours stay inside: I and P, T within %.2e of I + CW S; %u at the edge: hue within %.2f degrees, "
         "I within %.4f; %u end in black; grey %.2e; outside [0, 1] %.2e; ramps of 12 bits: %.2f codes over twice "
         "their own step; SG %.2e, "
         "Low-Latency (9) %.2e, HDR10 %.2e\n", inside, law, outside, hue, back, black, grey, over, step, sg, b3, none);
  Check(inside > 10000 && law < 2e-4, "colour: the chroma weight moves I by CW S, and P and T not at all");
  Check(outside > 10000 && hue < 6.0 && back < 0.004, "colour: at the edge of the gamut the hue and the intensity stay");
  Check(grey < 1e-6, "colour: a grey stays");
  Check(over <= 0.0, "colour: nothing outside the display");
  Check(step < 2.0, "colour: no step along a ramp of 12-bit codes");
  Check(sg < 1e-9, "colour: the saturation gain comes after, without the chroma weight in it");
  Check(b3 < 1e-9, "colour: Low-Latency takes both as ST 2094-10 Annex B.3 writes them");
  Check(none < 1e-6, "colour: HDR10 takes neither");
  Check(dvbridge_trim_color_of(2.4f, false) == DVBRIDGE_TRIM_COLOR_IPT &&
            dvbridge_trim_color_of(0.0f, true) == DVBRIDGE_TRIM_COLOR_B3 &&
            dvbridge_trim_color_of(0.0f, false) == DVBRIDGE_TRIM_COLOR_NONE,
        "colour: which output takes which");
}

// Independent evaluation for the fixed controls below. The offset is zero,
// power is one and the target range cancels out of the slope. Keep the
// peak from the 12-bit target instead of substituting its name in nits.
static long double SceneLight(long double pq)
{
  const long double e = powl(pq, 32.L / 2523);
  return powl(fmaxl(4096 * e - 3424, 0) / (32 * (2413 - 2392 * e)), 16384.L / 2610);
}

static bool SceneReference(unsigned pq, const double in[3], const double out[3])
{
  const long double peak = SceneLight(pq / 4095.L);
  long double light[3];
  for (unsigned i = 0; i < 3; ++i)
  {
    const long double p = powl(in[i] * peak, 2610.L / 16384);
    const long double signal = powl((107 + 2413 * p) / (128 + 2392 * p), 2523.L / 32);
    light[i] = SceneLight(fminl(1, signal * 17 / 16)) / peak;
  }
  const long double y = .228974564L * light[0] + .691738522L * light[1] + .079286914L * light[2];
  for (unsigned i = 0; i < 3; ++i)
  {
    const long double expected = y > 0 && light[i] > 0
        ? light[i] * powl((63 * light[i]) / (64 * y), 51.L / 2048) : light[i];
    if (!isfinite(expected) || !isfinite(out[i]) ||
        fabsl(out[i] - expected) > 1e-6L * fabsl(expected) + 1e-15L)
      return false;
  }
  return true;
}

// Use a common integer denominator for the scene. A unit in level 3 is
// not two units in level 1. Only compare identical scenes for equality.
static void ScenePairs(void)
{
  static const struct { unsigned index, peak, pq; } targets[] = {
      {1, 100, 2081}, {27, 600, 2851}, {48, 1000, 3079}, {37, 2000, 3388}};
  static const double colors[][3] = {
      {0, 0, 0}, {1, 1, 1}, {.125, .125, .125}, {1, 1e-7, .01}, {.002, .7, 0}, {1e-6, .001, .96}};
  static const float xy[] = {.680f,.320f,.265f,.690f,.150f,.060f,.3127f,.3290f};
  struct dvbridge_trim_space space;
  if (!dvbridge_trim_space(xy, xy, &space))
  {
    Check(0, "scene primaries");
    return;
  }
  unsigned scenes = 0, colorsChecked = 0;
  int exact = 1, l3 = 1, pixels = 1;
  for (unsigned d = 0; d < sizeof targets / sizeof *targets; ++d)
  {
    const unsigned peak = targets[d].peak, pq = targets[d].pq;
    const struct dvbridge_hdr10_mapping map = {.trims = true, .peak = (float)peak};
    double reference[6][3] = {{0}};
    for (int variant = 0; variant < 4; ++variant)
    {
      // Preset, explicit target before and after the trim, then a preset
      // with an unrelated level 10. A matching level 2 must stay inactive.
      const bool explicit = variant == 1 || variant == 2;
      const unsigned id = explicit ? 200 : targets[d].index;
      const struct block trim = {8, id, 0, 0, 2176, 0};
      const struct block display = {10, 200, 0, 0, 0, explicit ? pq : 3500};
      const struct the_case c = {.peak = (float)peak,
          .b = {{254}, {2, peak, 0, 0, 2688, pq}, variant == 1 ? display : trim,
                variant == 0 ? (struct block){0} : variant == 1 ? trim : display}};
      size_t size;
      AVDOVIMetadata* md = Make(&c, &size);
      if (!md)
      {
        Check(0, "scene allocation");
        return;
      }
      av_dovi_get_color(md)->source_max_pq = 4095;
      AVDOVIDmData* a = av_dovi_get_ext(md, 0);
      AVDOVIDmData* b = av_dovi_get_ext(md, variant == 1 ? 4 : 3);
      b->l8.clip_trim = 2151;
      b->l8.trim_saturation_gain = 2150;
      b->l8.trim_chroma_weight = 1984;
      struct dvbridge_trim t;
      if (!dvbridge_trim_select(md, size, (float)peak, &t) || !t.found || !t.active || t.level != 8 ||
          t.target_pq != pq || t.code[0] != 2176 || t.target_l10 != explicit)
      {
        Check(0, "wrong display for paired scenes");
        av_free(md);
        return;
      }
      for (int i = 0; i < 6; ++i)
      {
        double out[3];
        dvbridge_trim_apply(&t, &space, DVBRIDGE_TRIM_COLOR_B3, colors[i], out);
        pixels &= SceneReference(pq, colors[i], out);
        if (variant == 0)
          memcpy(reference[i], out, sizeof out);
        for (unsigned j = 0; j < 3; ++j)
          pixels &= isfinite(out[j]) && out[j] == reference[i][j] &&
                    (colors[i][j] == 0 || out[j] > 0);
        ++colorsChecked;
      }
      for (int i = 0; i < 5; ++i)
      {
        a->l1.min_pq = i < 2 ? 0 : 62;
        if (i == 1)
          ++md->num_ext_blocks;
        if (i)
        {
          AVDOVIDmData* offset = av_dovi_get_ext(md, md->num_ext_blocks - 1);
          offset->level = 3;
          offset->l3.min_pq_offset = i == 2 ? 2016 : 2048;
          offset->l3.avg_pq_offset = i == 3 ? 1999 : i == 4 ? 4000 : 2048;
          offset->l3.max_pq_offset = i == 3 ? 2075 : 2048;
        }
        struct dvbridge_level1 e;
        if (!dvbridge_level1_effective(md, size, &e))
        {
          Check(0, "unreadable scene");
          av_free(md);
          return;
        }
        dvbridge_level1_clip(md, size, &map, &e);
        exact &= e.clip == 103.0f / 4095.0f && e.clip_l10 == explicit;
        l3 &= e.level3 == (i != 0) && e.applied == (i != 0 && i != 4);
        if (i < 3)
          exact &= e.min == 0 && e.max == 3696.0f / 4095 && e.avg == 2000.0f / 4095;
        else
        {
          const double base = 4095 * 2048;
          const int scale = i == 3 ? 4095 : 0;
          l3 &= e.min == 62.0f / 4095 &&
                Near(e.max, (3696 * 2048 + 27 * scale) / base, 0.00000006) &&
                Near(e.avg, (2000 * 2048 - 49 * scale) / base, 0.00000006);
        }
        ++scenes;
      }
      av_free(md);
    }
  }
  Check(scenes == 80 && exact, "equivalent scenes and clip trim with explicit and preset displays");
  Check(scenes == 80 && l3, "independent level 3 arithmetic and rejected offsets");
  Check(colorsChecked == 96 && pixels, "same low-latency trims on gray and weak channels");
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  static const struct the_case cases[] = {
      // level 2 alone, as before: the block for the display
      {"l2-for-1000", 1000, {{2, 1000, 0, 0, 2100, 0}, {2, 600, 0, 0, 2200, 0}}, 1, 2, 2100, 2, false},
      // level 8 alone, its target a published preset (48: 1000 cd/m2, P3; 27: 600 cd/m2)
      {"l8-preset-48", 1000, {{8, 48, 0, 0, 2300, 0}, {8, 27, 0, 0, 2400, 0}}, 1, 8, 2300, 2, false},
      {"l8-preset-27", 600, {{8, 48, 0, 0, 2300, 0}, {8, 27, 0, 0, 2400, 0}}, 1, 8, 2400, 2, false},
      // both for the display: level 2 goes first
      {"l2-before-l8", 1000, {{8, 48, 0, 0, 2300, 0}, {2, 1000, 0, 0, 2100, 0}}, 1, 2, 2100, 2, false},
      // level 2 for another display only: level 8 is taken; both listed
      {"l2-other-l8", 1000, {{2, 600, 0, 0, 2200, 0}, {8, 48, 0, 0, 2300, 0}}, 1, 8, 2300, 2, false},
      // an index that is no preset: its level 10 block gives the target
      {"l8-l10-index", 1000, {{10, 200, 1000, 0.005, 0, 0}, {8, 200, 0, 0, 2500, 0}}, 1, 8, 2500, 1, true},
      // ... and without it, not known: not taken, not listed
      {"l8-unknown-index", 1000, {{8, 200, 0, 0, 2500, 0}}, 0, 0, 0, 0, false},
      // a level 10 block for the index takes the place of the preset: 48 said to be for 600 cd/m2 here
      {"l8-l10-over-preset", 600, {{10, 48, 600, 0.005, 0, 0}, {8, 48, 0, 0, 2600, 0}}, 1, 8, 2600, 1, true},
      {"l8-l10-over-preset-1000", 1000, {{10, 48, 600, 0.005, 0, 0}, {8, 48, 0, 0, 2600, 0}}, 0, 0, 0, 1, false},
      // a level 10 block whose maximum is not above its minimum is not read: the preset is
      {"l8-l10-invalid", 1000, {{10, 48, 0, 0.005, 0, 0}, {8, 48, 0, 0, 2700, 0}}, 1, 8, 2700, 1, false},
      // Duplicates: skip an invalid target, keep the first valid one and ignore unrelated indices.
      {"l8-l10-first-valid", 600, {{10, 48, 0, 0.005, 0, 0}, {10, 48, 600, 0.005, 0, 0},
                                   {10, 48, 1000, 0.005, 0, 0}, {8, 48, 0, 0, 2400, 0}}, 1, 8, 2400, 1, true},
      {"l8-l10-later-match", 1000, {{10, 48, 600, 0.005, 0, 0}, {10, 48, 1000, 0.005, 0, 0},
                                     {8, 48, 0, 0, 2400, 0}}, 0, 0, 0, 1, false},
      {"l8-l10-not-chosen", 1000, {{10, 49, 1000, 0.005, 0, 0}, {8, 48, 0, 0, 2300, 0},
                                    {8, 49, 0, 0, 2400, 0}}, 1, 8, 2300, 2, false},
      // two level 8 blocks for one target (48 and 49 are both 1000 cd/m2, P3 and BT.2020): the first, in either
      // order, as the licensed decoder took it (until 2.0: none)
      {"l8-same-target-48-first", 1000, {{8, 48, 0, 0, 2300, 0}, {8, 49, 0, 0, 2400, 0}}, 1, 8, 2300, 2, false},
      {"l8-same-target-49-first", 1000, {{8, 49, 0, 0, 2400, 0}, {8, 48, 0, 0, 2300, 0}}, 1, 8, 2400, 2, false},
      // a block one code under the display's peak before one at it: the first, not the nearest (as the decoder)
      {"l8-near-before-exact", 1000,
       {{10, 20, 0, 0.005, 0, 3078}, {10, 21, 0, 0.005, 0, 3079}, {8, 20, 0, 0, 2500, 0}, {8, 21, 0, 0, 2600, 0}},
       1, 8, 2500, 2, true},
      // two level 2 blocks for one target: the first, in either order, as the licensed decoder took them (measured
      // in 2.0 at 100, 1000 and 1202 cd/m2; until 2.0: none), also one code under the peak (3079 for 1000 cd/m2)
      {"l2-same-target-first", 1000, {{2, 1000, 0, 0, 2100, 0}, {2, 1000, 0, 0, 2200, 0}}, 1, 2, 2100, 2, false},
      {"l2-same-target-first-swapped", 1000,
       {{2, 1000, 0, 0, 2200, 0}, {2, 1000, 0, 0, 2100, 0}}, 1, 2, 2200, 2, false},
      {"l2-near-twice-first", 1000, {{2, 0, 0, 0, 2100, 3078}, {2, 0, 0, 0, 2200, 3078}}, 1, 2, 2100, 2, false},
      // ... and a block at the peak goes before them
      {"l2-near-twice-then-exact", 1000,
       {{2, 0, 0, 0, 2100, 3078}, {2, 0, 0, 0, 2200, 3078}, {2, 0, 0, 0, 2300, 3079}}, 1, 2, 2300, 3, false},
      // two either side of the peak, one code each: none (not measured on the decoder), whatever follows them
      {"l2-either-side", 1000, {{2, 0, 0, 0, 2100, 3078}, {2, 0, 0, 0, 2200, 3080}}, 0, 0, 0, 2, false},
      {"l2-either-side-then-first-again", 1000,
       {{2, 0, 0, 0, 2100, 3078}, {2, 0, 0, 0, 2200, 3080}, {2, 0, 0, 0, 2300, 3078}}, 0, 0, 0, 3, false},
      // a level 8 block for another display only: none
      {"l8-other", 2000, {{8, 48, 0, 0, 2300, 0}}, 0, 0, 0, 1, false},
      // the neutral block: found, nothing to draw
      {"l8-neutral", 1000, {{8, 48, 0, 0, 2048, 0}}, 1, 8, 2048, 1, false},
      // content mapping v4.0: a level 2 block for the display is listed and not taken, alone or with level 8
      {"cm40-l2", 1000, {{2, 1000, 0, 0, 2100, 0}, {254, 0, 0, 0, 0, 0}}, 0, 0, 0, 1, false},
      {"cm40-l2-l8", 1000,
       {{2, 1000, 0, 0, 2100, 0}, {8, 48, 0, 0, 2300, 0}, {254, 0, 0, 0, 0, 0}}, 1, 8, 2300, 2, false},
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
           "blocks %u, target from L10 %d (expected %d)\n",
           c->name, c->peak, read, t.found, t.level, t.target_pq, t.code[0], t.code[1], t.code[2], t.code[3],
           t.code[4], t.active, t.blocks, t.target_l10, c->target_l10);
    char what[240];
    if (c->found)
      snprintf(what, sizeof what, "%s: the level %u block with slope %u taken, %u blocks listed", c->name, c->level,
               c->slope, c->blocks);
    else
      snprintf(what, sizeof what, "%s: no block taken, %u blocks listed", c->name, c->blocks);
    const bool ok = read && t.blocks == c->blocks && t.target_l10 == c->target_l10 &&
                    (c->found ? t.found && t.level == c->level && t.code[0] == c->slope &&
                                    t.active == (c->slope != DVBRIDGE_TRIM_NEUTRAL)
                              : !t.found && !t.active && t.level == 0);
    Check(ok, what);
    av_free(m);
  }
  Decode();
  Core();
  Level3();
  ScenePairs();
  Colour();
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
