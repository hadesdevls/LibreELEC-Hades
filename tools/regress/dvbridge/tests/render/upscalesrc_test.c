// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into Kodi or into an image): the upscalers of the bridge
// (dvbridge_upscale.h) with a picture of Dolby Vision that goes out natively in the source transport
// (dvbridge_source.h), drawn on a software OpenGL ES (zink on lavapipe) by the bridge of the tree under test. Their
// shaders read the luma that the composer of ETSI GS CCM 001 composed, in the composer's representation
// (source_upscale() of dvbridge_render.c), and the packer brings what they drew to the size of the picture's place
// (dvbridge_source_scale_from()): each value held to the codes and rounded to one, then Lanczos 3, widened where what
// they drew is larger than that place.
//
// The checks (US_CHECKS, default all):
// - packer: dvbridge_source_scale_from() with a luma drawn 960x540 (values of codes with fractions, below 0, above
//   4095, not numbers, infinite) brought to 480x270, 640x360, 960x540, 1280x720 and, from a part of it, 700x400: its
//   tables (dvbridge_source_axis_wide()) against Lanczos 3 computed here (widened by the ratio where the luma is made
//   smaller), and every code it makes against the same passes computed on the CPU with those tables (the values held
//   to [0, 4095] codes, one that is not a number taken as 0, rounded to a code; the columns with 2 fractional bits;
//   the rows; the codes held to [0, 4095]);
// - own: the picture at its own size with an upscaler set: the same bytes as without one, both the picture of the
//   composed way and the transport of the direct way;
// - scaled: the layers made smaller by an average over areas (US_SHRINKS, default 3/2,2,3: the picture 2560x1440,
//   1920x1080, 1280x720), drawn on the 3840x2160 raster in the source transport, without an upscaler (the bridge's
//   own scaling, Lanczos 3) and with each upscaler. One that the bridge does not take for Dolby Vision
//   (dvbridge_upscale_for_dolby_vision()) draws the same bytes as without (checked at the first ratio); one that it
//   takes draws in the source transport, said to be upscaled, not those bytes. How near each is to the whole picture
//   drawn without an upscaler: Delta E ITP (ITU-R BT.2124) over every pixel, on the transport as the display decodes
//   it (the picture of the composed way: dvbridge_source_picture(), PQ BT.2020). The rule, written before the first
//   measurement (2026-12-10T22:37:13Z), the one of Dolby Vision rebuilt as HDR10 or SDR (upscaledv_test.c): an
//   upscaler passes where, on average over the picture, it is no further from the whole picture than Lanczos 3 by
//   more than 0.01 (a hundredth of the difference that can just be seen), and, on average over the edges (the tenth
//   of the pixels where the intensity I of the whole picture changes most between its neighbours), nearer than
//   Lanczos 3. The bridge takes an upscaler for native output only where it passes in every picture (both layers of
//   profile 7, profile 8.1, profile 5 as composed and in the IPT tunnel) at every ratio;
// - verify: the direct way with each upscaler that it takes against the reference of the check of the bytes
//   (dvbridge_verify.h, dvbridge_render_reference()): no pixel differs (each upscaler at the first ratio, the first at
//   the others);
// - switch (2.0): the upscaler handed over while the video plays, as Kodi hands it over (a change of the settings
//   during native output: CLinuxRendererGLES::FollowNativeUpscaler(), CDVBridgeGLES::SetUpscaler(), its one upscaler
//   loaded again in place), on one renderer, at the first ratio: Lanczos 3, each upscaler that the bridge takes for
//   Dolby Vision, Lanczos 3 again. At each hand-over the picture paused under a GUI (drawn twice before it: the second
//   takes what the first made, dvbridge_render_reused(), so the check reaches that way) is drawn again, then the next
//   picture directly; each the same bytes as a renderer that had that upscaler from the start draws (the picture, and
//   the transport with its metadata), in the source transport, upscaled where an upscaler is set, nothing failed.
// US_IPT=1: the IPT tunnel (dvbridge_render_use_ipt()). US_METHODS: the upscalers (default 1,2,3,4,5,6,7: all) from
// <upscalers dir>; own takes the first that the bridge takes for Dolby Vision. Prints "ok:"/"FAIL:" lines, "deitp:"
// lines, and "PASSED: 0 failed" or "FAILED: <n> failed".
// Usage: upscalesrc_test <upscalers dir> <case name> <picture>
//   picture: fid:<dir> of ref_dump (both layers), or raw:<meta.bin>:<base layer yuv420p10le>:<w>:<h>:<chroma location>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/pixfmt.h>
#include <libplacebo/opengl.h>
#include <libplacebo/renderer.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "dvbridge_source.h"
#include "dvbridge_upscale.h"
#include "dvbridge_verify.h"
#include "layers.h"
#include "upload.h"

#include "pack_sources.h"

#define W 3840
#define H 2160
#define NPIX ((size_t)W * H)

static int g_failures;
static const char* g_case = "";

static void Check(int ok, const char* id, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
static void Check(int ok, const char* id, const char* fmt, ...)
{
  char text[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof text, fmt, ap);
  va_end(ap);
  printf("%s %s: %s: %s\n", ok ? "ok:  " : "FAIL:", id, g_case, text);
  fflush(stdout);
  if (!ok)
    ++g_failures;
}

static int envi(const char* name, int fallback)
{
  const char* v = getenv(name);
  return v && *v ? atoi(v) : fallback;
}

static int Wants(const char* list, int value)
{
  char buf[256];
  snprintf(buf, sizeof buf, "%s", list);
  for (char* s = strtok(buf, ","); s; s = strtok(NULL, ","))
    if (atoi(s) == value)
      return 1;
  return 0;
}

static int WantsCheck(const char* name)
{
  const char* v = getenv("US_CHECKS");
  if (!v || !*v || !strcmp(v, "all"))
    return 1;
  char buf[256];
  snprintf(buf, sizeof buf, "%s", v);
  for (char* s = strtok(buf, ","); s; s = strtok(NULL, ","))
    if (!strcmp(s, name))
      return 1;
  return 0;
}

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

// a texture of floats read back as RGBA floats (the format that OpenGL ES always reads a float attachment in)
static int ReadFloatTexture(GLuint texture, int w, int h, float* into)
{
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  int ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  while (glGetError() != GL_NO_ERROR)
    ;
  if (ok)
    glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, into);
  ok = ok && glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  while (glGetError() != GL_NO_ERROR)
    ;
  return ok;
}

static int LoadRaw(const char* spec, struct fid_picture* p)
{
  char buf[2048];
  snprintf(buf, sizeof buf, "%s", spec);
  char* parts[5];
  int n = 0;
  for (char* s = strtok(buf, ":"); s && n < 5; s = strtok(NULL, ":"))
    parts[n++] = s;
  if (n != 5)
    return 0;
  memset(p, 0, sizeof(*p));
  const int w = atoi(parts[2]), h = atoi(parts[3]);
  p->bl_loc = atoi(parts[4]);
  FILE* f = fopen(parts[1], "rb");
  if (!f)
    return 0;
  const size_t cw = (size_t)(w + 1) / 2, ch = (size_t)(h + 1) / 2;
  const size_t counts[3] = {(size_t)w * h, cw * ch, cw * ch};
  int ok = 1;
  for (int c = 0; c < 3; ++c)
  {
    p->bl[c].w = c ? (int)cw : w;
    p->bl[c].h = c ? (int)ch : h;
    p->bl[c].v = malloc(counts[c] * 2);
    ok = ok && p->bl[c].v && fread(p->bl[c].v, 2, counts[c], f) == counts[c];
  }
  fclose(f);
  f = fopen(parts[0], "rb");
  if (!ok || !f)
    return 0;
  fseek(f, 0, SEEK_END);
  p->meta_size = (size_t)ftell(f);
  fseek(f, 0, SEEK_SET);
  void* m = aligned_alloc(64, (p->meta_size + 63) / 64 * 64);
  ok = m && fread(m, 1, p->meta_size, f) == p->meta_size;
  fclose(f);
  p->meta = m;
  p->bl_pts = p->el_pts = 1000;
  return ok;
}

// --- the packer (dvbridge_source_scale_from()) against the CPU
static double Lanczos3(double x)
{
  x = fabs(x);
  if (x < 1e-12)
    return 1;
  if (x >= 3)
    return 0;
  const double px = M_PI * x;
  return 3 * sin(px) * sin(px / 3) / (px * px);
}

// entry o of the table of an axis (start, step: as scale_tables() gives them for a drawn luma) against Lanczos 3:
// the sample at u = start + (o + 0.5) step - 0.5 from the samples j with |j - u| < 3 s, s the step where it is more
// than 1 (the filter widened, as libplacebo widens one that makes a plane smaller), else 1, their weights in 2^14
// summing to 2^14 exactly, each within the rounding of Lanczos 3 there; on a sample (s 1), that sample alone
static int TableEntryRight(const int* e, double start, double step, int o, char* why, size_t size)
{
  const double u = start + (o + 0.5) * step - 0.5;
  const double base = floor(u + 1e-9), phase = u - base;
  const double s = step > 1.0 + 1e-6 ? step : 1.0;
  double w[64], sum = 0;
  int lo, n;
  if (s == 1.0 && (phase < 1e-9 || phase > 1.0 - 1e-9))
  {
    lo = (int)base + (phase < 1e-9 ? 0 : 1);
    n = 1;
    w[0] = sum = 1;
  }
  else
  {
    lo = (int)base + (int)floor(phase - 3 * s) + 1;
    n = (int)base + (int)ceil(phase + 3 * s) - 1 - lo + 1;
    if (n < 1 || n > 64)
      return snprintf(why, size, "entry %d: %d samples", o, n), 0;
    for (int i = 0; i < n; ++i)
      sum += w[i] = Lanczos3((lo + i - u) / s);
  }
  if (e[0] != lo || e[1] != n)
    return snprintf(why, size, "entry %d (at %.4f, step %.4f): first %d taps %d, Lanczos 3 %d and %d", o, u, step,
                    e[0], e[1], lo, n),
           0;
  long total = 0;
  double off = 0, most = 0;
  for (int i = 0; i < n; ++i)
  {
    const double d = fabs(e[2 + i] - w[i] / sum * 16384.0);
    total += e[2 + i];
    off += d;
    most = d > most ? d : most;
  }
  for (int i = n; i < DVBRIDGE_SOURCE_TAPS; ++i)
    total += e[2 + i] ? 1L << 30 : 0;
  if (total != 16384 || most > n / 2.0 + 1 || off > n / 2.0 + 1)
    return snprintf(why, size, "entry %d (at %.4f, step %.4f): weights sum %ld, off Lanczos 3 by %.2f at most, %.2f "
                    "in all", o, u, step, total, most, off),
           0;
  return 1;
}

// a value of the drawn luma as the packer's guard takes it (SCALE_COLUMNS: within [0, 4095] codes, one that is not a
// number 0), rounded to a code
static int GuardedCode(float v)
{
  float c = v * 4096.0f;
  c = c > 0.0f ? fminf(c, 4095.0f) : 0.0f;
  const float x = c / 4096.0f;
  return (int)floorf(x * 4096.0f + 0.5f);
}

static uint32_t g_seed = 12345;
static uint32_t Rand(void)
{
  g_seed = g_seed * 1664525u + 1013904223u;
  return g_seed >> 8;
}
// a code with a fraction that is not within 0.1 of a half (so that rounding it is not a matter of the last bit)
static float CodeValue(int code)
{
  const float frac[] = {0.1f, 0.2f, 0.3f, 0.4f, 0.6f, 0.7f, 0.8f, 0.9f};
  return ((float)code + frac[Rand() % 8]) / 4096.0f;
}

static GLuint MakeTexture(GLenum iformat, GLenum format, int w, int h, const float* data)
{
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexStorage2D(GL_TEXTURE_2D, 1, iformat, w, h);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, format, GL_FLOAT, data);
  glBindTexture(GL_TEXTURE_2D, 0);
  return t;
}

static void PackerPart(const struct fid_picture* p)
{
  struct dvbridge_source_params params;
  const char* why = NULL;
  if (!dvbridge_source_setup(&params, p->meta, p->meta_size, -0.5f, 0.0f, &why))
  {
    Check(0, "packer-setup", "the source transport does not take the metadata (%s)", why ? why : "-");
    return;
  }
  struct dvbridge_source_packer* packer = dvbridge_source_packer_create();
  Check(packer && dvbridge_source_can_scale(packer), "packer-made", "packer %d, its passes of a scaled picture made %d",
        packer != NULL, packer && dvbridge_source_can_scale(packer));
  if (!packer || !dvbridge_source_can_scale(packer))
    return;
  enum { SW = 480, SH = 270, DW = 960, DH = 540 };
  // the composed planes (their luma is not read where a drawn one is given; the chroma is scaled as before)
  float* luma = malloc((size_t)SW * SH * sizeof(float));
  float* chroma = malloc((size_t)(SW / 2) * (SH / 2) * 2 * sizeof(float));
  float* drawn = malloc((size_t)DW * DH * 4 * sizeof(float));
  if (!luma || !chroma || !drawn)
    return;
  for (int i = 0; i < SW * SH; ++i)
    luma[i] = CodeValue((int)(Rand() % 4096));
  for (int i = 0; i < SW / 2 * SH / 2 * 2; ++i)
    chroma[i] = CodeValue(1024 + (int)(Rand() % 2048));
  // the drawn luma: a pattern with detail, and values that only the guard keeps to the codes
  int special[5] = {0};
  for (int y = 0; y < DH; ++y)
    for (int x = 0; x < DW; ++x)
    {
      float* v = drawn + ((size_t)y * DW + x) * 4;
      const unsigned r = Rand() % 1000;
      const int code = (int)(2048 + 1500 * sin(x * 0.07) * cos(y * 0.05) + (int)(Rand() % 400) - 200);
      v[0] = r < 4    ? NAN
             : r < 8  ? INFINITY
             : r < 12 ? -INFINITY
             : r < 42 ? -CodeValue((int)(Rand() % 200))
             : r < 72 ? CodeValue(4096 + (int)(Rand() % 900))
                      : CodeValue(code < 0 ? 0 : code > 4095 ? 4095 : code);
      special[r < 4 ? 0 : r < 8 ? 1 : r < 12 ? 2 : r < 42 ? 3 : r < 72 ? 4 : 0] += r < 72;
      v[1] = v[2] = 0.5f; // (what the shaders leave there is not read)
      v[3] = 1;
    }
  const GLuint tl = MakeTexture(GL_R32F, GL_RED, SW, SH, luma);
  const GLuint tc = MakeTexture(GL_RG32F, GL_RG, SW / 2, SH / 2, chroma);
  const GLuint td = MakeTexture(GL_RGBA32F, GL_RGBA, DW, DH, drawn);
  printf("packer: drawn luma %dx%d with %d not numbers, %d +inf, %d -inf, %d below 0, %d above 4095 codes\n", DW, DH,
         special[0], special[1], special[2], special[3], special[4]);
  struct
  {
    int w, h;
    float rect[4];
  } cases[] = {{480, 270, {0, 0, DW, DH}},
               {640, 360, {0, 0, DW, DH}},
               {960, 540, {0, 0, DW, DH}},
               {1280, 720, {0, 0, DW, DH}},
               {700, 400, {3.5f, 2.25f, 957.0f, 538.5f}}};
  int* tx = malloc((size_t)1280 * DVBRIDGE_SOURCE_ENTRY * sizeof(int));
  int* ty = malloc((size_t)720 * DVBRIDGE_SOURCE_ENTRY * sizeof(int));
  long* cols = malloc((size_t)1280 * DH * sizeof(long));
  float* got = malloc((size_t)1280 * 720 * 4 * sizeof(float));
  if (!tx || !ty || !cols || !got)
    return;
  for (size_t k = 0; k < sizeof cases / sizeof cases[0]; ++k)
  {
    const int w = cases[k].w, h = cases[k].h;
    const float* rc = cases[k].rect;
    const struct dvbridge_source_luma d = {td, DW, DH, {rc[0], rc[1], rc[2], rc[3]}};
    const double sx = ((double)rc[2] - rc[0]) / w, sy = ((double)rc[3] - rc[1]) / h;
    // the tables
    char text[512] = "";
    int tables = dvbridge_source_axis_wide(tx, w, rc[0], sx, 1, 0.0, 1, DVBRIDGE_SOURCE_LUMA_LANCZOS) &&
                 dvbridge_source_axis_wide(ty, h, rc[1], sy, 1, 0.0, 1, DVBRIDGE_SOURCE_LUMA_LANCZOS);
    for (int o = 0; tables && o < w; ++o)
      tables = TableEntryRight(tx + (size_t)o * DVBRIDGE_SOURCE_ENTRY, rc[0], sx, o, text, sizeof text);
    for (int o = 0; tables && o < h; ++o)
      tables = TableEntryRight(ty + (size_t)o * DVBRIDGE_SOURCE_ENTRY, rc[1], sy, o, text, sizeof text);
    Check(tables, "packer-table", "%dx%d from %.2f,%.2f-%.2f,%.2f of the drawn luma (ratio %.4f x %.4f): %s", w, h,
          rc[0], rc[1], rc[2], rc[3], sx, sy, tables ? "Lanczos 3, widened where the ratio is above 1" : text);
    // the passes
    const unsigned margins[4] = {0, (unsigned)(3840 - w), 0, (unsigned)(2160 - h)};
    unsigned scaled = 0;
    const int ok = dvbridge_source_scale_from(packer, &params, tl, tc, SW, SH, NULL, w, h, 0, 0, margins, &d, &scaled);
    const int read = ok && scaled && ReadFloatTexture(scaled, w, h, got);
    // the same on the CPU: the columns from the drawn luma (its edges repeated), with 2 fractional bits, then the
    // rows, the codes held to [0, 4095]
    for (int y = 0; y < DH; ++y)
      for (int x = 0; x < w; ++x)
      {
        const int* e = tx + (size_t)x * DVBRIDGE_SOURCE_ENTRY;
        long acc = 0;
        for (int i = 0; i < e[1]; ++i)
        {
          int j = e[0] + i;
          j = j < 0 ? 0 : j > DW - 1 ? DW - 1 : j;
          acc += (long)e[2 + i] * GuardedCode(drawn[((size_t)y * DW + j) * 4]);
        }
        cols[(size_t)y * w + x] = (long)floor((acc + 2048) / 4096.0);
      }
    size_t wrong = 0, notCode = 0;
    long firstX = -1, firstY = -1, firstGot = 0, firstWant = 0;
    for (int y = 0; read && y < h; ++y)
      for (int x = 0; x < w; ++x)
      {
        const int* e = ty + (size_t)y * DVBRIDGE_SOURCE_ENTRY;
        long acc = 0;
        for (int i = 0; i < e[1]; ++i)
        {
          int j = e[0] + i;
          j = j < 0 ? 0 : j > DH - 1 ? DH - 1 : j;
          acc += (long)e[2 + i] * cols[(size_t)j * w + x];
        }
        long want = (long)floor((acc + 32768) / 65536.0);
        want = want < 0 ? 0 : want > 4095 ? 4095 : want;
        const double g = got[((size_t)y * w + x) * 4] * 4096.0;
        const long gc = lround(g);
        notCode += fabs(g - gc) > 1e-6;
        if (gc != want && !wrong++)
        {
          firstX = x;
          firstY = y;
          firstGot = gc;
          firstWant = want;
        }
      }
    Check(read && !wrong && !notCode, "packer-model",
          "%dx%d: scaled %d, read %d; %zu of %d codes not those of the passes on the CPU (first at %ld,%ld: %ld, the "
          "CPU %ld), %zu not on a code", w, h, ok, read, wrong, w * h, firstX, firstY, firstGot, firstWant, notCode);
  }
  // a luma drawn smaller than half the place is refused (the widened filter's reach), and so is a part outside it
  {
    const unsigned margins[4] = {0, 3840 - 400, 0, 2160 - 270};
    const struct dvbridge_source_luma far = {td, DW, DH, {0, 0, DW, DH}};
    const struct dvbridge_source_luma out = {td, DW, DH, {0, 0, DW + 1, DH}};
    unsigned scaled = 0;
    // (a composed picture 400 wide: the place is not smaller than it, only than the luma drawn)
    const int a = dvbridge_source_scale_from(packer, &params, tl, tc, 400, 270, NULL, 400, 270, 0, 0, margins, &far,
                                             &scaled);
    const int b = dvbridge_source_scale_from(packer, &params, tl, tc, SW, SH, NULL, 480, 270, 0, 0,
                                             (const unsigned[4]){0, 3840 - 480, 0, 2160 - 270}, &out, &scaled);
    Check(!a && !b && !dvbridge_source_drawn_luma_fits(&far, 400, 270) && !dvbridge_source_drawn_luma_fits(&out, 480, 270),
          "packer-refused", "a luma drawn 960 wide for a place 400 wide taken %d, a part beyond the luma taken %d", a, b);
  }
  free(tx);
  free(ty);
  free(cols);
  free(got);
  free(luma);
  free(chroma);
  free(drawn);
  const GLuint textures[] = {tl, tc, td};
  glDeleteTextures(3, textures);
  dvbridge_source_packer_destroy(packer);
}

// --- the layers made smaller: each sample the average of the area of the plane that it covers (a sample covered in
// part weighted by that part), rounded to a code of 10 bits
static int ShrinkPlane(const struct fid_plane* in, struct fid_plane* out, int num, int den)
{
  if ((in->w * den) % num || (in->h * den) % num)
    return 0;
  const int w = in->w * den / num, h = in->h * den / num;
  const double f = (double)num / den;
  double* tmp = malloc((size_t)w * in->h * sizeof(double));
  out->w = w;
  out->h = h;
  out->v = malloc((size_t)w * h * 2);
  if (!tmp || !out->v)
    return 0;
  for (int y = 0; y < in->h; ++y)
    for (int x = 0; x < w; ++x)
    {
      const double a = x * f, b = (x + 1) * f;
      double s = 0;
      for (int i = (int)floor(a); i < (int)ceil(b) && i < in->w; ++i)
      {
        const double o = fmin(i + 1, b) - fmax(i, a);
        if (o > 0)
          s += o * in->v[(size_t)y * in->w + i];
      }
      tmp[(size_t)y * w + x] = s / f;
    }
  for (int y = 0; y < h; ++y)
  {
    const double a = y * f, b = (y + 1) * f;
    for (int x = 0; x < w; ++x)
    {
      double s = 0;
      for (int i = (int)floor(a); i < (int)ceil(b) && i < in->h; ++i)
      {
        const double o = fmin(i + 1, b) - fmax(i, a);
        if (o > 0)
          s += o * tmp[(size_t)i * w + x];
      }
      const long v = lround(s / f);
      out->v[(size_t)y * w + x] = (uint16_t)(v < 0 ? 0 : v > 1023 ? 1023 : v);
    }
  }
  free(tmp);
  return 1;
}

// --- Delta E ITP (ITU-R BT.2124) on the light that the display decodes from the transport (PQ, BT.2020)
static double PqEotf(double v)
{
  const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128, c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32,
               c3 = 2392.0 / 4096 * 32;
  v = v < 0 ? 0 : v > 1 ? 1 : v;
  const double p = pow(v, 1 / m2);
  const double n = p - c1 > 0 ? p - c1 : 0;
  return 10000.0 * pow(n / (c2 - c3 * p), 1 / m1);
}
static double PqOetf(double l)
{
  const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128, c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32,
               c3 = 2392.0 / 4096 * 32;
  const double y = pow((l < 0 ? 0 : l) / 10000.0, m1);
  return pow((c1 + c2 * y) / (1 + c3 * y), m2);
}
// the ICtCp of a pixel (PQ BT.2020 RGB) as I, T (Ct / 2) and P
static void Itp(const float* rgb, float* out)
{
  double lin[3];
  for (int k = 0; k < 3; ++k)
    lin[k] = PqEotf(rgb[k]);
  const double l = (1688 * lin[0] + 2146 * lin[1] + 262 * lin[2]) / 4096;
  const double m = (683 * lin[0] + 2951 * lin[1] + 462 * lin[2]) / 4096;
  const double s = (99 * lin[0] + 309 * lin[1] + 3688 * lin[2]) / 4096;
  const double lp = PqOetf(l), mp = PqOetf(m), sp = PqOetf(s);
  out[0] = (float)(0.5 * lp + 0.5 * mp);
  out[1] = (float)(0.5 * (6610 * lp - 13613 * mp + 7003 * sp) / 4096);
  out[2] = (float)((17933 * lp - 17390 * mp - 543 * sp) / 4096);
}
static float* ToItp(const float* rgba)
{
  float* itp = malloc(NPIX * 3 * sizeof(float));
  if (!itp)
    return NULL;
  for (size_t i = 0; i < NPIX; ++i)
    Itp(rgba + i * 4, itp + i * 3);
  return itp;
}
// the edges of the whole picture: the tenth of its pixels where I changes most between the neighbours
static unsigned char* Edges(const float* itp)
{
  float* g = malloc(NPIX * sizeof(float));
  unsigned char* e = calloc(NPIX, 1);
  if (!g || !e)
    return NULL;
  enum { BINS = 1 << 16 };
  static unsigned long long hist[BINS];
  memset(hist, 0, sizeof hist);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
    {
      const int xl = x ? x - 1 : x, xr = x < W - 1 ? x + 1 : x, yu = y ? y - 1 : y, yd = y < H - 1 ? y + 1 : y;
      const float v = fabsf(itp[((size_t)y * W + xr) * 3] - itp[((size_t)y * W + xl) * 3]) +
                      fabsf(itp[((size_t)yd * W + x) * 3] - itp[((size_t)yu * W + x) * 3]);
      g[(size_t)y * W + x] = v;
      int b = (int)(v * (BINS - 1));
      hist[b < 0 ? 0 : b >= BINS ? BINS - 1 : b]++;
    }
  unsigned long long above = 0;
  int cut = BINS - 1;
  while (cut > 0 && above + hist[cut] < NPIX / 10)
    above += hist[cut--];
  for (size_t i = 0; i < NPIX; ++i)
    e[i] = (int)(g[i] * (BINS - 1)) >= cut;
  free(g);
  return e;
}
struct deitp
{
  double mean, edges, p95, max;
  size_t nonfinite; // pixels with a component that is not a finite number (left out of the rest)
};
static struct deitp DeltaItp(const float* truth, const unsigned char* edges, const float* rgba)
{
  enum { BINS = 100000 }; // of 0.001 up to 100
  static unsigned long long hist[BINS];
  memset(hist, 0, sizeof hist);
  double sum = 0, esum = 0, max = 0;
  size_t en = 0, bad = 0;
  for (size_t i = 0; i < NPIX; ++i)
  {
    float t[3];
    Itp(rgba + i * 4, t);
    const double di = t[0] - truth[i * 3], dt = t[1] - truth[i * 3 + 1], dp = t[2] - truth[i * 3 + 2];
    const double d = 720.0 * sqrt(di * di + dt * dt + dp * dp);
    if (!isfinite(d))
    {
      ++bad;
      continue;
    }
    sum += d;
    if (edges[i])
    {
      esum += d;
      ++en;
    }
    if (d > max)
      max = d;
    const long b = lround(d * 1000);
    hist[b >= BINS ? BINS - 1 : b]++;
  }
  unsigned long long n = 0;
  int p = 0;
  while (p < BINS - 1 && n + hist[p] < (NPIX - bad) * 95 / 100)
    n += hist[p++];
  return (struct deitp){bad < NPIX ? sum / (NPIX - bad) : 0, en ? esum / en : 0, p / 1000.0, max, bad};
}

// --- drawing
struct layers
{
  struct fid_gl_layer bl, el;
  struct dvbridge_gl_frame b, e;
  int noel;
};
static int Import(pl_gpu gpu, const struct fid_plane* bl, int bl_loc, const struct fid_plane* el, int el_loc,
                  struct layers* l)
{
  memset(l, 0, sizeof(*l));
  l->noel = el == NULL;
  if (!fid_upload(&l->bl, bl, bl_loc, 1) || (el && !fid_upload(&l->el, el, el_loc, 1)))
    return 0;
  struct dvbridge_gl_plane bp[3] = {{l->bl.tex[0], l->bl.w, l->bl.h},
                                    {l->bl.tex[1], (l->bl.w + 1) / 2, (l->bl.h + 1) / 2},
                                    {0, 0, 0}};
  struct dvbridge_gl_plane ep[3] = {{l->el.tex[0], l->el.w, l->el.h},
                                    {l->el.tex[1], (l->el.w + 1) / 2, (l->el.h + 1) / 2},
                                    {0, 0, 0}};
  if (!dvbridge_gl_frame_import(&l->b, gpu, DVBRIDGE_P010, l->bl.w, l->bl.h, bp, (enum AVChromaLocation)bl_loc) ||
      (el && !dvbridge_gl_frame_import(&l->e, gpu, DVBRIDGE_P010, l->el.w, l->el.h, ep, (enum AVChromaLocation)el_loc)))
    return 0;
  l->b.frame.enhancement_layer = el ? &l->e.frame : NULL;
  return 1;
}
static void Release(struct layers* l)
{
  dvbridge_gl_frame_release(&l->e);
  dvbridge_gl_frame_release(&l->b);
  glDeleteTextures(2, l->bl.tex);
  if (!l->noel)
    glDeleteTextures(2, l->el.tex);
}

struct gl
{
  pl_gpu gpu;
  GLuint color, fbo;
  pl_tex scanout;
};

static struct dvbridge_geometry Geometry(const struct layers* l)
{
  const struct dvbridge_geometry g = {l->bl.w, l->bl.h, 0, 0, W, H, {0, 0, 0, 0}};
  return g;
}

struct drawn
{
  int ok, source, upscaled, failed, uncomposed, ipt;
  const char* why;
  size_t nonfinite; // (the composed way) pixels with a component that is not a finite number
};
static void Note(struct dvbridge_renderer* r, struct drawn* d)
{
  d->why = NULL;
  d->source = d->ok && dvbridge_render_source(r, &d->why);
  d->upscaled = dvbridge_render_upscaled(r);
  d->failed = dvbridge_render_upscaler_failed(r);
  d->uncomposed = dvbridge_render_upscaler_uncomposed(r);
  d->ipt = dvbridge_render_ipt(r);
}

// the composed way: the picture that Kodi draws over, the transport decoded as the display decodes it, into out
static struct drawn DrawRgb(struct dvbridge_renderer* r, const struct gl* g, struct layers* l,
                            const struct fid_picture* p, double later, float* out)
{
  struct drawn d = {0};
  const double pts = p->bl_pts / 1000.0 + later, elPts = l->noel ? NAN : pts;
  d.ok = dvbridge_render_rgb(r, &l->b.frame, p->meta, p->meta_size, pts, elPts, Geometry(l));
  Note(r, &d);
  // (the picture whole, where it was made in tiles)
  d.ok = d.ok && dvbridge_render_complete(r);
  pl_tex tex = d.ok ? dvbridge_render_texture(r) : NULL;
  const GLuint id = tex ? pl_opengl_unwrap(g->gpu, tex, NULL, NULL, NULL) : 0;
  d.ok = d.ok && id && tex->params.w == W && tex->params.h == H && ReadFloatTexture(id, W, H, out);
  for (size_t i = 0; d.ok && i < NPIX; ++i)
    d.nonfinite += !isfinite(out[i * 4]) || !isfinite(out[i * 4 + 1]) || !isfinite(out[i * 4 + 2]);
  return d;
}

// the direct way: the transport written into the raster (first row at the bottom, as in a window), read into bytes
static struct drawn DrawDirect(struct dvbridge_renderer* r, const struct gl* g, struct layers* l,
                               const struct fid_picture* p, double later, uint8_t* bytes)
{
  struct drawn d = {0};
  const double pts = p->bl_pts / 1000.0 + later, elPts = l->noel ? NAN : pts;
  d.ok = dvbridge_render_direct_fits(r, Geometry(l)) &&
         dvbridge_render_packed(r, &l->b.frame, p->meta, p->meta_size, pts, elPts, Geometry(l), g->scanout, true);
  Note(r, &d);
  glBindFramebuffer(GL_FRAMEBUFFER, g->fbo);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  while (glGetError() != GL_NO_ERROR)
    ;
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, bytes);
  d.ok = d.ok && glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return d;
}

// the reference of the check of the bytes for the frame that the direct way drew last (the same picture and time),
// against its transport
static int Verify(struct dvbridge_verifier* v, struct dvbridge_renderer* r, const struct gl* g, struct layers* l,
                  const struct fid_picture* p, double later, unsigned tag, struct dvbridge_verify_result* res)
{
  const double pts = p->bl_pts / 1000.0 + later, elPts = l->noel ? NAN : pts;
  memset(res, 0, sizeof(*res));
  if (!dvbridge_verify_draw(v, r, &l->b.frame, p->meta, p->meta_size, pts, elPts, Geometry(l), true, NULL) ||
      !dvbridge_verify_keep(v, g->fbo) || !dvbridge_verify_compare(v, tag))
    return 0;
  return dvbridge_verify_take(v, res, 900000) == 1;
}

static size_t Differ(const float* a, const float* b)
{
  size_t n = 0;
  for (size_t i = 0; i < NPIX; ++i)
    n += memcmp(a + i * 4, b + i * 4, 3 * sizeof(float)) != 0;
  return n;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc != 4)
    return 2;
  const char* dir = argv[1];
  g_case = argv[2];
  const char* spec = argv[3];
  const char* methods = getenv("US_METHODS") && *getenv("US_METHODS") ? getenv("US_METHODS") : "1,2,3,4,5,6,7";
  const char* shrinks = getenv("US_SHRINKS") && *getenv("US_SHRINKS") ? getenv("US_SHRINKS") : "3/2,2,3";
  const int ipt = envi("US_IPT", 0) != 0;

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

  struct fid_picture p;
  const int fid = !strncmp(spec, "fid:", 4);
  if (fid ? !fid_load(spec + 4, &p) : !LoadRaw(spec + 4, &p))
  {
    printf("FAIL: load: %s: the picture %s not loaded\nFAILED: 1 failed\n", g_case, spec);
    return 1;
  }
  const int noel = !fid;

  if (WantsCheck("packer"))
    PackerPart(&p);
  if (!(WantsCheck("own") || WantsCheck("scaled") || WantsCheck("verify") || WantsCheck("switch")))
  {
    printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
    fflush(stdout);
    _Exit(g_failures ? 1 : 0);
  }

  struct layers whole;
  if (p.bl[0].w != W || p.bl[0].h != H || !Import(gl->gpu, p.bl, p.bl_loc, noel ? NULL : p.el, p.el_loc, &whole))
  {
    printf("FAIL: load: %s: not a 3840x2160 picture, or not uploaded or imported\nFAILED: 1 failed\n", g_case);
    return 1;
  }
  // the upscalers
  struct dvbridge_upscaler ups[DVBRIDGE_UPSCALE_COUNT];
  memset(ups, 0, sizeof ups);
  int first = 0;
  for (int u = 1; u < DVBRIDGE_UPSCALE_COUNT; ++u)
  {
    if (!Wants(methods, u))
      continue;
    char why[512] = "";
    const int loaded = dvbridge_upscale_load(&ups[u], gl->gpu, u, dir, why, sizeof why);
    Check(loaded && ups[u].num_hooks > 0, "load", "%s from %s (%s)", dvbridge_upscale_name(u), dir,
          loaded ? "loaded" : why);
    if (loaded && !first && dvbridge_upscale_for_dolby_vision(u))
      first = u;
  }
  if (!first)
  {
    printf("FAIL: load: %s: no upscaler for Dolby Vision among those asked for\nFAILED: %d failed\n", g_case,
           g_failures + 1);
    return 1;
  }

  // the raster of the direct way, as Kodi's window
  struct gl g = {gl->gpu, 0, 0, NULL};
  glGenTextures(1, &g.color);
  glBindTexture(GL_TEXTURE_2D, g.color);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, &g.fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, g.fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g.color, 0);
  const int complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  g.scanout = pl_opengl_wrap(gl->gpu, pl_opengl_wrap_params(.texture = g.color, .target = GL_TEXTURE_2D,
                                                             .iformat = GL_RGBA8, .width = W, .height = H));
  float* truth = malloc(NPIX * 16);
  float* out = malloc(NPIX * 16);
  float* lanczos = malloc(NPIX * 16);
  uint8_t* bytes = malloc(NPIX * 4);
  uint8_t* bytes0 = malloc(NPIX * 4);
  struct dvbridge_renderer* r = dvbridge_renderer_create(gl->gpu, log);
  struct dvbridge_verifier* v = dvbridge_verifier_create(gl->gpu, log, PACK_VERTEX, PACK_FRAGMENT);
  if (!complete || !g.scanout || !truth || !out || !lanczos || !bytes || !bytes0 || !r || !v)
  {
    printf("FAIL: setup: %s: the raster, the renderer or the check of the bytes not made\nFAILED: %d failed\n", g_case,
           g_failures + 1);
    return 1;
  }
  dvbridge_render_use_ccm_composer(r, true);
  dvbridge_render_use_source_transport(r, true);
  dvbridge_render_use_ipt(r, ipt);
  double later = 0;
  struct drawn d;

  // the whole picture at its own size, no upscaler: what the others are measured against
  d = DrawRgb(r, &g, &whole, &p, later, truth);
  Check(d.ok && d.source && !d.upscaled && d.ipt == ipt && !d.nonfinite, "whole",
        "at its own size, no upscaler: drawn %d, source transport %d (%s), upscaled %d, IPT %d (asked %d), %zu pixels "
        "not finite", d.ok, d.source, d.why ? d.why : "-", d.upscaled, d.ipt, ipt, d.nonfinite);
  if (!d.ok)
    return 1;

  if (WantsCheck("own"))
  {
    dvbridge_render_set_upscaler(r, &ups[first]);
    later += 1.0 / 24;
    d = DrawRgb(r, &g, &whole, &p, later, out);
    const size_t n = d.ok ? Differ(out, truth) : NPIX;
    Check(d.ok && d.source && !d.upscaled && !d.failed && !d.uncomposed && n == 0, "own",
          "%s set, the picture at its own size: drawn %d, source transport %d, upscaled %d, failed %d, uncomposed %d, "
          "%zu pixels not the bytes drawn without it", dvbridge_upscale_name(first), d.ok, d.source, d.upscaled,
          d.failed, d.uncomposed, n);
    dvbridge_render_set_upscaler(r, NULL);
    later += 1.0 / 24;
    struct drawn a = DrawDirect(r, &g, &whole, &p, later, bytes0);
    dvbridge_render_set_upscaler(r, &ups[first]);
    later += 1.0 / 24;
    d = DrawDirect(r, &g, &whole, &p, later, bytes);
    Check(a.ok && d.ok && a.source && d.source && !d.upscaled && !memcmp(bytes, bytes0, NPIX * 4), "own-direct",
          "%s set, the direct way at its own size: drawn %d and %d, source transport %d and %d, upscaled %d, the "
          "transport %s", dvbridge_upscale_name(first), a.ok, d.ok, a.source, d.source, d.upscaled,
          memcmp(bytes, bytes0, NPIX * 4) ? "NOT the same bytes" : "the same bytes");
    dvbridge_render_set_upscaler(r, NULL);
  }

  if (WantsCheck("switch"))
  {
    char ratio[64];
    snprintf(ratio, sizeof ratio, "%s", shrinks);
    char* comma = strchr(ratio, ',');
    if (comma)
      *comma = 0;
    const int num = atoi(ratio), den = strchr(ratio, '/') ? atoi(strchr(ratio, '/') + 1) : 1;
    struct fid_plane sbl[3], sel[3];
    memset(sbl, 0, sizeof sbl);
    memset(sel, 0, sizeof sel);
    int ok = num > 0 && den > 0;
    for (int c = 0; ok && c < 3; ++c)
      ok = ShrinkPlane(&p.bl[c], &sbl[c], num, den) && (noel || ShrinkPlane(&p.el[c], &sel[c], num, den));
    struct layers small;
    ok = ok && Import(gl->gpu, sbl, p.bl_loc, noel ? NULL : sel, p.el_loc, &small);
    // the GUI over the pause: a box of 800x200 at half its opacity, as the OSD of a pause
    GLuint gui = 0;
    uint8_t* box = ok ? calloc(NPIX, 4) : NULL;
    if (box)
    {
      for (int y = 1800; y < 2000; ++y)
        memset(box + ((size_t)y * W + 1500) * 4, 0x80, 800 * 4);
      glGenTextures(1, &gui);
      glBindTexture(GL_TEXTURE_2D, gui);
      glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, box);
      glBindTexture(GL_TEXTURE_2D, 0);
      free(box);
    }
    float* fresh = malloc(NPIX * 16);
    uint8_t* bytesFresh = malloc(NPIX * 4);
    if (!ok || !gui || !fresh || !bytesFresh)
      Check(0, "switch", "%s as small: the layers, the GUI or the buffers not made", ratio);
    else
    {
      int steps[DVBRIDGE_UPSCALE_COUNT + 1], n = 0;
      steps[n++] = DVBRIDGE_UPSCALE_OFF;
      for (int u = 1; u < DVBRIDGE_UPSCALE_COUNT; ++u)
        if (ups[u].num_hooks && dvbridge_upscale_for_dolby_vision(u))
          steps[n++] = u;
      steps[n++] = DVBRIDGE_UPSCALE_OFF;
      // (Kodi's one upscaler of the bridge, CDVBridgeGLES::m_upscaler)
      struct dvbridge_upscaler slot;
      memset(&slot, 0, sizeof slot);
      dvbridge_render_set_upscaler(r, NULL);
      for (int k = 1; k < n; ++k)
      {
        const int m = steps[k];
        const char* from = steps[k - 1] ? dvbridge_upscale_name(steps[k - 1]) : "Lanczos 3";
        const char* to = m ? dvbridge_upscale_name(m) : "Lanczos 3";
        // the pause under the GUI, before the hand-over: the second render takes what the first made
        later += 1.0 / 24;
        const double paused = later;
        dvbridge_render_set_drawn(r, gui, W, H);
        const struct drawn pre1 = DrawRgb(r, &g, &small, &p, paused, out);
        dvbridge_render_set_drawn(r, gui, W, H);
        const struct drawn pre2 = DrawRgb(r, &g, &small, &p, paused, out);
        const int took = dvbridge_render_reused(r);
        Check(pre1.ok && pre2.ok && pre1.source && pre2.source && took, "switch-reuse",
              "%s as small, %s, the pause under the GUI before the hand-over to %s: drawn %d and %d, source transport "
              "%d and %d, the second took what the first made %d",
              ratio, from, to, pre1.ok, pre2.ok, pre1.source, pre2.source, took);
        // handed over as Kodi hands it over: none set, the upscaler freed, the next one loaded into the same, set
        char why[512] = "";
        dvbridge_render_set_upscaler(r, NULL);
        dvbridge_upscale_free(&slot);
        const int loaded = !m || dvbridge_upscale_load(&slot, gl->gpu, m, dir, why, sizeof why);
        if (m && loaded)
          dvbridge_render_set_upscaler(r, &slot);
        // a renderer that has it from the start
        struct dvbridge_renderer* f = loaded ? dvbridge_renderer_create(gl->gpu, log) : NULL;
        if (!f)
        {
          Check(0, "switch", "%s as small, %s to %s: %s", ratio, from, to,
                loaded ? "the renderer to compare with not made" : why);
          break;
        }
        dvbridge_render_use_ccm_composer(f, true);
        dvbridge_render_use_source_transport(f, true);
        dvbridge_render_use_ipt(f, ipt);
        dvbridge_render_set_upscaler(f, m ? &slot : NULL);
        // the pause under the GUI drawn again
        dvbridge_render_set_drawn(r, gui, W, H);
        d = DrawRgb(r, &g, &small, &p, paused, out);
        dvbridge_render_set_drawn(f, gui, W, H);
        const struct drawn fd = DrawRgb(f, &g, &small, &p, paused, fresh);
        const size_t differ = d.ok && fd.ok ? Differ(out, fresh) : NPIX;
        Check(d.ok && fd.ok && d.source && d.upscaled == (m != 0) && !d.failed && !d.uncomposed && d.ipt == ipt &&
                  !d.nonfinite && differ == 0,
              "switch-paused",
              "%s as small, %s handed over after %s, the pause under the GUI drawn again: drawn %d, source transport %d "
              "(%s), upscaled %d (wanted %d), failed %d, uncomposed %d, IPT %d, %zu pixels not finite, %zu pixels not "
              "those of a renderer with it from the start",
              ratio, to, from, d.ok, d.source, d.why ? d.why : "-", d.upscaled, m != 0, d.failed, d.uncomposed, d.ipt,
              d.nonfinite, differ);
        // the next picture, drawn directly: the transport, its metadata among it
        later += 1.0 / 24;
        d = DrawDirect(r, &g, &small, &p, later, bytes);
        const struct drawn fdd = DrawDirect(f, &g, &small, &p, later, bytesFresh);
        const int same = d.ok && fdd.ok && !memcmp(bytes, bytesFresh, NPIX * 4);
        Check(d.ok && fdd.ok && d.source && fdd.source && d.upscaled == (m != 0) && !d.failed && !d.uncomposed &&
                  d.ipt == ipt && same,
              "switch-playing",
              "%s as small, %s handed over after %s, the next picture directly: drawn %d and %d, source transport %d "
              "(%s), upscaled %d (wanted %d), failed %d, uncomposed %d, IPT %d, the transport %s as a renderer with "
              "it from the start",
              ratio, to, from, d.ok, fdd.ok, d.source, d.why ? d.why : "-", d.upscaled, m != 0, d.failed,
              d.uncomposed, d.ipt, same ? "the same bytes" : "NOT the same bytes");
        dvbridge_renderer_destroy(f);
      }
      dvbridge_render_set_upscaler(r, NULL);
      dvbridge_upscale_free(&slot);
    }
    free(fresh);
    free(bytesFresh);
    if (gui)
      glDeleteTextures(1, &gui);
    if (ok)
      Release(&small);
    for (int c = 0; c < 3; ++c)
    {
      free(sbl[c].v);
      free(sel[c].v);
    }
  }

  if (WantsCheck("scaled") || WantsCheck("verify"))
  {
    float* itp = ToItp(truth);
    unsigned char* edges = itp ? Edges(itp) : NULL;
    if (!edges)
      return 1;
    char list[256];
    snprintf(list, sizeof list, "%s", shrinks);
    char* save = NULL;
    int index = 0;
    unsigned tag = 0;
    for (char* s = strtok_r(list, ",", &save); s; s = strtok_r(NULL, ",", &save), ++index)
    {
      int num = atoi(s), den = strchr(s, '/') ? atoi(strchr(s, '/') + 1) : 1;
      struct fid_plane sbl[3], sel[3];
      memset(sel, 0, sizeof sel);
      int ok = num > 0 && den > 0;
      for (int c = 0; ok && c < 3; ++c)
        ok = ShrinkPlane(&p.bl[c], &sbl[c], num, den) && (noel || ShrinkPlane(&p.el[c], &sel[c], num, den));
      struct layers small;
      ok = ok && Import(gl->gpu, sbl, p.bl_loc, noel ? NULL : sel, p.el_loc, &small);
      if (!ok)
      {
        Check(0, "shrink", "the layers not made %s as small, or not imported", s);
        continue;
      }
      dvbridge_render_set_upscaler(r, NULL);
      later += 1.0 / 24;
      d = DrawRgb(r, &g, &small, &p, later, lanczos);
      Check(d.ok && d.source && !d.upscaled && d.ipt == ipt && !d.nonfinite, "scaled-lanczos",
            "%dx%d (%s as small), no upscaler: drawn %d, source transport %d (%s), upscaled %d, IPT %d, %zu pixels "
            "not finite", small.bl.w, small.bl.h, s, d.ok, d.source, d.why ? d.why : "-", d.upscaled, d.ipt,
            d.nonfinite);
      const struct deitp dl = DeltaItp(itp, edges, lanczos);
      printf("deitp: %s %s %-24s mean %.4f edges %.4f p95 %.3f max %.2f\n", g_case, s, "Lanczos 3", dl.mean, dl.edges,
             dl.p95, dl.max);
      for (int u = 1; u < DVBRIDGE_UPSCALE_COUNT; ++u)
      {
        if (!ups[u].num_hooks)
          continue;
        const int dv = dvbridge_upscale_for_dolby_vision(u);
        if (!dv && index)
          continue;
        dvbridge_render_set_upscaler(r, &ups[u]);
        later += 1.0 / 24;
        d = DrawRgb(r, &g, &small, &p, later, out);
        const size_t n = d.ok ? Differ(out, lanczos) : (dv ? 0 : NPIX);
        if (!dv)
        {
          Check(d.ok && d.source && !d.upscaled && !d.failed && !d.uncomposed && n == 0, "scaled-refused",
                "%s as small, %s, not one for Dolby Vision: drawn %d, source transport %d, upscaled %d, failed %d, "
                "uncomposed %d, %zu pixels not those of Lanczos 3", s, dvbridge_upscale_name(u), d.ok, d.source,
                d.upscaled, d.failed, d.uncomposed, n);
          continue;
        }
        Check(d.ok && d.source && d.upscaled && !d.failed && !d.uncomposed && d.ipt == ipt && n > NPIX / 100 &&
                  !d.nonfinite,
              "scaled-upscaled", "%s as small, %s: drawn %d, source transport %d (%s), upscaled %d, failed %d, "
              "uncomposed %d, IPT %d, %zu pixels not those of Lanczos 3, %zu not finite", s,
              dvbridge_upscale_name(u), d.ok, d.source, d.why ? d.why : "-", d.upscaled, d.failed, d.uncomposed,
              d.ipt, n, d.nonfinite);
        if (d.ok && WantsCheck("scaled"))
        {
          const struct deitp du = DeltaItp(itp, edges, out);
          printf("deitp: %s %s %-24s mean %.4f edges %.4f p95 %.3f max %.2f\n", g_case, s, dvbridge_upscale_name(u),
                 du.mean, du.edges, du.p95, du.max);
          Check(du.mean <= dl.mean + 0.01 && du.edges < dl.edges, "scaled-fidelity",
                "%s as small, %s against Lanczos 3, Delta E ITP from the whole picture on the decoded transport: mean "
                "%.4f against %.4f (at most +0.01), edges %.4f against %.4f (nearer)", s, dvbridge_upscale_name(u),
                du.mean, dl.mean, du.edges, dl.edges);
        }
        if (WantsCheck("verify") && (!index || u == first))
        {
          later += 1.0 / 24;
          const struct drawn dd = DrawDirect(r, &g, &small, &p, later, bytes);
          struct dvbridge_verify_result res;
          const int took = dd.ok && Verify(v, r, &g, &small, &p, later, ++tag, &res);
          Check(dd.ok && dd.source && dd.upscaled && took && res.differing == 0, "verify",
                "%s as small, %s, the direct way: drawn %d, source transport %d, upscaled %d; against the reference: "
                "compared %d, %lu pixels differ in %u blocks (largest %u codes)", s, dvbridge_upscale_name(u), dd.ok,
                dd.source, dd.upscaled, took, res.differing, res.blocks, res.largest);
        }
      }
      dvbridge_render_set_upscaler(r, NULL);
      Release(&small);
      for (int c = 0; c < 3; ++c)
      {
        free(sbl[c].v);
        free(sel[c].v);
      }
    }
    free(itp);
    free(edges);
  }

  for (int u = 1; u < DVBRIDGE_UPSCALE_COUNT; ++u)
    dvbridge_upscale_free(&ups[u]);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  fflush(stdout);
  _Exit(g_failures ? 1 : 0);
}
