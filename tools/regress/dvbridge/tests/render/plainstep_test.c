// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): what an HDR10 or HLG picture gives up where the
// graphics do not keep up with it (dvbridge_plain::step, dvbridge_render_plain_levels()), on the software OpenGL ES.
// Pictures of 3840x2160 (4:2:0, 10 bits) drawn for an output of 1920x1080, 1280x720 and 3840x2160, mapped to SDR and as
// they are, at each level:
//   - level 0, before and after the others, and what has no levels (as it is at its size, SDR): the same bytes;
//   - level 1 and 2: how far from level 0, in codes of 8 bits and in Delta E ITP, against what the command line allows;
//   - level 2 is not moved: where quiet waves, of the luma and then of the chroma, are in the picture that is shown, by
//     their phase (and so those of level 0);
//   - a picture that the processor decodes (10 bits at the low end of 16) at level 2 as the one of the graphics is;
//   - the levels that are told.
// Prints a line "level" for each measurement, "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: plainstep_test <yuv420p10le, 3840x2160, BT.2020, limited> <pq|hlg> <max luma> <maxcll>
//                       <mean Delta E ITP allowed at level 1> <... at level 2> [<timed draws>]
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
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

#define W 3840
#define H 2160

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
  void* p = malloc((size_t)n);
  *size = p ? fread(p, 1, (size_t)n, f) : 0;
  fclose(f);
  return p;
}

static double NowMs(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static pl_opengl g_gl;

static int Read(struct dvbridge_renderer* r, int w, int h, float* into)
{
  const pl_tex tex = dvbridge_render_hdr10_texture(r);
  const GLuint t = tex ? pl_opengl_unwrap(g_gl->gpu, tex, NULL, NULL, NULL) : 0;
  if (!t)
    return 0;
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, into);
  const int read = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  return read;
}

static double PQ(double v)
{
  const double p = pow(fmax(v, 0) / 10000, 2610.0 / 16384);
  return pow((3424.0 / 4096 + 2413.0 / 128 * p) / (1 + 2392.0 / 128 * p), 2523.0 / 32);
}

// I, T, P (BT.2124) of a pixel of an SDR output (BT.709, a gamma of 2.4, 100 cd/m2)
static void ITP(const float* rgb, double* out)
{
  double c[3], k[3];
  for (int i = 0; i < 3; ++i)
    c[i] = 100 * pow(fmin(fmax(rgb[i], 0), 1), 2.4);
  k[0] = 0.627404 * c[0] + 0.329283 * c[1] + 0.043313 * c[2];
  k[1] = 0.069097 * c[0] + 0.919540 * c[1] + 0.011362 * c[2];
  k[2] = 0.016391 * c[0] + 0.088013 * c[1] + 0.895595 * c[2];
  const double l = PQ((1688 * k[0] + 2146 * k[1] + 262 * k[2]) / 4096);
  const double m = PQ((683 * k[0] + 2951 * k[1] + 462 * k[2]) / 4096);
  const double s = PQ((99 * k[0] + 309 * k[1] + 3688 * k[2]) / 4096);
  out[0] = (l + m) / 2;
  out[1] = 0.5 * (6610 * l - 13613 * m + 7003 * s) / 4096;
  out[2] = (17933 * l - 17390 * m - 543 * s) / 4096;
}

// a picture of 4:2:0 in two textures (as the graphics decode it: 10 bits at the high end of 16) or in three (as the
// processor does: at the low end)
static int Import(struct dvbridge_gl_frame* into, const uint16_t* bl, int planar)
{
  GLuint tex[3];
  const size_t n = (size_t)W * H;
  uint16_t* y = malloc(n * 2);
  uint16_t* c = malloc(n);
  for (size_t i = 0; i < n; ++i)
    y[i] = (uint16_t)(bl[i] << (planar ? 0 : 6));
  for (size_t i = 0; i < n / 4; ++i)
  {
    c[i * 2] = (uint16_t)(bl[n + i] << 6);
    c[i * 2 + 1] = (uint16_t)(bl[n + n / 4 + i] << 6);
  }
  glGenTextures(3, tex);
  for (int p = 0; p < (planar ? 3 : 2); ++p)
  {
    glBindTexture(GL_TEXTURE_2D, tex[p]);
    if (p && !planar)
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822C /* RG16 */, W / 2, H / 2, 0, GL_RG, GL_UNSIGNED_SHORT, c);
    else if (p)
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /* R16 */, W / 2, H / 2, 0, GL_RED, GL_UNSIGNED_SHORT,
                   bl + n + (size_t)(p - 1) * n / 4);
    else
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822A, W, H, 0, GL_RED, GL_UNSIGNED_SHORT, y);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  free(y);
  free(c);
  const struct dvbridge_gl_plane planes[3] = {
      {tex[0], W, H}, {tex[1], W / 2, H / 2}, {planar ? tex[2] : 0, planar ? W / 2 : 0, planar ? H / 2 : 0}};
  return glGetError() == GL_NO_ERROR &&
         dvbridge_gl_frame_import(into, g_gl->gpu, planar ? DVBRIDGE_YUV420P10 : DVBRIDGE_P010, W, H, planes,
                                  AVCHROMA_LOC_TOPLEFT);
}

static int Cmp(const void* a, const void* b)
{
  const float x = *(const float*)a, y = *(const float*)b;
  return x < y ? -1 : x > y;
}

// the same bytes in the place of the picture (what is around it is left as it was: PL_CLEAR_SKIP)
static int Same(const float* a, const float* b, int w, struct dvbridge_view v)
{
  for (int y = v.dst_y; y < v.dst_y + v.dst_height; ++y)
    if (memcmp(a + ((size_t)y * w + v.dst_x) * 4, b + ((size_t)y * w + v.dst_x) * 4, (size_t)v.dst_width * 16))
      return 0;
  return 1;
}

// where the waves that were drawn are, in shown pixels from where they have to be: their phase, across and down, over a
// window that fades to nothing at the edges of the picture (the filters reach beyond them, and the waves end anywhere).
// The luma's are of 37 by 41 samples, in the mean of the three colours; the chroma's of 29 by 31 of its own, which lie
// in the place of every other one of the luma, in blue less red.
static void Place(const float* a, int w, struct dvbridge_view v, int chroma, double* across, double* down)
{
  const double lx = chroma ? 58 : 37, ly = chroma ? 62 : 41;
  const double sx = (v.src_x1 - v.src_x0) / (double)v.dst_width, sy = (v.src_y1 - v.src_y0) / (double)v.dst_height;
  double sc = 0, cc = 0, ss = 0;
  for (int y = 0; y < v.dst_height; ++y)
  {
    const double ty = 2 * M_PI * (v.src_y0 + (y + 0.5) * sy - 0.5) / ly;
    double row[2] = {0, 0};
    for (int x = 0; x < v.dst_width; ++x)
    {
      const float* p = a + ((size_t)(y + v.dst_y) * w + x + v.dst_x) * 4;
      const double tx = 2 * M_PI * (v.src_x0 + (x + 0.5) * sx - 0.5) / lx;
      const double value = (chroma ? p[2] - p[0] : p[0] + p[1] + p[2]) * (1 - cos(2 * M_PI * (x + 0.5) / v.dst_width));
      row[0] += value * sin(tx);
      row[1] += value * cos(tx);
    }
    const double fade = 1 - cos(2 * M_PI * (y + 0.5) / v.dst_height);
    sc += row[0] * cos(ty) * fade;
    cc += row[1] * cos(ty) * fade;
    ss += row[0] * sin(ty) * fade;
  }
  *across = atan2(cc, sc) * lx / (2 * M_PI) / sx;
  *down = atan2(-ss, sc) * ly / (2 * M_PI) / sy;
}

// how far two drawings are, over the place of the picture; the mean Delta E ITP
static double Apart(const float* a, const float* b, int w, struct dvbridge_view v, const char* what)
{
  const size_t n = (size_t)v.dst_width * v.dst_height;
  float* each = malloc(n * sizeof(float));
  double mean = 0, square = 0, most = 0;
  long over = 0, moved = 0;
  size_t i = 0;
  for (int y = v.dst_y; y < v.dst_y + v.dst_height; ++y)
    for (int x = v.dst_x; x < v.dst_x + v.dst_width; ++x, ++i)
    {
      const float *p = a + ((size_t)y * w + x) * 4, *q = b + ((size_t)y * w + x) * 4;
      double s[2][3], far = 0;
      for (int c = 0; c < 3; ++c)
      {
        const double d = 255 * fabs(p[c] - q[c]);
        square += d * d;
        far = fmax(far, d);
      }
      most = fmax(most, far);
      over += far > 1;
      moved += far >= 0.5;
      ITP(p, s[0]);
      ITP(q, s[1]);
      each[i] = (float)(720 * sqrt(pow(s[0][0] - s[1][0], 2) + pow(s[0][1] - s[1][1], 2) + pow(s[0][2] - s[1][2], 2)));
      mean += each[i];
    }
  qsort(each, n, sizeof(float), Cmp);
  mean /= (double)n;
  printf("level %s: PSNR %.2f dB; %.2f %% of the pixels over half a code of 8 bits, %.3f %% over one, %.1f at most; "
         "Delta E ITP %.4f on average, %.3f for 99 of 100, %.2f for 999 of 1000, %.1f at most\n",
         what, square > 0 ? 10 * log10(255.0 * 255 / (square / (3.0 * (double)n))) : 999.0,
         100.0 * (double)moved / (double)n, 100.0 * (double)over / (double)n, most, mean, each[n / 100 * 99],
         each[n / 1000 * 999], each[n - 1]);
  free(each);
  return mean;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  size_t bytes = 0;
  uint16_t* bl = argc == 7 || argc == 8 ? ReadAll(argv[1], &bytes) : NULL;
  if (!bl || bytes != (size_t)W * H * 3)
    return 2;
  struct dvbridge_plain plain = {.hlg = !strcmp(argv[2], "hlg"), .max_luma = (float)atof(argv[3]),
                                 .min_luma = atof(argv[3]) > 0 ? 0.005f : 0, .max_cll = (float)atof(argv[4])};
  const double allowed[3] = {0, atof(argv[5]), atof(argv[6])};
  const int times = argc == 8 ? atoi(argv[7]) : 0;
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
  struct dvbridge_renderer* r = g_gl ? dvbridge_renderer_create_hdr10(g_gl->gpu, log) : NULL;
  if (!r)
    return 1;

  struct dvbridge_gl_frame b = {0}, low = {0}, waves[2] = {{0}, {0}};
  Check(Import(&b, bl, 0) && Import(&low, bl, 1), "the picture imported (P010, and YUV420P10)");
  for (int p = 0; p < 2; ++p)
  {
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x)
        bl[(size_t)y * W + x] = (uint16_t)lround(500 + (p ? 0 : 60 * sin(2 * M_PI * x / 37.0) * cos(2 * M_PI * y / 41.0)));
    for (int y = 0; y < H / 2; ++y)
      for (int x = 0; x < W / 2; ++x)
      {
        const double wave = p ? 60 * sin(2 * M_PI * x / 29.0) * cos(2 * M_PI * y / 31.0) : 0;
        bl[(size_t)W * H + (size_t)y * (W / 2) + x] = (uint16_t)lround(512 + wave);
        bl[(size_t)W * H * 5 / 4 + (size_t)y * (W / 2) + x] = (uint16_t)lround(512 - wave);
      }
    Check(Import(&waves[p], bl, 0), p ? "the waves of the chroma imported" : "the waves of the luma imported");
  }
  free(bl);

  const struct dvbridge_hdr10_mapping sdr = dvbridge_sdr_mapping(NULL);
  static const struct
  {
    const char* name;
    struct dvbridge_view view;
    int w, h;
  } PLACES[] = {
      {"1920x1080", {0, 0, W, H, 0, 0, 1920, 1080}, 1920, 1080},
      {"a cut picture of 2.40:1 in 1920x1080", {100.5f, 277, 3740.5f, 1883, 53, 142, 1813, 796}, 1920, 1080},
      {"1280x720", {0, 0, W, H, 0, 0, 1280, 720}, 1280, 720},
      {"3840x2160", {0, 0, W, H, 0, 0, W, H}, W, H},
      {"a part of it enlarged to 3840x2160", {961.5f, 540, 2881.5f, 1620, 0, 0, W, H}, W, H},
  };
  char what[400];
  float* drawn[4];
  for (int i = 0; i < 4; ++i)
    drawn[i] = calloc((size_t)W * H, 16);

  // --- as it is: levels only where it is shown smaller
  const struct dvbridge_plain of_sdr = {.sdr = DVBRIDGE_PLAIN_SDR_BT709, .step = 2};
  Check(dvbridge_render_hdr10_mapping(r, NULL) && dvbridge_render_plain_levels(r, &plain, PLACES[3].view) == 0x1u &&
            dvbridge_render_plain_levels(r, &plain, PLACES[4].view) == 0x1u &&
            dvbridge_render_plain_levels(r, &of_sdr, PLACES[0].view) == 0x1u &&
            dvbridge_render_plain_levels(r, &plain, PLACES[0].view) == 0x7u,
        "as it is: level 0 alone at its size or larger and for SDR, and the levels 0, 1 and 2 shown smaller");
  int same = 1, other = 1;
  for (int level = 0; level < 3; ++level)
  {
    plain.step = level;
    same = same && dvbridge_render_plain(r, &b.frame, &plain, PLACES[3].view, W, H) && Read(r, W, H, drawn[level]) &&
           !memcmp(drawn[level], drawn[0], (size_t)W * H * 16);
  }
  Check(same, "as it is at its size: the same bytes at any level");
  for (int level = 0; level < 3; ++level)
  {
    plain.step = level;
    other = other && dvbridge_render_plain(r, &b.frame, &plain, PLACES[0].view, 1920, 1080) &&
            Read(r, 1920, 1080, drawn[level]) && (!level || memcmp(drawn[level], drawn[level - 1], (size_t)1920 * 1080 * 16));
  }
  Check(other, "as it is and shown smaller: drawn at each level, each another picture");

  Check(dvbridge_render_hdr10_mapping(r, &sdr), "the renderer takes the SDR mapping");
  for (size_t p = 0; p < sizeof(PLACES) / sizeof(*PLACES); ++p)
  {
    const int w = PLACES[p].w, h = PLACES[p].h;
    const struct dvbridge_view v = PLACES[p].view;
    snprintf(what, sizeof(what), "%s: the levels 0, 1 and 2", PLACES[p].name);
    Check(dvbridge_render_plain_levels(r, &plain, v) == 0x7u, what);
    int ok = 1;
    for (int i = 0; i < 4 && ok; ++i) // (0, 1, 2 and 0 again, each of them one picture of the video)
    {
      plain.step = i % 3;
      dvbridge_render_set_picture(r, 1);
      ok = dvbridge_render_plain(r, &b.frame, &plain, v, w, h) && Read(r, w, h, drawn[i]);
    }
    snprintf(what, sizeof(what), "%s: drawn at each level", PLACES[p].name);
    Check(ok, what);
    if (!ok)
    {
      printf("not drawn: refused %s; not drawn %s\n", dvbridge_render_refused(r) ? dvbridge_render_refused(r) : "-",
             dvbridge_render_not_drawn(r) ? dvbridge_render_not_drawn(r) : "-");
      continue;
    }
    snprintf(what, sizeof(what), "%s: level 0 again after the others, the same bytes", PLACES[p].name);
    Check(Same(drawn[0], drawn[3], w, v), what);
    snprintf(what, sizeof(what), "%s: each level another picture", PLACES[p].name);
    Check(!Same(drawn[0], drawn[1], w, v) && !Same(drawn[1], drawn[2], w, v), what);
    long strange = 0;
    for (int i = 1; i < 3; ++i)
      for (int y = v.dst_y; y < v.dst_y + v.dst_height; ++y)
        for (int x = v.dst_x; x < v.dst_x + v.dst_width; ++x)
          for (int c = 0; c < 3; ++c)
          {
            const float q = drawn[i][((size_t)y * w + x) * 4 + c];
            strange += !(q >= 0 && q <= 1);
          }
    snprintf(what, sizeof(what), "%s: every value within [0, 1]", PLACES[p].name);
    Check(!strange, what);
    for (int i = 1; i < 3; ++i)
    {
      snprintf(what, sizeof(what), "%d, %s", i, PLACES[p].name);
      const double far = Apart(drawn[0], drawn[i], w, v, what);
      snprintf(what, sizeof(what), "%s: level %d, Delta E ITP %.4f on average (%.4f allowed)", PLACES[p].name, i, far,
               allowed[i]);
      Check(far <= allowed[i], what);
    }
    // the picture of the processor, at level 2: the codes are the same, and so is all of it but the last bits
    dvbridge_render_set_picture(r, 2);
    plain.step = 2;
    ok = dvbridge_render_plain(r, &low.frame, &plain, v, w, h) && Read(r, w, h, drawn[1]);
    // (but where a bright edge is: the GPU reads between two texels of 16 bits with weights of 8)
    double off = 0;
    for (int y = v.dst_y; y < v.dst_y + v.dst_height; ++y)
      for (int x = v.dst_x * 4; x < (v.dst_x + v.dst_width) * 4; ++x)
        off += fabs(drawn[1][(size_t)y * w * 4 + x] - drawn[2][(size_t)y * w * 4 + x]) > 0.1 / 1023;
    off *= 100.0 / (4.0 * v.dst_width * v.dst_height);
    snprintf(what, sizeof(what), "%s: level 2 of a picture that the processor decodes, as the other's (%.3f %% of it over a "
             "tenth of a code of 10 bits apart)", PLACES[p].name, off);
    Check(ok && off < 1, what);
    // not moved
    for (int c = 0; c < 2; ++c)
    {
      double away[2][2] = {{9, 9}, {9, 9}};
      ok = 1;
      for (int i = 0; i < 2 && ok; ++i)
      {
        plain.step = 2 * i;
        dvbridge_render_set_picture(r, 3u + (unsigned)i);
        ok = dvbridge_render_plain(r, &waves[c].frame, &plain, v, w, h) && Read(r, w, h, drawn[2]);
        Place(drawn[2], w, v, c, &away[i][0], &away[i][1]);
      }
      snprintf(what, sizeof(what),
               "%s: the %s of level 2 in its place (%.4f and %.4f of a shown pixel away; of level 0 %.4f and %.4f)",
               PLACES[p].name, c ? "chroma" : "luma", away[1][0], away[1][1], away[0][0], away[0][1]);
      // (enlarged, libplacebo takes two samples of a texture of half floats in one fetch, between them, where the
      // graphics count in 256ths: that is the time it saves, and up to 0.06 of a shown pixel. Of full floats, 0.0006)
      const double most = v.dst_width > v.src_x1 - v.src_x0 ? 0.08 : 0.02;
      Check(ok && fabs(away[1][0]) < most && fabs(away[1][1]) < most, what);
      snprintf(what, sizeof(what), "%s: ... and that of level 0", PLACES[p].name);
      Check(ok && fabs(away[0][0]) < 0.01 && fabs(away[0][1]) < 0.01, what);
    }
    if (times > 0)
      for (int i = 0; i < 3; ++i)
      {
        double least = 1e9;
        plain.step = i;
        for (int t = 0; t <= times; ++t)
        {
          dvbridge_render_set_picture(r, 100u * (unsigned)(i + 1) + (unsigned)t);
          const double t0 = NowMs();
          ok = dvbridge_render_plain(r, &b.frame, &plain, v, w, h);
          glFinish();
          if (t)
            least = fmin(least, NowMs() - t0);
        }
        printf("timing %s, level %d: %s, %.1f ms at the least of %d\n", PLACES[p].name, i, ok ? "drawn" : "NOT DRAWN",
               least, times);
      }
  }
  Check(glGetError() == GL_NO_ERROR, "no GL error is left");
  dvbridge_gl_frame_release(&b);
  dvbridge_gl_frame_release(&low);
  for (int p = 0; p < 2; ++p)
    dvbridge_gl_frame_release(&waves[p]);
  dvbridge_renderer_destroy(r);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
