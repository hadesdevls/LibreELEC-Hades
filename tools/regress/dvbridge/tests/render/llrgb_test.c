// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): Dolby Vision Low-Latency through a DisplayPort to
// HDMI converter (3.1, dvbridge_render_set_ll_rgb()). A converter takes RGB and makes the YCbCr of the HDMI side of it,
// so there the frame is the picture itself in the 8 bits of the framebuffer, not the bytes of YCbCr 4:2:2 at 12 bits
// that an HDMI output sends. A picture of 480 flat patches of 128x128 of different colours and a gradient of the luma
// along the last rows, profile 8.1 with an identity composer, for a display of 1000 cd/m2 (P3):
//   - every pixel of the frame is the level below or above the picture's own value (read back in floats), row 0 of the
//     picture at the top of the raster, and a patch keeps its colour: the mean of 64x64 pixels, the size of the
//     thresholds, within two thousandths of a level;
//   - both forms are the same picture: those means turned into YCbCr as ITU-R BT.2100 has it, against the 12-bit codes
//     of the other form, within a code;
//   - fail closed: a framebuffer of 10 bits is refused, and a frame prepared for one form is not packed in the other;
//   - the other form comes out the same bytes before, after and without this one; native Dolby Vision too, where the
//     form says nothing;
//   - the GUI is not left to the packer, and there is no way that draws into the framebuffer at once.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: llrgb_test <profile8.meta>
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
#define PATCH 128
#define COLS (W / PATCH)
#define ROWS 16 // (128 x 16 = 2048 rows of patches, then 112 of the gradient)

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

// an identity composer; the other blocks as the input RPU has them
static void* MakeRpu(const void* in, size_t bytes)
{
  void* m = aligned_alloc(64, (bytes + 63) / 64 * 64);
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

static GLuint Target(GLenum format, GLuint* tex)
{
  GLuint fb = 0;
  glGenTextures(1, tex);
  glBindTexture(GL_TEXTURE_2D, *tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, format, W, H);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return fb;
}

static int Read(GLuint fb, GLenum type, void* out)
{
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, 0, W, H, GL_RGBA, type, out);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return glGetError() == GL_NO_ERROR;
}

static pl_opengl g_gl;
static pl_log g_log;
static struct dvbridge_gl_frame g_frame;
static void* g_meta;
static size_t g_bytes;
static struct dvbridge_gl_packer* g_packer;
static const struct dvbridge_geometry GEOMETRY = {W, H, 0, 0, W, H, {0, 0, 0, 0}};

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

static bool Draw(struct dvbridge_renderer* r)
{
  return dvbridge_render_rgb(r, &g_frame.frame, g_meta, g_bytes, 0.0, NAN, GEOMETRY);
}
static bool Pack(struct dvbridge_renderer* r, GLuint fb)
{
  return dvbridge_render_pack(r, g_packer, fb, W, H, true, DVBRIDGE_COVER_NONE) && glGetError() == GL_NO_ERROR;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0);
  FILE* f = argc == 2 ? fopen(argv[1], "rb") : NULL;
  if (!f)
    return 2;
  fseek(f, 0, SEEK_END);
  g_bytes = (size_t)ftell(f);
  fseek(f, 0, SEEK_SET);
  void* in = aligned_alloc(64, (g_bytes + 63) / 64 * 64);
  if (fread(in, 1, g_bytes, f) != g_bytes)
    return 2;
  fclose(f);
  g_meta = MakeRpu(in, g_bytes);
  free(in);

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

  // the picture, P010 in limited range: patches whose luma and chroma step apart from each other, within what RGB holds
  uint16_t* y = malloc(N * 2);
  uint16_t* uv = malloc(N);
  for (int r = 0; r < H; ++r)
    for (int x = 0; x < W; ++x)
    {
      const int k = r / PATCH * COLS + x / PATCH;
      y[(size_t)r * W + x] = (uint16_t)((r < ROWS * PATCH ? 260 + k * 37 % 380 : 64 + (r - ROWS * PATCH) * 7) << 6);
    }
  for (int r = 0; r < H / 2; ++r)
    for (int x = 0; x < W / 2; ++x)
    {
      const int k = r / (PATCH / 2) * COLS + x / (PATCH / 2);
      const int patch = r < ROWS * PATCH / 2;
      uv[(size_t)r * W + 2 * x] = (uint16_t)((patch ? 472 + k * 11 % 80 : 512) << 6);
      uv[(size_t)r * W + 2 * x + 1] = (uint16_t)((patch ? 476 + k * 23 % 72 : 512) << 6);
    }
  GLuint tex[2];
  glGenTextures(2, tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  for (int p = 0; p < 2; ++p)
  {
    glBindTexture(GL_TEXTURE_2D, tex[p]);
    if (p)
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822C /* RG16 */, W / 2, H / 2, 0, GL_RG, GL_UNSIGNED_SHORT, uv);
    else
      glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /* R16 */, W, H, 0, GL_RED, GL_UNSIGNED_SHORT, y);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  free(y);
  free(uv);
  const struct dvbridge_gl_plane planes[3] = {{tex[0], W, H}, {tex[1], W / 2, H / 2}, {0, 0, 0}};
  Check(glGetError() == GL_NO_ERROR &&
            dvbridge_gl_frame_import(&g_frame, g_gl->gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_TOPLEFT),
        "the picture imported (P010)");
  g_packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  Check(g_packer != NULL, "the packer made");
  GLuint t8 = 0, t10 = 0, gui = 0;
  const GLuint fb8 = Target(GL_RGBA8, &t8), fb10 = Target(GL_RGB10_A2, &t10);
  Target(GL_RGBA8, &gui); // (a GUI texture: nothing is drawn in it)

  uint8_t *bytes = malloc(N * 4), *rgb = malloc(N * 4), *again = malloc(N * 4);
  float* values = malloc(N * 16);
  const struct dvbridge_hdr10_mapping display = Display();
  struct dvbridge_renderer* r = dvbridge_renderer_create(g_gl->gpu, g_log);
  Check(r && dvbridge_render_set_low_latency(r, &display) && Draw(r) && Pack(r, fb8) && Read(fb8, GL_UNSIGNED_BYTE, bytes),
        "Low-Latency in its bytes (YCbCr 4:2:2 at 12 bits)");
  const bool direct = r && dvbridge_render_direct_fits(r, GEOMETRY);

  // the other form, on the same renderer
  Check(r && dvbridge_render_set_ll_rgb(r, true), "the form of plain RGB taken");
  Check(r && !Pack(r, fb8), "the frame prepared for the bytes is not packed as RGB");
  Check(r && Draw(r) && Pack(r, fb8) && Read(fb8, GL_UNSIGNED_BYTE, rgb), "Low-Latency as plain RGB");
  const pl_tex picture = r ? dvbridge_render_texture(r) : NULL;
  GLuint pictureFb = 0;
  glGenFramebuffers(1, &pictureFb);
  glBindFramebuffer(GL_FRAMEBUFFER, pictureFb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         picture ? pl_opengl_unwrap(g_gl->gpu, picture, NULL, NULL, NULL) : 0, 0);
  Check(picture && Read(pictureFb, GL_FLOAT, values), "the picture itself read back in floats");

  size_t off = 0, first = 0;
  double most = 0.0;
  for (int row = 0; row < H; ++row)
    for (int x = 0; x < W; ++x)
      for (int c = 0; c < 3; ++c)
      {
        const double want = 255.0 * fmin(fmax(values[4 * ((size_t)row * W + x) + c], 0.0), 1.0);
        const double d = fabs(rgb[4 * ((size_t)(H - 1 - row) * W + x) + c] - want);
        most = fmax(most, d);
        if (d > 1.0 + 1e-3 && !off++)
          first = (size_t)row * W + x;
      }
  char what[300];
  snprintf(what, sizeof what, "every pixel the level below or above the picture's own (%zu off, the first at x %zu, row "
           "%zu; %.4f of a level at most)", off, first % W, first / W, most);
  Check(!off, what);

  // the patches: 64 x 64 pixels of each, off its edges, at a place of the raster that starts a tile of the thresholds or
  // not: any window of that size holds each threshold once
  double furthest = 0.0, luma = 0.0, chroma = 0.0;
  int seen = 0;
  for (int p = 0; p < ROWS * COLS; ++p)
  {
    const int x0 = p % COLS * PATCH + 32, r0 = p / COLS * PATCH + 32;
    double sum[3] = {0, 0, 0}, own[3] = {0, 0, 0}, code[3] = {0, 0, 0};
    for (int row = r0; row < r0 + 64; ++row)
      for (int x = x0; x < x0 + 64; ++x)
      {
        const size_t t = (size_t)row * W + x, o = (size_t)(H - 1 - row) * W + x;
        for (int c = 0; c < 3; ++c)
        {
          sum[c] += rgb[4 * o + c] / 4096.0;
          own[c] += values[4 * t + c] / 4096.0;
        }
        code[0] += (bytes[4 * o + 1] << 4 | (bytes[4 * o + 2] & 15)) / 4096.0;
        code[1 + (x & 1)] += (bytes[4 * o] << 4 | bytes[4 * o + 2] >> 4) / 2048.0;
      }
    if (fmin(own[0], fmin(own[1], own[2])) < 0.0 || fmax(own[0], fmax(own[1], own[2])) > 1.0)
      continue;
    ++seen;
    for (int c = 0; c < 3; ++c)
      furthest = fmax(furthest, fabs(sum[c] - 255.0 * own[c]));
    const double R = sum[0] / 255.0, G = sum[1] / 255.0, B = sum[2] / 255.0, Y = 0.2627 * R + 0.6780 * G + 0.0593 * B;
    luma = fmax(luma, fabs(256.0 + 3504.0 * Y - code[0]));
    chroma = fmax(chroma, fmax(fabs(2048.0 + 3584.0 * (B - Y) / 1.8814 - code[1]),
                               fabs(2048.0 + 3584.0 * (R - Y) / 1.4746 - code[2])));
  }
  snprintf(what, sizeof what, "%d of %d patches within what RGB holds", seen, ROWS * COLS);
  Check(seen > ROWS * COLS / 2, what);
  snprintf(what, sizeof what, "each of them keeps its colour (%.5f of a level at most)", furthest);
  Check(furthest < 0.002, what);
  snprintf(what, sizeof what, "both forms are the same picture (luma %.3f, chroma %.3f of a 12-bit code at most)", luma, chroma);
  Check(luma < 1.0 && chroma < 1.0, what);

  // what it does not do
  Check(r && Draw(r) && !dvbridge_render_pack(r, g_packer, fb10, W, H, true, DVBRIDGE_COVER_NONE) && Pack(r, fb8),
        "a framebuffer of 10 bits refused, and the one of 8 bits taken after it");
  Check(!direct || !dvbridge_render_direct_fits(r, GEOMETRY),
        direct ? "no way that draws into the framebuffer at once, which the bytes have on this GPU"
               : "no way that draws into the framebuffer at once (this GPU has none for the bytes either)");
  {
    pl_tex at = pl_opengl_wrap(g_gl->gpu, pl_opengl_wrap_params(.texture = t8, .target = GL_TEXTURE_2D, .iformat = GL_RGBA8,
                                                                 .width = W, .height = H));
    Check(at && r && !dvbridge_render_packed(r, &g_frame.frame, g_meta, g_bytes, 0.0, NAN, GEOMETRY, at, true),
          "and one asked for is refused");
    pl_tex_destroy(g_gl->gpu, &at);
    while (glGetError() != GL_NO_ERROR)
      ;
  }
  for (int form = 0; form < 2 && r; ++form)
  {
    dvbridge_render_set_ll_rgb(r, form);
    dvbridge_render_set_drawn(r, gui, W, H);
    dvbridge_render_set_gui_in_place(r, 0.0203f, 0.0f);
    const bool drawn = Draw(r), packer = dvbridge_render_gui_in_place(r);
    Check(drawn && packer == !form && Pack(r, fb8),
          form ? "as RGB the GUI is left to the caller" : "in its bytes the GUI is composited by the packer");
    dvbridge_render_set_drawn(r, 0, 0, 0);
    dvbridge_render_set_gui_in_place(r, 0.0f, 0.0f);
  }

  // back to the bytes
  Check(r && dvbridge_render_set_ll_rgb(r, true) && Draw(r) && dvbridge_render_set_ll_rgb(r, false) && !Pack(r, fb8),
        "the frame prepared as RGB is not packed as the bytes");
  Check(r && Draw(r) && Pack(r, fb8) && Read(fb8, GL_UNSIGNED_BYTE, again) && !memcmp(bytes, again, N * 4),
        "the bytes again, the same as before");
  dvbridge_renderer_destroy(r);

  // native Dolby Vision, with the form set and without
  for (int form = 0; form < 2; ++form)
  {
    r = dvbridge_renderer_create(g_gl->gpu, g_log);
    Check(r && (!form || dvbridge_render_set_ll_rgb(r, true)) && Draw(r) && Pack(r, fb8) &&
              Read(fb8, GL_UNSIGNED_BYTE, form ? again : bytes) && (!form || !memcmp(bytes, again, N * 4)),
          form ? "native Dolby Vision with that form set: the same bytes" : "native Dolby Vision");
    dvbridge_renderer_destroy(r);
  }
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
