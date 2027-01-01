// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the GLSL of the trim pass (DVBRIDGE_TRIM_GLSL,
// dvbridge_trims.h) drawn by libplacebo on the OpenGL ES at hand (zink on lavapipe here), as the renderer of the
// bridge gives it to libplacebo (a custom shader over the colour, its variables from dvbridge_trim_variables_of()),
// against the reference in double precision: the signal decoded, taken into the display's RGB, dvbridge_trim_apply()
// (chroma weight and saturation gain on an SDR or a Low-Latency output, not on an HDR10 one), taken back, held within
// the peak and encoded. Blocks of level 2 and of level 8 (whose slope, offset and power act over black to the
// target), on HDR10 outputs (PQ, a BT.2020 container, a display of P3), on Low-Latency ones (PQ, a display of its own
// primaries) and on SDR ones (the power 2.4 and 2.2; BT.709, and DCI-P3 in a wider container); 560 pixels each,
// greys and colours, every component within one 12-bit code of the reference.
// Prints a line a case (the worst difference and where), "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: trims_gpu_test
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <libplacebo/dispatch.h>
#include <libplacebo/opengl.h>
#include <libplacebo/shaders/custom.h>
#include <libplacebo/shaders/sampling.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_trims.h"

#define N 560

static int g_failures;
static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

static const float kBT2020[8] = {0.708f, 0.292f, 0.170f, 0.797f, 0.131f, 0.046f, 0.3127f, 0.3290f};
static const float kP3[8] = {0.680f, 0.320f, 0.265f, 0.690f, 0.150f, 0.060f, 0.3127f, 0.3290f};
static const float kBT709[8] = {0.640f, 0.330f, 0.300f, 0.600f, 0.150f, 0.060f, 0.3127f, 0.3290f};
// a display's own primaries inside BT.2020 (as a Low-Latency display gives them)
static const float kOwn[8] = {0.690f, 0.305f, 0.200f, 0.740f, 0.140f, 0.052f, 0.3127f, 0.3290f};

// Same primaries as kOwn but a different white. A gray in the container is no longer a gray here.
static const float kOtherWhite[8] = {0.690f, 0.305f, 0.200f, 0.740f, 0.140f, 0.052f, 0.320f, 0.340f};

struct the_case
{
  const char* name;
  unsigned level;
  double target_nits;
  unsigned code[5];
  float power;  // 0: PQ (HDR10 or Low-Latency); else the power of the SDR output's EOTF
  int ll;       // a Low-Latency output (PQ)
  int tone;     // the block moves greys (slope, offset or power)
  const float* container;
  const float* display;
};

// the pass in double precision, as the GLSL draws it (color: how chroma weight and saturation gain are applied)
static void Reference(const struct dvbridge_trim* t, const struct dvbridge_trim_space* s, float power,
                      enum dvbridge_trim_color color, const float in[3], double out[3])
{
  const double y3 = (double)t->target_nits;
  double lin[3], e[3], g[3];
  for (int i = 0; i < 3; ++i)
  {
    const double v = in[i] < 0 ? 0 : in[i] > 1 ? 1 : in[i];
    lin[i] = power == 0.0f ? dvbridge_trim_pq_to_nits(v) / y3 : pow(v, (double)power);
  }
  for (int r = 0; r < 3; ++r)
    e[r] = s->to_display[3 * r] * lin[0] + s->to_display[3 * r + 1] * lin[1] + s->to_display[3 * r + 2] * lin[2];
  for (int i = 0; i < 3; ++i)
    e[i] = e[i] > 0 ? e[i] : 0; // below 0 (outside the display's gamut) at 0, above 10000 cd/m2 at that in apply()
  dvbridge_trim_apply(t, s, color, e, g);
  for (int r = 0; r < 3; ++r)
  {
    double v = s->from_display[3 * r] * g[0] + s->from_display[3 * r + 1] * g[1] + s->from_display[3 * r + 2] * g[2];
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    out[r] = power == 0.0f ? dvbridge_trim_nits_to_pq(v * y3) : pow(v, 1.0 / (double)power);
  }
}

// the variables as the renderer gives them (trim_variables() of dvbridge_render.c)
static void Variables(struct dvbridge_trim_variables* v, struct pl_shader_var* o)
{
  o[0] = (struct pl_shader_var){.var = pl_var_vec4("dvbridge_trim_a"), .data = v->a, .dynamic = true};
  o[1] = (struct pl_shader_var){.var = pl_var_vec4("dvbridge_trim_b"), .data = v->b, .dynamic = true};
  o[2] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_luma"), .data = v->luma, .dynamic = true};
  o[3] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_to0"), .data = &v->to[0], .dynamic = true};
  o[4] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_to1"), .data = &v->to[3], .dynamic = true};
  o[5] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_to2"), .data = &v->to[6], .dynamic = true};
  o[6] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_from0"), .data = &v->from[0], .dynamic = true};
  o[7] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_from1"), .data = &v->from[3], .dynamic = true};
  o[8] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_from2"), .data = &v->from[6], .dynamic = true};
  o[9] = (struct pl_shader_var){.var = pl_var_vec4("dvbridge_trim_c"), .data = v->c, .dynamic = true};
  o[10] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_lms0"), .data = &v->lms[0], .dynamic = true};
  o[11] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_lms1"), .data = &v->lms[3], .dynamic = true};
  o[12] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_lms2"), .data = &v->lms[6], .dynamic = true};
  o[13] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_rgb0"), .data = &v->rgb[0], .dynamic = true};
  o[14] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_rgb1"), .data = &v->rgb[3], .dynamic = true};
  o[15] = (struct pl_shader_var){.var = pl_var_vec3("dvbridge_trim_rgb2"), .data = &v->rgb[6], .dynamic = true};
}

int main(void)
{
  setvbuf(stdout, NULL, _IONBF, 0);
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  EGLDisplay dpy = get ? get(0x31DD, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
  EGLint major, minor, n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
  {
    printf("FAIL: no EGL display\n");
    return 1;
  }
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  EGLConfig cfg;
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (!eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = pl_log_color, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t(*)(const char*))eglGetProcAddress,
                                                         .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
  {
    printf("FAIL: no OpenGL\n");
    return 1;
  }
  pl_gpu gpu = gl->gpu;
  pl_fmt fmt = pl_find_fmt(gpu, PL_FMT_FLOAT, 4, 32, 32, PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE);
  if (!fmt)
  {
    printf("FAIL: no RGBA32F format\n");
    return 1;
  }

  // the pixels: 32 greys over the whole signal, then colours spread over the cube (and its edges)
  static float pix[N * 4];
  for (int i = 0; i < N; ++i)
  {
    float* p = &pix[4 * i];
    if (i < 32)
      p[0] = p[1] = p[2] = (float)i / 31.0f;
    else if (i >= 512)
    {
      // On either side of the zero crossing of a negative offset followed by a square root.
      // For the 3161 target, 959 * 1536 - 466 * 3161 is -2. Code 959 must stay black.
      static const int center[] = {916, 937, 959, 1426, 1400, 1832};
      const int k = (i - 512) / 8;
      const int step = i % 8;
      for (int j = 0; j < 3; ++j)
      {
        const int delta = step < 5 ? step - 2 : (j == step - 5 ? 1 : 0);
        p[j] = (float)(center[k] + delta) / 4095.0f;
      }
    }
    else if (i < 256)
    {
      p[0] = (float)((i * 37) % 256) / 255.0f;
      p[1] = (float)((i * 91 + 17) % 256) / 255.0f;
      p[2] = (float)((i * 53 + 101) % 256) / 255.0f;
    }
    else
    {
      // One weak component or one bright component, in every channel.
      // Straddle black, both PQ targets and the top of the SDR signal.
      const int n = i - 256;
      const int channel = (n / 32) % 3;
      const int edge = n & 31;
      const float low = (float)(edge % 8) / 4095.0f;
      const float high = edge < 8 ? (float)(edge + 1) / 4095.0f
                                  : edge < 16 ? (float)(3075 + edge - 8) / 4095.0f
                                              : edge < 24 ? (float)(3159 + edge - 16) / 4095.0f
                                                          : 1.0f - (float)(edge - 24) / 4095.0f;
      // At the edge of P3 a small change in red or green can bury
      // blue when the mapped signal is brought back to BT.2020.
      static const int limits[][3] = {{3874, 2801, 0}, {3851, 2608, 2}};
      for (int j = 0; j < 3; ++j)
      {
        if (n == 0 || n == 1)
          p[j] = (float)limits[n][j] / 4095.0f;
        else if (n < 192)
          p[j] = (j == channel) == (n < 96) ? high : low;
        else
          p[j] = (float)(n < 224 ? edge : (edge < 16 ? 3071 + edge : 3153 + edge - 16)) / 4095.0f;
      }
    }
    p[3] = 1.0f;
  }
  pl_tex in = pl_tex_create(gpu, pl_tex_params(.w = 16, .h = N / 16, .format = fmt, .sampleable = true,
                                               .initial_data = pix));
  pl_tex out = pl_tex_create(gpu, pl_tex_params(.w = 16, .h = N / 16, .format = fmt, .renderable = true,
                                                .host_readable = true));
  pl_dispatch dp = pl_dispatch_create(log, gpu);
  if (!in || !out || !dp)
  {
    printf("FAIL: no textures\n");
    return 1;
  }

  static const struct the_case cases[] = {
      // HDR10, level 2: slope, offset and power over the whole of PQ; chroma weight and saturation gain not applied
      {"hdr-l2", 2, 1000.0, {2867, 2253, 2867, 2458, 2458}, 0.0f, 0, 1, kBT2020, kP3},
      {"hdr-l2-down", 2, 1000.0, {1229, 1843, 1229, 1638, 1638}, 0.0f, 0, 1, kBT2020, kP3},
      // HDR10, level 8: over black to the target, twice the range
      {"hdr-l8", 8, 1000.0, {2867, 2253, 2867, 2458, 2458}, 0.0f, 0, 1, kBT2020, kP3},
      // Low-Latency (PQ, the display's own primaries): chroma weight and saturation gain applied
      {"ll-l2", 2, 1202.3, {2867, 2150, 2700, 1638, 2458}, 0.0f, 1, 1, kBT2020, kOwn},
      {"ll-l8", 8, 1202.3, {1229, 1843, 3686, 2458, 2867}, 0.0f, 1, 1, kBT2020, kOwn},
      // Neutral tone with out-of-gamut and over-peak components. The
      // display conversion and peak limit still have work to do.
      {"hdr-cw", 2, 1000.0, {2048, 2048, 2048, 2458, 2458}, 0.0f, 0, 0, kBT2020, kP3},
      {"ll-cw", 8, 1202.3, {2048, 2048, 2048, 2458, 2048}, 0.0f, 1, 0, kBT2020, kOwn},
      {"ll-sg", 2, 1202.3, {2048, 2048, 2048, 2458, 2867}, 0.0f, 1, 0, kBT2020, kOwn},
      // Level 8 offsets close to a code boundary at six target peaks. The first two keep
      // the white point, the third needs a color transform even on a neutral input.
      {"ll-l8-edge", 8, 1202.3, {1536, 1582, 1024, 2048, 2048}, 0.0f, 1, 1, kBT2020, kOwn},
      {"ll-l8-edge-2020", 8, 1202.3, {1536, 1582, 1024, 2048, 2048}, 0.0f, 1, 1, kBT2020, kBT2020},
      {"ll-l8-edge-white", 8, 1202.3, {1536, 1582, 1024, 2048, 2048}, 0.0f, 1, 1, kBT2020, kOtherWhite},
      {"ll-l8-edge-600", 8, 600.0, {1024, 1719, 1024, 2048, 2048}, 0.0f, 1, 1, kBT2020, kOwn},
      {"ll-l8-edge-1000", 8, 1000.0, {1229, 1674, 1024, 2048, 2048}, 0.0f, 1, 1, kBT2020, kOwn},
      {"ll-l8-edge-2000", 8, 2000.0, {1024, 1617, 1024, 2048, 2048}, 0.0f, 1, 1, kBT2020, kOwn},
      // The zero crossing falls exactly on a code here. Include colors with only one channel above it.
      {"ll-l8-half", 8, 3720.0, {2048, 1024, 1024, 2048, 2048}, 0.0f, 1, 1, kBT2020, kOwn},
      {"ll-l8-half-2020", 8, 534.4, {2048, 1024, 1024, 2048, 2048}, 0.0f, 1, 1, kBT2020, kBT2020},
      // SDR: chroma weight and saturation gain applied
      {"sdr-l2", 2, 100.0, {2867, 2150, 2700, 2458, 2458}, 2.4f, 0, 1, kBT709, kBT709},
      {"sdr-l8", 8, 100.0, {1229, 2253, 2867, 2458, 1843}, 2.4f, 0, 1, kBT709, kBT709},
      {"sdr-l8-p3", 8, 100.0, {2867, 1843, 1229, 1638, 2458}, 2.2f, 0, 1, kBT2020, kP3},
      // SDR, the chroma weight alone, down and up, as far as a colourist took it and near its ends
      {"sdr-cw-down", 2, 100.0, {2048, 2048, 2048, 377, 2048}, 2.4f, 0, 0, kBT709, kBT709},
      {"sdr-cw-up", 2, 100.0, {2048, 2048, 2048, 2976, 2048}, 2.4f, 0, 0, kBT709, kBT709},
      {"sdr-cw-p3", 8, 300.0, {2048, 2048, 2048, 3900, 1843}, 2.2f, 0, 0, kBT2020, kP3},
  };
  static float got[N * 4];
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
  {
    const struct the_case* c = &cases[k];
    struct dvbridge_trim t;
    struct dvbridge_trim_space s;
    struct dvbridge_trim_variables v;
    memset(&t, 0, sizeof t);
    char what[200];
    if (!dvbridge_trim_decode(&t, c->level, dvbridge_trim_pq12(c->target_nits), c->code) ||
        !dvbridge_trim_space(c->container, c->display, &s))
    {
      snprintf(what, sizeof what, "%s: the block and the space are read", c->name);
      Check(0, what);
      continue;
    }
    dvbridge_trim_variables_of(&t, &s, c->power, c->ll, &v);
    struct pl_shader_var vars[DVBRIDGE_TRIM_VARIABLES];
    Variables(&v, vars);
    const struct pl_custom_shader shader = {.input = PL_SHADER_SIG_COLOR, .output = PL_SHADER_SIG_COLOR,
                                            .body = DVBRIDGE_TRIM_GLSL, .variables = vars,
                                            .num_variables = DVBRIDGE_TRIM_VARIABLES,
                                            .description = "trim pass under test"};
    pl_shader sh = pl_dispatch_begin(dp);
    bool ok = pl_shader_sample_direct(sh, pl_sample_src(.tex = in)) && pl_shader_custom(sh, &shader);
    ok = ok && pl_dispatch_finish(dp, pl_dispatch_params(.shader = &sh, .target = out));
    if (!ok)
      pl_dispatch_abort(dp, &sh);
    memset(got, 0, sizeof got);
    ok = ok && pl_tex_download(gpu, pl_tex_transfer_params(.tex = out, .ptr = got));
    double worst = 0.0, moved = 0.0, light = 0.0;
    int at = -1;
    for (int i = 0; ok && i < N; ++i)
    {
      double ref[3];
      // where chroma weight and saturation gain act: on an SDR or a Low-Latency output, not on an HDR10 one
      Reference(&t, &s, c->power,
                c->power != 0.0f ? DVBRIDGE_TRIM_COLOR_IPT : c->ll ? DVBRIDGE_TRIM_COLOR_B3 : DVBRIDGE_TRIM_COLOR_NONE,
                &pix[4 * i], ref);
      for (int j = 0; j < 3; ++j)
      {
        // A NaN must not bypass the SDR light threshold or be overwritten
        // by the next finite error. Report the first bad channel.
        if (!isfinite(got[4 * i + j]) || !isfinite(ref[j]))
        {
          printf("invalid %s at pixel %d, component %d: GLSL %g, reference %g\n",
                 c->name, i, j, got[4 * i + j], ref[j]);
          ok = false;
          break;
        }
        const double d = fabs((double)got[4 * i + j] - ref[j]) * 4095.0;
        // a component near 0 beside bright ones: the SDR power gives it many codes for no light. The chroma weight
        // makes it out of the other two, in the 32 bits of the GPU: what it is off by is told in light
        const double l = c->power != 0.0f && t.chroma != 0.0f
                             ? fabs(pow((double)got[4 * i + j], c->power) - pow(ref[j], c->power)) : 1.0;
        if (!isfinite(d) || !isfinite(l))
        {
          printf("invalid error %s at pixel %d, component %d: codes %g, light %g\n",
                 c->name, i, j, d, l);
          ok = false;
          break;
        }
        if (d > 1.0 && l < 1.0)
          light = l > light ? l : light;
        if (l > 1e-5 && d > worst)
        {
          worst = d;
          at = i;
        }
        const double m = (i < 32) == (c->tone != 0) ? fabs(ref[j] - (double)pix[4 * i + j]) * 4095.0 : 0.0;
        moved = m > moved ? m : moved;
      }
    }
    printf("case %s: level %u, %s, target %.1f cd/m2, S %.4f O %+.4f P %.4f CW %+.4f SG %+.4f, range %.4f..%.4f: "
           "drawn %d; the pass moves a %s by up to %.1f codes; GLSL vs reference: worst %.3f codes of 12 bits, "
           "under 1e-5 of the peak in light at most %.1e (pixel %d: in %.4f %.4f %.4f, GLSL %.5f %.5f %.5f)\n",
           c->name, c->level, c->ll ? "Low-Latency" : c->power == 0.0f ? "HDR10" : "SDR", c->target_nits, t.gain,
           t.offset, t.power, t.chroma,
           t.saturation, t.range_lo, t.range_hi, ok, c->tone ? "grey" : "colour", moved, worst, light,
           at, at >= 0 ? pix[4 * at] : 0.0,
           at >= 0 ? pix[4 * at + 1] : 0.0, at >= 0 ? pix[4 * at + 2] : 0.0, at >= 0 ? got[4 * at] : 0.0,
           at >= 0 ? got[4 * at + 1] : 0.0, at >= 0 ? got[4 * at + 2] : 0.0);
    snprintf(what, sizeof what, "%s: drawn, every component within one 12-bit code of the reference", c->name);
    Check(ok && worst <= 1.0, what);
    // a pass that changes nothing would pass the comparison above with a reference that changes nothing
    snprintf(what, sizeof what, "%s: the pass changes the %s (by more than 20 codes somewhere)", c->name,
             c->tone ? "greys" : "colours");
    Check(moved > 20.0, what);
  }
  pl_dispatch_destroy(&dp);
  pl_tex_destroy(gpu, &in);
  pl_tex_destroy(gpu, &out);
  pl_opengl_destroy(&gl);
  pl_log_destroy(&log);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
