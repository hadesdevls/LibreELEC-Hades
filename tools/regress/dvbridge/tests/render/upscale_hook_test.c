// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): what the luma hook of an upscaler's shader sees in
// a picture of Dolby Vision drawn by libplacebo. The shaders of the upscalers (dvbridge_upscale.h) are mpv user shaders
// that hook LUMA, which libplacebo runs at PL_HOOK_LUMA_INPUT; the bridge may give them a picture of Dolby Vision only
// where they see its luma composed (base and enhancement layers, as ETSI GS CCM 001 composes them), never the luma of
// the base layer alone. One picture directory (as ccm_gpu_test.c reads it) is drawn three times on the OpenGL ES at
// hand (zink on lavapipe here), the way that test draws it:
// 1. only composed (pl_render_params.dovi_ccm_only) into textures of ours: the composed luma, read back;
// 2. drawn whole with the composer of CCM 001 and a hook at PL_HOOK_LUMA_INPUT that reads back the texture it is given;
// 3. the same with libplacebo's own reshaping (pl_render_params.dovi_ccm off).
// The hook of 2 must see exactly the composed luma of 1 (every texel the same float) and composed must be said; that
// of 3 must see the base layer's luma as it was uploaded (not composed), and the composed luma must differ from the
// base layer's (else the picture proves nothing). An mpv user shader that hooks LUMA is parsed and must be of the
// stage PL_HOOK_LUMA_INPUT.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: upscale_hook_test <picture dir>   (DV_NOEL=1: drawn without its enhancement layer)
#define main ccm_gpu_test_main
#include "ccm_gpu_test.c"
#undef main

#include <libplacebo/shaders/custom.h>

static int g_failures;
static void Check(int ok, const char* id, const char* what)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, what);
  if (!ok)
    ++g_failures;
}

// what the hook saw: the texture it was given, read back (its first component, one float a texel). It is read by
// nearest sampling, at the texel centres: a bilinear read of a float texture there is not exact on lavapipe (read so,
// 628 471 of the 8 294 400 texels of the composed luma came back off by up to 0.44 of a code, each by a share of its
// neighbours)
struct seen
{
  pl_tex rgba; // a host-readable target of the size of the hooked texture
  float* data;
  int w, h, calls, failed;
  pl_tex tex;
};

static struct pl_hook_res seen_hook(void* priv, const struct pl_hook_params* p)
{
  struct seen* s = priv;
  s->calls++;
  s->tex = p->tex;
  s->w = p->tex->params.w;
  s->h = p->tex->params.h;
  pl_fmt f = pl_find_fmt(p->gpu, PL_FMT_FLOAT, 4, 32, 32, PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE);
  s->rgba = f ? pl_tex_create(p->gpu, pl_tex_params(.w = s->w, .h = s->h, .format = f, .renderable = true,
                                                    .host_readable = true))
              : NULL;
  pl_shader sh = s->rgba ? pl_dispatch_begin(p->dispatch) : NULL;
  bool ok = sh && pl_shader_sample_nearest(sh, pl_sample_src(.tex = p->tex)) &&
            pl_dispatch_finish(p->dispatch, pl_dispatch_params(.shader = &sh, .target = s->rgba));
  float* px = ok ? malloc((size_t)s->w * s->h * 16) : NULL;
  ok = px && pl_tex_download(p->gpu, pl_tex_transfer_params(.tex = s->rgba, .ptr = px));
  if (ok)
  {
    s->data = malloc((size_t)s->w * s->h * sizeof(float));
    for (size_t i = 0; i < (size_t)s->w * s->h; ++i)
      s->data[i] = px[i * 4];
  }
  free(px);
  s->failed = !ok;
  return (struct pl_hook_res){.output = PL_HOOK_SIG_NONE};
}

static int draw(pl_renderer rr, struct pl_frame* image, struct pl_frame* target, struct pl_render_params params,
                bool ccm, struct seen* s, bool* composed)
{
  const struct pl_hook hook = {.stages = PL_HOOK_LUMA_INPUT, .input = PL_HOOK_SIG_TEX, .hook = seen_hook,
                               .priv = s, .signature = 0x4456504943303031ULL};
  const struct pl_hook* hooks[1] = {&hook};
  params.dovi_ccm = ccm;
  params.hooks = hooks;
  params.num_hooks = 1;
  *composed = false;
  params.dovi_ccm_composed = composed;
  pl_renderer_flush_cache(rr);
  return pl_render_image(rr, image, target, &params);
}

int main(int argc, char** argv)
{
  if (argc != 2)
    return 2;
  setvbuf(stdout, NULL, _IONBF, 0);
  snprintf(g_dir, sizeof g_dir, "%s", argv[1]);
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  EGLDisplay dpy = get(0x31DD, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, n = 0;
  if (!eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  EGLConfig cfg;
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (!eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = pl_log_color, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t(*)(const char*))eglGetProcAddress,
                                                         .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;
  pl_gpu gpu = gl->gpu;
  char what[300];

  // the stage of an mpv user shader that hooks LUMA, as the upscalers' are
  static const char probe[] = "//!HOOK LUMA\n//!BIND HOOKED\n//!DESC test probe\nvec4 hook() { return HOOKED_tex(HOOKED_pos); }\n";
  const struct pl_hook* parsed = pl_mpv_user_shader_parse(gpu, probe, strlen(probe));
  snprintf(what, sizeof what, "an mpv user shader that hooks LUMA is run at PL_HOOK_LUMA_INPUT (stages 0x%x)",
           parsed ? (unsigned)parsed->stages : 0u);
  Check(parsed && parsed->stages == PL_HOOK_LUMA_INPUT, "hook-stage", what);
  pl_mpv_user_shader_destroy(&parsed);

  const int bw = (int)ki("bl.width"), bh = (int)ki("bl.height"), ew = (int)ki("el.width"), eh = (int)ki("el.height");
  const int bld = (int)ki("hdr.bl_bit_depth"), eld = (int)ki("hdr.el_bit_depth");
  struct pl_frame image, el;
  layer(gpu, &image, "bl", bw, bh, bld, 0);
  layer(gpu, &el, "el", ew, eh, eld, 0);
  const pl_tex bl_luma = image.planes[0].texture;
  AVDOVIMetadata* rpu = build_rpu();
  struct pl_dovi_metadata dovi;
  memset(&dovi, 0, sizeof dovi);
  struct pl_color_repr repr = {0};
  struct pl_color_space color = {0};
  pl_map_avdovi_metadata(&color, &repr, &dovi, rpu);
  repr.bits = image.repr.bits;
  image.repr = repr;
  image.color = color;
  pl_frame_set_chroma_location(&image, pl_chroma_from_av((enum AVChromaLocation)ki("bl.chroma_location")));
  pl_frame_set_chroma_location(&el, pl_chroma_from_av((enum AVChromaLocation)ki("el.chroma_location")));
  // DV_NOEL: without the enhancement layer (composed as a picture of profile 8.1 is)
  if (!getenv("DV_NOEL"))
    image.enhancement_layer = &el;
  printf("upscale_hook_test %s: base layer %dx%d (%d bits), enhancement layer %dx%d, nlq_active %d\n", g_dir, bw, bh,
         bld, ew, eh, dovi.nlq_active);

  pl_fmt tfmt = pl_find_fmt(gpu, PL_FMT_FLOAT, 4, 32, 32, PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE);
  pl_tex target_tex = pl_tex_create(gpu, pl_tex_params(.w = W, .h = H, .format = tfmt, .renderable = true,
                                                       .sampleable = true));
  struct pl_frame target = {
      .num_planes = 1,
      .planes = {{.texture = target_tex, .components = 4, .component_mapping = {0, 1, 2, 3}}},
      .repr = pl_color_repr_rgb,
      .color = color,
  };
  struct pl_render_params params = pl_render_default_params;
  params.min_fbo_precision = 32;
  params.peak_detect_params = NULL;
  params.dither_params = NULL;
  params.frame_mixer = NULL;
  params.skip_caching_single_frame = true;
  params.border = PL_CLEAR_SKIP;
  pl_renderer rr = pl_renderer_create(log, gpu);

  // 1. only composed, into textures of ours (the composer's formats: 32-bit floats)
  pl_fmt f1 = pl_find_fmt(gpu, PL_FMT_FLOAT, 1, 32, 32, PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE);
  pl_fmt f2 = pl_find_fmt(gpu, PL_FMT_FLOAT, 2, 32, 32, PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE);
  pl_tex dl = pl_tex_create(gpu, pl_tex_params(.w = bw, .h = bh, .format = f1, .renderable = true, .sampleable = true,
                                               .host_readable = true));
  pl_tex dc = pl_tex_create(gpu, pl_tex_params(.w = image.planes[1].texture->params.w,
                                               .h = image.planes[1].texture->params.h, .format = f2,
                                               .renderable = true, .sampleable = true));
  struct pl_render_params only = params;
  bool composed_only = false;
  only.dovi_ccm = true;
  only.dovi_ccm_only = true;
  only.dovi_ccm_planes[0] = dl;
  only.dovi_ccm_planes[1] = dc;
  only.dovi_ccm_composed = &composed_only;
  const bool r1 = dl && dc && pl_render_image(rr, &image, &target, &only);
  float* composed = malloc((size_t)bw * bh * sizeof(float));
  const bool d1 = r1 && pl_tex_download(gpu, pl_tex_transfer_params(.tex = dl, .ptr = composed));
  Check(r1 && d1 && composed_only, "composed-only", "the picture only composed, its composed luma read back");

  // 2. drawn whole with the composer of CCM 001
  struct seen ccm = {0};
  bool composed2 = false;
  const bool r2 = draw(rr, &image, &target, params, true, &ccm, &composed2);
  snprintf(what, sizeof what, "drawn with the composer of CCM 001: drawn %d, composed %d, the hook ran %d times on a "
           "%dx%d texture, read back %d", r2, composed2, ccm.calls, ccm.w, ccm.h, !ccm.failed && ccm.data);
  Check(r2 && composed2 && ccm.calls == 1 && !ccm.failed && ccm.data && ccm.w == bw && ccm.h == bh, "ccm-hook-ran",
        what);
  long same = 0, total = (long)bw * bh, differ_bl = 0;
  if (d1 && ccm.data && ccm.w == bw && ccm.h == bh)
    for (long i = 0; i < total; ++i)
      same += memcmp(&composed[i], &ccm.data[i], sizeof(float)) == 0;
  snprintf(what, sizeof what, "the hook of the luma sees the composed luma: %ld of %ld texels the same float", same,
           total);
  Check(total > 0 && same == total, "ccm-hook-composed", what);
  Check(ccm.tex != bl_luma, "ccm-hook-not-bl", "... in a texture that is not the base layer's luma plane");

  // 3. drawn whole with libplacebo's own reshaping: the hook sees the base layer's luma, before anything is composed
  struct seen resh = {0};
  bool composed3 = false;
  const bool r3 = draw(rr, &image, &target, params, false, &resh, &composed3);
  // the base layer's luma as uploaded (codes in a 16-bit normalized texture, as layer() uploads them)
  uint16_t* bl = plane("bl_y", bw, bh);
  const int hd = (int)ki("hdr.vdr_bit_depth");
  long bl_same = 0;
  for (long i = 0; i < total; ++i)
  {
    const float v = (float)bl[i] / 65535.0f;
    if (resh.data && resh.w == bw && resh.h == bh)
      bl_same += fabsf(resh.data[i] - v) <= 0.5f / 65535.0f;
    // (the composed luma is h / 2^vdr_bit_depth; the base layer's code taken to that depth)
    if (d1 && hd >= bld)
      differ_bl += fabsf(composed[i] * (float)(1 << hd) - (float)(bl[i] << (hd - bld))) > 1.0f;
  }
  snprintf(what, sizeof what, "with libplacebo's reshaping: drawn %d, not composed as CCM 001 (%d), the hook ran %d "
           "times and saw the base layer's luma as uploaded in %ld of %ld texels", r3, composed3, resh.calls, bl_same,
           total);
  Check(r3 && !composed3 && resh.calls == 1 && bl_same == total, "reshaping-hook-bl", what);
  snprintf(what, sizeof what, "the composed luma is not the base layer's (%ld of %ld texels differ): the picture "
           "tells the two apart", differ_bl, total);
  Check(differ_bl > total / 100, "picture-tells", what);

  // everything made is destroyed before the context and the display: an exit with them alive could crash in the
  // driver's teardown (seen twice in six runs, after the verdict)
  free(bl);
  free(composed);
  free(ccm.data);
  free(resh.data);
  pl_tex_destroy(gpu, &ccm.rgba);
  pl_tex_destroy(gpu, &resh.rgba);
  pl_tex_destroy(gpu, &dl);
  pl_tex_destroy(gpu, &dc);
  pl_tex_destroy(gpu, &target_tex);
  for (int i = 0; i < image.num_planes; ++i)
    pl_tex_destroy(gpu, &image.planes[i].texture);
  for (int i = 0; i < el.num_planes; ++i)
    pl_tex_destroy(gpu, &el.planes[i].texture);
  pl_renderer_destroy(&rr);
  pl_opengl_destroy(&gl);
  pl_log_destroy(&log);
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(dpy, pb);
  eglDestroyContext(dpy, ctx);
  eglTerminate(dpy);
  eglReleaseThread();
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
