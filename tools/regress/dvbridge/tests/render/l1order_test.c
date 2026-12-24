// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): a Dolby Vision picture mapped to a display (HDR10,
// Low-Latency, SDR) whose level 1 metadata contradict themselves, a maximum below the average or below the minimum
// (struct dvbridge_level1), on the software OpenGL ES (zink on lavapipe), with the bridge of a tree and the libplacebo
// of the build. The picture is a ramp of grey and one of colour up to 4000 cd/m2, profile 8.1.
// - a level 1 that contradicts itself draws the picture of the same metadata without level 1, byte for byte, its clip
//   trim (level 8) and its minimum not read either: nothing is cut off at a maximum that is not one;
// - one that a level 3 block puts right is taken, and so is one whose three values are the same, or in order: those
//   draw another picture than without level 1;
// - the metadata themselves are not changed;
// - in Low-Latency, metadata that Hades made (dvbridge_render_set_own_metadata()) of a video mastered at 1000 cd/m2: a
//   maximum above that, up to twice it, draws the picture of the maximum of the mastering display, byte for byte
//   (dvbridge_level1_bound()); one further up, or in an RPU of the video, is taken as it is.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: l1order_test
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/mem.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_hdr10plus.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"

#define W 256
#define H 64

static int g_failures;
static void Check(int ok, const char* id, const char* what)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, what);
  if (!ok)
    ++g_failures;
}

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

struct Scene
{
  const char* name;
  int none;                  // no level 1 at all
  unsigned min, max, avg;    // level 1 (codes)
  unsigned l3max;            // a level 3 block with this max offset (its code), 0 for none
  unsigned clip;             // a level 8 block for 1000 cd/m2 with this clip trim, 0 for none
  int peak;                  // the mastering display's (cd/m2), 0 for 4000
  int own;                   // metadata that Hades made
};

// the metadata of the scene: an RPU of profile 8.1, its level 1 replaced by the scene's
static AVDOVIMetadata* Make(const struct Scene* s, size_t* bytes)
{
  AVMasteringDisplayMetadata md;
  memset(&md, 0, sizeof md);
  md.has_luminance = 1;
  md.max_luminance = av_make_q(s->peak ? s->peak : 4000, 1);
  md.min_luminance = av_make_q(5, 1000);
  AVDOVIMetadata* m = dvbridge_profile81_metadata(62, 3079, 1229, NULL, &md, NULL, true, bytes);
  if (!m)
    return NULL;
  int n = 0;
  for (int i = 0; i < m->num_ext_blocks; ++i)
  {
    AVDOVIDmData e = *av_dovi_get_ext(m, i);
    if (e.level == 3 || e.level == 8 || e.level == 10 || e.level == 254 || (e.level == 1 && s->none))
      continue;
    if (e.level == 1)
    {
      e.l1.min_pq = (uint16_t)s->min;
      e.l1.max_pq = (uint16_t)s->max;
      e.l1.avg_pq = (uint16_t)s->avg;
    }
    *av_dovi_get_ext(m, n++) = e;
  }
  if (s->l3max)
  {
    AVDOVIDmData e;
    memset(&e, 0, sizeof e);
    e.level = 3;
    e.l3.min_pq_offset = e.l3.avg_pq_offset = 2048;
    e.l3.max_pq_offset = (uint16_t)s->l3max;
    *av_dovi_get_ext(m, n++) = e;
  }
  if (s->clip)
  {
    AVDOVIDmData e;
    memset(&e, 0, sizeof e);
    e.level = 8;
    e.l8.target_display_index = 48; // 1000 cd/m2, a predefined target
    e.l8.trim_slope = e.l8.trim_offset = e.l8.trim_power = e.l8.trim_chroma_weight = e.l8.trim_saturation_gain = 2048;
    e.l8.ms_weight = e.l8.target_mid_contrast = 2048;
    e.l8.clip_trim = (uint16_t)s->clip;
    *av_dovi_get_ext(m, n++) = e;
    memset(&e, 0, sizeof e);
    e.level = 254; // content mapping v4.0, whose level 8 is read
    e.l254.dm_version_index = 2;
    *av_dovi_get_ext(m, n++) = e;
  }
  m->num_ext_blocks = n;
  return m;
}

static int Read(GLuint texture, float* into)
{
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, into);
  const int ok = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  return ok;
}

enum Output { HDR10, LOW_LATENCY, SDR, OUTPUTS };
static const char* const OUTPUT[OUTPUTS] = {"hdr10", "low-latency", "sdr"};

static int Draw(struct dvbridge_renderer* hdr10, struct dvbridge_renderer* native, pl_gpu gpu, enum Output to,
                const struct pl_frame* frame, const struct Scene* s, float* out)
{
  size_t bytes = 0;
  AVDOVIMetadata* m = Make(s, &bytes);
  AVDOVIMetadata* before = m ? av_malloc(bytes) : NULL;
  if (!before)
    return 0;
  memcpy(before, m, bytes);
  struct dvbridge_hdr10_mapping map;
  if (to == SDR)
  {
    map = dvbridge_sdr_mapping_custom(100.0f, 2.4f, NULL);
    map.curve = DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO;
  }
  else
  {
    memset(&map, 0, sizeof map);
    map.enabled = true;
    map.peak = 1000.0f;
    map.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
    map.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
    dvbridge_hdr10_mapping_set_trims(&map, true, false, false);
  }
  int ok;
  pl_tex tex = NULL;
  if (to == LOW_LATENCY)
  {
    dvbridge_render_set_own_metadata(native, s->own);
    const struct dvbridge_geometry g = {W, H, 0, 0, W, H};
    ok = dvbridge_render_set_low_latency(native, &map) &&
         dvbridge_render_rgb(native, frame, m, bytes, 0.0, NAN, g);
    tex = ok ? dvbridge_render_texture(native) : NULL;
  }
  else
  {
    const struct dvbridge_view v = {0, 0, W, H, 0, 0, W, H};
    ok = dvbridge_render_hdr10_mapping(hdr10, &map) &&
         dvbridge_render_hdr10(hdr10, frame, m, bytes, 0.0, NAN, v, W, H);
    tex = ok ? dvbridge_render_hdr10_texture(hdr10) : NULL;
  }
  const GLuint t = tex ? pl_opengl_unwrap(gpu, tex, NULL, NULL, NULL) : 0;
  ok = t && Read(t, out) && !memcmp(before, m, bytes);
  av_free(before);
  av_free(m);
  return ok;
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  static const struct Scene none = {"none", 1, 0, 0, 0, 0, 0};
  static const struct
  {
    struct Scene s;
    int taken;
  } cases[] = {
      {{"in-order", 0, 62, 2800, 1229, 0, 0}, 1},
      {{"in-order-clip", 0, 62, 2800, 1229, 0, 2600}, 1},
      {{"all-the-same", 0, 2500, 2500, 2500, 0, 0}, 1},
      {{"max-below-avg", 0, 62, 1229, 2800, 0, 0}, 0},
      {{"max-below-avg-clip", 0, 62, 1229, 2800, 0, 2600}, 0},
      {{"max-below-avg-by-one", 0, 0, 2799, 2800, 0, 0}, 0},
      {{"max-below-min", 0, 2500, 1500, 1229, 0, 0}, 0},
      {{"max-zero", 0, 0, 0, 1229, 0, 0}, 0},
      {{"level3-puts-it-right", 0, 62, 1800, 1900, 2448, 0}, 1},
      {{"level3-does-not", 0, 62, 1800, 2800, 2148, 0}, 0},
  };
  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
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
  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                        .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  struct dvbridge_renderer* hdr10 = gl ? dvbridge_renderer_create_hdr10(gl->gpu, log) : NULL;
  struct dvbridge_renderer* native = gl ? dvbridge_renderer_create(gl->gpu, log) : NULL;
  if (!hdr10 || !native)
    return 1;

  // P010, limited: grey in the upper half, a red-blue ramp in the lower one, up to the code of 4000 cd/m2
  static uint16_t y[W * H], c[W * H / 2];
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i)
      y[j * W + i] = (uint16_t)((64 + 791 * i / (W - 1)) << 6);
  for (int j = 0; j < H / 2; ++j)
    for (int i = 0; i < W / 2; ++i)
    {
      const int d = j < H / 4 ? 0 : 100 * i / (W / 2);
      c[j * W + 2 * i] = (uint16_t)((512 - d) << 6);
      c[j * W + 2 * i + 1] = (uint16_t)((512 + d) << 6);
    }
  GLuint tex[2];
  glGenTextures(2, tex);
  for (int i = 0; i < 2; ++i)
  {
    glBindTexture(GL_TEXTURE_2D, tex[i]);
    glTexStorage2D(GL_TEXTURE_2D, 1, i ? 0x822C /* RG16 */ : 0x822A /* R16 */, i ? W / 2 : W, i ? H / 2 : H);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, i ? W / 2 : W, i ? H / 2 : H, i ? GL_RG : GL_RED, GL_UNSIGNED_SHORT,
                    i ? c : y);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  struct dvbridge_gl_plane planes[3] = {{tex[0], W, H}, {tex[1], W / 2, H / 2}, {0, 0, 0}};
  struct dvbridge_gl_frame frame;
  memset(&frame, 0, sizeof frame);
  if (glGetError() != GL_NO_ERROR || !dvbridge_gl_frame_import(&frame, gl->gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_LEFT))
    return 1;

  static float without[W * H * 4], with[W * H * 4];
  for (int to = 0; to < OUTPUTS; ++to)
  {
    if (!Draw(hdr10, native, gl->gpu, (enum Output)to, &frame.frame, &none, without))
    {
      Check(0, OUTPUT[to], "the picture without level 1 drawn");
      continue;
    }
    for (size_t k = 0; k < sizeof cases / sizeof *cases; ++k)
    {
      char id[80], what[200];
      snprintf(id, sizeof id, "%s-%s", OUTPUT[to], cases[k].s.name);
      // (a minimum above the maximum is no Dolby Vision payload: a native output, Low-Latency too, refuses the frame
      // before it maps anything, and the video goes out as HDR10)
      if (to == LOW_LATENCY && cases[k].s.min > cases[k].s.max)
      {
        Check(!Draw(hdr10, native, gl->gpu, (enum Output)to, &frame.frame, &cases[k].s, with), id, "refused");
        dvbridge_renderer_recover(native);
        continue;
      }
      if (!Draw(hdr10, native, gl->gpu, (enum Output)to, &frame.frame, &cases[k].s, with))
      {
        Check(0, id, "the picture drawn, its metadata as they were");
        continue;
      }
      double most = 0;
      for (size_t i = 0; i < W * H * 4; ++i)
        most = fmax(most, fabs((double)with[i] - without[i]));
      const int same = !memcmp(with, without, sizeof with);
      snprintf(what, sizeof what, "%s (at most %.4f of the signal from the picture without level 1)",
               cases[k].taken ? "level 1 is taken" : "as without level 1, byte for byte", most);
      Check(same != cases[k].taken, id, what);
    }
  }
  // metadata that Hades made: the scene kept to the source display (1000 cd/m2: code 3079; up to twice it: code 3388)
  static const struct
  {
    struct Scene a, b;
    int same;
  } own[] = {
      {{"own-over-by-83", 0, 12, 3162, 1500, 0, 0, 1000, 1}, {"", 0, 12, 3079, 1500, 0, 0, 1000, 1}, 1},
      {{"own-over-by-a-stop", 0, 12, 3388, 1500, 0, 0, 1000, 1}, {"", 0, 12, 3079, 1500, 0, 0, 1000, 1}, 1},
      {{"own-average-over-too", 0, 12, 3162, 3120, 0, 0, 1000, 1}, {"", 0, 12, 3079, 3078, 0, 0, 1000, 1}, 1},
      {{"own-over-by-more", 0, 12, 3389, 1500, 0, 0, 1000, 1}, {"", 0, 12, 3389, 1500, 0, 0, 1000, 0}, 1},
      {{"own-under", 0, 12, 2900, 1500, 0, 0, 1000, 1}, {"", 0, 12, 2900, 1500, 0, 0, 1000, 0}, 1},
      {{"rpu-over-by-83", 0, 12, 3162, 1500, 0, 0, 1000, 0}, {"", 0, 12, 3079, 1500, 0, 0, 1000, 0}, 0},
  };
  for (size_t k = 0; k < sizeof own / sizeof *own; ++k)
  {
    if (!Draw(hdr10, native, gl->gpu, LOW_LATENCY, &frame.frame, &own[k].a, with) ||
        !Draw(hdr10, native, gl->gpu, LOW_LATENCY, &frame.frame, &own[k].b, without))
    {
      Check(0, own[k].a.name, "the pictures drawn, their metadata as they were");
      continue;
    }
    double most = 0;
    for (size_t i = 0; i < W * H * 4; ++i)
      most = fmax(most, fabs((double)with[i] - without[i]));
    char what[200];
    snprintf(what, sizeof what, "maximum %u drawn %s with %u (at most %.4f of the signal apart)", own[k].a.max,
             own[k].same ? "byte for byte as" : "otherwise than", own[k].b.max, most);
    Check(!memcmp(with, without, sizeof with) == own[k].same, own[k].a.name, what);
  }
  printf(g_failures ? "FAILED: %d failed\n" : "PASSED: %d failed\n", g_failures);
  return g_failures ? 1 : 0;
}
