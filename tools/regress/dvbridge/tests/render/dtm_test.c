// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): HDR10 mapped by Hades scene by scene, and the
// trades of that mapping that a user can ask for, on the software OpenGL ES (zink on lavapipe), with the bridge of a
// tree (dvbridge_render_plain()), its scene map (dvbridge_scene_map.c) and the libplacebo of the build. Each picture
// is drawn as it is (the master, its own PQ signal) and mapped to three displays: SDR at 100 and at 203 cd/m2
// (BT.709, BT.1886) and HDR10 at 150 cd/m2 (DCI-P3 inside BT.2020), with its static metadata (as without the
// setting), by its own scene (as Kodi measures one: the brightest and the average of maxRGB of 2x2 blocks, bounded by
// the static peak, dvbridge_scene_map_next()), and by its scene with each trade. Every pixel is compared with the
// master in Delta E ITP (ITU-R BT.2124: I, T = Ct / 2, P = Cp) on the absolute light of each display.
//
// Checked: the scene not further from the master than the static metadata, where the display can show the master;
// no more hues turned round (more than 90 degrees) than with the static metadata; every value within the display's
// range; a trade that is asked for changes the picture, the brighter ones brighter in order; the scene drawn again
// after the trades the same bytes as before them (nothing of a trade stays); and a scene held at the static peak (its
// brightest at or above the 12-bit code under it) drawn as with the static metadata, byte for byte, where the scene
// below that peak changes the picture (the scene map saying where it holds the scene at that peak); and a scene of
// half the static peak drawn as a film whose static metadata had that peak, byte for byte, by BT.2390 and by the
// spline (its knee where libplacebo puts a film's, map_scene(); the scene's own average there is caught). Printed for
// the report: the means,
// the highlights, the light of each, and the pixels brighter than the scene's 2x2 measurement (a point of a pixel).
//
// Usage: dtm_test <picture> <chroma location> <max luminance> <min luminance> <maxcll> <maxfall> <p3|2020|none>
//        <picture>: 3840x2160 yuv420p10le (BT.2020 NCL, limited), or an uncompressed RGB TIFF of 16 bits in PQ,
//        BT.2020 (its middle 3840x2160 taken, made 4:2:0 as an encoder makes it)
//        dtm_test luts: the tone curves of every scene brightest from 2081 to 4095 codes, every display peak of the
//        test and more, both curves and every gain: each one never falls and stays within its output
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libplacebo/opengl.h>
#include <libplacebo/tone_mapping.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_measured.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "dvbridge_scene_map.h"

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

static void* ReadAll(const char* path, size_t* size)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  void* p = n > 0 ? malloc((size_t)n) : NULL;
  if (p && fread(p, 1, (size_t)n, f) != (size_t)n)
  {
    free(p);
    p = NULL;
  }
  fclose(f);
  *size = (size_t)n;
  return p;
}

// ------------------------------------------------------------------------------------------------ colour
static float PqEotf(float v) // PQ in [0, 1] to cd/m2
{
  const float m1 = 2610.0f / 16384, m2 = 2523.0f / 4096 * 128, c1 = 3424.0f / 4096, c2 = 2413.0f / 4096 * 32,
              c3 = 2392.0f / 4096 * 32;
  const float e = powf(fminf(fmaxf(v, 0.0f), 1.0f), 1.0f / m2);
  return 10000.0f * powf(fmaxf(e - c1, 0.0f) / (c2 - c3 * e), 1.0f / m1);
}

static float PqOetf(float nits) // cd/m2 to PQ
{
  const float m1 = 2610.0f / 16384, m2 = 2523.0f / 4096 * 128, c1 = 3424.0f / 4096, c2 = 2413.0f / 4096 * 32,
              c3 = 2392.0f / 4096 * 32;
  const float y = powf(fminf(fmaxf(nits, 0.0f), 10000.0f) / 10000.0f, m1);
  return powf((c1 + c2 * y) / (1 + c3 * y), m2);
}

// linear BT.2020 (cd/m2) to ICtCp (ITU-R BT.2100)
static void Ictcp(const float rgb[3], float out[3])
{
  const float l = PqOetf((1688 * rgb[0] + 2146 * rgb[1] + 262 * rgb[2]) / 4096);
  const float m = PqOetf((683 * rgb[0] + 2951 * rgb[1] + 462 * rgb[2]) / 4096);
  const float s = PqOetf((99 * rgb[0] + 309 * rgb[1] + 3688 * rgb[2]) / 4096);
  out[0] = 0.5f * l + 0.5f * m;
  out[1] = (6610 * l - 13613 * m + 7003 * s) / 4096;
  out[2] = (17933 * l - 17390 * m - 543 * s) / 4096;
}

static float DeltaEItp(const float a[3], const float b[3])
{
  const float di = a[0] - b[0], dt = 0.5f * (a[1] - b[1]), dp = a[2] - b[2];
  return 720.0f * sqrtf(di * di + dt * dt + dp * dp);
}

// ------------------------------------------------------------------------------------------------ the picture
// a little-endian or big-endian TIFF, uncompressed RGB, 16 bits a sample, chunky or planar: its middle 3840x2160 as
// yuv420p10le (BT.2020 NCL, limited range; chroma the mean of each 2x2, centred)
static uint16_t* FromTiff(const uint8_t* t, size_t bytes)
{
  if (bytes < 8 || !((t[0] == 'I' && t[1] == 'I') || (t[0] == 'M' && t[1] == 'M')))
    return NULL;
  const int le = t[0] == 'I';
#define U16(p) (le ? (uint32_t)(t[p] | t[(p) + 1] << 8) : (uint32_t)(t[p] << 8 | t[(p) + 1]))
#define U32(p) (le ? (uint32_t)t[p] | (uint32_t)t[(p) + 1] << 8 | (uint32_t)t[(p) + 2] << 16 | (uint32_t)t[(p) + 3] << 24 \
                   : (uint32_t)t[p] << 24 | (uint32_t)t[(p) + 1] << 16 | (uint32_t)t[(p) + 2] << 8 | (uint32_t)t[(p) + 3])
  if (U16(2) != 42)
    return NULL;
  const uint32_t ifd = U32(4);
  if (ifd + 2 > bytes)
    return NULL;
  uint32_t width = 0, height = 0, bps = 0, spp = 0, comp = 1, planar = 1, nstrips = 0, offs = 0, offType = 0, rps = 0,
           format = 1;
  const unsigned entries = U16(ifd);
  for (unsigned i = 0; i < entries && ifd + 2 + 12 * (i + 1) <= bytes; ++i)
  {
    const size_t e = ifd + 2 + 12 * (size_t)i;
    const unsigned tag = U16(e), type = U16(e + 2);
    const uint32_t count = U32(e + 4);
    const uint32_t value = type == 3 ? U16(e + 8) : U32(e + 8);
    switch (tag)
    {
      case 256: width = value; break;
      case 257: height = value; break;
      case 258: bps = count == 1 ? value : U16(U32(e + 8)); break;
      case 259: comp = value; break;
      case 273: nstrips = count; offs = count == 1 ? (uint32_t)(e + 8) : U32(e + 8); offType = type; break;
      case 277: spp = value; break;
      case 278: rps = value; break;
      case 284: planar = value; break;
      case 339: format = count == 1 ? value : U16(U32(e + 8)); break;
      default: break;
    }
  }
  if (!rps || rps > height)
    rps = height; // RowsPerStrip left out: one strip
  const uint32_t perPlane = (height + rps - 1) / rps;
  if (width < W || height < H || bps != 16 || spp != 3 || comp != 1 || format != 1 || (planar != 1 && planar != 2) ||
      nstrips != (planar == 1 ? perPlane : 3 * perPlane))
  {
    fprintf(stderr, "TIFF: %ux%u, %u bits, %u samples, compression %u, sample format %u, planar %u, %u strips: not "
            "taken\n", width, height, bps, spp, comp, format, planar, nstrips);
    return NULL;
  }
  const uint32_t x0 = (width - W) / 2, y0 = (height - H) / 2;
  uint16_t* out = malloc(N * 3);
  float* rgb = malloc((size_t)W * 2 * 3 * sizeof(float)); // two rows of the window, R'G'B' in [0, 1]
  if (!out || !rgb)
    return NULL;
  uint16_t* Y = out;
  uint16_t* Cb = out + N;
  uint16_t* Cr = Cb + N / 4;
  for (uint32_t y = 0; y < H; y += 2)
  {
    for (int k = 0; k < 2; ++k)
    {
      const uint32_t row = y0 + y + (uint32_t)k;
      // chunky: R, G, B of a pixel together in the strips of the rows; planar: a plane of each, in its own strips
      for (int c = 0; c < (planar == 1 ? 1 : 3); ++c)
      {
        const uint32_t strip = (uint32_t)c * perPlane + row / rps;
        if (strip >= nstrips)
          return NULL;
        // the offsets: in the entry itself for a single strip, else where it points
        const uint32_t so = offType == 3 ? U16(offs + 2 * strip) : U32(offs + 4 * strip);
        const size_t step = planar == 1 ? 6 : 2;
        const size_t at = (size_t)so + ((size_t)(row % rps) * width + x0) * step;
        if (at + (size_t)W * step > bytes)
          return NULL;
        for (uint32_t x = 0; x < W; ++x)
          for (int s = 0; s < (planar == 1 ? 3 : 1); ++s)
            rgb[((size_t)k * W + x) * 3 + (planar == 1 ? s : c)] =
                (float)U16(at + (size_t)x * step + (size_t)s * 2) / 65535.0f;
      }
    }
    for (uint32_t x = 0; x < W; ++x)
      for (int k = 0; k < 2; ++k)
      {
        const float* p = rgb + ((size_t)k * W + x) * 3;
        const float yy = 0.2627f * p[0] + 0.6780f * p[1] + 0.0593f * p[2];
        Y[(size_t)(y + k) * W + x] = (uint16_t)lrintf(64.0f + 876.0f * yy);
      }
    for (uint32_t x = 0; x < W; x += 2)
    {
      float cb = 0, cr = 0;
      for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 2; ++j)
        {
          const float* p = rgb + ((size_t)k * W + x + j) * 3;
          const float yy = 0.2627f * p[0] + 0.6780f * p[1] + 0.0593f * p[2];
          cb += (p[2] - yy) / 1.8814f;
          cr += (p[0] - yy) / 1.4746f;
        }
      Cb[(size_t)(y / 2) * (W / 2) + x / 2] = (uint16_t)lrintf(512.0f + 896.0f * cb / 4);
      Cr[(size_t)(y / 2) * (W / 2) + x / 2] = (uint16_t)lrintf(512.0f + 896.0f * cr / 4);
    }
  }
  free(rgb);
  return out;
#undef U16
#undef U32
}

struct gl
{
  pl_opengl gl;
  pl_log log;
  struct dvbridge_renderer* renderer;
  float* pic;
};

static int ReadFloats(GLuint texture, float* into)
{
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, into);
  const int read = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  while (glGetError() != GL_NO_ERROR)
    ;
  return read;
}

static const struct dvbridge_view WHOLE = {0, 0, (float)W, (float)H, 0, 0, W, H};

static int Draw(struct gl* g, const struct pl_frame* source, const struct dvbridge_plain* plain,
                const struct dvbridge_hdr10_mapping* mapping)
{
  if (!dvbridge_render_hdr10_mapping(g->renderer, mapping) ||
      !dvbridge_render_plain(g->renderer, source, plain, WHOLE, W, H))
    return 0;
  pl_tex tex = dvbridge_render_hdr10_texture(g->renderer);
  const GLuint t = tex ? pl_opengl_unwrap(g->gl->gpu, tex, NULL, NULL, NULL) : 0;
  return t && ReadFloats(t, g->pic);
}

// ------------------------------------------------------------------------------------------------ the displays
struct display
{
  const char* name;
  struct dvbridge_hdr10_mapping m;
  int sdr;
  float peak;
};

// a pixel of the output as light on the display: linear BT.2020, cd/m2
static void Light(const struct display* d, const float* px, float out[3])
{
  if (!d->sdr)
  {
    for (int c = 0; c < 3; ++c)
      out[c] = PqEotf(px[c]);
    return;
  }
  // BT.1886 with the black of the mapping (PL_COLOR_HDR_BLACK: none), BT.709, to BT.2020
  float l[3];
  for (int c = 0; c < 3; ++c)
    l[c] = d->peak * powf(fminf(fmaxf(px[c], 0.0f), 1.0f), 2.4f);
  out[0] = 0.6274040f * l[0] + 0.3292820f * l[1] + 0.0433136f * l[2];
  out[1] = 0.0690970f * l[0] + 0.9195400f * l[1] + 0.0113612f * l[2];
  out[2] = 0.0163916f * l[0] + 0.0880132f * l[1] + 0.8955950f * l[2];
}

struct result
{
  double show_mean, show_p99, high_mean, light;
  long show_n, high_n, hue30, hue90, chromatic, out_of_range, not_finite;
  float* de; // per pixel (for the comparisons of the pixels brighter than the scene)
};

static int CmpFloat(const void* a, const void* b)
{
  const float x = *(const float*)a, y = *(const float*)b;
  return x < y ? -1 : x > y;
}

// the master: ICtCp of each pixel, its brightest channel (cd/m2), and whether it is well within a display of DCI-P3
// and 150 cd/m2 (every channel in DCI-P3 at least 5 % of the brightest, the brightest at most 20 cd/m2: under the knee
// of the curve, where a mapping that adds nothing draws it as it is)
struct master
{
  float* itp;
  float* top;
  uint8_t* inner;
};

static void Measure(const struct display* d, const float* pic, const struct master* ms, struct result* r)
{
  memset(r, 0, sizeof(*r) - sizeof(r->de));
  float* show = malloc(N * sizeof(float));
  double light = 0;
  const float pq_peak = PqOetf(d->peak);
  for (size_t i = 0; i < N; ++i)
  {
    const float* px = pic + i * 4;
    int bad = 0;
    for (int c = 0; c < 3; ++c)
    {
      if (!isfinite(px[c]))
        bad = 1;
      else if (px[c] < -1e-4f || px[c] > (d->sdr ? 1.0f + 1e-4f : pq_peak + 1e-3f))
        ++r->out_of_range;
    }
    if (bad)
    {
      ++r->not_finite;
      r->de[i] = 0;
      continue;
    }
    float lin[3], itp[3];
    Light(d, px, lin);
    Ictcp(lin, itp);
    light += 0.2627 * lin[0] + 0.6780 * lin[1] + 0.0593 * lin[2];
    const float* mi = ms->itp + i * 3;
    const float de = DeltaEItp(itp, mi);
    r->de[i] = de;
    if (ms->top[i] <= d->peak)
    {
      show[r->show_n++] = de;
      r->show_mean += de;
    }
    else
    {
      r->high_mean += de;
      ++r->high_n;
    }
    const float mc = hypotf(mi[1], mi[2]), oc = hypotf(itp[1], itp[2]);
    if (mc > 0.02f && oc > 0.005f)
    {
      ++r->chromatic;
      float dh = fabsf(atan2f(itp[2], itp[1]) - atan2f(mi[2], mi[1])) * (180.0f / 3.14159265f);
      if (dh > 180.0f)
        dh = 360.0f - dh;
      r->hue30 += dh > 30.0f;
      r->hue90 += dh > 90.0f;
    }
  }
  r->light = light / (double)N;
  if (r->show_n)
  {
    r->show_mean /= (double)r->show_n;
    qsort(show, (size_t)r->show_n, sizeof(float), CmpFloat);
    r->show_p99 = show[(size_t)(0.99 * (double)(r->show_n - 1))];
  }
  if (r->high_n)
    r->high_mean /= (double)r->high_n;
  free(show);
}

static void Print(const char* picture, const struct display* d, const char* what, const struct result* r)
{
  printf("R %s %s %-16s show %8.4f p99 %8.4f (%ld px) | high %8.4f (%ld px) | hue>30 %ld hue>90 %ld of %ld | "
         "light %8.3f cd/m2 | out of range %ld not finite %ld\n",
         picture, d->name, what, r->show_mean, r->show_p99, r->show_n, r->high_mean, r->high_n, r->hue30, r->hue90,
         r->chromatic, r->light, r->out_of_range, r->not_finite);
}

// the pixels of the master brighter than <above> (PQ): their distance to the master drawn one way (de) and with the
// static metadata
static void Points(const char* picture, const char* display, const char* what, const float* masterPq, float above,
                   const float* de, const float* deStatic)
{
  double a = 0, s = 0;
  long worse = 0, better = 0, n = 0;
  for (size_t i = 0; i < N; ++i)
    if (masterPq[i] > above + 0.5f / 4095)
    {
      a += de[i];
      s += deStatic[i];
      worse += de[i] > deStatic[i] + 0.5f;
      better += de[i] + 0.5f < deStatic[i];
      ++n;
    }
  if (n)
    printf("R %s %s %s: %ld pixels brighter than the measurement; Delta E ITP %.4f, with the static metadata %.4f; "
           "further by more than 0.5: %ld, nearer: %ld\n",
           picture, display, what, n, a / (double)n, s / (double)n, worse, better);
  else
    printf("R %s %s %s: no pixel brighter than the measurement\n", picture, display, what);
}

// ------------------------------------------------------------------------------------------------ the curves
static int Luts(void)
{
  static const float peaks[] = {48, 100, 150, 203, 300, 600, 1000};
  static const float gains[] = {1.0f, 1.2599210f, 1.5874011f, 2.0f};
  long curves = 0, falls = 0, above = 0;
  for (int f = 0; f < 2; ++f)
    for (unsigned p = 0; p < sizeof(peaks) / sizeof(*peaks); ++p)
      for (unsigned gi = 0; gi < sizeof(gains) / sizeof(*gains); ++gi)
        for (unsigned code = 2081; code <= 4095; ++code)
        {
          struct pl_tone_map_params t = {
              .function = f ? &pl_tone_map_spline : &pl_tone_map_bt2390,
              .constants = {PL_TONE_MAP_CONSTANTS},
              .input_scaling = PL_HDR_PQ,
              .output_scaling = PL_HDR_PQ,
              .lut_size = 256,
              .input_min = 0,
              .input_max = (float)code / 4095.0f,
              .output_min = 0,
              .output_max = PqOetf(peaks[p] / gains[gi]),
          };
          if (!f)
            t.constants.knee_offset = DVBRIDGE_BT2390_KNEE_OFFSET;
          if (t.input_max < t.output_max)
            t.input_max = t.output_max; // as pl_shader_color_map_ex() with a gain: the source's own, or the output's
          pl_tone_map_params_infer(&t);
          ++curves;
          float prev = -1.0f;
          int fell = 0, over = 0;
          for (int i = 0; i <= 1024; ++i)
          {
            const float x = t.input_min + (t.input_max - t.input_min) * (float)i / 1024.0f;
            const float y = pl_tone_map_sample(x, &t);
            fell |= y < prev - 1e-6f;
            over |= y > t.output_max + 1e-5f;
            prev = y;
          }
          falls += fell;
          above += over;
        }
  printf("curves: %ld (BT.2390 and spline, %u display peaks, %u gains, the scene brightest from 2081 to 4095 codes); "
         "falling %ld, above their output %ld\n",
         curves, (unsigned)(sizeof(peaks) / sizeof(*peaks)), (unsigned)(sizeof(gains) / sizeof(*gains)), falls, above);
  Check(curves > 0 && !falls && !above, "every curve never falls and stays within its output");
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}

// ------------------------------------------------------------------------------------------------ the specks
// the brightest of a picture with the specks left out (dvbridge_measured_reduce(), params.leave_out), on rows made
// here: 3840x2160 (1920x1080 blocks, 17280 places of a row and a band), every place at 2000 codes but 400 of them,
// each in its own place, at 2400 to 2799
static int Specks(void)
{
  const int bw = 1920, bh = 1080;
  float* rows = calloc((size_t)bh * DVBRIDGE_MEASURED_BANDS * 4, sizeof(float));
  float* cols = calloc((size_t)bw * DVBRIDGE_MEASURED_COLUMN_BANDS, sizeof(float));
  if (!rows || !cols)
    return 1;
  const float base = 2000.0f / 4095.0f;
  for (int r = 0; r < bh; ++r)
    for (int b = 0; b < DVBRIDGE_MEASURED_BANDS; ++b)
    {
      float* v = rows + ((size_t)r * DVBRIDGE_MEASURED_BANDS + b) * 4;
      v[0] = v[2] = v[3] = base;
      v[1] = base * (float)(bw / DVBRIDGE_MEASURED_BANDS);
    }
  for (size_t i = 0; i < (size_t)bw * DVBRIDGE_MEASURED_COLUMN_BANDS; ++i)
    cols[i] = base;
  for (int i = 0; i < 400; ++i)
  {
    float* v = rows + ((size_t)(i * 2) * DVBRIDGE_MEASURED_BANDS + (size_t)(i % DVBRIDGE_MEASURED_BANDS)) * 4;
    v[0] = v[3] = (float)(2400 + i) / 4095.0f;
  }
  const struct dvbridge_measured_raw raw = {.pts = 0, .blocks_w = bw, .blocks_h = bh, .window = {0, bw},
                                            .rows = rows, .columns = cols};
  static const struct
  {
    float leave_out;
    unsigned want;
    const char* what;
  } cases[] = {
      {0.0f, 2799, "nothing left out: the brightest place"},
      {DVBRIDGE_MEASURED_SPECKS, 2782, "the specks left out (0.1 %): the 18th brightest of 17280 places"},
      {0.002f, 2765, "0.2 %: the 35th brightest"},
      {0.02f, 2627, "a share above the most (2 %) held to it (1 %): the 173rd brightest"},
      {-0.5f, 2799, "a share below 0: nothing left out"},
  };
  for (unsigned c = 0; c < sizeof(cases) / sizeof(*cases); ++c)
  {
    struct dvbridge_measured_params params = dvbridge_measured_default_params;
    params.leave_out = cases[c].leave_out;
    struct dvbridge_measured* m = dvbridge_measured_create(&params);
    struct dvbridge_measured_picture out;
    const int ok = m && dvbridge_measured_reduce(m, &raw, &out);
    const unsigned got = ok ? (unsigned)lrintf(out.max * 4095.0f) : 0;
    char what[200];
    snprintf(what, sizeof(what), "specks: %s (%u codes; got %u)", cases[c].what, cases[c].want, got);
    Check(ok && got == cases[c].want, what);
    dvbridge_measured_destroy(m);
  }
  free(rows);
  free(cols);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}

// ------------------------------------------------------------------------------------------------ main
int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc == 2 && !strcmp(argv[1], "luts"))
    return Luts();
  if (argc == 2 && !strcmp(argv[1], "specks"))
    return Specks();
  if (argc != 8)
    return 2;
  size_t bytes = 0;
  void* raw = ReadAll(argv[1], &bytes);
  const size_t len = strlen(argv[1]);
  const int tiff = len > 4 && (!strcmp(argv[1] + len - 4, ".tif") || !strcmp(argv[1] + len - 5, ".tiff"));
  uint16_t* bl = NULL;
  if (raw && tiff)
  {
    bl = FromTiff(raw, bytes);
    free(raw);
  }
  else if (raw && bytes == N * 2 * 3 / 2)
    bl = raw;
  const char* name = strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1];
  const enum AVChromaLocation loc = tiff ? AVCHROMA_LOC_CENTER : (enum AVChromaLocation)atoi(argv[2]);
  struct dvbridge_plain plain = {.hlg = false, .full_range = false, .max_luma = (float)atof(argv[3]),
                                 .min_luma = (float)atof(argv[4]), .max_cll = (float)atof(argv[5]),
                                 .max_fall = (float)atof(argv[6])};
  const char* prim = argv[7];
  if (!bl)
  {
    fprintf(stderr, "inputs\n");
    return 1;
  }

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
  printf("renderer: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

  struct gl g = {0};
  g.log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  g.gl = pl_opengl_create(g.log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                  .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  g.renderer = g.gl ? dvbridge_renderer_create_hdr10(g.gl->gpu, g.log) : NULL;
  g.pic = malloc(N * 16);
  struct master ms = {malloc(N * 3 * sizeof(float)), malloc(N * sizeof(float)), malloc(N)};
  float* sceneBytes = malloc(N * 16);
  float* staticBytes = malloc(N * 16);
  Check(g.gl && g.renderer && g.pic && ms.itp && ms.top && ms.inner && sceneBytes && staticBytes,
        "libplacebo and the renderer");
  if (!g.gl || !g.renderer || !g.pic || !ms.itp || !ms.top || !ms.inner || !sceneBytes || !staticBytes)
    return 1;

  // --- the picture as P010, as Kodi imports a VAAPI surface
  GLuint tex[2];
  glGenTextures(2, tex);
  {
    uint16_t* y = malloc(N * 2);
    uint16_t* c = malloc(N);
    const uint16_t* u = bl + N;
    const uint16_t* v = u + N / 4;
    for (size_t i = 0; i < N; ++i)
      y[i] = (uint16_t)(bl[i] << 6);
    for (size_t i = 0; i < N / 4; ++i)
    {
      c[i * 2] = (uint16_t)(u[i] << 6);
      c[i * 2 + 1] = (uint16_t)(v[i] << 6);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /* R16 */, W, H, 0, GL_RED, GL_UNSIGNED_SHORT, y);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, 0x822C /* RG16 */, W / 2, H / 2, 0, GL_RG, GL_UNSIGNED_SHORT, c);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);
    free(y);
    free(c);
  }
  const struct dvbridge_gl_plane planes[3] = {{tex[0], W, H}, {tex[1], W / 2, H / 2}, {0, 0, 0}};
  struct dvbridge_gl_frame b = {0};
  Check(glGetError() == GL_NO_ERROR && dvbridge_gl_frame_import(&b, g.gl->gpu, DVBRIDGE_P010, W, H, planes, loc),
        "the picture imported (P010)");

  // --- the master: the picture as it is, its own PQ signal in BT.2020
  const int asis = Draw(&g, &b.frame, &plain, NULL);
  Check(asis, "the picture drawn as it is (the master)");
  if (!asis)
    return 1;
  // ... its light, and its scene as Kodi measures one: maxRGB of the means of 2x2 blocks (PQ), their brightest and
  // their average; and, for the specks left out, the brightest of each row of blocks in each of 16 bands
  double avg = 0;
  float top = 0;
  unsigned places[4096] = {0};
  unsigned nplaces = 0;
  float* rowband = calloc((size_t)(H / 2) * 16, sizeof(float));
  for (size_t i = 0; i < N; ++i)
  {
    float lin[3];
    for (int c = 0; c < 3; ++c)
      lin[c] = PqEotf(g.pic[i * 4 + c]);
    Ictcp(lin, ms.itp + i * 3);
    ms.top[i] = fmaxf(lin[0], fmaxf(lin[1], lin[2]));
    // (BT.2020 to DCI-P3 D65, linear)
    const float p3[3] = {1.3435783f * lin[0] - 0.2821797f * lin[1] - 0.0613986f * lin[2],
                         -0.0652975f * lin[0] + 1.0757879f * lin[1] - 0.0104905f * lin[2],
                         0.0028218f * lin[0] - 0.0195985f * lin[1] + 1.0167767f * lin[2]};
    const float p3top = fmaxf(p3[0], fmaxf(p3[1], p3[2]));
    ms.inner[i] = ms.top[i] <= 20.0f && p3top > 0.0f && fminf(p3[0], fminf(p3[1], p3[2])) >= 0.05f * p3top;
  }
  for (int by = 0; by < H / 2; ++by)
    for (int bx = 0; bx < W / 2; ++bx)
    {
      float mean[3] = {0, 0, 0};
      for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 2; ++j)
          for (int c = 0; c < 3; ++c)
            mean[c] += g.pic[(((size_t)by * 2 + k) * W + (size_t)bx * 2 + j) * 4 + c] / 4;
      const float mx = fmaxf(mean[0], fmaxf(mean[1], mean[2]));
      top = fmaxf(top, mx);
      avg += mx;
      float* rb = rowband + (size_t)by * 16 + (size_t)bx / (W / 2 / 16);
      *rb = fmaxf(*rb, mx);
    }
  avg /= (double)(W / 2) * (H / 2);
  for (size_t i = 0; i < (size_t)(H / 2) * 16; ++i)
  {
    places[(unsigned)lrintf(fminf(fmaxf(rowband[i], 0.0f), 1.0f) * 4095.0f)]++;
    ++nplaces;
  }
  free(rowband);
  const unsigned k = (unsigned)((double)nplaces * (double)DVBRIDGE_MEASURED_SPECKS);
  unsigned above = 0, specksCode = 4095;
  for (int c = 4095; c >= 0; --c)
  {
    above += places[c];
    if (above > k)
    {
      specksCode = (unsigned)c;
      break;
    }
  }
  const unsigned topCode = (unsigned)lrintf(top * 4095.0f), avgCode = (unsigned)lrint(avg * 4095.0);
  if (specksCode > topCode)
    specksCode = topCode;
  float pixelTop = 0;
  for (size_t i = 0; i < N; ++i)
    pixelTop = fmaxf(pixelTop, ms.top[i]);
  printf("picture %s: brightest pixel %.1f cd/m2; scene as measured: brightest %u codes (%.1f cd/m2), average %u; "
         "with the brightest %u of %u places left out: %u codes (%.1f cd/m2); static peak %.0f cd/m2\n",
         name, pixelTop, topCode, PqEotf((float)topCode / 4095.0f), avgCode, k, nplaces, specksCode,
         PqEotf((float)specksCode / 4095.0f), plain.max_luma);

  // the scene of the picture, through the scene map of the tree (a new scene: what is measured, bounded)
  struct dvbridge_plain scene = plain, specks = plain;
  {
    struct dvbridge_scene_map sm;
    dvbridge_scene_map_reset(&sm);
    struct dvbridge_scene_map_picture p = {.measured = true, .refresh = true, .max_pq = topCode,
                                           .shown_max_pq = topCode, .avg_pq = avgCode,
                                           .static_peak = plain.max_luma > 0 ? plain.max_luma : plain.max_cll};
    float mx = 0;
    scene.scene.present = dvbridge_scene_map_next(&sm, &p, &mx);
    scene.scene.max_pq = mx;
    scene.scene.avg_pq = sm.avg > 0 ? (float)sm.avg / 4095.0f : 0.0f;
    scene.scene.at_peak = scene.scene.present && sm.at_peak;
    dvbridge_scene_map_reset(&sm);
    p.max_pq = p.shown_max_pq = specksCode;
    specks.scene.present = dvbridge_scene_map_next(&sm, &p, &mx);
    specks.scene.max_pq = mx;
    specks.scene.avg_pq = sm.avg > 0 ? (float)sm.avg / 4095.0f : 0.0f;
    specks.scene.at_peak = specks.scene.present && sm.at_peak;
  }
  Check(scene.scene.present && specks.scene.present, "the scene map takes the scene");
  // the pixels brighter than the measurement: a point of light of a pixel or two, above the mean of its 2x2 block
  const float measuredTop = (float)topCode / 4095.0f, specksTop = (float)specksCode / 4095.0f;
  long brighter = 0, brighterSpecks = 0;
  float excess = 0, excessSpecks = 0;
  float* masterPq = malloc(N * sizeof(float)); // the brightest channel of each pixel of the master, PQ
  for (size_t i = 0; i < N; ++i)
  {
    float px = 0;
    for (int c = 0; c < 3; ++c)
      px = fmaxf(px, g.pic[i * 4 + c]);
    masterPq[i] = px;
    if (px > measuredTop + 0.5f / 4095)
    {
      ++brighter;
      excess = fmaxf(excess, (px - measuredTop) * 4095.0f);
    }
    if (px > specksTop + 0.5f / 4095)
    {
      ++brighterSpecks;
      excessSpecks = fmaxf(excessSpecks, (px - specksTop) * 4095.0f);
    }
  }
  printf("pixels brighter than the scene as measured (the brightest of the means of 2x2 blocks): %ld, by up to %.1f "
         "codes; than the brightest with the specks left out: %ld, by up to %.1f codes; mapped from: %.1f cd/m2 by the "
         "scene, %.1f with the specks left out\n",
         brighter, excess, brighterSpecks, excessSpecks, PqEotf(scene.scene.max_pq), PqEotf(specks.scene.max_pq));

  // --- the displays
  float xyP3[8];
  dvbridge_hdr10_gamut_xy(DVBRIDGE_HDR10_GAMUT_P3_D65, xyP3);
  const float* srcxy = !strcmp(prim, "p3") ? xyP3 : NULL;
  struct display displays[3];
  displays[0] = (struct display){"sdr100", dvbridge_sdr_mapping_custom(100.0f, 2.4f, srcxy), 1, 100.0f};
  displays[1] = (struct display){"sdr203", dvbridge_sdr_mapping(srcxy), 1, DVBRIDGE_SDR_WHITE};
  {
    struct dvbridge_hdr10_mapping m = {.enabled = true, .peak = 150.0f, .gamut = DVBRIDGE_HDR10_GAMUT_P3_D65,
                                       .curve = DVBRIDGE_HDR10_CURVE_BT2390, .target = DVBRIDGE_HDR10_TARGET_HDR10};
    if (srcxy)
    {
      m.source_known = true;
      memcpy(m.source_xy, srcxy, sizeof(m.source_xy));
    }
    displays[2] = (struct display){"hdr150", m, 0, 150.0f};
  }
  static const struct
  {
    const char* name;
    int brightness;
    float detail;
    int specks;
  } trades[] = {
      {"highlights-first", DVBRIDGE_HDR10_BRIGHTNESS_HIGHLIGHTS, 0, 0},
      {"brighter-1/3", DVBRIDGE_HDR10_BRIGHTNESS_THIRD, 0, 0},
      {"brighter-2/3", DVBRIDGE_HDR10_BRIGHTNESS_TWO_THIRDS, 0, 0},
      {"brighter-1", DVBRIDGE_HDR10_BRIGHTNESS_STOP, 0, 0},
      {"detail-low", 0, 0.15f, 0},
      {"detail-medium", 0, 0.30f, 0},
      {"detail-high", 0, 0.60f, 0},
      {"specks", 0, 0, 1},
  };
  float* deStatic = malloc(N * sizeof(float));
  float* deScene = malloc(N * sizeof(float));
  float* deTrade = malloc(N * sizeof(float));
  for (int d = 0; d < 3; ++d)
  {
    const struct display* D = &displays[d];
    char what[160];
    Check(dvbridge_hdr10_mapping_valid(&D->m), D->name);
    struct result st = {.de = deStatic}, sc = {.de = deScene}, tr = {.de = deTrade};
    const int s1 = Draw(&g, &b.frame, &plain, &D->m);
    if (s1)
    {
      memcpy(staticBytes, g.pic, N * 16);
      Measure(D, g.pic, &ms, &st);
    }
    const int s2 = Draw(&g, &b.frame, &scene, &D->m);
    if (s2)
    {
      memcpy(sceneBytes, g.pic, N * 16);
      Measure(D, g.pic, &ms, &sc);
    }
    snprintf(what, sizeof(what), "%s: drawn with the static metadata and by the scene", D->name);
    Check(s1 && s2, what);
    if (!s1 || !s2)
      continue;
    Print(name, D, "static", &st);
    Print(name, D, "scene", &sc);
    // a scene held at the static peak is mapped as without the setting, byte for byte; one below it is not
    {
      long differ = 0;
      for (size_t i = 0; i < N * 4; ++i)
        differ += sceneBytes[i] != staticBytes[i];
      const int atPeak = topCode >= dvbridge_scene_map_peak_code(plain.max_luma > 0 ? plain.max_luma : plain.max_cll);
      printf("R %s %s scene-vs-static: %ld of %zu values differ (the scene %s the static peak)\n", name, D->name,
             differ, N * 4, atPeak ? "held at" : "below");
      if (atPeak)
        snprintf(what, sizeof(what), "%s: the scene held at the static peak drawn as with the static metadata, "
                 "byte for byte (%ld values differ)", D->name, differ);
      else
        snprintf(what, sizeof(what), "%s: the scene below the static peak changes the picture (%ld values)",
                 D->name, differ);
      Check(atPeak ? differ == 0 : differ > 0, what);
      snprintf(what, sizeof(what), "%s: the scene map holds the scene at the static peak where its brightest is at "
               "or above the code under it (%d, %d)", D->name, (int)scene.scene.at_peak, atPeak);
      Check((int)scene.scene.at_peak == atPeak, what);
    }
    snprintf(what, sizeof(what), "%s: the scene not further from the master than the static metadata where the "
             "display can show it (%.4f, %.4f)", D->name, sc.show_mean, st.show_mean);
    Check(sc.show_mean <= st.show_mean + 1e-3, what);
    snprintf(what, sizeof(what), "%s: no more hues turned round than with the static metadata (%ld, %ld)", D->name,
             sc.hue90, st.hue90);
    Check(sc.hue90 <= st.hue90 + st.chromatic / 100000, what);
    snprintf(what, sizeof(what), "%s: every value finite and within the display's range", D->name);
    Check(!st.out_of_range && !st.not_finite && !sc.out_of_range && !sc.not_finite, what);
    // pixel by pixel, the scene against the static metadata (each pixel's distance to the master)
    {
      long w05 = 0, w1 = 0, w3 = 0, wShow = 0, b05 = 0;
      float wmax = 0;
      for (size_t i = 0; i < N; ++i)
      {
        const float dd = deScene[i] - deStatic[i];
        w05 += dd > 0.5f;
        w1 += dd > 1.0f;
        w3 += dd > 3.0f;
        wShow += dd > 0.5f && ms.top[i] <= D->peak;
        b05 += dd < -0.5f;
        wmax = fmaxf(wmax, dd);
      }
      printf("R %s %s scene-vs-static by pixel: further from the master by more than 0.5 %ld (of them where the "
             "display can show the master %ld), 1 %ld, 3 %ld, at most %.3f; nearer by more than 0.5 %ld\n", name,
             D->name, w05, wShow, w1, w3, wmax, b05);
    }
    // the pixels brighter than the measurement: what the scene does to them against the static metadata
    Points(name, D->name, "brighter-points", masterPq, measuredTop, deScene, deStatic);
    // with no trade asked for, the HDR10 display draws what it can show well under the knee as it is
    if (!D->sdr)
    {
      double e = 0;
      long n = 0;
      for (size_t i = 0; i < N; ++i)
        if (ms.inner[i])
        {
          e += deScene[i];
          ++n;
        }
      snprintf(what, sizeof(what), "%s: with no trade, the pixels well within the display drawn as they are (%ld "
               "pixels, Delta E ITP %.4f)", D->name, n, n ? e / (double)n : 0.0);
      Check(n > 1000 && e / (double)n < 0.5, what);
    }
    double prevLight = sc.light;
    for (unsigned t = 0; t < sizeof(trades) / sizeof(*trades); ++t)
    {
      struct dvbridge_hdr10_mapping m = D->m;
      m.brightness = trades[t].brightness;
      m.highlight_detail = trades[t].detail;
      const struct dvbridge_plain* p = trades[t].specks ? &specks : &scene;
      if (!Draw(&g, &b.frame, p, &m))
      {
        snprintf(what, sizeof(what), "%s %s: drawn", D->name, trades[t].name);
        Check(0, what);
        continue;
      }
      Measure(D, g.pic, &ms, &tr);
      Print(name, D, trades[t].name, &tr);
      if (trades[t].specks)
        Points(name, D->name, "specks-points", masterPq, specksTop, deTrade, deStatic);
      long changed = 0;
      for (size_t i = 0; i < N * 4; ++i)
        changed += g.pic[i] != sceneBytes[i];
      snprintf(what, sizeof(what), "%s %s: every value finite and within the display's range", D->name,
               trades[t].name);
      Check(!tr.out_of_range && !tr.not_finite, what);
      if (trades[t].brightness >= DVBRIDGE_HDR10_BRIGHTNESS_THIRD)
      {
        snprintf(what, sizeof(what), "%s %s: brighter than the one before (%.3f, %.3f cd/m2)", D->name, trades[t].name,
                 tr.light, prevLight);
        Check(changed > 0 && tr.light > prevLight, what);
        prevLight = tr.light;
      }
      else if (trades[t].detail > 0 && sc.high_n > 0)
      {
        snprintf(what, sizeof(what), "%s %s: the picture changed where the curve compresses (%ld values)", D->name,
                 trades[t].name, changed);
        Check(changed > 0, what);
      }
      else
        printf("  %s %s: %ld values changed\n", D->name, trades[t].name, changed);
    }
    // nothing of a trade stays: the scene drawn again, the same bytes
    const int again = Draw(&g, &b.frame, &scene, &D->m) && !memcmp(g.pic, sceneBytes, N * 16);
    snprintf(what, sizeof(what), "%s: the scene drawn again after the trades, the same bytes", D->name);
    Check(again, what);
  }
  // a scene below the static peak (half of it, as libplacebo converts it: above every display's peak) drawn as a film
  // whose static metadata had that peak, byte for byte, by each curve: BT.2390, which does not read the knee, and the
  // spline, which has the knee of such a film (map_scene()). The scene's own average is below its brightest, as a
  // measured one is: a knee taken from it draws the scene unlike the film. The black of these pictures (0.005 cd/m2)
  // is given to the renderer, which gives libplacebo its sentinel of infinite contrast (dvbridge_display_mapping()):
  // were the source's black to reach the curve, the film's knee would move and the scene's not
  {
    const float half = 0.5f * (plain.max_luma > 0 ? plain.max_luma : plain.max_cll);
    struct dvbridge_plain film = plain, held = plain;
    film.max_luma = half;
    held.scene.present = true;
    held.scene.max_pq = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, half);
    held.scene.avg_pq = 0.5f * held.scene.max_pq;
    held.scene.at_peak = false;
    static const struct
    {
      const char* name;
      int curve;
    } curves[] = {{"bt2390", DVBRIDGE_HDR10_CURVE_BT2390}, {"spline", DVBRIDGE_HDR10_CURVE_SPLINE}};
    for (unsigned c = 0; c < sizeof(curves) / sizeof(*curves); ++c)
    {
      struct dvbridge_hdr10_mapping m = displays[0].m;
      m.curve = curves[c].curve;
      const int s1 = Draw(&g, &b.frame, &film, &m);
      if (s1)
        memcpy(staticBytes, g.pic, N * 16);
      const int s2 = s1 && Draw(&g, &b.frame, &held, &m);
      long differ = 0;
      for (size_t i = 0; s2 && i < N * 4; ++i)
        differ += g.pic[i] != staticBytes[i];
      printf("R %s %s-%s scene-vs-film: %ld of %zu values differ (a scene of %.0f cd/m2 against a film of that "
             "peak)\n", name, displays[0].name, curves[c].name, differ, N * 4, half);
      char what[200];
      snprintf(what, sizeof(what), "%s %s: a scene below the static peak drawn as a film of that peak, byte for byte "
               "(%ld values differ)", displays[0].name, curves[c].name, differ);
      Check(s1 && s2 && differ == 0, what);
    }
  }
  free(staticBytes);
  free(deStatic);
  free(deScene);
  free(deTrade);
  free(masterPq);
  dvbridge_gl_frame_release(&b);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
