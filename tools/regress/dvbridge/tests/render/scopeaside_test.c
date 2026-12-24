// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the picture that Kodi's Dolby Vision bridge draws
// aside for the video analyser (dvbridge_render_aside(), CDVBridgeGLES::DrawAside()), on the software OpenGL ES (zink
// on lavapipe). A profile 8.1 picture made here (a grey ramp of bands and of every 10-bit code, patches of strong
// colour whose chroma changes from sample to sample, a bright strip along its top and a dark one along its bottom),
// with the profile 8.1 RPU of the inputs as it is, drawn by a renderer of the bridge as Kodi's would (the main one: a
// mapping to a display of its own, at the fidelity step-down level 3, whose composed chroma is scaled up bilinearly)
// and aside from it:
//   - aside with a mapping, byte for byte the picture of a renderer made for it alone with that mapping and the main
//     one's step-down level (the 10-bit codes of dvbridge_render_hdr10_store()): to HDR10 on a display of 600 cd/m2,
//     to SDR, and again after a picture aside with none (each mapping set where it changed, and taken off);
//   - aside with none: the picture as composed, the same as such a renderer's without a mapping;
//   - the main renderer draws the same bytes before and after the pictures aside, the same as one made with its
//     mapping alone (nothing of it changes);
//   - its first row is the top of the picture (as the analyser reads it), and it keeps one texture (drawn over, never
//     a second one to keep the picture before);
//   - an HDR10 picture (dvbridge_render_plain(), HDR10 adapted to a display) aside with another mapping, the same as
//     a renderer's made for it;
//   - Dolby Vision Low-Latency: the picture that the native renderer maps (dvbridge_render_set_low_latency(),
//     dvbridge_render_rgb(): floats, made into 10-bit codes here as the bridge rounds them) against the one aside with
//     the same mapping (what the analyser measures for it): the pixels apart and by how much, said, and every pixel
//     within one code.
// The step-down level is checked to change this picture (else the first point would prove nothing of it). The time of
// each render is said (CPU, software GPU: a proportion, not a measure of any hardware).
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED: n failed".
// Usage: scopeaside_test <profile8.meta>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"

#define W 3840
#define H 2160
#define N ((size_t)W * H)
#define STRIP 32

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

static pl_gpu g_gpu;
static pl_log g_log;
static struct dvbridge_gl_frame g_frame;
static void* g_meta;
static size_t g_bytes;
static const struct dvbridge_view VIEW = {0, 0, (float)W, (float)H, 0, 0, W, H};

static double NowMs(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static double pq_of(double nits)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double y = pow(fmax(nits, 0.0) / 10000.0, m1);
  return pow((c1 + c2 * y) / (1 + c3 * y), m2);
}

// a texture's pixels: RGB10_A2 (GL_UNSIGNED_INT_2_10_10_10_REV words) or floats, in the rows of its storage
static int Read(pl_tex t, void* into, int floats)
{
  const GLuint gt = t ? pl_opengl_unwrap(g_gpu, t, NULL, NULL, NULL) : 0;
  if (!gt || t->params.w != W || t->params.h != H)
    return 0;
  while (glGetError() != GL_NO_ERROR)
    ;
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gt, 0);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, 0, W, H, GL_RGBA, floats ? GL_FLOAT : GL_UNSIGNED_INT_2_10_10_10_REV, into);
  const int read = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  return read;
}

static struct dvbridge_renderer* Hdr10(int step)
{
  struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(g_gpu, g_log);
  if (r && !dvbridge_render_hdr10_store(r, 1023, false))
  {
    dvbridge_renderer_destroy(r);
    return NULL;
  }
  if (r)
    dvbridge_render_set_step(r, step);
  return r;
}

static int Draw(struct dvbridge_renderer* r, const struct dvbridge_plain* plain)
{
  return plain ? dvbridge_render_plain(r, &g_frame.frame, plain, VIEW, W, H)
               : dvbridge_render_hdr10(r, &g_frame.frame, g_meta, g_bytes, 0.0, NAN, VIEW, W, H);
}

// the picture of a renderer made for it alone, with that mapping (NULL: none) and step-down level
static int Fresh(const struct dvbridge_hdr10_mapping* m, int step, const struct dvbridge_plain* plain, uint32_t* into)
{
  struct dvbridge_renderer* r = Hdr10(step);
  int ok = r && (!m || dvbridge_render_hdr10_mapping(r, m)) && Draw(r, plain) &&
           Read(dvbridge_render_hdr10_texture(r), into, 0);
  dvbridge_renderer_destroy(r);
  return ok;
}

static double g_asideMs;
static int Aside(struct dvbridge_renderer* aside, const struct dvbridge_renderer* bridge,
                 const struct dvbridge_hdr10_mapping* m, const struct dvbridge_plain* plain, uint32_t* into,
                 pl_tex* texture)
{
  const double t0 = NowMs();
  int ok = dvbridge_render_aside(aside, bridge, &g_frame.frame, plain ? NULL : g_meta, plain ? 0 : g_bytes, plain, 0.0,
                                 NAN, m, VIEW, W, H);
  glFinish();
  g_asideMs = NowMs() - t0;
  const pl_tex t = ok ? dvbridge_render_hdr10_texture(aside) : NULL;
  if (texture)
    *texture = t;
  return ok && Read(t, into, 0);
}

static long Differ(const uint32_t* a, const uint32_t* b)
{
  long n = 0;
  for (size_t i = 0; i < N; ++i)
    n += a[i] != b[i];
  return n;
}

static int Code(uint32_t w, int c) { return (int)(w >> (10 * c) & 1023u); }

// the mean of the green codes of a row of storage
static double RowMean(const uint32_t* p, int row)
{
  double s = 0;
  for (int x = 0; x < W; ++x)
    s += Code(p[(size_t)row * W + x], 1);
  return s / W;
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
  g_bytes = (size_t)ftell(f);
  fseek(f, 0, SEEK_SET);
  g_meta = aligned_alloc(64, (g_bytes + 63) / 64 * 64);
  if (fread(g_meta, 1, g_bytes, f) != g_bytes)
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
  g_log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(g_log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                         .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;
  g_gpu = gl->gpu;

  // the picture, P010 (10-bit codes in the high bits), limited range, its first row the top: the bands of
  // llnits_test.c in the top half, every 10-bit code from 64 to 940 (4 columns each) in the bottom half, a strip of
  // code 800 along the top and of 64 along the bottom; chroma 512 but for patches in the left half of the bottom
  // half, whose chroma changes from sample to sample (strong colours, and edges that the chroma's scaling shows)
  static const double BANDS[] = {0.0,   0.005, 0.05,  0.1,   0.5,   1.0,   2.0,    5.0,    10.0,
                                 20.0,  50.0,  100.0, 150.0, 203.0, 300.0, 381.0,  500.0,  600.0,
                                 800.0, 1000.0, 1500.0, 2000.0, 2485.0, 3000.0, 4000.0};
  const int nb = (int)(sizeof(BANDS) / sizeof(*BANDS)), bw = W / nb;
  uint16_t* y = malloc(N * 2);
  uint16_t* uv = malloc(N);
  for (int r = 0; r < H; ++r)
    for (int x = 0; x < W; ++x)
    {
      int code;
      if (r < STRIP)
        code = 800;
      else if (r >= H - STRIP)
        code = 64;
      else if (r < H / 2)
        code = (int)floor(64.0 + 876.0 * pq_of(BANDS[x / bw < nb ? x / bw : nb - 1]) + 0.5);
      else
        code = 64 + x / 4 > 940 ? 940 : 64 + x / 4;
      y[(size_t)r * W + x] = (uint16_t)(code << 6);
    }
  for (int r = 0; r < H / 2; ++r)
    for (int x = 0; x < W / 2; ++x)
    {
      const int patch = r >= H / 4 + STRIP && r < H / 2 - STRIP && x < W / 4;
      uv[((size_t)r * (W / 2) + x) * 2] = (uint16_t)((patch ? 64 + (x * 7 + r * 3) % 897 : 512) << 6);
      uv[((size_t)r * (W / 2) + x) * 2 + 1] = (uint16_t)((patch ? 64 + (x * 3 + r * 11) % 897 : 512) << 6);
    }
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
  Check(glGetError() == GL_NO_ERROR &&
            dvbridge_gl_frame_import(&g_frame, g_gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_TOPLEFT),
        "the picture imported (P010)");

  // the mappings: the main renderer's (a display of 1000 cd/m2), one aside (600 cd/m2, another curve), SDR, and
  // Low-Latency's (800 cd/m2)
  struct dvbridge_hdr10_mapping m0 = {0}, m1 = {0}, ll = {0};
  m0.enabled = true;
  m0.peak = 1000.0f;
  m0.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
  m0.curve = DVBRIDGE_HDR10_CURVE_BT2390;
  dvbridge_hdr10_mapping_set_trims(&m0, DVBRIDGE_TRIM_PASS_HDR_DEFAULT, false, DVBRIDGE_TRIM_PASS_HDR_DEFAULT);
  m1 = m0;
  m1.peak = 600.0f;
  m1.curve = DVBRIDGE_HDR10_CURVE_ST2094_10;
  const struct dvbridge_hdr10_mapping sdr = dvbridge_sdr_mapping_for(DVBRIDGE_SDR_TARGET_REFERENCE, NULL);
  ll = m0;
  ll.peak = 800.0f;

  uint32_t* a = malloc(N * 4);
  uint32_t* b = malloc(N * 4);
  uint32_t* m = malloc(N * 4);
  char what[240];

  // ---- Dolby Vision: the main renderer, at step-down level 3, with its own mapping
  struct dvbridge_renderer* bridge = Hdr10(3);
  double t0 = NowMs();
  int ok = bridge && dvbridge_render_hdr10_mapping(bridge, &m0) && Draw(bridge, NULL);
  glFinish();
  const double mainMs = NowMs() - t0;
  Check(ok && Read(dvbridge_render_hdr10_texture(bridge), m, 0), "the main renderer draws the picture (1000 cd/m2)");
  printf("time: the main renderer %.0f ms\n", mainMs);

  // the step-down level changes this picture (else what follows would prove nothing of it)
  Check(Fresh(&m1, 3, NULL, a) && Fresh(&m1, 0, NULL, b) && Differ(a, b) > 0,
        "level 3 changes this picture (the chroma scaled up bilinearly)");
  printf("level 3 against 0: %ld pixels apart\n", Differ(a, b));

  struct dvbridge_renderer* aside = Hdr10(0);
  pl_tex first = NULL, again = NULL;
  ok = aside && Aside(aside, bridge, &m1, NULL, b, &first) && Fresh(&m1, 3, NULL, a);
  snprintf(what, sizeof what, "aside-mapped: to 600 cd/m2, the picture of a renderer made for it (%ld pixels apart, "
           "%.0f ms aside)", ok ? Differ(a, b) : -1L, g_asideMs);
  Check(ok && Differ(a, b) == 0, what);
  ok = aside && Aside(aside, bridge, NULL, NULL, b, NULL) && Fresh(NULL, 3, NULL, a);
  snprintf(what, sizeof what, "aside-composed: none, the picture as composed (%ld pixels apart, %.0f ms aside)",
           ok ? Differ(a, b) : -1L, g_asideMs);
  Check(ok && Differ(a, b) == 0, what);
  // its first row is the top: the bright strip, then the dark one at the bottom
  if (ok)
  {
    const double top = RowMean(b, STRIP / 2), bottom = RowMean(b, H - 1 - STRIP / 2);
    snprintf(what, sizeof what, "aside-top: its first row the top of the picture (green %.0f at the top, %.0f at the "
             "bottom)", top, bottom);
    Check(top > 500.0 && bottom < 100.0, what);
  }
  ok = aside && Aside(aside, bridge, &sdr, NULL, b, NULL) && Fresh(&sdr, 3, NULL, a);
  snprintf(what, sizeof what, "aside-sdr: to SDR after none, the picture of a renderer made for it (%ld pixels apart)",
           ok ? Differ(a, b) : -1L);
  Check(ok && Differ(a, b) == 0, what);
  ok = aside && Aside(aside, bridge, &m1, NULL, b, &again) && Fresh(&m1, 3, NULL, a);
  snprintf(what, sizeof what, "aside-again: to 600 cd/m2 again (%ld pixels apart)", ok ? Differ(a, b) : -1L);
  Check(ok && Differ(a, b) == 0, what);
  Check(first && again && first == again, "aside-one-texture: drawn over, no second texture");

  // the main renderer: the same bytes after the pictures aside, the same as one with its mapping alone
  ok = bridge && Draw(bridge, NULL) && Read(dvbridge_render_hdr10_texture(bridge), a, 0);
  snprintf(what, sizeof what, "main-kept: the main renderer draws the same bytes after them (%ld pixels apart)",
           ok ? Differ(a, m) : -1L);
  Check(ok && Differ(a, m) == 0, what);
  ok = Fresh(&m0, 3, NULL, a);
  snprintf(what, sizeof what, "main-own: the same as a renderer with its mapping alone (%ld pixels apart)",
           ok ? Differ(a, m) : -1L);
  Check(ok && Differ(a, m) == 0, what);
  dvbridge_renderer_destroy(aside);
  dvbridge_renderer_destroy(bridge);

  // ---- HDR10 adapted to a display (dvbridge_render_plain()): the main renderer to 1000 cd/m2, aside to 600
  const struct dvbridge_plain plain = {.hlg = false, .full_range = false, .max_luma = 4000.0f, .min_luma = 0.005f,
                                       .max_cll = 4000.0f, .max_fall = 400.0f};
  bridge = Hdr10(0);
  aside = Hdr10(0);
  ok = bridge && aside && dvbridge_render_hdr10_mapping(bridge, &m0) && Draw(bridge, &plain) &&
       Read(dvbridge_render_hdr10_texture(bridge), m, 0) && Aside(aside, bridge, &m1, &plain, b, NULL) &&
       Fresh(&m1, 0, &plain, a);
  snprintf(what, sizeof what, "aside-plain: HDR10 to 600 cd/m2, the picture of a renderer made for it (%ld pixels "
           "apart, %.0f ms aside)", ok ? Differ(a, b) : -1L, g_asideMs);
  Check(ok && Differ(a, b) == 0, what);
  ok = ok && Draw(bridge, &plain) && Read(dvbridge_render_hdr10_texture(bridge), a, 0);
  Check(ok && Differ(a, m) == 0, "main-kept-plain: the main renderer draws the same bytes after it");
  dvbridge_renderer_destroy(aside);
  dvbridge_renderer_destroy(bridge);

  // ---- Low-Latency: the picture the native renderer maps, against the one aside with the same mapping
  struct dvbridge_renderer* native = dvbridge_renderer_create(g_gpu, g_log);
  float* fl = malloc(N * 16);
  aside = Hdr10(0);
  const struct dvbridge_geometry geometry = {W, H, 0, 0, W, H};
  t0 = NowMs();
  ok = native && aside && dvbridge_render_set_low_latency(native, &ll) &&
       dvbridge_render_rgb(native, &g_frame.frame, g_meta, g_bytes, 0.0, NAN, geometry);
  glFinish();
  const double llMs = NowMs() - t0;
  ok = ok && Read(dvbridge_render_texture(native), fl, 1) && Aside(aside, native, &ll, NULL, b, NULL);
  Check(ok, "Low-Latency drawn, and aside with its mapping");
  if (ok)
  {
    // the rows of the native picture: the bright strip says which way they are
    double top = 0, bottom = 0;
    for (int x = 0; x < W; ++x)
    {
      top += fl[((size_t)(STRIP / 2) * W + x) * 4 + 1];
      bottom += fl[((size_t)(H - 1 - STRIP / 2) * W + x) * 4 + 1];
    }
    const int flipped = bottom > top;
    long apart = 0, by[4] = {0};
    int most = 0, mx = 0, my = 0;
    for (int r = 0; r < H; ++r)
      for (int x = 0; x < W; ++x)
      {
        const float* p = fl + ((size_t)(flipped ? H - 1 - r : r) * W + x) * 4;
        const uint32_t w = b[(size_t)r * W + x];
        int far = 0;
        for (int c = 0; c < 3; ++c)
        {
          const int code = (int)floor(fmin(fmax(p[c], 0.0f), 1.0f) * 1023.0 + 0.5);
          const int d = abs(code - Code(w, c));
          far = d > far ? d : far;
        }
        if (far)
        {
          ++apart;
          ++by[far > 3 ? 3 : far];
        }
        if (far > most)
        {
          most = far;
          mx = x;
          my = r;
        }
      }
    printf("low-latency: native rows %s; %ld of %zu pixels apart (by 1: %ld, 2: %ld, 3 or more: %ld), most %d codes "
           "(at %d, %d); %.0f ms native, %.0f ms aside\n",
           flipped ? "from the bottom" : "from the top", apart, N, by[1], by[2], by[3], most, mx, my, llMs, g_asideMs);
    snprintf(what, sizeof what, "aside-ll: Low-Latency as the analyser measures it, every pixel within one code of "
             "what the native renderer maps (%ld apart, most %d)", apart, most);
    Check(most <= 1, what);
  }
  free(fl);
  dvbridge_renderer_destroy(aside);
  dvbridge_renderer_destroy(native);

  free(a);
  free(b);
  free(m);
  dvbridge_gl_frame_release(&g_frame);
  glDeleteTextures(2, tex);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
