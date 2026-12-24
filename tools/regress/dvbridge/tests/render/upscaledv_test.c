// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into Kodi or into an image): the upscalers of the bridge
// (dvbridge_upscale.h) with a picture of Dolby Vision rebuilt as HDR10 or SDR (dvbridge_render_hdr10()), drawn on a
// software OpenGL ES (zink on lavapipe) by the bridge of the tree under test. The shaders read the luma that the
// composer of ETSI GS CCM 001 composed (upscale_hook_test.c); with libplacebo's own reshaping they would read the luma
// of the base layer, so the bridge never gives them such a picture, and one that the composer did not compose is drawn
// again without them.
//
// One picture (fid:<dir> of ref_dump, both layers; or raw:<meta.bin>:<base layer yuv420p10le>:<w>:<h>:<chroma
// location>, the base layer only), drawn on a 3840x2160 target, as the checks named in UD_CHECKS (default: all) ask:
// - native: the picture at its own size with an upscaler set: the same bytes as without one (the shaders draw only
//   where the picture is made larger), for each mapping;
// - half: the layers made half as large (each 2x2 block of codes averaged, the enhancement layer too), drawn with each
//   upscaler that the bridge takes for Dolby Vision (dvbridge_upscale_for_dolby_vision()): drawn with it, composed by
//   the composer, not the bytes of the bridge's own scaling (Lanczos 3); and how near each is to the picture drawn
//   from the whole layers without an upscaler, in Delta E ITP (ITU-R BT.2124) over every pixel, on the light of the
//   display (PQ as it is coded; SDR as BT.1886 with the white of the mapping, in BT.709). The rule, written before
//   the first measurement (2026-12-10T01:42:13Z): an upscaler passes where, on average over the picture, it is no
//   further from the whole picture than Lanczos 3 by more than 0.01 (a hundredth of the difference that can just be
//   seen), and, on average over the edges (the tenth of the pixels where the intensity I of the whole picture changes
//   most between its neighbours), nearer than Lanczos 3. Measured with all six, it took RAVU lite, FSRCNNX x2
//   16-0-4-1 and ArtCNN C4F16 in the nine pictures (three profiles, three mappings), and those are the ones the
//   bridge takes. ACNet f8b8 (2.0), offered for animation alone, was not measured so and is not taken. Each of the
//   others draws nothing (the bytes of Lanczos 3);
// - legacy: libplacebo's reshaping (dvbridge_render_use_ccm_composer() off): an upscaler set draws nothing, the same
//   bytes as without one, not said to be upscaled;
// - uncomposed: the composer refuses the picture (film grain on the base layer, which it does not compose): with an
//   upscaler set, the picture is still drawn, said to be uncomposed, its shaders noted as failed, and it is the same
//   bytes as without one.
// Mappings (UD_MAPS, default 0,1,2): 0 none (the picture rebuilt in PQ, BT.2020), 1 to an HDR10 display of 1000 cd/m2
// (P3, the spline, the trim pass on, as Kodi sets it by default), 2 to SDR (dvbridge_sdr_mapping()). Upscalers
// (UD_METHODS, default 1,2,3,4,5,6,7: all) from <upscalers dir>; native, legacy and uncomposed take the first that the
// bridge takes for Dolby Vision. UD_PLAIN=1 and UD_DOWN=lanczos: measurements for development (below). Prints "ok:"/"FAIL:" lines, "deitp:" lines, and "PASSED: 0 failed" or "FAILED: <n> failed".
// Usage: upscaledv_test <upscalers dir> <case name> <picture>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/pixfmt.h>
#include <libplacebo/opengl.h>
#include <libplacebo/renderer.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "dvbridge_upscale.h"
#include "layers.h"
#include "upload.h"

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
  const char* v = getenv("UD_CHECKS");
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

// the planes of a layer made half as large: each 2x2 block of codes averaged (rounded)
static int HalfBox(const struct fid_plane* in, struct fid_plane* out)
{
  for (int c = 0; c < 3; ++c)
  {
    const int w = in[c].w / 2, h = in[c].h / 2;
    out[c].w = w;
    out[c].h = h;
    out[c].v = malloc((size_t)w * h * 2);
    if (!out[c].v)
      return 0;
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
      {
        const uint16_t* a = in[c].v + (size_t)(2 * y) * in[c].w + 2 * x;
        const uint16_t* b = a + in[c].w;
        out[c].v[(size_t)y * w + x] = (uint16_t)((a[0] + a[1] + b[0] + b[1] + 2) / 4);
      }
  }
  return 1;
}

// UD_DOWN=lanczos (a measurement for development): the planes made half as large by Lanczos 3 instead (12 taps,
// rounded and held to the codes of 10 bits)
static double Lanczos3(double x)
{
  x = fabs(x);
  if (x < 1e-9)
    return 1;
  if (x >= 3)
    return 0;
  const double px = M_PI * x;
  return 3 * sin(px) * sin(px / 3) / (px * px);
}
static int HalfLanczos(const struct fid_plane* in, struct fid_plane* out)
{
  double w12[12];
  double sum = 0;
  for (int k = 0; k < 12; ++k)
    sum += w12[k] = Lanczos3((k - 5 - 0.5) / 2.0);
  for (int k = 0; k < 12; ++k)
    w12[k] /= sum;
  for (int c = 0; c < 3; ++c)
  {
    const int iw = in[c].w, ih = in[c].h, w = iw / 2, h = ih / 2;
    float* tmp = malloc((size_t)w * ih * sizeof(float));
    out[c].w = w;
    out[c].h = h;
    out[c].v = malloc((size_t)w * h * 2);
    if (!tmp || !out[c].v)
      return 0;
    for (int y = 0; y < ih; ++y)
      for (int x = 0; x < w; ++x)
      {
        double s = 0;
        for (int k = 0; k < 12; ++k)
        {
          int j = 2 * x - 5 + k;
          j = j < 0 ? 0 : j >= iw ? iw - 1 : j;
          s += w12[k] * in[c].v[(size_t)y * iw + j];
        }
        tmp[(size_t)y * w + x] = (float)s;
      }
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
      {
        double s = 0;
        for (int k = 0; k < 12; ++k)
        {
          int j = 2 * y - 5 + k;
          j = j < 0 ? 0 : j >= ih ? ih - 1 : j;
          s += w12[k] * tmp[(size_t)j * w + x];
        }
        const long v = lround(s);
        out[c].v[(size_t)y * w + x] = (uint16_t)(v < 0 ? 0 : v > 1023 ? 1023 : v);
      }
    free(tmp);
  }
  return 1;
}

// --- Delta E ITP (ITU-R BT.2124) on the light of the display
static double PqEotf(double v) // PQ signal to cd/m2
{
  const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128, c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32,
               c3 = 2392.0 / 4096 * 32;
  v = v < 0 ? 0 : v > 1 ? 1 : v;
  const double p = pow(v, 1 / m2);
  const double n = p - c1 > 0 ? p - c1 : 0;
  return 10000.0 * pow(n / (c2 - c3 * p), 1 / m1);
}
static double PqOetf(double l) // cd/m2 to PQ signal
{
  const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128, c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32,
               c3 = 2392.0 / 4096 * 32;
  const double y = pow((l < 0 ? 0 : l) / 10000.0, m1);
  return pow((c1 + c2 * y) / (1 + c3 * y), m2);
}
// the ICtCp of a pixel of the output (sdr: BT.1886 with a black of 0 and this white, in BT.709; else PQ, BT.2020),
// as I, T (Ct / 2) and P
static void Itp(const float* rgb, int sdr, double white, float* out)
{
  double lin[3];
  if (sdr)
  {
    double v[3];
    for (int k = 0; k < 3; ++k)
    {
      const double s = rgb[k] < 0 ? 0 : rgb[k] > 1 ? 1 : rgb[k];
      v[k] = white * pow(s, 2.4);
    }
    // BT.709 to BT.2020 (ITU-R BT.2087)
    lin[0] = 0.6274 * v[0] + 0.3293 * v[1] + 0.0433 * v[2];
    lin[1] = 0.0691 * v[0] + 0.9195 * v[1] + 0.0114 * v[2];
    lin[2] = 0.0164 * v[0] + 0.0880 * v[1] + 0.8956 * v[2];
  }
  else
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
static float* ToItp(const float* rgba, int sdr, double white)
{
  float* itp = malloc(NPIX * 3 * sizeof(float));
  if (!itp)
    return NULL;
  for (size_t i = 0; i < NPIX; ++i)
    Itp(rgba + i * 4, sdr, white, itp + i * 3);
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
  // the bin at which a tenth of the pixels are at or above it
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
};
static struct deitp DeltaItp(const float* truth, const unsigned char* edges, const float* rgba, int sdr, double white)
{
  enum { BINS = 100000 }; // of 0.001 up to 100
  static unsigned long long hist[BINS];
  memset(hist, 0, sizeof hist);
  double sum = 0, esum = 0, max = 0;
  size_t en = 0;
  for (size_t i = 0; i < NPIX; ++i)
  {
    float t[3];
    Itp(rgba + i * 4, sdr, white, t);
    const double di = t[0] - truth[i * 3], dt = t[1] - truth[i * 3 + 1], dp = t[2] - truth[i * 3 + 2];
    const double d = 720.0 * sqrt(di * di + dt * dt + dp * dp);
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
  while (p < BINS - 1 && n + hist[p] < NPIX * 95 / 100)
    n += hist[p++];
  return (struct deitp){sum / NPIX, en ? esum / en : 0, p / 1000.0, max};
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

struct drawn
{
  int ok, upscaled, uncomposed, failed, composed;
};
// draws the layers whole onto the whole 3840x2160 target, reads the picture back into out (RGBA floats)
static struct drawn DrawAt(struct dvbridge_renderer* r, pl_gpu gpu, struct layers* l, const struct fid_picture* p,
                           double later, float* out)
{
  struct drawn d = {0};
  const double pts = p->bl_pts / 1000.0 + later, elPts = l->noel ? NAN : pts;
  const struct dvbridge_view view = {0, 0, (float)l->bl.w, (float)l->bl.h, 0, 0, W, H};
  d.ok = dvbridge_render_hdr10(r, &l->b.frame, p->meta, p->meta_size, pts, elPts, view, W, H);
  d.upscaled = dvbridge_render_upscaled(r);
  d.uncomposed = dvbridge_render_upscaler_uncomposed(r);
  d.failed = dvbridge_render_upscaler_failed(r);
  d.composed = dvbridge_render_composed(r);
  pl_tex tex = d.ok ? dvbridge_render_hdr10_texture(r) : NULL;
  const GLuint id = tex ? pl_opengl_unwrap(gpu, tex, NULL, NULL, NULL) : 0;
  d.ok = d.ok && id && tex->params.w == W && tex->params.h == H && ReadFloatTexture(id, W, H, out);
  return d;
}

static struct drawn Draw(struct dvbridge_renderer* r, pl_gpu gpu, struct layers* l, const struct fid_picture* p,
                         float* out)
{
  return DrawAt(r, gpu, l, p, 0, out);
}

// UD_PLAIN=1 (a measurement for development, no check): the base layer drawn as a plain HDR10 picture (PQ, BT.2020,
// limited range) as it is, by dvbridge_render_plain()
static int DrawPlain(struct dvbridge_renderer* r, pl_gpu gpu, struct layers* l, float* out)
{
  const struct pl_frame* el = l->b.frame.enhancement_layer;
  l->b.frame.enhancement_layer = NULL;
  struct dvbridge_plain plain = {0};
  plain.max_luma = 1000;
  plain.min_luma = 0.005f;
  const struct dvbridge_view view = {0, 0, (float)l->bl.w, (float)l->bl.h, 0, 0, W, H};
  int ok = dvbridge_render_plain(r, &l->b.frame, &plain, view, W, H);
  l->b.frame.enhancement_layer = el;
  pl_tex tex = ok ? dvbridge_render_hdr10_texture(r) : NULL;
  const GLuint id = tex ? pl_opengl_unwrap(gpu, tex, NULL, NULL, NULL) : 0;
  return ok && id && ReadFloatTexture(id, W, H, out);
}

static size_t Differ(const float* a, const float* b)
{
  size_t n = 0;
  for (size_t i = 0; i < NPIX; ++i)
    n += memcmp(a + i * 4, b + i * 4, 3 * sizeof(float)) != 0;
  return n;
}

static int SetMapping(struct dvbridge_renderer* r, int map, struct dvbridge_hdr10_mapping* m)
{
  memset(m, 0, sizeof(*m));
  if (map == 1)
  {
    m->enabled = true;
    m->peak = 1000;
    m->gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
    m->curve = DVBRIDGE_HDR10_CURVE_SPLINE;
    m->target = DVBRIDGE_HDR10_TARGET_HDR10;
    dvbridge_hdr10_mapping_set_trims(m, DVBRIDGE_TRIM_PASS_HDR_DEFAULT, false, DVBRIDGE_TRIM_PASS_HDR_DEFAULT);
  }
  else if (map == 2)
    *m = dvbridge_sdr_mapping(NULL);
  return dvbridge_render_hdr10_mapping(r, map ? m : NULL);
}

// UD_COST=1 (a measurement for development, no check): the half-size picture drawn without an upscaler and with each,
// for the cost: a line "mark <what> <lines>" before and after each draw, with the lines that a GL trace preloaded
// into the process (its file in GLTRACE) has written by then, and the wall time of three draws of each (to glFinish(),
// nothing read back; another picture time each, so that none is taken from what was kept)
static long TraceLines(void)
{
  const char* path = getenv("GLTRACE");
  FILE* f = path ? fopen(path, "r") : NULL;
  if (!f)
    return -1;
  long n = 0;
  for (int c; (c = fgetc(f)) != EOF;)
    n += c == '\n';
  fclose(f);
  return n;
}
static double Now(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}
static void Cost(struct dvbridge_renderer* r, struct layers* l, const struct fid_picture* p, const char* name,
                 double* later)
{
  const double pts = p->bl_pts / 1000.0;
  const struct dvbridge_view view = {0, 0, (float)l->bl.w, (float)l->bl.h, 0, 0, W, H};
  // (the first draw makes the programs)
  *later += 1;
  dvbridge_render_hdr10(r, &l->b.frame, p->meta, p->meta_size, pts + *later, l->noel ? NAN : pts + *later, view, W, H);
  glFinish();
  printf("mark %s-begin %ld\n", name, TraceLines());
  *later += 1;
  const int ok = dvbridge_render_hdr10(r, &l->b.frame, p->meta, p->meta_size, pts + *later,
                                       l->noel ? NAN : pts + *later, view, W, H);
  glFinish();
  printf("mark %s-end %ld (drawn %d, upscaled %d)\n", name, TraceLines(), ok, dvbridge_render_upscaled(r));
  double ms[3];
  for (int i = 0; i < 3; ++i)
  {
    *later += 1;
    const double t0 = Now();
    dvbridge_render_hdr10(r, &l->b.frame, p->meta, p->meta_size, pts + *later, l->noel ? NAN : pts + *later, view, W,
                          H);
    glFinish();
    ms[i] = Now() - t0;
  }
  const double lo = fmin(ms[0], fmin(ms[1], ms[2])), hi = fmax(ms[0], fmax(ms[1], ms[2]));
  printf("cost: %s %-24s median %.1f ms (%.1f to %.1f)\n", g_case, name, ms[0] + ms[1] + ms[2] - lo - hi, lo, hi);
  fflush(stdout);
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc != 4)
    return 2;
  const char* dir = argv[1];
  g_case = argv[2];
  const char* spec = argv[3];
  const char* maps = getenv("UD_MAPS") && *getenv("UD_MAPS") ? getenv("UD_MAPS") : "0,1,2";
  const char* methods = getenv("UD_METHODS") && *getenv("UD_METHODS") ? getenv("UD_METHODS") : "1,2,3,4,5,6,7";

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
  const int noel = !fid || envi("UD_NOEL", 0);
  struct fid_plane hbl[3], hel[3];
  const int lz = getenv("UD_DOWN") && !strcmp(getenv("UD_DOWN"), "lanczos");
  if (p.bl[0].w != W || p.bl[0].h != H || !(lz ? HalfLanczos : HalfBox)(p.bl, hbl) ||
      (!noel && !(lz ? HalfLanczos : HalfBox)(p.el, hel)))
  {
    printf("FAIL: load: %s: not a 3840x2160 picture, or not made half as large\nFAILED: 1 failed\n", g_case);
    return 1;
  }
  struct layers whole, half;
  if (!Import(gl->gpu, p.bl, p.bl_loc, noel ? NULL : p.el, p.el_loc, &whole) ||
      !Import(gl->gpu, hbl, p.bl_loc, noel ? NULL : hel, p.el_loc, &half))
  {
    printf("FAIL: load: %s: not uploaded or not imported\nFAILED: 1 failed\n", g_case);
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
    Check(loaded && ups[u].num_hooks > 0, "load", "%s from %s (%s)", dvbridge_upscale_name(u), dir, loaded ? "loaded" : why);
    if (loaded && !first && dvbridge_upscale_for_dolby_vision(u))
      first = u;
  }
  if (!first)
  {
    printf("FAIL: load: %s: no upscaler for Dolby Vision among those asked for\nFAILED: %d failed\n", g_case,
           g_failures + 1);
    return 1;
  }

  float* truth = malloc(NPIX * 16);
  float* out = malloc(NPIX * 16);
  float* lanczos = malloc(NPIX * 16);
  if (!truth || !out || !lanczos)
    return 1;
  struct drawn d;

  if (envi("UD_COST", 0))
  {
    const int map = atoi(maps);
    struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(gl->gpu, log);
    struct dvbridge_hdr10_mapping m;
    if (!r || !SetMapping(r, map, &m))
      return 1;
    double later = 0;
    Cost(r, &half, &p, "Lanczos 3", &later);
    for (int u = 1; u < DVBRIDGE_UPSCALE_COUNT; ++u)
    {
      if (!ups[u].num_hooks || !dvbridge_upscale_for_dolby_vision(u))
        continue;
      dvbridge_render_set_upscaler(r, &ups[u]);
      Cost(r, &half, &p, dvbridge_upscale_name(u), &later);
    }
    dvbridge_render_set_upscaler(r, NULL);
    printf("COST-DONE\n");
    fflush(stdout);
    _Exit(0);
  }

  // --- native and half, for each mapping
  for (int map = 0; map <= 2; ++map)
  {
    if (!Wants(maps, map) || !(WantsCheck("native") || WantsCheck("half")))
      continue;
    struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(gl->gpu, log);
    struct dvbridge_hdr10_mapping m;
    if (!r || !SetMapping(r, map, &m))
    {
      Check(0, "mapping", "map %d not taken", map);
      continue;
    }
    const int sdr = map == 2;
    const double white = sdr ? m.peak : 0;
    dvbridge_render_set_upscaler(r, NULL);
    d = Draw(r, gl->gpu, &whole, &p, truth);
    Check(d.ok && d.composed == DVBRIDGE_COMPOSED_CCM, "whole", "map %d: drawn %d, composed %d (CCM %d)", map, d.ok,
          d.composed, DVBRIDGE_COMPOSED_CCM);
    if (!d.ok)
    {
      dvbridge_renderer_destroy(r);
      continue;
    }
    if (WantsCheck("native"))
    {
      dvbridge_render_set_upscaler(r, &ups[first]);
      d = Draw(r, gl->gpu, &whole, &p, out);
      const size_t n = d.ok ? Differ(out, truth) : NPIX;
      Check(d.ok && n == 0 && !d.uncomposed && !d.failed && d.composed == DVBRIDGE_COMPOSED_CCM, "native",
            "map %d, %s set, the picture at its own size: drawn %d, %zu pixels not the bytes drawn without it, "
            "uncomposed %d, failed %d, composed %d", map, dvbridge_upscale_name(first), d.ok, n, d.uncomposed,
            d.failed, d.composed);
    }
    if (WantsCheck("half"))
    {
      float* itp = ToItp(truth, sdr, white);
      unsigned char* edges = itp ? Edges(itp) : NULL;
      if (!edges)
        return 1;
      dvbridge_render_set_upscaler(r, NULL);
      d = Draw(r, gl->gpu, &half, &p, lanczos);
      Check(d.ok && !d.upscaled && d.composed == DVBRIDGE_COMPOSED_CCM, "half-lanczos",
            "map %d, half as large, no upscaler: drawn %d, upscaled %d, composed %d", map, d.ok, d.upscaled, d.composed);
      const struct deitp dl = DeltaItp(itp, edges, lanczos, sdr, white);
      printf("deitp: %s map %d %-24s mean %.4f edges %.4f p95 %.3f max %.2f\n", g_case, map, "Lanczos 3", dl.mean,
             dl.edges, dl.p95, dl.max);
      for (int u = 1; u < DVBRIDGE_UPSCALE_COUNT; ++u)
      {
        if (!ups[u].num_hooks)
          continue;
        dvbridge_render_set_upscaler(r, &ups[u]);
        d = Draw(r, gl->gpu, &half, &p, out);
        if (!dvbridge_upscale_for_dolby_vision(u))
        {
          const size_t n = d.ok ? Differ(out, lanczos) : NPIX;
          Check(d.ok && !d.upscaled && !d.uncomposed && !d.failed && d.composed == DVBRIDGE_COMPOSED_CCM && n == 0,
                "half-refused", "map %d, %s, not one for Dolby Vision: drawn %d, upscaled %d, uncomposed %d, failed "
                "%d, composed %d, %zu pixels not those of Lanczos 3", map, dvbridge_upscale_name(u), d.ok, d.upscaled,
                d.uncomposed, d.failed, d.composed, n);
          continue;
        }
        const size_t n = d.ok ? Differ(out, lanczos) : 0;
        Check(d.ok && d.upscaled && !d.uncomposed && !d.failed && d.composed == DVBRIDGE_COMPOSED_CCM && n > NPIX / 100,
              "half-upscaled", "map %d, %s: drawn %d, upscaled %d, uncomposed %d, failed %d, composed %d, %zu pixels "
              "not those of Lanczos 3", map, dvbridge_upscale_name(u), d.ok, d.upscaled, d.uncomposed, d.failed,
              d.composed, n);
        if (!d.ok)
          continue;
        const struct deitp du = DeltaItp(itp, edges, out, sdr, white);
        printf("deitp: %s map %d %-24s mean %.4f edges %.4f p95 %.3f max %.2f\n", g_case, map,
               dvbridge_upscale_name(u), du.mean, du.edges, du.p95, du.max);
        Check(du.mean <= dl.mean + 0.01 && du.edges < dl.edges, "half-fidelity",
              "map %d, %s against Lanczos 3, Delta E ITP from the whole picture: mean %.4f against %.4f (at most "
              "+0.01), edges %.4f against %.4f (nearer)", map, dvbridge_upscale_name(u), du.mean, dl.mean, du.edges,
              dl.edges);
      }
      free(itp);
      free(edges);
    }
    dvbridge_render_set_upscaler(r, NULL);
    dvbridge_renderer_destroy(r);
  }

  if (envi("UD_PLAIN", 0))
  {
    struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(gl->gpu, log);
    if (!DrawPlain(r, gl->gpu, &whole, truth) || !DrawPlain(r, gl->gpu, &half, lanczos))
      return 1;
    float* itp = ToItp(truth, 0, 0);
    unsigned char* edges = itp ? Edges(itp) : NULL;
    if (!edges)
      return 1;
    const struct deitp dl = DeltaItp(itp, edges, lanczos, 0, 0);
    printf("plain: %s %-24s mean %.4f edges %.4f p95 %.3f max %.2f\n", g_case, "Lanczos 3", dl.mean, dl.edges, dl.p95,
           dl.max);
    for (int u = 1; u < DVBRIDGE_UPSCALE_COUNT; ++u)
    {
      if (!ups[u].num_hooks)
        continue;
      dvbridge_render_set_upscaler(r, &ups[u]);
      if (!DrawPlain(r, gl->gpu, &half, out) || !dvbridge_render_upscaled(r))
        return 1;
      const struct deitp du = DeltaItp(itp, edges, out, 0, 0);
      printf("plain: %s %-24s mean %.4f edges %.4f p95 %.3f max %.2f\n", g_case, dvbridge_upscale_name(u), du.mean,
             du.edges, du.p95, du.max);
    }
    free(itp);
    free(edges);
    dvbridge_render_set_upscaler(r, NULL);
    dvbridge_renderer_destroy(r);
  }

  // --- libplacebo's reshaping: the upscaler draws nothing
  if (WantsCheck("legacy"))
  {
    struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(gl->gpu, log);
    dvbridge_render_use_ccm_composer(r, false);
    d = Draw(r, gl->gpu, &half, &p, lanczos);
    Check(d.ok && d.composed == DVBRIDGE_COMPOSED_RESHAPING, "legacy-alone",
          "half as large, reshaping, no upscaler: drawn %d, composed %d (reshaping %d)", d.ok, d.composed,
          DVBRIDGE_COMPOSED_RESHAPING);
    dvbridge_render_set_upscaler(r, &ups[first]);
    d = Draw(r, gl->gpu, &half, &p, out);
    const size_t n = d.ok ? Differ(out, lanczos) : NPIX;
    Check(d.ok && !d.upscaled && !d.uncomposed && !d.failed && d.composed == DVBRIDGE_COMPOSED_RESHAPING && n == 0,
          "legacy-not-upscaled", "half as large, reshaping, %s set: drawn %d, upscaled %d, uncomposed %d, failed %d, "
          "composed %d, %zu pixels not the bytes drawn without it", dvbridge_upscale_name(first), d.ok, d.upscaled,
          d.uncomposed, d.failed, d.composed, n);
    dvbridge_render_set_upscaler(r, NULL);
    dvbridge_renderer_destroy(r);
  }

  // --- a picture that the composer refuses (film grain to apply to its base layer: none here, its parameters all 0,
  // so that the picture is the same with or without it): drawn again without the upscaler
  if (WantsCheck("uncomposed"))
  {
    half.b.frame.film_grain.type = PL_FILM_GRAIN_AV1;
    struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(gl->gpu, log);
    d = Draw(r, gl->gpu, &half, &p, lanczos);
    Check(d.ok && d.composed == DVBRIDGE_COMPOSED_RESHAPING, "uncomposed-alone",
          "half as large, refused by the composer, no upscaler: drawn %d, composed %d (reshaping %d)", d.ok, d.composed,
          DVBRIDGE_COMPOSED_RESHAPING);
    dvbridge_render_set_upscaler(r, &ups[first]);
    d = Draw(r, gl->gpu, &half, &p, out);
    const size_t n = d.ok ? Differ(out, lanczos) : NPIX;
    Check(d.ok && !d.upscaled && d.uncomposed && d.failed && d.composed == DVBRIDGE_COMPOSED_RESHAPING && n == 0,
          "uncomposed-redrawn", "half as large, refused by the composer, %s set: drawn %d, upscaled %d, uncomposed %d, "
          "failed %d, composed %d, %zu pixels not the bytes drawn without it", dvbridge_upscale_name(first), d.ok,
          d.upscaled, d.uncomposed, d.failed, d.composed, n);
    // and the next picture (the same layers a picture later: drawn, not taken from what was kept): without it
    d = DrawAt(r, gl->gpu, &half, &p, 1.0 / 24, out);
    Check(d.ok && !d.upscaled && d.uncomposed && d.failed && Differ(out, lanczos) == 0, "uncomposed-after",
          "the next picture: drawn %d, upscaled %d, uncomposed %d, failed %d", d.ok, d.upscaled, d.uncomposed,
          d.failed);
    dvbridge_render_set_upscaler(r, NULL);
    dvbridge_renderer_destroy(r);
    half.b.frame.film_grain.type = PL_FILM_GRAIN_NONE;
  }

  for (int u = 1; u < DVBRIDGE_UPSCALE_COUNT; ++u)
    dvbridge_upscale_free(&ups[u]);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  fflush(stdout);
  _Exit(g_failures ? 1 : 0);
}
