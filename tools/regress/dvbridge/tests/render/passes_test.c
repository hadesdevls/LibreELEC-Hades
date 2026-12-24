// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the passes that the bridge draws a frame of Dolby
// Vision with, on the software OpenGL ES (zink on lavapipe): how many there are, and that those left out change no
// byte. One picture of a profile 7 stream with its enhancement layer (ref_dump), whole (3840x2160) and a quarter of it
// (1920x1080, drawn scaled to the raster), one frame each:
// - native, scaled: the source transport drawn directly. The luma is made by the pass that packs it (from the codes
//   of the composer's inputs, and for the scaled picture from the columns of its luma: dvbridge_source_pack_own())
//   and not drawn in a pass of its own: the same bytes as the reference of the check of the bytes, which draws it
//   (dvbridge_render_reference());
// - converted: the converted transport drawn directly, whose shader makes the luma as it reads it
//   (pl_render_params.dovi_ccm_luma_in_reader) and takes the colour of the neighbour in the quad: the same bytes as
//   the composed way and its packer;
// - low-latency, pattern, lut: Low-Latency drawn directly (a display of 800 cd/m2 whose black is 0.05; its test
//   pattern; a 3D LUT whose black is not black): the same bytes as the composed way and its packer.
// The passes are counted by the triangles drawn between two points (GL_PRIMITIVES_GENERATED: libplacebo and the bridge
// draw one for each pass), against the number written here for each way. Since 3.0 the rows of 4:2:2 and the packing of
// the source transport are drawn in parts, the inside of the picture with a program that asks nothing about edges and
// what is around it with the whole one: each part is a triangle under the scissor test, and no pixel is of two.
// Prints "ok:"/"FAIL:" lines ("<way>-bytes", "<way>-passes") and "PASSED: 0 failed" or "FAILED: <n> failed".
// Usage: passes_test <folder of a picture of ref_dump>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/pixfmt.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_gl_pack.h"
#include "dvbridge_lut.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "layers.h"
#include "upload.h"

#include "pack_sources.h"

#define W 3840
#define H 2160
#define BYTES ((size_t)W * H * 4)

static int g_failures;
static void Check(int ok, const char* way, const char* what, const char* detail)
{
  printf("%s %s-%s: %s\n", ok ? "ok:  " : "FAIL:", way, what, detail);
  fflush(stdout);
  if (!ok)
    ++g_failures;
}

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

// the top left part of a plane
static struct fid_plane Part(const struct fid_plane* in, int w, int h)
{
  struct fid_plane out = *in;
  out.w = w;
  out.h = h;
  out.v = malloc((size_t)w * h * sizeof(*out.v));
  for (int y = 0; out.v && y < h; ++y)
    memcpy(out.v + (size_t)y * w, in->v + (size_t)y * in->w, (size_t)w * sizeof(*out.v));
  return out;
}

struct layers
{
  struct fid_gl_layer bl, el;
  struct dvbridge_gl_frame b, e;
};
static int Import(pl_gpu gpu, const struct fid_plane* bl, int blLoc, const struct fid_plane* el, int elLoc,
                  struct layers* l)
{
  memset(l, 0, sizeof(*l));
  if (!fid_upload(&l->bl, bl, blLoc, 1) || !fid_upload(&l->el, el, elLoc, 1))
    return 0;
  struct dvbridge_gl_plane bp[3] = {{l->bl.tex[0], bl[0].w, bl[0].h}, {l->bl.tex[1], bl[1].w, bl[1].h}, {0, 0, 0}};
  struct dvbridge_gl_plane ep[3] = {{l->el.tex[0], el[0].w, el[0].h}, {l->el.tex[1], el[1].w, el[1].h}, {0, 0, 0}};
  if (!dvbridge_gl_frame_import(&l->b, gpu, DVBRIDGE_P010, bl[0].w, bl[0].h, bp, (enum AVChromaLocation)blLoc) ||
      !dvbridge_gl_frame_import(&l->e, gpu, DVBRIDGE_P010, el[0].w, el[0].h, ep, (enum AVChromaLocation)elLoc))
    return 0;
  l->b.frame.enhancement_layer = &l->e.frame;
  return 1;
}

struct gl
{
  pl_gpu gpu;
  pl_log log;
  GLuint fbo;
  pl_tex scanout;
  struct dvbridge_gl_packer* packer;
};

static int Read(const struct gl* g, uint8_t* into)
{
  glBindFramebuffer(GL_FRAMEBUFFER, g->fbo);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  while (glGetError() != GL_NO_ERROR)
    ;
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, into);
  const int ok = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return ok;
}

// a 3D LUT of two points a side whose black is a dark blue
static struct dvbridge_lut* Lut(void)
{
  char text[512], why[200] = "";
  int n = snprintf(text, sizeof text, "LUT_3D_SIZE 2\n");
  for (int i = 0; i < 8; ++i)
    n += snprintf(text + n, sizeof text - (size_t)n, "%.2f %.2f %.2f\n", 0.02 + 0.9 * (i & 1), 0.03 + 0.9 * (i >> 1 & 1),
                  0.08 + 0.9 * (i >> 2));
  const struct dvbridge_lut_range full = {0.0f, 255.0f};
  struct dvbridge_lut* lut = dvbridge_lut_parse(text, (size_t)n, "passes.cube", full, why, sizeof why);
  if (!lut)
    printf("the LUT was not read: %s\n", why);
  return lut;
}

// one way: a renderer of its own; the frame drawn as it is compared with, then directly
static void Way(const struct gl* g, const char* way, struct layers* l, const struct fid_picture* p, unsigned expected)
{
  static uint8_t *want, *got;
  want = want ? want : malloc(BYTES);
  got = got ? got : malloc(BYTES);
  const int native = !strcmp(way, "native") || !strcmp(way, "scaled"), converted = !strcmp(way, "converted");
  const struct dvbridge_geometry geometry = {l->bl.w, l->bl.h, 0, 0, W, H, {0, 0, 0, 0}};
  struct dvbridge_renderer* r = dvbridge_renderer_create(g->gpu, g->log);
  struct dvbridge_renderer* ref = native ? dvbridge_renderer_create_reference(g->gpu, g->log) : NULL;
  struct dvbridge_lut* lut = !strcmp(way, "lut") ? Lut() : NULL;
  const double pts = p->bl_pts / 1000.0;
  int ok = r && want && got && (!native || ref);
  if (ok)
    dvbridge_render_use_source_transport(r, native);
  if (ok && !native && !converted)
  {
    struct dvbridge_hdr10_mapping m;
    memset(&m, 0, sizeof m);
    m.enabled = true;
    m.target = DVBRIDGE_HDR10_TARGET_HDR10;
    m.peak = 800.0f;
    m.black = 0.05f;
    m.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
    m.curve = DVBRIDGE_HDR10_CURVE_BT2390;
    ok = dvbridge_render_set_low_latency(r, &m);
    dvbridge_render_set_ll_pattern(r, !strcmp(way, "pattern"));
    dvbridge_render_set_lut(r, lut);
  }
  // what it is to be: the reference of the check of the bytes, or the composed way and its packer
  unsigned packets = 0;
  ok = ok && (native ? dvbridge_render_reference(ref, r, &l->b.frame, p->meta, p->meta_size, pts, pts, geometry, true,
                                                 g->scanout, g->fbo, NULL, &packets)
                     : dvbridge_render_rgb(r, &l->b.frame, p->meta, p->meta_size, pts, pts, geometry) &&
                           dvbridge_render_pack(r, g->packer, g->fbo, W, H, true, DVBRIDGE_COVER_NONE)) &&
       Read(g, want);
  if (!ok)
  {
    Check(0, way, "bytes", "what it is compared with was not drawn");
    goto out;
  }
  const GLfloat other[4] = {0.5f, 0.25f, 0.75f, 0.0f};
  glBindFramebuffer(GL_FRAMEBUFFER, g->fbo);
  glClearBufferfv(GL_COLOR, 0, other);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  GLuint q = 0, triangles = 0;
  glGenQueries(1, &q);
  glBeginQuery(GL_PRIMITIVES_GENERATED, q);
  ok = dvbridge_render_direct_fits(r, geometry) &&
       dvbridge_render_packed(r, &l->b.frame, p->meta, p->meta_size, pts, pts, geometry, g->scanout, true);
  glEndQuery(GL_PRIMITIVES_GENERATED);
  glGetQueryObjectuiv(q, GL_QUERY_RESULT, &triangles);
  glDeleteQueries(1, &q);
  char text[256];
  size_t n = 0;
  if (ok && Read(g, got))
  {
    for (size_t i = 0; i < BYTES; i += 4)
      n += memcmp(want + i, got + i, 4) != 0;
    snprintf(text, sizeof text, "drawn directly, %zu pixels of %d not as %s", n, W * H,
             native ? "the reference that draws its luma" : "the composed way and its packer");
  }
  else
  {
    n = 1;
    snprintf(text, sizeof text, "not drawn directly: %s", dvbridge_render_not_drawn(r) ? dvbridge_render_not_drawn(r) : "-");
  }
  Check(!n && dvbridge_render_residual_drawn(r) && dvbridge_render_source(r, NULL) == native &&
            dvbridge_render_lut_applied(r) == (lut != NULL),
        way, "bytes", text);
  snprintf(text, sizeof text, "%u passes, %u expected", triangles, expected);
  Check(triangles == expected, way, "passes", text);
out:
  if (r)
    dvbridge_render_set_lut(r, NULL);
  dvbridge_renderer_destroy(ref);
  dvbridge_renderer_destroy(r);
  dvbridge_lut_free(&lut);
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc != 2)
    return 2;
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
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  struct gl g = {0};
  g.log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(g.log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                          .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;
  g.gpu = gl->gpu;
  GLuint color = 0;
  glGenTextures(1, &color);
  glBindTexture(GL_TEXTURE_2D, color);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glGenFramebuffers(1, &g.fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, g.fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  g.scanout = pl_opengl_wrap(g.gpu, pl_opengl_wrap_params(.texture = color, .target = GL_TEXTURE_2D, .width = W, .height = H,
                                                          .iformat = GL_RGBA8));
  g.packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  struct fid_picture p;
  if (!g.scanout || !g.packer || !fid_load(argv[1], &p) || p.bl[0].w != W || p.bl[0].h != H)
    return 1;

  struct layers whole, part;
  struct fid_plane bl[3], el[3];
  for (int c = 0; c < 3; ++c)
  {
    bl[c] = Part(&p.bl[c], p.bl[c].w / 2, p.bl[c].h / 2);
    el[c] = Part(&p.el[c], p.el[c].w / 2, p.el[c].h / 2);
  }
  if (!Import(g.gpu, p.bl, p.bl_loc, p.el, p.el_loc, &whole) || !Import(g.gpu, bl, p.bl_loc, el, p.el_loc, &part))
    return 1;
  // the enhancement layer to the rows of the base layer and then to its columns, four samples to a texel (luma and
  // chroma: four passes, of a quarter of the samples each), the chroma composed, the rows of 4:2:2 and the packing in
  // three parts each (the picture has bars: the inside, what is above it and what is below)
  Way(&g, "native", &whole, &p, 11);
  // the enhancement layer (four), the luma and the chroma composed, the columns of each, the rows of the chroma, the
  // packing (three parts)
  Way(&g, "scaled", &part, &p, 12);
  // the enhancement layer (four), the chroma composed, its rows scaled up, and the picture packed as it is drawn
  Way(&g, "converted", &whole, &p, 7);
  Way(&g, "low-latency", &whole, &p, 7);
  Way(&g, "pattern", &whole, &p, 7);
  Way(&g, "lut", &whole, &p, 7);
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures != 0;
}
