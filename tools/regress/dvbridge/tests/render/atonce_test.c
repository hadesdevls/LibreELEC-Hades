// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): a picture for output as HDR10 or SDR made as the
// pixels of the window (dvbridge_render_hdr10_form()), kept in a texture and put into it (dvbridge_gl_copier_put()) or
// drawn into it at once (dvbridge_render_set_direct()), has the bytes of the one kept as values and copied
// (dvbridge_render_hdr10_store(), dvbridge_gl_copy_area()): Dolby Vision with its enhancement layer mapped to a display
// or as mastered, and HDR10; into 10 bits, 8 bits (dithered) and half floats, in full and in limited range, with a 3D
// LUT; whole, and at a place of its own with what is around it untouched. Then what goes with it: a picture put into
// another area of the frame (what it does not cover black, in the range of the window), one that is not put into a
// window of another kind, the textures let go after a picture drawn at once and not before, what the last picture was
// drawn with, and a picture asked for by name in the other form drawn, not taken. And the picture that HDR over the
// tunnel is drawn over, let go and made again.
// And a picture shown larger than it is at the first level of the step-down, mapped to the display before it is made
// larger: the picture of its own size, mapped, scaled here in double precision with the same filter; a part of it; the
// levels that the bridge says there are; and the usual order without the step-down.
// Usage: atonce_test <a picture of the stage data>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_gl_pack.h"
#include "dvbridge_lut.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "layers.h"
#include "upload.h"

#include "pack_sources.h"

static int g_failures;
static void Check(int ok, const char* name, const char* detail)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", name, detail);
  fflush(stdout);
  if (!ok)
    ++g_failures;
}

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

// the top left part of a plane
static struct fid_plane Part(const struct fid_plane* in, int w, int h)
{
  struct fid_plane out = *in;
  out.w = w;
  out.h = h;
  out.v = malloc((size_t)w * h * sizeof(*out.v));
  for (int y = 0; out.v && y < h; ++y)
    memcpy(out.v + (size_t)y * w, in->v + (size_t)y * in->w, (size_t)w * sizeof(*out.v));
  return out;
}

struct layers
{
  struct fid_gl_layer bl, el;
  struct dvbridge_gl_frame b, e;
};
static int Import(pl_gpu gpu, const struct fid_plane* bl, int blLoc, const struct fid_plane* el, int elLoc,
                  struct layers* l)
{
  memset(l, 0, sizeof(*l));
  if (!fid_upload(&l->bl, bl, blLoc, 1) || !fid_upload(&l->el, el, elLoc, 1))
    return 0;
  struct dvbridge_gl_plane bp[3] = {{l->bl.tex[0], bl[0].w, bl[0].h}, {l->bl.tex[1], bl[1].w, bl[1].h}, {0, 0, 0}};
  struct dvbridge_gl_plane ep[3] = {{l->el.tex[0], el[0].w, el[0].h}, {l->el.tex[1], el[1].w, el[1].h}, {0, 0, 0}};
  if (!dvbridge_gl_frame_import(&l->b, gpu, DVBRIDGE_P010, bl[0].w, bl[0].h, bp, (enum AVChromaLocation)blLoc) ||
      !dvbridge_gl_frame_import(&l->e, gpu, DVBRIDGE_P010, el[0].w, el[0].h, ep, (enum AVChromaLocation)elLoc))
    return 0;
  l->b.frame.enhancement_layer = &l->e.frame;
  return 1;
}

// a 3D LUT of two points a side whose black is a dark blue
static struct dvbridge_lut* Lut(void)
{
  char text[512], why[200] = "";
  int n = snprintf(text, sizeof text, "LUT_3D_SIZE 2\n");
  for (int i = 0; i < 8; ++i)
    n += snprintf(text + n, sizeof text - (size_t)n, "%.2f %.2f %.2f\n", 0.02 + 0.9 * (i & 1), 0.03 + 0.9 * (i >> 1 & 1),
                  0.08 + 0.9 * (i >> 2));
  const struct dvbridge_lut_range full = {0.0f, 255.0f};
  struct dvbridge_lut* lut = dvbridge_lut_parse(text, (size_t)n, "atonce.cube", full, why, sizeof why);
  if (!lut)
    printf("the LUT was not read: %s\n", why);
  return lut;
}

// a window: a framebuffer of that size and format, as the bridge draws into it and as it is read back
struct window
{
  GLuint tex, fbo;
  pl_tex pl;
  int w, h, bytes;
  GLenum format;
};
static int Window(pl_gpu gpu, struct window* t, int w, int h, GLenum format)
{
  memset(t, 0, sizeof *t);
  t->w = w;
  t->h = h;
  t->format = format;
  t->bytes = format == GL_RGBA16F ? 16 : 4;
  glGenTextures(1, &t->tex);
  glBindTexture(GL_TEXTURE_2D, t->tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, &t->fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  // (as Kodi has it: a framebuffer, not its texture)
  t->pl = pl_opengl_wrap(gpu, pl_opengl_wrap_params(.framebuffer = t->fbo, .width = w, .height = h));
  return t->pl != NULL;
}
static void WindowGone(pl_gpu gpu, struct window* t)
{
  pl_tex_destroy(gpu, &t->pl);
  glDeleteFramebuffers(1, &t->fbo);
  glDeleteTextures(1, &t->tex);
}
// what the frame has before the picture: no black
static void Fill(const struct window* t)
{
  const GLfloat other[4] = {0.5f, 0.25f, 0.75f, 1.0f};
  glDisable(GL_SCISSOR_TEST);
  glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
  glClearBufferfv(GL_COLOR, 0, other);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
static uint8_t* Read(const struct window* t)
{
  uint8_t* p = malloc((size_t)t->w * t->h * t->bytes);
  while (glGetError() != GL_NO_ERROR)
    ;
  glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, t->w, t->h, GL_RGBA,
               t->format == GL_RGBA16F  ? GL_FLOAT
               : t->format == GL_RGBA8 ? GL_UNSIGNED_BYTE
                                       : GL_UNSIGNED_INT_2_10_10_10_REV,
               p);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (p && glGetError() == GL_NO_ERROR)
    return p;
  free(p);
  return NULL;
}
static size_t Unlike(const struct window* t, const uint8_t* a, const uint8_t* b)
{
  size_t n = 0;
  if (!a || !b)
    return (size_t)-1;
  for (size_t i = 0; i < (size_t)t->w * t->h; ++i)
    n += memcmp(a + i * t->bytes, b + i * t->bytes, t->bytes) != 0;
  return n;
}

struct picture
{
  const struct pl_frame* frame;
  const struct fid_picture* meta; // (NULL: HDR10)
  int w, h;
};
// the base layer as HDR10, which has no metadata of Dolby Vision nor an enhancement layer
static struct picture Hdr10(struct picture p)
{
  static struct pl_frame frame;
  frame = *p.frame;
  frame.enhancement_layer = NULL;
  return (struct picture){&frame, NULL, p.w, p.h};
}
static const struct dvbridge_plain HDR10 = {.max_luma = 1000.0f, .min_luma = 0.005f, .max_cll = 900.0f, .max_fall = 200.0f};
static bool Draw(struct dvbridge_renderer* r, const struct picture* p, struct dvbridge_view view, int w, int h)
{
  if (!p->meta)
    return dvbridge_render_plain(r, p->frame, &HDR10, view, w, h);
  const double pts = p->meta->bl_pts / 1000.0;
  return dvbridge_render_hdr10(r, p->frame, p->meta->meta, p->meta->meta_size, pts, pts, view, w, h);
}
static GLuint TextureOf(pl_gpu gpu, struct dvbridge_renderer* r)
{
  const pl_tex t = dvbridge_render_hdr10_last(r);
  return t ? pl_opengl_unwrap(gpu, t, NULL, NULL, NULL) : 0;
}
static struct dvbridge_gl_rect Place(struct dvbridge_view v)
{
  return (struct dvbridge_gl_rect){v.dst_x, v.dst_y, v.dst_width, v.dst_height};
}

struct way
{
  const char* name;
  GLenum format;
  int limited, bits; // (the bits of the codes that a window of half floats becomes)
  int target; // 0: as mastered; 1: a display of 400 cd/m2; 2: SDR
  int lut;
  int placed, step; // 0: the whole window; 1: 3840x2160 of 4096x2304, at (128, 71); 2: at its size, at (65, 37)
};

static void Ways(pl_gpu gpu, pl_log log, struct dvbridge_gl_copier* copier, const struct picture* whole,
                 const struct picture* part, struct dvbridge_lut* lut)
{
  static const struct way ways[] = {
      {"ten-bits", GL_RGB10_A2, 0, 10, 1, 0, 0},      {"ten-bits-limited", GL_RGB10_A2, 1, 10, 1, 0, 0},
      {"eight-bits", GL_RGBA8, 0, 8, 2, 0, 0},        {"eight-bits-limited-lut", GL_RGBA8, 1, 8, 2, 1, 0},
      {"half-floats", GL_RGBA16F, 0, 12, 1, 0, 0},    {"half-floats-limited", GL_RGBA16F, 1, 12, 1, 1, 0},
      {"twice-as-mastered", GL_RGB10_A2, 0, 10, 0, 0, 1}, {"twice-eight-bits", GL_RGBA8, 0, 8, 2, 0, 1},
      {"at-its-size", GL_RGB10_A2, 1, 10, 1, 0, 2},   {"hdr10-twice", GL_RGB10_A2, 0, 10, 1, 0, 1},
      {"mapped-first-lut", GL_RGB10_A2, 0, 10, 1, 1, 1, 1},
  };
  for (size_t i = 0; i < sizeof ways / sizeof *ways; ++i)
  {
    const struct way* y = &ways[i];
    struct picture p = y->placed ? *part : *whole;
    if (!strncmp(y->name, "hdr10-", 6))
      p = Hdr10(p);
    const int w = y->placed == 1 ? 4096 : y->placed ? 2048 : p.w, h = y->placed == 1 ? 2304 : y->placed ? 1200 : p.h;
    const int k = y->placed == 1 ? 2 : 1;
    const struct dvbridge_view view = {0, 0, (float)p.w, (float)p.h, y->placed == 1 ? 128 : y->placed ? 65 : 0,
                                       y->placed == 1 ? 71 : y->placed ? 37 : 0, p.w * k, p.h * k};
    const struct dvbridge_gl_rect place = Place(view);
    struct window win;
    struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(gpu, log);
    char name[64], text[200];
    struct dvbridge_hdr10_mapping m;
    memset(&m, 0, sizeof m);
    m.enabled = true;
    m.target = DVBRIDGE_HDR10_TARGET_HDR10;
    m.peak = 400.0f;
    m.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
    m.curve = DVBRIDGE_HDR10_CURVE_BT2390;
    if (y->target == 2)
      m = dvbridge_sdr_mapping_custom(100.0f, 2.4f, NULL);
    struct dvbridge_gl_copy_form form = {0};
    dvbridge_gl_copier_code_bits(copier, y->bits);
    bool ok = Window(gpu, &win, w, h, y->format) && r && dvbridge_render_hdr10_mapping(r, y->target ? &m : NULL);
    const int levels = ok ? dvbridge_gl_copy_levels(win.fbo) : -1;
    if (ok && y->lut)
      dvbridge_render_set_lut(r, lut);
    if (r)
      dvbridge_render_set_step(r, y->step);
    // kept as values (or codes) and copied
    if (ok)
      dvbridge_render_hdr10_store(r, levels, y->limited);
    Fill(&win);
    ok = ok && Draw(r, &p, view, w, h) &&
         dvbridge_gl_copy_area(copier, TextureOf(gpu, r), win.fbo, w, h, &place, &place, true, y->limited);
    uint8_t* want = ok ? Read(&win) : NULL;
    // kept as the pixels of the window and put there
    ok = ok && dvbridge_gl_copier_form(copier, levels, y->limited, &form) && dvbridge_render_hdr10_form(r, &form, true) &&
         !dvbridge_render_hdr10_last(r);
    Fill(&win);
    const bool put = ok && Draw(r, &p, view, w, h) &&
                     dvbridge_gl_copier_put(copier, TextureOf(gpu, r), win.fbo, w, h, &place, &place, true, &form);
    uint8_t* got = put ? Read(&win) : NULL;
    size_t n = Unlike(&win, want, got);
    snprintf(name, sizeof name, "%s-put", y->name);
    snprintf(text, sizeof text, "%zd pixels of %dx%d not as copied", (ssize_t)n, w, h);
    Check(!n, name, text);
    free(got);
    const bool kept = ok && !dvbridge_render_hdr10_release(r) && dvbridge_render_hdr10_last(r);
    // drawn at once into it
    Fill(&win);
    if (ok)
      dvbridge_render_set_direct(r, win.pl);
    const bool drawn = ok && Draw(r, &p, view, w, h) && dvbridge_render_direct_drawn(r);
    got = drawn ? Read(&win) : NULL;
    n = Unlike(&win, want, got);
    snprintf(name, sizeof name, "%s-at-once", y->name);
    snprintf(text, sizeof text, "%zd pixels of %dx%d not as copied%s%s", (ssize_t)n, w, h, drawn ? "" : ": ",
             drawn || !r || !dvbridge_render_not_drawn(r) ? "" : dvbridge_render_not_drawn(r));
    Check(!n, name, text);
    free(got);
    free(want);
    if (i == 0)
    {
      const struct dvbridge_picture_info* info = r ? dvbridge_render_picture_info(r) : NULL;
      const bool none = drawn && !dvbridge_render_hdr10_last(r) && !dvbridge_render_hdr10_texture(r);
      const size_t bytes = drawn ? dvbridge_render_hdr10_release(r) : 0;
      snprintf(text, sizeof text, "let go while a picture is in them: %s; after one drawn at once %zu bytes, then %zu",
               kept ? "no" : "yes", bytes, drawn ? dvbridge_render_hdr10_release(r) : 1);
      Check(kept && none && bytes >= (size_t)w * h * 4 && !dvbridge_render_hdr10_release(r), "textures", text);
      Check(info && info->view.dst_width == view.dst_width && info->curve == m.curve, "picture-info",
            "what the picture drawn at once was drawn with");
    }
    if (r)
      dvbridge_render_set_lut(r, NULL);
    dvbridge_renderer_destroy(r);
    WindowGone(gpu, &win);
  }
}

// the values that the last picture was drawn as
static float* Values(pl_gpu gpu, struct dvbridge_renderer* r, int w, int h)
{
  float* v = malloc((size_t)w * h * 16);
  GLuint fbo;
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, TextureOf(gpu, r), 0);
  while (glGetError() != GL_NO_ERROR)
    ;
  glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, v);
  const bool ok = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
  if (ok)
    return v;
  free(v);
  return NULL;
}

// a picture of w by h made twice as large by Lanczos with three lobes, centred, in double precision, within [0, top]
static double Sinc(double x)
{
  return x == 0 ? 1 : sin(M_PI * x) / (M_PI * x);
}
static float* Twice(const float* in, int w, int h, double top)
{
  double k[2][7];
  for (int p = 0; p < 2; ++p)
  {
    double sum = 0;
    for (int i = 0; i < 7; ++i)
    {
      const double x = i - 3 - (p ? 0.25 : -0.25);
      sum += k[p][i] = fabs(x) < 3 ? Sinc(x) * Sinc(x / 3) : 0;
    }
    for (int i = 0; i < 7; ++i)
      k[p][i] /= sum;
  }
  double* rows = malloc((size_t)w * h * 2 * 3 * sizeof(double));
  float* out = malloc((size_t)w * h * 4 * 4 * sizeof(float));
  for (int y = 0; rows && out && y < 2 * h; ++y)
    for (int x = 0; x < w * 3; ++x)
    {
      double v = 0;
      for (int i = 0; i < 7; ++i)
      {
        const int at = y / 2 + i - 3;
        v += k[y & 1][i] * in[((size_t)(at < 0 ? 0 : at >= h ? h - 1 : at) * w + x / 3) * 4 + x % 3];
      }
      rows[(size_t)y * w * 3 + x] = v;
    }
  for (int y = 0; rows && out && y < 2 * h; ++y)
    for (int x = 0; x < 2 * w; ++x)
      for (int c = 0; c < 3; ++c)
      {
        double v = 0;
        for (int i = 0; i < 7; ++i)
        {
          const int at = x / 2 + i - 3;
          v += k[x & 1][i] * rows[((size_t)y * w + (at < 0 ? 0 : at >= w ? w - 1 : at)) * 3 + c];
        }
        out[((size_t)y * w * 2 + x) * 4 + c] = (float)(v < 0 ? 0 : v > top ? top : v);
      }
  free(rows);
  return out;
}

// the most that w by h values of a at (x, y) differ from those of b, in codes of 10 bits
static double Apart(const float* a, int aw, int x, int y, const float* b, int bw, int w, int h)
{
  double most = a && b ? 0 : INFINITY;
  for (int j = 0; a && b && j < h; ++j)
    for (int i = 0; i < w; ++i)
      for (int c = 0; c < 3; ++c)
        most = fmax(most, 1023 * fabs(a[((size_t)(y + j) * aw + x + i) * 4 + c] - b[((size_t)j * bw + i) * 4 + c]));
  return most;
}

// a picture shown twice as large as it is, mapped before that where the step-down lowers its fidelity
static void Larger(pl_gpu gpu, pl_log log, const struct picture* p)
{
  const int w = p->w, h = p->h;
  const struct dvbridge_view own = {0, 0, (float)w, (float)h, 0, 0, w, h}, twice = {0, 0, (float)w, (float)h, 0, 0, 2 * w, 2 * h},
                             part = {240, 120, 1680, 960, 0, 0, 2880, 1680};
  for (int sdr = 0; sdr < 2; ++sdr)
  {
    struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(gpu, log);
    struct dvbridge_hdr10_mapping m = {.enabled = true, .target = DVBRIDGE_HDR10_TARGET_HDR10, .peak = 400.0f,
                                       .gamut = DVBRIDGE_HDR10_GAMUT_P3_D65, .curve = DVBRIDGE_HDR10_CURVE_BT2390};
    if (sdr)
      m = dvbridge_sdr_mapping_custom(100.0f, 2.4f, NULL);
    bool ok = r && dvbridge_render_hdr10_mapping(r, &m) && Draw(r, p, twice, 2 * w, 2 * h);
    const unsigned ladder = ok ? dvbridge_render_step_levels(r, false) : 0;
    float* usual = ok ? Values(gpu, r, 2 * w, 2 * h) : NULL;
    dvbridge_render_set_step(r, 1);
    ok = ok && Draw(r, p, own, w, h);
    const unsigned flat = ok ? dvbridge_render_step_levels(r, false) : 0;
    float* small = ok ? Values(gpu, r, w, h) : NULL;
    ok = ok && Draw(r, p, twice, 2 * w, 2 * h);
    float* got = ok ? Values(gpu, r, 2 * w, 2 * h) : NULL;
    ok = ok && Draw(r, p, part, part.dst_width, part.dst_height);
    float* cut = ok ? Values(gpu, r, part.dst_width, part.dst_height) : NULL;
    float* want = small ? Twice(small, w, h, sdr ? 1.0 : pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, 400.0f)) : NULL;
    const double filter = Apart(got, 2 * w, 0, 0, want, 2 * w, 2 * w, 2 * h),
                 before = Apart(usual, 2 * w, 0, 0, want, 2 * w, 2 * w, 2 * h),
                 // (but for its edges, which the filter does not read beyond, as in the usual order)
                 piece = cut ? Apart(got, 2 * w, 480 + 8, 240 + 8, cut + (size_t)(8 * part.dst_width + 8) * 4, part.dst_width,
                                     part.dst_width - 16, part.dst_height - 16)
                             : INFINITY;
    char name[64], text[160];
    snprintf(name, sizeof name, "larger-%s-filter", sdr ? "sdr" : "hdr10");
    snprintf(text, sizeof text, "mapped and then made larger: within %.4f of a code of the same in double precision", filter);
    Check(filter < 0.02, name, text);
    snprintf(name, sizeof name, "larger-%s-usual", sdr ? "sdr" : "hdr10");
    snprintf(text, sizeof text, "made larger and then mapped without the step-down: %.1f codes from it", before);
    Check(before > 20 && isfinite(before), name, text);
    snprintf(name, sizeof name, "larger-%s-part", sdr ? "sdr" : "hdr10");
    snprintf(text, sizeof text, "a part of the picture: within %.4f of a code of the same part of the whole", piece);
    Check(piece < 0.02, name, text);
    snprintf(name, sizeof name, "larger-%s-ladder", sdr ? "sdr" : "hdr10");
    snprintf(text, sizeof text, "levels %#x made larger, %#x at its size", ladder, flat);
    Check(ladder == 0xb && flat == 0x9, name, text);
    free(usual);
    free(small);
    free(got);
    free(cut);
    free(want);
    dvbridge_renderer_destroy(r);
  }
}

// a picture kept as the pixels of the window, shown again in a frame whose place for the video is another one
static void Moved(pl_gpu gpu, pl_log log, struct dvbridge_gl_copier* copier, const struct picture* part)
{
  const int w = 2048, h = 1200;
  const struct dvbridge_view view = {0, 0, (float)part->w, (float)part->h, 65, 37, part->w, part->h};
  const struct dvbridge_gl_rect place = Place(view), area = {21, 90, 1601, 1101};
  struct window win, eight;
  struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(gpu, log);
  struct dvbridge_gl_copy_form form = {0};
  dvbridge_gl_copier_code_bits(copier, 10);
  bool ok = r && Window(gpu, &win, w, h, GL_RGB10_A2) && Window(gpu, &eight, w, h, GL_RGBA8);
  dvbridge_render_hdr10_store(r, 1023, true);
  Fill(&win);
  // (as copied at its place first: what a frame that showed it had in the area stays only where the area is not)
  ok = ok && Draw(r, part, view, w, h) &&
       dvbridge_gl_copy_area(copier, TextureOf(gpu, r), win.fbo, w, h, &place, &area, true, true);
  uint8_t* want = ok ? Read(&win) : NULL;
  ok = ok && dvbridge_gl_copier_form(copier, 1023, true, &form) && dvbridge_render_hdr10_form(r, &form, true) &&
       Draw(r, part, view, w, h);
  Fill(&win);
  ok = ok && dvbridge_gl_copier_put(copier, TextureOf(gpu, r), win.fbo, w, h, &place, &area, true, &form);
  uint8_t* got = ok ? Read(&win) : NULL;
  const size_t n = Unlike(&win, want, got);
  char text[160];
  snprintf(text, sizeof text, "%zd pixels not as copied into the same area, with black around the picture", (ssize_t)n);
  Check(!n, "another-area", text);
  Check(ok && !dvbridge_gl_copier_put(copier, TextureOf(gpu, r), eight.fbo, w, h, &place, &area, true, &form),
        "another-window", "a picture of 10 bits is not put into a window of 8");
  free(want);
  free(got);
  // named, in one form and in the other of the same texture format: drawn again, its rows the other way
  dvbridge_render_hdr10_form(r, NULL, false);
  dvbridge_render_hdr10_store(r, 1023, false);
  dvbridge_render_set_picture(r, 7);
  Fill(&win);
  ok = ok && Draw(r, part, view, w, h) &&
       dvbridge_gl_copy_area(copier, TextureOf(gpu, r), win.fbo, w, h, &place, &place, true, false);
  want = ok ? Read(&win) : NULL;
  ok = ok && dvbridge_gl_copier_form(copier, 1023, false, &form) && dvbridge_render_hdr10_form(r, &form, true);
  dvbridge_render_set_picture(r, 7);
  Fill(&win);
  const bool taken = !(ok && Draw(r, part, view, w, h)) || dvbridge_render_reused(r);
  ok = ok && dvbridge_gl_copier_put(copier, TextureOf(gpu, r), win.fbo, w, h, &place, &place, true, &form);
  got = ok ? Read(&win) : NULL;
  dvbridge_render_set_picture(r, 7);
  const bool again = ok && Draw(r, part, view, w, h) && dvbridge_render_reused(r);
  // (and of the same window in the other range)
  ok = ok && dvbridge_gl_copier_form(copier, 1023, true, &form) && dvbridge_render_hdr10_form(r, &form, true);
  dvbridge_render_set_picture(r, 7);
  const bool range = !(ok && Draw(r, part, view, w, h)) || dvbridge_render_reused(r);
  snprintf(text, sizeof text, "%s in the other form, %s in its own, %s in the other range", taken ? "taken" : "drawn",
           again ? "taken" : "drawn", range ? "taken" : "drawn");
  Check(!taken && again && !range && !Unlike(&win, want, got), "named", text);
  free(want);
  free(got);
  dvbridge_renderer_destroy(r);
  WindowGone(gpu, &win);
  WindowGone(gpu, &eight);
}

// The picture that is drawn over in HDR over the tunnel (HDR10 as it is), let go after one that was packed as it was drawn
// and made again: the same bytes; and not while the frame of now is in it. And no picture of the tunnel is drawn at once
// as those of a window are: it has a way of its own (dvbridge_render_plain_packed(), stage tunnelpack)
static void LetGo(pl_gpu gpu, pl_log log, const struct picture* whole)
{
  struct dvbridge_gl_packer* packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  struct dvbridge_renderer* r = dvbridge_renderer_create(gpu, log);
  struct window win;
  const bool ready = r && packer && Window(gpu, &win, 3840, 2160, GL_RGBA8) && dvbridge_render_set_tunnel(r, true);
  const struct picture p = Hdr10(*whole);
  const struct dvbridge_view view = {0, 0, (float)p.w, (float)p.h, 0, 0, p.w, p.h};
  uint8_t* seen[2] = {NULL, NULL};
  size_t held = 1, gone = 0;
  for (int i = 0; i < 2; ++i)
  {
    dvbridge_render_set_picture(r, 9);
    bool ok = ready && Draw(r, &p, view, 3840, 2160);
    held = i && !held ? 0 : dvbridge_render_let_go(r, true);
    Fill(&win);
    ok = ok && dvbridge_render_pack(r, packer, win.fbo, 3840, 2160, true, DVBRIDGE_COVER_NONE);
    seen[i] = ok ? Read(&win) : NULL;
    if (!i && dvbridge_render_plain_packed(r, p.frame, &HDR10, view, win.pl, true))
      gone = dvbridge_render_let_go(r, true);
  }
  char text[160];
  snprintf(text, sizeof text, "%zu bytes let go while the frame is in it, %zu after one drawn at once, %zd pixels not the same after it",
           held, gone, (ssize_t)Unlike(&win, seen[0], seen[1]));
  Check(!held && gone >= (size_t)3840 * 2160 * 16 && !Unlike(&win, seen[0], seen[1]), "let-go", text);
  free(seen[0]);
  free(seen[1]);
  dvbridge_render_set_direct(r, win.pl);
  Check(ready && !Draw(r, &p, view, 3840, 2160) && Draw(r, &p, view, 3840, 2160), "tunnel",
        "refused, and drawn as it was after it");
  dvbridge_renderer_destroy(r);
  dvbridge_gl_packer_destroy(packer);
  WindowGone(gpu, &win);
}

int main(int argc, char** argv)
{
  if (argc != 2)
    return 2;
  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, nc = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLConfig cfg = NULL;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8,
                      EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &nc) || !nc)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  struct
  {
    pl_log log;
  } g = {0};
  g.log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(g.log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                          .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;
  // the run is with lib/unwritten.c: a texture that nothing wrote holds no number
  {
    GLuint t, f;
    float v[4] = {0};
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, 1920, 1080);
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    glReadPixels(900, 500, 1, 1, GL_RGBA, GL_FLOAT, v);
    Check(isnan(v[0]) && isnan(v[3]), "unwritten", "what a texture leaves unwritten is no number in this run");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &f);
    glDeleteTextures(1, &t);
  }
  struct dvbridge_gl_copier* copier = dvbridge_gl_copier_create();
  struct dvbridge_lut* lut = Lut();
  struct fid_picture p;
  struct layers whole, part;
  struct fid_plane bl[3], el[3];
  if (!copier || !lut || !fid_load(argv[1], &p))
    return 1;
  for (int c = 0; c < 3; ++c)
  {
    bl[c] = Part(&p.bl[c], p.bl[c].w / 2, p.bl[c].h / 2);
    el[c] = Part(&p.el[c], p.el[c].w / 2, p.el[c].h / 2);
  }
  if (!Import(gl->gpu, p.bl, p.bl_loc, p.el, p.el_loc, &whole) || !Import(gl->gpu, bl, p.bl_loc, el, p.el_loc, &part))
    return 1;
  const struct picture all = {&whole.b.frame, &p, p.bl[0].w, p.bl[0].h}, some = {&part.b.frame, &p, bl[0].w, bl[0].h};
  Ways(gl->gpu, g.log, copier, &all, &some, lut);
  Moved(gl->gpu, g.log, copier, &some);
  Larger(gl->gpu, g.log, &some);
  LetGo(gl->gpu, g.log, &all);
  dvbridge_gl_copier_destroy(copier);
  dvbridge_lut_free(&lut);
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures != 0;
}

