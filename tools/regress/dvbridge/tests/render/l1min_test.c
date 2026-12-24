// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the response of Dolby Vision mapped to SDR to the
// scene's minimum (minimum_map() of dvbridge_placebo.c), through dvbridge_display_mapping() and libplacebo's own
// table of the tone curve (pl_tone_map_generate(), with the parameters as libplacebo's colour mapping sets them):
// - in one direction, nothing changes: a minimum of 0 (with or without level 3), and no level 1 at all, keep
//   libplacebo's BT.2390 itself and its table bit for bit; so do every other mapping with a minimum above 0
//   (libplacebo's spline, SMPTE ST 2094-10 and the automatic curve at 100 cd/m2 to SDR, and HDR displays), and from the
//   scene's average up the table is that of BT.2390, bit for bit;
// - in the other, the tables of a minimum above 0 mapped to SDR by BT.2390 (either knee) change, and are printed
//   ("lut" lines, with the parameters each was made with) for l1min_ref.py, which computes the response apart, in
//   double precision, from its definition and libplacebo's BT.2390;
// - each 12-bit code of the minimum has one function, the same at every call and no other code's.
// Prints "ok:"/"FAIL:" lines, "case"/"lut" lines and "PASSED|FAILED".
// Usage: l1min_test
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

// a scene: level 1 (codes), and a level 3 min offset (in its codes, 2048 none) where l3 is set
struct Scene
{
  const char* name;
  unsigned min, max, avg;
  int l3;
  unsigned l3min;
};

// the level 1 of a scene as the renderer reads it (dvbridge_level1_effective() on an RPU's metadata)
static int Level1(const struct Scene* s, struct dvbridge_level1* out)
{
  size_t size = 0;
  AVDOVIMetadata* m = av_dovi_metadata_alloc(&size);
  if (!m)
    return 0;
  AVDOVIDmData* e = av_dovi_get_ext(m, 0);
  e->level = 1;
  e->l1.min_pq = s->min;
  e->l1.max_pq = s->max;
  e->l1.avg_pq = s->avg;
  m->num_ext_blocks = 1;
  if (s->l3)
  {
    AVDOVIDmData* t = av_dovi_get_ext(m, 1);
    t->level = 3;
    t->l3.min_pq_offset = s->l3min;
    t->l3.max_pq_offset = 2048;
    t->l3.avg_pq_offset = 2048;
    m->num_ext_blocks = 2;
  }
  const int ok = dvbridge_level1_effective(m, size, out);
  av_free(m);
  return ok;
}

struct Made
{
  const struct pl_tone_map_function* function;
  struct pl_tone_map_params tone;
  float lut[LUT_MAX];
};

// the mapping of the scene (level1: NULL for none) and the table of its tone curve, the parameters set as libplacebo's
// colour mapping sets them (pl_shader_color_map_ex(): the scene's CIE Y metadata, the display's HDR10 ones, inferred,
// the black of infinite contrast taken as 0, never below the display's peak without inverse tone mapping)
static void Make(const struct dvbridge_hdr10_mapping* m, const struct Scene* s, const struct dvbridge_level1* level1,
                 struct Made* out)
{
  static const int size[3] = {48, 32, 256};
  struct pl_color_space source = {.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ};
  source.hdr.max_pq_y = s->max / 4095.0f;
  source.hdr.avg_pq_y = s->avg / 4095.0f;
  struct pl_color_space target;
  struct pl_color_map_params params;
  dvbridge_display_mapping(m, size, &source, &target, &params, level1);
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
  out->function = params.tone_mapping_function;
  out->tone = tone;
  memset(out->lut, 0, sizeof(out->lut));
  pl_tone_map_generate(out->lut, &tone);
}

struct Display
{
  const char* name;
  int sdr;
  float peak;
  enum dvbridge_hdr10_curve curve;
  int auto_curve; // the automatic curve (videoscreen.hadesdvsdrcurve 3) at that white
  int responds;   // BT.2390 to SDR: the minimum changes it
};

static struct dvbridge_hdr10_mapping MappingOf(const struct Display* d)
{
  struct dvbridge_hdr10_mapping m;
  if (d->sdr)
  {
    m = dvbridge_sdr_mapping_custom(d->peak, 2.4f, NULL);
    m.curve = d->auto_curve ? dvbridge_sdr_curve_of_setting(DVBRIDGE_SDR_CURVE_SETTING_AUTO, &m, false, true)
                            : d->curve;
  }
  else
  {
    memset(&m, 0, sizeof(m));
    m.enabled = true;
    m.peak = d->peak;
    m.gamut = DVBRIDGE_HDR10_GAMUT_BT2020;
    m.curve = d->curve;
  }
  return m;
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  static const struct Display displays[] = {
      {"sdr100-btlp", 1, 100.0f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO, 0, 1},
      {"sdr100-bt", 1, 100.0f, DVBRIDGE_HDR10_CURVE_BT2390, 0, 1},
      {"sdr203-auto", 1, 203.0f, DVBRIDGE_HDR10_CURVE_BT2390, 1, 1},
      {"sdr100-spline", 1, 100.0f, DVBRIDGE_HDR10_CURVE_SPLINE, 0, 0},
      {"sdr100-st2094", 1, 100.0f, DVBRIDGE_HDR10_CURVE_ST2094_10, 0, 0},
      {"sdr100-auto", 1, 100.0f, DVBRIDGE_HDR10_CURVE_BT2390, 1, 0},
      {"hdr1000-spline", 0, 1000.0f, DVBRIDGE_HDR10_CURVE_SPLINE, 0, 0},
      {"hdr1000-bt", 0, 1000.0f, DVBRIDGE_HDR10_CURVE_BT2390, 0, 0},
      {"hdr1202-spline", 0, 1202.3f, DVBRIDGE_HDR10_CURVE_SPLINE, 0, 0},
  };
  static const struct Scene scenes[] = {
      {"min7", 7, 3696, 1227, 0, 2048},       {"min62", 62, 3696, 1227, 0, 2048},
      {"min255", 255, 3696, 1227, 0, 2048},   {"min900", 900, 3696, 1227, 0, 2048},
      {"a1-min62", 62, 3696, 614, 0, 2048},   {"a100-min1023", 1023, 3696, 2081, 0, 2048},
      {"x1000-min255", 255, 3079, 1227, 0, 2048}, {"min62-l3-16", 62, 3696, 1227, 1, 2032},
      {"min0-l3+32", 0, 3696, 1227, 1, 2080},
  };
  static const struct Scene zeros[] = {
      {"min0", 0, 3696, 1227, 0, 2048}, {"min0-a1", 0, 3696, 614, 0, 2048},
      {"min0-l3-0", 0, 3696, 1227, 1, 2048}, {"min0-x1000", 0, 3079, 1227, 0, 2048},
  };
  char id[160], what[400];
  static struct Made none, zero, with;

  // the automatic curve at 203 cd/m2 is BT.2390 with libplacebo's knee; at 100, the spline with its shadows (3.0)
  {
    struct dvbridge_hdr10_mapping m = MappingOf(&displays[2]);
    Check(m.curve == DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO, "auto-203", "the automatic curve at 203 cd/m2, gamma 2.4, is BT.2390 with libplacebo's knee");
    m = MappingOf(&displays[5]);
    Check(m.curve == DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS, "auto-100", "the automatic curve at 100 cd/m2, gamma 2.4, is the spline with the shadows of BT.2390");
  }

  // a minimum of 0, and no level 1: libplacebo's function (or the automatic curve's at 100 cd/m2) and its table, bit for
  // bit
  for (size_t d = 0; d < sizeof(displays) / sizeof(*displays); ++d)
  {
    const struct dvbridge_hdr10_mapping m = MappingOf(&displays[d]);
    for (size_t z = 0; z < sizeof(zeros) / sizeof(*zeros); ++z)
    {
      struct dvbridge_level1 l1;
      if (!Level1(&zeros[z], &l1))
      {
        Check(0, "level1", "the level 1 of a scene read");
        continue;
      }
      Make(&m, &zeros[z], NULL, &none);
      Make(&m, &zeros[z], &l1, &zero);
      const int base = none.function == &pl_tone_map_bt2390 || none.function == &pl_tone_map_spline ||
                       none.function == &pl_tone_map_st2094_10 ||
                       (m.curve == DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS && none.function &&
                        !strcmp(none.function->name, "hades-spline-shadows"));
      snprintf(id, sizeof id, "zero-%s-%s", displays[d].name, zeros[z].name);
      snprintf(what, sizeof what, "minimum 0: %s as without level 1, the table of %zu values the same, bit for bit",
               none.function ? none.function->name : "(none)", zero.tone.lut_size);
      Check(base && zero.function == none.function && zero.tone.lut_size == none.tone.lut_size &&
                !memcmp(zero.lut, none.lut, sizeof(float) * zero.tone.lut_size),
            id, what);
    }
  }

  // a minimum above 0: the others as with 0; BT.2390 to SDR changed, the same from the average up
  for (size_t d = 0; d < sizeof(displays) / sizeof(*displays); ++d)
  {
    const struct dvbridge_hdr10_mapping m = MappingOf(&displays[d]);
    for (size_t k = 0; k < sizeof(scenes) / sizeof(*scenes); ++k)
    {
      const struct Scene* s = &scenes[k];
      struct Scene s0 = *s;
      s0.min = 0;
      s0.l3 = 0;
      struct dvbridge_level1 l1, l10;
      if (!Level1(s, &l1) || !Level1(&s0, &l10))
      {
        Check(0, "level1", "the level 1 of a scene read");
        continue;
      }
      Make(&m, &s0, &l10, &zero);
      Make(&m, s, &l1, &with);
      const size_t n = with.tone.lut_size;
      const int code = (int)(l1.min * 4095.0f + 0.5f);
      snprintf(id, sizeof id, "%s-%s-%s", displays[d].responds ? "responds" : "same", displays[d].name, s->name);
      if (!displays[d].responds)
      {
        snprintf(what, sizeof what, "minimum code %d: %s and its table as at minimum 0, bit for bit", code,
                 zero.function->name);
        Check(with.function == zero.function && !memcmp(with.lut, zero.lut, sizeof(float) * n), id, what);
        continue;
      }
      // from the average up: BT.2390's own values
      size_t above = 0, same_above = 0, changed = 0;
      for (size_t i = 0; i < n; ++i)
      {
        const float x = with.tone.input_min + (with.tone.input_max - with.tone.input_min) * (float)i / (float)(n - 1);
        if (x >= with.tone.input_avg)
        {
          ++above;
          same_above += with.lut[i] == zero.lut[i];
        }
        else
          changed += with.lut[i] != zero.lut[i];
      }
      snprintf(what, sizeof what,
               "minimum code %d: its own function (%s), %zu of %zu values from the average up as BT.2390's, %zu below it changed",
               code, with.function ? with.function->name : "(none)", same_above, above, changed);
      Check(with.function != zero.function && with.function && !strcmp(with.function->name, "hades-level1-minimum") &&
                above > 0 && same_above == above,
            id, what);
      printf("case %s-%s fn %s knee %.9g in %.9g %.9g %.9g out %.9g %.9g n %zu code %d changed %zu\n",
             displays[d].name, s->name, m.curve == DVBRIDGE_HDR10_CURVE_BT2390 ? "bt" : "btlp",
             (double)with.tone.constants.knee_offset, (double)with.tone.input_min, (double)with.tone.input_max,
             (double)with.tone.input_avg, (double)with.tone.output_min, (double)with.tone.output_max, n, code, changed);
      for (size_t i = 0; i < n; ++i)
        printf("lut %s-%s %zu %.9g\n", displays[d].name, s->name, i, (double)with.lut[i]);
    }
  }

  // one function a code: the same at every call, no other code's
  {
    const struct dvbridge_hdr10_mapping m = MappingOf(&displays[0]);
    const struct pl_tone_map_function* f[4];
    static const unsigned mins[4] = {62, 62, 63, 4095};
    for (int i = 0; i < 4; ++i)
    {
      struct Scene s = {"id", mins[i], 4095, 3000, 0, 2048};
      struct dvbridge_level1 l1;
      Level1(&s, &l1);
      Make(&m, &s, &l1, &with);
      f[i] = with.function;
    }
    Check(f[0] == f[1] && f[0] != f[2] && f[2] != f[3] && f[3] && f[0] != &pl_tone_map_bt2390, "identity",
          "the function of minimum 62 the same at two calls, not that of 63; 4095 has one of its own");
  }

  printf("CHECKS %d, FAILED %d\n", g_checks, g_failures);
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures ? 1 : 0;
}
