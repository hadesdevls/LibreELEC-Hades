// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): which trim block of the Dolby Vision metadata the
// trim pass of the bridge takes for a display (dvbridge_trim_select(), dvbridge_placebo.c): a level 2 block for the
// display's peak first; where there is none, a level 8 block (content mapping v4.0) whose target is that peak, the
// target read from the level 10 block of its index or, without one, from the predefined targets that are published
// (dvbridge_trim_l8_preset_nits()); a target known neither way, two blocks for one target and a block for another
// display taken by none. The metadata are made here with FFmpeg's av_dovi_metadata_alloc(), a level 1 block and the
// trim blocks of each case; nothing is drawn.
// Prints "case" lines (what was found: the level, the target and the five codes, the blocks listed), "ok:"/"FAIL:"
// lines and "PASSED|FAILED".
// Usage: trims_test
#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <stdio.h>
#include <string.h>

#include "dvbridge_placebo.h"
#include "dvbridge_trims.h"

static int g_failures;
static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

// a block of the case: its level (2, 8 or 10), the target (level 2: its target_max_PQ as cd/m2; levels 8 and 10:
// target_display_index), level 10's maximum and minimum (cd/m2; a maximum of 0 writes a maximum code at or below the
// minimum's) and the first code of the five trims (the others 2048)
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
  }
  m->num_ext_blocks = n;
  return m;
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
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
