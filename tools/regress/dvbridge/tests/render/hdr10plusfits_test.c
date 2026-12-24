// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): what the bridge says of a picture of HDR10+ sent as
// Dolby Vision Low-Latency and given the tone curve of its HDR10+ metadata (dvbridge_render_set_hdr10plus()) where the
// display holds the scene. libplacebo maps nothing that fits (pl_tone_map_params_noop()): the picture's brightness goes
// out as mastered, and the render says so (dvbridge_render_hdr10plus_fits(), read from the steps of libplacebo's
// passes), as the note of the stream's first picture does (dvbridge_render_notes::hdr10plus_fits); it still says that
// the curve was given (dvbridge_render_hdr10plus_curve()). A scene brighter than the display is mapped by the curve
// and is not said to fit. The picture is a grey ramp, profile 8.1 (BT.2020, PQ, limited range), its RPU the profile
// 8.1 RPU of the inputs with an identity composer, the scene's level 1 and no trims (as llnits_test.c makes them, and
// as the RPU made of HDR10+ metadata has none); the HDR10+ metadata are given as the bridge's reader leaves them
// (struct dvbridge_plain_hdr10plus). The cases:
//   - Dolby Vision Standard (the display maps the picture), the metadata given: no curve said, nothing said to fit;
//   - Low-Latency to a display of 1000 cd/m2: a scene of 4000 cd/m2 with its curve (mapped: its band of 800 cd/m2
//     clearly darker than mastered); one of 800 cd/m2 with its curve (it fits: every band up to 800 cd/m2 within one
//     12-bit code of the picture as mastered); the same with its statistics alone (no curve: nothing said);
//   - on one renderer, picture after picture (a scene that fits, one that is mapped, one that fits again): each
//     picture says its own, and the note is the first picture's.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: hdr10plusfits_test <profile8.meta>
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
#include "dvbridge_hdr10plus_map.h"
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
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

static double pq_of(double nits)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double y = pow(fmax(nits, 0.0) / 10000.0, m1);
  return pow((c1 + c2 * y) / (1 + c3 * y), m2);
}
static unsigned pq12(double nits) { return (unsigned)floor(pq_of(nits) * 4095.0 + 0.5); }
static int code10_of(double nits) { return (int)floor(64.0 + 876.0 * pq_of(nits) + 0.5); }

// the grey bands: the luminance of each, cd/m2
static const double BANDS[] = {0.0,   0.005, 0.05,  0.1,   0.5,   1.0,   2.0,    5.0,    10.0,   20.0,   50.0,  100.0,
                               150.0, 203.0, 300.0, 381.0, 500.0, 600.0, 800.0, 1000.0, 1500.0, 2000.0, 3000.0, 4000.0};
#define NB ((int)(sizeof(BANDS) / sizeof(*BANDS)))

// a scene: the brightest of each component (MaxSCL) and the average of maxRGB, cd/m2
struct scene
{
  float maxscl[3], avg;
};
// a tone curve: its targeted system display (cd/m2), its knee point (of 4095) and its anchors (of 1023)
struct curve
{
  float target;
  int knee_x, knee_y, anchors, anchor[9];
};

static struct dvbridge_plain_hdr10plus Plain(const struct scene* s, const struct curve* c)
{
  struct dvbridge_plain_hdr10plus h;
  memset(&h, 0, sizeof(h));
  h.present = true;
  for (int i = 0; i < 3; ++i)
    h.scene_max[i] = s->maxscl[i];
  h.scene_avg = s->avg;
  if (c)
  {
    h.curve = true;
    h.target = c->target;
    h.knee_x = c->knee_x / 4095.0f;
    h.knee_y = c->knee_y / 4095.0f;
    h.anchors = (unsigned)c->anchors;
    for (int i = 0; i < c->anchors; ++i)
      h.anchor[i] = c->anchor[i] / 1023.0f;
  }
  return h;
}

// the RPU of a scene: an identity composer (a straight line from code 0 to 1023 in each component), a source of
// 4000 cd/m2 and the scene's level 1 (min 0.005 cd/m2, its average and its brightest); the other blocks as the input
// RPU has them
static void* MakeRpu(const void* in, size_t bytes, const struct scene* s)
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
  co->source_max_pq = (uint16_t)pq12(4000.0);
  const double brightest = fmax(s->maxscl[0], fmax(s->maxscl[1], s->maxscl[2]));
  for (int i = 0; i < md->num_ext_blocks; ++i)
  {
    AVDOVIDmData* e = av_dovi_get_ext(md, i);
    // no trims (levels 2, 3 and 8): the RPU that the player makes of HDR10+ metadata has none
    // (dvbridge_hdr10plus_metadata(): levels 1, 5 and 6); the blocks after one moved up one place
    if (e->level == 2 || e->level == 3 || e->level == 8)
    {
      for (int j = i; j + 1 < md->num_ext_blocks; ++j)
        memcpy(av_dovi_get_ext(md, j), av_dovi_get_ext(md, j + 1), md->ext_block_size);
      --md->num_ext_blocks;
      --i;
    }
    else if (e->level == 1)
    {
      e->l1.min_pq = (uint16_t)pq12(0.005);
      e->l1.avg_pq = (uint16_t)pq12(s->avg);
      e->l1.max_pq = (uint16_t)pq12(brightest);
    }
  }
  return m;
}

static pl_opengl g_gl;
static struct dvbridge_gl_frame g_frame;
static float* g_fl;
static int g_flip = -1;

// draws a picture and reads the 12-bit luma code (the packer's own step) of the middle of each band; false where it
// was not drawn or read
static int Draw(struct dvbridge_renderer* d, const void* rpu, size_t bytes, double pts, int luma[NB], const char* name)
{
  const struct dvbridge_geometry geometry = {W, H, 0, 0, W, H};
  int drawn = dvbridge_render_rgb(d, &g_frame.frame, rpu, bytes, pts, pts, geometry);
  pl_tex t = drawn ? dvbridge_render_texture(d) : NULL;
  GLuint gt = t ? pl_opengl_unwrap(g_gl->gpu, t, NULL, NULL, NULL) : 0;
  drawn = drawn && gt;
  if (drawn)
  {
    GLuint fb = 0;
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gt, 0);
    while (glGetError() != GL_NO_ERROR)
    {
    }
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, g_fl);
    drawn = glGetError() == GL_NO_ERROR;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
  }
  if (!drawn)
  {
    printf("not drawn %s: refused %s; not drawn %s\n", name,
           dvbridge_render_refused(d) ? dvbridge_render_refused(d) : "-",
           dvbridge_render_not_drawn(d) ? dvbridge_render_not_drawn(d) : "-");
    return 0;
  }
  // the fine ramp of the bottom half ends at code 940, PQ 1; the bands of the top half at 4000 cd/m2: which is which
  if (g_flip < 0)
  {
    g_flip = g_fl[((size_t)(H / 4) * W + (W - 1)) * 4] > 0.99f;
    printf("framebuffer rows: %s\n", g_flip ? "raster upside down" : "raster order");
  }
  const int bw = W / NB, row = g_flip ? H - 1 - H / 4 : H / 4;
  for (int b = 0; b < NB; ++b)
  {
    const float* p = g_fl + ((size_t)row * W + (size_t)(b * bw + bw / 2)) * 4;
    luma[b] = (int)floor(256.0 + 3504.0 * (0.2627 * p[0] + 0.6780 * p[1] + 0.0593 * p[2]) + 0.5);
  }
  return 1;
}

// the brightest band of a scene within one code of the picture as mastered (4 times its 10-bit code), every band up
// to it; prints them
static int AsMastered(const int luma[NB], double upto, const char* name)
{
  int most = 0;
  for (int b = 0; b < NB && BANDS[b] <= upto; ++b)
  {
    const int err = abs(luma[b] - 4 * code10_of(BANDS[b]));
    most = err > most ? err : most;
  }
  printf("as mastered %s: up to %.0f cd/m2, most %d codes apart\n", name, upto, most);
  return most <= 1;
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
  g_gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!g_gl)
    return 1;

  // the grey ramp, P010 (10-bit codes in the high bits), limited range, chroma 512: the bands in the top half, a fine
  // ramp of every 10-bit code from 64 to 940, 4 columns each, in the bottom half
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
  Check(glGetError() == GL_NO_ERROR &&
            dvbridge_gl_frame_import(&g_frame, g_gl->gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_TOPLEFT),
        "the grey ramp imported (P010)");
  g_fl = malloc(N * 16);

  // a scene of 4000 cd/m2 (its brightest the highest MaxSCL, of red) and one of 800 cd/m2; curves for a display of
  // 1000 cd/m2: with a knee point and nine anchors, and one nearly linear for the scene that such a display holds
  static const struct scene four = {{4000, 3600, 3100}, 180};
  static const struct scene dim = {{800, 700, 650}, 60};
  static const struct curve knee = {1000, 410, 1229, 9, {400, 640, 790, 880, 930, 965, 990, 1005, 1018}};
  static const struct curve linear = {1000, 2048, 1638, 3, {350, 680, 1000}};
  struct the_case
  {
    const char* name;
    const struct scene* scene;
    const struct curve* curve; // NULL: the statistics alone
    int ll;                    // 0: Dolby Vision Standard; else Low-Latency to this peak
    int curve_said, fits;      // what the render must say
  };
  static const struct the_case cases[] = {
      {"standard", &dim, &linear, 0, 0, 0},
      {"ll-maps", &four, &knee, 1000, 1, 0},
      {"ll-fits", &dim, &linear, 1000, 1, 1},
      {"ll-fits-statistics", &dim, NULL, 1000, 0, 0},
  };
  char what[240];
  int luma[NB];
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
  {
    const struct the_case* c = &cases[k];
    void* rpu = MakeRpu(meta0, metaBytes, c->scene);
    struct dvbridge_renderer* d = dvbridge_renderer_create(g_gl->gpu, log);
    if (!d)
    {
      Check(0, "renderer");
      free(rpu);
      continue;
    }
    if (c->ll)
    {
      struct dvbridge_hdr10_mapping ll = {0};
      ll.enabled = true;
      ll.peak = (float)c->ll;
      ll.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
      ll.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
      snprintf(what, sizeof what, "%s: Low-Latency set", c->name);
      Check(dvbridge_render_set_low_latency(d, &ll), what);
    }
    const struct dvbridge_plain_hdr10plus h = Plain(c->scene, c->curve);
    dvbridge_render_set_hdr10plus(d, &h);
    const int drawn = Draw(d, rpu, metaBytes, 0.0, luma, c->name);
    snprintf(what, sizeof what, "%s: drawn and read", c->name);
    Check(drawn, what);
    if (drawn)
    {
      const int said = dvbridge_render_hdr10plus_curve(d), fits = dvbridge_render_hdr10plus_fits(d);
      struct dvbridge_render_notes notes;
      memset(&notes, 0, sizeof(notes));
      const int noted = dvbridge_render_take_notes(d, &notes) && notes.hdr10plus_curve;
      printf("%s: curve said %d, fits %d; noted %d, the note's fits %d; band 800 cd/m2 %d (as mastered %d)\n", c->name,
             said, fits, noted, notes.hdr10plus_fits, luma[18], 4 * code10_of(BANDS[18]));
      snprintf(what, sizeof what, "%s: the curve %s (%d)", c->name, c->curve_said ? "said" : "not said", said);
      Check(said == c->curve_said, what);
      snprintf(what, sizeof what, "%s: %s to fit (%d)", c->name, c->fits ? "said" : "not said", fits);
      Check(fits == c->fits, what);
      snprintf(what, sizeof what, "%s: the note %s (%d %d)", c->name,
               !c->curve_said ? "says nothing of a curve that fits"
               : c->fits      ? "of the curve says that it fits"
                              : "of the curve does not say that it fits",
               noted, notes.hdr10plus_fits);
      Check(c->curve_said ? noted && notes.hdr10plus_fits == c->fits : !notes.hdr10plus_fits, what);
      if (c->fits || (c->ll && !c->curve))
      {
        snprintf(what, sizeof what, "%s: every band up to %.0f cd/m2 within one code of as mastered", c->name,
                 (double)c->scene->maxscl[0]);
        Check(AsMastered(luma, c->scene->maxscl[0], c->name), what);
      }
      if (c->ll && c->curve && !c->fits)
      {
        snprintf(what, sizeof what, "%s: mapped (the band of 800 cd/m2 at %d, more than 8 codes under %d)", c->name,
                 luma[18], 4 * code10_of(BANDS[18]));
        Check(luma[18] < 4 * code10_of(BANDS[18]) - 8, what);
      }
    }
    dvbridge_renderer_destroy(d);
    free(rpu);
  }

  // on one renderer, picture after picture: a scene that fits, one that is mapped, one that fits again
  {
    struct dvbridge_renderer* d = dvbridge_renderer_create(g_gl->gpu, log);
    struct dvbridge_hdr10_mapping ll = {0};
    ll.enabled = true;
    ll.peak = 1000.0f;
    ll.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
    ll.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
    Check(d && dvbridge_render_set_low_latency(d, &ll), "sequence: Low-Latency set");
    static const char* const which[] = {"first", "second", "third"};
    const struct scene* scenes[] = {&dim, &four, &dim};
    const struct curve* curves[] = {&linear, &knee, &linear};
    for (int i = 0; d && i < 3; ++i)
    {
      void* rpu = MakeRpu(meta0, metaBytes, scenes[i]);
      const struct dvbridge_plain_hdr10plus h = Plain(scenes[i], curves[i]);
      dvbridge_render_set_hdr10plus(d, &h);
      const int drawn = Draw(d, rpu, metaBytes, i / 24.0, luma, which[i]);
      snprintf(what, sizeof what, "sequence: the %s picture drawn and read", which[i]);
      Check(drawn, what);
      if (drawn)
      {
        const int said = dvbridge_render_hdr10plus_curve(d), fits = dvbridge_render_hdr10plus_fits(d);
        struct dvbridge_render_notes notes;
        memset(&notes, 0, sizeof(notes));
        const int noted = dvbridge_render_take_notes(d, &notes) && notes.hdr10plus_curve;
        printf("sequence %s: curve said %d, fits %d; noted %d, the note's fits %d; band 800 cd/m2 %d\n", which[i],
               said, fits, noted, notes.hdr10plus_fits, luma[18]);
        snprintf(what, sizeof what, "sequence: the %s picture %s (curve said %d, fits %d)", which[i],
                 i == 1 ? "mapped, not said to fit" : i == 2 ? "said to fit again" : "said to fit", said, fits);
        Check(said && fits == (i != 1), what);
        snprintf(what, sizeof what, "sequence: the %s picture %s (%d %d)", which[i],
                 i ? "makes no note (the note is the first picture's)" : "noted, and its note says that it fits",
                 noted, notes.hdr10plus_fits);
        Check(i ? !noted : noted && notes.hdr10plus_fits, what);
      }
      free(rpu);
    }
    dvbridge_renderer_destroy(d);
  }
  free(g_fl);
  free(y);
  free(uv);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
