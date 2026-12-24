// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): HDR10+ sent as Dolby Vision Low-Latency, mapped by
// the tone curve of its metadata (dvbridge_render_set_hdr10plus()), on the software OpenGL ES (zink on lavapipe). The
// HDR10+ metadata of each case are made here as FFmpeg gives them (AVDynamicHDRPlus, ApplicationVersion 1: processing
// window 0 with its MaxSCL, the average and the distribution of maxRGB, and a tone curve, its knee point and Bezier
// curve anchors, for a targeted system display), and taken by the bridge's own readers as the player takes them:
// dvbridge_hdr10plus_plain() for what the mapping takes, dvbridge_hdr10plus_level1() and dvbridge_hdr10plus_metadata()
// for the profile 8.1 metadata that the picture is sent with. The picture is the grey ramp of llnits_test.c (bands,
// then every 10-bit code); the picture that the packer takes (dvbridge_render_texture(): RGB in PQ, floats) is made
// into the 12-bit luma code by the packer's own step (Round(256 + 3504 Y) of BT.2020's Y) and compared with a
// reference computed here, apart from the bridge and from libplacebo:
//   - the curve of SMPTE ST 2094-40 8.7.4 (equations (1) to (4)) on the sample in linear light normalized by the
//     scene's brightest (the highest MaxSCL, Annex B.3), its 1.0 the curve's target, in double precision;
//   - on a display of the target's peak, that curve as the studio made it; on a display of another peak, which the
//     standard leaves to the device (B.4.1), adapted as libplacebo's st2094_40() (its src/tone_mapping.c) adapts it,
//     written out again here: towards a clip below the target, towards the identity above it;
//   - around the curve, BT.1886 between libplacebo's PL_COLOR_HDR_BLACK (1e-6 cd/m2, the black that the bridge gives
//     the source and the display) and the scene's brightest, and the display's peak, as libplacebo takes the sample to
//     linear light and back;
//   - nothing mapped where the display holds the scene (libplacebo's pl_tone_map_params_noop(): the same black, the
//     scene's brightest within the display's peak): the picture as mastered, held at the display's peak.
// Every sample within one code; the render says that the curve drew it (dvbridge_render_hdr10plus_curve()) and its
// notes say so (what the player's information shows). Fail closed, byte for byte: HDR10+ statistics without a curve,
// and a curve that goes down (which the reader does not take), draw as Low-Latency without HDR10+; Dolby Vision
// Standard (the display maps the picture) draws the same with HDR10+ given as without, also on the renderer that has
// just drawn Low-Latency with the curve (the next picture), and says no curve.
// Prints "band" lines (input nits and code, output code and nits, reference), "summary" lines (samples that differ,
// the mean error and the largest), "ok:"/"FAIL:" lines and "PASSED|FAILED". The names of the cases with a curve
// begin with "curve-", those of Dolby Vision Standard with "native-": the stage's mutants count the checks that fail
// by them.
// Usage: llhdr10plus_test
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/hdr_dynamic_metadata.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/mem.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_hdr10plus.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"

#define W 3840
#define H 2160
#define N ((size_t)W * H)
// libplacebo's PL_COLOR_HDR_BLACK, cd/m2: the black of the source and of the display, as the bridge gives both
#define BLACK 1e-6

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
static double nits_of(double pq)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double p = pow(fmin(fmax(pq, 0.0), 1.0), 1.0 / m2);
  return 10000.0 * pow(fmax(p - c1, 0.0) / (c2 - c3 * p), 1.0 / m1);
}

// the HDR10+ metadata of a scene: MaxSCL and the average of maxRGB (cd/m2), and the distribution of maxRGB at
// PERCENTAGES (cd/m2; ApplicationVersion 1: the entries at 5 and 10 are 0 and 0.00255 of 10000 cd/m2, ST 2094-40
// 8.5.4, not percentiles)
struct scene
{
  double maxscl[3], average, dist[9];
};
static const unsigned PERCENTAGES[9] = {1, 5, 10, 25, 50, 75, 90, 95, 99};
// a tone curve: its targeted system display (cd/m2), its knee point (of 4095) and its anchors P1..P(N-1) (of 1023),
// as ST 2094-40 codes them
struct curve
{
  int target;
  int kx, ky;
  int anchors;
  int anchor[15];
};

static AVDynamicHDRPlus* MakeHdr10plus(const struct scene* s, const struct curve* c, size_t* size)
{
  AVDynamicHDRPlus* m = av_dynamic_hdr_plus_alloc(size);
  if (!m)
    return NULL;
  m->itu_t_t35_country_code = 0xB5;
  m->application_version = 1;
  m->num_windows = 1;
  m->targeted_system_display_maximum_luminance = (AVRational){c ? c->target : 1000, 1};
  AVHDRPlusColorTransformParams* w = &m->params[0];
  for (int i = 0; i < 3; ++i)
    w->maxscl[i] = (AVRational){(int)lround(s->maxscl[i] * 10.0), 100000};
  w->average_maxrgb = (AVRational){(int)lround(s->average * 10.0), 100000};
  w->num_distribution_maxrgb_percentiles = 9;
  for (int i = 0; i < 9; ++i)
  {
    w->distribution_maxrgb[i].percentage = (uint8_t)PERCENTAGES[i];
    w->distribution_maxrgb[i].percentile = (AVRational){(int)lround(s->dist[i] * 10.0), 100000};
  }
  w->tone_mapping_flag = c != NULL;
  if (c)
  {
    w->knee_point_x = (AVRational){c->kx, 4095};
    w->knee_point_y = (AVRational){c->ky, 4095};
    w->num_bezier_curve_anchors = (uint8_t)c->anchors;
    for (int i = 0; i < c->anchors; ++i)
      w->bezier_curve_anchors[i] = (AVRational){c->anchor[i], 1023};
  }
  return m;
}

static double binom(int n, int k)
{
  double c = 1.0;
  for (int i = 1; i <= k; ++i)
    c = c * (n - k + i) / i;
  return c;
}
// SMPTE ST 2094-40 8.7.4, equations (1) to (4): f_N(s), s in [0, 1], of the knee point (kx, ky) and the control
// points P0 = 0, P1..P(N-1) (the anchors), PN = 1
static double f_n(double s, double kx, double ky, int n, const double* p)
{
  if (kx > 0.0 && s <= kx)
    return ky / kx * s;
  const double t = (s - kx) / (1.0 - kx);
  double b = 0.0;
  for (int k = 0; k <= n; ++k)
    b += binom(n, k) * pow(t, k) * pow(1.0 - t, n - k) * p[k];
  return ky + (1.0 - ky) * b;
}
// where libplacebo puts the first control point when it moves a curve towards a clip or the identity
static double intercept(int n, double kx, double ky)
{
  if (kx <= 0.0 || ky >= 1.0)
    return 1.0 / n;
  return fmin(ky / kx * (1.0 - kx) / (1.0 - ky) / n, 1.0);
}
// what the picture's curve draws for a sample of nits, the scene's brightest smax, on a display of peak dmax
// (cd/m2)
static double mapped(double nits, const struct curve* c, double smax, double dmax)
{
  if (smax < dmax + 1e-2)
    return fmin(nits, dmax); // the display holds the scene: nothing mapped
  const double d = dmax, target = fmin(fmax((double)c->target, BLACK), smax);
  const int n = c->anchors + 1;
  double p[17], kx = c->kx / 4095.0, ky = c->ky / 4095.0;
  p[0] = 0.0;
  for (int i = 1; i < n; ++i)
    p[i] = c->anchor[i - 1] / 1023.0;
  p[n] = 1.0;
  if (d < target)
  {
    // a display darker than the target: the knee scaled down, its slope nearer a clip
    const double u = d / target;
    kx *= u;
    ky *= u;
    const double beta = n * kx / (1.0 - kx);
    const double kxy = fmin(kx * smax / d, beta / (beta + 1.0));
    ky = kxy + (ky - kxy) * u;
    for (int i = 2; i <= n; ++i)
      p[i] = 1.0 + (p[i] - 1.0) * u;
    const double ic = intercept(n, kx, ky);
    p[1] = ic + (p[1] - ic) * u;
  }
  else if (d > target)
  {
    // a display brighter than the target: the curve nearer the identity as the display nears the scene's brightest
    const double w = pow(1.0 - (d - target) / (smax - target), 1.4);
    ky *= target / d;
    const double kxy = kx * d / smax;
    ky = kxy + (ky - kxy) * w;
    for (int i = 2; i < n; ++i)
      p[i] = (double)i / n + (p[i] - (double)i / n) * w;
    const double ic = intercept(n, kx, ky);
    p[1] = ic + (p[1] - ic) * w;
  }
  const double lb = pow(BLACK, 1.0 / 2.4);
  double x = fmin(fmax(nits, BLACK), smax);
  x = pow((pow(x, 1.0 / 2.4) - lb) / (pow(smax, 1.0 / 2.4) - lb), 2.4);
  x = f_n(x, kx, ky, n, p);
  x = pow((pow(d, 1.0 / 2.4) - lb) * pow(x, 1.0 / 2.4) + lb, 2.4);
  return fmin(fmax(x, BLACK), d);
}

// the grey bands: the luminance of each, cd/m2
static const double BANDS[] = {0.0,   0.005, 0.05,  0.1,   0.5,   1.0,   2.0,    5.0,    10.0,   20.0,
                               50.0,  100.0, 150.0, 203.0, 300.0, 400.0, 500.0,  600.0,  800.0,  1000.0,
                               1500.0, 2000.0, 2500.0, 3000.0, 4000.0};
#define NB ((int)(sizeof(BANDS) / sizeof(*BANDS)))
static int code10_of(double nits) { return (int)floor(64.0 + 876.0 * pq_of(nits) + 0.5); }

// the 12-bit luma codes of a drawn picture against the curve of a case: a band is W / NB columns and its sample the
// middle of its middle row; the fine ramp, every column of its middle row. Prints the bands and a summary; returns
// the largest error
static double Compare(const char* name, const float* fl, int flip, const struct curve* c, double smax, double dmax)
{
  const int bw = W / NB;
  double sum = 0, most = 0, most_ref = 0;
  long differ = 0, total = 0;
  int most_code10 = 0, most_luma = 0;
  for (int pass = 0; pass < 2; ++pass)
  {
    const int row = pass == 0 ? H / 4 : 3 * H / 4;
    const int fbrow = flip ? H - 1 - row : row;
    for (int x = 0; x < W; ++x)
    {
      if (pass == 0 && (x % bw != bw / 2 || x / bw >= NB))
        continue;
      const float* p = fl + ((size_t)fbrow * W + x) * 4;
      const int luma = (int)floor(256.0 + 3504.0 * (0.2627 * p[0] + 0.6780 * p[1] + 0.0593 * p[2]) + 0.5);
      const int code10 = pass == 0 ? code10_of(BANDS[x / bw]) : (64 + x / 4 > 940 ? 940 : 64 + x / 4);
      const double in = nits_of((code10 - 64) / 876.0);
      const double ref = floor(256.0 + 3504.0 * pq_of(mapped(in, c, smax, dmax)) + 0.5);
      const double err = fabs(luma - ref);
      ++total;
      differ += err != 0.0;
      sum += err;
      if (err > most)
      {
        most = err;
        most_code10 = code10;
        most_luma = luma;
        most_ref = ref;
      }
      if (pass == 0)
        printf("band %s: %9.3f cd/m2 code10 %4d -> luma12 %4d = %9.3f cd/m2; reference %4.0f = %9.3f cd/m2\n", name,
               BANDS[x / bw], code10, luma, nits_of((luma - 256) / 3504.0), ref, nits_of((ref - 256) / 3504.0));
    }
  }
  printf("summary %s: %ld of %ld samples differ from the reference, mean |error| %.4f, most %.0f (code10 %d: %d, "
         "reference %.0f)\n",
         name, differ, total, sum / total, most, most_code10, most_luma, most_ref);
  return most;
}

// the same floats as a picture kept before; else how many differ, and by how much at most
static int Same(const float* a, const float* b, const char* name)
{
  if (!memcmp(a, b, N * 4 * sizeof(float)))
    return 1;
  size_t n = 0;
  double most = 0;
  for (size_t i = 0; i < N * 4; ++i)
    if (a[i] != b[i])
    {
      ++n;
      most = fmax(most, fabs((double)a[i] - (double)b[i]));
    }
  printf("%s: %zu floats differ, by %.6f at most\n", name, n, most);
  return 0;
}

// draws a picture with its metadata and reads what the packer takes into fl; 1 drawn and read
static int Draw(struct dvbridge_renderer* d, const struct pl_frame* frame, const AVDOVIMetadata* rpu, size_t bytes,
                double pts, pl_gpu gpu, float* fl, const char* name)
{
  const struct dvbridge_geometry geometry = {W, H, 0, 0, W, H};
  int drawn = dvbridge_render_rgb(d, frame, rpu, bytes, pts, pts, geometry);
  pl_tex t = drawn ? dvbridge_render_texture(d) : NULL;
  GLuint gt = t ? pl_opengl_unwrap(gpu, t, NULL, NULL, NULL) : 0;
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
  if (!drawn)
    printf("not drawn %s: refused %s; not drawn %s\n", name, dvbridge_render_refused(d) ? dvbridge_render_refused(d) : "-",
           dvbridge_render_not_drawn(d) ? dvbridge_render_not_drawn(d) : "-");
  return drawn;
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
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

  // the grey ramp of llnits_test.c, P010 (10-bit codes in the high bits), limited range, chroma 512: the bands in the
  // top half, every 10-bit code from 64 to 940 (4 columns each) in the bottom half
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

  // scenes: one of 4000 cd/m2 (the brightest the highest MaxSCL, of red), one of 2000 and one of 800 cd/m2
  static const struct scene four = {{4000, 3600, 3100}, 180, {0.1, 0, 25.5, 3, 25, 120, 500, 1000, 3500}};
  static const struct scene two = {{2000, 2000, 1500}, 120, {0.05, 0, 25.5, 2, 15, 80, 300, 700, 1800}};
  static const struct scene dim = {{800, 700, 650}, 60, {0.05, 0, 25.5, 1, 8, 40, 150, 300, 700}};
  // curves for a display of 1000 cd/m2: with a knee point and nine anchors (the most of ApplicationVersion 1);
  // without a knee point (Bezier over the whole range); one nearly linear for the scene that a display of 1000 holds;
  // and one that goes down (ST 2094-40 8.7.4 (2) does not allow it: the reader leaves it out)
  static const struct curve knee = {1000, 410, 1229, 9, {400, 640, 790, 880, 930, 965, 990, 1005, 1018}};
  static const struct curve noknee = {1000, 0, 0, 4, {700, 900, 980, 1015}};
  static const struct curve linear = {1000, 2048, 1638, 3, {350, 680, 1000}};
  static const struct curve falling = {1000, 410, 1229, 4, {1023, 1023, 0, 0}};
  // what a case is compared with: the curve's reference; or kept, and the same bytes as Standard or Low-Latency
  // without HDR10+
  enum { CURVE, KEEP_STANDARD, KEEP_LL, AS_STANDARD, AS_LL };
  struct the_case
  {
    const char* name;
    const struct scene* scene;
    const struct curve* curve; // the curve that the metadata carry; NULL, the statistics alone
    int given;                 // the HDR10+ metadata given to the renderer
    int ll;                    // 0: Dolby Vision Standard; else Low-Latency to this peak
    int against;
    int then_standard;         // then Standard on the same renderer, the metadata still given
  };
  static const struct the_case cases[] = {
      {"native-plain", &four, &knee, 0, 0, KEEP_STANDARD, 0},
      {"native-hdr10plus", &four, &knee, 1, 0, AS_STANDARD, 0},
      {"ll-plain", &four, &knee, 0, 1000, KEEP_LL, 0},
      {"ll-statistics", &four, NULL, 1, 1000, AS_LL, 0},
      {"ll-falling", &four, &falling, 1, 1000, AS_LL, 0},
      // on a display of the target's peak; darker (600) and brighter (2000) than it
      {"curve-d1000-t1000", &four, &knee, 1, 1000, CURVE, 1},
      {"curve-d600-t1000", &four, &knee, 1, 600, CURVE, 0},
      {"curve-d2000-t1000", &four, &knee, 1, 2000, CURVE, 0},
      {"curve-d1000-noknee", &two, &noknee, 1, 1000, CURVE, 0},
      // the scene held by the display: as mastered
      {"curve-d1000-fits", &dim, &linear, 1, 1000, CURVE, 0},
  };
  AVMasteringDisplayMetadata mastering;
  memset(&mastering, 0, sizeof(mastering));
  mastering.has_luminance = 1;
  mastering.max_luminance = (AVRational){4000, 1};
  mastering.min_luminance = (AVRational){50, 10000};

  float* fl = malloc(N * 4 * sizeof(float));
  float* standard = malloc(N * 4 * sizeof(float));
  float* ll = malloc(N * 4 * sizeof(float));
  int have_standard = 0, have_ll = 0, flip = -1;
  for (size_t k = 0; k < sizeof(cases) / sizeof(*cases); ++k)
  {
    const struct the_case* c = &cases[k];
    char what[240];
    size_t hsize = 0;
    AVDynamicHDRPlus* m = MakeHdr10plus(c->scene, c->curve, &hsize);
    struct dvbridge_plain_hdr10plus plain = {0};
    const char *why = NULL, *curve_why = NULL;
    const int got = m && dvbridge_hdr10plus_plain(m, &plain, &why, &curve_why);
    struct dvbridge_hdr10plus_l1 l1 = {0};
    size_t bytes = 0;
    AVDOVIMetadata* rpu = m && dvbridge_hdr10plus_level1(m, &l1)
                              ? dvbridge_hdr10plus_metadata(&l1, &mastering, NULL, true, &bytes)
                              : NULL;
    const int curve_taken = c->curve && c->curve != &falling;
    snprintf(what, sizeof what, "%s: the HDR10+ metadata read (%s), their curve %s (%s), the profile 8.1 metadata made "
             "from them (level 1 %u %u %u)", c->name, got ? "yes" : why, plain.curve ? "taken" : "not taken",
             curve_why ? curve_why : "-", rpu ? l1.min_pq : 0, rpu ? l1.max_pq : 0, rpu ? l1.avg_pq : 0);
    Check(got && rpu && plain.curve == curve_taken, what);
    struct dvbridge_renderer* d = rpu ? dvbridge_renderer_create(gl->gpu, log) : NULL;
    if (!d)
    {
      Check(0, "renderer");
      av_free(m);
      av_free(rpu);
      continue;
    }
    if (c->ll)
    {
      struct dvbridge_hdr10_mapping map = {0};
      map.enabled = true;
      map.peak = (float)c->ll;
      map.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
      map.curve = DVBRIDGE_HDR10_CURVE_ST2094_10;
      snprintf(what, sizeof what, "%s: Low-Latency set", c->name);
      Check(dvbridge_render_set_low_latency(d, &map), what);
    }
    if (c->given)
      dvbridge_render_set_hdr10plus(d, &plain);
    const int drawn = Draw(d, &b.frame, rpu, bytes, 0.0, gl->gpu, fl, c->name);
    snprintf(what, sizeof what, "%s: drawn and read", c->name);
    Check(drawn, what);
    if (drawn)
    {
      const int said = dvbridge_render_hdr10plus_curve(d);
      struct dvbridge_render_notes notes;
      memset(&notes, 0, sizeof(notes));
      // (a note is made once a renderer: this one's first picture)
      const int noted = dvbridge_render_take_notes(d, &notes) && notes.hdr10plus_curve && notes.hdr10plus_ll &&
                        notes.hdr10plus.curve;
      if (flip < 0)
      {
        // the fine ramp ends at code 940, PQ 1 natively; the bands at 4000 cd/m2: which half is which
        flip = fl[((size_t)(H / 4) * W + (W - 1)) * 4] > 0.99f;
        printf("framebuffer rows: %s\n", flip ? "raster upside down" : "raster order");
      }
      if (c->against == CURVE)
      {
        const double smax = fmax(c->scene->maxscl[0], fmax(c->scene->maxscl[1], c->scene->maxscl[2]));
        const double most = Compare(c->name, fl, flip, c->curve, smax, c->ll);
        snprintf(what, sizeof what, "%s: every sample within one code of the curve (most %.0f)", c->name, most);
        Check(most <= 1.0, what);
        snprintf(what, sizeof what, "%s: the render says that the curve drew it, and its notes too (%d %d)", c->name,
                 said, noted);
        Check(said && noted && notes.hdr10plus.target == plain.target, what);
      }
      else
      {
        if (c->against == KEEP_STANDARD || c->against == KEEP_LL)
        {
          memcpy(c->against == KEEP_STANDARD ? standard : ll, fl, N * 4 * sizeof(float));
          *(c->against == KEEP_STANDARD ? &have_standard : &have_ll) = 1;
        }
        else
        {
          const int standard_too = c->against == AS_STANDARD;
          snprintf(what, sizeof what, "%s: the same bytes as %s without HDR10+", c->name,
                   standard_too ? "Dolby Vision Standard" : "Low-Latency");
          Check((standard_too ? have_standard : have_ll) && Same(fl, standard_too ? standard : ll, c->name), what);
        }
        snprintf(what, sizeof what, "%s: no curve said or noted (%d %d)", c->name, said, noted);
        Check(!said && !noted, what);
      }
    }
    if (drawn && c->then_standard)
    {
      // the next picture in Dolby Vision Standard, on the renderer that has just drawn Low-Latency with the curve, its
      // HDR10+ metadata still given
      dvbridge_render_set_low_latency(d, NULL);
      const int again = Draw(d, &b.frame, rpu, bytes, 1.0 / 24.0, gl->gpu, fl, "native-after-ll");
      Check(again, "native-after-ll: drawn and read");
      if (again)
      {
        Check(have_standard && Same(fl, standard, "native-after-ll"),
              "native-after-ll: the same bytes as Dolby Vision Standard without HDR10+");
        // (its notes were made by the picture before: only what the render says)
        Check(!dvbridge_render_hdr10plus_curve(d), "native-after-ll: no curve said");
      }
    }
    dvbridge_renderer_destroy(d);
    av_free(m);
    av_free(rpu);
  }
  free(fl);
  free(standard);
  free(ll);
  free(y);
  free(uv);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
