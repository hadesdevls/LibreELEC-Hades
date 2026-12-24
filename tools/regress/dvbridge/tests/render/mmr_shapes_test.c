// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image).
//
// Every shape that an MMR mapping of the chroma can have (ETSI GS CCM 001, clause 5.4.2.3.3) composed by libplacebo
// with the table of its terms of one sample (pl_render_params.dovi_ccm_mmr_table, with each arithmetic it has) and
// without: 1 to 8 pieces of order 1 to 3, all of them MMR, the first, the last or every other one, with the other
// component of another shape. The shader of each is its own: a shape that does not build turns the composer off for the
// rest of the film. Each has to be composed, without an error in the log, and to the same bytes as without the table.
//
// Usage: mmr_shapes_test
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <libplacebo/opengl.h>
#include <libplacebo/renderer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 128, H = 64, MAX_SHAPES = 128 };

static uint32_t g_random = 1;
static int g_errors, g_failed;

static uint32_t next(void)
{
  g_random ^= g_random << 13;
  g_random ^= g_random >> 17;
  g_random ^= g_random << 5;
  return g_random;
}

static void say(void* priv, enum pl_log_level level, const char* text)
{
  (void)priv;
  if (level <= PL_LOG_ERR && !g_errors++)
    printf("  log: %.200s\n", text);
}

static pl_tex upload(pl_gpu gpu, int w, int h, int comps)
{
  uint16_t data[W * H * 2];
  for (int i = 0; i < w * h * comps; ++i)
    data[i] = (uint16_t)((i < 1024 ? i : next() & 1023) << 6);
  return pl_tex_create(gpu, pl_tex_params(.w = w, .h = h, .sampleable = true, .initial_data = data,
                                          .format = pl_find_fmt(gpu, PL_FMT_UNORM, comps, 16, 16, PL_FMT_CAP_SAMPLEABLE)));
}

typedef struct
{
  int pieces, order, which; // which pieces are MMR: 0 all, 1 the first, 2 the last, 3 every other one
} shape;

static void curve(struct pl_dovi_ccm_curve* cv, shape s)
{
  memset(cv, 0, sizeof *cv);
  cv->num_pivots = (uint8_t)(s.pieces + 1);
  for (int i = 0; i <= s.pieces; ++i)
    cv->pivots[i] = (uint16_t)(1023 * i / s.pieces);
  for (int i = 0; i < s.pieces; ++i)
  {
    const int mmr = s.which == 0 || (s.which == 1 && i == 0) || (s.which == 2 && i == s.pieces - 1) ||
                    (s.which == 3 && !(i & 1));
    cv->mapping_idc[i] = (uint8_t)(mmr && s.order);
    if (cv->mapping_idc[i])
    {
      // the first MMR piece of the order of the shape, the rest up to it
      const int order = i == 0 || s.which == 2 ? s.order : 1 + (int)(next() % (unsigned)s.order);
      cv->mmr_order[i] = (uint8_t)order;
      cv->mmr_constant[i] = (int64_t)(next() % (1 << 22));
      for (int o = 0; o < order; ++o)
        for (int j = 0; j < 7; ++j)
          cv->mmr_coef[i][o][j] = (int64_t)(next() % (1 << 24)) - (1 << 23);
    }
    else
    {
      cv->poly_order[i] = 1;
      cv->poly_coef[i][0] = (int64_t)(next() % (1 << 20));
      cv->poly_coef[i][1] = 1 << 22;
    }
  }
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0);
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  EGLDisplay dpy = get(0x31DD, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, n = 0;
  EGLConfig cfg;
  const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  if (!eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API) ||
      !eglChooseConfig(dpy, want, &cfg, 1, &n) || !n)
    return 2;
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, version);
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, size);
  if (!eglMakeCurrent(dpy, pb, pb, ctx))
    return 2;
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = say, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t(*)(const char*))eglGetProcAddress,
                                                         .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 2;
  pl_gpu gpu = gl->gpu;

  struct pl_dovi_metadata dovi = {.linear = pl_matrix3x3_identity, .nonlinear = pl_matrix3x3_identity};
  struct pl_dovi_ccm* ccm = &dovi.ccm;
  ccm->valid = true;
  ccm->coef_log2_denom = 23;
  ccm->bl_bit_depth = ccm->el_bit_depth = 10;
  ccm->hdr_bit_depth = 12;
  ccm->disable_residual = true;
  const struct pl_color_space color = {.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ};
  struct pl_frame image = {
      .num_planes = 2,
      .planes = {{.texture = upload(gpu, W, H, 1), .components = 1, .component_mapping = {0}},
                 {.texture = upload(gpu, W / 2, H / 2, 2), .components = 2, .component_mapping = {1, 2}}},
      .repr = {.sys = PL_COLOR_SYSTEM_DOLBYVISION, .levels = PL_COLOR_LEVELS_FULL, .dovi = &dovi,
               .bits = {.sample_depth = 16, .color_depth = 10, .bit_shift = 6}},
      .color = color,
  };
  pl_frame_set_chroma_location(&image, PL_CHROMA_TOP_LEFT);
  pl_tex planes[3]; // the composed luma and chroma, and a target that nothing is drawn on
  for (int i = 0; i < 3; ++i)
    planes[i] = pl_tex_create(gpu, pl_tex_params(.w = i == 1 ? W / 2 : W, .h = i == 1 ? H / 2 : H, .renderable = true,
                                                 .sampleable = true, .host_readable = true,
                                                 .format = pl_find_fmt(gpu, PL_FMT_FLOAT, 1 << i, 32, 32,
                                                                       PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_HOST_READABLE)));
  bool composed = false;
  struct pl_frame target = {.num_planes = 1, .repr = pl_color_repr_rgb, .color = color,
                            .planes = {{.texture = planes[2], .components = 4, .component_mapping = {0, 1, 2, 3}}}};
  struct pl_render_params params = {.dovi_ccm = true, .dovi_ccm_only = true, .dovi_ccm_planes = {planes[0], planes[1]},
                                    .dovi_ccm_composed = &composed, .min_fbo_precision = 32};
  int shapes = 0, drawn = 0;
  static float reads[3][W / 2 * H / 2 * 2]; // the chroma: without the table, with it, and in each other arithmetic
#if PL_DOVI_CCM_MMR_TABLE >= 2
  const int ways = 3;
#else
  const int ways = 2;
#endif
  static const char* const names[] = {"every term in the shader", "with the table", "with the table in integers"};
  uint64_t seen[MAX_SHAPES];
  for (int pieces = 1; pieces <= 8; ++pieces)
    for (int order = 1; order <= 3; ++order)
      for (int which = 0; which < 4; ++which)
      {
        if ((pieces == 1 && which) || (pieces == 2 && which == 3)) // (the same as another)
          continue;
        const shape s = {pieces, order, which}, other = {1 + shapes % 5, shapes % 4, 0};
        memset(&ccm->curve[0], 0, sizeof ccm->curve[0]);
        curve(&ccm->curve[0], (shape){1 + shapes % 8, 0, 0});
        curve(&ccm->curve[1 + (shapes & 1)], s);
        curve(&ccm->curve[2 - (shapes & 1)], other);
        ++shapes;
        for (int way = 0; way < ways; ++way)
        {
          params.dovi_ccm_mmr_table = way > 0;
#if PL_DOVI_CCM_MMR_TABLE >= 2
          params.dovi_ccm_mmr_ints = way > 1;
#endif
          pl_renderer rr = pl_renderer_create(log, gpu); // (one that failed does not try the composer again)
          g_errors = 0;
          composed = false;
          const bool ok = pl_render_image(rr, &image, &target, &params) && composed && !g_errors &&
                          pl_tex_download(gpu, pl_tex_transfer_params(.tex = planes[1], .ptr = reads[way]));
          const bool same = ok && !memcmp(reads[way], reads[0], sizeof reads[0]);
          drawn += ok;
          if (!ok || !same)
          {
            ++g_failed;
            printf("FAIL: %d pieces of order %d (%s), the other of %d of order %d, %s: %s\n", pieces, order,
                   which == 0 ? "all" : which == 1 ? "the first" : which == 2 ? "the last" : "every other", other.pieces,
                   other.order, names[way], ok ? "not the same chroma" : "not composed");
          }
          pl_renderer_destroy(&rr);
        }
        uint64_t hash = 1469598103934665603ull;
        for (size_t i = 0; i < sizeof reads[0]; ++i)
          hash = (hash ^ ((const unsigned char*)reads[0])[i]) * 1099511628211ull;
        for (int i = 0; i < shapes - 1; ++i)
          if (seen[i] == hash)
          {
            ++g_failed;
            printf("FAIL: %d pieces of order %d: the chroma of another shape\n", pieces, order);
          }
        seen[shapes - 1] = hash;
      }
  printf("shapes: %d, %d ways each, %d composed\n", shapes, ways, drawn);
  printf("%s: %d failed\n", g_failed ? "FAILED" : "PASSED", g_failed);
  return g_failed ? 1 : 0;
}
