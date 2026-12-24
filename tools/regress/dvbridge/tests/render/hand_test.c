// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the picture by hand, on the software OpenGL ES (zink
// on lavapipe), with the bridge of a tree and the libplacebo of the build: the steps that are applied to a picture that
// is mapped (dvbridge_lut_chain: colour, the fine adjustment of the display, its file, its greys), the curve of the
// mapping touched up by hand (dvbridge_shape.h), the display's own colours (dvbridge_hdr10_mapping_set_own()) and Common
// LUT Format files (dvbridge_clf.h).
//
//   - a chart made by hand_check.py (a ramp of greys and 28560 colours) is drawn every way that a picture is mapped, and as it is,
//     with nothing set; then the cases of a list that hand_check.py makes, each with its values, and written for
//     hand_check.py, which works out every one of them in double precision from the picture with nothing set;
//   - what dvbridge_lut_chain_at() says is what is drawn;
//   - and the curve that dvbridge_render_curve() says is the one that the greys of the picture have, in every way and with
//     every shape, and that of another peak of the film the one of a film of that peak;
//   - every value in its centre: nothing applied, the same bytes;
//   - to compare: the left half with the film's colour alone, the right one with all of it, to the bit;
//   - Low-Latency takes all of it, and native Dolby Vision none: the same bytes;
//   - the curves always rise, and never pass the peak, over random values of each;
//   - every .clf is read or refused as hand_check.py says.
//
// Usage: hand_test <chart> <list> <folder of files> <out folder> [<picture folder of ref_dump>]
// Prints "ok:"/"FAIL:" lines, "route"/"case"/"parse"/"time" lines, and "PASSED|FAILED: <n> failed".
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dvbridge_clf.h"
#include "dvbridge_colorimetry.h"
#include "dvbridge_colour.h"
#include "dvbridge_fine.h"
#include "dvbridge_gl_frame.h"
#include "dvbridge_lut.h"
#include "dvbridge_lut_atlas.h"
#include "dvbridge_lut_glsl.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "dvbridge_shape.h"
#include "layers.h"
#include "upload.h"

#define W 3840
#define H 2160
#define N ((size_t)W * H)
#define STRIDE 5

static int g_failures;

static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  g_failures += !ok;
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
  char* p = malloc((size_t)n + 1);
  if (p && fread(p, 1, (size_t)n, f) != (size_t)n)
  {
    free(p);
    p = NULL;
  }
  fclose(f);
  if (p)
    p[n] = 0;
  *size = (size_t)n;
  return p;
}

static double NowMs(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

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

static int Write(const char* dir, const char* name, const float* p)
{
  char path[1024];
  snprintf(path, sizeof path, "%s/%s.f32", dir, name);
  FILE* f = fopen(path, "wb");
  if (!f)
    return 0;
  int ok = 1;
  for (size_t y = 0; y < H && ok; y += STRIDE)
    for (size_t x = 0; x < W && ok; x += STRIDE)
      ok = fwrite(p + (y * W + x) * 4, sizeof(float), 3, f) == 3;
  return fclose(f) == 0 && ok;
}

static int Same(const float* a, const float* b)
{
  return !memcmp(a, b, N * 16);
}

// Whether a picture is another one by more than the rounding of its numbers: a quarter of a code of 14 bits somewhere
static int Changes(const float* a, const float* b)
{
  for (size_t i = 0; i < N * 4; ++i)
    if (fabsf(a[i] - b[i]) > 1.0f / 65536.0f)
      return 1;
  return 0;
}

static int Halves(const float* got, const float* left, const float* right)
{
  for (size_t y = 0; y < H; ++y)
    if (memcmp(got + y * W * 4, left + y * W * 4, W / 2 * 16) ||
        memcmp(got + (y * W + W / 2) * 4, right + (y * W + W / 2) * 4, W / 2 * 16))
      return 0;
  return 1;
}

// ------------------------------------------------------------------------------------------------- the ways
struct route
{
  const char* name;
  struct dvbridge_hdr10_mapping m;
  struct dvbridge_plain plain;
  struct dvbridge_fine_signal fine;
  struct dvbridge_colour_signal colour;
};

static struct route g_routes[24];
static int g_count;

static struct route* Add(const char* name, float peak, int curve, float source)
{
  struct route* r = &g_routes[g_count++];
  r->name = name;
  r->plain = (struct dvbridge_plain){.max_luma = source, .min_luma = 0.005f, .max_cll = source, .max_fall = 400};
  const int mapped = peak > 0.0f;
  if (mapped)
  {
    r->m.enabled = true;
    r->m.peak = peak;
    r->m.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
    r->m.curve = curve;
    r->m.source_known = dvbridge_hdr10_gamut_xy(DVBRIDGE_HDR10_GAMUT_P3_D65, r->m.source_xy);
  }
  r->fine = (struct dvbridge_fine_signal){.pq = true, .peak = mapped ? (double)peak : 10000.0, .gamma = 2.4};
  r->colour = (struct dvbridge_colour_signal){.pq = true, .white = mapped ? (double)peak : 10000.0};
  memcpy(r->fine.primaries, dvbridge_xy_bt2020, sizeof(r->fine.primaries));
  memcpy(r->colour.container, dvbridge_xy_bt2020, sizeof(r->colour.container));
  memcpy(r->colour.gamut, mapped ? dvbridge_xy_p3 : dvbridge_xy_bt2020, sizeof(r->colour.gamut));
  return r;
}

static void Sdr(struct route* r)
{
  float xy[8];
  dvbridge_hdr10_gamut_xy(DVBRIDGE_HDR10_GAMUT_P3_D65, xy);
  r->m = dvbridge_sdr_mapping(xy);
  r->fine = (struct dvbridge_fine_signal){.pq = false, .peak = (double)r->m.peak, .gamma = 2.4};
  r->colour = (struct dvbridge_colour_signal){.pq = false, .gamma = 2.4, .white = (double)r->m.peak};
  memcpy(r->fine.primaries, dvbridge_xy_bt709, sizeof(r->fine.primaries));
  memcpy(r->colour.container, dvbridge_xy_bt709, sizeof(r->colour.container));
  memcpy(r->colour.gamut, dvbridge_xy_bt709, sizeof(r->colour.gamut));
}

static void Routes(void)
{
  struct route* r;
  Sdr(Add("sdr", 100, DVBRIDGE_HDR10_CURVE_BT2390, 4000));
  Add("proj", 150, DVBRIDGE_HDR10_CURVE_BT2390, 4000);
  Add("spline", 300, DVBRIDGE_HDR10_CURVE_SPLINE, 4000);
  Add("st2094", 300, DVBRIDGE_HDR10_CURVE_ST2094_10, 4000);
  Add("big", 1500, DVBRIDGE_HDR10_CURVE_BT2390, 1000);
  Add("equal", 1000, DVBRIDGE_HDR10_CURVE_BT2390, 1000);
  Add("top", 10000, DVBRIDGE_HDR10_CURVE_BT2390, 4000);
  r = Add("black", 150, DVBRIDGE_HDR10_CURVE_BT2390, 4000);
  r->m.black = 0.05f;
  // twice the light, of a film that the display shows whole and of one that it does not
  r = Add("gain", 400, DVBRIDGE_HDR10_CURVE_BT2390, 4000);
  r->m.brightness = DVBRIDGE_HDR10_BRIGHTNESS_STOP;
  r = Add("gainbig", 1500, DVBRIDGE_HDR10_CURVE_BT2390, 600);
  r->m.brightness = DVBRIDGE_HDR10_BRIGHTNESS_STOP;
  // a bright scene brought down as a whole (libplacebo's dynamic target)
  r = Add("target", 150, DVBRIDGE_HDR10_CURVE_BT2390, 4000);
  r->m.brightness = DVBRIDGE_HDR10_BRIGHTNESS_HIGHLIGHTS;
  r->plain.scene.present = true;
  r->plain.scene.max_pq = 0.85f;
  r->plain.scene.avg_pq = 0.62f;
  // brighter than mastered
  r = Add("expand", 1500, DVBRIDGE_HDR10_CURVE_BT2390, 600);
  r->m.expand = DVBRIDGE_EXPAND_HIGHLIGHTS;
  // by the curve of its HDR10+ metadata
  r = Add("plus", 300, DVBRIDGE_HDR10_CURVE_BT2390, 4000);
  r->plain.hdr10plus.present = true;
  r->plain.hdr10plus.scene_max[0] = r->plain.hdr10plus.scene_max[1] = r->plain.hdr10plus.scene_max[2] = 2000.0f;
  r->plain.hdr10plus.scene_avg = 60.0f;
  r->plain.hdr10plus.curve = true;
  r->plain.hdr10plus.target = 400.0f;
  r->plain.hdr10plus.knee_x = 0.05f;
  r->plain.hdr10plus.knee_y = 0.2f;
  r->plain.hdr10plus.anchors = 9;
  for (int i = 0; i < 9; ++i)
    r->plain.hdr10plus.anchor[i] = 0.3f + 0.07f * (float)i;
  r = Add("hlg", 700, DVBRIDGE_HDR10_CURVE_BT2390, 0);
  r->plain = (struct dvbridge_plain){.hlg = true};
  r = Add("hlgsdr", 100, DVBRIDGE_HDR10_CURVE_BT2390, 0);
  Sdr(r);
  r->plain = (struct dvbridge_plain){.hlg = true};
  Add("asis", 0, 0, 4000);
  for (int i = 0; i < g_count; ++i)
    printf("route %s: %s, peak %g cd/m2, black %g, gain %d, source %g\n", g_routes[i].name,
           g_routes[i].fine.pq ? "pq" : "gamma", g_routes[i].fine.peak, (double)g_routes[i].m.black,
           g_routes[i].m.brightness == DVBRIDGE_HDR10_BRIGHTNESS_STOP ? 2 : 1, (double)g_routes[i].plain.max_luma);
}

// ------------------------------------------------------------------------------------------------- the cases
struct values
{
  struct dvbridge_fine fine;
  struct dvbridge_colour colour;
  struct dvbridge_shape shape;
  char file[128], greys[128], own[256];
};

static int Value(struct values* v, const char* key, const char* text)
{
  static const char* const names[] = {"red", "yellow", "green", "cyan", "blue", "magenta"};
  const float n = (float)atof(text);
  for (int i = 0; i < 6; ++i)
  {
    if (!strncmp(key, "sat-", 4) && !strcmp(key + 4, names[i]))
      return v->colour.saturation_of[i] = n, 1;
    if (!strncmp(key, "hue-", 4) && !strcmp(key + 4, names[i]))
      return v->colour.hue_of[i] = n, 1;
  }
  const struct
  {
    const char* name;
    float* at;
  } all[] = {{"black", &v->fine.black}, {"white", &v->fine.white}, {"gamma", &v->fine.gamma},
             {"red", &v->fine.gain[0]}, {"green", &v->fine.gain[1]}, {"blue", &v->fine.gain[2]},
             {"redlow", &v->fine.offset[0]}, {"greenlow", &v->fine.offset[1]}, {"bluelow", &v->fine.offset[2]},
             {"temperature", &v->fine.temperature}, {"tint", &v->fine.tint}, {"saturation", &v->colour.saturation},
             {"hue", &v->colour.hue}, {"start", &v->shape.start}, {"shoulder", &v->shape.shoulder},
             {"midtones", &v->shape.midtones}, {"shadows", &v->shape.shadows}, {"colour", &v->shape.colour},
             {"madefor", &v->shape.made_for}, {"filmblack", &v->shape.film_black}};
  for (size_t i = 0; i < sizeof(all) / sizeof(*all); ++i)
    if (!strcmp(key, all[i].name))
      return *all[i].at = n, 1;
  if (!strcmp(key, "file"))
    return snprintf(v->file, sizeof v->file, "%s", text), 1;
  if (!strcmp(key, "greys"))
    return snprintf(v->greys, sizeof v->greys, "%s", text), 1;
  if (!strcmp(key, "own"))
    return snprintf(v->own, sizeof v->own, "%s", text), 1;
  if (!strcmp(key, "over") || !strcmp(key, "fixed"))
  {
    v->shape.curve = key[0] == 'o' ? DVBRIDGE_SHAPE_OVER : DVBRIDGE_SHAPE_FIXED;
    for (const char* at = text; at && *at && v->shape.points < DVBRIDGE_SHAPE_POINTS;)
    {
      float* p = v->shape.point[v->shape.points++];
      if (sscanf(at, "%f:%f", &p[0], &p[1]) != 2)
        return 0;
      at = strchr(at, ',');
      at = at ? at + 1 : NULL;
    }
    return 1;
  }
  return 0;
}

static struct dvbridge_lut* Load(const char* dir, const char* name, char* why, size_t whySize)
{
  char path[1024];
  snprintf(path, sizeof path, "%s/%s", dir, name);
  size_t size = 0;
  void* bytes = ReadAll(path, &size);
  snprintf(why, whySize, "no file");
  struct dvbridge_lut* lut =
      bytes ? dvbridge_lut_parse(bytes, size, name, (struct dvbridge_lut_range){0.0f, 255.0f}, why, whySize) : NULL;
  free(bytes);
  return lut;
}

struct drawn
{
  struct dvbridge_lut *colour, *fine, *file, *greys;
  struct dvbridge_lut_chain chain;
  struct dvbridge_hdr10_mapping m;
};

static int Make(const struct route* r, const struct values* v, const char* files, struct drawn* d)
{
  char why[256] = "";
  memset(d, 0, sizeof *d);
  d->colour = dvbridge_colour_lut(&v->colour, &r->colour);
  d->fine = dvbridge_fine_lut(&v->fine, &r->fine);
  d->file = v->file[0] ? Load(files, v->file, why, sizeof why) : NULL;
  d->greys = v->greys[0] ? Load(files, v->greys, why, sizeof why) : NULL;
  if ((v->file[0] && !d->file) || (v->greys[0] && !d->greys))
    printf("not read: %s\n", why);
  d->chain.part[DVBRIDGE_LUT_PART_COLOUR] = d->colour;
  d->chain.part[DVBRIDGE_LUT_PART_FINE] = d->fine;
  d->chain.part[DVBRIDGE_LUT_PART_FILE] = d->file;
  d->chain.part[DVBRIDGE_LUT_PART_GREYS] = d->greys;
  d->m = r->m;
  d->m.shape = v->shape;
  if (v->own[0])
  {
    float xy[8];
    const char* said = "";
    if (sscanf(v->own, "%f,%f,%f,%f,%f,%f,%f,%f", &xy[0], &xy[1], &xy[2], &xy[3], &xy[4], &xy[5], &xy[6], &xy[7]) != 8)
      return 0;
    const int taken = dvbridge_hdr10_mapping_set_own(&d->m, xy, &said);
    printf("own %s: %s: %s\n", v->own, taken ? "taken" : "not taken", said);
  }
  return !(v->file[0] && !d->file) && !(v->greys[0] && !d->greys);
}

static void Unmake(struct drawn* d)
{
  dvbridge_lut_free(&d->colour);
  dvbridge_lut_free(&d->fine);
  dvbridge_lut_free(&d->file);
  dvbridge_lut_free(&d->greys);
}

static const struct dvbridge_view WHOLE = {0, 0, (float)W, (float)H, 0, 0, W, H};
static pl_opengl g_gl;

static int DrawAt(struct dvbridge_renderer* r, const struct pl_frame* source, const struct dvbridge_plain* plain,
                  const struct dvbridge_hdr10_mapping* m, const struct dvbridge_lut_chain* chain, struct dvbridge_view view, float* out)
{
  if (!dvbridge_render_hdr10_mapping(r, m))
    return 0;
  dvbridge_render_set_luts(r, chain);
  if (!dvbridge_render_plain(r, source, plain, view, W, H))
    return 0;
  pl_tex tex = dvbridge_render_hdr10_texture(r);
  const GLuint t = tex ? pl_opengl_unwrap(g_gl->gpu, tex, NULL, NULL, NULL) : 0;
  return t && ReadFloats(t, out);
}

static int Draw(struct dvbridge_renderer* r, const struct pl_frame* source, const struct dvbridge_plain* plain,
                const struct dvbridge_hdr10_mapping* m, const struct dvbridge_lut_chain* chain, float* out)
{
  return DrawAt(r, source, plain, m, chain, WHOLE, out);
}

// Whether a picture has at x1 what the other has at x2, w pixels of every line, to the bit
static int SameAt(const float* a, size_t x1, const float* b, size_t x2, size_t w)
{
  for (size_t y = 0; y < H; ++y)
    if (memcmp(a + (y * W + x1) * 4, b + (y * W + x2) * 4, w * 16))
      return 0;
  return 1;
}

static double Furthest(const struct dvbridge_lut_chain* chain, const float* off, const float* with)
{
  double most = 0.0;
  for (size_t i = 0; i < N; i += 31)
  {
    double in[3], at[3];
    for (int c = 0; c < 3; ++c)
      in[c] = (double)off[i * 4 + c];
    dvbridge_lut_chain_at(chain, in, at);
    for (int c = 0; c < 3; ++c)
      most = fmax(most, fabs(at[c] - (double)with[i * 4 + c]));
  }
  return most;
}

// the same for the steps of a colour, which works on the light: the furthest that the light of a channel is, as a share
// of the brightest of its pixel (a channel that has next to nothing of it moves a lot in the signal of a gamma)
static double FurthestLight(const struct route* route, const struct dvbridge_lut_chain* chain, const float* off, const float* with)
{
  double most = 0.0;
  for (size_t i = 0; i < N; i += 31)
  {
    double in[3], at[3], top = 1e-3, far = 0.0;
    for (int c = 0; c < 3; ++c)
      in[c] = (double)off[i * 4 + c];
    dvbridge_lut_chain_at(chain, in, at);
    for (int c = 0; c < 3; ++c)
    {
      const double want = route->fine.pq ? dvbridge_pq_nits(at[c]) : 100.0 * pow(at[c], route->fine.gamma);
      const double got = route->fine.pq ? dvbridge_pq_nits((double)with[i * 4 + c]) : 100.0 * pow((double)with[i * 4 + c], route->fine.gamma);
      top = fmax(top, want);
      far = fmax(far, fabs(want - got));
    }
    most = fmax(most, far / top);
  }
  return most;
}

// The greys of the ramp of the picture drawn, against the curve that the renderer says of a mapping, or of it as a film of
// another peak: the furthest that one is from the other, in codes of 12-bit PQ
static const uint16_t* g_chart;

static double FurthestCurve(const struct dvbridge_renderer* r, const struct route* route, const struct dvbridge_hdr10_mapping* m,
                            float of_peak, const float* drawn, struct dvbridge_curve* told)
{
  enum { GREYS = W / 5 };
  static float film[GREYS][3], shown[GREYS][3];
  static double place[GREYS];
  double most = 0.0;
  if (!dvbridge_render_curve(r, m, of_peak, film[0], shown[0], 1, told))
    return 1e9;
  // (a curve that stays the same for every film goes on over all that a film may have, and one that takes a film up over
  // what is in it; the others, over what the display shows too)
  const double peak = m->shape.curve == DVBRIDGE_SHAPE_FIXED ? 10000.0
                      : m->expand                             ? (double)told->brightest
                                                              : fmax((double)told->brightest, (double)m->peak);
  for (int i = 0; i < GREYS; ++i)
  {
    const double e = fmin(fmax(((double)g_chart[128 * W + i * 5] - 64.0) / 876.0, 0.0), 1.0);
    double light = dvbridge_pq_nits(e);
    if (route->plain.hlg)
    {
      // (BT.2100: the light of the scene, and what a display of that peak shows of it)
      const double scene = e <= 0.5 ? e * e / 3.0 : (exp((e - 0.55991073) / 0.17883277) + 0.28466892) / 12.0;
      light = (double)told->film_peak * pow(scene, 1.2 * pow(1.111, log2((double)told->film_peak / 1000.0)));
    }
    // (its cell of the table of the curve, 1/64 of an octave of the light and 2^-40 (libplacebo-9996): where it begins,
    // its middle, its end, and how far into it this light is)
    int octave = 0;
    const double least = ldexp(1.0, -40);
    const double share = frexp(fmin(light / peak + least, 1.0 - 1e-9), &octave) * 128.0 - 64.0, cell = floor(share);
    for (int k = 0; k < 3; ++k)
      film[i][k] = (float)(peak * fmax(ldexp((64.0 + cell + 0.5 * k) / 128.0, octave) - least, 0.0));
    place[i] = share - cell;
  }
  if (!dvbridge_render_curve(r, m, of_peak, film[0], shown[0], 3 * GREYS, told))
    return 1e9;
  for (int i = 0; i < GREYS; ++i)
  {
    const float* p = drawn + (128 * W + i * 5) * 4;
    const double got = route->fine.pq ? (double)p[1] : dvbridge_pq_of((double)m->peak * pow(fmax((double)p[1], 0.0), route->fine.gamma));
    const double a = (double)shown[i][0], half = (double)shown[i][1], b = (double)shown[i][2], t = place[i];
    const double said = a + t * (4.0 * half - 3.0 * a - b + t * (2.0 * (a + b) - 4.0 * half));
    most = fmax(most, 4095.0 * fabs(got - dvbridge_pq_of(fmax(said, 0.0))));
  }
  return most;
}

// --- the same steps in the shaders of Kodi's own renderer (dvbridge_lut_glsl.h, gles_lut3d.frag)

#define KW 240
#define KH 135
static char* g_kodi_lut; // gles_lut3d_curve.frag and gles_lut3d.frag of the tree
static char* g_kodi_lut_plain; // ... the second alone

struct kodi_unit
{
  GLuint program, texture[DVBRIDGE_LUT_PARTS + 2];
  int missing;
};

static void Uniform(void* user, const char* name, const float (*v)[4], int count, int part)
{
  struct kodi_unit* u = user;
  const GLint at = glGetUniformLocation(u->program, name);
  // (one that the shader does not need, its values all optimised out, is not there)
  if (!v && at < 0)
    ++u->missing;
  if (v)
    glUniform4fv(at, count, v[0]);
  else
    glUniform1i(at, 2 + part);
}

static GLuint FloatTexture(int unit, int w, int h, GLenum internal, GLenum format, const float* texels)
{
  GLuint t;
  glGenTextures(1, &t);
  glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internal, w, h, 0, format, GL_FLOAT, texels);
  return t;
}

// The points of a picture through the chain by a shader of Kodi's: version 100 or 300, the signal in full range or
// limited, and the display's correction from the column from on. how far it is from dvbridge_lut_chain_at(), in the
// signal, and in the light of the pixel where the chain has a colour
static int Kodi_draws(const struct route* route, const struct dvbridge_lut_chain* chain, const float* off, int version, int limited,
                      float from, double* far, double* far_light)
{
  static float in[KW * KH * 4], got[KW * KH * 4];
  const double scale = limited ? 219.0 / 255.0 : 1.0, black = limited ? 16.0 / 255.0 : 0.0;
  for (size_t i = 0; i < KW * KH; ++i)
    for (int c = 0; c < 4; ++c)
      in[i * 4 + c] = c < 3 ? (float)((double)off[(i * (N / (KW * KH))) * 4 + c] * scale + black) : 1.0f;
  char* text = dvbridge_lut_glsl_text(chain);
  const int plain = dvbridge_lut_glsl_plain_file(chain), only = dvbridge_lut_glsl_only_plain_file(chain);
  const struct dvbridge_lut* file = chain->part[DVBRIDGE_LUT_PART_FILE];
  if ((!text && !only) || (text && !dvbridge_lut_glsl_shape(chain)))
    return 0;
  const char* const vertex[2] = {version == 100 ? "#version 100\nattribute vec4 at;\n" : "#version 300 es\nin vec4 at;\n",
                                 "void main() { gl_Position = at; }\n"};
  const char* const pixel[] = {version == 100 ? "#version 100\nprecision mediump float;\nuniform highp sampler2D picture;\n#define COLOUR gl_FragColor\n#define READ texture2D\n"
                                              : "#version 300 es\nprecision mediump float;\nuniform highp sampler2D picture;\nout highp vec4 COLOUR;\n#define READ texture\n",
                               plain ? (file->curve ? g_kodi_lut : g_kodi_lut_plain) : "", text ? text : "",
                               "void main() { highp vec4 rgb = READ(picture, gl_FragCoord.xy / vec2(240.0, 135.0));\n",
                               text ? "rgb.rgb = KodiLutChain(rgb.rgb);\n" : "rgb.rgb = KodiLut3d(rgb.rgb);\n", "COLOUR = rgb; }\n"};
  struct kodi_unit u = {0};
  char log[2048] = {0};
  u.program = glCreateProgram();
  for (int k = 0; k < 2; ++k)
  {
    const GLuint s = glCreateShader(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
    glShaderSource(s, k ? 6 : 2, k ? pixel : vertex, NULL);
    glCompileShader(s);
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    if (log[0] && strstr(log, "rror"))
      printf("shader %d: %s\n", version, log);
    glAttachShader(u.program, s);
    glDeleteShader(s);
  }
  glBindAttribLocation(u.program, 0, "at");
  glLinkProgram(u.program);
  GLint linked = 0;
  glGetProgramiv(u.program, GL_LINK_STATUS, &linked);
  free(text);
  if (!linked)
    return glDeleteProgram(u.program), 0;
  glUseProgram(u.program);
  GLint max = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max);
  struct dvbridge_lut_pack pack[DVBRIDGE_LUT_PARTS] = {{0}};
  char why[256] = {0};
  int ok = 1;
  for (int p = 0; p < DVBRIDGE_LUT_PARTS; ++p)
  {
    if (p == DVBRIDGE_LUT_PART_FILE && plain)
      continue;
    ok = ok && dvbridge_lut_pack_layout(chain->part[p], max, &pack[p], why, sizeof why);
    if (!ok || !pack[p].width)
      continue;
    u.texture[p] = FloatTexture(2 + p, pack[p].width, pack[p].height, GL_RGB32F, GL_RGB, NULL);
    for (int i = 0; i < pack[p].blocks; ++i)
    {
      int at[4];
      const float* texels = dvbridge_lut_pack_block(chain->part[p], &pack[p], i, at);
      if (at[2] > 0 && at[3] > 0)
        glTexSubImage2D(GL_TEXTURE_2D, 0, at[0], at[1], at[2], at[3], GL_RGB, GL_FLOAT, texels);
    }
  }
  dvbridge_lut_glsl_uniforms(chain, pack, Uniform, &u);
  if (plain)
  {
    struct dvbridge_lut_atlas a = {0};
    ok = ok && dvbridge_lut_atlas_make(file, max, &a, why, sizeof why);
    u.texture[DVBRIDGE_LUT_PART_FILE] = FloatTexture(2 + DVBRIDGE_LUT_PART_FILE, a.width, a.height, GL_RGB32F, GL_RGB, a.rgb);
    glUniform1i(glGetUniformLocation(u.program, "m_lut3d"), 2 + DVBRIDGE_LUT_PART_FILE);
    glUniform4fv(glGetUniformLocation(u.program, "m_lut3dGrid"), 1, a.grid);
    glUniform2fv(glGetUniformLocation(u.program, "m_lut3dIn"), 1, a.in);
    glUniform4fv(glGetUniformLocation(u.program, "m_lut3dShaper"), 1, a.shaper);
    glUniform2fv(glGetUniformLocation(u.program, "m_lut3dOut"), 1, a.out);
    if (a.curve_size)
    {
      u.texture[DVBRIDGE_LUT_PARTS] = FloatTexture(1, a.curve_width, a.curve_height, GL_RGB32F, GL_RGB, NULL);
      for (int row = 0; row < a.curve_height; ++row)
      {
        const int left = a.curve_size - row * a.curve_width, n = left < a.curve_width ? left : a.curve_width;
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, row, n, 1, GL_RGB, GL_FLOAT, file->curve + (size_t)row * (size_t)a.curve_width * 3);
      }
      glUniform1i(glGetUniformLocation(u.program, "m_lut3dCurveTable"), 1);
      glUniform4fv(glGetUniformLocation(u.program, "m_lut3dCurve"), 1, a.curve);
    }
    dvbridge_lut_atlas_free(&a);
  }
  u.texture[DVBRIDGE_LUT_PARTS + 1] = FloatTexture(0, KW, KH, GL_RGBA32F, GL_RGBA, in);
  glUniform1i(glGetUniformLocation(u.program, "picture"), 0);
  glUniform4f(glGetUniformLocation(u.program, "m_lut3dSignal"), (float)scale, (float)black, 1.0f, from);
  GLuint into, fbo, vao;
  glGenTextures(1, &into);
  glBindTexture(GL_TEXTURE_2D, into);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, KW, KH);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, into, 0);
  // (the picture again: the texture that is drawn into took its place on the unit)
  glBindTexture(GL_TEXTURE_2D, u.texture[DVBRIDGE_LUT_PARTS + 1]);
  static const float corners[] = {-1, -1, 3, -1, -1, 3};
  glGenVertexArrays(1, &vao);
  glBindVertexArray(vao);
  GLuint vbo;
  glGenBuffers(1, &vbo);
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof corners, corners, GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
  glDisable(GL_BLEND);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glColorMask(1, 1, 1, 1);
  glViewport(0, 0, KW, KH);
  ok = ok && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glReadPixels(0, 0, KW, KH, GL_RGBA, GL_FLOAT, got);
  ok = ok && glGetError() == GL_NO_ERROR && !u.missing;
  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glDeleteBuffers(1, &vbo);
  glDeleteVertexArrays(1, &vao);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &into);
  glDeleteTextures(DVBRIDGE_LUT_PARTS + 2, u.texture);
  glActiveTexture(GL_TEXTURE0);
  glUseProgram(0);
  glDeleteProgram(u.program);
  struct dvbridge_lut_chain film = {0};
  film.part[DVBRIDGE_LUT_PART_COLOUR] = chain->part[DVBRIDGE_LUT_PART_COLOUR];
  *far = *far_light = 0.0;
  for (size_t i = 0; ok && i < KW * KH; ++i)
  {
    const int bare = (float)(i % KW) + 0.5f < from;
    double c[3], want[3], top = 1e-3, light = 0.0;
    for (int k = 0; k < 3; ++k)
      c[k] = ((double)in[i * 4 + k] - black) / scale;
    dvbridge_lut_chain_at(bare ? &film : chain, c, want);
    for (int k = 0; k < 3; ++k)
    {
      const double is = ((double)got[i * 4 + k] - black) / scale;
      *far = fmax(*far, fabs(is - want[k]));
      const double a = route->fine.pq ? dvbridge_pq_nits(want[k]) : 100.0 * pow(fmax(want[k], 0.0), route->fine.gamma);
      const double b = route->fine.pq ? dvbridge_pq_nits(is) : 100.0 * pow(fmax(is, 0.0), route->fine.gamma);
      top = fmax(top, a);
      light = fmax(light, fabs(a - b));
    }
    *far_light = fmax(*far_light, light / top);
  }
  if (!ok)
    printf("Kodi's shader %d: not drawn%s%s\n", version, why[0] ? ": " : "", why);
  return ok;
}

static double Random(uint64_t* seed)
{
  *seed ^= *seed << 13;
  *seed ^= *seed >> 7;
  *seed ^= *seed << 17;
  return (double)(*seed >> 11) / 9007199254740992.0;
}

// the curves over random values: each always rises and stays between the black and the peak
static void Random_curves(void)
{
  uint64_t seed = 20261222;
  int shapes = 0, bad = 0, invalid = 0;
  double least = 1e9;
  for (int k = 0; k < 20000; ++k)
  {
    struct dvbridge_shape s = {0};
    float* const v[] = {&s.start, &s.shoulder, &s.midtones, &s.shadows};
    for (int i = 0; i < 4; ++i)
      *v[i] = (float)(k % 4 == 0 ? (Random(&seed) < 0.5 ? -1.0 : 1.0) : Random(&seed) * 2.0 - 1.0);
    const double peak = dvbridge_pq_of(pow(10.0, 1.3 + 2.7 * Random(&seed)));
    const double black = Random(&seed) < 0.5 ? 0.0 : dvbridge_pq_of(0.5 * Random(&seed)) * 0.5;
    const double most = Random(&seed) < 0.3 ? peak : peak + (1.0 - peak) * Random(&seed);
    s.curve = k % 3;
    s.made_for = (float)pow(10.0, 1.5 + 2.4 * Random(&seed));
    s.points = s.curve ? 1 + (int)(Random(&seed) * 15.99) : 0;
    double x = 0.0, y = 0.0;
    for (int i = 0; i < s.points; ++i)
    {
      x += (Random(&seed) + 0.01) / 17.0;
      y += Random(&seed) < 0.2 ? 0.0 : Random(&seed) / 12.0;
      s.point[i][0] = (float)dvbridge_pq_nits(x);
      s.point[i][1] = (float)dvbridge_pq_nits(fmin(y, 1.0));
    }
    if (!dvbridge_shape_valid(&s))
    {
      ++invalid;
      continue;
    }
    ++shapes;
    double before = -1.0, was = -1.0;
    for (int i = 0; i <= 512; ++i)
    {
      const double in = most * i / 512.0;
      // (under it, a curve that compresses in the way of the mapping's: it rises, up to the peak)
      const double base = black + (peak - black) * (1.0 - pow(1.0 - fmin(dvbridge_shape_before(&s, in, most) / most, 1.0), 1.3));
      const double out = dvbridge_shape_at(&s, in, base, most, black, peak);
      if (out < before - 1e-12 || out < black - 1e-12 || out > peak + 1e-12 || !isfinite(out))
        ++bad;
      if (i > 0 && !s.curve && s.start == 0.0f && base > was)
        least = fmin(least, (out - before) / (base - was));
      before = out;
      was = base;
    }
  }
  // how much of the slope the three bumps leave, alone
  for (int k = 0; k < 8; ++k)
  {
    struct dvbridge_shape s = {.shoulder = k & 1 ? 1.0f : -1.0f, .midtones = k & 2 ? 1.0f : -1.0f, .shadows = k & 4 ? 1.0f : -1.0f};
    double before = dvbridge_shape_at(&s, 0.0, 0.0, 0.7, 0.0, 0.7);
    for (int i = 1; i <= 4096; ++i)
    {
      const double u = 0.7 * i / 4096.0, out = dvbridge_shape_at(&s, u, u, 0.7, 0.0, 0.7);
      least = fmin(least, (out - before) / (0.7 / 4096.0));
      before = out;
    }
  }
  char what[256];
  snprintf(what, sizeof what, "%d random curves by hand (%d not a curve, refused): each rises and stays within the display's "
           "black and peak (%d points that do not); the three bumps leave %.3f of the slope at least", shapes, invalid, bad, least);
  Check(shapes > 15000 && !bad && least >= 0.3, what);
  bad = 0;
  for (int k = 0; k < 20000; ++k)
  {
    struct dvbridge_fine f = {.black = (float)(Random(&seed) * 10 - 5), .white = (float)(Random(&seed) * -50),
                              .gamma = (float)(Random(&seed) - 0.5), .temperature = (float)(4000 + 6000 * Random(&seed)),
                              .tint = (float)(Random(&seed) * 40 - 20)};
    for (int c = 0; c < 3; ++c)
    {
      f.gain[c] = (float)(Random(&seed) * 40 - 20);
      f.offset[c] = (float)(Random(&seed) * 10 - 5);
    }
    struct dvbridge_fine_signal s = {.pq = k & 1, .peak = pow(10.0, 1.7 + 2.3 * Random(&seed)), .gamma = 1.8 + Random(&seed)};
    memcpy(s.primaries, k & 1 ? dvbridge_xy_bt2020 : dvbridge_xy_bt709, sizeof s.primaries);
    const double top = s.pq ? dvbridge_pq_of(s.peak) : 1.0;
    for (int c = 0; c < 3; ++c)
    {
      double before = -1.0;
      for (int i = 0; i <= 256; ++i)
      {
        const double out = dvbridge_fine_at(&f, &s, c, top * i / 256.0);
        bad += !(out >= before - 1e-12 && out >= 0.0 && out <= top + 1e-12);
        before = out;
      }
    }
  }
  snprintf(what, sizeof what, "20000 random fine adjustments: what goes out rises with what comes in, and never passes the "
           "display's peak (%d points that do not)", bad);
  Check(!bad, what);
}

int main(int argc, char** argv)
{
  if (argc != 5 && argc != 6)
    return 2;
  setvbuf(stdout, NULL, _IOLBF, 0);
  size_t bytes = 0, listBytes = 0;
  uint16_t* chart = ReadAll(argv[1], &bytes);
  char* list = ReadAll(argv[2], &listBytes);
  const char *files = argv[3], *out = argv[4];
  if (!chart || bytes != N * 3 || !list)
    return fprintf(stderr, "inputs\n"), 1;
  {
    // the shaders of Kodi's renderer, in the tree that is tested
    const char* tree = getenv("HAND_KODI");
    char path[2][1024];
    size_t size[2] = {0};
    snprintf(path[0], sizeof path[0], "%s/system/shaders/GLES/2.0/gles_lut3d_curve.frag", tree ? tree : "");
    snprintf(path[1], sizeof path[1], "%s/system/shaders/GLES/2.0/gles_lut3d.frag", tree ? tree : "");
    char *curve = tree ? ReadAll(path[0], &size[0]) : NULL, *table = tree ? ReadAll(path[1], &size[1]) : NULL;
    if (!curve || !table)
      return fprintf(stderr, "Kodi's shaders\n"), 1;
    g_kodi_lut = calloc(1, size[0] + size[1] + 1);
    g_kodi_lut_plain = calloc(1, size[1] + 1);
    memcpy(g_kodi_lut, curve, size[0]);
    memcpy(g_kodi_lut + size[0], table, size[1]);
    memcpy(g_kodi_lut_plain, table, size[1]);
    free(curve);
    free(table);
  }
  g_chart = chart;
  Random_curves();
  Routes();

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
  g_gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  struct dvbridge_renderer* r = g_gl ? dvbridge_renderer_create_hdr10(g_gl->gpu, log) : NULL;
  float *off = malloc(N * 16), *with = malloc(N * 16), *again = malloc(N * 16);
  Check(r && off && with && again, "libplacebo and the renderer");
  if (!r || !off || !with || !again)
    return 1;

  GLuint tex[2];
  glGenTextures(2, tex);
  {
    uint16_t *y = malloc(N * 2), *c = malloc(N);
    const uint16_t *u = chart + N, *v = u + N / 4;
    for (size_t i = 0; i < N; ++i)
      y[i] = (uint16_t)(chart[i] << 6);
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
  Check(glGetError() == GL_NO_ERROR && dvbridge_gl_frame_import(&b, g_gl->gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_LEFT),
        "the chart imported (P010)");

  // --- the list: "route <name>" and the cases of it, "<name> key=value ...", then "refused <file>"
  const struct route* route = NULL;
  struct values centre = {0};
  dvbridge_fine_centre(&centre.fine);
  int cases = 0, asked = 0, centred = 0, applied = 0, unread = 0, refused = 0, read = 0;
  double furthest = 0.0, furthest_light = 0.0, kodi = 0.0, kodi_light = 0.0;
  int kodi_drawn = 0, kodi_asked = 0, curves = 0, curves_wrong = 0;
  double curve_far = 0.0, curve_least = 1e9;
  for (char *line = strtok(list, "\n"), *next; line; line = strtok(NULL, "\n"))
  {
    char name[64], what[512];
    int at = 0;
    if (sscanf(line, "%63s %n", name, &at) != 1)
      continue;
    char* rest = line + at;
    if (!strcmp(name, "refused"))
    {
      char why[256];
      struct dvbridge_lut* bad = Load(files, rest, why, sizeof why);
      printf("parse %s: %s%s\n", rest, bad ? "read" : "refused: ", bad ? "" : why);
      refused += !bad;
      read += bad != NULL;
      dvbridge_lut_free(&bad);
      continue;
    }
    if (!strcmp(name, "route"))
    {
      route = NULL;
      ++asked;
      for (int i = 0; i < g_count; ++i)
        if (!strcmp(g_routes[i].name, rest))
          route = &g_routes[i];
      const struct dvbridge_lut_chain none = {0};
      const int ok = route && Draw(r, &b.frame, &route->plain, &route->m, &none, off);
      snprintf(name, sizeof name, "%s-off", rest);
      // everything in its centre, set as Kodi sets it: nothing to apply, the same bytes
      struct drawn d;
      const int same = ok && Make(route, &centre, files, &d) && dvbridge_lut_chain_empty(&d.chain) &&
                       Draw(r, &b.frame, &route->plain, &d.m, &d.chain, with) && !dvbridge_render_lut_applied(r) && Same(off, with);
      centred += same;
      struct dvbridge_curve told = {0};
      if (ok && route->m.enabled)
      {
        const double far = FurthestCurve(r, route, &d.m, 0.0f, with, &told);
        printf("curve %s: %.3g codes of 12 bits apart; peak %g, black %g, brightest %g, %s%s%s\n", rest, far, (double)told.peak,
               (double)told.black, (double)told.brightest, told.sdr ? "sdr " : "", told.scene ? "scene " : "", told.own_curve ? "its own" : "");
        const float brightest = told.brightest;
        curve_far = fmax(curve_far, far);
        // ... and as a film of 1000 cd/m2, which is then drawn; the one of now is another where that one is
        if (!route->plain.hlg)
        {
          struct dvbridge_plain other = {.max_luma = 1000.0f, .min_luma = 0.005f};
          const double was = FurthestCurve(r, route, &d.m, 1000.0f, with, &told);
          const int drew = Draw(r, &b.frame, &other, &d.m, &d.chain, again);
          const double now = drew ? FurthestCurve(r, route, &d.m, 0.0f, again, &told) : 1e9;
          printf("curve %s of 1000 cd/m2: %.3g apart; what is drawn was %.3g from it\n", rest, now, was);
          curve_far = fmax(curve_far, now);
          // (a display that shows all of both shows each as it is)
          if ((brightest < 900.0f || brightest > 1100.0f) && route->m.peak < fmaxf(brightest, 1000.0f))
            curve_least = fmin(curve_least, was);
          // (what it says of another film peak is what the film of that peak has)
          Draw(r, &b.frame, &route->plain, &d.m, &d.chain, with);
          const double same_film = FurthestCurve(r, route, &d.m, 1000.0f, again, &told);
          curve_far = fmax(curve_far, same_film);
          ++curves;
          curves_wrong += told.scene || told.own_curve || told.brightest > 1000.5f;
        }
        ++curves;
      }
      if (!ok || !Write(out, name, off) || !same)
      {
        snprintf(what, sizeof what, "%s: drawn (%d), and every value in its centre the same bytes (%d)", rest, ok, same);
        Check(0, what);
        route = NULL;
      }
      continue;
    }
    if (!route)
      continue;
    struct values v = centre;
    int good = 1;
    for (char* key = rest; key && *key; key = next)
    {
      next = strchr(key, ' ');
      if (next)
        *next++ = 0;
      char* value = strchr(key, '=');
      if (value)
        *value++ = 0;
      good = good && value && Value(&v, key, value);
    }
    struct drawn d;
    good = good && Make(route, &v, files, &d);
    if (!good)
    {
      snprintf(what, sizeof what, "%s: the values of the case", name);
      Check(0, what);
      ++unread;
      continue;
    }
    ++cases;
    const int ok = Draw(r, &b.frame, &route->plain, &d.m, &d.chain, with);
    const int empty = dvbridge_lut_chain_empty(&d.chain);
    const int took = dvbridge_render_lut_applied(r) == !empty && !dvbridge_render_lut_failed(r);
    applied += ok && took && Changes(off, with);
    double far = 0.0;
    if (ok && !empty && dvbridge_shape_neutral(&d.m.shape) && !v.own[0])
    {
      const int light = d.chain.part[DVBRIDGE_LUT_PART_COLOUR] != NULL;
      far = light ? FurthestLight(route, &d.chain, off, with) : Furthest(&d.chain, off, with);
      if (light)
        furthest_light = fmax(furthest_light, far);
      else
        furthest = fmax(furthest, far);
    }
    printf("case %s: drawn %d, steps %s, said by dvbridge_lut_chain_at() within %.3g\n", name, ok, took ? "as asked" : "NOT as asked", far);
    // ... and by the shaders of Kodi's own renderer, where the steps are the case (each once: in its first two ways)
    if (ok && !empty && (route == &g_routes[0] || strstr(name, "asis")))
      for (int k = 0; k < 2; ++k)
      {
        double signal = 0.0, light = 0.0;
        ++kodi_asked;
        const int drew = Kodi_draws(route, &d.chain, off, k ? 300 : 100, k, k ? 100.0f : 0.0f, &signal, &light);
        kodi_drawn += drew;
        if (d.chain.part[DVBRIDGE_LUT_PART_COLOUR])
          kodi_light = fmax(kodi_light, light);
        else
          kodi = fmax(kodi, signal);
        if (!drew || (d.chain.part[DVBRIDGE_LUT_PART_COLOUR] ? light > 0.01 : signal > 1.0 / 16384.0))
          printf("kodi %s %d: drawn %d, %.3g apart, %.3g of the light\n", name, k ? 300 : 100, drew, signal, light);
      }
    // ... and the curve that is said is the one of the picture, where nothing else changes its greys
    if (ok && empty && d.m.enabled)
    {
      struct dvbridge_curve told = {0};
      const double curve = FurthestCurve(r, route, &d.m, 0.0f, with, &told);
      printf("curve %s: %.3g apart\n", name, curve);
      curve_far = fmax(curve_far, curve);
      ++curves;
    }
    if (!ok || !took || !Write(out, name, with))
    {
      snprintf(what, sizeof what, "%s: drawn (%d), its steps applied (%d)", name, ok, took);
      Check(0, what);
    }
    Unmake(&d);
  }
  {
    char what[256];
    snprintf(what, sizeof what, "every value in its centre: the same bytes, and nothing applied, in the %d ways", asked);
    // (all of them, but for the few of the altered variants: hand_check.py)
    Check(asked && centred == asked && (getenv("HAND_BRIEF") || asked == g_count), what);
    snprintf(what, sizeof what, "%d cases drawn, each changes the picture (%d) and has its steps applied", cases, applied);
    Check(cases > 0 && applied == cases && !unread, what);
    snprintf(what, sizeof what, "what dvbridge_lut_chain_at() works out is what is drawn: at most %.2g apart, and with colour %.2g of a pixel's light", furthest, furthest_light);
    Check(furthest <= 1.0 / 16384.0 && furthest_light > 0.0 && furthest_light <= 0.01, what);
    snprintf(what, sizeof what, "the shaders of Kodi's own renderer draw the same steps (%d of %d, GLSL ES 1.00 in full range and 3.00 in limited, to compare too): at most %.2g apart, and with colour %.2g of a pixel's light", kodi_drawn, kodi_asked, kodi, kodi_light);
    Check(kodi_asked > 0 && kodi_drawn == kodi_asked && kodi <= 1.0 / 16384.0 && kodi_light > 0.0 && kodi_light <= 0.01, what);
    snprintf(what, sizeof what, "the curve that dvbridge_render_curve() says is the one that is drawn (%d curves, %d wrong in what else is said): at most "
             "%.2g codes of 12-bit PQ apart, where a film of another peak is %.2g or more", curves, curves_wrong, curve_far, curve_least);
    Check(curves > 0 && !curves_wrong && curve_far <= 1.0 && curve_least > 4.0, what);
    snprintf(what, sizeof what, "the files that cannot be done exactly are refused, with why (%d; %d read)", refused, read);
    Check(refused > 0 && !read, what);
  }

  // --- to compare: the film's colour stays on both sides, and what corrects the display is on the right one only
  struct values all = centre;
  static const char* const some[][2] = {{"saturation", "20"}, {"hue", "4"}, {"sat-red", "-10"}, {"black", "0.6"},
                                        {"white", "-10"}, {"gamma", "0.1"}, {"red", "-3"}, {"bluelow", "0.4"},
                                        {"temperature", "6200"}, {"tint", "2"}, {"file", "table17.clf"},
                                        {"greys", "greys.cal"}, {"start", "0.4"}, {"shoulder", "0.3"},
                                        {"midtones", "-0.3"}, {"shadows", "0.3"}, {"colour", "0.5"}, {"over", "10:12,100:90"}};
  for (size_t i = 0; i < sizeof(some) / sizeof(*some); ++i)
    Value(&all, some[i][0], some[i][1]);
  struct drawn d;
  Check(Make(&g_routes[0], &all, files, &d), "everything at once");
  {
    struct dvbridge_lut_chain film = {0};
    film.part[DVBRIDGE_LUT_PART_COLOUR] = d.colour;
    int ok = Draw(r, &b.frame, &g_routes[0].plain, &d.m, &film, off) && Draw(r, &b.frame, &g_routes[0].plain, &d.m, &d.chain, with);
    dvbridge_render_set_lut_half(r, true);
    ok = ok && Draw(r, &b.frame, &g_routes[0].plain, &d.m, &d.chain, again);
    dvbridge_render_set_lut_half(r, false);
    Check(ok && !Same(off, with) && Halves(again, off, with),
          "to compare: its left half with the film's colour alone, its right half with everything, to the bit");
    // in 3D: the same piece of the film drawn in the place of each eye has everything that it has in 2D, and one eye what
    // the other has; and to compare, each eye has its two halves
    const struct dvbridge_view eyes[2] = {{0, 0, W / 2, (float)H, 0, 0, W / 2, H}, {0, 0, W / 2, (float)H, W / 2, 0, W / 2, H}};
    float* eye = malloc(N * 16);
    ok = eye && Draw(r, &b.frame, &g_routes[0].plain, &d.m, &film, off) && Draw(r, &b.frame, &g_routes[0].plain, &d.m, &d.chain, with);
    int each = ok, halves = ok;
    for (size_t e = 0; ok && e < 2; ++e)
    {
      const size_t at = e * W / 2;
      ok = DrawAt(r, &b.frame, &g_routes[0].plain, &d.m, &d.chain, eyes[e], eye);
      each = each && ok && SameAt(eye, at, with, 0, W / 2);
      dvbridge_render_set_lut_half(r, true);
      ok = ok && DrawAt(r, &b.frame, &g_routes[0].plain, &d.m, &d.chain, eyes[e], eye);
      dvbridge_render_set_lut_half(r, false);
      halves = halves && ok && SameAt(eye, at, off, 0, W / 4) && SameAt(eye, at + W / 4, with, W / 4, W / 4);
    }
    free(eye);
    Check(ok && each && !SameAt(off, 0, with, 0, W / 2), "in 3D each eye has the same steps as the picture in 2D, to the bit");
    Check(ok && halves, "... and to compare, each eye has its own two halves");
    // one value after another of the same signal: the picture of the last one, to the bit (nothing of the others stays)
    struct values other = all;
    Value(&other, "saturation", "-40");
    Value(&other, "gamma", "-0.2");
    Value(&other, "midtones", "0.8");
    struct drawn o;
    ok = Make(&g_routes[0], &other, files, &o) && Draw(r, &b.frame, &g_routes[0].plain, &o.m, &o.chain, again) && !Same(again, with) &&
         Draw(r, &b.frame, &g_routes[0].plain, &d.m, &d.chain, again);
    Check(ok && Same(again, with), "other values and then these again: the same bytes");
    Unmake(&o);
  }
  // --- what it costs, of the whole render (informative here: the processor draws it)
  {
    const struct dvbridge_lut_chain none = {0};
    struct dvbridge_lut_chain part[4] = {{{0}}};
    part[0].part[DVBRIDGE_LUT_PART_COLOUR] = d.colour;
    part[1].part[DVBRIDGE_LUT_PART_FINE] = d.fine;
    part[2].part[DVBRIDGE_LUT_PART_FILE] = d.file;
    part[3].part[DVBRIDGE_LUT_PART_GREYS] = d.greys;
    const struct
    {
      const char* name;
      const struct dvbridge_hdr10_mapping* m;
      const struct dvbridge_lut_chain* chain;
    } ways[] = {{"nothing", &g_routes[0].m, &none}, {"the curve", &d.m, &none}, {"colour", &g_routes[0].m, &part[0]},
                {"fine", &g_routes[0].m, &part[1]}, {"a .clf", &g_routes[0].m, &part[2]}, {"greys", &g_routes[0].m, &part[3]},
                {"all of it", &d.m, &d.chain}};
    printf("time of a render, best of 5, ms:");
    for (size_t w = 0; w < sizeof(ways) / sizeof(*ways); ++w)
    {
      double best = 1e9;
      dvbridge_render_hdr10_mapping(r, ways[w].m);
      dvbridge_render_set_luts(r, ways[w].chain);
      for (int k = 0; k < 6; ++k)
      {
        glFinish();
        const double t0 = NowMs();
        dvbridge_render_plain(r, &b.frame, &g_routes[0].plain, WHOLE, W, H);
        glFinish();
        best = k ? fmin(best, NowMs() - t0) : 1e9;
      }
      printf(" %s %.1f;", ways[w].name, best);
    }
    printf("\n");
  }
  dvbridge_render_set_luts(r, NULL);
  dvbridge_renderer_destroy(r);

  // --- Dolby Vision: native takes nothing of it, Low-Latency all
  if (argc == 6)
  {
    struct fid_picture p;
    struct fid_gl_layer blL = {0}, elL = {0};
    const int loaded = fid_load(argv[5], &p) && fid_upload(&blL, p.bl, p.bl_loc, 1) && fid_upload(&elL, p.el, p.el_loc, 1);
    struct dvbridge_gl_plane bp[3] = {{blL.tex[0], blL.w, blL.h}, {blL.tex[1], (blL.w + 1) / 2, (blL.h + 1) / 2}, {0, 0, 0}};
    struct dvbridge_gl_plane ep[3] = {{elL.tex[0], elL.w, elL.h}, {elL.tex[1], (elL.w + 1) / 2, (elL.h + 1) / 2}, {0, 0, 0}};
    struct dvbridge_gl_frame db = {0}, de = {0};
    struct dvbridge_renderer* dv = loaded ? dvbridge_renderer_create(g_gl->gpu, log) : NULL;
    const int imported = dv && dvbridge_gl_frame_import(&db, g_gl->gpu, DVBRIDGE_P010, blL.w, blL.h, bp, (enum AVChromaLocation)blL.loc) &&
                         dvbridge_gl_frame_import(&de, g_gl->gpu, DVBRIDGE_P010, elL.w, elL.h, ep, (enum AVChromaLocation)elL.loc);
    Check(imported, "the Dolby Vision picture");
    if (imported)
    {
      db.frame.enhancement_layer = &de.frame;
      const struct dvbridge_geometry geometry = {blL.w, blL.h, 0, 0, W, H};
      const struct dvbridge_lut_chain none = {0};
#define DRAW_DV(luts, into)                                                                                          \
  (dvbridge_render_set_luts(dv, (luts)),                                                                             \
   dvbridge_render_rgb(dv, &db.frame, p.meta, p.meta_size, (double)p.bl_pts, (double)p.bl_pts, geometry) &&          \
       ReadFloats(pl_opengl_unwrap(g_gl->gpu, dvbridge_render_texture(dv), NULL, NULL, NULL), (into)))
      int ok = DRAW_DV(&none, off) && DRAW_DV(&d.chain, with);
      Check(ok && !dvbridge_render_lut_applied(dv) && Same(off, with), "native Dolby Vision with all of it set: none applied, the same bytes");
      struct dvbridge_hdr10_mapping ll = {.enabled = true, .peak = 700.0f, .gamut = DVBRIDGE_HDR10_GAMUT_BT2020, .curve = DVBRIDGE_HDR10_CURVE_BT2390};
      ok = dvbridge_render_set_low_latency(dv, &ll) && DRAW_DV(&none, off);
      struct values in_ll = all;
      in_ll.shape = (struct dvbridge_shape){0};
      struct route at_ll = g_routes[1];
      at_ll.fine.peak = at_ll.colour.white = 700.0;
      memcpy(at_ll.colour.gamut, dvbridge_xy_bt2020, sizeof(at_ll.colour.gamut));
      struct drawn l;
      ok = ok && Make(&at_ll, &in_ll, files, &l) && DRAW_DV(&l.chain, with) && dvbridge_render_lut_applied(dv);
      // (its bars stay at code 0, whatever the display's black is: compared where there is a picture)
      double far = 0.0;
      size_t seen = 0;
      for (size_t i = 0; ok && i < N; i += 17)
      {
        if (off[i * 4] == 0.0f && off[i * 4 + 1] == 0.0f && off[i * 4 + 2] == 0.0f)
          continue;
        const double in[3] = {(double)off[i * 4], (double)off[i * 4 + 1], (double)off[i * 4 + 2]};
        double at[3];
        dvbridge_lut_chain_at(&l.chain, in, at);
        for (int c = 0; c < 3; ++c)
          far = fmax(far, fabs(at[c] - (double)with[i * 4 + c]));
        ++seen;
      }
      char what[256];
      snprintf(what, sizeof what, "Low-Latency with all of its steps: what dvbridge_lut_chain_at() says, within %.2g over %zu points", far, seen);
      Check(ok && seen > 100000 && far <= 1.0 / 16384.0, what);
      ll.shape = all.shape;
      ok = dvbridge_render_set_low_latency(dv, &ll) && DRAW_DV(&none, again) && !Same(off, again);
      ll.shape = (struct dvbridge_shape){0};
      ok = ok && dvbridge_render_set_low_latency(dv, &ll) && DRAW_DV(&none, again) && Same(off, again);
      Check(ok, "Low-Latency with the curve by hand changes, and without it again is the same bytes");
      Unmake(&l);
    }
    dvbridge_renderer_destroy(dv);
  }
  Unmake(&d);
  while (glGetError() != GL_NO_ERROR)
    ;
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
