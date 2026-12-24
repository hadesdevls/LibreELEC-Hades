// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the curve of Dolby Vision mapped to SDR that keeps
// the shadows (DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS, shadows_map() of dvbridge_placebo.c, 3.0), through
// dvbridge_display_mapping() and libplacebo's own table of the tone curve (pl_tone_map_generate(), with the parameters
// as libplacebo's colour mapping sets them):
// - the tables of scenes of every kind (a dark, a middling and a bright average, scenes of 200 to 10000 cd/m2), which
//   are printed ("lut" lines, with the parameters each was made with) for sdrshadows_ref.py, which computes the curve
//   apart, in double precision, from its definition;
// - over a grid of scenes: a table never goes down, starts at black and ends at the display's white, and a scene
//   whose average is higher shows that average brighter;
// - what does not take it: a scene that says no average (BT.2390 with libplacebo's knee, bit for bit), a scene that the
//   display holds (mapped by nothing), and a mapping to an HDR display (refused); the scene's minimum changes nothing;
// - the other curves to SDR keep libplacebo's own functions and constants.
// Prints "ok:"/"FAIL:" lines, "case"/"lut" lines and "PASSED|FAILED".
// Usage: sdrshadows_test
#include <math.h>
#include <stdio.h>
#include <string.h>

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

struct Made
{
  const struct pl_tone_map_function* function;
  struct pl_tone_map_params tone;
  float lut[LUT_MAX];
};

// the mapping of a scene (its brightest, average and minimum, in 12-bit codes) and the table of its tone curve, the
// parameters set as libplacebo's colour mapping sets them (pl_shader_color_map_ex())
static void Make(const struct dvbridge_hdr10_mapping* m, unsigned max, unsigned avg, unsigned min, struct Made* out)
{
  static const int size[3] = {48, 32, 256};
  struct pl_color_space source = {.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ};
  source.hdr.max_pq_y = max / 4095.0f;
  source.hdr.avg_pq_y = avg / 4095.0f;
  struct dvbridge_level1 level1;
  memset(&level1, 0, sizeof level1);
  level1.min = min / 4095.0f;
  level1.max = max / 4095.0f;
  level1.avg = avg / 4095.0f;
  struct pl_color_space target;
  struct pl_color_map_params params;
  dvbridge_display_mapping(m, size, &source, &target, &params, &level1);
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
  tone.input_max = fmaxf(tone.input_max, tone.output_max);
  if (tone.lut_size > LUT_MAX)
    tone.lut_size = LUT_MAX;
  out->function = params.tone_mapping_function;
  out->tone = tone;
  memset(out->lut, 0, sizeof(out->lut));
  pl_tone_map_generate(out->lut, &tone);
}

static struct dvbridge_hdr10_mapping Sdr(float white, enum dvbridge_hdr10_curve curve)
{
  struct dvbridge_hdr10_mapping m = dvbridge_sdr_mapping_custom(white, 2.4f, NULL);
  m.curve = curve;
  return m;
}

// where the table puts the input x (between its two nearest entries)
static float At(const struct Made* t, float x)
{
  const float f = (x - t->tone.input_min) / (t->tone.input_max - t->tone.input_min) * (float)(t->tone.lut_size - 1);
  const size_t i = f <= 0.0f ? 0 : f >= (float)(t->tone.lut_size - 2) ? t->tone.lut_size - 2 : (size_t)f;
  return t->lut[i] + (f - (float)i) * (t->lut[i + 1] - t->lut[i]);
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  static struct Made a, b;
  char id[160], what[400];
  static const float whites[] = {75.0f, 100.0f, 203.0f};
  static const unsigned scenes[][2] = {
      {3075, 60},   {3075, 614},  {3075, 1000}, {3075, 1227}, {3075, 1450}, {3075, 1700}, {3075, 2100}, {3075, 2300},
      {3075, 2900}, {3696, 300},  {3696, 1100}, {3696, 1600}, {3696, 1900}, {3696, 2200}, {3696, 2600}, {2460, 900},
      {2460, 1500}, {2460, 2200}, {4095, 1300}, {4095, 2050}, {4095, 3800}};

  for (size_t w = 0; w < sizeof(whites) / sizeof(*whites); ++w)
    for (size_t s = 0; s < sizeof(scenes) / sizeof(*scenes); ++s)
    {
      const struct dvbridge_hdr10_mapping m = Sdr(whites[w], DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS);
      Make(&m, scenes[s][0], scenes[s][1], 0, &a);
      Make(&m, scenes[s][0], scenes[s][1], 200, &b);
      snprintf(id, sizeof id, "minimum-%.0f-%u-%u", whites[w], scenes[s][0], scenes[s][1]);
      snprintf(what, sizeof what, "%s: the table with a minimum of 200 is that of 0, bit for bit", a.function->name);
      Check(!strcmp(a.function->name, "hades-spline-shadows") && b.function == a.function &&
                !memcmp(a.lut, b.lut, sizeof(float) * a.tone.lut_size),
            id, what);
      const struct pl_tone_map_constants* c = &a.tone.constants;
      printf("case %.0f-%u-%u in %.9g %.9g %.9g out %.9g %.9g n %zu knee %.9g %.9g %.9g spline %.9g %.9g %.9g %.9g\n",
             whites[w], scenes[s][0], scenes[s][1], (double)a.tone.input_min, (double)a.tone.input_max,
             (double)a.tone.input_avg, (double)a.tone.output_min, (double)a.tone.output_max, a.tone.lut_size,
             (double)c->knee_offset, (double)c->knee_minimum, (double)c->knee_maximum, (double)c->spline_contrast,
             (double)c->spline_shoulder, (double)c->slope_tuning, (double)c->slope_offset);
      for (size_t i = 0; i < a.tone.lut_size; ++i)
        printf("lut %.0f-%u-%u %zu %.9g\n", whites[w], scenes[s][0], scenes[s][1], i, (double)a.lut[i]);
    }

  // a grid of scenes: no table goes down, each from black to the white, and a higher average comes out higher
  for (size_t w = 0; w < sizeof(whites) / sizeof(*whites); ++w)
  {
    const struct dvbridge_hdr10_mapping m = Sdr(whites[w], DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS);
    const float white = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, whites[w]);
    int tables = 0, down = 0, falls = 0;
    float least = 1.0f, ends = 0.0f;
    for (unsigned max = (unsigned)(white * 4095.0f) + 20; max <= 4095; max += 45)
    {
      float before = -1.0f;
      for (unsigned avg = 1; avg <= max; avg += 11)
      {
        Make(&m, max, avg, 0, &a);
        ++tables;
        for (size_t i = 1; i < a.tone.lut_size; ++i)
          down += a.lut[i] < a.lut[i - 1] - 1e-6f;
        // (the spline's own ends, in single precision, come within 1e-7 of theirs)
        ends = fmaxf(ends, fmaxf(fabsf(a.lut[0]), fabsf(a.lut[a.tone.lut_size - 1] - white)));
        const float at = At(&a, avg / 4095.0f);
        falls += at < before;
        if (before >= 0.0f)
          least = fminf(least, (at - before) * 4095.0f / 11.0f);
        before = at;
      }
    }
    snprintf(id, sizeof id, "rises-%.0f", whites[w]);
    snprintf(what, sizeof what, "%d tables: %d steps down, from black to the white within %.5f codes", tables, down,
             (double)(ends * 4095.0f));
    Check(tables > 5000 && !down && ends < 1e-6f, id, what);
    snprintf(id, sizeof id, "average-%.0f", whites[w]);
    snprintf(what, sizeof what, "a higher average comes out higher: %d that do not, the least rise %.3f of the average's",
             falls, (double)least);
    Check(!falls, id, what);
  }

  // no average: BT.2390 with libplacebo's knee, bit for bit
  {
    const struct dvbridge_hdr10_mapping m = Sdr(100.0f, DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS),
                                        k = Sdr(100.0f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO);
    Make(&m, 3075, 0, 0, &a);
    Make(&k, 3075, 0, 0, &b);
    Check(a.function == &pl_tone_map_bt2390 && b.function == a.function &&
              !memcmp(&a.tone.constants, &b.tone.constants, sizeof a.tone.constants) &&
              !memcmp(a.lut, b.lut, sizeof(float) * a.tone.lut_size),
          "no-average", "a scene that says no average is mapped by BT.2390 with libplacebo's knee, bit for bit");
    Make(&m, 2000, 900, 0, &a);
    Check(pl_tone_map_params_noop(&a.tone), "held", "a scene of 82 cd/m2 is shown as mastered on a display of 100");
    struct dvbridge_hdr10_mapping hdr = m;
    hdr.target = DVBRIDGE_HDR10_TARGET_HDR10;
    hdr.gamma = 0.0f;
    hdr.gamma22 = false;
    hdr.gamut = DVBRIDGE_HDR10_GAMUT_BT2020;
    hdr.peak = 1000.0f;
    struct dvbridge_hdr10_mapping other = hdr;
    other.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
    Check(dvbridge_hdr10_mapping_valid(&m) && dvbridge_hdr10_mapping_valid(&other) &&
              !dvbridge_hdr10_mapping_valid(&hdr),
          "sdr-only", "the curve is taken for SDR and refused for an HDR display, which takes the spline");
  }
  // the other curves to SDR: libplacebo's functions, with libplacebo's constants but for the report's knee
  {
    static const struct
    {
      enum dvbridge_hdr10_curve curve;
      const struct pl_tone_map_function* function;
      float knee;
    } others[] = {{DVBRIDGE_HDR10_CURVE_SPLINE, &pl_tone_map_spline, 1.0f},
                  {DVBRIDGE_HDR10_CURVE_BT2390, &pl_tone_map_bt2390, DVBRIDGE_BT2390_KNEE_OFFSET},
                  {DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO, &pl_tone_map_bt2390, 1.0f},
                  {DVBRIDGE_HDR10_CURVE_ST2094_10, &pl_tone_map_st2094_10, 1.0f}};
    for (size_t i = 0; i < sizeof(others) / sizeof(*others); ++i)
    {
      const struct dvbridge_hdr10_mapping m = Sdr(100.0f, others[i].curve);
      Make(&m, 3075, 1227, 0, &a);
      struct pl_tone_map_constants c = pl_color_map_default_params.tone_constants;
      c.knee_offset = others[i].knee;
      snprintf(id, sizeof id, "other-%d", (int)others[i].curve);
      snprintf(what, sizeof what, "%s: libplacebo's %s with its constants", dvbridge_hdr10_curve_name(others[i].curve),
               a.function->name);
      Check(a.function == others[i].function && !memcmp(&a.tone.constants, &c, sizeof c), id, what);
    }
  }

  printf("CHECKS %d, FAILED %d\n", g_checks, g_failures);
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures ? 1 : 0;
}
