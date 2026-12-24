// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the colour mapping of libplacebo
// (pl_shader_color_map_ex()) as the bridge sets it up (dvbridge_display_mapping()), on the software OpenGL ES (zink on
// lavapipe), against the same mapping computed here in double precision: the light of each pixel, its cones, the tone
// curve at that very value (pl_tone_map_sample(): the function itself, not a table of it), the gain of the brightest
// channel, the film response, the table of the gamut mapping read between its eight nearest entries where the display
// does not hold the gamut of the film, and the way back to the signal of the display.
//
// The chart, 512x512 in float: greys through every value of PQ, greys and colours in the first octaves of light, and
// colours spread evenly in PQ, all inside the gamut of the film. For each mapping (HDR10 displays and SDR ones; every
// curve of the bridge; dark, middling and bright scenes) the test prints how far the shader is from
// the double precision, in codes of 12 bits of the output's own signal: the mean, which has a limit for each display
// (with the curve in a table of 256 values, as before libplacebo-9991, the mean is past it), how many values are past
// a tenth of a code, and the furthest, which is of values next to 0, where the matrix cancels the light of the cones. So the furthest that
// has a limit is that of the light of a channel, in 2^-24 (a rounding of single precision) of the brightest channel's.
//
// And a scene that the display holds, in the gamut of the display too, comes out as it went in, to the last bit
// (libplacebo-9992): PQ to light and back is not the same value in single precision.
// Usage: tonelight_test [<the limits times this, 1 by default> [<another chart: a number>]]
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libplacebo/colorspace.h>
#include <libplacebo/dispatch.h>
#include <libplacebo/gpu.h>
#include <libplacebo/opengl.h>
#include <libplacebo/shaders/colorspace.h>
#include <libplacebo/shaders/custom.h>
#include <libplacebo/shaders/sampling.h>
#include <libplacebo/tone_mapping.h>

#include "dvbridge_core.h"
#include "dvbridge_placebo.h"

#define N 512
#define WHITE ((double)PL_COLOR_SDR_WHITE)
#define LIGHT 500.0

static int g_failures, g_checks;
static void Check(int ok, const char* id, const char* what)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, what);
  ++g_checks;
  if (!ok)
    ++g_failures;
}

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  (void)level;
  printf("libplacebo: %s\n", msg);
}

// ------------------------------------------------------------------------------------------------ double precision
static const double M1 = 2610.0 / 16384, M2 = 2523.0 / 32, C1 = 3424.0 / 4096, C2 = 2413.0 / 128, C3 = 2392.0 / 128;

static double PqLight(double e) // 1 = 10000 cd/m2
{
  const double p = pow(fmin(fmax(e, 0), 1), 1 / M2);
  return pow(fmax(p - C1, 0) / (C2 - C3 * p), 1 / M1);
}

static double PqCode(double y)
{
  const double p = pow(fmax(y, 0), M1);
  return pow((C1 + C2 * p) / (1 + C3 * p), M2);
}

static void Mul(const pl_matrix3x3* m, const double in[3], double out[3])
{
  for (int i = 0; i < 3; ++i)
    out[i] = (double)m->m[i][0] * in[0] + (double)m->m[i][1] * in[1] + (double)m->m[i][2] * in[2];
}

struct Mapping
{
  struct pl_color_space source, target;
  struct pl_color_map_params params;
  struct pl_tone_map_params tone;
  pl_matrix3x3 to_film, to_cones, to_display;
  bool film_space, mapped;
  double floor, knee_in, knee_gain, film, exposure;
  struct pl_gamut_table gamut; // (bytes 0: the display holds the gamut of the film)
  uint16_t* table;
};

// the numbers that pl_shader_color_map_ex() takes the mapping with, from the same public functions
static int Prepare(struct Mapping* m, pl_gpu gpu)
{
  struct pl_color_space source = m->source, target = m->target;
  pl_color_space_infer_map(&source, &target);
  const struct pl_raw_primaries* container = pl_raw_primaries_get(source.primaries);
  m->film_space = pl_primaries_valid(&source.hdr.prim) && !pl_raw_primaries_equal(&source.hdr.prim, container);
  const struct pl_raw_primaries* film = m->film_space ? &source.hdr.prim : container;
  m->to_film = pl_get_color_mapping_matrix(container, film, PL_INTENT_RELATIVE_COLORIMETRIC);
  m->to_cones = pl_ipt_rgb2lms(film);
  m->to_display = pl_ipt_lms2rgb(pl_raw_primaries_get(target.primaries));
  struct pl_tone_map_params* t = &m->tone;
  *t = (struct pl_tone_map_params){
      .function = m->params.tone_mapping_function,
      .constants = m->params.tone_constants,
      .input_scaling = PL_HDR_PQ,
      .output_scaling = PL_HDR_PQ,
      .lut_size = m->params.lut_size ? m->params.lut_size : pl_color_map_default_params.lut_size,
      .hdr = source.hdr,
  };
  pl_color_space_nominal_luma_ex(pl_nominal_luma_params(.color = &source, .metadata = m->params.metadata,
                                                        .scaling = PL_HDR_PQ, .out_min = &t->input_min,
                                                        .out_max = &t->input_max, .out_avg = &t->input_avg));
  pl_color_space_nominal_luma_ex(pl_nominal_luma_params(.color = &target, .metadata = PL_HDR_METADATA_HDR10,
                                                        .scaling = PL_HDR_PQ, .out_min = &t->output_min,
                                                        .out_max = &t->output_max));
  pl_tone_map_params_infer(t);
  if (fabsf(t->input_max - t->output_max) < 1e-6f)
    t->output_max = t->input_max;
  if (fabsf(t->input_min - t->output_min) < 1e-6f)
    t->output_min = t->input_min;
  const float black = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, PL_COLOR_HDR_BLACK);
  t->input_min = t->input_min <= black ? 0.0f : t->input_min;
  t->output_min = t->output_min <= black ? 0.0f : t->output_min;
  // (a gain that the caller asks for: the curve maps into the range divided by it, and the result is raised by it)
  m->exposure = 1;
  if (m->params.target_gain > 1)
  {
    m->exposure = m->params.target_gain;
    const float to = pl_hdr_rescale(PL_HDR_PQ, PL_HDR_NITS, t->output_max) / m->params.target_gain;
    t->output_max = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, to);
    t->output_min = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ,
                                   pl_hdr_rescale(PL_HDR_PQ, PL_HDR_NITS, t->output_min) / m->params.target_gain);
  }
  t->input_max = fmaxf(t->input_max, t->output_max);
  m->mapped = m->exposure != 1 || !pl_tone_map_params_noop(t);
  const struct pl_tone_map_constants* c = &t->constants;
  const float range = t->input_max - t->input_min;
  float knee = t->input_avg ? t->input_avg : t->input_min + range * c->knee_default;
  knee = fminf(fmaxf(knee, t->input_min + range * c->knee_minimum), t->input_min + range * c->knee_maximum);
  m->floor = PqLight(t->output_min);
  m->knee_in = PqLight(knee);
  m->knee_gain = fmax(PqLight(pl_tone_map_sample(knee, t)) - m->floor, 1e-9) / fmax(m->knee_in, 1e-9);
  m->film = fmin(fmax(m->params.film_strength, 0), 2);
  if (!pl_color_map_gamut_table(gpu, &m->params, m->source, m->target, &m->gamut))
    return 1;
  if (m->gamut.fmt->type != PL_FMT_UNORM || !(m->table = malloc(m->gamut.bytes)))
    return 0;
  pl_gamut_table_fill(m->table, &m->gamut);
  return 1;
}

// the gamut mapping: the cones to PQ, to IPT, through the table by intensity, chroma and hue, and back to cones
static void Gamut(const struct Mapping* m, double lms[3])
{
  const struct pl_gamut_map_params* p = &m->gamut.params;
  const int n[3] = {p->lut_size_I, p->lut_size_C, p->lut_size_h};
  double pq[3], ipt[3], f[3], to[3] = {0};
  int at[3];
  for (int i = 0; i < 3; ++i)
    pq[i] = PqCode(lms[i]);
  Mul(&pl_ipt_lms2ipt, pq, ipt);
  const double idx[3] = {(ipt[0] - p->min_luma) / (p->max_luma - p->min_luma), 2 * hypot(ipt[1], ipt[2]),
                         0.5 / M_PI * atan2(ipt[2], ipt[1]) + 0.5};
  for (int i = 0; i < 3; ++i)
  {
    const double pos = fmin(fmax(idx[i], 0), 1) * (n[i] - 1);
    at[i] = pos < n[i] - 2 ? (int)pos : n[i] - 2;
    f[i] = pos - at[i];
  }
  for (int k = 0; k < 8; ++k)
  {
    const double w = (k & 1 ? f[0] : 1 - f[0]) * (k & 2 ? f[1] : 1 - f[1]) * (k & 4 ? f[2] : 1 - f[2]);
    const uint16_t* e = m->table + 4 * (((size_t)(at[2] + (k >> 2)) * n[1] + (size_t)(at[1] + (k >> 1 & 1))) * n[0] +
                                        (size_t)(at[0] + (k & 1)));
    for (int c = 0; c < 3; ++c)
      to[c] += w * (e[c] - (c ? 32768 : 0)) / 65535.0;
  }
  Mul(&pl_ipt_ipt2lms, to, pq);
  for (int i = 0; i < 3; ++i)
    lms[i] = PqLight(pq[i]);
}

// the curve at a light, by its function in the scale that it takes, in double precision to it and back
static double Curve(const struct Mapping* m, double light)
{
  if (m->tone.function->scaling == PL_HDR_NITS)
  {
    struct pl_tone_map_params nits = m->tone;
    float* const values[] = {&nits.input_min, &nits.input_max, &nits.input_avg, &nits.output_min, &nits.output_max};
    for (int i = 0; i < 5; ++i)
      *values[i] = pl_hdr_rescale(PL_HDR_PQ, PL_HDR_NITS, *values[i]);
    nits.input_scaling = nits.output_scaling = PL_HDR_NITS;
    return pl_tone_map_sample((float)(fmin(fmax(light, 0), 1) * 10000), &nits) / 10000.0;
  }
  return PqLight(pl_tone_map_sample((float)PqCode(fmin(fmax(light, 0), 1)), &m->tone));
}

// one pixel: PQ in the container of the source to the signal of the display
static void Model(const struct Mapping* m, const float in[4], double out[3])
{
  double rgb[3], lms[3], light[3];
  for (int i = 0; i < 3; ++i)
    light[i] = PqLight(in[i]);
  if (m->film_space)
    Mul(&m->to_film, light, rgb);
  else
    memcpy(rgb, light, sizeof rgb);
  Mul(&m->to_cones, rgb, lms);
  if (m->mapped)
  {
    const double top = fmin(fmax(fmax(rgb[0], fmax(rgb[1], rgb[2])), 0), 1);
    const double gain = fmax(Curve(m, top) - m->floor, 0) / fmax(top, 1e-9);
    double u = top > m->knee_in ? fmin(fmax(1 - gain / m->knee_gain, 0), 1) : 0;
    u *= u;
    const double most = fmax(fmax(lms[0], fmax(lms[1], lms[2])), 1e-9 / 10000 * WHITE);
    double after[3];
    for (int i = 0; i < 3; ++i)
    {
      const double share = fmin(fmax(lms[i] / most, 0), 1), w = m->film * (share + (1 - share) * u);
      const double kept = lms[i] * gain, own = Curve(m, lms[i]) - m->floor;
      after[i] = (m->floor + kept + (own - kept) * w) * m->exposure;
    }
    memcpy(lms, after, sizeof lms);
  }
  if (m->table)
    Gamut(m, lms);
  Mul(&m->to_display, lms, light);
  for (int i = 0; i < 3; ++i)
  {
    const double l = fmax(light[i], 0);
    out[i] = m->target.transfer == PL_COLOR_TRC_PQ ? PqCode(l) : pow(l * 10000 / m->target.hdr.max_luma, 1 / 2.4);
  }
}

// ------------------------------------------------------------------------------------------------ the chart
static uint32_t g_random = 0x4c484144;
static double Random(void)
{
  g_random ^= g_random << 13;
  g_random ^= g_random >> 17;
  g_random ^= g_random << 5;
  return g_random / 4294967296.0;
}

// lines 0 to 63: greys through PQ up to <top>; 64 to 127: greys of 2^-32 to 2^-13 of 10000 cd/m2 (1 cd/m2); 128 to 255:
// colours of that light; to 455: colours even in PQ. In the primaries of the film, written in BT.2020. 456 to 503: greys
// where a cell of the table of the curve starts and where one of the EOTF does, one value of single precision before it
// and one after; 504 to 511: the greys of the 4096 codes of 12 bits
enum { GREY, DARK_GREY, DARK, COLOUR, CURVE_EDGE, EDGE, CODE, SECTIONS };
static const char* const section_names[SECTIONS] = {"greys", "dark greys", "dark colours", "colours", "curve cells",
                                                    "EOTF cells", "12-bit greys"};
static const int section_lines[SECTIONS + 1] = {0, 64, 128, 256, 456, 471, 504, 512};

// where cell <k> of a table that is read by the bits of x + 2^-<octaves> starts, with <cells> to each octave
static double CellStart(int k, int cells, int octaves)
{
  return ldexp(1.0 + (k % cells) / (double)cells, k / cells - octaves) - ldexp(1.0, -octaves);
}

static void Chart(const pl_matrix3x3* film_to_container, bool film_space, double curve_top, float* px)
{
  const double top = curve_top * 1.01, peak = PqLight(curve_top);
  for (int i = 0; i < N * N; ++i, px += 4)
  {
    const int line = i / N;
    double l[3], v[3];
    if (line >= section_lines[CURVE_EDGE])
    {
      const int part = line < section_lines[EDGE] ? CURVE_EDGE : line < section_lines[CODE] ? EDGE : CODE;
      const int k = i - N * section_lines[part];
      px[0] = (float)(part == CODE ? k / 4095.0 : part == EDGE ? CellStart(1 + k / 3, 256, 22)
                                                             : PqCode(peak * CellStart(1 + k / 3, 64, 40)));
      if (part != CODE && k % 3 != 1)
        px[0] = nextafterf(px[0], k % 3 ? 2 : 0);
      px[0] = px[1] = px[2] = px[0] < FLT_MIN ? 0 : fminf(px[0], 1); // (a GPU may flush what is under that)
      px[3] = 1.0f;
      continue;
    }
    if (line < 128)
      l[0] = l[1] = l[2] = line < 64 ? PqLight(top * i / (64.0 * N - 1)) : exp2(-32 + 19 * Random());
    else if (line < 256)
    {
      const double most = exp2(-32 + 19 * Random());
      for (int c = 0; c < 3; ++c)
        l[c] = most * Random();
    }
    else
      for (int c = 0; c < 3; ++c)
        l[c] = PqLight(top * Random());
    if (film_space)
      Mul(film_to_container, l, v);
    else
      memcpy(v, l, sizeof v);
    for (int c = 0; c < 3; ++c)
      px[c] = (float)PqCode(v[c]);
    px[3] = 1.0f;
  }
}

struct Gpu
{
  pl_log log;
  pl_opengl gl;
  pl_dispatch dispatch;
  pl_tex from, to;
};

static int Open(struct Gpu* g)
{
  PFNEGLGETPLATFORMDISPLAYEXTPROC get =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  EGLDisplay display = get ? get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
  EGLint n = 0;
  if (display == EGL_NO_DISPLAY || !eglInitialize(display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 0;
  const EGLint wanted[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  EGLConfig config;
  if (!eglChooseConfig(display, wanted, &config, 1, &n) || !n)
    return 0;
  const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
  EGLSurface surface = eglCreatePbufferSurface(display, config, size);
  if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context))
    return 0;
  g->log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  g->gl = pl_opengl_create(g->log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t(*)(const char*))eglGetProcAddress,
                                                    .egl_display = display, .egl_context = context,
                                                    .allow_software = true));
  if (!g->gl)
    return 0;
  g->dispatch = pl_dispatch_create(g->log, g->gl->gpu);
  pl_fmt fmt = pl_find_fmt(g->gl->gpu, PL_FMT_FLOAT, 4, 32, 32,
                           PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_HOST_READABLE);
  if (!fmt)
    return 0;
  g->from = pl_tex_create(g->gl->gpu, pl_tex_params(.w = N, .h = N, .format = fmt, .sampleable = true,
                                                    .host_writable = true));
  g->to = pl_tex_create(g->gl->gpu, pl_tex_params(.w = N, .h = N, .format = fmt, .renderable = true,
                                                  .host_readable = true));
  return g->from && g->to;
}

// the GPU does the mapping of the chart
static int Draw(const struct Gpu* g, const struct Mapping* m, pl_shader_obj* state, float* px)
{
  if (!pl_tex_upload(g->gl->gpu, pl_tex_transfer_params(.tex = g->from, .ptr = px)))
    return 0;
  // (Mesa's driver over Direct3D 12, which is WSL's and in no image, waits for itself where an upload to a texture
  // still in use has it look for memory: nothing is in use when the table of the next curve goes up)
  pl_gpu_finish(g->gl->gpu);
  pl_shader sh = pl_dispatch_begin(g->dispatch);
  if (!pl_shader_sample_nearest(sh, pl_sample_src(.tex = g->from)))
    return 0;
  pl_shader_color_map_ex(sh, &m->params, pl_color_map_args(.src = m->source, .dst = m->target, .state = state));
  return pl_dispatch_finish(g->dispatch, pl_dispatch_params(.shader = &sh, .target = g->to)) &&
         pl_tex_download(g->gl->gpu, pl_tex_transfer_params(.tex = g->to, .ptr = px));
}

// a picture that nothing maps: how many values are not what went in
static void Kept(const char* id, const float* in, const float* px)
{
  long other = 0;
  double most = 0;
  for (long i = 0; i < 4 * N * N; ++i)
  {
    const float want = fminf(fmaxf(in[i], 0), 1);
    if (i % 4 == 3 || px[i] == want)
      continue;
    ++other;
    most = fmax(most, fabs((double)px[i] - want) * 4095);
  }
  char what[200];
  snprintf(what, sizeof what, "nothing to map: %ld of %d values are not the ones that went in, by %.5f of a 12-bit code "
           "at most", other, 3 * N * N, most);
  Check(other == 0, id, what);
}

static const float P3[8] = {.680f, .320f, .265f, .690f, .150f, .060f, .3127f, .3290f};

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  static const struct
  {
    const char* name;
    float peak; // 0: SDR with its white at 100, -1: at 203
    enum dvbridge_hdr10_curve curve;
    int wide; // the film in DCI-P3 (0: in BT.709, 2: in BT.2020)
    double mean; // the furthest that the mean may be from the double precision, in codes
    float gain;  // (a gain of the target: 0 none)
  } displays[] = {
      {"hdr10-1000-spline", 1000, DVBRIDGE_HDR10_CURVE_SPLINE, 1, 0.0007},
      {"hdr10-600-bt2390", 600, DVBRIDGE_HDR10_CURVE_BT2390, 1, 0.0009},
      {"hdr10-400-st2094", 400, DVBRIDGE_HDR10_CURVE_ST2094_10, 1, 0.0007},
      {"hdr10-150-spline", 150, DVBRIDGE_HDR10_CURVE_SPLINE, 1, 0.0003},
      {"sdr-100-shadows", 0, DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS, 0, 0.0008},
      {"sdr-100-bt2390", 0, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO, 0, 0.0008},
      {"sdr-203-spline", -1, DVBRIDGE_HDR10_CURVE_SPLINE, 0, 0.0018},
      {"gamut-sdr-100-shadows", 0, DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS, 1, 0.0019},
      {"gamut-sdr-203-bt2390", -1, DVBRIDGE_HDR10_CURVE_BT2390, 1, 0.0027},
      {"gamut-hdr10-1000-spline", 1000, DVBRIDGE_HDR10_CURVE_SPLINE, 2, 0.0009},
      {"gain-sdr-100-spline", 0, DVBRIDGE_HDR10_CURVE_SPLINE, 0, 0.0014, 1.3f},
      {"gain-gamut-sdr-100-spline", 0, DVBRIDGE_HDR10_CURVE_SPLINE, 1, 0.0021, 1.3f},
  };
  static const unsigned scenes[][2] = {{2900, 300}, {3200, 1100}, {3696, 1900}, {4095, 1500}};
  static const int size[3] = {48, 32, 256};
  const double scale = argc > 1 ? atof(argv[1]) : 1;
  g_random ^= argc > 2 ? (uint32_t)atoi(argv[2]) * 0x9e3779b9u : 0u;
  struct Gpu g = {0};
  if (!Open(&g))
  {
    printf("FAILED: no software OpenGL ES\n");
    return 1;
  }
  float* in = malloc(N * N * 4 * sizeof *in);
  float* px = malloc(N * N * 4 * sizeof *px);
  pl_shader_obj state = NULL;
  int cases = 0, kept = 0;
  for (size_t d = 0; d < sizeof displays / sizeof *displays; ++d)
    for (size_t s = 0; s < sizeof scenes / sizeof *scenes; ++s)
    {
      struct dvbridge_hdr10_mapping map;
      const bool sdr = displays[d].peak <= 0;
      static const float r709[8] = {.640f, .330f, .300f, .600f, .150f, .060f, .3127f, .3290f};
      static const float r2020[8] = {.708f, .292f, .170f, .797f, .131f, .046f, .3127f, .3290f};
      const float* film = displays[d].wide == 2 ? r2020 : displays[d].wide ? P3 : r709;
      if (sdr)
        map = dvbridge_sdr_mapping_custom(displays[d].peak < 0 ? 203.0f : 100.0f, 2.4f, NULL);
      else
      {
        memset(&map, 0, sizeof map);
        map.enabled = true;
        map.target = DVBRIDGE_HDR10_TARGET_HDR10;
        map.peak = displays[d].peak;
        map.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
      }
      map.curve = displays[d].curve;
      map.source_known = true;
      memcpy(map.source_xy, film, sizeof map.source_xy);
      struct Mapping m = {.source = {.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ}};
      m.source.hdr.max_pq_y = scenes[s][0] / 4095.0f;
      m.source.hdr.avg_pq_y = scenes[s][1] / 4095.0f;
      struct dvbridge_level1 level1;
      memset(&level1, 0, sizeof level1);
      level1.max = m.source.hdr.max_pq_y;
      level1.avg = m.source.hdr.avg_pq_y;
      dvbridge_display_mapping(&map, size, &m.source, &m.target, &m.params, &level1);
      m.params.target_gain = displays[d].gain;
      if (!Prepare(&m, g.gl->gpu))
        Check(0, displays[d].name, "the table of its gamut mapping");
      const pl_matrix3x3 back = pl_get_color_mapping_matrix(&m.source.hdr.prim, pl_raw_primaries_get(PL_COLOR_PRIM_BT_2020),
                                                            PL_INTENT_RELATIVE_COLORIMETRIC);
      Chart(&back, m.film_space, m.tone.input_max, in);
      memcpy(px, in, N * N * 4 * sizeof *px);
      char id[80], what[400];
      snprintf(id, sizeof id, "%s-%u-%u", displays[d].name, scenes[s][0], scenes[s][1]);
      if (!Draw(&g, &m, &state, px))
      {
        Check(0, displays[d].name, "not drawn");
        free(m.table);
        continue;
      }
      if (!m.mapped && !m.table)
      {
        Kept(id, in, px);
        ++kept;
        continue;
      }
      double worst = 0, sum = 0, dark = 0, light = 0;
      long at = 0, far = 0;
      struct Section
      {
        double sum, square, most, tint, back, step, past, past1, past5;
      } parts[SECTIONS] = {0};
      double before[2] = {0};
      for (long i = 0, part = 0; i < N * N; ++i)
      {
        double want[3], e[3];
        while (i / N >= section_lines[part + 1])
          ++part;
        struct Section* p = parts + part;
        Model(&m, in + 4 * i, want);
        for (int c = 0; c < 3; ++c)
        {
          e[c] = (px[4 * i + c] - want[c]) * 4095;
          const double a = fabs(e[c]);
          sum += a;
          far += a > 0.1;
          p->sum += a;
          p->square += a * a;
          p->most = fmax(p->most, a);
          p->past += a > 0.02;
          p->past1 += a > 0.1;
          p->past5 += a > 0.5;
          if (!(a <= worst))
          {
            worst = a;
            at = i;
          }
          if (part == DARK_GREY)
            dark = fmax(dark, a);
        }
        if (part == COLOUR)
        {
          double a[3], b[3];
          for (int c = 0; c < 3; ++c)
          {
            a[c] = m.target.transfer == PL_COLOR_TRC_PQ ? PqLight(want[c]) : pow(want[c], 2.4);
            b[c] = m.target.transfer == PL_COLOR_TRC_PQ ? PqLight(px[4 * i + c]) : pow(fmax(px[4 * i + c], 0), 2.4);
          }
          const double most = fmax(a[0], fmax(a[1], a[2]));
          for (int c = 0; c < 3 && most > 1e-4; ++c)
            light = fmax(light, fabs(b[c] - a[c]) / most * 0x1p24);
        }
        // a grey: the colour that the model does not have; and up a ramp, how far a value is under the one before
        // it, and how much more or less than the model it goes up
        if (part != DARK && part != COLOUR)
          p->tint = fmax(p->tint, fmax(fabs(e[0] - e[1]), fabs(e[2] - e[1])));
        if ((part == GREY || part == CODE) && i > N * section_lines[part])
        {
          p->back = fmax(p->back, (before[0] - px[4 * i + 1]) * 4095);
          p->step = fmax(p->step, fabs(e[1] - before[1]));
        }
        before[0] = px[4 * i + 1];
        before[1] = e[1];
      }
      sum /= 3.0 * N * N;
      for (int k = 0; k < SECTIONS; ++k)
      {
        const double n = 3.0 * N * (section_lines[k + 1] - section_lines[k]);
        printf("  %s, %s: mean %.6f rms %.6f most %.5f past %.6f past1 %.7f past5 %.7f", id, section_names[k], parts[k].sum / n,
               sqrt(parts[k].square / n), parts[k].most, parts[k].past / n, parts[k].past1 / n, parts[k].past5 / n);
        if (k != DARK && k != COLOUR)
          printf(" tint %.5f", parts[k].tint);
        if (k == GREY || k == CODE)
          printf(" down %.5f step %.5f", parts[k].back, parts[k].step);
        printf("\n");
      }
      free(m.table);
      snprintf(what, sizeof what, "%.5f of a 12-bit code from the double precision in the mean (limit %.4f); past 0.1: "
               "%ld of %d; the furthest %.4f (line %ld), of the greys below 1 cd/m2 %.4f", sum, displays[d].mean * scale,
               far, 3 * N * N, worst, at / N, dark);
      Check(sum <= displays[d].mean * scale, id, what);
      snprintf(what, sizeof what, "the light of a channel of a colour within %.0f roundings of the brightest one's (limit "
               "%.0f)", light, LIGHT * scale);
      Check(light <= LIGHT * scale, id, what);
      ++cases;
    }
  printf("cases: %d mappings of %d pixels\n", cases, N * N);
  Check(cases >= 20, "cases", "the mappings that map");
  Check(kept >= 1, "cases", "a scene that the display holds");
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures != 0;
}

