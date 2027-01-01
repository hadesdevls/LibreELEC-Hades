// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): neutral grey out of every way in which the player
// makes the output picture itself (an outside report on another player, 2026-12: most greys of a ramp came out with
// R, G and B apart in its RGB output). A grey ramp (the 24 bands of llnits_test.c in the top half; every 10-bit code
// from 64 to 940, 4 columns each, in the bottom half; chroma 512), with an identity composer and the rest of the RPU
// of the inputs, in two colour spaces: profile 8.1 (BT.2020 YCbCr, PQ) and profile 5 (IPT-PQ-c2, the matrices of its
// RPU). Every pixel of the picture is checked:
//   - the bridge's own steps, exactly: a picture of floats that is exactly grey (every value of 16 bits, and every
//     level and every point halfway between two levels of 10 and 8 bits) copied as Kodi copies a picture for output
//     as HDR10 (dvbridge_gl_copy()) into 10 bits in full and in limited range (the RGB of an HDMI output), into 8 bits
//     (dithered: one threshold for the three components) and into half floats (the scanout of more than 10 bits; the
//     copy takes no target of finer floats, and Kodi has none): every pixel R = G = B;
//   - the ramp as HDR10 (dvbridge_render_hdr10(): Dolby Vision for output as HDR10), as mastered and adjusted to a
//     display of 1000 cd/m2 (P3, the trims applied), copied into the same targets (dvbridge_render_hdr10_store() told
//     the target first). libplacebo draws in 32-bit floats, and of a grey it gives components that differ in their
//     last bits (and, in profile 5, by what the fixed-point matrices of the RPU give: a few hundred thousandths): a
//     component then rounds a level apart from the others where the grey falls on the middle between two levels. So:
//     in half floats, the components of every pixel within half a 10-bit code of each other (a grey off by a fraction
//     of a chroma code, as a wrong offset of the chroma makes it, is past that: the same ramp with its chroma one code
//     off is checked to be seen), and in 10 and 8 bits no pixel more than one code apart; the pixels apart printed.
//     An output in YCbCr 4:2:2 (10 or 12 bits) is made of that RGB by the display engine; any YCbCr matrix gives a
//     grey's Cb and Cr at their middle from R = G = B;
//   - the ramp as Dolby Vision Low-Latency to the same display (packed as YCbCr 4:2:2 at 12 bits with no metadata,
//     dvbridge_gl_pack_no_metadata() through dvbridge_render_pack()): every chroma sample 2048, exactly;
//   - the Low-Latency test pattern at display limits near a rounding boundary: exact luma codes
//     at all 3840 columns, no reversal and neutral chroma throughout.
//   - the ramp as native Dolby Vision (the converted transport, dvbridge_render_pack()): every chroma sample 2048,
//     exactly, past the pixels whose least significant chroma bit carries the metadata (the first 16 rows);
//   - the ramp for displays of several peaks with a black of their own (the black level lift of BT.2390), as
//     Low-Latency and adjusted as HDR10 into 10 bits: still grey, a brighter code of the source never darker, and
//     every pixel where the lift of the same picture without a black puts it. The blacks are those that Low-Latency
//     and HDR10 can be given: from an EDID (0.27 cd/m2 at 350 at most in Hades' corpus) and set by hand (0.5 cd/m2, a
//     peak of 40): there the fixed power of 4 would turn the curve down just above black.
// Prints a "grey" line for each (pixels apart, the largest spread, the first pixel apart), "ok:"/"FAIL:" lines and
// "PASSED|FAILED".
// Usage: greyramp_test <profile8.meta> <p5-96.meta>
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

#include "dvbridge_gl_frame.h"
#include "dvbridge_gl_pack.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "pack_sources.h"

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

static double pq_of(double nits)
{
  const double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0, c1 = 3424.0 / 4096.0,
               c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
  const double y = pow(fmax(nits, 0.0) / 10000.0, m1);
  return pow((c1 + c2 * y) / (1 + c3 * y), m2);
}
static int code10_of(double nits) { return (int)floor(64.0 + 876.0 * pq_of(nits) + 0.5); }

static const double BANDS[] = {0.0,   0.005, 0.05,  0.1,   0.5,   1.0,   2.0,    5.0,    10.0,   20.0,   50.0,  100.0,
                               150.0, 203.0, 300.0, 381.0, 500.0, 600.0, 800.0, 1000.0, 1500.0, 2000.0, 3000.0, 4000.0};
#define NB ((int)(sizeof(BANDS) / sizeof(*BANDS)))

// the RPU of the case: an identity composer (a straight line from code 0 to 1023 in each component); the other blocks
// as the input RPU has them
static void* MakeRpu(const void* in, size_t bytes)
{
  void* m = malloc(bytes);
  memcpy(m, in, bytes);
  AVDOVIMetadata* md = m;
  AVDOVIRpuDataHeader* hd = av_dovi_get_header(md);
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
  return m;
}

static pl_opengl g_gl;
static pl_log g_log;
static struct dvbridge_gl_frame g_frame, g_off;

// how far apart the components of the picture come out: pixels apart, the largest spread, the first pixel apart
struct spread
{
  size_t apart;
  double most;
  long first;
};
static void Apart(struct spread* s, size_t i, double spread)
{
  if (spread > 0)
  {
    if (!s->apart)
      s->first = (long)i;
    ++s->apart;
    s->most = spread > s->most ? spread : s->most;
  }
}
// most: 0, every pixel exactly grey; else no spread above it (for floats, below it)
static int Say(const char* what, const struct spread* s, const char* unit, double most, int floats)
{
  printf("grey %s: %zu of %zu pixels apart, the largest spread %.9g %s", what, s->apart, N, s->most, unit);
  if (s->apart)
    printf(", the first at x %ld, GL row %ld", s->first % W, s->first / W);
  printf("\n");
  char line[300];
  int ok;
  if (most == 0)
  {
    snprintf(line, sizeof line, "%s: every pixel grey (%zu apart)", what, s->apart);
    ok = !s->apart;
  }
  else
  {
    snprintf(line, sizeof line, "%s: no pixel %s %.9g apart (the largest %.9g)", what, floats ? "as much as" : "more than",
             most, s->most);
    ok = s->apart <= N && (floats ? s->most < most : s->most <= most);
  }
  Check(ok, line);
  return ok;
}

// a framebuffer of a format, to copy into and read back
struct target
{
  const char* name;
  GLenum format;
  int limited;
  GLuint tex, fb;
  int levels;
};

static int MakeTarget(struct target* t)
{
  glGenTextures(1, &t->tex);
  glBindTexture(GL_TEXTURE_2D, t->tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, t->format, W, H);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, &t->fb);
  glBindFramebuffer(GL_FRAMEBUFFER, t->fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
  const int complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  t->levels = complete ? dvbridge_gl_copy_levels(t->fb) : -1;
  return complete && t->levels >= 0;
}

// the copy read back: R = G = B at every pixel
static void ReadTarget(const struct target* t, void* buf, struct spread* s)
{
  memset(s, 0, sizeof(*s));
  glBindFramebuffer(GL_FRAMEBUFFER, t->fb);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  if (t->format == GL_RGB10_A2)
  {
    uint32_t* w = buf;
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, w);
    for (size_t i = 0; i < N; ++i)
    {
      const int r = (int)(w[i] & 1023), g = (int)(w[i] >> 10 & 1023), b = (int)(w[i] >> 20 & 1023);
      const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
      Apart(s, i, hi - lo);
    }
  }
  else if (t->format == GL_RGBA8)
  {
    uint8_t* p = buf;
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, p);
    for (size_t i = 0; i < N; ++i)
    {
      const int r = p[4 * i], g = p[4 * i + 1], b = p[4 * i + 2];
      const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
      Apart(s, i, hi - lo);
    }
  }
  else
  {
    float* f = buf;
    glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, f);
    for (size_t i = 0; i < N; ++i)
    {
      const float r = f[4 * i], g = f[4 * i + 1], b = f[4 * i + 2];
      const float hi = fmaxf(r, fmaxf(g, b)), lo = fminf(r, fminf(g, b));
      Apart(s, i, (double)(hi - lo));
    }
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (glGetError() != GL_NO_ERROR)
    s->apart = N + 1;
}

// the chroma of the 12-bit YCbCr 4:2:2 transport (pack_gles300.frag, step 6: red = chroma bits 11..4, blue = chroma
// bits 3..0 above luma bits 3..0) at 2048 at every pixel from raster row `from` on (flip_y: GL row 0 is the raster's
// last); spread: how far from 2048
static void ReadPacked(GLuint fb, uint8_t* p, int from, struct spread* s)
{
  memset(s, 0, sizeof(*s));
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, p);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  for (size_t i = 0; i < N; ++i)
  {
    if ((long)(H - 1 - (long)(i / W)) < from)
      continue;
    const int chroma = p[4 * i] << 4 | p[4 * i + 2] >> 4;
    Apart(s, i, abs(chroma - 2048));
  }
  if (glGetError() != GL_NO_ERROR)
    s->apart = N + 1;
}

// the ramp of the bottom half (a code of the source every 4 columns, 64 to 940): the signal of a row well inside it, one
// value a code, from 0 to 1 (Low-Latency: the luma of the transport; else the green of 10 bits in full range), the
// other rows and columns of the code the same
#define CODES 877
static int ReadRamp(GLuint fb, int packed, void* buf, double out[CODES])
{
  uint8_t* p = buf;
  uint32_t* w = buf;
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  if (packed)
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, p);
  else
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, w);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (glGetError() != GL_NO_ERROR)
    return 0;
  int same = 1;
  for (int c = 0; c < CODES; ++c)
    for (int r = 200; r < 800; r += 200) // (GL rows: the raster's bottom half is the first half of them)
      for (int x = 1; x < 3; ++x)
      {
        const size_t i = (size_t)r * W + (size_t)c * 4 + (size_t)x;
        const double v = packed ? ((p[4 * i + 1] << 4 | (p[4 * i + 2] & 15)) - 256) / 3504.0
                                : (double)(w[i] >> 10 & 1023) / 1023.0;
        if (r == 200 && x == 1)
          out[c] = v;
        same = same && out[c] == v;
      }
  return same;
}

// the ramp with the display's black against the same without it: never down, and at every code the lift of BT.2390
// (E3 = E2 + b (1 - E2)^p, p = min(1 / b, 4)) of what the picture was without it, within a code of the signal
static void CheckLift(const char* what, const double* plain, const double* lifted, double peak, double black, double step)
{
  char line[400];
  const double top = pq_of(peak), b = pq_of(black) / top, power = fmin(1.0 / b, 4.0);
  int down = 0, first = -1, off = 0;
  double drop = 0.0, most = 0.0;
  for (int c = 0; c < CODES; ++c)
  {
    if (c && lifted[c] < lifted[c - 1])
    {
      first = first < 0 ? c : first;
      ++down;
    }
    for (int k = 0; k < c && c < 400; ++k)
      drop = fmax(drop, lifted[k] - lifted[c]);
    const double e = fmin(plain[c] / top, 1.0), want = (e + b * pow(1.0 - e, power)) * top;
    const double d = fabs(lifted[c] - want) / step;
    most = fmax(most, d);
    off += d > 1.05;
  }
  printf("lift %s: b %.4f, power %.3f, black at %.1f codes of the signal, the ramp goes down %d times (first at code %d of "
         "the source), %.1f codes at most, the farthest from the curve %.2f codes\n",
         what, b, power, lifted[0] / step, down, first < 0 ? -1 : first + 64, drop / step, most);
  snprintf(line, sizeof line, "%s: a brighter code is never darker", what);
  Check(!down, line);
  snprintf(line, sizeof line, "%s: every code on the lift of BT.2390 (%d off)", what, off);
  Check(!off, line);
}

// A row of the second quarter of the Low-Latency pattern, after the display black and peak
// and the 12-bit packing. The reference comes directly from the luminances and the column.
static int PatternRow(GLuint fb, uint8_t* pixels, double peak, double black)
{
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, H - 1 - 800, W, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (glGetError() != GL_NO_ERROR)
    return 0;

  const double top = pq_of(peak), bottom = black ? pq_of(black) : 0.0;
  const double power = bottom ? fmin(4.0, top / bottom) : 4.0;
  int previous = 0;
  for (int x = 0; x < W; ++x)
  {
    const uint8_t* p = pixels + 4 * x;
    const int y = (p[1] << 4) | (p[2] & 15);
    const int c = (p[0] << 4) | (p[2] >> 4);
    const double level = (double)x / (W - 1);
    const int want = (int)lround(256.0 + 3504.0 * (top * level + bottom * pow(1.0 - level, power)));
    if (c != 2048 || y < previous || y != want)
    {
      printf("pattern x %d: Y %d, expected %d, previous %d, chroma %d\n", x, y, want, previous, c);
      return 0;
    }
    previous = y;
  }
  return 1;
}

static struct dvbridge_hdr10_mapping Display(void)
{
  struct dvbridge_hdr10_mapping m;
  memset(&m, 0, sizeof(m));
  m.enabled = true;
  m.peak = 1000.0f;
  m.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
  m.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
  m.trims = true;
  return m;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc != 3)
    return 2;
  void* metas[2];
  size_t sizes[2];
  for (int k = 0; k < 2; ++k)
  {
    FILE* f = fopen(argv[1 + k], "rb");
    if (!f)
      return 2;
    fseek(f, 0, SEEK_END);
    sizes[k] = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    void* in = aligned_alloc(64, (sizes[k] + 63) / 64 * 64);
    if (fread(in, 1, sizes[k], f) != sizes[k])
      return 2;
    fclose(f);
    void* rpu = MakeRpu(in, sizes[k]);
    metas[k] = aligned_alloc(64, (sizes[k] + 63) / 64 * 64);
    memcpy(metas[k], rpu, sizes[k]);
    free(rpu);
    free(in);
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
  g_log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  g_gl = pl_opengl_create(g_log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                  .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!g_gl)
    return 1;

  // the grey ramp, P010 (10-bit codes in the high bits), limited range, chroma 512
  const int bw = W / NB;
  uint16_t* y = malloc(N * 2);
  uint16_t* uv = malloc(N);
  for (int r = 0; r < H; ++r)
    for (int x = 0; x < W; ++x)
    {
      int code;
      if (r < H / 2)
        code = code10_of(BANDS[x / bw < NB ? x / bw : NB - 1]);
      else
        code = 64 + x / 4 > 940 ? 940 : 64 + x / 4;
      y[(size_t)r * W + x] = (uint16_t)(code << 6);
    }
  for (size_t i = 0; i < N / 2; ++i)
    uv[i] = (uint16_t)(512 << 6);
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
  const struct dvbridge_gl_plane planes[3] = {{tex[0], W, H}, {tex[1], W / 2, H / 2}, {0, 0, 0}};
  Check(glGetError() == GL_NO_ERROR &&
            dvbridge_gl_frame_import(&g_frame, g_gl->gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_TOPLEFT),
        "the grey ramp imported (P010)");
  // the same ramp with its chroma a code off grey (513: Cb and Cr both)
  for (size_t i = 0; i < N / 2; ++i)
    uv[i] = (uint16_t)(513 << 6);
  GLuint offTex = 0;
  glGenTextures(1, &offTex);
  glBindTexture(GL_TEXTURE_2D, offTex);
  glTexImage2D(GL_TEXTURE_2D, 0, 0x822C /* RG16 */, W / 2, H / 2, 0, GL_RG, GL_UNSIGNED_SHORT, uv);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glBindTexture(GL_TEXTURE_2D, 0);
  const struct dvbridge_gl_plane offPlanes[3] = {{tex[0], W, H}, {offTex, W / 2, H / 2}, {0, 0, 0}};
  Check(glGetError() == GL_NO_ERROR &&
            dvbridge_gl_frame_import(&g_off, g_gl->gpu, DVBRIDGE_P010, W, H, offPlanes, AVCHROMA_LOC_TOPLEFT),
        "the ramp with its chroma a code off imported (P010)");
  void* buf = malloc(N * 16);

  // the targets of the copy (Kodi's window of an HDMI output: 10 bits; 8 bits; the scanout of more than 10 bits, half
  // floats, the finest that the copy takes: dvbridge_gl_copy_levels() refuses a target of 32-bit floats)
  struct target targets[] = {
      {"10-bit full range", GL_RGB10_A2, 0, 0, 0, 0},
      {"10-bit limited range", GL_RGB10_A2, 1, 0, 0, 0},
      {"8-bit full range, dithered", GL_RGBA8, 0, 0, 0, 0},
      {"half floats", GL_RGBA16F, 0, 0, 0, 0},
  };
  const int NT = (int)(sizeof(targets) / sizeof(*targets));
  for (int t = 0; t < NT; ++t)
  {
    char line[200];
    const int made = MakeTarget(&targets[t]);
    snprintf(line, sizeof line, "the target %s made (levels %d)", targets[t].name, targets[t].levels);
    Check(made, line);
  }
  struct dvbridge_gl_copier* copier = dvbridge_gl_copier_create();
  Check(copier != NULL, "the copier made");
  // half a 10-bit code: the most that the components of a grey may differ by in half floats (a half float is a step of
  // 1/2048 from 0.5 to 1, so one step apart is within it and two are not)
  const double HALF_CODE = 0.5 / 1023.0;
  char what[300];

  // the bridge's own steps, exactly: a picture of floats that is exactly grey copied into each target
  {
    float* grey = malloc(N * 16);
    for (size_t i = 0; i < N; ++i)
    {
      const size_t k = i % (65536 + 2048 + 512);
      // every value of 16 bits; every level of 10 bits and the point halfway to the next; the same of 8 bits
      const double v = k < 65536          ? k / 65535.0
                       : k < 65536 + 2048 ? ((k - 65536) / 2) / 1023.0 + ((k - 65536) % 2) * 0.5 / 1023.0
                                          : ((k - 65536 - 2048) / 2) / 255.0 + ((k - 65536 - 2048) % 2) * 0.5 / 255.0;
      grey[4 * i] = grey[4 * i + 1] = grey[4 * i + 2] = (float)v;
      grey[4 * i + 3] = 1.0f;
    }
    GLuint gt = 0;
    glGenTextures(1, &gt);
    glBindTexture(GL_TEXTURE_2D, gt);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, W, H);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, grey);
    glBindTexture(GL_TEXTURE_2D, 0);
    free(grey);
    for (int t = 0; t < NT && copier; ++t)
    {
      struct target* tg = &targets[t];
      snprintf(what, sizeof what, "synthetic grey, %s", tg->name);
      if (!dvbridge_gl_copy(copier, gt, tg->fb, W, H, 0, 0, W, H, true, tg->limited) || glGetError() != GL_NO_ERROR)
        Check(0, what);
      else
      {
        struct spread s;
        ReadTarget(tg, buf, &s);
        Say(what, &s, tg->format == GL_RGBA16F ? "" : "codes", 0, 0);
      }
    }
    glDeleteTextures(1, &gt);
  }

  // the transport: RGBA8, as hlg8_test.c packs it
  GLuint packTex = 0, packFb = 0;
  glGenTextures(1, &packTex);
  glBindTexture(GL_TEXTURE_2D, packTex);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, &packFb);
  glBindFramebuffer(GL_FRAMEBUFFER, packFb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, packTex, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  struct dvbridge_gl_packer* packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  Check(packer != NULL, "the packer made");

  static const char* const PROFILE[2] = {"profile 8.1", "profile 5"};
  const struct dvbridge_view view = {0, 0, W, H, 0, 0, W, H};
  const struct dvbridge_geometry geometry = {W, H, 0, 0, W, H};
  // (k 2: the ramp of profile 8.1 with its chroma a code off grey, as mastered into half floats: the check must see it)
  for (int k = 0; k < 3; ++k)
  {
    const int prof = k == 2 ? 0 : k;
    const struct dvbridge_gl_frame* frame = k == 2 ? &g_off : &g_frame;
    // as HDR10: as mastered and adjusted to the display, into each target
    for (int mapped = 0; mapped < (k == 2 ? 1 : 2); ++mapped)
      for (int t = (k == 2 ? NT - 1 : 0); t < NT && copier; ++t)
      {
        struct target* tg = &targets[t];
        struct dvbridge_renderer* r = dvbridge_renderer_create_hdr10(g_gl->gpu, g_log);
        const struct dvbridge_hdr10_mapping m = Display();
        int ok = r && dvbridge_render_hdr10_mapping(r, mapped ? &m : NULL);
        if (ok)
          dvbridge_render_hdr10_store(r, tg->levels, tg->limited);
        ok = ok && dvbridge_render_hdr10(r, &frame->frame, metas[prof], sizes[prof], 0.0, NAN, view, W, H);
        const pl_tex lt = ok ? dvbridge_render_hdr10_last(r) : NULL;
        const GLuint id = lt ? pl_opengl_unwrap(g_gl->gpu, lt, NULL, NULL, NULL) : 0;
        ok = id && dvbridge_gl_copy(copier, id, tg->fb, W, H, 0, 0, W, H, true, tg->limited);
        snprintf(what, sizeof what, "%s%s as HDR10 %s, %s", PROFILE[prof], k == 2 ? " with its chroma a code off grey" : "",
                 mapped ? "adjusted to 1000 cd/m2" : "as mastered", tg->name);
        if (!ok)
        {
          printf("not drawn %s: refused %s; not drawn %s\n", what,
                 r && dvbridge_render_refused(r) ? dvbridge_render_refused(r) : "-",
                 r && dvbridge_render_not_drawn(r) ? dvbridge_render_not_drawn(r) : "-");
          Check(0, what);
        }
        else
        {
          struct spread s;
          ReadTarget(tg, buf, &s);
          if (k == 2)
          {
            printf("grey %s: %zu of %zu pixels apart, the largest spread %.9g\n", what, s.apart, N, s.most);
            snprintf(what, sizeof what, "the check of half floats sees a grey whose chroma is a code off (spread %.9g, "
                     "half a 10-bit code %.9g)", s.most, HALF_CODE);
            Check(s.most >= HALF_CODE, what);
          }
          else if (tg->format == GL_RGBA16F)
            Say(what, &s, "", HALF_CODE, 1);
          else
            Say(what, &s, "codes", 1, 0);
        }
        dvbridge_renderer_destroy(r);
      }
    if (k == 2)
      continue;

    // Low-Latency to the display, and native (the converted transport)
    for (int ll = 1; ll >= 0 && packer; --ll)
    {
      struct dvbridge_renderer* r = dvbridge_renderer_create(g_gl->gpu, g_log);
      const struct dvbridge_hdr10_mapping m = Display();
      int ok = r && (!ll || dvbridge_render_set_low_latency(r, &m));
      ok = ok && dvbridge_render_rgb(r, &g_frame.frame, metas[k], sizes[k], 0.0, NAN, geometry);
      ok = ok && dvbridge_render_pack(r, packer, packFb, W, H, true, DVBRIDGE_COVER_NONE);
      snprintf(what, sizeof what, "%s %s, YCbCr 4:2:2 12 bits", PROFILE[k],
               ll ? "as Dolby Vision Low-Latency to 1000 cd/m2" : "as native Dolby Vision (the converted transport)");
      if (!ok)
      {
        printf("not drawn %s: refused %s; not drawn %s\n", what,
               r && dvbridge_render_refused(r) ? dvbridge_render_refused(r) : "-",
               r && dvbridge_render_not_drawn(r) ? dvbridge_render_not_drawn(r) : "-");
        Check(0, what);
      }
      else
      {
        struct spread s;
        ReadPacked(packFb, buf, ll ? 0 : 16, &s);
        Say(what, &s, "codes from 2048", 0, 0);
      }
      dvbridge_renderer_destroy(r);
    }
  }

  // The first four displays put the peak or black on the wrong side of a half code in single
  // precision. Rescaling the whole ramp to fix its limits shifts interior samples in the next two.
  // Also check a black above a quarter of the peak in PQ, which uses a power below four.
  static const struct
  {
    float peak, black;
  } LIMITS[] = {{440, 0}, {3430, 0}, {1000, 0.283f}, {1000, 0.4485f}, {50, 0.05f}, {1260, 0.005f}, {40, 0.5f}};
  for (size_t i = 0; i < sizeof(LIMITS) / sizeof(*LIMITS) && packer; ++i)
  {
    struct dvbridge_hdr10_mapping m = Display();
    m.trims = false;
    m.peak = LIMITS[i].peak;
    m.black = LIMITS[i].black;
    struct dvbridge_renderer* r = dvbridge_renderer_create(g_gl->gpu, g_log);
    int ok = r && dvbridge_render_set_low_latency(r, &m);
    if (ok)
      dvbridge_render_set_ll_pattern(r, true);
    ok = ok && dvbridge_render_rgb(r, &g_frame.frame, metas[0], sizes[0], 0.0, NAN, geometry) &&
         dvbridge_render_pack(r, packer, packFb, W, H, true, DVBRIDGE_COVER_NONE) &&
         PatternRow(packFb, buf, m.peak, m.black);
    snprintf(what, sizeof what, "Low-Latency pattern, peak %.0f cd/m2, black %.4f, exact luma at every column",
             m.peak, m.black);
    Check(ok, what);
    dvbridge_renderer_destroy(r);
  }

  // the display's black: Low-Latency and HDR10 adjusted to it, each against the same display with none
  static const struct
  {
    float peak, black;
  } SHOWN[] = {{1000, 0.0005f}, {1000, 0.005f}, {600, 0.05f}, {350, 0.27f}, {100, 0.5f}, {60, 0.5f}, {40, 0.5f}, {40, 0.02f}};
  double plain[CODES], lifted[CODES];
  float had = 0.0f;
  for (int packed = 1; packed >= 0 && packer && copier; --packed)
    for (size_t d = 0; d < sizeof(SHOWN) / sizeof(*SHOWN); ++d)
      for (int with = d && SHOWN[d].peak == had ? 1 : 0; with < 2; ++with)
      {
        struct dvbridge_hdr10_mapping m = Display();
        m.peak = SHOWN[d].peak;
        m.trims = false;
        m.black = with ? SHOWN[d].black : 0.0f;
        had = m.peak;
        struct dvbridge_renderer* r =
            packed ? dvbridge_renderer_create(g_gl->gpu, g_log) : dvbridge_renderer_create_hdr10(g_gl->gpu, g_log);
        int ok = r != NULL;
        if (packed)
          ok = ok && dvbridge_render_set_low_latency(r, &m) &&
               dvbridge_render_rgb(r, &g_frame.frame, metas[0], sizes[0], 0.0, NAN, geometry) &&
               dvbridge_render_pack(r, packer, packFb, W, H, true, DVBRIDGE_COVER_NONE);
        else
        {
          ok = ok && dvbridge_render_hdr10_mapping(r, &m);
          if (ok)
            dvbridge_render_hdr10_store(r, targets[0].levels, false);
          ok = ok && dvbridge_render_hdr10(r, &g_frame.frame, metas[0], sizes[0], 0.0, NAN, view, W, H);
          const pl_tex lt = ok ? dvbridge_render_hdr10_last(r) : NULL;
          const GLuint id = lt ? pl_opengl_unwrap(g_gl->gpu, lt, NULL, NULL, NULL) : 0;
          ok = id && dvbridge_gl_copy(copier, id, targets[0].fb, W, H, 0, 0, W, H, true, false);
        }
        snprintf(what, sizeof what, "%s to %.0f cd/m2, black %.4f", packed ? "Low-Latency" : "HDR10 adjusted", m.peak,
                 m.black);
        if (!ok)
          Check(0, what);
        else
        {
          struct spread s;
          if (packed)
            ReadPacked(packFb, buf, 0, &s);
          else
            ReadTarget(&targets[0], buf, &s);
          Say(what, &s, "codes", packed ? 0 : 1, 0);
          const int same = ReadRamp(packed ? packFb : targets[0].fb, packed, buf, with ? lifted : plain);
          if (!packed && !same)
            printf("ramp %s: a code of the source comes out in more than one of the output\n", what);
          if (packed)
          {
            snprintf(what + strlen(what), sizeof what - strlen(what), ", one value a code");
            Check(same, what);
            *strrchr(what, ',') = 0;
          }
          if (with)
            CheckLift(what, plain, lifted, m.peak, m.black, packed ? 1.0 / 3504.0 : 1.0 / 1023.0);
        }
        dvbridge_renderer_destroy(r);
      }
  free(buf);
  free(y);
  free(uv);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
