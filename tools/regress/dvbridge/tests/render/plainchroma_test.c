// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the chroma of the pictures of
// dvbridge_render_plain() without the halo that Lanczos 3 leaves beside an edge
// (dvbridge_render_set_chroma_edges(), pl_filter_config.antiring_edges of Hades' libplacebo), on the software OpenGL
// ES. A picture of 640x360 (P010, 4:2:0) of a flat luma whose chroma is, from left to right, edges of 96 codes
// upright, level and aslant, a sine of 21 samples in 4 periods along both axes and a flat field. Drawn as it is, as
// HDR10 and as SDR of BT.709; the Cb and Cr of each pixel are read back and compared:
//   - off, and off again after it was on: the same bytes as a renderer that was never told;
//   - on: beside the edges, nothing farther than a code of 8 bits (4 of 10) beyond the two colours of the edge, where
//     the filter alone leaves more than 5 of 10; the sine and the flat field as the filter alone gives them;
//   - a picture of Dolby Vision (dvbridge_render_hdr10(), profile 8.1), whose chroma ETSI GS CCM 001 scales up: the
//     same bytes with it on.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: plainchroma_test <profile8.meta>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"

#define W 640
#define H 360
#define N ((size_t)W * H)
#define LOW 464
#define HIGH 560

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

// the chroma sample of the pattern: fields of 64 samples (128 pixels)
enum { UPRIGHT, LEVEL, ASLANT, SINE, FLAT };
static double Pattern(int x, int y)
{
  switch (x / 64)
  {
    case UPRIGHT:
      return x % 32 < 16 ? LOW : HIGH;
    case LEVEL:
      return y % 32 < 16 ? LOW : HIGH;
    case ASLANT:
      return (x + y) % 40 < 20 ? LOW : HIGH;
    case SINE:
      return 512 + 40 * sin(2 * M_PI * x * 4 / 21.0) * cos(2 * M_PI * y * 4 / 21.0);
    default:
      return 600;
  }
}

static pl_opengl g_gl;
static const struct dvbridge_view WHOLE = {0, 0, (float)W, (float)H, 0, 0, W, H};

static int Read(struct dvbridge_renderer* r, float* into)
{
  const pl_tex tex = dvbridge_render_hdr10_texture(r);
  const GLuint t = tex ? pl_opengl_unwrap(g_gl->gpu, tex, NULL, NULL, NULL) : 0;
  if (!t)
    return 0;
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, into);
  const int read = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  return read;
}

// how far the chroma of a field of the pattern goes beyond the two colours, and how far it is from another drawing,
// in codes of 10 bits (4 chroma samples of its sides left out: they read the next field)
static void Measure(const float* p, const float* other, int field, const double* k, double* beyond, double* apart)
{
  *beyond = *apart = 0;
  for (int y = 0; y < H; ++y)
    for (int x = field * 128 + 8; x < field * 128 + 120; ++x)
    {
      double c[2][2];
      for (int o = 0; o < 2; ++o)
      {
        const float* v = (o ? other : p) + ((size_t)y * W + x) * 4;
        const double l = k[0] * v[0] + (1 - k[0] - k[1]) * v[1] + k[1] * v[2];
        c[o][0] = 512 + 896 * (v[2] - l) / (2 * (1 - k[1]));
        c[o][1] = 512 + 896 * (v[0] - l) / (2 * (1 - k[0]));
      }
      for (int i = 0; i < 2; ++i)
      {
        *beyond = fmax(*beyond, fmax(LOW - c[0][i], c[0][i] - HIGH));
        *apart = fmax(*apart, fabs(c[0][i] - c[1][i]));
      }
    }
}

static void* ReadAll(const char* path, size_t* size)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  void* p = malloc((size_t)n);
  *size = p ? fread(p, 1, (size_t)n, f) : 0;
  fclose(f);
  return p;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  size_t metaBytes = 0;
  void* meta = argc == 2 ? ReadAll(argv[1], &metaBytes) : NULL;
  if (!meta)
    return 2;
  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  const EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
  EGLConfig cfg;
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
    return 1;
  const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  const EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  printf("renderer: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  g_gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!g_gl)
    return 1;

  GLuint tex[2];
  glGenTextures(2, tex);
  uint16_t* luma = malloc(N * 2);
  uint16_t* chroma = malloc(N);
  for (size_t i = 0; i < N; ++i)
    luma[i] = (uint16_t)(400 << 6);
  for (int y = 0; y < H / 2; ++y)
    for (int x = 0; x < W / 2; ++x)
    {
      const int c = (int)lround(Pattern(x, y));
      chroma[(y * (W / 2) + x) * 2] = (uint16_t)(c << 6);
      chroma[(y * (W / 2) + x) * 2 + 1] = (uint16_t)((LOW + HIGH - c) << 6);
    }
  for (int p = 0; p < 2; ++p)
  {
    glBindTexture(GL_TEXTURE_2D, tex[p]);
    if (p)
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822C /* RG16 */, W / 2, H / 2, 0, GL_RG, GL_UNSIGNED_SHORT, chroma);
    else
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /* R16 */, W, H, 0, GL_RED, GL_UNSIGNED_SHORT, luma);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  const struct dvbridge_gl_plane planes[3] = {{tex[0], W, H}, {tex[1], W / 2, H / 2}, {0, 0, 0}};
  struct dvbridge_gl_frame b = {0};
  Check(glGetError() == GL_NO_ERROR &&
            dvbridge_gl_frame_import(&b, g_gl->gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_LEFT),
        "the picture imported (P010)");

  float* drawn[4]; // never told, off, on, off again
  for (int i = 0; i < 4; ++i)
    drawn[i] = calloc(N, 16);
  static const struct
  {
    const char* name;
    struct dvbridge_plain plain;
    double k[2]; // the red and the blue of its matrix
  } KINDS[] = {{"HDR10", {.max_luma = 1000, .min_luma = 0.005f}, {0.2627, 0.0593}},
               {"SDR of BT.709", {.sdr = DVBRIDGE_PLAIN_SDR_BT709}, {0.2126, 0.0722}},
               {"Dolby Vision", {0}, {0.2627, 0.0593}}};
  char what[300];
  for (int kind = 0; kind < 3; ++kind)
  {
    int ok = 1;
    struct dvbridge_renderer* r = NULL;
    for (int i = 0; i < 4 && ok; ++i)
    {
      if (i < 2)
      {
        dvbridge_renderer_destroy(r);
        r = dvbridge_renderer_create_hdr10(g_gl->gpu, log);
        ok = r && dvbridge_render_hdr10_mapping(r, NULL);
      }
      if (ok && i)
        dvbridge_render_set_chroma_edges(r, i == 2);
      if (ok)
        dvbridge_render_set_picture(r, 1); // (one picture of the video, drawn again as its setting changes)
      ok = ok && (kind == 2 ? dvbridge_render_hdr10(r, &b.frame, meta, metaBytes, 0.0, NAN, WHOLE, W, H)
                            : dvbridge_render_plain(r, &b.frame, &KINDS[kind].plain, WHOLE, W, H));
      ok = ok && Read(r, drawn[i]);
    }
    if (!ok && r)
      printf("not drawn: refused %s; not drawn %s\n", dvbridge_render_refused(r) ? dvbridge_render_refused(r) : "-",
             dvbridge_render_not_drawn(r) ? dvbridge_render_not_drawn(r) : "-");
    dvbridge_renderer_destroy(r);
    snprintf(what, sizeof(what), "%s: drawn", KINDS[kind].name);
    Check(ok, what);
    if (!ok)
      continue;
    snprintf(what, sizeof(what), "%s: off, the same bytes as a renderer never told, before and after", KINDS[kind].name);
    Check(!memcmp(drawn[0], drawn[1], N * 16) && !memcmp(drawn[0], drawn[3], N * 16), what);
    if (kind == 2)
    {
      Check(!memcmp(drawn[0], drawn[2], N * 16), "Dolby Vision: on, the same bytes");
      continue;
    }
    static const char* const FIELD[] = {"upright edges", "level edges", "slanted edges", "a sine", "a flat field"};
    for (int f = 0; f < 5; ++f)
    {
      double before, after, apart, none;
      Measure(drawn[0], drawn[2], f, KINDS[kind].k, &before, &apart);
      Measure(drawn[2], drawn[2], f, KINDS[kind].k, &after, &none);
      if (f <= ASLANT)
      {
        snprintf(what, sizeof(what), "%s, %s: %.2f codes beyond the two colours, %.2f before", KINDS[kind].name,
                 FIELD[f], after, before);
        Check(after <= 4.1 && before > 5, what);
      }
      else
      {
        snprintf(what, sizeof(what), "%s, %s: as the filter gives it (%.4f codes apart)", KINDS[kind].name, FIELD[f],
                 apart);
        Check(apart < 0.01, what);
      }
    }
  }
  Check(glGetError() == GL_NO_ERROR, "no GL error is left");
  dvbridge_gl_frame_release(&b);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
