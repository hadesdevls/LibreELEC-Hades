// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): whether a look at the picture of a Dolby Vision
// video that goes out natively (a preview for a phone, the thumbnail of a bookmark) changes a byte of what the display
// is sent, on the software OpenGL ES (zink on lavapipe). A frame with nothing over it is packed as it is drawn, and
// there is no picture of it to read. There are two ways to have one, and each is compared here with the video drawn
// with nobody looking (every frame directly), over the pictures of a profile 7 stream (ref_dump), one after another in
// one renderer, as they play:
// - composed: Kodi draws the frame that a capture waits for as one with a menu over it (RenderDVBridge(): captured):
//   dvbridge_render_rgb(), made whole and read (GetCaptureFramebuffer()), and packed with nothing over it. Every second
//   frame, and in the second round the others, so that every picture goes out composed once and directly after a
//   composed one once: the frame after it has to be the same too (the scene refresh and the ids of the metadata).
// - aside: the picture drawn a second time, small, by a renderer of its own (dvbridge_render_aside(), as the video
//   analyser does): the frame that goes out is drawn directly as always.
// Compared: all the bytes of the 3840x2160 raster, the metadata among them, of
//   native        the source transport, with the enhancement layer
//   native-base   the same without it
//   native-step1, native-step2   the levels that weak graphics step down to
//   scaled        a picture of 1920x1080 scaled to the raster in the source transport
//   low-latency   Low-Latency, mapped to a display of 800 cd/m2
//   converted     the transport converted to BT.2020
// Prints for each "<way>-composed" and "<way>-aside" an "ok:"/"FAIL:" line with the pixels that differ and how far, and
// "PASSED: 0 failed" or "FAILED: <n> failed".
// Usage: preview_test <folder of the pictures of ref_dump>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <dirent.h>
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
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "layers.h"
#include "upload.h"

#include "pack_sources.h"

#define W 3840
#define H 2160
#define BYTES ((size_t)W * H * 4)
#define PICTURES 32
// of the preview: what a phone is shown
#define ASIDE_W 480
#define ASIDE_H 270

static int g_failures;

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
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
static int Import(pl_gpu gpu, const struct fid_picture* p, int part, struct layers* l)
{
  struct fid_plane bl[3], el[3];
  memset(l, 0, sizeof(*l));
  for (int c = 0; c < 3; ++c)
  {
    bl[c] = part ? Part(&p->bl[c], p->bl[c].w / 2, p->bl[c].h / 2) : p->bl[c];
    el[c] = part ? Part(&p->el[c], p->el[c].w / 2, p->el[c].h / 2) : p->el[c];
  }
  const int up = fid_upload(&l->bl, bl, p->bl_loc, 1) && fid_upload(&l->el, el, p->el_loc, 1);
  for (int c = 0; part && c < 3; ++c)
  {
    free(bl[c].v);
    free(el[c].v);
  }
  if (!up)
    return 0;
  struct dvbridge_gl_plane bp[3] = {{l->bl.tex[0], bl[0].w, bl[0].h}, {l->bl.tex[1], bl[1].w, bl[1].h}, {0, 0, 0}};
  struct dvbridge_gl_plane ep[3] = {{l->el.tex[0], el[0].w, el[0].h}, {l->el.tex[1], el[1].w, el[1].h}, {0, 0, 0}};
  return dvbridge_gl_frame_import(&l->b, gpu, DVBRIDGE_P010, bl[0].w, bl[0].h, bp, (enum AVChromaLocation)p->bl_loc) &&
         dvbridge_gl_frame_import(&l->e, gpu, DVBRIDGE_P010, el[0].w, el[0].h, ep, (enum AVChromaLocation)p->el_loc);
}
static void Release(struct layers* l)
{
  dvbridge_gl_frame_release(&l->b);
  dvbridge_gl_frame_release(&l->e);
  glDeleteTextures(3, l->bl.tex);
  glDeleteTextures(3, l->el.tex);
}

struct way
{
  const char* name;
  int native, low, layer, part, step;
};

static struct dvbridge_renderer* Renderer(const struct gl* g, const struct way* w)
{
  struct dvbridge_renderer* r = dvbridge_renderer_create(g->gpu, g->log);
  if (!r)
    return NULL;
  dvbridge_render_use_source_transport(r, w->native);
  dvbridge_render_set_step(r, w->step);
  if (w->low)
  {
    struct dvbridge_hdr10_mapping m;
    memset(&m, 0, sizeof m);
    m.enabled = true;
    m.target = DVBRIDGE_HDR10_TARGET_HDR10;
    m.peak = 800.0f;
    m.black = 0.05f;
    m.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
    m.curve = DVBRIDGE_HDR10_CURVE_BT2390;
    if (!dvbridge_render_set_low_latency(r, &m))
    {
      dvbridge_renderer_destroy(r);
      return NULL;
    }
  }
  return r;
}

enum { DIRECT, COMPOSED, ASIDE, MODES };

// what a reader takes of the picture of a composed frame: some of it, back to memory (nothing is written)
static int Look(const struct gl* g, pl_tex texture, int composed)
{
  unsigned int fbo = 0;
  if (!texture || !pl_opengl_unwrap(g->gpu, texture, NULL, NULL, &fbo) || (composed && !fbo))
    return 0;
  if (!fbo)
    return 1;
  static float row[W * 4];
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
  while (glGetError() != GL_NO_ERROR)
    ;
  glReadPixels(0, texture->params.h / 2, texture->params.w, 1, GL_RGBA, GL_FLOAT, row);
  const int ok = glGetError() == GL_NO_ERROR || !composed;
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
  return ok;
}

// one frame as Kodi draws it; 0: it was not drawn
static int Frame(const struct gl* g, struct dvbridge_renderer* r, struct dvbridge_renderer* aside, struct layers* l,
                 const struct way* w, const struct fid_picture* p, double pts, int mode, uint8_t* into)
{
  const struct dvbridge_geometry geometry = {l->bl.w, l->bl.h, 0, 0, W, H, {0, 0, 0, 0}};
  l->b.frame.enhancement_layer = w->layer ? &l->e.frame : NULL;
  const GLfloat other[4] = {0.5f, 0.25f, 0.75f, 0.0f};
  glBindFramebuffer(GL_FRAMEBUFFER, g->fbo);
  glClearBufferfv(GL_COLOR, 0, other);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (mode == ASIDE)
  {
    const struct dvbridge_view view = {0.0f, 0.0f, (float)l->bl.w, (float)l->bl.h, 0, 0, ASIDE_W, ASIDE_H};
    if (!dvbridge_render_aside(aside, r, &l->b.frame, p->meta, p->meta_size, NULL, pts, pts, NULL, view, ASIDE_W,
                               ASIDE_H) ||
        !Look(g, dvbridge_render_hdr10_texture(aside), 0))
      return 0;
  }
  if (mode == COMPOSED)
  {
    if (!dvbridge_render_rgb(r, &l->b.frame, p->meta, p->meta_size, pts, pts, geometry) ||
        !dvbridge_render_complete(r) || !Look(g, dvbridge_render_texture(r), 1) ||
        !dvbridge_render_pack(r, g->packer, g->fbo, W, H, true, DVBRIDGE_COVER_NONE))
      return 0;
  }
  else if (!dvbridge_render_direct_fits(r, geometry) ||
           !dvbridge_render_packed(r, &l->b.frame, p->meta, p->meta_size, pts, pts, geometry, g->scanout, true))
    return 0;
  if (!Read(g, into) || dvbridge_render_source(r, NULL) != (bool)w->native)
    return 0;
  if (!w->low)
    dvbridge_render_commit(r);
  return 1;
}

struct sum
{
  long frames, looked, notDrawn, pixels, looked_pixels;
  int most;
};

// the two rasters of a frame: the pixels that differ, and how far
static void Compare(const uint8_t* a, const uint8_t* b, int looked, struct sum* s)
{
  ++s->frames;
  s->looked += looked;
  if (!memcmp(a, b, BYTES))
    return;
  for (size_t i = 0; i < BYTES; i += 4)
  {
    if (!memcmp(a + i, b + i, 4))
      continue;
    ++s->pixels;
    s->looked_pixels += looked;
    for (int c = 0; c < 4; ++c)
    {
      const int d = abs(a[i + c] - b[i + c]);
      s->most = d > s->most ? d : s->most;
    }
  }
}

static void Way(const struct gl* g, const struct way* w, struct fid_picture* pictures, int count)
{
  static uint8_t *want, *got;
  want = want ? want : malloc(BYTES);
  got = got ? got : malloc(BYTES);
  struct dvbridge_renderer* r[MODES] = {0};
  struct dvbridge_renderer* aside = dvbridge_renderer_create_hdr10(g->gpu, g->log);
  int ok = want && got && aside && dvbridge_render_hdr10_store(aside, 1023, false);
  for (int m = 0; m < MODES; ++m)
    ok = (r[m] = Renderer(g, w)) != NULL && ok;
  struct sum sums[MODES] = {{0}};
  int frame = 0;
  for (int round = 0; ok && round < 2; ++round)
    for (int i = 0; i < count; ++i, ++frame)
    {
      struct layers l;
      const double pts = 1.0 + frame / 23.976;
      const int look = (i + round) % 2 == 0;
      if (!Import(g->gpu, &pictures[i], w->part, &l))
      {
        ok = 0;
        break;
      }
      if (!Frame(g, r[DIRECT], NULL, &l, w, &pictures[i], pts, DIRECT, want))
        ++sums[DIRECT].notDrawn;
      for (int m = COMPOSED; m < MODES; ++m)
        if (!Frame(g, r[m], aside, &l, w, &pictures[i], pts, look ? m : DIRECT, got))
          ++sums[m].notDrawn;
        else
          Compare(want, got, look, &sums[m]);
      Release(&l);
    }
  for (int m = COMPOSED; m < MODES; ++m)
  {
    const struct sum* s = &sums[m];
    const int good = ok && !sums[DIRECT].notDrawn && !s->notDrawn && s->frames == 2 * count && s->looked == count &&
                     !s->pixels;
    printf("%s %s-%s: %ld frames, %ld looked at, %ld not drawn; %ld pixels differ (%ld of them in frames looked at), "
           "by %d at most\n",
           good ? "ok:  " : "FAIL:", w->name, m == COMPOSED ? "composed" : "aside", s->frames, s->looked,
           s->notDrawn + sums[DIRECT].notDrawn, s->pixels, s->looked_pixels, s->most);
    fflush(stdout);
    g_failures += !good;
  }
  for (int m = 0; m < MODES; ++m)
    dvbridge_renderer_destroy(r[m]);
  dvbridge_renderer_destroy(aside);
}

static int Number(const void* a, const void* b)
{
  return *(const int*)a - *(const int*)b;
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
  if (!g.scanout || !g.packer)
    return 1;

  // the pictures (p<number>), in the order of the stream
  static struct fid_picture pictures[PICTURES];
  int numbers[PICTURES], count = 0;
  DIR* d = opendir(argv[1]);
  for (struct dirent* e; d && (e = readdir(d));)
    if (e->d_name[0] == 'p' && atoi(e->d_name + 1) > 0 && count < PICTURES)
      numbers[count++] = atoi(e->d_name + 1);
  if (d)
    closedir(d);
  qsort(numbers, (size_t)count, sizeof *numbers, Number);
  for (int i = 0; i < count; ++i)
  {
    char path[512];
    snprintf(path, sizeof path, "%s/p%d", argv[1], numbers[i]);
    if (!fid_load(path, &pictures[i]) || pictures[i].bl[0].w != W || pictures[i].bl[0].h != H)
      return 1;
  }
  // (an odd number, for every picture to be looked at once and not in the frame before or after)
  printf("%d pictures\n", count);
  if (count < 3)
    return 1;

  static const struct way ways[] = {
      {"native", 1, 0, 1, 0, 0},       {"native-base", 1, 0, 0, 0, 0}, {"native-step1", 1, 0, 1, 0, 1},
      {"native-step2", 1, 0, 1, 0, 2}, {"scaled", 1, 0, 1, 1, 0},      {"low-latency", 0, 1, 1, 0, 0},
      {"converted", 0, 0, 1, 0, 0},
  };
  const char* only = getenv("PREVIEW_ONLY");
  for (size_t i = 0; i < sizeof ways / sizeof *ways; ++i)
    if (!only || !strcmp(only, ways[i].name))
      Way(&g, &ways[i], pictures, count);
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures != 0;
}
