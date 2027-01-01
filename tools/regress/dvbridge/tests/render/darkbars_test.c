// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the black bars inside a picture whose metadata do not
// say them (dvbridge_darkbars.h, dvbridge_render_set_dark_bars()), on a display with a black of its own.
//
// A film of 2.39:1 in a picture of 3840x2160 made here (P010, PQ, limited range): bars of 276 rows at code 64 with noise
// of up to two codes, a logo of 200 cd/m2 in the upper one, and between them a picture with greys, colours and black. Its
// RPU is the profile 8.1 RPU of the inputs with an identity composer, and no level 5 block unless a case says so.
//   - Low-Latency to a display whose black is 0.05 cd/m2: without the bars told, their rows come out at the code of
//     that black, computed here from SMPTE ST 2084 (what is corrected); with them told, at code 256, black; the logo and
//     everything between the bars are the same floats either way. The same with a level 5 block, whose rows are at 256
//     whatever is told; in a picture of 1920x1080 scaled up, and in one drawn through a view; after a 3D LUT that takes
//     black elsewhere; and in a picture drawn again with other bars (a pause). With a display black of 0 and in standard
//     output, telling them changes nothing.
//   - HDR10 mapped to the display (dvbridge_render_hdr10()), the same: into the texture, as 10-bit codes, with a LUT,
//     scaled down, and in the form of a framebuffer whose rows are upside down.
//   - The bars found: the pictures measured by dvbridge_measure.c on the GPU and given to dvbridge_darkbars.h, which
//     takes the bars after three of them over two seconds, not from a dark scene, a line of text on black or a picture
//     with one bright thing; makes them narrower with the first picture that is lit across them; widens them again only
//     after a minute, and not after the second time. And which pictures it asks for.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED: <n> failed". Usage: darkbars_test <profile8.meta>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_darkbars.h"
#include "dvbridge_gl_frame.h"
#include "dvbridge_gl_pack.h"
#include "dvbridge_lut.h"
#include "dvbridge_measure.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "pack_sources.h"

#define W 3840
#define H 2160
#define BAR 276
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
static int code10_of(double nits) { return (int)floor(64.0 + 876.0 * pq_of(nits) + 0.5); }

struct picture
{
  int w, h;
  GLuint tex[2];
  struct dvbridge_gl_frame frame;
};

enum kind
{
  FILM, // the film between its bars, with a logo in the upper one
  FULL, // the same picture over the whole frame
  DARK, // the bars, and a scene of black with one lamp in it
  TEXT, // a line of text across a black frame
  LOWER, // a scene of 1.90:1: bars of 69 rows
  OFF, // all of it black
};

// the 10-bit code of the luma of a picture at a place of a frame of W x H
static int Code(enum kind kind, int x, int y)
{
  const int noise = (x * 7 + y * 13) % 5 - 2;
  const int bar = kind == FILM || kind == DARK ? BAR : kind == LOWER ? 69 : 0;
  if (kind == OFF)
    return 64;
  if (kind == TEXT)
    return y >= H / 2 - 20 && y < H / 2 + 20 && x % 120 < 90 ? code10_of(200.0) : 64;
  if (y < bar || y >= H - bar)
    return kind == FILM && x >= 200 && x < 500 && y >= 100 && y < 180 ? code10_of(200.0) : 64 + (noise > 0 ? noise : 0);
  if (kind == DARK)
    return x >= 1000 && x < 1200 && y >= 900 && y < 1100 ? code10_of(100.0) : 64;
  // columns of black, 0.005 to 1000 cd/m2 and black again
  static const double nits[] = {0.0, 0.005, 0.05, 0.5, 5.0, 50.0, 100.0, 203.0, 500.0, 1000.0, 20.0, 1.0, 0.1, 10.0, 2.0, 0.0};
  return code10_of(nits[x / 240 < 16 ? x / 240 : 15]);
}

static int Make(struct picture* p, pl_gpu gpu, enum kind kind, int w, int h)
{
  const int step = W / w;
  uint16_t* y = malloc((size_t)w * h * 2);
  uint16_t* uv = malloc((size_t)w * h);
  if (!y || !uv)
    return 0;
  for (int r = 0; r < h; ++r)
    for (int x = 0; x < w; ++x)
      y[(size_t)r * w + x] = (uint16_t)(Code(kind, x * step, r * step) << 6);
  for (size_t i = 0; i < (size_t)w * h / 2; ++i)
    uv[i] = (uint16_t)(512 << 6);
  p->w = w;
  p->h = h;
  glGenTextures(2, p->tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  for (int i = 0; i < 2; ++i)
  {
    glBindTexture(GL_TEXTURE_2D, p->tex[i]);
    if (i)
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822C /* RG16 */, w / 2, h / 2, 0, GL_RG, GL_UNSIGNED_SHORT, uv);
    else
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /* R16 */, w, h, 0, GL_RED, GL_UNSIGNED_SHORT, y);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  free(y);
  free(uv);
  const struct dvbridge_gl_plane planes[3] = {{p->tex[0], w, h}, {p->tex[1], w / 2, h / 2}, {0, 0, 0}};
  const GLenum e = glGetError();
  if (e != GL_NO_ERROR)
    printf("picture %d: GL error 0x%x\n", kind, e);
  return e == GL_NO_ERROR &&
         dvbridge_gl_frame_import(&p->frame, gpu, DVBRIDGE_P010, w, h, planes, AVCHROMA_LOC_TOPLEFT);
}
static void Unmake(struct picture* p)
{
  dvbridge_gl_frame_release(&p->frame);
  glDeleteTextures(2, p->tex);
}

// the RPU: an identity composer, a scene of 1000 cd/m2; bars: its level 5 block, or none
static void* Rpu(const void* in, size_t bytes, int bars)
{
  void* m = malloc(bytes);
  memcpy(m, in, bytes);
  AVDOVIMetadata* md = m;
  const AVDOVIRpuDataHeader* hd = av_dovi_get_header(md);
  AVDOVIDataMapping* mp = av_dovi_get_mapping(md);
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
  av_dovi_get_color(md)->source_max_pq = (uint16_t)floor(pq_of(1000.0) * 4095.0 + 0.5);
  int blocks = 0;
  for (int i = 0; i < md->num_ext_blocks; ++i)
  {
    AVDOVIDmData* e = av_dovi_get_ext(md, i);
    if (e->level == 1)
    {
      e->l1.min_pq = 0;
      e->l1.avg_pq = (uint16_t)floor(pq_of(20.0) * 4095.0 + 0.5);
      e->l1.max_pq = (uint16_t)floor(pq_of(1000.0) * 4095.0 + 0.5);
    }
    else if (e->level == 5)
    {
      if (!bars)
        continue;
      e->l5.left_offset = e->l5.right_offset = 0;
      e->l5.top_offset = e->l5.bottom_offset = (uint16_t)bars;
      bars = 0;
    }
    if (blocks != i)
      memmove(av_dovi_get_ext(md, blocks), e, md->ext_block_size);
    ++blocks;
  }
  md->num_ext_blocks = blocks;
  if (bars)
  {
    AVDOVIDmData* e = av_dovi_get_ext(md, md->num_ext_blocks++);
    memset(e, 0, md->ext_block_size);
    e->level = 5;
    e->l5.top_offset = e->l5.bottom_offset = (uint16_t)bars;
  }
  return m;
}

static struct dvbridge_hdr10_mapping Mapping(float black, bool hdr10)
{
  struct dvbridge_hdr10_mapping m = {0};
  m.enabled = true;
  m.peak = 1000.0f;
  m.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
  m.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
  m.black = black;
  if (hdr10)
    m.target = DVBRIDGE_HDR10_TARGET_HDR10;
  return m;
}

// the red, green and blue of a texture of w x h, its first row first
static int Read(pl_gpu gpu, pl_tex t, int w, int h, float* out)
{
  const GLuint gt = t ? pl_opengl_unwrap(gpu, t, NULL, NULL, NULL) : 0;
  if (!gt)
    return 0;
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gt, 0);
  while (glGetError() != GL_NO_ERROR)
    ;
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, out);
  int ok = glGetError() == GL_NO_ERROR;
  uint32_t* packed = ok ? NULL : malloc((size_t)w * h * 4);
  if (packed) // the 10-bit codes of a framebuffer
  {
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, packed);
    ok = glGetError() == GL_NO_ERROR;
    for (size_t i = 0; ok && i < (size_t)w * h; ++i)
      for (int c = 0; c < 4; ++c)
        out[i * 4 + c] = c == 3 ? (packed[i] >> 30) / 3.0f : (packed[i] >> (10 * c) & 1023) / 1023.0f;
    free(packed);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  return ok;
}

static double Luma(const float* p) { return 0.2627 * p[0] + 0.6780 * p[1] + 0.0593 * p[2]; }
static int Code12(const float* p) { return (int)floor(256.0 + 3504.0 * Luma(p) + 0.5); }
static bool Logo(int x, int y) { return x >= 190 && x < 510 && y >= 90 && y < 190; }

// how many pixels of the bars, without the logo and the rows next to the film (scaled), are not at a code of 12 bits
static long BarsNot(const float* p, int code, int bar, int near)
{
  long n = 0;
  for (int y = 0; y < H; ++y)
    if (y < bar - near || y >= H - bar + near)
      for (int x = 0; x < W; ++x)
        n += !Logo(x, y) && Code12(p + ((size_t)y * W + x) * 4) != code;
  return n;
}
// how many pixels of the film, and of a logo in its bar, are not the same in two pictures, to the bit
static long FilmNot(const float* a, const float* b, int bar, int near, bool logo)
{
  long n = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
      if ((y >= bar + near && y < H - bar - near) || (logo && x >= 210 && x < 490 && y >= 110 && y < 170))
        n += memcmp(a + ((size_t)y * W + x) * 4, b + ((size_t)y * W + x) * 4, 12) != 0;
  return n;
}

static const char CUBE[] = "LUT_3D_SIZE 2\n0.1 0.1 0.1\n1 0.1 0.1\n0.1 1 0.1\n1 1 0.1\n0.1 0.1 1\n1 0.1 1\n0.1 1 1\n1 1 1\n";

static int Draw(pl_gpu gpu, struct dvbridge_renderer* r, const struct picture* p, const void* rpu, size_t bytes,
                double pts, struct dvbridge_geometry g, const unsigned bars[4], float* out)
{
  dvbridge_render_set_dark_bars(r, bars);
  return dvbridge_render_rgb(r, &p->frame.frame, rpu, bytes, pts, pts, g) &&
         Read(gpu, dvbridge_render_texture(r), W, H, out);
}
static int DrawHdr10(pl_gpu gpu, struct dvbridge_renderer* r, const struct picture* p, const void* rpu, size_t bytes,
                     struct dvbridge_view v, int w, int h, const unsigned bars[4], float* out)
{
  dvbridge_render_set_dark_bars(r, bars);
  return dvbridge_render_hdr10(r, &p->frame.frame, rpu, bytes, 0.0, 0.0, v, w, h) &&
         Read(gpu, dvbridge_render_hdr10_texture(r), w, h, out);
}

// ---------------------------------------------------------------------------------------------- the decision
struct seen
{
  struct dvbridge_darkbars* d;
  int results, changes;
};
static void Seen(const struct dvbridge_measured_raw* raw, uint64_t tag, void* context)
{
  struct seen* s = context;
  if (tag != s->d->video)
    return;
  ++s->results;
  s->changes += dvbridge_darkbars_result(s->d, raw, raw->pts);
}
// a picture measured on the GPU and given to the decision; -1: it was not measured
static int Measure(struct dvbridge_measure* m, struct dvbridge_darkbars* d, const struct picture* p, double t)
{
  const int window[2] = {0, p->w / 2};
  struct seen s = {d, 0, 0};
  dvbridge_darkbars_asked(d, t);
  if (!dvbridge_measure_submit(m, p->tex[0], p->tex[1], p->w, p->h, window, t, d->video) ||
      !dvbridge_measure_wait(m, t, d->video, 20000000000ULL))
    return -1;
  dvbridge_measure_collect(m, Seen, &s);
  return s.results == 1 ? s.changes : -1;
}
static int Are(const struct dvbridge_darkbars* d, unsigned l, unsigned r, unsigned t, unsigned b)
{
  unsigned now[4];
  dvbridge_darkbars_now(d, d->video, now);
  return now[0] == l && now[1] == r && now[2] == t && now[3] == b;
}

// a measured picture made by hand: lit is how many of the bands of a row and of a column are above the black
static float g_rows[(size_t)H / 2 * DVBRIDGE_MEASURED_BANDS * 4], g_columns[(size_t)W / 2 * DVBRIDGE_MEASURED_COLUMN_BANDS];
static struct dvbridge_measured_raw Raw(int top, int bottom, int left, int right, int rows, int columns)
{
  const int bw = W / 2, bh = H / 2;
  for (int r = 0; r < bh; ++r)
    for (int b = 0; b < DVBRIDGE_MEASURED_BANDS; ++b)
      g_rows[(r * DVBRIDGE_MEASURED_BANDS + b) * 4 + 3] = r >= top && r < bh - bottom && b < rows ? 0.5f : 0.001f;
  for (int c = 0; c < bw; ++c)
    for (int b = 0; b < DVBRIDGE_MEASURED_COLUMN_BANDS; ++b)
      g_columns[c * DVBRIDGE_MEASURED_COLUMN_BANDS + b] = c >= left && c < bw - right && b < columns ? 0.5f : 0.001f;
  return (struct dvbridge_measured_raw){.blocks_w = bw, .blocks_h = bh, .window = {0, bw}, .rows = g_rows, .columns = g_columns};
}

static void Decision(void)
{
  struct dvbridge_darkbars d = {0};
  struct dvbridge_measured_raw film = Raw(138, 138, 0, 0, 16, 8);
  dvbridge_darkbars_video(&d, 7);
  dvbridge_darkbars_result(&d, &film, 0.0);
  dvbridge_darkbars_result(&d, &film, 0.5);
  dvbridge_darkbars_result(&d, &film, 1.0);
  Check(Are(&d, 0, 0, 0, 0), "three pictures in a second: not taken yet");
  Check(dvbridge_darkbars_result(&d, &film, 2.0) && Are(&d, 0, 0, 276, 276), "... and at two seconds: taken");
  unsigned other[4];
  Check(!dvbridge_darkbars_now(&d, 8, other), "they are of their video only");
  dvbridge_darkbars_video(&d, 8);
  Check(Are(&d, 0, 0, 0, 0), "another video starts without any");

  // what says nothing
  for (int k = 0; k < 6; ++k)
  {
    struct dvbridge_measured_raw raw = k == 0   ? Raw(138, 138, 0, 0, 11, 8) // not lit across
                                       : k == 1 ? Raw(138, 100, 0, 0, 16, 8) // one much wider than the other
                                       : k == 2 ? Raw(400, 400, 0, 0, 16, 8) // little is left between them
                                       : k == 3 ? Raw(3, 3, 0, 0, 16, 8) // too narrow
                                       : k == 4 ? Raw(540, 540, 960, 960, 16, 8) // black
                                                : Raw(138, 138, 0, 0, 16, 8);
    if (k == 5) // a row lit in four bands above the film: not its edge
      for (int b = 0; b < 4; ++b)
        g_rows[(60 * DVBRIDGE_MEASURED_BANDS + b) * 4 + 3] = 0.5f;
    memset(&d, 0, sizeof d);
    dvbridge_darkbars_video(&d, 9);
    for (int i = 0; i < 8; ++i)
      dvbridge_darkbars_result(&d, &raw, i);
    static const char* const what[] = {"a picture that is not lit across", "one bar much wider than the other",
                                       "a band in the middle of a black frame", "bars of six rows", "black",
                                       "something lit in a bar"};
    char text[120];
    snprintf(text, sizeof text, "%s: none taken", what[k]);
    Check(Are(&d, 0, 0, 0, 0), text);
  }

  // at the sides
  memset(&d, 0, sizeof d);
  dvbridge_darkbars_video(&d, 10);
  struct dvbridge_measured_raw pillar = Raw(0, 0, 240, 240, 16, 8);
  for (int i = 0; i < 4; ++i)
    dvbridge_darkbars_result(&d, &pillar, i);
  Check(Are(&d, 480, 480, 0, 0), "a film of 4:3: at the sides");

  // the narrowest of what was seen
  memset(&d, 0, sizeof d);
  dvbridge_darkbars_video(&d, 11);
  for (int i = 0; i < 3; ++i)
  {
    struct dvbridge_measured_raw raw = Raw(i == 1 ? 136 : 138, 138, 0, 0, 16, 8);
    dvbridge_darkbars_result(&d, &raw, i);
  }
  Check(Are(&d, 0, 0, 272, 276), "the narrowest of the pictures that they were taken from");

  // a film that opens to the whole frame, or to 1.90:1, and back
  memset(&d, 0, sizeof d);
  dvbridge_darkbars_video(&d, 12);
  double t = 0;
  struct dvbridge_measured_raw raw = Raw(138, 138, 0, 0, 16, 8);
  for (int i = 0; i < 4; ++i)
    dvbridge_darkbars_result(&d, &raw, t++);
  raw = Raw(34, 34, 0, 0, 16, 8);
  Check(dvbridge_darkbars_result(&d, &raw, t++) && Are(&d, 0, 0, 68, 68),
        "a scene of another format: narrower at once, to what it leaves");
  raw = Raw(138, 138, 0, 0, 16, 8);
  for (int i = 0; i < 12; ++i, t += 5)
    dvbridge_darkbars_result(&d, &raw, t);
  Check(Are(&d, 0, 0, 68, 68), "... and 55 seconds of the first format do not widen them");
  dvbridge_darkbars_result(&d, &raw, t);
  Check(Are(&d, 0, 0, 276, 276), "... a minute does");
  raw = Raw(0, 0, 0, 0, 16, 8);
  dvbridge_darkbars_result(&d, &raw, t += 5);
  Check(Are(&d, 0, 0, 0, 0), "a scene of the whole frame: none");
  raw = Raw(138, 138, 0, 0, 16, 8);
  for (int i = 0; i < 60; ++i)
    dvbridge_darkbars_result(&d, &raw, t += 5);
  Check(Are(&d, 0, 0, 0, 0), "... and after the second time never again");

  // which pictures are asked for
  memset(&d, 0, sizeof d);
  Check(!dvbridge_darkbars_wanted(&d, 0.0, true), "no video, nothing asked");
  dvbridge_darkbars_video(&d, 13);
  raw = Raw(0, 0, 0, 0, 16, 8);
  int asked = 0;
  for (int i = 0; i < 24 * 60 * 10; ++i)
    if (dvbridge_darkbars_wanted(&d, i / 24.0, i % 96 == 0))
    {
      dvbridge_darkbars_asked(&d, i / 24.0);
      dvbridge_darkbars_result(&d, &raw, i / 24.0);
      ++asked;
    }
  Check(asked >= 76 && asked <= 80, "ten minutes of a film without bars: one a second in the first, one every 30 s then");
  memset(&d, 0, sizeof d);
  dvbridge_darkbars_video(&d, 14);
  raw = Raw(138, 138, 0, 0, 16, 8);
  int cuts = 0, others = 0;
  for (int i = 0; i < 24 * 60 * 10; ++i)
    if (dvbridge_darkbars_wanted(&d, i / 24.0, i % 240 == 0))
    {
      dvbridge_darkbars_asked(&d, i / 24.0);
      dvbridge_darkbars_result(&d, &raw, i / 24.0);
      if (i >= 24 * 61)
        ++*(i % 240 ? &others : &cuts);
    }
  Check(cuts >= 52 && cuts <= 54 && others >= 52 && others <= 55,
        "... of one with bars: every cut (each 10 s here), and one every 5 s without");
  Check(dvbridge_darkbars_wanted(&d, 10.0, false), "a jump back asks at once");
  printf("asked: %d without bars; %d at cuts and %d others with them\n", asked, cuts, others);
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
  const size_t bytes = (size_t)ftell(f);
  fseek(f, 0, SEEK_SET);
  void* meta0 = aligned_alloc(64, (bytes + 63) / 64 * 64);
  if (fread(meta0, 1, bytes, f) != bytes)
    return 2;
  fclose(f);
  Decision();

  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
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

  // --- found on the GPU
  struct dvbridge_measure* m = dvbridge_measure_create();
  struct dvbridge_darkbars d = {0};
  dvbridge_darkbars_video(&d, 21);
  struct picture film = {0}, lit = {0}, dark = {0}, text = {0}, lower = {0}, off = {0};
  int ok = m != NULL;
  ok = ok & Make(&film, gl->gpu, FILM, W, H) & Make(&lit, gl->gpu, FULL, W, H) & Make(&dark, gl->gpu, DARK, W, H) &
       Make(&text, gl->gpu, TEXT, W, H) & Make(&lower, gl->gpu, LOWER, W, H) & Make(&off, gl->gpu, OFF, W, H);
  Check(ok, "the pictures made");
  for (int i = 0; i < 4; ++i)
    ok = ok && !Measure(m, &d, &dark, i) && !Measure(m, &d, &text, i + 0.25) && !Measure(m, &d, &off, i + 0.5);
  Check(ok && Are(&d, 0, 0, 0, 0), "measured: a dark scene, a line of text and black say nothing of bars");
  // (the logo is lit in the upper bar: that picture says nothing either; the scene of 1.90:1 has none)
  ok = !Measure(m, &d, &film, 5) && !Measure(m, &d, &film, 7) && !Measure(m, &d, &film, 9);
  Check(ok && Are(&d, 0, 0, 0, 0), "measured: nor a film with a logo in a bar");
  ok = !Measure(m, &d, &lower, 10) && !Measure(m, &d, &lower, 11) && Measure(m, &d, &lower, 12) == 1;
  Check(ok && Are(&d, 0, 0, 68, 68), "measured: the bars of 69 rows of a scene of 1.90:1, in blocks of two rows");
  Check(Measure(m, &d, &lit, 13) == 1 && Are(&d, 0, 0, 0, 0), "measured: a picture over the whole frame takes them back");
  dvbridge_measure_destroy(m);

  // --- Low-Latency
  float* a = malloc(N * 16);
  float* b = malloc(N * 16);
  if (!a || !b)
    return 1;
  const unsigned bars[4] = {0, 0, BAR, BAR};
  const int lifted = (int)floor(256.0 + 3504.0 * pq_of(0.05) + 0.5);
  void* none = Rpu(meta0, bytes, 0);
  void* level5 = Rpu(meta0, bytes, BAR);
  const struct dvbridge_geometry whole = {.source_width = W, .source_height = H, .width = W, .height = H};
  struct dvbridge_hdr10_mapping map = Mapping(0.05f, false);
  struct dvbridge_renderer* r = dvbridge_renderer_create(gl->gpu, log);
  Check(r && dvbridge_render_set_low_latency(r, &map), "Low-Latency to a display whose black is 0.05 cd/m2");
  ok = Draw(gl->gpu, r, &film, none, bytes, 0.0, whole, NULL, a);
  // (the noise of the bars is lifted with them: at least the display's black)
  long below = 0;
  for (size_t i = 0; ok && i < (size_t)W * (BAR - 2); ++i)
    below += Code12(a + i * 4) < lifted;
  printf("bars without the answer: code %d (the display's black is %d)\n", ok ? Code12(a) : -1, lifted);
  Check(ok && !below && BarsNot(a, 256, BAR, 0) > 0, "without the bars told, they are at the display's black");
  // the same picture drawn again (a pause), with the answer: not the one before
  ok = Draw(gl->gpu, r, &film, none, bytes, 0.0, whole, bars, b);
  printf("bars told: %ld pixels not at 256, %ld of the film not the same\n", BarsNot(b, 256, BAR, 0), FilmNot(a, b, BAR, 0, true));
  Check(ok && !BarsNot(b, 256, BAR, 0), "bars told: black, also in a picture drawn again");
  Check(ok && !FilmNot(a, b, BAR, 0, true), "... and the logo and the film are the same to the bit");
  // a scene that opens to the whole frame before it is measured: only what is black there
  ok = Draw(gl->gpu, r, &lit, none, bytes, 1.0, whole, NULL, a) && Draw(gl->gpu, r, &lit, none, bytes, 2.0, whole, bars, b);
  long wrong = 0, kept = 0;
  for (size_t y = 0; ok && y < BAR; ++y)
    for (size_t x = 0; x < W; ++x)
    {
      const float *p = a + (y * W + x) * 4, *q = b + (y * W + x) * 4;
      const bool black = Code(FULL, (int)x, (int)y) - 64 <= 0.02 * 876;
      kept += black && Code12(q) == 256;
      wrong += black ? Code12(q) != 256 : memcmp(p, q, 12) != 0;
    }
  printf("a scene over the whole frame: %ld black pixels, %ld wrong\n", kept, wrong);
  Check(ok && kept > 0 && !wrong && !FilmNot(a, b, BAR, 0, false), "a scene over the whole frame: nothing of its picture is lost");
  ok = Draw(gl->gpu, r, &film, level5, bytes, 3.0, whole, NULL, a);
  Check(ok && !BarsNot(a, 256, BAR, 0), "a level 5 block says the bars: black without the answer");
  // scaled up, and through a view
  struct picture small = {0};
  Check(Make(&small, gl->gpu, FILM, W / 2, H / 2), "the film in 1920x1080");
  const unsigned half[4] = {0, 0, BAR / 2, BAR / 2};
  const struct dvbridge_geometry up = {.source_width = W / 2, .source_height = H / 2, .width = W, .height = H};
  ok = Draw(gl->gpu, r, &small, none, bytes, 4.0, up, NULL, a) && Draw(gl->gpu, r, &small, none, bytes, 5.0, up, half, b);
  Check(ok && !BarsNot(b, 256, BAR, 8) && !FilmNot(a, b, BAR, 8, false), "scaled up from 1920x1080: the same");
  struct dvbridge_geometry zoom = whole;
  zoom.view[1] = 138;
  zoom.view[2] = W;
  zoom.view[3] = H - 138;
  ok = Draw(gl->gpu, r, &film, none, bytes, 6.0, zoom, NULL, a) && Draw(gl->gpu, r, &film, none, bytes, 7.0, zoom, bars, b);
  const int edge = (int)(138.0 * H / (H - 276));
  long bad = 0, same = 0;
  for (size_t y = 0; ok && y < H; ++y)
    for (size_t x = 600; x < W; ++x)
    {
      const float *p = a + (y * W + x) * 4, *q = b + (y * W + x) * 4;
      if (y + 8 < (size_t)edge || y >= (size_t)(H - edge) + 8)
        bad += Code12(q) != 256;
      else if (y >= (size_t)edge + 8 && y + 8 < (size_t)(H - edge))
        same += memcmp(p, q, 12) != 0;
    }
  printf("through a view: the edge at row %d, %ld and %ld wrong\n", edge, bad, same);
  Check(ok && !bad && !same, "through a view, the part of them that is drawn");
  // a 3D LUT that lights black
  char why[256] = "";
  struct dvbridge_lut* lut = dvbridge_lut_parse(CUBE, sizeof CUBE - 1, "dark.cube", (struct dvbridge_lut_range){0.0f, 255.0f}, why, sizeof why);
  dvbridge_render_set_lut(r, lut);
  ok = lut && Draw(gl->gpu, r, &film, none, bytes, 8.0, whole, NULL, a);
  Check(ok && Code12(a) > 256 + 300, "a 3D LUT that lights black: the bars come out lit");
  ok = Draw(gl->gpu, r, &film, none, bytes, 9.0, whole, bars, b);
  Check(ok && !BarsNot(b, 256, BAR, 0) && !FilmNot(a, b, BAR, 0, true), "... and told, black after it, the film the same");
  dvbridge_render_set_lut(r, NULL);
  // no black of the display, and standard output
  map.black = 0.0f;
  Check(dvbridge_render_set_low_latency(r, &map), "a display whose black is 0");
  ok = Draw(gl->gpu, r, &film, none, bytes, 10.0, whole, NULL, a) && Draw(gl->gpu, r, &film, none, bytes, 11.0, whole, bars, b);
  Check(ok && !memcmp(a, b, N * 16), "... nothing changes");
  dvbridge_renderer_destroy(r);
  r = dvbridge_renderer_create(gl->gpu, log);
  ok = r && Draw(gl->gpu, r, &film, none, bytes, 0.0, whole, NULL, a) && Draw(gl->gpu, r, &film, none, bytes, 1.0, whole, bars, b);
  Check(ok && !memcmp(a, b, N * 16), "nor in standard output");
  // standard output with the bars sent as the active area of a film that has none (dvbridge_render_set_measured_area()):
  // the picture is the same, and what is drawn over a bar takes that edge out of it
  struct dvbridge_gl_packer* packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  GLuint out = 0, fbo = 0;
  glGenTextures(1, &out);
  glBindTexture(GL_TEXTURE_2D, out);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, out, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  unsigned area[2][4] = {{0}};
  bool sent = packer != NULL, drawn[2] = {false, false};
  dvbridge_render_set_form(r, DVBRIDGE_L5_MEASURED, 0);
  for (int k = 0; sent && k < 2; ++k)
  {
    static const int box[4] = {1200, 1900, 2600, 2000}; // a line of text in the lower bar
    dvbridge_render_set_measured_area(r, bars);
    sent = Draw(gl->gpu, r, &film, none, bytes, 2.0 + k, whole, NULL, b);
    if (sent && !k)
      Check(!memcmp(a, b, N * 16), "the bars sent as the active area: the picture is the same to the bit, the logo in them too");
    dvbridge_render_set_cover_box(r, box, false);
    sent = sent && dvbridge_render_pack(r, packer, fbo, W, H, true, k ? DVBRIDGE_COVER_BOX : DVBRIDGE_COVER_NONE) &&
           dvbridge_sent_blocks(dvbridge_render_candidate(r), NULL, 0, area[k]) > 0;
    drawn[k] = sent && dvbridge_l5_expanded(dvbridge_render_candidate(r), area[k]);
    dvbridge_render_commit(r);
  }
  printf("active area sent: %u %u, and with a line of text in the lower bar %u %u\n", area[0][2], area[0][3], area[1][2], area[1][3]);
  Check(sent && area[0][2] == BAR && area[0][3] == BAR && !drawn[0], "... the display is told of them");
  Check(sent && area[1][2] == BAR && area[1][3] <= H - 2000 && drawn[1], "... and a line of text in the lower one takes its edge out");
  dvbridge_gl_packer_destroy(packer);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &out);
  dvbridge_renderer_destroy(r);

  // --- HDR10 mapped to the display
  r = dvbridge_renderer_create(gl->gpu, log);
  map = Mapping(0.05f, true);
  const struct dvbridge_view all = {0, 0, W, H, 0, 0, W, H};
  Check(r && dvbridge_render_hdr10_mapping(r, &map), "HDR10 mapped to a display whose black is 0.05 cd/m2");
  dvbridge_render_set_picture(r, 5); // a picture that is kept, and shown again while it is paused (told before each)
  ok = DrawHdr10(gl->gpu, r, &film, none, bytes, all, W, H, NULL, a);
  Check(ok && Code12(a) >= lifted, "without the bars told, they are at the display's black");
  dvbridge_render_set_picture(r, 5);
  ok = DrawHdr10(gl->gpu, r, &film, none, bytes, all, W, H, bars, b);
  Check(ok && !BarsNot(b, 256, BAR, 0) && !FilmNot(a, b, BAR, 0, true), "bars told: black, the film the same");
  Check(!dvbridge_render_reused(r), "... of a paused picture, drawn again for them");
  dvbridge_render_set_picture(r, 5);
  ok = DrawHdr10(gl->gpu, r, &film, none, bytes, all, W, H, bars, a);
  Check(ok && dvbridge_render_reused(r) && !memcmp(a, b, N * 16), "... and with the same bars, the one that is kept");
  dvbridge_render_set_lut(r, lut);
  ok = DrawHdr10(gl->gpu, r, &film, none, bytes, all, W, H, NULL, a) && DrawHdr10(gl->gpu, r, &film, none, bytes, all, W, H, bars, b);
  Check(ok && Code12(a) > 256 + 300 && !BarsNot(b, 256, BAR, 0) && !FilmNot(a, b, BAR, 0, true), "... and after a 3D LUT");
  dvbridge_render_set_lut(r, NULL);
  // on a smaller output, at a place of it, its rows upside down in the form of a framebuffer of 10 bits
  for (int flip = 0; flip < 2; ++flip)
  {
    const struct dvbridge_view place = {0, 0, W, H, 0, 100, 1920, 1080};
    const struct dvbridge_gl_copy_form form = {.levels = 1023.0f};
    ok = (!flip || dvbridge_render_hdr10_form(r, &form, true)) &&
         DrawHdr10(gl->gpu, r, &film, none, bytes, place, 1920, 1200, bars, a);
    // the rows of the output, first the top: 100 of nothing, 138 of a bar, 804 of the film, 138 and 20
    long lost = 0, grey = 0;
    for (int y = 104; ok && y < 1176; ++y)
      for (int x = 300; x < 1920; ++x)
      {
        const int row = flip ? 1199 - y : y;
        const int code = Code12(a + ((size_t)row * 1920 + x) * 4);
        if (y < 100 + 138 - 6 || y >= 1180 - 138 + 6)
          lost += code != 256;
        else if (y >= 100 + 138 + 6 && y < 1180 - 138 - 6 && x > 1810)
          grey += code < lifted - 4; // the last column of the film is black: at the display's, in 10 bits there
      }
    printf("on 1920x1200%s: %ld and %ld wrong\n", flip ? ", upside down" : "", lost, grey);
    Check(ok && !lost && !grey, flip ? "... and as a framebuffer of 10 bits written from the bottom up" : "scaled down to a place of a smaller output");
  }
  dvbridge_renderer_destroy(r);

  dvbridge_lut_free(&lut);
  Unmake(&film);
  Unmake(&lit);
  Unmake(&dark);
  Unmake(&text);
  Unmake(&lower);
  Unmake(&off);
  Unmake(&small);
  pl_opengl_destroy(&gl);
  pl_log_destroy(&log);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures != 0;
}
