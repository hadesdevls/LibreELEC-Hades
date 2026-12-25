// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into Kodi or into an image): what a video has above its white and
// below its black (the codes of 10 bits over 940 and under 64), drawn with an upscaler for an output of limited range, as
// Kodi draws it: dvbridge_render_plain() with dvbridge_render_set_headroom(), then the copy into the framebuffer. In
// limited range those codes have a place in the signal, and it is the display that shows or cuts them; Kodi's own shaders
// have always sent them.
// - grey: patches of the codes 4 to 1019 come out as the codes they went in as, in a framebuffer of 10 bits, of 8 bits and
//   of floats, at twice the size (nothing left to scale), at 3 and 1.5 times (scaled after the upscaler) and smaller;
// - colour: patches whose red, green or blue is outside the range, as the matrix of BT.709 gives them;
// - DVD: SDR of BT.601 primaries, taken into BT.709: its greys the same;
// - with a 3D LUT (one that darkens), the LUT has the range it is made for, and what is outside goes on beside it;
// - sharpened: flat patches as they are;
// - the same bytes as without the headroom, wherever the picture is within the range, at every size;
// - in full range there is no place for them: the bytes of a picture with and without the headroom are the same;
// - HLG goes out as SDR does; HDR10 as before (its white is 10000 cd/m2: nothing is above it), and so does a picture that
//   is mapped to a display.
// Prints "ok:"/"FAIL:" lines and "PASSED: 0 failed" or "FAILED: <n> failed". Usage: headroom_test <upscalers dir>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <libplacebo/opengl.h>
#include <libplacebo/renderer.h>
#include <libplacebo/utils/upload.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_pack.h"
#include "dvbridge_lut.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "dvbridge_upscale.h"

#ifndef DVBRIDGE_RENDER_HEADROOM
// (a tree without it: what it does today is measured)
static void dvbridge_render_set_headroom(struct dvbridge_renderer* r, bool on) { (void)r, (void)on; }
static void dvbridge_gl_copier_headroom(struct dvbridge_gl_copier* c, bool on) { (void)c, (void)on; }
#endif

static int g_failures;
static void Check(int ok, const char* id, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
static void Check(int ok, const char* id, const char* fmt, ...)
{
  char text[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof text, fmt, ap);
  va_end(ap);
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, text);
  g_failures += !ok;
}

#define PATCH 24
#define COLS 6
#define ROWS 4
enum { W = PATCH * COLS, H = PATCH * ROWS };

struct picture
{
  pl_tex tex[3];
  struct pl_frame frame;
  int code[ROWS * COLS][3];
};

static bool Plane(pl_gpu gpu, struct picture* p, int i, int w, int h, const uint16_t* px)
{
  static const int channel[] = {PL_CHANNEL_Y, PL_CHANNEL_CB, PL_CHANNEL_CR};
  return pl_upload_plane(gpu, &p->frame.planes[i], &p->tex[i],
                         &(struct pl_plane_data){.type = PL_FMT_UNORM, .width = w, .height = h, .component_size = {16},
                                                 .component_map = {channel[i]}, .pixel_stride = 2, .pixels = px});
}

static bool Make(pl_gpu gpu, struct picture* p, const int code[ROWS * COLS][3])
{
  static uint16_t y[W * H], c[2][W * H / 4];
  memcpy(p->code, code, sizeof p->code);
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i)
    {
      const int* k = code[j / PATCH * COLS + i / PATCH];
      y[j * W + i] = (uint16_t)k[0];
      c[0][j / 2 * (W / 2) + i / 2] = (uint16_t)k[1];
      c[1][j / 2 * (W / 2) + i / 2] = (uint16_t)k[2];
    }
  p->frame = (struct pl_frame){.num_planes = 3,
                               .repr = {.sys = PL_COLOR_SYSTEM_BT_709, .levels = PL_COLOR_LEVELS_LIMITED,
                                        .bits = {.sample_depth = 16, .color_depth = 10}},
                               .color = pl_color_space_bt709,
                               .crop = {0, 0, W, H}};
  const bool ok = Plane(gpu, p, 0, W, H, y) && Plane(gpu, p, 1, W / 2, H / 2, c[0]) && Plane(gpu, p, 2, W / 2, H / 2, c[1]);
  pl_frame_set_chroma_location(&p->frame, PL_CHROMA_LEFT);
  return ok;
}

// ----------------------------------------------------------------------------------------------- drawn and copied
enum { F10, F8, F16 };
struct shot
{
  bool ok;
  int w, h;
  float* px; // codes of 10 bits (of 8 bits times 4 for F8), 3 for each pixel, from the top
};

struct bench
{
  pl_gpu gpu;
  struct dvbridge_renderer* r;
  struct dvbridge_gl_copier* copier;
};

static struct shot Take(struct bench* b, const struct picture* p, const struct dvbridge_plain* plain, int num, int den,
                        int form, bool limited, bool headroom, float sharp)
{
  struct shot s = {.w = W * num / den, .h = H * num / den};
  const int out_w = s.w + 16, out_h = s.h + 8; // (not the whole output: its place is moved)
  GLuint tex = 0, fbo = 0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, form == F10 ? GL_RGB10_A2 : form == F8 ? GL_RGBA8 : GL_RGBA16F, out_w, out_h);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  const struct dvbridge_view view = {0, 0, W, H, 8, 4, s.w, s.h};
  const struct dvbridge_gl_rect at = {8, 4, s.w, s.h};
  static const float luma[] = {0.2126f, 0.7152f, 0.0722f};
  dvbridge_render_set_headroom(b->r, headroom && limited);
  dvbridge_gl_copier_headroom(b->copier, headroom);
  dvbridge_gl_copier_code_bits(b->copier, 10);
  dvbridge_gl_copier_sharpen(b->copier, sharp, luma);
  dvbridge_render_hdr10_store(b->r, dvbridge_gl_copy_levels(fbo), limited);
  s.ok = dvbridge_render_plain(b->r, &p->frame, plain, view, out_w, out_h);
  const pl_tex last = s.ok ? dvbridge_render_hdr10_last(b->r) : NULL;
  s.ok = last && dvbridge_gl_copy(b->copier, pl_opengl_unwrap(b->gpu, last, NULL, NULL, NULL), fbo, out_w, out_h, at.x,
                                  at.y, at.width, at.height, false, limited);
  dvbridge_gl_copier_sharpen(b->copier, 0.0f, NULL);
  float* all = malloc((size_t)out_w * out_h * 4 * sizeof(float));
  uint32_t* raw = malloc((size_t)out_w * out_h * 4);
  s.px = calloc((size_t)s.w * s.h * 3, sizeof(float));
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  if (form == F16)
    glReadPixels(0, 0, out_w, out_h, GL_RGBA, GL_FLOAT, all);
  else
    glReadPixels(0, 0, out_w, out_h, GL_RGBA, form == F10 ? GL_UNSIGNED_INT_2_10_10_10_REV : GL_UNSIGNED_BYTE, raw);
  s.ok = s.ok && !glGetError();
  for (int y = 0; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x)
      for (int k = 0; k < 3; ++k)
      {
        const size_t i = (size_t)(y + at.y) * out_w + x + at.x;
        s.px[(y * s.w + x) * 3 + k] = form == F16   ? all[i * 4 + k] * 1023.0f
                                      : form == F10 ? (float)(raw[i] >> (10 * k) & 1023)
                                                    : 4.0f * (raw[i] >> (8 * k) & 255);
      }
  free(all);
  free(raw);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
  return s;
}

// the middle of each patch
static void Middle(const struct shot* s, int patch, double out[3])
{
  const int x = (int)((patch % COLS + 0.5) * s->w / COLS), y = (int)((patch / COLS + 0.5) * s->h / ROWS);
  for (int k = 0; k < 3; ++k)
    out[k] = s->px[(y * s->w + x) * 3 + k];
}

// what the matrix of BT.709 gives, in the codes of limited range; a framebuffer has 0 to 1023
static void Wanted(const int c[3], double out[3])
{
  const double y = (c[0] - 64) / 876.0, cb = (c[1] - 512) / 896.0, cr = (c[2] - 512) / 896.0;
  const double kr = 0.2126, kb = 0.0722, kg = 1 - kr - kb;
  const double v[3] = {y + 2 * (1 - kr) * cr, y - (2 * kb * (1 - kb) * cb + 2 * kr * (1 - kr) * cr) / kg, y + 2 * (1 - kb) * cb};
  for (int k = 0; k < 3; ++k)
  {
    const double e = v[k] * 876 + 64;
    out[k] = e < 0 ? 0 : e > 1023 ? 1023 : e;
  }
}

static double Worst(const struct shot* s, const struct picture* p, char* where, size_t size)
{
  double worst = 0;
  snprintf(where, size, "nowhere");
  for (int i = 0; i < ROWS * COLS; ++i)
  {
    double got[3], want[3];
    Middle(s, i, got);
    Wanted(p->code[i], want);
    for (int k = 0; k < 3; ++k)
      if (fabs(got[k] - want[k]) > worst)
      {
        worst = fabs(got[k] - want[k]);
        snprintf(where, size, "Y'CbCr %d %d %d, %c: %.1f, and it is %.1f", p->code[i][0], p->code[i][1], p->code[i][2],
                 "RGB"[k], got[k], want[k]);
      }
  }
  return s->ok ? worst : INFINITY;
}

static size_t Differ(const struct shot* a, const struct shot* b)
{
  size_t n = 0;
  if (!a->ok || !b->ok || a->w != b->w || a->h != b->h)
    return (size_t)-1;
  for (size_t i = 0; i < (size_t)a->w * a->h * 3; ++i)
    n += a->px[i] != b->px[i];
  return n;
}

static const char DARK[] = "LUT_3D_SIZE 2\n0 0 0\n0.8 0 0\n0 0.8 0\n0.8 0.8 0\n0 0 0.8\n0.8 0 0.8\n0 0.8 0.8\n0.8 0.8 0.8\n";

int main(int argc, char** argv)
{
  if (argc != 2)
    return 2;
  setvbuf(stdout, NULL, _IONBF, 0);
  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, nc = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLConfig cfg = NULL;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &nc) || !nc)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = pl_log_color, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t(*)(const char*))eglGetProcAddress,
                                                        .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;
  struct bench b = {gl->gpu, dvbridge_renderer_create_hdr10(gl->gpu, log), dvbridge_gl_copier_create()};

  static const int GREY[ROWS * COLS] = {4,   16,  32,  48,  60,  64,  68,  100, 200, 300, 502, 600,
                                        700, 800, 900, 936, 940, 944, 952, 960, 976, 992, 1008, 1019};
  int grey[ROWS * COLS][3], inside[ROWS * COLS][3];
  for (int i = 0; i < ROWS * COLS; ++i)
  {
    grey[i][0] = GREY[i];
    grey[i][1] = grey[i][2] = inside[i][1] = inside[i][2] = 512;
    inside[i][0] = 104 + i * 34;
  }
  // (a chroma that keeps each of the three within its range: small)
  for (int i = 0; i < ROWS * COLS; ++i)
    inside[i][1 + i % 2] += i % 3 * 12 - 12;
  static const int COLOUR[ROWS * COLS][3] = {
      {960, 512, 540}, {960, 540, 512}, {980, 490, 520}, {1000, 512, 500}, {940, 512, 560}, {940, 560, 512},
      {900, 512, 580}, {900, 580, 512}, {930, 480, 530}, {70, 512, 540},   {70, 540, 512},  {60, 500, 520},
      {40, 512, 500},  {90, 560, 512},  {90, 512, 560},  {64, 520, 505},   {500, 512, 512}, {500, 700, 400},
      {300, 420, 620}, {700, 440, 600}, {250, 512, 940}, {180, 960, 440},  {850, 100, 540}, {620, 160, 130}};
  struct picture gr = {0}, co = {0}, in = {0};
  const bool made = b.r && b.copier && Make(b.gpu, &gr, grey) && Make(b.gpu, &co, COLOUR) && Make(b.gpu, &in, inside);
  Check(made, "made", "the renderer, the copier and three pictures of %dx%d", W, H);
  struct dvbridge_upscaler up = {0};
  char why[512] = "", where[256];
  const bool loaded = dvbridge_upscale_load(&up, b.gpu, DVBRIDGE_UPSCALE_FSRCNNX16, argv[1], why, sizeof why);
  Check(loaded, "loaded", "%s %s", dvbridge_upscale_name(DVBRIDGE_UPSCALE_FSRCNNX16), why);
  if (!made || !loaded)
    return 1;
  const struct dvbridge_plain sdr = {.sdr = DVBRIDGE_PLAIN_SDR_BT709, .sdr_primaries = DVBRIDGE_PLAIN_PRIM_BT709};
  static const int SIZES[][2] = {{2, 1}, {3, 1}, {3, 2}, {1, 1}, {2, 3}};
  static const char* const FORMS[] = {"10 bits", "8 bits", "floats"};
  dvbridge_render_set_upscaler(b.r, &up);

  // (an 8-bit framebuffer is dithered: up to a code of its own, 4 of these, and half of the next)
  for (unsigned z = 0; z < sizeof SIZES / sizeof *SIZES; ++z)
    for (int f = F10; f <= F16; ++f)
    {
      const double room = f == F8 ? 6.0 : 1.6;
      for (int c = 0; c < 2; ++c)
      {
        struct shot s = Take(&b, c ? &co : &gr, &sdr, SIZES[z][0], SIZES[z][1], f, true, true, 0.0f);
        const double w = Worst(&s, c ? &co : &gr, where, sizeof where);
        Check(w <= room, c ? "colour" : "grey", "%d/%d of the size, %s: at most %.2f codes away (%.1f allowed; %s)",
              SIZES[z][0], SIZES[z][1], FORMS[f], w, room, where);
        free(s.px);
      }
      // within the range, the same bytes; in full range, the same bytes whatever the picture has
      struct shot on = Take(&b, &in, &sdr, SIZES[z][0], SIZES[z][1], f, true, true, 0.0f);
      struct shot off = Take(&b, &in, &sdr, SIZES[z][0], SIZES[z][1], f, true, false, 0.0f);
      size_t n = Differ(&on, &off);
      Check(n == 0, "inside", "%d/%d of the size, %s: %zd values differ in a picture within the range", SIZES[z][0],
            SIZES[z][1], FORMS[f], (ssize_t)n);
      free(on.px), free(off.px);
      on = Take(&b, &co, &sdr, SIZES[z][0], SIZES[z][1], f, false, true, 0.0f);
      off = Take(&b, &co, &sdr, SIZES[z][0], SIZES[z][1], f, false, false, 0.0f);
      n = Differ(&on, &off);
      Check(n == 0, "full", "%d/%d of the size, %s: %zd values differ in full range", SIZES[z][0], SIZES[z][1], FORMS[f],
            (ssize_t)n);
      free(on.px), free(off.px);
    }

  // black and white and nothing beyond them: what the upscaler itself adds beside their edges
  {
    int hard[ROWS * COLS][3];
    for (int i = 0; i < ROWS * COLS; ++i)
      hard[i][0] = (i / COLS + i) % 2 ? 940 : 64, hard[i][1] = hard[i][2] = 512;
    struct picture ed = {0};
    const bool drawn = Make(b.gpu, &ed, hard);
    for (unsigned z = 0; z < sizeof SIZES / sizeof *SIZES; ++z)
    {
      struct shot s = Take(&b, &ed, &sdr, SIZES[z][0], SIZES[z][1], F16, true, true, 0.0f);
      double low = 64, high = 940;
      for (size_t i = 0; drawn && s.ok && i < (size_t)s.w * s.h * 3; ++i)
        low = fmin(low, s.px[i]), high = fmax(high, s.px[i]);
      Check(drawn && s.ok && low >= 63.0 && high <= 941.0, "edges", "%d/%d of the size: black and white from %.1f to %.1f",
            SIZES[z][0], SIZES[z][1], low, high);
      free(s.px);
    }
    for (int i = 0; i < 3; ++i)
      pl_tex_destroy(b.gpu, &ed.tex[i]);
  }

  // the way of one place is not kept for the next: the same bytes there as before the other was drawn
  {
    struct shot s[3];
    for (int i = 0; i < 3; ++i)
      s[i] = Take(&b, &co, &sdr, i == 1 ? 3 : 2, 1, F16, true, true, 0.0f);
    Check(Differ(&s[0], &s[2]) == 0, "places", "%zd values differ after a picture that is scaled",
          (ssize_t)Differ(&s[0], &s[2]));
    for (int i = 0; i < 3; ++i)
      free(s[i].px);
  }

  // a DVD: the primaries of BT.601 taken into BT.709
  for (unsigned z = 0; z < 3; ++z)
  {
    struct dvbridge_plain dvd = sdr;
    dvd.sdr_primaries = DVBRIDGE_PLAIN_PRIM_BT601_625;
    struct shot s = Take(&b, &gr, &dvd, SIZES[z][0], SIZES[z][1], F10, true, true, 0.0f);
    const double w = Worst(&s, &gr, where, sizeof where);
    Check(w <= 2.1, "dvd", "%d/%d of the size: at most %.2f codes away (%s)", SIZES[z][0], SIZES[z][1], w, where);
    free(s.px);
  }

  // sharpened
  for (unsigned z = 0; z < 2; ++z)
  {
    struct shot s = Take(&b, &gr, &sdr, SIZES[z][0], SIZES[z][1], F10, true, true, 1.0f);
    const double w = Worst(&s, &gr, where, sizeof where);
    Check(w <= 1.6, "sharpened", "%d/%d of the size: at most %.2f codes away (%s)", SIZES[z][0], SIZES[z][1], w, where);
    free(s.px);
  }

  // with a 3D LUT that makes everything 0.8 of itself: within the range by the LUT, and what is outside beside it
  struct dvbridge_lut* dark = dvbridge_lut_parse(DARK, sizeof DARK - 1, "dark.cube", (struct dvbridge_lut_range){0.0f, 255.0f}, why, sizeof why);
  Check(dark != NULL, "lut-read", "%s", dark ? "a LUT of 0.8" : why);
  if (dark)
  {
    struct dvbridge_lut_chain chain = {{0}};
    chain.part[DVBRIDGE_LUT_PART_FILE] = dark;
    dvbridge_render_set_luts(b.r, &chain);
    for (unsigned z = 0; z < 3; ++z)
    {
      struct shot s = Take(&b, &gr, &sdr, SIZES[z][0], SIZES[z][1], F10, true, true, 0.0f);
      double worst = s.ok ? 0 : INFINITY;
      for (int i = 0; i < ROWS * COLS; ++i)
      {
        double got[3];
        Middle(&s, i, got);
        const double v = (GREY[i] - 64) / 876.0, c = v < 0 ? 0 : v > 1 ? 1 : v;
        worst = fmax(worst, fabs(got[1] - ((0.8 * c + v - c) * 876 + 64)));
      }
      Check(worst <= 1.6, "lut", "%d/%d of the size: at most %.2f codes away", SIZES[z][0], SIZES[z][1], worst);
      free(s.px);
    }
    dvbridge_render_set_luts(b.r, NULL);
    dvbridge_lut_free(&dark);
  }

  // HLG as SDR; HDR10, and what is mapped to a display, as without it
  {
    struct dvbridge_plain hdr = {.hlg = true};
    struct picture as = gr;
    as.frame.color = pl_color_space_bt2020_hlg;
    struct shot s = Take(&b, &as, &hdr, 2, 1, F10, true, true, 0.0f);
    double w = Worst(&s, &as, where, sizeof where);
    Check(w <= 1.6, "hlg", "at most %.2f codes away (%s)", w, where);
    free(s.px);
    hdr = (struct dvbridge_plain){.max_luma = 1000};
    as.frame.color = pl_color_space_hdr10;
    struct shot on = Take(&b, &as, &hdr, 3, 1, F10, true, true, 0.0f), off = Take(&b, &as, &hdr, 3, 1, F10, true, false, 0.0f);
    Check(Differ(&on, &off) == 0, "hdr10", "HDR10: the same bytes with it and without it");
    free(on.px), free(off.px);
    struct dvbridge_hdr10_mapping map = {.enabled = true, .target = DVBRIDGE_HDR10_TARGET_SDR, .peak = 203};
    dvbridge_render_hdr10_mapping(b.r, &map);
    on = Take(&b, &as, &hdr, 3, 1, F10, true, true, 0.0f), off = Take(&b, &as, &hdr, 3, 1, F10, true, false, 0.0f);
    Check(Differ(&on, &off) == 0, "mapped", "HDR10 mapped to SDR: the same bytes with it and without it");
    free(on.px), free(off.px);
    dvbridge_render_hdr10_mapping(b.r, &(struct dvbridge_hdr10_mapping){0});
  }

  // the same picture (named) asked for with it after without it: drawn again, not the one that is kept
  {
    struct shot s[2];
    for (int i = 0; i < 2; ++i)
    {
      dvbridge_render_set_picture(b.r, 7);
      s[i] = Take(&b, &gr, &sdr, 2, 1, F10, true, i, 0.0f);
    }
    const double w = Worst(&s[1], &gr, where, sizeof where);
    Check(w <= 1.6 && Differ(&s[0], &s[1]) > 0, "again", "at most %.2f codes away (%s)", w, where);
    free(s[0].px), free(s[1].px);
  }

  dvbridge_render_set_upscaler(b.r, NULL);
  dvbridge_gl_copier_destroy(b.copier);
  dvbridge_renderer_destroy(b.r);
  dvbridge_upscale_free(&up);
  struct picture* all[] = {&gr, &co, &in};
  for (int i = 0; i < 9; ++i)
    pl_tex_destroy(b.gpu, &all[i / 3]->tex[i % 3]);
  pl_opengl_destroy(&gl);
  pl_log_destroy(&log);
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(dpy, pb);
  eglDestroyContext(dpy, ctx);
  eglTerminate(dpy);
  eglReleaseThread();
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
