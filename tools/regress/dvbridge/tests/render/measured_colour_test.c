// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the colour that a colour meter reads is drawn over a
// black video (Kodi: xbmc/windowing/gbm/measure/Picture.h), and what is measured there corrects films: so it has to go
// out as a film does. On the software OpenGL ES of hand_test.c, whose ways, pictures and shaders of Kodi are used:
//
//   - colours are taken from a film as it goes out with nothing set, in SDR, in HDR10 adapted to a display and in Dolby
//     Vision Low-Latency; each is asked of the window: what is in its middle is that colour, and with the corrections on,
//     what the same corrections make of the film where it was taken;
//   - the window has the share of the screen that it was asked for, in the middle of it, and out of it there is black;
//   - the same in the shaders of Kodi's own renderer, which is what draws SDR as it is.
//
// The corrections are written as a calibration writes them and read as its files are (measured_colour.cpp).
//
// Usage: measured_colour_test <chart> <picture folder of ref_dump>
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED: <n> failed".
#define main HandMain
#include "hand_test.c"
#undef main

const struct dvbridge_lut_chain* measured_window(const double colour[3], double share, int with, int w, int h);
const struct dvbridge_lut_chain* measured_film(int with);

static int g_taken = 10; // (4 with METER_BRIEF, and the first way alone: the altered variants)
enum
{
  NOTHING,
  GREYS,
  ALL
};

// Draws into a buffer with a chain: the ways of an ordinary picture, and of Dolby Vision
typedef int (*draw_with)(void* user, const struct dvbridge_lut_chain* chain, float* into);

struct plain
{
  struct dvbridge_renderer* r;
  const struct pl_frame *film, *black;
  const struct route* route;
  int is_black;
};
static int PlainWith(void* user, const struct dvbridge_lut_chain* chain, float* into)
{
  struct plain* p = user;
  return Draw(p->r, p->is_black ? p->black : p->film, &p->route->plain, &p->route->m, chain, into);
}

struct dolby
{
  struct dvbridge_renderer* r;
  struct dvbridge_gl_frame* frame;
  struct fid_picture* p;
  struct dvbridge_geometry geometry;
};
static int DolbyWith(void* user, const struct dvbridge_lut_chain* chain, float* into)
{
  struct dolby* d = user;
  dvbridge_render_set_luts(d->r, chain);
  return dvbridge_render_rgb(d->r, &d->frame->frame, d->p->meta, d->p->meta_size, (double)d->p->bl_pts, (double)d->p->bl_pts, d->geometry) &&
         ReadFloats(pl_opengl_unwrap(g_gl->gpu, dvbridge_render_texture(d->r), NULL, NULL, NULL), into);
}

static double Apart(const float* a, const double* b)
{
  double most = 0.0;
  for (int c = 0; c < 3; ++c)
    most = fmax(most, fabs((double)a[c] - b[c]));
  return most;
}

// What the window of a share of the output is: its pixels, and the largest that anything out of it is from what is in a
// corner. -1: it is not one whole window in the middle
static double Window(const float* got, double share)
{
  const float* corner = got;
  const float* in = got + ((size_t)(H / 2) * W + W / 2) * 4;
  size_t x0 = W, x1 = 0, y0 = H, y1 = 0, many = 0;
  for (size_t y = 0; y < H; ++y)
    for (size_t x = 0; x < W; ++x)
    {
      const float* p = got + (y * W + x) * 4;
      const int is = !memcmp(p, in, 12);
      if (!is && memcmp(p, corner, 12))
        return -1.0;
      if (is)
        x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1, ++many;
    }
  if (!many || many != (x1 - x0 + 1) * (y1 - y0 + 1) || x0 + x1 != W - 1 || y0 + y1 != H - 1)
    return -1.0;
  return fabs((double)many / (double)N - share);
}

static void Way(const char* name, draw_with draw, void* user, int* black, struct dvbridge_renderer* r)
{
  static const struct dvbridge_lut_chain none;
  float *off = malloc(N * 16), *all = malloc(N * 16), *greys = malloc(N * 16), *got = malloc(N * 16);
  char what[256];
  int ok = off && all && greys && got;
  if (black)
    *black = 0;
  ok = ok && draw(user, &none, off) && draw(user, measured_film(GREYS), greys) && dvbridge_render_lut_applied(r) &&
       draw(user, measured_film(ALL), all) && dvbridge_render_lut_applied(r) && !Same(off, all) && !Same(greys, all);
  snprintf(what, sizeof what, "%s: the film, as it is and with the corrections", name);
  Check(ok, what);
  // (of what the film has, the furthest from what was taken already: all kinds of colours, and not ten of the same)
  size_t at[10] = {0};
  int taken = 0;
  for (; ok && taken < g_taken; ++taken)
  {
    double most = -1.0;
    for (size_t i = 0; i < N; i += 977)
    {
      const float* p = off + i * 4;
      double least = 1e9;
      if (p[0] + p[1] + p[2] <= 0.0f)
        continue;
      for (int k = 0; k < taken; ++k)
      {
        const float* q = off + at[k] * 4;
        least = fmin(least, fabs((double)(p[0] - q[0])) + fabs((double)(p[1] - q[1])) + fabs((double)(p[2] - q[2])));
      }
      if (!taken)
        least = (double)(p[0] + p[1] + p[2]);
      if (least > most)
        most = least, at[taken] = i;
    }
  }
  if (black)
    *black = 1;
  double far[3] = {0.0, 0.0, 0.0}, area = 0.0, moved = 0.0;
  static const double shares[] = {0.1, 0.18, 0.05, 0.25};
  for (int k = 0; ok && k < taken; ++k)
    for (int with = NOTHING; with <= ALL; ++with)
    {
      const float *source = off + at[k] * 4, *want = (with == ALL ? all : with == GREYS ? greys : off) + at[k] * 4;
      const double colour[3] = {(double)source[0], (double)source[1], (double)source[2]};
      const double wanted[3] = {(double)want[0], (double)want[1], (double)want[2]};
      const double share = shares[k % 4];
      const struct dvbridge_lut_chain* chain = measured_window(colour, share, with, W, H);
      ok = chain && draw(user, chain, got) && dvbridge_render_lut_applied(r) && !dvbridge_render_lut_failed(r);
      const double is = ok ? Apart(got + ((size_t)(H / 2) * W + W / 2) * 4, wanted) : 1.0;
      far[with] = fmax(far[with], is);
      moved = with == ALL ? fmax(moved, Apart(source, wanted)) : moved;
      const double window = ok ? Window(got, share) : -1.0;
      area = window < 0.0 ? 1.0 : fmax(area, window);
      if (is > 1.0 / 4096.0 || window < 0.0)
        printf("%s: colour %d (%.4f %.4f %.4f), with %d: %.3g apart, window %.3g\n", name, k, colour[0], colour[1], colour[2], with, is, window);
    }
  // (a quarter of a code of 10 bits: what goes out is the same code, or its neighbour where it was between two)
  snprintf(what, sizeof what, "%s: %d colours of the film asked of the window: %.2g apart; with the greys corrected as the film is, %.2g; "
           "with everything, %.2g (a correction that moves them %.2g)", name, taken, far[0], far[1], far[2], moved);
  Check(ok && taken == g_taken && far[0] <= 1.0 / 4096.0 && far[1] <= 1.0 / 4096.0 && far[2] <= 1.0 / 4096.0 && moved > 0.01, what);
  snprintf(what, sizeof what, "%s: the window is where it has to be, whole, and of its size (%.2g of the screen apart), on black", name, area);
  Check(ok && area < 0.002, what);
  free(off);
  free(all);
  free(greys);
  free(got);
}

// A picture of 3840x2160 in P010, of the chart or black, for as long as the program runs
static int Import(struct dvbridge_gl_frame* into, const uint16_t* chart)
{
  static GLuint tex[2][2];
  static int next;
  GLuint* t = tex[next++];
  uint16_t *y = malloc(N * 2), *c = malloc(N);
  if (!y || !c)
    return 0;
  for (size_t i = 0; i < N; ++i)
    y[i] = (uint16_t)((chart ? chart[i] : 64) << 6);
  for (size_t i = 0; i < N / 4; ++i)
  {
    c[i * 2] = (uint16_t)((chart ? chart[N + i] : 512) << 6);
    c[i * 2 + 1] = (uint16_t)((chart ? chart[N + N / 4 + i] : 512) << 6);
  }
  glGenTextures(2, t);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  for (int i = 0; i < 2; ++i)
  {
    glBindTexture(GL_TEXTURE_2D, t[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, i ? 0x822C /* RG16 */ : 0x822A /* R16 */, i ? W / 2 : W, i ? H / 2 : H, 0, i ? GL_RG : GL_RED,
                 GL_UNSIGNED_SHORT, i ? c : y);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  free(y);
  free(c);
  const struct dvbridge_gl_plane planes[3] = {{t[0], W, H}, {t[1], W / 2, H / 2}, {0, 0, 0}};
  return dvbridge_gl_frame_import(into, g_gl->gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_LEFT);
}

int main(int argc, char** argv)
{
  if (argc != 3)
    return 2;
  setvbuf(stdout, NULL, _IOLBF, 0);
  const int brief = getenv("METER_BRIEF") != NULL;
  g_taken = brief ? 4 : g_taken;
  size_t bytes = 0;
  uint16_t* chart = ReadAll(argv[1], &bytes);
  if (!chart || bytes != N * 3)
    return fprintf(stderr, "inputs\n"), 1;
  {
    const char* tree = getenv("HAND_KODI");
    char path[1024];
    size_t size = 0;
    snprintf(path, sizeof path, "%s/system/shaders/GLES/2.0/gles_lut3d.frag", tree ? tree : "");
    g_kodi_lut_plain = g_kodi_lut = ReadAll(path, &size);
    if (!g_kodi_lut)
      return fprintf(stderr, "Kodi's shaders\n"), 1;
  }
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
  struct dvbridge_gl_frame film = {0}, black = {0};
  Check(r && Import(&film, chart) && Import(&black, NULL), "the renderer, a film and a black one");
  if (g_failures)
    return 1;

  // --- the pictures that Hades maps: HDR in SDR, and HDR10 adapted to a projector and to a bright display
  static const char* const ways[][2] = {{"sdr", "SDR that Hades makes of HDR"}, {"proj", "HDR10 adapted to 150 cd/m2"},
                                        {"big", "HDR10 adapted to 1500 cd/m2"}, {"asis", "a picture that goes out as it is"}};
  for (size_t w = 0; w < (brief ? 1 : sizeof(ways) / sizeof(*ways)); ++w)
    for (int i = 0; i < g_count; ++i)
      if (!strcmp(g_routes[i].name, ways[w][0]))
      {
        struct plain p = {r, &film.frame, &black.frame, &g_routes[i], 0};
        Way(ways[w][1], PlainWith, &p, &p.is_black, r);
      }

  // --- SDR as it is: by the shaders of Kodi's own renderer (where what is in the window does not depend on the video, one
  // over all of it is compared with what dvbridge_lut_chain_at() makes of the film)
  {
    float* off = malloc(N * 16);
    const struct route* sdr = &g_routes[0];
    const struct dvbridge_lut_chain none = {0};
    int ok = off && Draw(r, &film.frame, &sdr->plain, &sdr->m, &none, off);
    double far = 0.0, films = 0.0, window = 0.0;
    int drawn = 0;
    for (int k = 0; ok && k < 12; ++k)
    {
      const float* p = off + ((size_t)k * 691 + 340) * 997 * 4;
      const double colour[3] = {(double)p[0], (double)p[1], (double)p[2]};
      const int with = k % 3, limited = k & 1;
      double signal = 1.0, light = 1.0, want[3], made[3];
      if (with)
      {
        dvbridge_lut_chain_at(measured_film(with), colour, want);
        ok = ok && Kodi_draws(sdr, measured_film(with), off, k & 2 ? 300 : 100, limited, 0.0f, &signal, &light);
        films = fmax(films, signal);
      }
      else
        memcpy(want, colour, sizeof want);
      const struct dvbridge_lut_chain* chain = measured_window(colour, 1.0, with, KW, KH);
      dvbridge_lut_chain_at(chain, (const double[3]){0.0, 0.0, 0.0}, made);
      for (int c = 0; c < 3; ++c)
        window = fmax(window, fabs(made[c] - want[c]));
      ok = ok && Kodi_draws(sdr, chain, off, k & 2 ? 300 : 100, limited, 0.0f, &signal, &light);
      far = fmax(far, signal);
      ++drawn;
    }
    char what[256];
    snprintf(what, sizeof what, "SDR as it is, by Kodi's shaders: %d windows, %.2g from what the corrections are; a film, %.2g; and they are the same for both (%.2g)",
             drawn, far, films, window);
    Check(ok && drawn == 12 && far <= 1.0 / 16384.0 && films <= 1.0 / 16384.0 && window <= 1.0 / 1048576.0, what);
    free(off);
  }
  dvbridge_render_set_luts(r, NULL);
  dvbridge_renderer_destroy(r);
  if (brief)
  {
    printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
  }

  // --- Dolby Vision, Low-Latency. (The window is over the film itself here: what is under it is never seen)
  struct fid_picture p;
  struct fid_gl_layer blL = {0}, elL = {0};
  const int loaded = fid_load(argv[2], &p) && fid_upload(&blL, p.bl, p.bl_loc, 1) && fid_upload(&elL, p.el, p.el_loc, 1);
  struct dvbridge_gl_plane bp[3] = {{blL.tex[0], blL.w, blL.h}, {blL.tex[1], (blL.w + 1) / 2, (blL.h + 1) / 2}, {0, 0, 0}};
  struct dvbridge_gl_plane ep[3] = {{elL.tex[0], elL.w, elL.h}, {elL.tex[1], (elL.w + 1) / 2, (elL.h + 1) / 2}, {0, 0, 0}};
  struct dvbridge_gl_frame db = {0}, de = {0};
  struct dvbridge_renderer* dv = loaded ? dvbridge_renderer_create(g_gl->gpu, log) : NULL;
  const struct dvbridge_hdr10_mapping ll = {.enabled = true, .peak = 700.0f, .gamut = DVBRIDGE_HDR10_GAMUT_BT2020, .curve = DVBRIDGE_HDR10_CURVE_BT2390};
  const int imported = dv && dvbridge_gl_frame_import(&db, g_gl->gpu, DVBRIDGE_P010, blL.w, blL.h, bp, (enum AVChromaLocation)blL.loc) &&
                       dvbridge_gl_frame_import(&de, g_gl->gpu, DVBRIDGE_P010, elL.w, elL.h, ep, (enum AVChromaLocation)elL.loc) &&
                       dvbridge_render_set_low_latency(dv, &ll);
  Check(imported, "a picture of Dolby Vision, in Low-Latency");
  if (imported)
  {
    db.frame.enhancement_layer = &de.frame;
    struct dolby d = {dv, &db, &p, {blL.w, blL.h, 0, 0, W, H}};
    Way("Dolby Vision Low-Latency", DolbyWith, &d, NULL, dv);
  }
  dvbridge_renderer_destroy(dv);
  while (glGetError() != GL_NO_ERROR)
    ;
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
