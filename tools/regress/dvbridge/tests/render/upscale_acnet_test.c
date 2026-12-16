// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into Kodi or into an image): the upscaler ACNet f8b8
// (dvbridge_upscale.h), loaded as Kodi loads it (dvbridge_upscale_load(), from the folder of the upscalers) and drawn by
// the bridge of the tree under test with an SDR picture, as Kodi draws one with an upscaler (dvbridge_render_plain()),
// on a software OpenGL ES (zink on lavapipe). A hook that runs after its shaders (at PL_HOOK_LUMA_INPUT, given to the
// bridge as a second hook of the upscaler) reads back the luma that they drew, and that luma is compared with the
// reference of ref/render/acnet-f8b8.ref (acnet_ref.py: the passes of the shader in double precision, computed once):
// - load: ACNet f8b8 loaded from the folder, one hook of the stage of the luma; from a folder without its file, not
//   loaded, and the upscaler left off;
// - drawn: the picture of the reference (32x24) drawn at twice its size and at 39x29 (1.22 times): said to be
//   upscaled, its shaders not failed, and the luma that they drew is twice the size of the picture and is the
//   reference: at most MAX_DIFF from it (a hundredth of a code of 10 bits) and MEAN_DIFF on average;
// - its condition: drawn at 38x28 (1.19 times), its shaders do not run (as their //!WHEN lines and Kodi's ShadersRun()
//   say: more than 1.2 times), and the hook sees the luma of the picture as it was uploaded;
// - the other direction: FSRCNNX x2 16-0-4-1, loaded and drawn the same way, is far from the reference (on average
//   more than a code of 10 bits, OTHER_FAR): the comparison tells one network from another.
// Prints "ok:"/"FAIL:" lines, a "diff:" line for each comparison, and "PASSED: 0 failed" or "FAILED: <n> failed".
// Usage: upscale_acnet_test <upscalers dir> <reference>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <libplacebo/opengl.h>
#include <libplacebo/renderer.h>
#include <libplacebo/shaders/sampling.h>
#include <libplacebo/utils/upload.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_render.h"
#include "dvbridge_upscale.h"

// The largest difference from the reference, and the difference on average, that the drawing may have: the passes run
// in floats of 32 bits on the GPU (the bridge draws a plain picture with min_fbo_precision 32) and in double precision
// in the reference. Measured: 0.0000017 at most, 0.00000013 on average. A hundredth of a code of 10 bits at most; one
// weight of the shader 1 % off moved the luma by 0.0042 at most and 0.00041 on average
#define MAX_DIFF 0.00001
#define MEAN_DIFF 0.000001
// How far another network must be, on average: a code of 10 bits
#define OTHER_FAR 0.001

static int g_failures;

static void Check(int ok, const char* id, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
static void Check(int ok, const char* id, const char* fmt, ...)
{
  char text[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof text, fmt, ap);
  va_end(ap);
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, text);
  if (!ok)
    ++g_failures;
}

// ---------------------------------------------------------------------------------------------- the reference
struct reference
{
  int w, h;          // the picture
  uint16_t* codes;   // w * h codes of its luma, row by row
  float* luma;       // (2w) * (2h): the luma that ACNet f8b8 gives it
};

static int ReadReference(const char* path, struct reference* r)
{
  memset(r, 0, sizeof(*r));
  FILE* f = fopen(path, "r");
  if (!f)
    return 0;
  char line[8192];
  int ok = 0;
  while (fgets(line, sizeof line, f))
  {
    if (line[0] == '#' || !strncmp(line, "shader-sha256 ", 14))
      continue;
    if (sscanf(line, "size %d %d", &r->w, &r->h) == 2)
    {
      if (r->w < 1 || r->h < 1 || r->w > 256 || r->h > 256)
        break;
      r->codes = calloc((size_t)r->w * r->h, sizeof(uint16_t));
      r->luma = calloc((size_t)r->w * r->h * 4, sizeof(float));
      continue;
    }
    if (!strcmp(line, "codes\n") && r->codes)
    {
      int n = 0;
      for (unsigned v; n < r->w * r->h && fscanf(f, "%u", &v) == 1; ++n)
        r->codes[n] = (uint16_t)v;
      if (n != r->w * r->h)
        break;
      continue;
    }
    if (!strcmp(line, "luma\n") && r->luma)
    {
      int n = 0;
      for (float v; n < r->w * r->h * 4 && fscanf(f, "%f", &v) == 1; ++n)
        r->luma[n] = v;
      ok = n == r->w * r->h * 4;
      break;
    }
  }
  fclose(f);
  return ok;
}

// ---------------------------------------------------------------------------------------------- the hook that reads
// What the hook after the upscaler's shaders saw: the texture of the luma it was given, read back (its first
// component), by nearest sampling at the centres of its texels
struct seen
{
  int calls, w, h, failed;
  float* data;
};

static struct pl_hook_res SeenHook(void* priv, const struct pl_hook_params* p)
{
  struct seen* s = priv;
  s->calls++;
  free(s->data);
  s->data = NULL;
  s->w = p->tex->params.w;
  s->h = p->tex->params.h;
  pl_fmt f = pl_find_fmt(p->gpu, PL_FMT_FLOAT, 4, 32, 32, PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE);
  pl_tex rgba = f ? pl_tex_create(p->gpu, pl_tex_params(.w = s->w, .h = s->h, .format = f, .renderable = true,
                                                        .host_readable = true))
                  : NULL;
  pl_shader sh = rgba ? pl_dispatch_begin(p->dispatch) : NULL;
  bool ok = sh && pl_shader_sample_nearest(sh, pl_sample_src(.tex = p->tex)) &&
            pl_dispatch_finish(p->dispatch, pl_dispatch_params(.shader = &sh, .target = rgba));
  float* px = ok ? malloc((size_t)s->w * s->h * 4 * sizeof(float)) : NULL;
  ok = px && pl_tex_download(p->gpu, pl_tex_transfer_params(.tex = rgba, .ptr = px));
  if (ok)
  {
    s->data = malloc((size_t)s->w * s->h * sizeof(float));
    for (size_t i = 0; i < (size_t)s->w * s->h; ++i)
      s->data[i] = px[i * 4];
  }
  free(px);
  pl_tex_destroy(p->gpu, &rgba);
  s->failed = !ok;
  return (struct pl_hook_res){.output = PL_HOOK_SIG_NONE};
}

struct drawn
{
  int ok, upscaled, failed;
};

// The picture drawn by the bridge at dw x dh with the upscaler u, and the hook that reads after its shaders
static struct drawn Draw(struct dvbridge_renderer* rr, const struct pl_frame* src, int w, int h,
                         struct dvbridge_upscaler* u, struct seen* s, int dw, int dh)
{
  struct drawn d = {0};
  const struct pl_hook reader = {.stages = PL_HOOK_LUMA_INPUT, .input = PL_HOOK_SIG_TEX, .hook = SeenHook,
                                 .priv = s, .signature = 0x4841444553414331ULL};
  if (u->num_hooks >= DVBRIDGE_UPSCALE_HOOKS)
    return d;
  u->hooks[u->num_hooks++] = &reader;
  dvbridge_render_set_upscaler(rr, u);
  struct dvbridge_plain plain = {0};
  plain.sdr = DVBRIDGE_PLAIN_SDR_BT709;
  plain.sdr_primaries = DVBRIDGE_PLAIN_PRIM_BT709;
  const struct dvbridge_view view = {0, 0, (float)w, (float)h, 0, 0, dw, dh};
  s->calls = 0;
  d.ok = dvbridge_render_plain(rr, src, &plain, view, dw, dh);
  d.upscaled = dvbridge_render_upscaled(rr);
  d.failed = dvbridge_render_upscaler_failed(rr);
  dvbridge_render_set_upscaler(rr, NULL);
  u->hooks[--u->num_hooks] = NULL;
  return d;
}

// The luma that the hook saw against the reference: the largest difference and the difference on average
static void Compare(const char* what, const struct seen* s, const struct reference* r, double* maxd, double* meand)
{
  *maxd = INFINITY;
  *meand = INFINITY;
  if (!s->data || s->w != 2 * r->w || s->h != 2 * r->h)
    return;
  double mx = 0, sum = 0;
  const size_t n = (size_t)s->w * s->h;
  for (size_t i = 0; i < n; ++i)
  {
    const double d = fabs((double)s->data[i] - (double)r->luma[i]);
    mx = d > mx ? d : mx;
    sum += d;
  }
  *maxd = mx;
  *meand = sum / (double)n;
  printf("diff: %s: largest %.7f, on average %.8f, over %zu texels\n", what, *maxd, *meand, n);
}

int main(int argc, char** argv)
{
  if (argc != 3)
    return 2;
  setvbuf(stdout, NULL, _IONBF, 0);
  const char* dir = argv[1];
  struct reference ref;
  const int read = ReadReference(argv[2], &ref);
  Check(read, "reference-read", "%s: a picture of %dx%d and the luma of twice its size", argv[2], ref.w, ref.h);
  if (!read)
  {
    printf("FAILED: %d failed\n", g_failures);
    return 1;
  }
  const int w = ref.w, h = ref.h;

  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, nc = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLConfig cfg = NULL;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &nc) || !nc)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = pl_log_color, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                        .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;
  pl_gpu gpu = gl->gpu;

  // the picture: its luma, codes of 16 bits in limited range, and a neutral chroma of half its size (4:2:0)
  const int cw = (w + 1) / 2, ch = (h + 1) / 2;
  uint16_t* neutral = malloc((size_t)cw * ch * sizeof(uint16_t));
  for (int i = 0; i < cw * ch; ++i)
    neutral[i] = 32768;
  struct pl_frame src = {
      .num_planes = 3,
      .repr = {.sys = PL_COLOR_SYSTEM_BT_709, .levels = PL_COLOR_LEVELS_LIMITED,
               .bits = {.sample_depth = 16, .color_depth = 16}},
      .color = pl_color_space_bt709,
      .crop = {0, 0, (float)w, (float)h},
  };
  pl_tex tex[3] = {0};
  const int uploaded =
      pl_upload_plane(gpu, &src.planes[0], &tex[0],
                      &(struct pl_plane_data){.type = PL_FMT_UNORM, .width = w, .height = h, .component_size = {16},
                                              .component_map = {PL_CHANNEL_Y}, .pixel_stride = 2,
                                              .pixels = ref.codes}) &&
      pl_upload_plane(gpu, &src.planes[1], &tex[1],
                      &(struct pl_plane_data){.type = PL_FMT_UNORM, .width = cw, .height = ch, .component_size = {16},
                                              .component_map = {PL_CHANNEL_CB}, .pixel_stride = 2,
                                              .pixels = neutral}) &&
      pl_upload_plane(gpu, &src.planes[2], &tex[2],
                      &(struct pl_plane_data){.type = PL_FMT_UNORM, .width = cw, .height = ch, .component_size = {16},
                                              .component_map = {PL_CHANNEL_CR}, .pixel_stride = 2,
                                              .pixels = neutral});
  pl_frame_set_chroma_location(&src, PL_CHROMA_LEFT);
  Check(uploaded, "upload", "the picture uploaded (%dx%d, 4:2:0, 16 bits)", w, h);

  // --- load
  struct dvbridge_upscaler acnet, fsrcnnx, missing;
  char why[512] = "";
  const int la = dvbridge_upscale_load(&acnet, gpu, DVBRIDGE_UPSCALE_ACNET, dir, why, sizeof why);
  const char* name = dvbridge_upscale_name(DVBRIDGE_UPSCALE_ACNET);
  Check(la && acnet.method == DVBRIDGE_UPSCALE_ACNET && acnet.num_hooks == 1 &&
            acnet.hooks[0]->stages == PL_HOOK_LUMA_INPUT && name && !strcmp(name, "ACNet f8b8"),
        "load", "%s from %s: loaded %d (%s), %d hooks, of the stage of the luma %d", name ? name : "(no name)", dir, la,
        la ? "" : why, acnet.num_hooks, acnet.num_hooks == 1 && acnet.hooks[0]->stages == PL_HOOK_LUMA_INPUT);
  char nowhere[1024];
  snprintf(nowhere, sizeof nowhere, "%s/no-such-folder", dir);
  const int lm = dvbridge_upscale_load(&missing, gpu, DVBRIDGE_UPSCALE_ACNET, nowhere, why, sizeof why);
  Check(!lm && missing.method == DVBRIDGE_UPSCALE_OFF && missing.num_hooks == 0 && strstr(why, "could not be read"),
        "load-missing", "from a folder without its file: loaded %d, left off %d (%s)", lm,
        missing.method == DVBRIDGE_UPSCALE_OFF && missing.num_hooks == 0, why);
  const int lf = dvbridge_upscale_load(&fsrcnnx, gpu, DVBRIDGE_UPSCALE_FSRCNNX16, dir, why, sizeof why);
  Check(lf && fsrcnnx.num_hooks == 1, "load-other", "%s from %s: loaded %d (%s)",
        dvbridge_upscale_name(DVBRIDGE_UPSCALE_FSRCNNX16), dir, lf, lf ? "" : why);

  struct dvbridge_renderer* rr = dvbridge_renderer_create_hdr10(gpu, log);
  struct seen s = {0};
  if (uploaded && la && lf && rr)
  {
    // --- drawn, at twice its size and at 1.22 times
    const int sizes[2][2] = {{2 * w, 2 * h}, {w + w / 4 - 1, h + h / 4 - 1}};
    for (int k = 0; k < 2; ++k)
    {
      const int dw = sizes[k][0], dh = sizes[k][1];
      const struct drawn d = Draw(rr, &src, w, h, &acnet, &s, dw, dh);
      Check(d.ok && d.upscaled && !d.failed && s.calls == 1 && !s.failed && s.data && s.w == 2 * w && s.h == 2 * h,
            "drawn", "at %dx%d (%.3f times): drawn %d, upscaled %d, failed %d, the hook after it ran %d times and "
            "saw %dx%d", dw, dh, (double)dw / w, d.ok, d.upscaled, d.failed, s.calls, s.w, s.h);
      char what[64];
      snprintf(what, sizeof what, "ACNet f8b8 at %dx%d", dw, dh);
      double mx, mean;
      Compare(what, &s, &ref, &mx, &mean);
      Check(mx <= MAX_DIFF && mean <= MEAN_DIFF, "reference", "%s against the reference: largest difference %.7f "
            "(at most %g), on average %.8f (at most %g)", what, mx, MAX_DIFF, mean, MEAN_DIFF);
    }

    // --- its condition: at 1.19 times its shaders do not run
    {
      const int dw = w + w / 4 - 2, dh = h + h / 4 - 2;
      const struct drawn d = Draw(rr, &src, w, h, &acnet, &s, dw, dh);
      int same = 0;
      if (s.data && s.w == w && s.h == h)
        for (int i = 0; i < w * h; ++i)
          same += fabsf(s.data[i] - (float)ref.codes[i] / 65535.0f) <= 0.5f / 65535.0f;
      Check(d.ok && !d.failed && s.calls == 1 && s.w == w && s.h == h && same == w * h, "not-run",
            "at %dx%d (%.3f times): drawn %d, failed %d, the hook after it ran %d times and saw %dx%d, the luma as "
            "uploaded in %d of %d texels", dw, dh, (double)dw / w, d.ok, d.failed, s.calls, s.w, s.h, same, w * h);
    }

    // --- the other direction: another network is far from the reference
    {
      const struct drawn d = Draw(rr, &src, w, h, &fsrcnnx, &s, 2 * w, 2 * h);
      double mx, mean;
      Compare("FSRCNNX x2 16-0-4-1 at twice the size", &s, &ref, &mx, &mean);
      Check(d.ok && d.upscaled && s.w == 2 * w && s.h == 2 * h && isfinite(mean) && mean > OTHER_FAR,
            "other-far", "FSRCNNX x2 16-0-4-1, drawn %d, upscaled %d, %dx%d: on average %.8f from the reference (more "
            "than %g)", d.ok, d.upscaled, s.w, s.h, mean, OTHER_FAR);
    }
  }

  // everything made is destroyed before the context and the display (upscale_hook_test.c)
  free(s.data);
  if (rr)
    dvbridge_renderer_destroy(rr);
  dvbridge_upscale_free(&acnet);
  dvbridge_upscale_free(&fsrcnnx);
  for (int i = 0; i < 3; ++i)
    pl_tex_destroy(gpu, &tex[i]);
  pl_opengl_destroy(&gl);
  pl_log_destroy(&log);
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(dpy, pb);
  eglDestroyContext(dpy, ctx);
  eglTerminate(dpy);
  eglReleaseThread();
  free(neutral);
  free(ref.codes);
  free(ref.luma);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
