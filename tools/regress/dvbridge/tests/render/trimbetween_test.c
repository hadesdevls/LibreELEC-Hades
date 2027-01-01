// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the trim that the bridge makes for a display that
// the Dolby Vision metadata have none for (dvbridge_trim_between() of dvbridge_placebo.c; dvbridge_trims.h, "between
// two targets", says why).
// 1. Which blocks and how much of each, against the rule worked out here from the targets of each case: the nearest
// one under the display's peak and the nearest over it, in 12-bit PQ; the source's peak as a neutral block where none
// is over it; the nearest over it whole where none is under it; a block at the source's peak before the neutral one;
// from a source dimmer than the display, a block at the source's peak whole. Level 2, or level 8 in metadata of
// content mapping v4.0, never one with the other, read over the display's own range. Nothing, and what was there left
// as it was, for the cases that were not measured, and where a block is for the display.
// 2. Drawn, as HDR10 mapped to a display of 800 cd/m2 and in Low-Latency: metadata with a block for 600 and one for
// 1000 cd/m2 give, byte for byte, the picture of metadata with one block for 800 that has the blended codes; with the
// setting off, and with none of them, that of metadata without trims.
// Prints "ok:"/"FAIL:" lines ("<id>: ...", so that a mutant is caught by the check it breaks) and "PASSED|FAILED".
// Usage: trimbetween_test <profile8.meta>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"

#define W 640
#define H 360
#define N ((size_t)W * H)

static int g_failures;
static void Check(int ok, const char* id, const char* what)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, what);
  if (!ok)
    ++g_failures;
}

// ---------------------------------------------------------------- 1
// a block: its level (2 or 8), its target (level 2: the 12-bit code; level 8: its index), its five codes, and the
// target of a level 10 block of that index, where it has one
struct block
{
  int level;
  unsigned target, code[5], l10;
};
// PQ codes of 12 bits: 100, 600, 800, 1000, 1202, 2000 and 4000 cd/m2
enum { N100 = 2081, N600 = 2851, N800 = 2979, N1000 = 3079, N1202 = 3161, N2000 = 3388, N4000 = 3696 };
struct the_case
{
  const char* id;
  float peak;
  unsigned want, source;
  int cm40;
  struct block b[5];
  // what it must be made of: how many blocks, which (in the order of b), and the share of each as a fraction of codes
  unsigned n;
  int which[2];
  int share[2][2];
};

static AVDOVIMetadata* Make(const struct block* b, int cm40, unsigned source, size_t* size)
{
  AVDOVIMetadata* m = av_dovi_metadata_alloc(size);
  if (!m)
    return NULL;
  av_dovi_get_color(m)->source_min_pq = 7;
  av_dovi_get_color(m)->source_max_pq = (uint16_t)source;
  int n = 0;
  AVDOVIDmData* e = av_dovi_get_ext(m, n++);
  e->level = 1;
  e->l1.max_pq = (uint16_t)source;
  e->l1.avg_pq = 1200;
  for (int i = 0; i < 5 && b[i].level; ++i)
  {
    e = av_dovi_get_ext(m, n++);
    e->level = (uint8_t)b[i].level;
    const unsigned* c = b[i].code;
    if (b[i].level == 2)
      e->l2 = (AVDOVIDmLevel2){.target_max_pq = (uint16_t)b[i].target, .trim_slope = (uint16_t)c[0],
                               .trim_offset = (uint16_t)c[1], .trim_power = (uint16_t)c[2],
                               .trim_chroma_weight = (uint16_t)c[3], .trim_saturation_gain = (uint16_t)c[4],
                               .ms_weight = 2048};
    else
    {
      e->l8.target_display_index = (uint8_t)b[i].target;
      e->l8.trim_slope = (uint16_t)c[0];
      e->l8.trim_offset = (uint16_t)c[1];
      e->l8.trim_power = (uint16_t)c[2];
      e->l8.trim_chroma_weight = (uint16_t)c[3];
      e->l8.trim_saturation_gain = (uint16_t)c[4];
      e->l8.ms_weight = 2048;
    }
    if (b[i].l10)
    {
      e = av_dovi_get_ext(m, n++);
      e->level = 10;
      e->l10.target_display_index = (uint8_t)b[i].target;
      e->l10.target_max_pq = (uint16_t)b[i].l10;
    }
  }
  if (cm40)
  {
    e = av_dovi_get_ext(m, n++);
    e->level = 254;
    e->l254.dm_version_index = 2;
  }
  m->num_ext_blocks = n;
  return m;
}

#define C1 {2114, 1984, 2140, 2046, 2290}
#define C2 {2060, 2100, 1900, 2300, 1800}
#define C3 {2001, 2097, 2083, 2028, 2036}
static const struct the_case CASES[] = {
    // either side of the display
    {"both", 800, N800, N4000, 0, {{2, N600, C1, 0}, {2, N1000, C2, 0}}, 2, {0, 1},
     {{N1000 - N800, N1000 - N600}, {N800 - N600, N1000 - N600}}},
    {"both-l8", 800, N800, N4000, 1, {{8, 27, C1, 0}, {8, 48, C2, 0}}, 2, {0, 1},
     {{N1000 - N800, N1000 - N600}, {N800 - N600, N1000 - N600}}},
    // of several, the nearest of each side, in any order
    {"three", 1202, N1202, N4000, 0, {{2, N100, C3, 0}, {2, N1000, C1, 0}, {2, N2000, C2, 0}}, 2, {1, 2},
     {{N2000 - N1202, N2000 - N1000}, {N1202 - N1000, N2000 - N1000}}},
    {"three-turned", 1202, N1202, N4000, 0, {{2, N2000, C2, 0}, {2, N1000, C1, 0}, {2, N100, C3, 0}}, 2, {1, 0},
     {{N2000 - N1202, N2000 - N1000}, {N1202 - N1000, N2000 - N1000}}},
    // none over it: toward the source's peak, neutral
    {"below", 1000, N1000, N4000, 0, {{2, N600, C1, 0}}, 1, {0}, {{N4000 - N1000, N4000 - N600}}},
    {"below-sdr", 1202, N1202, N4000, 0, {{2, N100, C1, 0}}, 1, {0}, {{N4000 - N1202, N4000 - N100}}},
    // none under it: whole
    {"above", 400, 2672, N4000, 0, {{2, N1000, C2, 0}, {2, N600, C1, 0}}, 1, {1}, {{1, 1}}},
    // a target that a level 10 block gives
    {"l8-l10", 1000, N1000, N4000, 1, {{8, 200, C1, N600}}, 1, {0}, {{N4000 - N1000, N4000 - N600}}},
    // a block at the source's peak goes before the neutral one, and from a source dimmer than the display it is whole
    {"at-source", 800, N800, N1000, 0, {{2, N600, C1, 0}, {2, N1000, C2, 0}}, 2, {0, 1},
     {{N1000 - N800, N1000 - N600}, {N800 - N600, N1000 - N600}}},
    {"over-source", 1202, N1202, N1000, 0, {{2, N600, C1, 0}, {2, N1000, C2, 0}}, 1, {1}, {{1, 1}}},
    // of two for one same target, the first
    {"first-of-two", 1000, N1000, N4000, 0, {{2, N600, C1, 0}, {2, N600, C2, 0}}, 1, {0},
     {{N4000 - N1000, N4000 - N600}}},
    // content mapping v4.0: level 8 alone, though level 2 has one nearer
    {"cm40-l2-too", 1000, N1000, N4000, 1, {{2, N600, C2, 0}, {8, 1, C1, 0}}, 1, {1},
     {{N4000 - N1000, N4000 - N100}}},
    // nothing
    {"cm40-only-l2", 1000, N1000, N4000, 1, {{2, N600, C2, 0}}, 0, {0}, {{0}}},
    {"source-dimmer", 1202, N1202, N1000, 0, {{2, N100, C1, 0}, {2, N600, C2, 0}}, 0, {0}, {{0}}},
    {"above-over-source", 800, N800, N1000, 0, {{2, N600, C1, 0}, {2, N2000, C2, 0}}, 0, {0}, {{0}}},
    {"unknown-target", 1000, N1000, N4000, 1, {{8, 27, C1, 0}, {8, 200, C2, 0}}, 0, {0}, {{0}}},
    {"a-code-apart", 1000, N1000, N4000, 0, {{2, N600, C1, 0}, {2, N600 + 1, C2, 0}}, 0, {0}, {{0}}},
    {"no-blocks", 1000, N1000, N4000, 0, {{0}}, 0, {0}, {{0}}},
    {"a-code-too-big", 1000, N1000, N4000, 0, {{2, N600, {5000, 2048, 2048, 2048, 2048}, 0}}, 0, {0}, {{0}}},
};

static void Rule(void)
{
  for (size_t k = 0; k < sizeof(CASES) / sizeof(*CASES); ++k)
  {
    const struct the_case* c = &CASES[k];
    size_t size = 0;
    AVDOVIMetadata* m = Make(c->b, c->cm40, c->source, &size);
    struct dvbridge_trim t, was;
    memset(&t, 0xA5, sizeof t);
    const bool read = m && dvbridge_trim_select(m, size, c->peak, &t) && !t.found;
    was = t;
    const bool made = dvbridge_trim_between(m, size, c->peak, &t);
    char what[320];
    if (!c->n)
    {
      snprintf(what, sizeof what, "%.0f cd/m2: none made, and what was found left as it was", c->peak);
      Check(read && !made && !memcmp(&t, &was, sizeof t), c->id, what);
      av_free(m);
      continue;
    }
    unsigned want[5];
    int same = 1, shares = 1;
    for (int i = 0; i < 5; ++i)
    {
      double sum = 0;
      for (unsigned j = 0; j < c->n; ++j)
        sum += ((double)c->b[c->which[j]].code[i] - 2048.0) * c->share[j][0] / c->share[j][1];
      want[i] = (unsigned)floor(2048.5 + sum);
      same &= t.code[i] == want[i];
    }
    for (unsigned j = 0; j < c->n; ++j)
    {
      const struct block* b = &c->b[c->which[j]];
      const unsigned target = b->l10 ? b->l10 : b->level == 2 ? b->target : b->target == 1 ? N100 : b->target == 27 ? N600 : N1000;
      shares &= t.between_pq[j] == target && fabs(t.between_share[j] - (double)c->share[j][0] / c->share[j][1]) < 1e-6;
    }
    const unsigned level = c->cm40 ? 8 : 2;
    const double hi = level == 8 ? c->want / 4095.0 : 1.0;
    snprintf(what, sizeof what,
             "%.0f cd/m2: level %u (%u), %u blocks (%u), shares %.4f %.4f of %u %u (%s), codes %u %u %u %u %u (%u %u %u "
             "%u %u), for %u over %.4f (%u over %.4f), %u listed",
             c->peak, t.level, level, t.between, c->n, t.between_share[0], t.between_share[1], t.between_pq[0],
             t.between_pq[1], shares ? "as the rule" : "not the rule's", t.code[0], t.code[1], t.code[2], t.code[3],
             t.code[4], want[0], want[1], want[2], want[3], want[4], t.target_pq, (double)t.range_hi, c->want, hi,
             t.blocks);
    Check(read && made && t.found && t.active && t.level == level && t.between == c->n && shares && same &&
              t.target_pq == c->want && fabs(t.range_hi - hi) < 1e-6 && t.range_lo == 0.0f && t.blocks == was.blocks,
          c->id, what);
    av_free(m);
  }
  // a block for the display is found: nothing is made over it
  static const struct block own[5] = {{2, N600, C1, 0}, {2, N1000, C2, 0}};
  size_t size = 0;
  AVDOVIMetadata* m = Make(own, 0, N4000, &size);
  struct dvbridge_trim t, was;
  memset(&t, 0, sizeof t);
  const bool found = dvbridge_trim_select(m, size, 1000.0f, &t) && t.found && t.code[0] == 2060 && !t.between;
  was = t;
  Check(found && !dvbridge_trim_between(m, size, 1000.0f, &t) && !memcmp(&t, &was, sizeof t), "own",
        "a block for the display is taken as it is, and nothing is made over it");
  av_free(m);
}

// ---------------------------------------------------------------- 2
static pl_gpu g_gpu;
static pl_log g_log;
static struct dvbridge_gl_frame g_frame;
static const struct dvbridge_view VIEW = {0, 0, (float)W, (float)H, 0, 0, W, H};

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

// (Low-Latency draws into the 3840x2160 of the output, with the picture at its top left)
static int Read(pl_tex t, void* into, int floats)
{
  const GLuint gt = t ? pl_opengl_unwrap(g_gpu, t, NULL, NULL, NULL) : 0;
  if (!gt || t->params.w != (floats ? 3840 : W) || t->params.h != (floats ? 2160 : H))
    return 0;
  while (glGetError() != GL_NO_ERROR)
    ;
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gt, 0);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, 0, W, H, GL_RGBA, floats ? GL_FLOAT : GL_UNSIGNED_INT_2_10_10_10_REV, into);
  const int read = glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  return read;
}

static void* g_base; // the metadata of a picture of profile 8.1, as they came
static size_t g_bytes;

// those metadata with only level 1 and these trims
static void* With(const struct block* b)
{
  uint8_t* p = aligned_alloc(64, (g_bytes + 63) / 64 * 64);
  memcpy(p, g_base, g_bytes);
  AVDOVIMetadata* m = (AVDOVIMetadata*)p;
  av_dovi_get_color(m)->source_max_pq = N4000;
  const AVDOVIDmData* old = av_dovi_find_level(m, 1);
  AVDOVIDmData one = {0};
  if (old)
    one = *old;
  one.level = 1;
  one.l1.min_pq = 0;
  one.l1.max_pq = N4000;
  one.l1.avg_pq = 1400;
  int n = 0;
  *av_dovi_get_ext(m, n++) = one;
  for (int i = 0; i < 5 && b[i].level; ++i)
  {
    AVDOVIDmData* e = av_dovi_get_ext(m, n++);
    memset(e, 0, sizeof *e);
    e->level = 2;
    e->l2.target_max_pq = (uint16_t)b[i].target;
    e->l2.trim_slope = (uint16_t)b[i].code[0];
    e->l2.trim_offset = (uint16_t)b[i].code[1];
    e->l2.trim_power = (uint16_t)b[i].code[2];
    e->l2.trim_chroma_weight = (uint16_t)b[i].code[3];
    e->l2.trim_saturation_gain = (uint16_t)b[i].code[4];
    e->l2.ms_weight = 2048;
  }
  m->num_ext_blocks = n;
  return p;
}

// the picture of a renderer of its own, as HDR10 or in Low-Latency; and what it says of the trim
static int Drawn(const struct block* b, bool between, bool ll, void* into, struct dvbridge_render_notes* notes)
{
  struct dvbridge_hdr10_mapping m = {0};
  m.enabled = true;
  m.peak = 800.0f;
  m.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
  m.curve = DVBRIDGE_HDR10_CURVE_SPLINE;
  dvbridge_hdr10_mapping_set_trims(&m, true, false, true);
  m.trims_between = between;
  void* meta = With(b);
  int ok;
  struct dvbridge_renderer* r;
  if (ll)
  {
    const struct dvbridge_geometry g = {W, H, 0, 0, W, H};
    r = dvbridge_renderer_create(g_gpu, g_log);
    ok = r && dvbridge_render_set_low_latency(r, &m) &&
         dvbridge_render_rgb(r, &g_frame.frame, meta, g_bytes, 0.0, NAN, g) && Read(dvbridge_render_texture(r), into, 1);
  }
  else
  {
    r = dvbridge_renderer_create_hdr10(g_gpu, g_log);
    ok = r && dvbridge_render_hdr10_store(r, 1023, false) && dvbridge_render_hdr10_mapping(r, &m) &&
         dvbridge_render_hdr10(r, &g_frame.frame, meta, g_bytes, 0.0, NAN, VIEW, W, H) &&
         Read(dvbridge_render_hdr10_texture(r), into, 0);
  }
  if (r && notes)
    dvbridge_render_take_notes(r, notes);
  dvbridge_renderer_destroy(r);
  free(meta);
  return ok;
}

static long Differ(const uint8_t* a, const uint8_t* b, size_t each)
{
  long n = 0;
  for (size_t i = 0; i < N; ++i)
    n += memcmp(a + i * each, b + i * each, each) != 0;
  return n;
}

static void Pictures(bool ll)
{
  static const struct block sides[5] = {{2, N600, C1, 0}, {2, N1000, C2, 0}}, none[5] = {{0}};
  // the blend for 800 cd/m2, by hand: (3079 - 2979) / 228 and (2979 - 2851) / 228 of the distances to 2048
  struct block own[5] = {{2, N800, {0}, 0}};
  for (int i = 0; i < 5; ++i)
    own[0].code[i] = (unsigned)floor(2048.5 + ((int)sides[0].code[i] - 2048) * 100.0 / 228.0 +
                                     ((int)sides[1].code[i] - 2048) * 128.0 / 228.0);
  const size_t each = ll ? 16 : 4;
  uint8_t *a = malloc(N * each), *b = malloc(N * each), *c = malloc(N * each), *d = malloc(N * each);
  struct dvbridge_render_notes made = {0}, off = {0};
  char what[240];
  const char* how = ll ? "Low-Latency" : "HDR10 for the display";
  const int ok = Drawn(sides, true, ll, a, &made) && Drawn(own, true, ll, b, NULL) && Drawn(none, true, ll, c, NULL) &&
                 Drawn(sides, false, ll, d, &off);
  Check(ok && Differ(b, c, each) > (long)N / 4, ll ? "ll-shows" : "drawn-shows",
        "the trim changes this picture (else what follows would prove nothing)");
  snprintf(what, sizeof what, "%s, 800 cd/m2 between blocks for 600 and 1000: the picture of a block for 800 with "
           "the blended codes (%ld pixels apart), and said (%d, from %u)", how, ok ? Differ(a, b, each) : -1L,
           made.trim_used, made.trim.between);
  Check(ok && !Differ(a, b, each) && made.trim_used && made.trim.between == 2, ll ? "ll-between" : "drawn-between", what);
  snprintf(what, sizeof what, "%s, the setting off: the picture without trims (%ld pixels apart), and that it has none "
           "is said (%d)", how, ok ? Differ(d, c, each) : -1L, off.trim_none);
  Check(ok && !Differ(d, c, each) && off.trim_none && !off.trim_used, ll ? "ll-off" : "drawn-off", what);
  free(a);
  free(b);
  free(c);
  free(d);
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc != 2)
    return 2;
  FILE* f = fopen(argv[1], "rb");
  if (!f)
    return 2;
  fseek(f, 0, SEEK_END);
  g_bytes = (size_t)ftell(f);
  fseek(f, 0, SEEK_SET);
  g_base = aligned_alloc(64, (g_bytes + 63) / 64 * 64);
  if (fread(g_base, 1, g_bytes, f) != g_bytes)
    return 2;
  fclose(f);
  Rule();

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
  g_log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(g_log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                         .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;
  g_gpu = gl->gpu;
  // the picture, P010: every code of the luma along each row, and colours that change from sample to sample
  uint16_t *y = malloc(N * 2), *uv = malloc(N);
  for (int r = 0; r < H; ++r)
    for (int x = 0; x < W; ++x)
      y[(size_t)r * W + x] = (uint16_t)((64 + (x * 876 / W + r) % 877) << 6);
  for (int r = 0; r < H / 2; ++r)
    for (int x = 0; x < W / 2; ++x)
    {
      const int far = r < H / 4 ? 0 : 60;
      uv[((size_t)r * (W / 2) + x) * 2] = (uint16_t)((512 + (x * 7 + r * 3) % (2 * far + 1) - far) << 6);
      uv[((size_t)r * (W / 2) + x) * 2 + 1] = (uint16_t)((512 + (x * 3 + r * 11) % (2 * far + 1) - far) << 6);
    }
  GLuint tex[2];
  glGenTextures(2, tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  for (int i = 0; i < 2; ++i)
  {
    glBindTexture(GL_TEXTURE_2D, tex[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, i ? 0x822C /* RG16 */ : 0x822A /* R16 */, i ? W / 2 : W, i ? H / 2 : H, 0,
                 i ? GL_RG : GL_RED, GL_UNSIGNED_SHORT, i ? uv : y);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
  free(y);
  free(uv);
  const struct dvbridge_gl_plane planes[3] = {{tex[0], W, H}, {tex[1], W / 2, H / 2}, {0, 0, 0}};
  Check(glGetError() == GL_NO_ERROR &&
            dvbridge_gl_frame_import(&g_frame, g_gpu, DVBRIDGE_P010, W, H, planes, AVCHROMA_LOC_TOPLEFT),
        "picture", "imported (P010)");
  Pictures(false);
  Pictures(true);
  dvbridge_gl_frame_release(&g_frame);
  glDeleteTextures(2, tex);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
