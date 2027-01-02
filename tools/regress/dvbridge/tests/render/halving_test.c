// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): a picture of Dolby Vision shown at half its size (an
// eye of a 3840x2160 3D video side by side or top and bottom, a 3840x2160 picture on a 1920x1080 output), rebuilt as
// HDR10 by the bridge on the software OpenGL ES (zink on lavapipe) in its two ways: decoded at its own size into a
// texture that the scaler reads, as before, and halved as it is read (dvbridge_render_set_halving(),
// pl_render_params.halve_in_reader of libplacebo-9999).
//
// Both are measured against the same picture worked out here in double precision, from the text and not from the
// shaders: the composed planes of ETSI GS CCM 001 clause 5.4, exact (src/ccm_ref.c), their chroma at the top left
// scaled up by Lanczos of three lobes (at the last step-down level by the middle of its two neighbours), the matrix of
// the metadata, SMPTE ST 2084 to light, the Hermite filter at half the size (5, 27, 27 and 5 of 64) and back. What is
// compared is the picture that goes out, in codes of 10 bits. The new way has to be as near as the one before in each
// of: the mean difference, the furthest sample, and the samples over half a code; and within a tenth of a code of what
// it is to be, everywhere. (The last level resamples the enhancement layer otherwise too, which the double precision
// does not: with the residual only the mean and the furthest sample are asked for there.) The same with the base layer
// as an HDR10 picture (dvbridge_render_plain()). Besides: which way the bridge says that it drew, how many passes each
// takes, that a picture that is not halved is the same bytes with and without, and the time of each on this machine.
//
// Usage: halving_test <picture folder of ref_dump> <exact planes, with the residual> <exact planes, without>
//   HALVING_TIMES=<n>: that many pictures of each timed (none by default)
//   HALVING_QUICK=1: only the picture without the residual at level 0 (for the mutants)
//   HALVING_FAILS=halving|luma: the libplacebo is one whose halving, or whose luma composed as it is read, does not
//   compile: only that one is to be given up, and the pictures drawn
// Prints "ok:"/"FAIL:" lines and "PASSED: 0 failed" or "FAILED: <n> failed".
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/pixfmt.h>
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
#include "layers.h"
#include "upload.h"

#define W 3840
#define H 2160
#define PIXELS ((size_t)W * H)

static int g_failures;
static void Check(int ok, const char* id, const char* text)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, text);
  if (!ok)
    ++g_failures;
}

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_ERR && !getenv("HALVING_FAILS"))
    printf("libplacebo: %s\n", msg);
}

// ------------------------------------------------------------------------------------------------ double precision
static double Light(double e) // SMPTE ST 2084, 1 = 10000 cd/m2
{
  const double p = pow(fmin(fmax(e, 0), 1), 32.0 / 2523);
  return pow(fmax(p - 3424.0 / 4096, 0) / (2413.0 / 128 - 2392.0 / 128 * p), 16384.0 / 2610);
}

static double Code(double y)
{
  const double p = pow(fmax(y, 0), 2610.0 / 16384);
  return pow((3424.0 / 4096 + 2413.0 / 128 * p) / (1 + 2392.0 / 128 * p), 2523.0 / 32);
}

static uint16_t* Plane(const char* prefix, const char* name, int w, int h)
{
  char path[1024];
  snprintf(path, sizeof path, "%s_%s.u16", prefix, name);
  FILE* f = fopen(path, "rb");
  uint16_t* v = malloc((size_t)w * h * 2);
  if (!f || !v || fread(v, 2, (size_t)w * h, f) != (size_t)w * h)
  {
    printf("FAIL: %s is not read\n", path);
    exit(2);
  }
  fclose(f);
  return v;
}

static int Clamp(int x, int most) { return x < 0 ? 0 : x > most ? most : x; }

// a chroma plane at the size of the luma: its samples on the even columns and rows, Lanczos of 3 lobes between them, or
// the middle of the two next to it (the chroma of the last of the step-down levels)
static double* Chroma(const uint16_t* c, bool bilinear)
{
  const int w = W / 2, h = H / 2;
  double taps[6], sum = 0;
  for (int i = 0; i < 6; ++i)
  {
    const double x = M_PI * (i - 2.5);
    sum += taps[i] = bilinear ? i == 2 || i == 3 : sin(x) / x * sin(x / 3) / (x / 3);
  }
  double *rows = malloc((size_t)w * H * sizeof *rows), *out = malloc(PIXELS * sizeof *out);
  if (!rows || !out)
    exit(2);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < w; ++x)
    {
      double v = 0;
      for (int i = 0; y & 1 && i < 6; ++i)
        v += taps[i] / sum * c[(size_t)Clamp(y / 2 - 2 + i, h - 1) * w + x];
      rows[(size_t)y * w + x] = y & 1 ? v : c[(size_t)(y / 2) * w + x];
    }
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
    {
      const double* row = rows + (size_t)y * w;
      double v = 0;
      for (int i = 0; x & 1 && i < 6; ++i)
        v += taps[i] / sum * row[Clamp(x / 2 - 2 + i, w - 1)];
      out[(size_t)y * W + x] = x & 1 ? v : row[x / 2];
    }
  free(rows);
  return out;
}

// the picture in light, three to a pixel: of Dolby Vision from its exact composed planes (12 bits: 2^12 is 1) and the
// matrix of its metadata; without them, the base layer as HDR10 (10 bits, limited range, the matrix of BT.2020)
static double* Picture(const char* prefix, const struct fid_plane* base, const AVDOVIColorMetadata* color, bool bilinear)
{
  uint16_t *y = base ? base[0].v : Plane(prefix, "y", W, H), *cb = base ? base[1].v : Plane(prefix, "cb", W / 2, H / 2),
           *cr = base ? base[2].v : Plane(prefix, "cr", W / 2, H / 2);
  double *b = Chroma(cb, bilinear), *r = Chroma(cr, bilinear), *out = malloc(PIXELS * 3 * sizeof *out);
  if (!out)
    exit(2);
  double m[3][3], off[3];
  for (int i = 0; i < 9; ++i)
    m[i / 3][i % 3] = av_q2d(color->ycc_to_rgb_matrix[i]);
  for (int i = 0; i < 3; ++i)
    off[i] = av_q2d(color->ycc_to_rgb_offset[i]);
  const double kr = 0.2627, kb = 0.0593, kg = 1 - kr - kb, one = base ? 1 : 4096;
  const double plain[3][3] = {{1, 0, 2 * (1 - kr)},
                              {1, -2 * (1 - kb) * kb / kg, -2 * (1 - kr) * kr / kg},
                              {1, 2 * (1 - kb), 0}};
  double scale[3] = {1, 1, 1};
  if (base)
  {
    memcpy(m, plain, sizeof m);
    off[0] = 64 / 876.0;
    off[1] = off[2] = 512 / 896.0;
    scale[0] = 1 / 876.0;
    scale[1] = scale[2] = 1 / 896.0;
  }
#pragma omp parallel for
  for (size_t i = 0; i < PIXELS; ++i)
  {
    const double v[3] = {y[i] * scale[0] / one - off[0], b[i] * scale[1] / one - off[1], r[i] * scale[2] / one - off[2]};
    for (int c = 0; c < 3; ++c)
      out[i * 3 + c] = Light(m[c][0] * v[0] + m[c][1] * v[1] + m[c][2] * v[2]);
  }
  if (!base)
    free(y), free(cb), free(cr);
  free(b), free(r);
  return out;
}

static double* Halve(const double* in, int w, int h, int axis)
{
  static const double weights[4] = {5.0 / 64, 27.0 / 64, 27.0 / 64, 5.0 / 64};
  const int ow = axis ? w : w / 2, oh = axis ? h / 2 : h;
  double* out = calloc((size_t)ow * oh * 3, sizeof *out);
  if (!out)
    exit(2);
  for (int y = 0; y < oh; ++y)
    for (int x = 0; x < ow; ++x)
      for (int i = 0; i < 4; ++i)
      {
        const int sx = axis ? x : Clamp(2 * x - 1 + i, w - 1), sy = axis ? Clamp(2 * y - 1 + i, h - 1) : y;
        for (int c = 0; c < 3; ++c)
          out[((size_t)y * ow + x) * 3 + c] += weights[i] * in[((size_t)sy * w + sx) * 3 + c];
      }
  return out;
}

// ------------------------------------------------------------------------------------------------ the bridge
struct View
{
  const char* name;
  int w, h;           // of the place
  int out_w, out_h;   // of the output
};
static const struct View VIEWS[] = {
    {"side by side", W / 2, H, W, H}, {"top and bottom", W, H / 2, W, H}, {"1920x1080", W / 2, H / 2, W / 2, H / 2}};

struct Drawn
{
  float* px;
  unsigned passes;
  enum dvbridge_halving how;
  double ms;
};

static pl_gpu g_gpu;

static double Now(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int Compare(const void* a, const void* b)
{
  return *(const double*)a < *(const double*)b ? -1 : *(const double*)a > *(const double*)b;
}

enum Kind { RESIDUAL, WITHOUT, HDR10 };
static int Draw(struct dvbridge_renderer* r, const struct pl_frame* frame, const struct fid_picture* p, enum Kind kind,
                const struct View* v, int level, bool in_reader, int times, struct Drawn* out)
{
  const double pts = p->bl_pts / 1000.0;
  const struct dvbridge_plain plain = {.max_luma = 1000, .min_luma = 0.0001f};
  const struct dvbridge_view view = {0, 0, W, H, 0, 0, v->w, v->h};
  dvbridge_render_set_step(r, level);
  dvbridge_render_set_halving(r, in_reader);
  int ok = 1;
  double took[64];
  for (int i = 0; ok && i <= times; ++i)
  {
    GLuint q = 0;
    glGenQueries(1, &q);
    glFinish();
    const double from = Now();
    glBeginQuery(GL_PRIMITIVES_GENERATED, q);
    ok = kind == HDR10 ? dvbridge_render_plain(r, frame, &plain, view, v->out_w, v->out_h)
                       : dvbridge_render_hdr10(r, frame, p->meta, p->meta_size, pts, kind == RESIDUAL ? pts : NAN, view,
                                               v->out_w, v->out_h);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glFinish();
    if (i)
      took[i - 1] = Now() - from;
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &out->passes);
    glDeleteQueries(1, &q);
  }
  out->ms = 0;
  if (times)
  {
    qsort(took, (size_t)times, sizeof *took, Compare);
    out->ms = took[times / 2];
  }
  out->how = dvbridge_render_halving(r);
  ok = ok && (kind == HDR10 || dvbridge_render_residual_drawn(r) == (kind == RESIDUAL));
  const pl_tex tex = ok ? dvbridge_render_hdr10_texture(r) : NULL;
  const GLuint id = tex ? pl_opengl_unwrap(g_gpu, tex, NULL, NULL, NULL) : 0;
  if (!id)
    return 0;
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, id, 0);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  while (glGetError() != GL_NO_ERROR)
    ;
  out->px = out->px ? out->px : malloc(PIXELS * 16);
  glReadPixels(0, 0, v->w, v->h, GL_RGBA, GL_FLOAT, out->px);
  ok = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  return ok;
}

struct Error
{
  double mean, most, over; // codes of 1023, and the samples over half a code of a hundred
};
static struct Error Against(const struct Drawn* d, const double* light, size_t pixels)
{
  double sum = 0, most = 0;
  size_t over = 0;
#pragma omp parallel for reduction(+ : sum, over) reduction(max : most)
  for (size_t i = 0; i < pixels; ++i)
    for (int c = 0; c < 3; ++c)
    {
      const double off = fabs(d->px[i * 4 + c] - Code(light[i * 3 + c])) * 1023;
      sum += off;
      most = fmax(most, off);
      over += off > 0.5;
    }
  return (struct Error){sum / (3.0 * pixels), most, 100.0 * over / (3.0 * pixels)};
}

static int Open(pl_log log, pl_opengl* gl)
{
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  EGLDisplay dpy = get ? get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
  EGLint n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 0;
  const EGLint wanted[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  EGLConfig config;
  if (!eglChooseConfig(dpy, wanted, &config, 1, &n) || !n)
    return 0;
  const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
  const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLContext context = eglCreateContext(dpy, config, EGL_NO_CONTEXT, version);
  EGLSurface surface = eglCreatePbufferSurface(dpy, config, size);
  if (context == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, surface, surface, context))
    return 0;
  *gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                               .egl_display = dpy, .egl_context = context, .allow_software = true));
  return *gl != NULL;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (argc != 4)
    return 2;
  const char* fails = getenv("HALVING_FAILS");
  const int times = getenv("HALVING_TIMES") ? atoi(getenv("HALVING_TIMES")) : 0;
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  pl_opengl gl = NULL;
  struct fid_picture p;
  struct fid_gl_layer up[2] = {0};
  struct dvbridge_gl_frame layer[2] = {0};
  const char* failed = times < 0 || times > 64 || !Open(log, &gl) ? "the GPU"
                       : !fid_load(argv[1], &p) || p.bl[0].w != W || p.bl[0].h != H ? "the picture"
                       : !fid_upload(&up[0], p.bl, p.bl_loc, 1) || !fid_upload(&up[1], p.el, p.el_loc, 1) ? "its textures"
                                                                                                         : NULL;
  if (failed)
  {
    printf("FAIL: %s\n", failed);
    return 2;
  }
  g_gpu = gl->gpu;
  for (int i = 0; i < 2; ++i)
  {
    const struct fid_plane* from = i ? p.el : p.bl;
    struct dvbridge_gl_plane planes[3] = {{up[i].tex[0], from[0].w, from[0].h}, {up[i].tex[1], from[1].w, from[1].h}, {0, 0, 0}};
    if (!dvbridge_gl_frame_import(&layer[i], g_gpu, DVBRIDGE_P010, from[0].w, from[0].h, planes,
                                  (enum AVChromaLocation)(i ? p.el_loc : p.bl_loc)))
      return 2;
  }
  struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(g_gpu, log);
  char id[128], text[512];
  struct Drawn way[2] = {0};

  // (the first picture that a GPU fails is drawn all the same, and what failed is not asked for again; where it was the
  // halving, the pictures after it are drawn as the one before it, the luma still composed as it is read)
  if (fails)
  {
    const int before = Draw(r, &layer[0].frame, &p, WITHOUT, &VIEWS[0], 0, false, 0, &way[0]);
    const unsigned passes = way[0].passes;
    const int drawn = Draw(r, &layer[0].frame, &p, WITHOUT, &VIEWS[0], 0, true, 0, &way[1]) &&
                      Draw(r, &layer[0].frame, &p, WITHOUT, &VIEWS[0], 0, false, 0, &way[0]);
    snprintf(text, sizeof text, "%s, %u passes and %u before it", drawn ? "drawn" : "not drawn", way[0].passes, passes);
    Check(before && drawn && (strcmp(fails, "halving") || way[0].passes == passes), "the first picture that fails", text);
  }
  static const struct { const char* name; enum Kind kind; int level; } cases[] = {
      {"with the residual, level 0", RESIDUAL, 0}, {"with the residual, level 3", RESIDUAL, 3},
      {"without, level 0", WITHOUT, 0},            {"without, level 3", WITHOUT, 3},
      {"HDR10", HDR10, 0}};
  for (size_t k = 0; k < sizeof cases / sizeof *cases; ++k)
  {
    if (getenv("HALVING_QUICK") && k != 2)
      continue;
    const enum Kind kind = cases[k].kind;
    const int level = cases[k].level;
    layer[0].frame.enhancement_layer = kind == RESIDUAL ? &layer[1].frame : NULL;
    double* whole = fails ? NULL
                          : Picture(argv[kind == RESIDUAL ? 2 : 3], kind == HDR10 ? p.bl : NULL,
                                    av_dovi_get_color((const AVDOVIMetadata*)p.meta), level == 3);
    for (size_t v = 0; v < sizeof VIEWS / sizeof *VIEWS; ++v)
    {
      const struct View* view = &VIEWS[v];
      double* want = NULL;
      if (whole)
      {
        want = Halve(whole, W, H, view->w == W);
        if (view->w != W && view->h != H)
        {
          double* both = Halve(want, W / 2, H, 1);
          free(want);
          want = both;
        }
      }
      snprintf(id, sizeof id, "%s, %s", view->name, cases[k].name);
      if (!Draw(r, &layer[0].frame, &p, kind, view, level, false, times, &way[0]) ||
          !Draw(r, &layer[0].frame, &p, kind, view, level, true, times, &way[1]))
      {
        snprintf(text, sizeof text, "not drawn: %s", dvbridge_render_not_drawn(r) ? dvbridge_render_not_drawn(r) : "-");
        Check(0, id, text);
        free(want);
        continue;
      }
      if (fails)
      {
        const int halving = !strcmp(fails, "halving");
        size_t differ = 0;
        for (size_t i = 0; i < (size_t)view->w * view->h; ++i)
          for (int c = 0; c < 3; ++c)
            differ += fabsf(way[0].px[i * 4 + c] - way[1].px[i * 4 + c]) * 1023 > (halving ? 0 : 3);
        snprintf(text, sizeof text, "drawn with %u passes and %u, %zu samples apart, said to be %d and %d", way[0].passes,
                 way[1].passes, differ, way[0].how, way[1].how);
        // (the two ways are not the same bytes: a few samples of the one before are codes away from what they are to be)
        Check(differ * 1000 <= (halving ? 0 : (size_t)view->w * view->h) &&
                  way[1].how == (halving ? DVBRIDGE_HALVING_NONE : DVBRIDGE_HALVING_IN_READER) &&
                  (halving ? way[1].passes == way[0].passes : way[1].passes < way[0].passes),
              id, text);
        continue;
      }
      const size_t pixels = (size_t)view->w * view->h;
      const struct Error before = Against(&way[0], want, pixels), now = Against(&way[1], want, pixels);
      snprintf(text, sizeof text,
               "in codes of 10 bits from double precision: as read, mean %.5f most %.3f over half a code %.4f %%; "
               "at its own size, mean %.5f most %.3f over %.4f %%",
               now.mean, now.most, now.over, before.mean, before.most, before.over);
      const int exact = kind != RESIDUAL || !level;
      Check(now.mean <= before.mean * 1.02 + 1e-5 && now.most <= before.most * 1.05 + 1e-3 &&
                (!exact || now.over <= before.over * 1.02 + 1e-3) &&
                (!exact || (now.most < 0.1 && now.mean < 0.001) || (level && view->w != W && view->h != H)),
            id, text);
      strcat(id, ", passes");
      snprintf(text, sizeof text, "%u as read, %u at its own size; %.1f ms and %.1f on this machine", way[1].passes,
               way[0].passes, way[1].ms, way[0].ms);
      Check(way[0].how == DVBRIDGE_HALVING_APART && way[1].how == DVBRIDGE_HALVING_IN_READER &&
                way[1].passes < way[0].passes, id, text);
      free(want);
    }
    free(whole);
  }

  // what is not half the size: the same bytes, and said to be none
  static const struct View others[] = {{"whole", W, H, W, H}, {"a third", W / 3, H / 3, W / 3, H / 3}, {"1920x1620", W / 2, H * 3 / 4, W, H}};
  for (size_t v = 0; v < sizeof others / sizeof *others; ++v)
  {
    const struct View* view = &others[v];
    const int halved = view->w == W / 2;
    const int ok = Draw(r, &layer[0].frame, &p, WITHOUT, view, 0, false, 0, &way[0]) &&
                   Draw(r, &layer[0].frame, &p, WITHOUT, view, 0, true, 0, &way[1]);
    size_t differ = 0;
    for (size_t i = 0; ok && i < (size_t)view->w * view->h * 4; ++i)
      differ += way[0].px[i] != way[1].px[i];
    snprintf(text, sizeof text, "%s, %zu values differ, %u passes and %u, said to be %d", ok ? "drawn" : "not drawn", differ,
             way[1].passes, way[0].passes, way[1].how);
    snprintf(id, sizeof id, "%s, without", view->name);
    if (fails)
      Check(ok, id, text);
    else if (halved)
      Check(ok && way[1].how == DVBRIDGE_HALVING_IN_READER && way[1].passes < way[0].passes, id, text);
    else
      Check(ok && !differ && way[1].how == DVBRIDGE_HALVING_NONE && way[1].passes == way[0].passes, id, text);
  }
  dvbridge_renderer_destroy(r);
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures != 0;
}
