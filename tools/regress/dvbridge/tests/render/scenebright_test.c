// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): how far the spline takes the average of a scene
// towards its place in the display's range (scene_adaptation() of dvbridge_placebo.c), through
// dvbridge_display_mapping() and libplacebo's own table of the tone curve (pl_tone_map_generate()).
// - in one direction, nothing changes: SDR, the other curves, a display under 1000 cd/m2, a picture without level 1
//   and one brighter than mastered keep libplacebo's constants, bit for bit;
// - in the other, a scene of level 1 on an HDR display of 1000 cd/m2 or more takes 0.4 up to an average of code 1600,
//   0.8 from code 2081 up, and never less for a brighter average in between;
// - over every average, for masters of 2000 to 10000 cd/m2 and displays of 1000 to 1500: the curve never falls, ends at
//   the display's peak, and an average that rises by a code never comes out lower.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: scenebright_test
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

static struct dvbridge_hdr10_mapping Hdr(float peak, enum dvbridge_hdr10_curve curve)
{
  struct dvbridge_hdr10_mapping m;
  memset(&m, 0, sizeof m);
  m.enabled = true;
  m.peak = peak;
  m.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
  m.curve = curve;
  return m;
}

// the mapping of a scene of level 1 (codes; max 0: none) as the renderer asks for it
static struct pl_color_map_params Map(const struct dvbridge_hdr10_mapping* m, unsigned max, unsigned avg,
                                      struct pl_color_space* source, struct pl_color_space* target)
{
  static const int size[3] = {48, 32, 256};
  struct pl_color_map_params params;
  *source = (struct pl_color_space){.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ};
  source->hdr.max_luma = 4000.0f;
  source->hdr.max_pq_y = max / 4095.0f;
  source->hdr.avg_pq_y = avg / 4095.0f;
  dvbridge_display_mapping(m, size, source, target, &params, NULL);
  return params;
}

#define LUT 1024
static void Curve(const struct pl_color_map_params* params, unsigned max, unsigned avg, float peak, float* lut)
{
  struct pl_tone_map_params tone = {
      .function = params->tone_mapping_function,
      .constants = params->tone_constants,
      .input_scaling = PL_HDR_PQ,
      .output_scaling = PL_HDR_PQ,
      .lut_size = LUT,
      .input_min = 0.0f,
      .input_max = max / 4095.0f,
      .input_avg = avg / 4095.0f,
      .output_min = 0.0f,
      .output_max = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, peak),
  };
  pl_tone_map_params_infer(&tone);
  pl_tone_map_generate(lut, &tone);
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  struct pl_color_space source, target;
  const float plain = pl_color_map_default_params.tone_constants.knee_adaptation;
  struct dvbridge_hdr10_mapping sdr = dvbridge_sdr_mapping_custom(100.0f, 2.4f, NULL);
  sdr.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
  struct dvbridge_hdr10_mapping brighter = Hdr(3000.0f, DVBRIDGE_HDR10_CURVE_SPLINE);
  brighter.expand = DVBRIDGE_EXPAND_MIDTONES;
  brighter.expand_start = 100.0f;
  brighter.expand_held = 0.0f;
  const struct
  {
    const char* name;
    struct dvbridge_hdr10_mapping m;
    unsigned max, avg;
  } kept[] = {
      {"sdr", sdr, 3696, 2081},
      {"bt2390", Hdr(1000.0f, DVBRIDGE_HDR10_CURVE_BT2390), 3696, 2081},
      {"st2094-10", Hdr(1000.0f, DVBRIDGE_HDR10_CURVE_ST2094_10), 3696, 2081},
      {"display-of-999", Hdr(999.0f, DVBRIDGE_HDR10_CURVE_SPLINE), 3696, 2081},
      {"display-of-600", Hdr(600.0f, DVBRIDGE_HDR10_CURVE_SPLINE), 3696, 1227},
      {"no-level-1", Hdr(1000.0f, DVBRIDGE_HDR10_CURVE_SPLINE), 0, 0},
      {"no-average", Hdr(1000.0f, DVBRIDGE_HDR10_CURVE_SPLINE), 3696, 0},
      {"no-brightest", Hdr(1000.0f, DVBRIDGE_HDR10_CURVE_SPLINE), 0, 2081},
      {"brighter-than-mastered", brighter, 3079, 2081},
  };
  for (size_t i = 0; i < sizeof kept / sizeof *kept; ++i)
  {
    const struct pl_color_map_params p = Map(&kept[i].m, kept[i].max, kept[i].avg, &source, &target);
    const float ad = p.tone_constants.knee_adaptation;
    char what[120];
    snprintf(what, sizeof what, "%.6f, libplacebo's own %.6f%s", ad, plain,
             kept[i].m.expand && !p.inverse_tone_mapping ? " (not taken up: no such case)" : "");
    Check(ad == plain && (!kept[i].m.expand || p.inverse_tone_mapping), kept[i].name, what);
  }

  const struct dvbridge_hdr10_mapping m = Hdr(1000.0f, DVBRIDGE_HDR10_CURVE_SPLINE);
  const struct
  {
    unsigned avg;
    float want;
  } taken[] = {{1, 0.4f}, {819, 0.4f}, {1227, 0.4f}, {1600, 0.4f}, {2081, 0.8f}, {2500, 0.8f}, {3600, 0.8f}};
  for (size_t i = 0; i < sizeof taken / sizeof *taken; ++i)
  {
    const float ad = Map(&m, 3696, taken[i].avg, &source, &target).tone_constants.knee_adaptation;
    char id[40], what[80];
    snprintf(id, sizeof id, "average-%u", taken[i].avg);
    snprintf(what, sizeof what, "%.6f, wanted %.6f", ad, taken[i].want);
    Check(fabsf(ad - taken[i].want) < 1e-6f, id, what);
  }
  int falls = 0;
  float last = 0.0f;
  for (unsigned avg = 1; avg <= 4095; ++avg)
  {
    const float ad = Map(&m, 4095, avg, &source, &target).tone_constants.knee_adaptation;
    falls += ad < last;
    last = ad;
  }
  Check(!falls, "adaptation", "never less for a brighter average");

  static float lut[LUT];
  const unsigned maxima[] = {3388, 3696, 3900, 4095};
  const float peaks[] = {1000.0f, 1202.3f, 1500.0f};
  for (int k = 0; k < 4; ++k)
    for (int j = 0; j < 3; ++j)
    {
      const struct dvbridge_hdr10_mapping d = Hdr(peaks[j], DVBRIDGE_HDR10_CURVE_SPLINE);
      const float top = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, peaks[j]);
      int down = 0, past = 0, lower = 0;
      float before = 0.0f, most = 0.0f;
      for (unsigned avg = 1; avg < maxima[k]; ++avg)
      {
        const struct pl_color_map_params p = Map(&d, maxima[k], avg, &source, &target);
        Curve(&p, maxima[k], avg, peaks[j], lut);
        for (int i = 1; i < LUT; ++i)
          down += lut[i] < lut[i - 1] - 1e-6f;
        past += fabsf(lut[LUT - 1] - top) > 1e-4f;
        // the average of the scene, as drawn
        const float at = (float)avg / maxima[k] * (LUT - 1);
        const int i = (int)at < LUT - 1 ? (int)at : LUT - 2;
        const float out = lut[i] + (lut[i + 1] - lut[i]) * (at - i);
        lower += out < before - 2e-6f;
        most = fmaxf(most, before - out);
        before = out;
      }
      char id[60], what[160];
      snprintf(id, sizeof id, "scene-of-%u-on-%.0f", maxima[k], peaks[j]);
      snprintf(what, sizeof what, "%d steps down, %d ends off the peak, %d averages lower than a darker one (%.7f)",
               down, past, lower, most);
      Check(!down && !past && !lower, id, what);
    }
  printf(g_failures ? "FAILED: %d failed, %d checks\n" : "PASSED: %d failed, %d checks\n", g_failures, g_checks);
  return g_failures ? 1 : 0;
}
