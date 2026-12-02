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
//     peak], then BT.2100 narrow range at 12 bits: Round(256 + 3504 PQ).
// Prints "band" lines (input nits and code, output code and nits, reference) and "summary" lines (samples that differ,
// the range of codes where they do, the mean error and the largest), "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: llnits_test <profile8.meta>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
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
};

static unsigned pq12(double nits) { return (unsigned)floor(pq_of(nits) * 4095.0 + 0.5); }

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
    if (e->level == 1)
    {
      e->l1.min_pq = (uint16_t)pq12(c->l1_min);
      e->l1.avg_pq = (uint16_t)pq12(c->l1_avg);
      e->l1.max_pq = (uint16_t)pq12(c->l1_max);
    }
  }
  return m;
}

int main(int argc, char** argv)
{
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
  };

  float* fl = malloc(N * 16);
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
  {
    const struct the_case* c = &cases[k];
    void* rpu = MakeRpu(meta0, metaBytes, c);
    struct dvbridge_renderer* d = dvbridge_renderer_create(gl->gpu, log);
    if (!d)
    {
      Check(0, "renderer");
      continue;
    }
    if (c->ll)
    {
      struct dvbridge_hdr10_mapping ll = {0};
      ll.enabled = true;
      ll.peak = (float)c->ll;
      ll.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
      ll.curve = DVBRIDGE_HDR10_CURVE_BT2390;
      ll.black = c->black;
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
        printf("a GL error before the read: 0x%x\n", before);
      glPixelStorei(GL_PACK_ALIGNMENT, 4);
      glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, fl);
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
    double sum = 0, most = 0;
    long differ = 0, total = 0;
    int lo = 4096, hi = -1;
    // the fine ramp ends at code 940 (luma 3760 natively), the bands at 4000 cd/m2 (code 855): which half is which
    const int flipped = fl[((size_t)(H / 4) * W + (W - 1)) * 4] > 0.99f;
    if (!k)
      printf("framebuffer rows: %s\n", flipped ? "raster upside down" : "raster order");
    static int g_flip = -1;
    if (g_flip < 0)
      g_flip = flipped;
    for (int pass = 0; pass < 2; ++pass)
    {
      const int row = pass == 0 ? H / 4 : 3 * H / 4;
      const int fbrow = g_flip ? H - 1 - row : row;
      for (int x = 0; x < W; ++x)
      {
        const float* p = fl + ((size_t)fbrow * W + x) * 4;
        const int luma = (int)floor(256.0 + 3504.0 * (0.2627 * p[0] + 0.6780 * p[1] + 0.0593 * p[2]) + 0.5);
        int code10;
        if (pass == 0)
          code10 = code10_of(BANDS[x / bw < NB ? x / bw : NB - 1]);
        else
          code10 = 64 + x / 4 > 940 ? 940 : 64 + x / 4;
        const double in_pq = (code10 - 64) / 876.0;
        double ref;
        if (!c->ll)
          ref = 4.0 * code10;
        else
          ref = floor(256.0 + 3504.0 * fmin(eetf(in_pq, smax, c->ll), pq_of(c->ll)) + 0.5);
        const double err = luma - ref;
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
          most = fmax(most, fabs(err));
        }
        if (pass == 0 && (x % bw) == bw / 2 && x / bw < NB)
          printf("band %s: %9.3f cd/m2 code10 %4d -> luma12 %4d = %9.3f cd/m2; reference %4.0f = %9.3f cd/m2\n",
                 c->name, BANDS[x / bw], code10, luma, nits_of((luma - 256) / 3504.0), ref,
                 nits_of((ref - 256) / 3504.0));
      }
    }
    // the black's lift is not in the reference: said, not counted
    printf("summary %s: %ld of %ld samples differ from the reference (luma codes %d..%d), mean |error| %.4f, most %.0f\n",
           c->name, differ, total, differ ? lo : 0, differ ? hi : 0, sum / total, most);
    if (c->black == 0.0f)
    {
      snprintf(what, sizeof what, "%s: every sample within one code of the reference", c->name);
      Check(most <= 1.0, what);
    }
    dvbridge_renderer_destroy(d);
    free(rpu);
  }
  free(fl);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
