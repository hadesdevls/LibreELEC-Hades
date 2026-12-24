// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): where brighter than mastered starts and how much of
// its rise it gives (dvbridge_hdr10_mapping::expand_start and expand_held, videoscreen.hadesdvbrighterstart and
// videoscreen.hadesdvbrighteramount) where Hades maps Dolby Vision to the display itself (Low-Latency, Dolby Vision as
// HDR10 mapped to the display: expand_inverse() of dvbridge_placebo.c), through dvbridge_display_mapping() and
// libplacebo's own table of the tone curve (pl_tone_map_generate(), with the parameters as libplacebo's colour mapping
// sets them, as l1min_test.c makes it):
// - in one direction, nothing changes at the default: the shape never set, 0 0, 100 0 and values taken to those keep
//   the function of before (the same pointer) and its table bit for bit, on BT.2390, SMPTE ST 2094-10 and libplacebo's
//   spline, both modes, displays of 600 to 1500 cd/m2 and scenes from 70 to 990 cd/m2;
// - in the other, every start (100 to 1000 cd/m2) and share held back (0 to 100 %) takes the scene's brightest S to
//   T = S + (1 - h) s (P - S), s the smoothstep of S from the start L to 4 L, as written again here in double
//   precision (the last value of the table, the scene's brightest, within 2e-4 of PQ), and no value of any table goes
//   above the default's or below the scene as mastered by more than the noise of single precision (NOISE); a scene at
//   most L, or with all of its rise held back, is mapped as without brighter than mastered;
// - each step of the shape has one function, the same at every call and no other step's.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: expandshape_test
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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
// the noise of the tables in single precision (libplacebo's PQ round trips: the default's own table comes up to 6e-6
// below its input where it raises nothing), in PQ: 0.04 of a 12-bit code
#define NOISE 1e-5f

struct Made
{
  const struct pl_tone_map_function* function;
  int inverse;
  struct pl_tone_map_params tone;
  float lut[LUT_MAX];
};

// the mapping of a scene whose brightest is max and whose average is avg (12-bit PQ codes) and the table of its tone
// curve, the parameters set as libplacebo's colour mapping sets them (as l1min_test.c)
static void Make(const struct dvbridge_hdr10_mapping* m, unsigned max, unsigned avg, struct Made* out)
{
  static const int size[3] = {48, 32, 256};
  struct pl_color_space source = {.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ};
  source.hdr.max_pq_y = max / 4095.0f;
  source.hdr.avg_pq_y = avg / 4095.0f;
  struct pl_color_space target;
  struct pl_color_map_params params;
  dvbridge_display_mapping(m, size, &source, &target, &params, NULL);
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
  out->inverse = params.inverse_tone_mapping;
  out->tone = tone;
  memset(out->lut, 0, sizeof(out->lut));
  pl_tone_map_generate(out->lut, &tone);
}

// ST 2084, written again here in double precision
static double Nits(double v)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0,
               c3 = 2392.0 / 4096.0 * 32.0;
  const double p = pow(v, 1.0 / m2);
  return 10000.0 * pow(fmax(p - c1, 0.0) / (c2 - c3 * p), 1.0 / m1);
}

static double Pq(double nits)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0,
               c3 = 2392.0 / 4096.0 * 32.0;
  const double y = pow(nits / 10000.0, m1);
  return pow((c1 + c2 * y) / (1.0 + c3 * y), m2);
}

// the step of a value (nearest, halfway the one above; past an end, that end)
static int Step(int v, int lo, int hi, int step)
{
  if (v <= lo)
    return lo;
  if (v >= hi)
    return hi;
  return lo + ((v - lo) * 2 + step) / (2 * step) * step;
}

struct Display
{
  const char* name;
  float peak;
  enum dvbridge_hdr10_curve curve;
};

static struct dvbridge_hdr10_mapping MappingOf(const struct Display* d, int expand, int shaped, int start, int held)
{
  struct dvbridge_hdr10_mapping m;
  memset(&m, 0, sizeof(m));
  m.enabled = true;
  m.peak = d->peak;
  m.gamut = DVBRIDGE_HDR10_GAMUT_BT2020;
  m.curve = d->curve;
  m.expand = expand;
  if (shaped)
  {
    m.expand_start = start;
    m.expand_held = held;
  }
  return m;
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  static const struct Display displays[] = {
      {"600-bt", 600.0f, DVBRIDGE_HDR10_CURVE_BT2390},
      {"1000-bt", 1000.0f, DVBRIDGE_HDR10_CURVE_BT2390},
      {"1000-btlp", 1000.0f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
      {"1000-st2094", 1000.0f, DVBRIDGE_HDR10_CURVE_ST2094_10},
      {"1000-spline", 1000.0f, DVBRIDGE_HDR10_CURVE_SPLINE},
      {"1500-spline", 1500.0f, DVBRIDGE_HDR10_CURVE_SPLINE},
  };
  // scenes: the brightest (70 to 990 cd/m2) and an average
  static const unsigned maxes[] = {1900, 2081, 2200, 2400, 2600, 2750, 2900, 3000, 3070};
  static const unsigned avg = 1600;
  static const int modes[2] = {DVBRIDGE_EXPAND_HIGHLIGHTS, DVBRIDGE_EXPAND_MIDTONES};
  char id[160], what[600];
  static struct Made off, def, with;
  const size_t nd = sizeof(displays) / sizeof(*displays), ns = sizeof(maxes) / sizeof(*maxes);

  // ---- in one direction: the default shape, the function of before and its table, bit for bit
  {
    static const int defaults[][2] = {{0, 0}, {100, 0}, {124, 2}, {50, -10}, {-5, 0}};
    int cases = 0, same = 0, expanded = 0;
    for (size_t d = 0; d < nd; ++d)
      for (int k = 0; k < 2; ++k)
        for (size_t s = 0; s < ns; ++s)
        {
          const struct dvbridge_hdr10_mapping m0 = MappingOf(&displays[d], modes[k], 0, 0, 0);
          Make(&m0, maxes[s], maxes[s] > avg ? avg : maxes[s] - 300, &def);
          expanded += def.inverse;
          for (size_t i = 0; i < sizeof(defaults) / sizeof(*defaults); ++i)
          {
            const struct dvbridge_hdr10_mapping m = MappingOf(&displays[d], modes[k], 1, defaults[i][0], defaults[i][1]);
            Make(&m, maxes[s], maxes[s] > avg ? avg : maxes[s] - 300, &with);
            ++cases;
            same += with.function == def.function && with.inverse == def.inverse &&
                    with.tone.lut_size == def.tone.lut_size &&
                    !memcmp(with.lut, def.lut, sizeof(float) * def.tone.lut_size) &&
                    dvbridge_hdr10_mapping_same(&m, &m0);
          }
        }
    snprintf(what, sizeof what,
             "the shape at its default (0 0; 100 0; 124 2; 50 -10; -5 0): %d of %d mappings with the function of "
             "before and its table, bit for bit, and the same mapping (%d of the %zu scenes expanded)",
             same, cases, expanded, nd * 2 * ns);
    Check(same == cases && expanded > 0, "default", what);
  }

  // ---- in the other: every start and share as the definition says, never above the default, never below as mastered
  {
    static const int starts[] = {100, 150, 200, 300, 400, 600, 1000, 175, 5000};
    static const int helds[] = {0, 5, 25, 50, 95, 100, 3, 150};
    int cases = 0, expanded = 0, wrong = 0, above = 0, below = 0, lower = 0, unlike = 0;
    double worst = 0.0, most_above = 0.0, most_below = 0.0;
    char first[240] = "";
    for (size_t d = 0; d < nd; ++d)
      for (int k = 0; k < 2; ++k)
        for (size_t s = 0; s < ns; ++s)
        {
          const unsigned a = maxes[s] > avg ? avg : maxes[s] - 300;
          const struct dvbridge_hdr10_mapping m0 = MappingOf(&displays[d], modes[k], 0, 0, 0);
          const struct dvbridge_hdr10_mapping mo = MappingOf(&displays[d], DVBRIDGE_EXPAND_OFF, 0, 0, 0);
          Make(&m0, maxes[s], a, &def);
          Make(&mo, maxes[s], a, &off);
          for (size_t i = 0; i < sizeof(starts) / sizeof(*starts); ++i)
            for (size_t h = 0; h < sizeof(helds) / sizeof(*helds); ++h)
            {
              const struct dvbridge_hdr10_mapping m = MappingOf(&displays[d], modes[k], 1, starts[i], helds[h]);
              Make(&m, maxes[s], a, &with);
              ++cases;
              const double from = Step(starts[i], 100, 1000, 50), share = (100 - Step(helds[h], 0, 100, 5)) / 100.0;
              // the scene's brightest as libplacebo reads it (100 cd/m2 at least) and the display's peak
              const double sn = Nits(with.tone.input_max), pn = Nits(with.tone.output_max);
              const int want = sn > from && share > 0.0 && sn < displays[d].peak - 0.01;
              if (!with.inverse)
              {
                // not expanded: as with the option off
                unlike += with.function != off.function || with.tone.lut_size != off.tone.lut_size ||
                          memcmp(with.lut, off.lut, sizeof(float) * off.tone.lut_size);
                if (want && !wrong++)
                  snprintf(first, sizeof first, "%s %s max %u start %d held %d: not expanded, the definition does",
                           displays[d].name, k ? "mid" : "high", maxes[s], starts[i], helds[h]);
                continue;
              }
              ++expanded;
              double w = fmin((sn - from) / (3.0 * from), 1.0);
              w = w < 0.0 ? 0.0 : w;
              w = w * w * (3.0 - 2.0 * w);
              const double top = Pq(sn + w * share * (pn - sn));
              const size_t n = with.tone.lut_size;
              const double err = fabs(with.lut[n - 1] - top);
              worst = err > worst ? err : worst;
              if ((!want || err > 2e-4) && !wrong++)
                snprintf(first, sizeof first, "%s %s max %u start %d held %d: top %.6f, expected %.6f%s",
                         displays[d].name, k ? "mid" : "high", maxes[s], starts[i], helds[h], (double)with.lut[n - 1],
                         top, want ? "" : " (not expanded by the definition)");
              // never above the default's table, never below the scene as mastered (the option off)
              const int same_input = def.inverse && def.tone.lut_size == n && def.tone.input_max == with.tone.input_max &&
                                     def.tone.input_min == with.tone.input_min;
              int up = !same_input, down = 0;
              for (size_t j = 0; j < n && same_input; ++j)
              {
                up |= with.lut[j] > def.lut[j] + NOISE;
                most_above = fmax(most_above, with.lut[j] - def.lut[j]);
              }
              for (size_t j = 0; j < n; ++j)
              {
                const float x = with.tone.input_min + (with.tone.input_max - with.tone.input_min) * (float)j / (float)(n - 1);
                down |= with.lut[j] < x - NOISE;
                most_below = fmax(most_below, x - with.lut[j]);
              }
              above += up;
              below += down;
              lower += same_input && with.lut[n - 1] < def.lut[n - 1] - NOISE;
            }
        }
    snprintf(id, sizeof id, "definition");
    snprintf(what, sizeof what,
             "%d mappings (9 starts, 8 shares held back, %zu scenes, 2 modes, %zu displays and curves), %d expanded: "
             "each as its definition says (the brightest within %.1e of PQ; %d not%s%s); not expanded, as the option "
             "off (%d not)",
             cases, ns, nd, expanded, worst, wrong, wrong ? ": " : "", first, unlike);
    Check(cases == (int)(9 * 8 * ns * 2 * nd) && expanded > 0 && !wrong && !unlike, id, what);
    snprintf(what, sizeof what,
             "no value of any table above the default's by more than %.0e of PQ (%d tables above; the most %.1e), nor "
             "below the scene as mastered (%d; the most %.1e); %d of %d tables lower than the default's at the "
             "brightest",
             (double)NOISE, above, most_above, below, most_below, lower, expanded);
    Check(!above && !below && lower > 0, "ceiling", what);
  }

  // ---- one function a step: the same at every call, no other step's, the default's that of before
  {
    const struct Display* d = &displays[1];
    struct dvbridge_hdr10_mapping m;
    const struct pl_tone_map_function* f[6];
    static const int shape[6][2] = {{300, 50}, {300, 50}, {310, 52}, {350, 50}, {300, 55}, {0, 0}};
    for (int i = 0; i < 6; ++i)
    {
      m = MappingOf(d, DVBRIDGE_EXPAND_HIGHLIGHTS, 1, shape[i][0], shape[i][1]);
      Make(&m, 2600, 1600, &with);
      f[i] = with.function;
    }
    Check(f[0] && f[0] == f[1] && f[0] == f[2] && f[0] != f[3] && f[0] != f[4] && f[3] != f[4] && f[5] && f[0] != f[5],
          "identity", "the function of start 300, 50 % held back the same at two calls and for 310, 52 (its step), not "
          "that of 350, 50 or 300, 55; the default's another");
    const struct dvbridge_hdr10_mapping a = MappingOf(d, DVBRIDGE_EXPAND_HIGHLIGHTS, 1, 300, 50),
                                        b = MappingOf(d, DVBRIDGE_EXPAND_HIGHLIGHTS, 1, 310, 52),
                                        c = MappingOf(d, DVBRIDGE_EXPAND_HIGHLIGHTS, 1, 300, 55),
                                        o = MappingOf(d, DVBRIDGE_EXPAND_OFF, 1, 300, 50),
                                        p = MappingOf(d, DVBRIDGE_EXPAND_OFF, 1, 600, 0);
    Check(dvbridge_hdr10_mapping_same(&a, &b) && !dvbridge_hdr10_mapping_same(&a, &c) &&
              dvbridge_hdr10_mapping_same(&o, &p),
          "same", "two shapes of one step the same mapping, of two steps not; with the option off the shape changes "
          "nothing");
  }

  printf("CHECKS %d, FAILED %d\n", g_checks, g_failures);
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures ? 1 : 0;
}
