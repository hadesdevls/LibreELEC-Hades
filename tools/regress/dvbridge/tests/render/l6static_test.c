// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): what an HDR10 output is told of a picture of Dolby
// Vision (dvbridge_hdr10_static(), dvbridge_placebo.c) for each kind of level 6 block, against what a licensed decoder
// sent in its HDR10 infoframe for the same metadata (measured in 2.0, written below by hand):
// - in one direction, as before: no level 6 block, or one of all four 0, gives the range of the source and no light
//   levels; a whole block gives itself; a block whose mastering display is there and cannot be one, or that gives a
//   black level alone, is left out whole (not measured);
// - in the other, a block of light levels alone ({0, 0, MaxCLL, MaxFALL}) gives the range of the source and its light
//   levels, as the decoder sent them, with the rules of light levels that a whole block has (more than the signal can
//   carry, or a frame average above the brightest pixel, left out).
// The decoder's mastering display from the range of the source is printed next to the bridge's and not checked: it
// divides the 12-bit code by 4096 and truncates (3991 cd/m2 for the code of 4000, 3696), where ETSI TS 103 572 codes
// PQ over 4095 and the bridge rounds (4000).
// Prints "case" and "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: l6static_test
#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <stdio.h>
#include <stdlib.h>

#include "dvbridge_placebo.h"

static int g_failures, g_checks;
static void Check(int ok, const char* id, const char* what)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, what);
  ++g_checks;
  if (!ok)
    ++g_failures;
}

struct the_case
{
  const char* id;
  unsigned src_min, src_max;   // source_min_PQ and source_max_PQ of the header (12-bit PQ)
  int has_l6;                  // a level 6 block ...
  unsigned l6[4];              // ... max_luminance, min_luminance (0.0001 cd/m2), MaxCLL, MaxFALL
  int level6;                  // the mastering display from the block
  unsigned max_lum, min_lum;   // the mastering display (cd/m2, 0.0001 cd/m2)
  unsigned cll, fall;          // the light levels
  int changed;                 // what 2.0 gives here is not what came before
  int measured;                // the decoder's infoframe for it, below
  unsigned core[4];            // ... max, min (0.0001), MaxCLL, MaxFALL
};

static AVDOVIMetadata* Make(const struct the_case* c, size_t* size)
{
  AVDOVIMetadata* m = av_dovi_metadata_alloc(size);
  if (!m)
    return NULL;
  AVDOVIColorMetadata* color = av_dovi_get_color(m);
  color->source_min_pq = (uint16_t)c->src_min;
  color->source_max_pq = (uint16_t)c->src_max;
  int n = 0;
  AVDOVIDmData* l1 = av_dovi_get_ext(m, n++);
  l1->level = 1;
  l1->l1.min_pq = 0;
  l1->l1.avg_pq = 1227;
  l1->l1.max_pq = 3696;
  if (c->has_l6)
  {
    AVDOVIDmData* l6 = av_dovi_get_ext(m, n++);
    l6->level = 6;
    l6->l6.max_luminance = (uint16_t)c->l6[0];
    l6->l6.min_luminance = (uint16_t)c->l6[1];
    l6->l6.max_cll = (uint16_t)c->l6[2];
    l6->l6.max_fall = (uint16_t)c->l6[3];
  }
  m->num_ext_blocks = n;
  return m;
}

int main(void)
{
  // the range of the source: 62 to 3696 (0.0050 to 4000 cd/m2 over 4095), 7 to 3079 (0.0001 to 1001)
  static const struct the_case cases[] = {
      // measured on the decoder (the HDR10 metadata of the container and of the base layer, P3 of 1000 cd/m2 with
      // MaxCLL 1000 and MaxFALL 400, made no difference there; the bridge does not read them)
      {"none", 62, 3696, 0, {0}, 0, 4000, 50, 0, 0, 0, 1, {3991, 50, 0, 0}},
      {"zero", 62, 3696, 1, {0, 0, 0, 0}, 0, 4000, 50, 0, 0, 0, 1, {3991, 50, 0, 0}},
      {"light-only", 62, 3696, 1, {0, 0, 999, 473}, 0, 4000, 50, 999, 473, 1, 1, {3991, 50, 999, 473}},
      {"light-only-src1000", 7, 3079, 1, {0, 0, 999, 473}, 0, 1001, 1, 999, 473, 1, 1, {998, 1, 999, 473}},
      {"whole", 62, 3696, 1, {1000, 50, 999, 473}, 1, 1000, 50, 999, 473, 0, 1, {1000, 50, 999, 473}},
      // not measured: the rules of the light levels of a whole block
      {"light-only-cll-above-signal", 62, 3696, 1, {0, 0, 10001, 100}, 0, 4000, 50, 0, 0, 0, 0, {0}},
      {"light-only-fall-alone", 62, 3696, 1, {0, 0, 0, 300}, 0, 4000, 50, 0, 300, 1, 0, {0}},
      {"light-only-fall-above-cll", 62, 3696, 1, {0, 0, 500, 600}, 0, 4000, 50, 500, 0, 1, 0, {0}},
      // not measured: a block that gives a black level alone, or a mastering display that cannot be one, left out
      {"black-only", 62, 3696, 1, {0, 50, 999, 473}, 0, 4000, 50, 0, 0, 0, 0, {0}},
      {"mastering-above-signal", 62, 3696, 1, {10001, 50, 999, 473}, 0, 4000, 50, 0, 0, 0, 0, {0}},
      {"mastering-black-above-white", 62, 3696, 1, {6, 65535, 999, 473}, 0, 4000, 50, 0, 0, 0, 0, {0}},
  };
  int changed = 0, same = 0, measured = 0;
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
  {
    const struct the_case* c = &cases[k];
    size_t size = 0;
    AVDOVIMetadata* m = Make(c, &size);
    struct dvbridge_hdr10_static s;
    const int read = m && dvbridge_hdr10_static(&s, m, size);
    printf("case %s: read %d, %s, mastering display %u to %.4f cd/m2, MaxCLL %u, MaxFALL %u", c->id, read,
           read && s.level6 ? "level 6" : "the range of the source", read ? s.max_luminance : 0,
           read ? s.min_luminance / 10000.0 : 0.0, read ? s.max_cll : 0, read ? s.max_fall : 0);
    if (c->measured)
      printf(" | the decoder: %u to %.4f cd/m2, MaxCLL %u, MaxFALL %u", c->core[0], c->core[1] / 10000.0, c->core[2],
             c->core[3]);
    printf("\n");
    char what[200];
    snprintf(what, sizeof what, "%s, mastering display %u to %u (0.0001), MaxCLL %u, MaxFALL %u%s",
             c->level6 ? "level 6" : "the range of the source", c->max_lum, c->min_lum, c->cll, c->fall,
             c->changed ? " (until 2.0: no light levels)" : "");
    Check(read && !!s.level6 == c->level6 && s.max_luminance == c->max_lum && s.min_luminance == c->min_lum &&
              s.max_cll == c->cll && s.max_fall == c->fall,
          c->id, what);
    if (c->measured)
    {
      snprintf(what, sizeof what, "the light levels the decoder sent, MaxCLL %u, MaxFALL %u", c->core[2], c->core[3]);
      char id[64];
      snprintf(id, sizeof id, "decoder-%s", c->id);
      Check(read && s.max_cll == c->core[2] && s.max_fall == c->core[3] && s.min_luminance == c->core[1], id, what);
      ++measured;
    }
    changed += c->changed;
    same += !c->changed;
    av_free(m);
  }
  printf("CASES %d changed, %d as before, %d measured on the decoder\n", changed, same, measured);
  printf("CHECKS %d, FAILED %d\n", g_checks, g_failures);
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures ? 1 : 0;
}
