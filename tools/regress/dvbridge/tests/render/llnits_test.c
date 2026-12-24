// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the luminance of a grey ramp through Kodi's
// Dolby Vision bridge, native (TV-led) and Low-Latency, on the software OpenGL ES (zink on lavapipe). The picture is a
// profile 8.1 base layer made here (BT.2020, PQ, limited range), its RPU the profile 8.1 RPU of the inputs with an
// identity composer and the level 1 and the source range of the case. The picture that the packer takes
// (dvbridge_render_texture(): RGB in PQ, floats; the converted path, dvbridge_render_rgb()) is made into the 12-bit luma
// code by the packer's own step (dvbridge_render.c, Round(256 + 3504 Y) of BT.2020's Y) and compared with a reference
// computed here, independently of the bridge, from the public texts:
//   - native: ETSI GS CCM 001 V1.1.1 5.x with an identity polynomial: the 12-bit code is 4 times the 10-bit one;
//   - Low-Latency: the picture of the source in nits taken through the EETF of ITU-R BT.2390 (Report ITU-R BT.2408
//     Annex 5, KS = 1.5 maxLum - 0.5, on the PQ of the grey) from [0, the scene's level 1 max] to [0, the display's
//     peak], then BT.2100 narrow range at 12 bits: Round(256 + 3504 PQ);
//   - Low-Latency with the curve of SMPTE ST 2094-10 Annex B.2 (the cases "-st2094"): Lm = (c1 + c2 L) / (1 + c3 L),
//     its coefficients solved here from the three points of B.2 (the scene's minimum, average and maximum to the
//     display's black, an adaptation point and its peak), the adaptation point picked as libplacebo picks it
//     (st2094_pick_knee() of its src/tone_mapping.c, written out again here in double precision), then the same
//     12 bits. Its cases also print how far apart the brightest bands come out ("spread" lines: the scene's top
//     1000 cd/m2, 3000 to 4000), and check that the curve keeps them apart where BT.2390 flattens them. One of them
//     has no level 1 block (issue #36): the curve from the source's range, with libplacebo's knee for no average;
//   - Low-Latency with libplacebo's spline, the curve by default (the cases "-spline"): no standard defines it, so the
//     reference is its definition in libplacebo (spline() of src/tone_mapping.c: the same adaptation point as above, a
//     straight line through it whose slope is tuned by the ratio of the peaks, a hyperbolic toe below it and, above a
//     linear stretch, a hyperbolic shoulder to the display's peak), written out again here in double precision with
//     libplacebo's default constants but the adaptation, which is the bridge's (spline_strength()); its "spread"
//     lines and the same check against BT.2390;
//   - Low-Latency brighter than mastered (videoscreen.hadesdvexpand, the cases "-expand1" for the highlights and
//     "-expand2" for the mid-tones too; expand_ref()), written here again from its definition. A scene that it does
//     not take up (one at or above the display's peak, or under 100 cd/m2) has the reference of its curve. The curve
//     rises more steeply than its input (3.6 times at most in these cases), so a sample counts as on it within one
//     code of the curve's codes for the input half a 12-bit code lower and higher (a curve no steeper than 1 is
//     within one code with the input taken as it is: the pipeline is that close before the curve); along the fine
//     ramp no code may come out more than one code below the highest before it.
// Prints "band" lines (input nits and code, output code and nits, reference) and "summary" lines (samples that differ,
// the range of codes where they do, the mean error and the largest), "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: llnits_test <profile8.meta>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libplacebo/opengl.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_gl_pack.h"
#include "pack_sources.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"

#define W 3840
#define H 2160
#define N ((size_t)W * H)

static int g_failures;
static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}
static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN || strstr(msg, "one map") || strstr(msg, "one-map") || strstr(msg, "nits"))
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

static double pq_of(double nits)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double y = pow(fmax(nits, 0.0) / 10000.0, m1);
  return pow((c1 + c2 * y) / (1 + c3 * y), m2);
}
static double nits_of(double pq)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double p = pow(fmin(fmax(pq, 0.0), 1.0), 1.0 / m2);
  return 10000.0 * pow(fmax(p - c1, 0.0) / (c2 - c3 * p), 1.0 / m1);
}
// the EETF of Report ITU-R BT.2408 Annex 5 (BT.2390), source [0, smax] to display [0, dmax], black 0, on PQ
static double eetf(double e, double smax_nits, double dmax_nits)
{
  const double smax = pq_of(smax_nits), smin = pq_of(0.0);
  const double e1 = (e - smin) / (smax - smin);
  const double maxlum = (pq_of(dmax_nits) - smin) / (smax - smin);
  if (maxlum >= 1.0)
    return e; // nothing to compress
  const double ks = 1.5 * maxlum - 0.5;
  double e2 = e1;
  if (e1 >= ks)
  {
    const double t = (e1 - ks) / (1.0 - ks);
    const double t2 = t * t, t3 = t2 * t;
    e2 = (2 * t3 - 3 * t2 + 1) * ks + (t3 - 2 * t2 + t) * (1.0 - ks) + (-2 * t3 + 3 * t2) * maxlum;
  }
  return e2 * (smax - smin) + smin;
}

// the curve of SMPTE ST 2094-10 Annex B.2 from the scene [smin, smax] (cd/m2) with its average savg (0: unknown) to
// the display [dmin, dmax]: the adaptation point as libplacebo's st2094_pick_knee() picks it (knees from 0.1 to 0.8
// of each range in PQ, 0.4 where the average is unknown, an adaptation of 0.3, faded to the plain rescaling where the
// scene's knee is below the display's lowest knee), the coefficients solved from equation (2) through the three
// points (Cramer's rule on c1 + c2 x - c3 x y = y); a scene the display can show is left as it is (what is above the
// display's peak, beyond the scene's level 1 maximum, clipped to it, as with BT.2390)
// the adaptation point (sk, dk in PQ) of the scene [smin, smax] with its average savg (0: unknown) on the display
// [dmin, dmax], cd/m2, as libplacebo's st2094_pick_knee() picks it with an adaptation of strength
static void pick_knee(double smin, double savg, double smax, double dmin, double dmax, double strength, double* out_sk,
                      double* out_dk)
{
  const double pmin = pq_of(smin), pmax = pq_of(smax), qmin = pq_of(dmin), qmax = pq_of(dmax);
  const double skmin = pmin + 0.1 * (pmax - pmin), skmax = pmin + 0.8 * (pmax - pmin);
  const double dkmin = qmin + 0.1 * (qmax - qmin), dkmax = qmin + 0.8 * (qmax - qmin);
  double sk = savg > 0.0 ? pq_of(savg) : pmin + 0.4 * (pmax - pmin);
  sk = fmin(fmax(sk, skmin), skmax);
  const double adapted = qmin + (qmax - qmin) * (sk - pmin) / (pmax - pmin);
  double t = (sk - qmin) / (dkmin - qmin);
  t = fmin(fmax(t, 0.0), 1.0);
  const double adaptation = 1.0 + (strength - 1.0) * (t * t * (3.0 - 2.0 * t));
  const double anchor = fmin(sk, dkmax);
  *out_sk = sk;
  *out_dk = fmax(anchor + (adapted - anchor) * adaptation, dkmin);
}

static double st2094_10(double nits, double smin, double savg, double smax, double dmin, double dmax)
{
  if (smax <= dmax)
    return fmin(nits, dmax);
  double sk, dk;
  pick_knee(smin, savg, smax, dmin, dmax, 0.3, &sk, &dk);
  const double x[3] = {smin, nits_of(sk), smax}, y[3] = {dmin, nits_of(dk), dmax};
  // rows (1, x, -x y) . (c1, c2, c3) = y
  double a[3][3], det, c[3];
  for (int i = 0; i < 3; ++i)
  {
    a[i][0] = 1.0;
    a[i][1] = x[i];
    a[i][2] = -x[i] * y[i];
  }
#define DET3(m) \
  ((m)[0][0] * ((m)[1][1] * (m)[2][2] - (m)[1][2] * (m)[2][1]) - \
   (m)[0][1] * ((m)[1][0] * (m)[2][2] - (m)[1][2] * (m)[2][0]) + \
   (m)[0][2] * ((m)[1][0] * (m)[2][1] - (m)[1][1] * (m)[2][0]))
  det = DET3(a);
  for (int k = 0; k < 3; ++k)
  {
    double b[3][3];
    memcpy(b, a, sizeof b);
    for (int i = 0; i < 3; ++i)
      b[i][k] = y[i];
    c[k] = DET3(b) / det;
  }
#undef DET3
  const double l = fmin(fmax(nits, smin), smax);
  return fmin(fmax((c[0] + c[1] * l) / (1.0 + c[2] * l), dmin), dmax);
}

// the adaptation that the bridge gives the spline (2.1): libplacebo's 0.3 on a display under 1000 cd/m2 or without an
// average; otherwise 0.4 up to an average of the 12-bit PQ code 1600, 0.8 from code 2081 up, on a line in between
static double spline_strength(double savg, double dmax)
{
  if (dmax < 1000.0 || !(savg > 0.0))
    return 0.3;
  return 0.4 + 0.4 * fmin(fmax((4095.0 * pq_of(savg) - 1600.0) / 481.0, 0.0), 1.0);
}

// libplacebo's spline (spline() of its src/tone_mapping.c, in PQ) from the scene [smin, smax] with its average savg to
// the display [dmin, dmax], with the constants of PL_TONE_MAP_CONSTANTS (slope tuning 1.5, slope offset 0.2, contrast
// 0.5, shoulder 0.15): through the adaptation point with a slope (dk - dmin) / (sk - smin) raised to 0.5 times the
// ratio of the peaks in PQ less 1 (times 1.5, held to [0.2, 1.2]); below it the toe slope x / (1 + Pk x) to the
// blacks; above it a straight line up to 0.135 of the display's range above the point where the line would pass the
// peak, then the shoulder to the peak. A scene the display can show is left as it is, as above.
static double spline_ref(double nits, double smin, double savg, double smax, double dmin, double dmax)
{
  if (smax <= dmax)
    return fmin(nits, dmax);
  const double pmin = pq_of(smin), pmax = pq_of(smax), qmin = pq_of(dmin), qmax = pq_of(dmax);
  double sk, dk;
  pick_knee(smin, savg, smax, dmin, dmax, spline_strength(savg, dmax), &sk, &dk);
  double slope = (dk - qmin) / (sk - pmin);
  const double ratio = fmin(fmax(1.5 * (pmax / qmax - 1.0), 0.2), 1.2);
  slope = pow(slope, (1.0 - 0.5) * ratio);
  const double in_min = pmin - sk, in_max = pmax - sk, out_min = qmin - dk, out_max = qmax - dk;
  const double xu = slope * in_max > out_max ? 0.9 * 0.15 * out_max / slope : 0.0, yu = slope * xu;
  const double pk = (slope * in_min - out_min) / (out_min * in_min);
  const double qk = (slope * (in_max - xu) - (out_max - yu)) / ((out_max - yu) * (in_max - xu));
  double x = pq_of(fmin(fmax(nits, smin), smax)) - sk;
  if (x > xu)
    x = yu + slope * (x - xu) / (1.0 + qk * (x - xu));
  else if (x > 0)
    x *= slope;
  else
    x = slope * x / (1.0 + pk * x);
  return nits_of(fmin(fmax(x + dk, qmin), qmax));
}

// brighter than mastered (videoscreen.hadesdvexpand), from its definition: the scene's brightest S (its level 1 maximum
// as the metadata carry it, 100 cd/m2 at least, as libplacebo takes it) below the display's peak P goes to
// T = S + s (P - S) in cd/m2, s the smoothstep of S from 100 to 400 cd/m2; in PQ, a value above the knee K goes to
// x + (T - S) ((x - K) / (S - K))^2 up to S and to T from S on (the table of the curve ends at S); below K, as it is.
// K: halfway between the scene's average (10 cd/m2 at least, S at most) and S (mode 1), or 10 cd/m2 (mode 2). A scene
// that it does not take up (s = 0, or S at or above P): -1, the curve of the mapping
static double expand_ref(double nits, double smax, double savg, double dmax, int mode)
{
  smax = fmax(smax, fmin(dmax, 100.0));
  const double t = fmin(fmax((smax - 100.0) / 300.0, 0.0), 1.0), s = t * t * (3.0 - 2.0 * t);
  if (s <= 0.0 || smax >= dmax - 0.01)
    return -1.0;
  const double sp = pq_of(smax), top = pq_of(smax + s * (dmax - smax)), f10 = pq_of(10.0);
  const double a = fmin(fmax(savg > 0.0 ? pq_of(savg) : f10, f10), sp);
  const double k = mode == 2 ? f10 : a + 0.5 * (sp - a);
  const double x = pq_of(nits);
  if (x <= k || sp - k <= 1e-4)
    return nits;
  if (x >= sp)
    return nits_of(top);
  const double u = (x - k) / (sp - k);
  return nits_of(x + (top - sp) * u * u);
}

// the grey bands: the luminance of each, cd/m2
static const double BANDS[] = {0.0,   0.005, 0.05, 0.1,  0.5,  1.0,   2.0,   5.0,   10.0,  20.0,
                               50.0,  100.0, 150.0, 203.0, 300.0, 381.0, 500.0, 600.0, 800.0, 1000.0,
                               1500.0, 2000.0, 2485.0, 3000.0, 4000.0};
#define NB ((int)(sizeof(BANDS) / sizeof(*BANDS)))
// a band is 3840 / NB columns; its sample is the middle of its middle row
static int code10_of(double nits) { return (int)floor(64.0 + 876.0 * pq_of(nits) + 0.5); }

struct the_case
{
  const char* name;
  double source_max, l1_min, l1_avg, l1_max; // cd/m2
  int ll;                                    // 0 native; else Low-Latency to this peak
  float black;                               // the display's black of Low-Latency
  int st2094;                                // Low-Latency with the curve of SMPTE ST 2094-10 (else BT.2390)
  int nol1;                                  // the RPU without its level 1 block (issue #36)
  int expand;                                // brighter than mastered: 1 the highlights, 2 the mid-tones too
  int spline;                                // Low-Latency with libplacebo's spline, the curve by default
};

static unsigned pq12(double nits) { return (unsigned)floor(pq_of(nits) * 4095.0 + 0.5); }

// the 12-bit luma code of brighter than mastered for an input (PQ) of a case: the scene's maximum and average as the
// metadata carry them (12-bit PQ), nothing above the display's peak; -1 where the scene is not taken up
static double expand_code(double in_pq, const struct the_case* c)
{
  const double e = expand_ref(nits_of(in_pq), nits_of(pq12(c->l1_max) / 4095.0), nits_of(pq12(c->l1_avg) / 4095.0),
                              c->ll, c->expand);
  return e < 0.0 ? -1.0 : floor(256.0 + 3504.0 * fmin(pq_of(e), pq_of(c->ll)) + 0.5);
}

// the RPU of the case: an identity composer (a straight line from code 0 to 1023 in each component), the source range
// and level 1 of the case; the other blocks as the input RPU has them
static void* MakeRpu(const void* in, size_t bytes, const struct the_case* c)
{
  void* m = malloc(bytes);
  memcpy(m, in, bytes);
  AVDOVIMetadata* md = m;
  AVDOVIRpuDataHeader* hd = av_dovi_get_header(md);
  AVDOVIDataMapping* mp = av_dovi_get_mapping(md);
  AVDOVIColorMetadata* co = av_dovi_get_color(md);
  for (int k = 0; k < 3; ++k)
  {
    AVDOVIReshapingCurve* cv = &mp->curves[k];
    cv->num_pivots = 2;
    cv->pivots[0] = 0;
    cv->pivots[1] = 1023;
    cv->mapping_idc[0] = AV_DOVI_MAPPING_POLYNOMIAL;
    cv->poly_order[0] = 1;
    cv->poly_coef[0][0] = 0;
    cv->poly_coef[0][1] = (int64_t)1 << hd->coef_log2_denom;
    cv->poly_coef[0][2] = 0;
  }
  co->source_max_pq = (uint16_t)pq12(c->source_max);
  for (int i = 0; i < md->num_ext_blocks; ++i)
  {
    AVDOVIDmData* e = av_dovi_get_ext(md, i);
    if (e->level == 1 && c->nol1)
    {
      // the blocks after it moved up one place
      for (int j = i; j + 1 < md->num_ext_blocks; ++j)
        memcpy(av_dovi_get_ext(md, j), av_dovi_get_ext(md, j + 1), md->ext_block_size);
      --md->num_ext_blocks;
      --i;
    }
    else if (e->level == 1)
    {
      e->l1.min_pq = (uint16_t)pq12(c->l1_min);
      e->l1.avg_pq = (uint16_t)pq12(c->l1_avg);
      e->l1.max_pq = (uint16_t)pq12(c->l1_max);
    }
  }
  return m;
}

// Inspect the transport as well as the RGB texture. Read just the rows of
// the bands and fine ramp, plus the very first row where Standard would
// carry metadata. Low-Latency must send the chroma codes unmodified.
static const int kRows[] = {H / 4, 3 * H / 4, 0};
static int ReadTransport(struct dvbridge_renderer* d, struct dvbridge_gl_packer* packer,
                         GLuint target, uint8_t rows[3][W * 4])
{
  if (!dvbridge_render_low_latency(d) ||
      !dvbridge_render_pack(d, packer, target, W, H, true, DVBRIDGE_COVER_NONE))
    return 0;
  glBindFramebuffer(GL_FRAMEBUFFER, target);
  for (int i = 0; i < 3; ++i)
    glReadPixels(0, H - 1 - kRows[i], W, 1, GL_RGBA, GL_UNSIGNED_BYTE, rows[i]);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return glGetError() == GL_NO_ERROR;
}

static int Luma(const uint8_t* px) { return 16 * px[1] + (px[2] & 15); }
static int Chroma(const uint8_t* px) { return 16 * px[0] + (px[2] >> 4); }

// The GLSL works in single precision. An integer code must round to
// the same side as the double reference unless it is on a half step.
static int OnCode(int word, double value)
{
  return fabs(word - value) <= 0.5 + 8.0 * FLT_EPSILON * 4096.0;
}

static int CheckRows(uint8_t rows[3][W * 4], const float* fl)
{
  int bad = 0;
  for (int i = 0; i < 3; ++i)
  {
    for (int x = 0; x < W; ++x)
    {
      const float* p = fl + ((size_t)i * W + x) * 4;
      const uint8_t* px = rows[i] + 4 * x;
      const float* e = (x & 1) ? p - 4 : p;
      const double y = 0.2627 * p[0] + 0.6780 * p[1] + 0.0593 * p[2];
      const double ye = 0.2627 * e[0] + 0.6780 * e[1] + 0.0593 * e[2];
      const double chroma = (x & 1) ? (e[0] - ye) / 1.4746 : (e[2] - ye) / 1.8814;
      if (!OnCode(Luma(px), 256.0 + 3504.0 * y) || !OnCode(Chroma(px), 2048.0 + 3584.0 * chroma) ||
          px[3] != 255)
      {
        if (!bad)
          printf("row %d col %d: Y %d C %d alpha %u, reference %.6f %.6f\n", kRows[i], x, Luma(px),
                 Chroma(px), px[3], 256.0 + 3504.0 * y, 2048.0 + 3584.0 * chroma);
        ++bad;
      }
    }
  }
  return bad;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc != 2)
    return 2;
  FILE* f = fopen(argv[1], "rb");
  if (!f)
    return 2;
  fseek(f, 0, SEEK_END);
  const size_t metaBytes = (size_t)ftell(f);
  fseek(f, 0, SEEK_SET);
  void* meta0 = aligned_alloc(64, (metaBytes + 63) / 64 * 64);
  if (fread(meta0, 1, metaBytes, f) != metaBytes)
    return 2;
  fclose(f);
  {
    AVDOVIMetadata* md = meta0;
    const AVDOVIRpuDataHeader* hd = av_dovi_get_header(md);
    const AVDOVIColorMetadata* co = av_dovi_get_color(md);
    printf("rpu: profile %d, bl %d el %d vdr %d bits, coef_log2_denom %d, disable_residual %d, source %u..%u, "
           "signal_color_space %d, blocks",
           hd->rpu_format, hd->bl_bit_depth, hd->el_bit_depth, hd->vdr_bit_depth, hd->coef_log2_denom,
           hd->disable_residual_flag, co->source_min_pq, co->source_max_pq, co->signal_color_space);
    for (int i = 0; i < md->num_ext_blocks; ++i)
      printf(" %d", av_dovi_get_ext(md, i)->level);
    printf("\n");
  }

  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                      EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
  EGLConfig cfg;
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                       .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;

  // the grey ramp, P010 (10-bit codes in the high bits), limited range, chroma 512; then a fine ramp of every
  // 10-bit code from 64 to 940, 4 columns each, in the bottom half
  const int bw = W / NB;
  uint16_t* y = malloc(N * 2);
  uint16_t* uv = malloc(N);
  if (!y || !uv)
    return 1;
  for (int r = 0; r < H; ++r)
    for (int x = 0; x < W; ++x)
    {
      int code;
      if (r < H / 2)
        code = code10_of(BANDS[x / bw < NB ? x / bw : NB - 1]);
      else
        code = 64 + x / 4 > 940 ? 940 : 64 + x / 4;
      y[(size_t)r * W + x] = (uint16_t)(code << 6);
    }
  for (size_t i = 0; i < N / 2; ++i)
    uv[i] = (uint16_t)(512 << 6);
  GLuint tex[2];
  glGenTextures(2, tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  glBindTexture(GL_TEXTURE_2D, tex[0]);
  glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /* R16 */, W, H, 0, GL_RED, GL_UNSIGNED_SHORT, y);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glBindTexture(GL_TEXTURE_2D, tex[1]);
  glTexImage2D(GL_TEXTURE_2D, 0, 0x822C /* RG16 */, W / 2, H / 2, 0, GL_RG, GL_UNSIGNED_SHORT, uv);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glBindTexture(GL_TEXTURE_2D, 0);
  free(y);
  free(uv);
  const struct dvbridge_gl_plane planes[3] = {{tex[0], W, H}, {tex[1], W / 2, H / 2}, {0, 0, 0}};
  struct dvbridge_gl_frame b = {0};
  Check(glGetError() == GL_NO_ERROR &&
            dvbridge_gl_frame_import(&b, gl->gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_TOPLEFT),
        "the grey ramp imported (P010)");

  static const struct the_case cases[] = {
      // Levi741i's scene (#8): level 1 max 381 cd/m2, a source of 1001 (his photos), his G5's peak of 2485 (RC5, RC8)
      {"native-levi", 1001, 0.005, 60, 381, 0, 0.0f},
      {"ll2485-levi", 1001, 0.005, 60, 381, 2485, 0.0f},
      {"ll1000-levi", 1001, 0.005, 60, 381, 1000, 0.0f},
      {"ll600-levi", 1001, 0.005, 60, 381, 600, 0.0f},
      // a scene at the source's peak: 1000 and 4000 cd/m2 masters, and their scene peaks
      {"ll2485-1000", 1000, 0.005, 100, 1000, 2485, 0.0f},
      {"ll800-1000", 1000, 0.005, 100, 1000, 800, 0.0f},
      {"ll2485-4000", 4000, 0.005, 200, 4000, 2485, 0.0f},
      {"ll1000-4000", 4000, 0.005, 200, 4000, 1000, 0.0f},
      {"native-4000", 4000, 0.005, 200, 4000, 0, 0.0f},
      // the display's black that a block may give (0.05 cd/m2): the lift of BT.2390 5.4.1
      {"ll2485-levi-black", 1001, 0.005, 60, 381, 2485, 0.05f},
      // the curve of SMPTE ST 2094-10 Annex B.2 (issue #54): the same scenes and displays; a scene the display can show
      // (381 cd/m2 on 2485) left as it is
      {"ll1000-4000-st2094", 4000, 0.005, 200, 4000, 1000, 0.0f, 1},
      {"ll2485-4000-st2094", 4000, 0.005, 200, 4000, 2485, 0.0f, 1},
      {"ll800-1000-st2094", 1000, 0.005, 100, 1000, 800, 0.0f, 1},
      {"ll600-levi-st2094", 1001, 0.005, 60, 381, 600, 0.0f, 1},
      {"ll2485-levi-st2094", 1001, 0.005, 60, 381, 2485, 0.0f, 1},
      // an RPU without a level 1 block (issue #36): the scene taken as the source's range, its average unknown
      {"ll1000-4000-st2094-nol1", 4000, 0.005, 200, 4000, 1000, 0.0f, 1, 1},
      // brighter than mastered (videoscreen.hadesdvexpand): Levi741i's scene on a display of 1000 cd/m2 (nearly the
      // whole way to the peak), the highlights and the mid-tones too, over either curve (their scalings differ: PQ
      // and cd/m2); a scene of 250 cd/m2 (half the way); one under 100 cd/m2 and one above the peak, not taken up
      // (the curve's reference); the display's black of a block over it (not in the reference: drawn, and in order)
      {"ll1000-levi-st2094-expand1", 1001, 0.005, 60, 381, 1000, 0.0f, 1, 0, 1},
      {"ll1000-levi-st2094-expand2", 1001, 0.005, 60, 381, 1000, 0.0f, 1, 0, 2},
      {"ll1000-levi-expand1", 1001, 0.005, 60, 381, 1000, 0.0f, 0, 0, 1},
      {"ll1000-250-st2094-expand1", 1000, 0.005, 20, 250, 1000, 0.0f, 1, 0, 1},
      {"ll1000-dim-st2094-expand2", 1000, 0.005, 5, 80, 1000, 0.0f, 1, 0, 2},
      {"ll1000-4000-st2094-expand2", 4000, 0.005, 200, 4000, 1000, 0.0f, 1, 0, 2},
      {"ll1000-levi-black-expand1", 1001, 0.005, 60, 381, 1000, 0.05f, 0, 0, 1},
      // libplacebo's spline, the curve of Low-Latency by default (issue #54): the scenes and displays of ST 2094-10
      {"ll1000-4000-spline", 4000, 0.005, 200, 4000, 1000, 0.0f, 0, 0, 0, 1},
      {"ll2485-4000-spline", 4000, 0.005, 200, 4000, 2485, 0.0f, 0, 0, 0, 1},
      {"ll800-1000-spline", 1000, 0.005, 100, 1000, 800, 0.0f, 0, 0, 0, 1},
      {"ll600-levi-spline", 1001, 0.005, 60, 381, 600, 0.0f, 0, 0, 0, 1},
      {"ll2485-levi-spline", 1001, 0.005, 60, 381, 2485, 0.0f, 0, 0, 0, 1},
  };
  // the luminance that the bands of 3000 and 4000 cd/m2 came out at, by case (measured; reference)
  double top[sizeof(cases) / sizeof(*cases)][2][2];
  memset(top, 0, sizeof top);

  struct dvbridge_gl_packer* packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  GLuint target = 0, color = 0;
  glGenTextures(1, &color);
  glBindTexture(GL_TEXTURE_2D, color);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, &target);
  glBindFramebuffer(GL_FRAMEBUFFER, target);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
  if (!packer || !target || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
      glGetError() != GL_NO_ERROR)
    return 1;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  unsigned packed = 0;

  float* fl = calloc((size_t)3 * W * 4, sizeof(*fl));
  if (!fl)
    return 1;
  int flip = 0;
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
  {
    const struct the_case* c = &cases[k];
    const int transport = c->ll && c->l1_max == 4000 && !c->nol1 && !c->expand;
    void* rpu = MakeRpu(meta0, metaBytes, c);
    struct dvbridge_renderer* d = dvbridge_renderer_create(gl->gpu, log);
    if (!d)
    {
      free(rpu);
      Check(0, "renderer");
      continue;
    }
    if (c->ll)
    {
      struct dvbridge_hdr10_mapping ll = {0};
      ll.enabled = true;
      ll.peak = (float)c->ll;
      ll.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
      ll.curve = c->st2094   ? DVBRIDGE_HDR10_CURVE_ST2094_10
                 : c->spline ? DVBRIDGE_HDR10_CURVE_SPLINE
                             : DVBRIDGE_HDR10_CURVE_BT2390;
      ll.black = c->black;
      ll.expand = c->expand;
      Check(dvbridge_render_set_low_latency(d, &ll), "Low-Latency set");
    }
    const struct dvbridge_geometry geometry = {W, H, 0, 0, W, H};
    int drawn = dvbridge_render_rgb(d, &b.frame, rpu, metaBytes, 0.0, 0.0, geometry);
    pl_tex t = drawn ? dvbridge_render_texture(d) : NULL;
    GLuint gt = t ? pl_opengl_unwrap(gl->gpu, t, NULL, NULL, NULL) : 0;
    drawn = drawn && gt;
    if (drawn)
    {
      GLuint fb = 0;
      glGenFramebuffers(1, &fb);
      glBindFramebuffer(GL_FRAMEBUFFER, fb);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gt, 0);
      GLenum before;
      while ((before = glGetError()) != GL_NO_ERROR)
      {
        printf("FAIL: %s: GL error before the read: 0x%x\n", c->name, before);
        ++g_failures;
      }
      glPixelStorei(GL_PACK_ALIGNMENT, 4);
      // Only two RGB rows enter the curve comparison. The first case
      // is native: the ramp reaches code 940, the bands stop at 855.
      // Determine row order there, before any tone mapping.
      if (!k)
      {
        glReadPixels(0, H / 4, W, 1, GL_RGBA, GL_FLOAT, fl);
        flip = fl[(W - 1) * 4] > 0.99f;
      }
      for (int i = !k && !flip ? 1 : 0; i < (transport ? 3 : 2); ++i)
      {
        const int row = flip ? H - 1 - kRows[i] : kRows[i];
        glReadPixels(0, row, W, 1, GL_RGBA, GL_FLOAT, fl + (size_t)i * W * 4);
      }
      const GLenum e = glGetError();

      drawn = e == GL_NO_ERROR;
      if (!drawn)
        printf("read: GL error 0x%x, framebuffer status 0x%x\n", e, glCheckFramebufferStatus(GL_FRAMEBUFFER));
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glDeleteFramebuffers(1, &fb);
    }
    char what[160];
    if (!drawn)
      printf("not drawn %s: refused %s; not drawn %s\n", c->name, dvbridge_render_refused(d) ? dvbridge_render_refused(d) : "-",
             dvbridge_render_not_drawn(d) ? dvbridge_render_not_drawn(d) : "-");
    snprintf(what, sizeof what, "%s: drawn and read", c->name);
    Check(drawn, what);
    if (!drawn)
    {
      dvbridge_renderer_destroy(d);
      free(rpu);
      continue;
    }
    // the raster: framebuffer row r is raster row H-1-r or r; the bands are the same on every row of the top half,
    // so the middle rows of each half are read whichever way it is
    const double smax = c->l1_max; // the scene's peak, which the mapping maps from
    double sum = 0, most = 0, most_ref = 0;
    int most_code10 = 0, most_luma = 0;
    long differ = 0, total = 0, down = 0;
    int lo = 4096, hi = -1, last = 0;
    if (!k)
      printf("framebuffer rows: %s\n", flip ? "raster upside down" : "raster order");
    for (int pass = 0; pass < 2; ++pass)
    {
      for (int x = 0; x < W; ++x)
      {
        const float* p = fl + ((size_t)pass * W + x) * 4;
        const int luma = (int)floor(256.0 + 3504.0 * (0.2627 * p[0] + 0.6780 * p[1] + 0.0593 * p[2]) + 0.5);
        int code10;
        if (pass == 0)
          code10 = code10_of(BANDS[x / bw < NB ? x / bw : NB - 1]);
        else
          code10 = 64 + x / 4 > 940 ? 940 : 64 + x / 4;
        const double in_pq = (code10 - 64) / 876.0;
        // brighter than mastered (-1: the scene is not taken up)
        const double ex = c->ll && c->expand ? expand_code(in_pq, c) : -1.0;
        if (pass == 1 && c->expand)
        {
          // (one code below is the rounding of the floats of the mapping, which a scene not taken up shows too)
          if (luma < last - 1)
            ++down;
          last = luma > last ? luma : last;
        }
        double ref;
        if (ex >= 0.0)
          ref = ex;
        else if (!c->ll)
          ref = 4.0 * code10;
        else if (c->st2094)
          // the scene's maximum and average as the metadata carry them (12-bit PQ), or without level 1 the source's
          // maximum and no average; both blacks are libplacebo's PL_COLOR_HDR_BLACK (1e-6 cd/m2), which the bridge
          // gives the source and the display
          ref = floor(256.0 + 3504.0 * pq_of(st2094_10(nits_of(in_pq), 1e-6,
                                                       c->nol1 ? 0.0 : nits_of(pq12(c->l1_avg) / 4095.0),
                                                       nits_of(pq12(c->nol1 ? c->source_max : c->l1_max) / 4095.0),
                                                       1e-6, c->ll)) +
                      0.5);
        else if (c->spline)
          // the same scene as the metadata carry it, and the same blacks
          ref = floor(256.0 + 3504.0 * pq_of(spline_ref(nits_of(in_pq), 1e-6, nits_of(pq12(c->l1_avg) / 4095.0),
                                                        nits_of(pq12(c->l1_max) / 4095.0), 1e-6, c->ll)) +
                      0.5);
        else
          ref = floor(256.0 + 3504.0 * fmin(eetf(in_pq, smax, c->ll), pq_of(c->ll)) + 0.5);
        if (pass == 0 && (x % bw) == bw / 2 && (x / bw == NB - 2 || x / bw == NB - 1))
        {
          top[k][x / bw - (NB - 2)][0] = nits_of((luma - 256) / 3504.0);
          top[k][x / bw - (NB - 2)][1] = nits_of((ref - 256) / 3504.0);
        }
        double err = luma - ref;
        if (ex >= 0.0)
        {
          // brighter than mastered rises more steeply than its input: the curve's codes for the input half a 12-bit
          // code lower and higher are the reference's ends (the pipeline is that close before the curve, as the cases
          // of a curve no steeper than 1 show it within one code after it)
          const double lo_ref = expand_code(in_pq - 0.5 / 3504.0, c), hi_ref = expand_code(in_pq + 0.5 / 3504.0, c);
          err = luma < lo_ref ? luma - lo_ref : luma > hi_ref ? luma - hi_ref : 0.0;
        }
        if (pass == 1 || (x % bw) == bw / 2)
        {
          total++;
          if (err != 0)
          {
            differ++;
            lo = luma < lo ? luma : lo;
            hi = luma > hi ? luma : hi;
          }
          sum += fabs(err);
          if (fabs(err) > most)
          {
            most = fabs(err);
            most_code10 = code10;
            most_luma = luma;
            most_ref = ref;
          }
        }
        if (pass == 0 && (x % bw) == bw / 2 && x / bw < NB)
          printf("band %s: %9.3f cd/m2 code10 %4d -> luma12 %4d = %9.3f cd/m2; reference %4.0f = %9.3f cd/m2\n",
                 c->name, BANDS[x / bw], code10, luma, nits_of((luma - 256) / 3504.0), ref,
                 nits_of((ref - 256) / 3504.0));
      }
    }
    // the black's lift is not in the reference: said, not counted
    printf("summary %s: %ld of %ld samples differ from the reference (luma codes %d..%d), mean |error| %.4f, most %.0f"
           " (code10 %d: %d, reference %.0f)\n",
           c->name, differ, total, differ ? lo : 0, differ ? hi : 0, sum / total, most, most_code10, most_luma,
           most_ref);
    if (c->black == 0.0f)
    {
      snprintf(what, sizeof what, "%s: every sample within one code of the reference", c->name);
      Check(most <= 1.0, what);
    }
    if (c->expand)
    {
      snprintf(what, sizeof what, "%s: along the fine ramp no code more than one below the highest before it (%ld)",
               c->name, down);
      Check(down == 0, what);
    }
    if (transport)
    {
      uint8_t rows[3][W * 4];
      const int read = ReadTransport(d, packer, target, rows);
      const int errors = read ? CheckRows(rows, fl) : -1;
      snprintf(what, sizeof what, "%s: packed luma and chroma on three rows (%d errors)", c->name, errors);
      Check(read && !errors, what);
      if (read)
      {
        ++packed;
        int y[NB];
        for (int j = 0; j < NB; ++j)
          y[j] = Luma(rows[0] + 4 * (j * bw + bw / 2));
        const int a = y[NB - 2], b = y[NB - 1];
        printf("transport %s: black %d, 10 %d, 100 %d, 203 %d, 3000 %d, 4000 %d, spread %.3f cd/m2\n",
               c->name, y[0], y[8], y[11], y[13], a, b,
               nits_of((b - 256) / 3504.0) - nits_of((a - 256) / 3504.0));
      }
    }
    dvbridge_renderer_destroy(d);
    free(rpu);
  }
  Check(packed == 6, "three curves at both display peaks read back from the transport");
  glDeleteFramebuffers(1, &target);
  glDeleteTextures(1, &color);
  dvbridge_gl_packer_destroy(packer);
  // how far apart the scene's top 1000 cd/m2 come out (the bands of 3000 and 4000), each curve on the same display
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
    if (cases[k].ll && cases[k].l1_max >= 4000)
      printf("spread %s: 3000 -> %.1f, 4000 -> %.1f cd/m2: %.1f apart (reference %.1f)\n", cases[k].name,
             top[k][0][0], top[k][1][0], top[k][1][0] - top[k][0][0], top[k][1][1] - top[k][0][1]);
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
    for (size_t j = 0; j < sizeof(cases) / sizeof(*cases); ++j)
      if ((cases[k].st2094 || cases[k].spline) && !cases[j].st2094 && !cases[j].spline && cases[k].ll == cases[j].ll &&
          cases[k].l1_max == cases[j].l1_max && cases[k].l1_max >= 4000 && cases[j].black == 0.0f)
      {
        char what[200];
        const double s = top[k][1][0] - top[k][0][0], b = top[j][1][0] - top[j][0][0];
        snprintf(what, sizeof what, "%s: the top 1000 cd/m2 of the scene kept apart, %.1f cd/m2 against %.1f with "
                 "BT.2390 (%s)", cases[k].name, s, b, cases[j].name);
        Check(s > 4.0 * b && s > 20.0, what);
      }
  dvbridge_gl_frame_release(&b);
  glDeleteTextures(2, tex);
  free(meta0);
  free(fl);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
