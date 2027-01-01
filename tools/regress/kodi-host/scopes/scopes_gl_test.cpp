// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// scopes_gl_test.cpp: the GPU side of the video analyser (xbmc/cores/VideoPlayer/VideoRenderers/HadesScopesGL.cpp
// of the Kodi tree) with Mesa's software GPU (EGL surfaceless, OpenGL ES 3.1 compute), held to the reference of
// HadesScopes.h (Accumulate()): a picture of 10 bits in a window's framebuffer (rows from the bottom) copied at its
// own size, the same picture in a framebuffer of 16 bits whose first row is the top (native Dolby Vision's capture),
// a 4K picture sampled to 2048 x 1152 (every sample a pixel of it), and the input from the planes of Y'CbCr (P010,
// and three 8-bit planes); (2.0) a picture of RGB that the bridge draws aside (10-bit codes, its first row the top,
// a part of it shown) as the input of a frame, and another as its comparison, each into its own counters, timed from
// before it is drawn; Kodi's own planes of 8 bits, which keep Cr in the alpha of their texture (three planes with V in
// GL_ALPHA, NV12 with CbCr in GL_LUMINANCE_ALPHA); nothing exists before Init() and after Release(), the picture read
// is left as it was, the state of GL is put back, and no more than three passes are in flight; (3.0) the picture small
// and in SDR, and that of the comparison, held to SmallPixel() of HadesScopesNumbers.h, and only where it is asked for;
// (3.1) the time of the start of a pass let go to the GPU before the work that it is of, as a driver may count in a queue
// of its own (that of Intel does): the calls themselves, in their order.
// Prints a line per failed check and PASSED or FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/HadesScopesBars.h"
#include "cores/VideoPlayer/VideoRenderers/HadesScopesDraw.h"
#include "cores/VideoPlayer/VideoRenderers/HadesScopesGL.h"
#include "cores/VideoPlayer/VideoRenderers/HadesScopesNumbers.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <dlfcn.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

#ifndef GL_R16_EXT
#define GL_R16_EXT 0x822A
#define GL_RG16_EXT 0x822C
#define GL_RGBA16_EXT 0x805B
#endif

using namespace HADES_SCOPES;

static int failed = 0;
static void expect(bool ok, const char* what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what);
    ++failed;
  }
}

// What the engine asks of GL, in its order: T a time, F what was asked let go to the GPU, D work that counts. The calls of
// the program come here first, and go on to the library
static std::string asked;
static void (*realCounter)(GLuint, GLenum) = nullptr;
static void Counter(GLuint id, GLenum target)
{
  asked += 'T';
  realCounter(id, target);
}
extern "C" void GL_APIENTRY glFlush()
{
  static const auto real = reinterpret_cast<void (*)()>(dlsym(RTLD_NEXT, "glFlush"));
  asked += 'F';
  real();
}
extern "C" void GL_APIENTRY glDispatchCompute(GLuint x, GLuint y, GLuint z)
{
  static const auto real = reinterpret_cast<void (*)(GLuint, GLuint, GLuint)>(dlsym(RTLD_NEXT, "glDispatchCompute"));
  asked += 'D';
  real(x, y, z);
}
using Address = decltype(eglGetProcAddress(""));
extern "C" Address EGLAPIENTRY eglGetProcAddress(const char* name)
{
  static const auto real = reinterpret_cast<Address (*)(const char*)>(dlsym(RTLD_NEXT, "eglGetProcAddress"));
  const Address it = real(name);
  if (!it || std::strcmp(name, "glQueryCounterEXT") != 0)
    return it;
  realCounter = reinterpret_cast<decltype(realCounter)>(it);
  return reinterpret_cast<Address>(&Counter);
}

using Picture = std::function<std::array<int, 3>(int x, int y)>; // codes at (x, y), y from the top

// the counters of the reference for a grid of samples
static std::vector<uint32_t> Reference(const Params& p, const std::function<std::array<int, 3>(int, int)>& sample)
{
  std::vector<uint32_t> acc(WORDS, 0);
  for (int y = 0; y < p.height; ++y)
    for (int x = 0; x < p.width; ++x)
    {
      const auto c = sample(x, y);
      AccumulateSample(acc.data(), p, x, y, c[0], c[1], c[2]);
    }
  return acc;
}

// the words that differ in [from, to), and the samples moved there (the sum of the differences / 2)
static uint64_t Moved(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b, uint32_t from, uint32_t to)
{
  uint64_t d = 0;
  for (uint32_t i = from; i < to; ++i)
    d += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
  return d / 2;
}

// the GPU's counters against the reference's: exact but for the luminance and the chart, where a sum of products
// may round otherwise on the GPU (moved: at most one sample in 2000)
static void Compare(const std::vector<uint32_t>& gpu, const std::vector<uint32_t>& ref, const char* what)
{
  char line[256];
  const uint32_t total = ref[W_TOTAL];
  const auto same = [&](uint32_t from, uint32_t to) { return Moved(gpu, ref, from, to) == 0; };
  std::snprintf(line, sizeof(line), "%s: the samples, the greatest and least codes", what);
  expect(gpu[W_TOTAL] == total && gpu[W_MAX_CODE] == ref[W_MAX_CODE] && gpu[W_MIN_CODE_INV] == ref[W_MIN_CODE_INV] &&
             gpu[W_HIGH_TOTAL] == ref[W_HIGH_TOTAL] && gpu[W_LOW_TOTAL] == ref[W_LOW_TOTAL],
         line);
  std::snprintf(line, sizeof(line), "%s: the histogram of the brightest channel", what);
  expect(same(OFF_HIST_MAX, OFF_HIST_MAX + CODES), line);
  std::snprintf(line, sizeof(line), "%s: the waveforms of R, G and B", what);
  expect(same(OFF_WAVE + WAVE_COLUMNS * WAVE_LEVELS / 2, OFF_CIE), line);
  std::snprintf(line, sizeof(line), "%s: the clip marks", what);
  expect(same(OFF_CLIP_HIGH, OFF_SPAN), line);
  // (the luminance: a code more or less where it rounds otherwise)
  bool spans = true;
  for (int row = 0; row < DETAIL_ROWS; ++row)
    for (int column = 0; column < DETAIL_COLUMNS; ++column)
    {
      const auto a = SpanOf(gpu.data(), column, row), b = SpanOf(ref.data(), column, row);
      spans = spans && std::abs(a.first - b.first) <= 1 && std::abs(a.second - b.second) <= 1 && (a.second < 0) == (b.second < 0);
    }
  std::snprintf(line, sizeof(line), "%s: what each block of the picture spans", what);
  expect(spans, line);
  const uint64_t lum = Moved(gpu, ref, OFF_HIST_Y, OFF_HIST_Y + CODES);
  uint64_t wave = 0;
  for (int column = 0; column < WAVE_COLUMNS; ++column)
    for (int level = 0; level < WAVE_LEVELS; ++level)
      wave += static_cast<uint64_t>(std::abs(static_cast<int64_t>(WaveCount(gpu.data(), 0, column, level)) -
                                             static_cast<int64_t>(WaveCount(ref.data(), 0, column, level))));
  wave /= 2;
  const uint64_t chart = Moved(gpu, ref, OFF_CIE, OFF_CLIP_HIGH);
  std::printf("%s: %u samples; luminance moved %llu, its waveform %llu, chart %llu (of %u)\n", what, total,
              static_cast<unsigned long long>(lum), static_cast<unsigned long long>(wave),
              static_cast<unsigned long long>(chart), ref[W_CIE_TOTAL]);
  std::snprintf(line, sizeof(line), "%s: the luminance and the chart, at most one sample in 2000 elsewhere", what);
  expect(lum * 2000 <= total && wave * 2000 <= total && chart * 2000 <= ref[W_CIE_TOTAL] + 1 &&
             gpu[W_CIE_TOTAL] == ref[W_CIE_TOTAL],
         line);
}

// ... and where a power makes the codes (IPT-PQ-c2), that a GPU works out with fewer digits: the sum of how far the samples
// went, in codes, is at most one in 100 of them, and what is greatest and least is a code from it at most
static void CompareNear(const std::vector<uint32_t>& gpu, const std::vector<uint32_t>& ref, const char* what)
{
  char line[256];
  const auto codes = [&](uint32_t from)
  {
    int64_t ahead = 0;
    uint64_t sum = 0;
    for (uint32_t i = 0; i < CODES; ++i)
    {
      ahead += static_cast<int64_t>(gpu[from + i]) - static_cast<int64_t>(ref[from + i]);
      sum += static_cast<uint64_t>(std::abs(ahead));
    }
    return sum;
  };
  const auto next = [&](uint32_t word)
  { return std::abs(static_cast<int64_t>(gpu[word]) - static_cast<int64_t>(ref[word])) <= 1; };
  const uint32_t total = ref[W_TOTAL];
  const uint64_t most = codes(OFF_HIST_MAX), light = codes(OFF_HIST_Y);
  const uint64_t chart = Moved(gpu, ref, OFF_CIE, OFF_CLIP_HIGH);
  uint64_t waves = 0;
  for (int channel = 0; channel < 4; ++channel)
    for (int column = 0; column < WAVE_COLUMNS; ++column)
      for (int level = 0; level < WAVE_LEVELS; ++level)
        waves += static_cast<uint64_t>(std::abs(static_cast<int64_t>(WaveCount(gpu.data(), channel, column, level)) -
                                                static_cast<int64_t>(WaveCount(ref.data(), channel, column, level))));
  waves /= 2;
  std::printf("%s: %u samples; codes moved: brightest channel %llu, luminance %llu; waveforms %llu, chart %llu (of %u)\n", what,
              total, static_cast<unsigned long long>(most), static_cast<unsigned long long>(light),
              static_cast<unsigned long long>(waves), static_cast<unsigned long long>(chart), ref[W_CIE_TOTAL]);
  std::snprintf(line, sizeof(line), "%s: every sample, a code at most from the reference", what);
  expect(gpu[W_TOTAL] == total && next(W_MAX_CODE) && next(W_MIN_CODE_INV) && most * 100 <= total && light * 100 <= total &&
             waves * 100 <= total * 4ull && chart * 100 <= ref[W_CIE_TOTAL],
         line);
}

static bool Wait(CEngine& e, Pass& pass)
{
  for (int i = 0; i < 20000; ++i)
  {
    if (e.Collect(pass))
      return true;
    glFlush();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return false;
}

// a picture of PQ in BT.2020: ramps of R, G, B and grey, 75 % bars, BT.2020's green, a part above 1000 cd/m2, black
static std::array<int, 3> Synthetic(int x, int y, int w, int h)
{
  const int band = y * 8 / h;
  const int ramp = x * 1023 / std::max(w - 1, 1);
  switch (band)
  {
    case 0:
      return {ramp, 0, 0};
    case 1:
      return {0, ramp, 0};
    case 2:
      return {0, 0, ramp};
    case 3:
      return {ramp, ramp, ramp};
    case 4:
    {
      const int hi = 652, lo = 0, bar = x * 8 / w;
      const std::array<std::array<int, 3>, 8> bars = {{{hi, hi, hi}, {hi, hi, lo}, {lo, hi, hi}, {lo, hi, lo},
                                                       {hi, lo, hi}, {hi, lo, lo}, {lo, lo, hi}, {lo, lo, lo}}};
      return bars[bar];
    }
    case 5:
      return {0, 520, 0};
    case 6:
      return x < w / 2 ? std::array<int, 3>{900, 880, 860} : std::array<int, 3>{0, 0, 0};
    default:
      return {(x * 7 + y * 3) % 1024, (x * 5 + y * 11) % 1024, (x * 13 + y) % 1024};
  }
}

static GLuint Framebuffer(GLuint& texture, GLenum format, int w, int h, bool topFirst, const Picture& picture)
{
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
  if (format == GL_RGB10_A2)
  {
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    for (int row = 0; row < h; ++row)
      for (int x = 0; x < w; ++x)
      {
        const auto c = picture(x, topFirst ? row : h - 1 - row);
        px[static_cast<size_t>(row) * w + x] = static_cast<uint32_t>(c[0]) | static_cast<uint32_t>(c[1]) << 10 |
                                               static_cast<uint32_t>(c[2]) << 20 | 3u << 30;
      }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, px.data());
  }
  else
  {
    std::vector<uint16_t> px(static_cast<size_t>(w) * h * 4);
    for (int row = 0; row < h; ++row)
      for (int x = 0; x < w; ++x)
      {
        const auto c = picture(x, topFirst ? row : h - 1 - row);
        for (int i = 0; i < 3; ++i)
          px[(static_cast<size_t>(row) * w + x) * 4 + i] = static_cast<uint16_t>((c[i] * 65535 + 511) / 1023);
        px[(static_cast<size_t>(row) * w + x) * 4 + 3] = 65535;
      }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_SHORT, px.data());
  }
  GLuint fbo = 0;
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    return 0;
  return fbo;
}

static uint64_t Checksum(GLuint fbo, int w, int h)
{
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
  std::vector<uint32_t> px(static_cast<size_t>(w) * h);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, px.data());
  uint64_t sum = 1469598103934665603ull;
  for (uint32_t v : px)
    sum = (sum ^ v) * 1099511628211ull;
  return sum;
}

// one pass of the output alone, back
static bool MeasureOut(CEngine& e, const OutputSource& src, const Params& p, Pass& pass)
{
  if (!e.Take(src, p) || !e.Keep(false))
    return false;
  return e.Count(0.0) && Wait(e, pass);
}

static GLuint Plane(GLenum format, GLenum fmt, GLenum type, int w, int h, const void* data);

static Signal Pq()
{
  Signal s;
  s.transfer = Transfer::PQ;
  s.primaries = Primaries::BT2020;
  return s;
}

// The analyzer measures between the bars only, including at reduced density (#71).
static void ClipGeometry()
{
  namespace BARS = KODI::SUBTITLES::BARS;
  const BARS::Rect all{0, 0, 3840, 2160};
  const auto check = [&](BARS::Rect src, BARS::Rect dst, BARS::Bar top, BARS::Bar bottom,
                         int first, int end, int low, int high, const char* what)
  {
    Params p = ParamsOf(Pq(), 1, 144, 0.0);
    float a = 0.0f, b = 2160.0f;
    ClipPicture(p, a, b, src, dst, top, bottom);
    expect(p.clipFirst == low && p.clipEnd == high && a == first && b == end, what);
  };

  BARS::CBarsHysteresis upper, lower;
  upper.L5(2160, 276);
  lower.L5(2160, 276);
  check(all, all, upper.Now(), lower.Now(), 276, 1884, 18, 126, "level 5, 3840 x 1608 inside 4K");
  check({0, 276, 3840, 1884}, all, upper.Now(), lower.Now(), 0, 2160, 0, 144, "already cropped");
  check(all, {0, -270, 3840, 2430}, {2160, 300}, {2160, 240}, 105, 2130, 7, 142, "asymmetric zoom");
  check(all, all, {2160, 150}, {}, 150, 2160, 10, 144, "one bar");
  check(all, all, {2160, 150}, {1080, 60}, 0, 2160, 0, 144, "inconsistent frame sizes");
  check(all, all, {2160, 1200}, {2160, 1200}, 0, 2160, 0, 144, "empty area");
  check(all, all, {}, {}, 0, 2160, 0, 144, "a dark frame alone is no evidence of bars");

  // Real picture found across an offset takes precedence over that metadata.
  BARS::Measure m;
  m.height = 2160;
  upper.Measured(m, 1.0);
  lower.Measured(m, 1.0);
  check(all, all, upper.Now(), lower.Now(), 0, 2160, 0, 144, "old area contradicted by the new frame");
  upper.Reset();
  lower.Reset();
  m.black = m.across = 276;
  m.edge = true;
  for (int second = 0; second <= 2; ++second)
  {
    upper.Measured(m, second);
    lower.Measured(m, second);
    if (second < 2)
      check(all, all, upper.Now(), lower.Now(), 0, 2160, 0, 144, "wait for confirmed edges");
  }
  check(all, all, upper.Now(), lower.Now(), 276, 1884, 18, 126, "confirmed edges without metadata");
}

static void Letterbox(CEngine& e)
{
  constexpr int w = 3840, h = 2160, top = 276, end = 1884;
  const Picture picture = [](int x, int y)
  {
    // The active picture is black over an eighth and white over a sixteenth of its width.
    const int code = y < top || y >= end || x < w / 8 ? 0 : x >= 15 * w / 16 ? 1023 : 512;
    return std::array<int, 3>{code, code, code};
  };
  GLuint tex = 0;
  OutputSource src;
  src.framebuffer = Framebuffer(tex, GL_RGB10_A2, w, h, false, picture);
  src.x1 = w;
  src.y1 = h;
  expect(src.framebuffer != 0, "letterboxed frame");
  if (!src.framebuffer)
    return;
  const uint64_t before = Checksum(src.framebuffer, w, h);
  for (int density : {1, 8})
  {
    Params p = ParamsOf(Pq(), density, RowsFor(density, w, h), 0.0);
    Pass full;
    expect(MeasureOut(e, src, p, full), "the whole frame for comparison");
    float first = 0.0f, last = h;
    ClipPicture(p, first, last, {0, 0, w, h}, {0, 0, w, h}, {h, top}, {h, h - end});
    Pass pass;
    expect(MeasureOut(e, src, p, pass), "clipping in the active picture");
    const auto& acc = pass.outputCounts;
    expect(acc.size() == WORDS && full.outputCounts.size() == WORDS, "both sets of counters read back");
    if (acc.size() != WORDS || full.outputCounts.size() != WORDS)
      continue;
    const Stats st = StatsOf(acc.data(), Pq());
    const Stats old = StatsOf(full.outputCounts.data(), Pq());
    expect(first == top && last == end && old.lowPercent > 34.0 &&
               st.lowPercent == 12.5 && st.highPercent == 6.25,
           "the picture's two percentages and overlay bounds");
    const int rows = p.clipEnd - p.clipFirst;
    expect(acc[W_TOTAL] == static_cast<uint32_t>(p.width * rows) &&
               full.outputCounts[W_TOTAL] == static_cast<uint32_t>(p.width * p.height),
           "the samples of the picture, without its bars");
    expect(acc[OFF_HIST_MAX] == acc[W_TOTAL] / 8 && acc[OFF_HIST_Y] == acc[W_TOTAL] / 8, "no bar in the histograms");
    expect(WaveCount(acc.data(), 0, 100, 128) == static_cast<uint32_t>(rows * density) &&
               WaveCount(acc.data(), 0, 100, 0) == 0 && WaveCount(full.outputCounts.data(), 0, 100, 0) > 0,
           "no bar in the waveform");
    // (by hand: an eighth black, a sixteenth white, the rest a grey)
    const double grey = NitsOfCode(Pq(), 512), mean = (10000.0 + 13.0 * grey) / 16.0;
    expect(std::abs(st.averageNits - mean) < 1e-6 * mean && std::abs(old.averageNits - mean * 1608 / 2160) < 0.01 * mean &&
               st.p95 == 10000.0 && old.p95 == grey,
           "the average and the percentiles are of the picture");
    const Detail detail = DetailOf(acc.data(), p, nullptr, Pq());
    bool cells = detail.any && !detail.compared;
    for (int row = 0; row < DETAIL_ROWS; ++row)
      for (int column = 0; column < DETAIL_COLUMNS; ++column)
        cells = cells && detail.cells[static_cast<size_t>(row * DETAIL_COLUMNS + column)] ==
                             (column >= DETAIL_COLUMNS * 15 / 16 ? Cell::TOP : Cell::CLEAR);
    expect(cells, "the highlights marked, and neither the shadows nor the bars");
    std::printf("letterbox k=%d: black %.5f -> %.5f, highlights %.5f -> %.5f\n", density,
                old.lowPercent, st.lowPercent, old.highPercent, st.highPercent);
  }
  expect(Checksum(src.framebuffer, w, h) == before, "letterboxed frame unchanged");
  glDeleteFramebuffers(1, &src.framebuffer);
  glDeleteTextures(1, &tex);
}

static void Output(CEngine& e)
{
  const int w = 2048, h = 1152;
  const Picture picture = [&](int x, int y) { return Synthetic(x, y, w, h); };
  const Params p = ParamsOf(Pq(), 8, h, 1000.0);
  const auto ref = Reference(p, picture);
  GLuint tex = 0;
  const GLuint fbo = Framebuffer(tex, GL_RGB10_A2, w, h, false, picture);
  expect(fbo != 0, "a framebuffer of 10 bits");
  const uint64_t before = Checksum(fbo, w, h);
  OutputSource src;
  src.framebuffer = fbo;
  src.x1 = w;
  src.y1 = h;
  Pass pass;
  expect(MeasureOut(e, src, p, pass), "a window's picture measured and back");
  if (pass.outputCounts.size() == WORDS)
    Compare(pass.outputCounts, ref, "10 bits, rows from the bottom");
  expect(Checksum(fbo, w, h) == before, "the picture read is left as it was");
  expect(!pass.hasInput && pass.output.width == w && pass.output.height == h, "the pass says what it measured");
  std::printf("timed: %s, GPU %.0f us\n", e.Timed() ? "yes" : "no", pass.gpuUs);
  if (e.Timed())
  {
    expect(pass.gpuUs > 0.0, "a timed pass has its time");
    // a period whose time the GPU lost while a pass is in flight (the window system's notice): untimed
    Pass lost;
    expect(e.Take(src, p), "a pass in flight");
    e.Count(0.0);
    e.TimesLost();
    expect(Wait(e, lost) && lost.gpuUs < 0.0, "a disjoint period: the pass in flight comes back untimed");
  }
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);

  // 16 bits, its first row the top (the capture of native Dolby Vision)
  GLuint tex16 = 0;
  const GLuint fbo16 = Framebuffer(tex16, GL_RGBA16_EXT, w, h, true, picture);
  if (!fbo16)
    std::printf("no RGBA16 framebuffer here (GL_EXT_texture_norm16): not measured\n");
  else
  {
    src.framebuffer = fbo16;
    src.topFirst = true;
    Pass p16;
    expect(MeasureOut(e, src, p, p16), "a picture of 16 bits measured and back");
    if (p16.outputCounts.size() == WORDS)
      Compare(p16.outputCounts, ref, "16 bits, the first row the top");
    glDeleteFramebuffers(1, &fbo16);
  }
  glDeleteTextures(1, &tex16);

  // 4K sampled: quarters of four greys, every sample a pixel of its quarter
  const int W = 3840, H = 2160;
  const std::array<int, 4> greys{100, 400, 700, 1000};
  const Picture quarters = [&](int x, int y)
  {
    const int g = greys[(y >= H / 2) * 2 + (x >= W / 2)];
    return std::array<int, 3>{g, g, g};
  };
  GLuint tex4k = 0;
  const GLuint fbo4k = Framebuffer(tex4k, GL_RGB10_A2, W, H, false, quarters);
  const Params p4k = ParamsOf(Pq(), MaxDensityFor(W), RowsFor(MaxDensityFor(W), W, H), 0.0);
  src = OutputSource{};
  src.framebuffer = fbo4k;
  src.x1 = W;
  src.y1 = H;
  Pass q;
  expect(MeasureOut(e, src, p4k, q), "4K measured and back");
  if (q.outputCounts.size() == WORDS)
  {
    bool ok = q.outputCounts[W_TOTAL] == 3840u * 2160u;
    for (int g : greys)
      ok = ok && q.outputCounts[OFF_HIST_MAX + g] == 1920u * 1080u;
    expect(ok, "4K: every pixel of it, a quarter each grey");
    // the top left quarter (100) in the left half of the waveform, the bottom left (700) too
    expect(WaveCount(q.outputCounts.data(), 1, 10, 100 >> 2) == 15u * 1080u &&
               WaveCount(q.outputCounts.data(), 1, 10, 700 >> 2) == 15u * 1080u,
           "4K: the top of the picture is the top");
  }
  glDeleteFramebuffers(1, &fbo4k);
  glDeleteTextures(1, &tex4k);
}

static GLuint Plane(GLenum format, GLenum fmt, GLenum type, int w, int h, const void* data)
{
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(format), w, h, 0, fmt, type, data);
  // (the filter of a texture of the decoder is not the analyser's to know: left to mipmaps, incomplete without
  // its sampler)
  return t;
}

static void Input(CEngine& e)
{
  // P010: 1920 x 1080, limited range BT.2020, a luma ramp across, chroma that changes down and across
  const int w = 1920, h = 1080, cw = w / 2, ch = h / 2;
  std::vector<uint16_t> luma(static_cast<size_t>(w) * h), chroma(static_cast<size_t>(cw) * ch * 2);
  const auto lumaAt = [&](int x, int y) { return static_cast<uint32_t>(64 + (x * 876 / (w - 1) + y) % 877); };
  const auto cbAt = [&](int x, int y) { return static_cast<uint32_t>(64 + (x * 3 + y * 5) % 897); };
  const auto crAt = [&](int x, int y) { return static_cast<uint32_t>(64 + (x * 7 + y * 2) % 897); };
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      luma[static_cast<size_t>(y) * w + x] = static_cast<uint16_t>(lumaAt(x, y) << 6);
  for (int y = 0; y < ch; ++y)
    for (int x = 0; x < cw; ++x)
    {
      chroma[(static_cast<size_t>(y) * cw + x) * 2] = static_cast<uint16_t>(cbAt(x, y) << 6);
      chroma[(static_cast<size_t>(y) * cw + x) * 2 + 1] = static_cast<uint16_t>(crAt(x, y) << 6);
    }
  InputSource in;
  in.textures = {Plane(GL_R16_EXT, GL_RED, GL_UNSIGNED_SHORT, w, h, luma.data()),
                 Plane(GL_RG16_EXT, GL_RG, GL_UNSIGNED_SHORT, cw, ch, chroma.data()), 0};
  in.width = w;
  in.height = h;
  in.storage = 16;
  in.shift = 6;
  in.format = {10, false, Matrix::BT2020};
  in.x1 = w;
  in.y1 = h;
  const int density = MaxDensityFor(w);
  Params p = ParamsOf(Pq(), density, RowsFor(density, w, h), 0.0);
  // (between its black bars, as the output of the frame before said)
  expect(ClipShown(p, 0.125, 0.875) && p.clipFirst == p.height / 8 && p.clipEnd == p.height * 7 / 8, "the rows of the input");
  const auto sampleOf = [&](const InputSource& s, int x, int y, const std::function<std::array<uint32_t, 3>(int, int, int, int)>& raw)
  {
    const float fx = static_cast<float>(s.x0) + (static_cast<float>(x) + 0.5f) * (static_cast<float>(s.x1) - static_cast<float>(s.x0)) / static_cast<float>(p.width);
    const float fy = static_cast<float>(s.y0) + (static_cast<float>(y) + 0.5f) * (static_cast<float>(s.y1) - static_cast<float>(s.y0)) / static_cast<float>(p.height);
    const int px = std::clamp(static_cast<int>(fx), 0, s.width - 1), py = std::clamp(static_cast<int>(fy), 0, s.height - 1);
    const auto r = raw(px, py, s.subsampled ? px >> 1 : px, s.subsampled ? py >> 1 : py);
    return RgbCodesOfYcbcr(s.format, r[0], r[1], r[2]);
  };
  const auto ref = Reference(p, [&](int x, int y)
                             { return sampleOf(in, x, y, [&](int px, int py, int cx, int cy)
                                               { return std::array<uint32_t, 3>{lumaAt(px, py), cbAt(cx, cy), crAt(cx, cy)}; }); });
  // the output of the same frame: a small picture
  const Picture grey = [](int, int) { return std::array<int, 3>{512, 512, 512}; };
  GLuint tex = 0;
  const GLuint fbo = Framebuffer(tex, GL_RGB10_A2, 256, 144, false, grey);
  OutputSource out;
  out.framebuffer = fbo;
  out.x1 = 256;
  out.y1 = 144;
  const Params po = ParamsOf(Pq(), 1, 144, 0.0);
  expect(e.MeasureInput(in, p), "P010 measured");
  expect(e.Take(out, po), "with the output of its frame");
  e.Count(0.0);
  Pass pass;
  expect(Wait(e, pass) && pass.hasInput && pass.inputCounts.size() == WORDS, "input and output back together");
  if (pass.inputCounts.size() == WORDS)
    Compare(pass.inputCounts, ref, "P010");
  expect(pass.outputCounts.size() == WORDS && pass.outputCounts[OFF_HIST_MAX + 512] == 256u * 144u,
         "the output of the frame with it");

  // three 8-bit planes, SDR BT.709 limited, a part of the picture shown (a crop)
  const int w8 = 640, h8 = 360;
  std::vector<uint8_t> y8(static_cast<size_t>(w8) * h8), u8(static_cast<size_t>(w8 / 2) * (h8 / 2)), v8(u8.size());
  for (int y = 0; y < h8; ++y)
    for (int x = 0; x < w8; ++x)
      y8[static_cast<size_t>(y) * w8 + x] = static_cast<uint8_t>(16 + (x + y) % 220);
  for (int y = 0; y < h8 / 2; ++y)
    for (int x = 0; x < w8 / 2; ++x)
    {
      u8[static_cast<size_t>(y) * (w8 / 2) + x] = static_cast<uint8_t>(16 + (x * 3) % 225);
      v8[static_cast<size_t>(y) * (w8 / 2) + x] = static_cast<uint8_t>(16 + (y * 5) % 225);
    }
  InputSource in8;
  in8.textures = {Plane(GL_R8, GL_RED, GL_UNSIGNED_BYTE, w8, h8, y8.data()),
                  Plane(GL_R8, GL_RED, GL_UNSIGNED_BYTE, w8 / 2, h8 / 2, u8.data()),
                  Plane(GL_R8, GL_RED, GL_UNSIGNED_BYTE, w8 / 2, h8 / 2, v8.data())};
  in8.planar = true;
  in8.width = w8;
  in8.height = h8;
  in8.format = {8, false, Matrix::BT709};
  in8.x0 = 40;
  in8.y0 = 20;
  in8.x1 = 600;
  in8.y1 = 340;
  Signal sdr;
  sdr.transfer = Transfer::SDR;
  const Params p8 = ParamsOf(sdr, 2, RowsFor(2, 560, 320), 0.0);
  const auto ref8 = Reference(p8, [&](int x, int y)
                              {
                                const float fx = 40.0f + (static_cast<float>(x) + 0.5f) * 560.0f / static_cast<float>(p8.width);
                                const float fy = 20.0f + (static_cast<float>(y) + 0.5f) * 320.0f / static_cast<float>(p8.height);
                                const int px = static_cast<int>(fx), py = static_cast<int>(fy);
                                return RgbCodesOfYcbcr(in8.format, y8[static_cast<size_t>(py) * w8 + px],
                                                       u8[static_cast<size_t>(py >> 1) * (w8 / 2) + (px >> 1)],
                                                       v8[static_cast<size_t>(py >> 1) * (w8 / 2) + (px >> 1)]);
                              });
  expect(e.MeasureInput(in8, p8) && e.Take(out, po), "8-bit planes measured");
  e.Count(0.0);
  Pass p8back;
  expect(Wait(e, p8back) && p8back.hasInput, "8-bit planes back");
  if (p8back.inputCounts.size() == WORDS)
    Compare(p8back.inputCounts, ref8, "three 8-bit planes, a crop");
  for (GLuint t : in.textures)
    if (t)
      glDeleteTextures(1, &t);
  for (GLuint t : in8.textures)
    glDeleteTextures(1, &t);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
}

// the counters of the reference for a part of a picture (x0, y0)-(x1, y1) sampled as the engine samples it; sample
// (px, py): the RGB codes of a pixel
static std::vector<uint32_t> Sampled(const Params& p, const InputSource& s,
                                     const std::function<std::array<int, 3>(int, int)>& sample)
{
  return Reference(p, [&](int x, int y)
                   {
                     const float fx = static_cast<float>(s.x0) + (static_cast<float>(x) + 0.5f) *
                                                                     (static_cast<float>(s.x1) - static_cast<float>(s.x0)) /
                                                                     static_cast<float>(p.width);
                     const float fy = static_cast<float>(s.y0) + (static_cast<float>(y) + 0.5f) *
                                                                     (static_cast<float>(s.y1) - static_cast<float>(s.y0)) /
                                                                     static_cast<float>(p.height);
                     return sample(std::clamp(static_cast<int>(fx), 0, s.width - 1),
                                   std::clamp(static_cast<int>(fy), 0, s.height - 1));
                   });
}

// (2.0) a picture of RGB that the bridge drew aside, as the input of a frame and as its comparison; Kodi's own planes
// of 8 bits, Cr in the alpha of their texture
static void Aside(CEngine& e)
{
  const int w = 1280, h = 720;
  const Picture composed = [&](int x, int y) { return Synthetic(x, y, w, h); };
  const Picture saved = [&](int x, int y)
  {
    const auto c = Synthetic(x, y, w, h);
    return std::array<int, 3>{c[0] / 2, c[1] * 3 / 4, 1023 - c[2]};
  };
  GLuint tc = 0, ts = 0;
  const GLuint fc = Framebuffer(tc, GL_RGB10_A2, w, h, true, composed);
  const GLuint fs = Framebuffer(ts, GL_RGB10_A2, w, h, true, saved);
  expect(fc != 0 && fs != 0, "pictures of RGB, 10 bits, the first row the top");
  InputSource in;
  in.rgb = true;
  in.textures = {tc, 0, 0};
  in.width = w;
  in.height = h;
  // a part of it (the part of the picture shown)
  in.x0 = 64;
  in.y0 = 36;
  in.x1 = w - 64;
  in.y1 = h - 36;
  InputSource cmp = in;
  cmp.textures = {ts, 0, 0};
  cmp.x0 = cmp.y0 = 0;
  cmp.x1 = w;
  cmp.y1 = h;
  const int d = MaxDensityFor(in.x1 - in.x0), dc = MaxDensityFor(w);
  const Params p = ParamsOf(Pq(), d, RowsFor(d, in.x1 - in.x0, in.y1 - in.y0), 0.0);
  Signal sdr;
  sdr.transfer = Transfer::SDR;
  sdr.primaries = Primaries::BT2020;
  const Params pc = ParamsOf(sdr, dc, RowsFor(dc, w, h), 0.0);
  const auto ref = Sampled(p, in, composed);
  const auto refc = Sampled(pc, cmp, saved);
  const Picture grey = [](int, int) { return std::array<int, 3>{512, 512, 512}; };
  GLuint tex = 0;
  const GLuint fbo = Framebuffer(tex, GL_RGB10_A2, 256, 144, false, grey);
  OutputSource out;
  out.framebuffer = fbo;
  out.x1 = 256;
  out.y1 = 144;
  const Params po = ParamsOf(Pq(), 1, 144, 0.0);
  // each timed from before its picture is drawn aside (here, nothing drawn between)
  e.TimeFrom(false);
  expect(e.MeasureInput(in, p), "a picture drawn aside measured as the input");
  e.TimeFrom(true);
  expect(e.MeasureInput(cmp, pc, true), "another measured as its comparison");
  expect(e.Take(out, po), "with the output of its frame");
  e.Count(0.0);
  Pass pass;
  expect(Wait(e, pass) && pass.hasInput && pass.hasCompare && pass.inputCounts.size() == WORDS &&
             pass.compareCounts.size() == WORDS,
         "the input, its comparison and the output back together");
  if (pass.inputCounts.size() == WORDS)
    Compare(pass.inputCounts, ref, "RGB drawn aside, a part of it");
  if (pass.compareCounts.size() == WORDS)
    Compare(pass.compareCounts, refc, "RGB drawn aside, the comparison (SDR)");
  expect(pass.compare.width == pc.width && pass.compare.height == pc.height && pass.input.width == p.width,
         "the pass says what each measured");
  expect(pass.outputCounts.size() == WORDS && pass.outputCounts[OFF_HIST_MAX + 512] == 256u * 144u,
         "the output of the frame with them");
  std::printf("aside: GPU %.0f us (input, comparison and output), %d GL objects, %zu bytes\n", pass.gpuUs,
              CEngine::LiveObjects(), CEngine::ReservedBytes());
  if (e.Timed())
    expect(pass.gpuUs > 0.0, "a pass with a comparison has its time");
  // a comparison asked and nothing came to measure (TimeDrop()): the frame goes on without it
  e.TimeFrom(true);
  e.TimeDrop();
  expect(e.Take(out, po), "a frame whose comparison was not drawn");
  e.Count(0.0);
  Pass none;
  expect(Wait(e, none) && !none.hasCompare && !none.hasInput && none.compareCounts.empty(),
         "... comes back without it");
  if (e.Timed())
    expect(none.gpuUs > 0.0, "... timed");
  glDeleteFramebuffers(1, &fc);
  glDeleteFramebuffers(1, &fs);
  GLuint pictures[2] = {tc, ts};
  glDeleteTextures(2, pictures);

  // Kodi's three planes of 8 bits where they are not GL_R8: Y and U in GL_LUMINANCE, V in GL_ALPHA (BT.601,
  // limited, the whole picture)
  const int w8 = 640, h8 = 360, cw = w8 / 2, ch = h8 / 2;
  std::vector<uint8_t> y8(static_cast<size_t>(w8) * h8), u8(static_cast<size_t>(cw) * ch), v8(u8.size()),
      uv(u8.size() * 2);
  for (int y = 0; y < h8; ++y)
    for (int x = 0; x < w8; ++x)
      y8[static_cast<size_t>(y) * w8 + x] = static_cast<uint8_t>(16 + (x * 3 + y) % 220);
  for (int y = 0; y < ch; ++y)
    for (int x = 0; x < cw; ++x)
    {
      u8[static_cast<size_t>(y) * cw + x] = static_cast<uint8_t>(16 + (x * 7 + y) % 225);
      v8[static_cast<size_t>(y) * cw + x] = static_cast<uint8_t>(16 + (y * 5 + x * 2) % 225);
      uv[(static_cast<size_t>(y) * cw + x) * 2] = u8[static_cast<size_t>(y) * cw + x];
      uv[(static_cast<size_t>(y) * cw + x) * 2 + 1] = v8[static_cast<size_t>(y) * cw + x];
    }
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  InputSource k8;
  k8.textures = {Plane(GL_LUMINANCE, GL_LUMINANCE, GL_UNSIGNED_BYTE, w8, h8, y8.data()),
                 Plane(GL_LUMINANCE, GL_LUMINANCE, GL_UNSIGNED_BYTE, cw, ch, u8.data()),
                 Plane(GL_ALPHA, GL_ALPHA, GL_UNSIGNED_BYTE, cw, ch, v8.data())};
  k8.planar = true;
  k8.crAlpha = true;
  k8.width = w8;
  k8.height = h8;
  k8.format = {8, false, Matrix::BT601};
  k8.x1 = w8;
  k8.y1 = h8;
  Signal s601;
  s601.transfer = Transfer::SDR;
  s601.primaries = Primaries::BT601_625;
  const Params p8 = ParamsOf(s601, 2, RowsFor(2, w8, h8), 0.0);
  const auto ycc = [&](int px, int py)
  {
    const size_t c = static_cast<size_t>(py >> 1) * cw + (px >> 1);
    const auto rgb = RgbCodesOfYcbcr(k8.format, y8[static_cast<size_t>(py) * w8 + px], u8[c], v8[c]);
    return std::array<int, 3>{static_cast<int>(rgb[0]), static_cast<int>(rgb[1]), static_cast<int>(rgb[2])};
  };
  const auto ref8 = Sampled(p8, k8, ycc);
  expect(e.MeasureInput(k8, p8) && e.Take(out, po), "Kodi's 8-bit planes, V in GL_ALPHA, measured");
  e.Count(0.0);
  Pass b8;
  expect(Wait(e, b8) && b8.hasInput, "... back");
  if (b8.inputCounts.size() == WORDS)
    Compare(b8.inputCounts, ref8, "Kodi's three 8-bit planes, V in GL_ALPHA");

  // NV12 as Kodi uploads it: Y in GL_LUMINANCE, CbCr in GL_LUMINANCE_ALPHA (Cb in its luminance, Cr in its alpha)
  InputSource nv = k8;
  nv.textures = {k8.textures[0], Plane(GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, cw, ch, uv.data()),
                 0};
  nv.planar = false;
  expect(e.MeasureInput(nv, p8) && e.Take(out, po), "NV12 in GL_LUMINANCE_ALPHA measured");
  e.Count(0.0);
  Pass bn;
  expect(Wait(e, bn) && bn.hasInput, "... back");
  if (bn.inputCounts.size() == WORDS)
    Compare(bn.inputCounts, ref8, "NV12, CbCr in GL_LUMINANCE_ALPHA");
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glDeleteTextures(3, k8.textures.data());
  glDeleteTextures(1, &nv.textures[1]);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
}

// a small picture held to its reference: that of the part (x0, y0)-(x1, y1) of a picture
static void Held(const SmallPicture& got, const Small& small, int x0, int y0, int x1, int y1, const Picture& picture, const char* what)
{
  int checked = 0, wrong = 0, worst = 0;
  const auto size = static_cast<size_t>(small.width) * static_cast<size_t>(small.height);
  if (got.width == small.width && got.height == small.height && got.pixels.size() == size)
    for (int y = 0; y < small.height; ++y)
      for (int x = 0; x < small.width; ++x)
      {
        std::vector<std::array<int, 3>> codes;
        bool edge = false; // (a sample between two pixels may be of either: such a pixel is not judged)
        for (int j = 0; j < small.taps; ++j)
          for (int i = 0; i < small.taps; ++i)
          {
            const double fx = x0 + (x + (i + 0.5) / small.taps) * (x1 - x0) / small.width;
            const double fy = y0 + (y + (j + 0.5) / small.taps) * (y1 - y0) / small.height;
            edge = edge || std::abs(fx - std::round(fx)) < 0.01 || std::abs(fy - std::round(fy)) < 0.01;
            codes.push_back(picture(static_cast<int>(fx), static_cast<int>(fy)));
          }
        if (edge)
          continue;
        const auto want = SmallPixel(small, codes);
        const uint32_t is = got.pixels[static_cast<size_t>(y) * small.width + x];
        int off = is >> 24 == 255 ? 0 : 255;
        for (int i = 0; i < 3; ++i)
          off = std::max(off, std::abs(want[i] - static_cast<int>(is >> 8 * i & 255)));
        ++checked;
        wrong += off > 1;
        worst = std::max(worst, off);
      }
  std::printf("%s: %d x %d, %d pixels held to the reference, %d of them more than 1 of 255 from it, %d at most\n", what,
              got.width, got.height, checked, wrong, worst);
  expect(checked > small.width * small.height / 4 && wrong == 0, what);
}

// (3.0) the picture small, for who looks from elsewhere: only where it is asked for, and as many times as it is
static void Preview(CEngine& e)
{
  const int w = 2048, h = 1152;
  const Picture picture = [&](int x, int y) { return Synthetic(x, y, w, h); };
  GLuint tex = 0;
  const GLuint fbo = Framebuffer(tex, GL_RGB10_A2, w, h, false, picture);
  OutputSource out;
  out.framebuffer = fbo;
  out.x1 = w;
  out.y1 = h;
  const Params p = ParamsOf(Pq(), 8, h, 1000.0);
  Pass pass;
  const int objects = CEngine::LiveObjects();
  expect(MeasureOut(e, out, p, pass) && pass.small[0].pixels.empty() && pass.small[1].pixels.empty() && CEngine::LiveObjects() == objects,
         "small: nothing of it is made where nobody asks");
  // (each size, and the first one again after them)
  const std::array names{"small: HDR, the window's picture", "small: twice as large", "small: as large as it is made", "small: and small again"};
  for (size_t size = 0; size < names.size(); ++size)
  {
    const Small small = SmallOf(Pq(), w, h, 1000.0, size % SMALL_WIDTHS.size());
    pass.small[0].pixels.clear();
    for (int i = 0; i < 2000 && pass.small[0].pixels.empty(); ++i)
    {
      // (as the service does: its program is one of those asked for before a pass, and never made in one)
      e.WantSmall();
      if (!e.Ready())
      {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        continue;
      }
      e.AskSmall(small, false);
      if (!MeasureOut(e, out, p, pass))
        break;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Held(pass.small[0], small, 0, 0, w, h, picture, names[size]);
  }
  expect(MeasureOut(e, out, p, pass) && pass.small[0].pixels.empty(), "small: asked for once, it is made once");

  // the comparison's: a part of a picture that was drawn aside, in SDR
  const int wc = 1280, hc = 720;
  const Picture aside = [&](int x, int y) { return Synthetic(x, y, wc, hc); };
  GLuint tc = 0;
  const GLuint fc = Framebuffer(tc, GL_RGB10_A2, wc, hc, true, aside);
  InputSource in;
  in.rgb = true;
  in.textures = {tc, 0, 0};
  in.width = wc;
  in.height = hc;
  in.x0 = 64;
  in.y0 = 36;
  // (of a size whose samples fall inside the pixels, and not between two of them, that are not judged)
  in.x1 = wc - 73;
  in.y1 = hc - 41;
  Signal sdr;
  sdr.transfer = Transfer::SDR;
  sdr.primaries = Primaries::BT2020;
  const int d = MaxDensityFor(in.x1 - in.x0);
  const Params pc = ParamsOf(sdr, d, RowsFor(d, in.x1 - in.x0, in.y1 - in.y0), 0.0);
  const Small part = SmallOf(sdr, in.x1 - in.x0, in.y1 - in.y0, 0.0);
  e.AskSmall(part, true);
  expect(e.MeasureInput(in, pc, true) && e.Take(out, p), "small: the comparison measured");
  e.Count(0.0);
  expect(Wait(e, pass) && pass.small[0].pixels.empty(), "small: only that of the comparison was asked for");
  Held(pass.small[1], part, in.x0, in.y0, in.x1, in.y1, aside, "small: SDR, a part of the comparison");
  const bool again = e.MeasureInput(in, pc, true) && e.Take(out, p);
  e.Count(0.0);
  expect(again && Wait(e, pass) && pass.small[1].pixels.empty(), "small: and made once of the comparison too");
  glDeleteFramebuffers(1, &fc);
  glDeleteTextures(1, &tc);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
}

// (3.1) the time of a start leaves before the work that it is of, and that of the end is asked for after all of it
static void Timed(CEngine& e)
{
  const int w = 512, h = 288;
  const Picture picture = [&](int x, int y) { return Synthetic(x, y, w, h); };
  GLuint tex = 0;
  const GLuint fbo = Framebuffer(tex, GL_RGB10_A2, w, h, true, picture);
  const Params p = ParamsOf(Pq(), 2, h, 1000.0);
  InputSource in;
  in.rgb = true;
  in.textures = {tex, 0, 0};
  in.width = w;
  in.height = h;
  in.x1 = w;
  in.y1 = h;
  OutputSource out;
  out.framebuffer = fbo;
  out.texture = tex;
  out.topFirst = true;
  out.x1 = w;
  out.y1 = h;
  const auto order = [&](const std::string& timed, const std::string& untimed, const char* what)
  {
    std::string want = e.Timed() ? timed : untimed;
    if (asked != want)
      std::printf("asked %s, and %s is right\n", asked.c_str(), want.c_str());
    expect(asked == want, what);
    asked.clear();
  };
  Pass pass;
  asked.clear();
  expect(e.MeasureInput(in, p, false), "the input of a timed pass");
  order("TFDDT", "DD", "the start of the input let go before its work, and its end after it");
  e.TimeFrom(true); // (from before its picture is drawn aside)
  expect(e.MeasureInput(in, p, true), "its comparison");
  order("TFDDT", "DD", "... and that of the comparison, from where it was begun");
  expect(e.Take(out, p), "its output");
  asked.clear();
  expect(e.Count(0.0), "... counted");
  order("TFDDTF", "DDF", "the start of the count let go before its work, and its end after it");
  expect(Wait(e, pass), "... and back");
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
}

static void InFlight(CEngine& e)
{
  const Picture grey = [](int, int) { return std::array<int, 3>{300, 300, 300}; };
  GLuint tex = 0;
  const GLuint fbo = Framebuffer(tex, GL_RGB10_A2, 256, 144, false, grey);
  OutputSource out;
  out.framebuffer = fbo;
  out.x1 = 256;
  out.y1 = 144;
  const Params p = ParamsOf(Pq(), 1, 144, 0.0);
  for (int i = 0; i < 3; ++i)
  {
    e.Take(out, p);
    e.Count(0.0);
  }
  expect(e.Busy() && !e.Take(out, p), "three passes in flight at most");
  uint64_t last = 0;
  bool ordered = true;
  for (int i = 0; i < 3; ++i)
  {
    Pass pass;
    const bool back = Wait(e, pass);
    ordered = ordered && back && pass.id > last;
    last = pass.id;
  }
  expect(ordered && !e.Busy(), "back in the order they were made");
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
}

static void StateKept(CEngine& e)
{
  // the state Kodi has when the video is drawn: a framebuffer of its own, the texture unit 2 active, textures on
  // units 0 and 2, the scissor on, buffers bound
  const Picture grey = [](int, int) { return std::array<int, 3>{300, 300, 300}; };
  GLuint tex = 0, other = 0, t0 = 0, t2 = 0, ssbo = 0, ubo = 0;
  const GLuint fbo = Framebuffer(tex, GL_RGB10_A2, 256, 144, false, grey);
  Framebuffer(other, GL_RGB10_A2, 16, 16, false, grey);
  glGenTextures(1, &t0);
  glGenTextures(1, &t2);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, t0);
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, t2);
  glGenBuffers(1, &ssbo);
  glGenBuffers(1, &ubo);
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo);
  glBindBuffer(GL_UNIFORM_BUFFER, ubo);
  glEnable(GL_SCISSOR_TEST);
  GLuint kodiFbo = 0;
  glGenFramebuffers(1, &kodiFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, kodiFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, other, 0);
  OutputSource out;
  out.framebuffer = fbo;
  out.x1 = 256;
  out.y1 = 144;
  e.Take(out, ParamsOf(Pq(), 1, 144, 0.0));
  e.Count(0.0);
  GLint v[8] = {};
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &v[0]);
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &v[1]);
  glGetIntegerv(GL_ACTIVE_TEXTURE, &v[2]);
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &v[3]);
  glActiveTexture(GL_TEXTURE0);
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &v[4]);
  glGetIntegerv(GL_SHADER_STORAGE_BUFFER_BINDING, &v[5]);
  glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &v[6]);
  glGetIntegerv(GL_CURRENT_PROGRAM, &v[7]);
  expect(v[0] == static_cast<GLint>(kodiFbo) && v[1] == static_cast<GLint>(kodiFbo), "the framebuffers put back");
  expect(v[2] == GL_TEXTURE2 && v[3] == static_cast<GLint>(t2) && v[4] == static_cast<GLint>(t0),
         "the active unit and its textures put back");
  expect(v[5] == static_cast<GLint>(ssbo) && v[6] == static_cast<GLint>(ubo) && v[7] == 0, "the buffers and the program put back");
  expect(glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE, "the scissor put back");
  Pass pass;
  Wait(e, pass);
  glDisable(GL_SCISSOR_TEST);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &kodiFbo);
  glDeleteFramebuffers(1, &fbo);
  GLuint textures[4] = {tex, other, t0, t2};
  glDeleteTextures(4, textures);
  glDeleteBuffers(1, &ssbo);
  glDeleteBuffers(1, &ubo);
}

// (3.0.1) the signal of native Dolby Vision read as it is sent: its codes in RGB888, and the planes that they are packed
// from. The reference is RgbCodesOfSent(), on the processor
static SentFormat Transport(bool affine)
{
  SentFormat f;
  if (affine)
  {
    // (the narrow range of ITU-R BT.2100 and the matrix of BT.2020)
    const float y = 4096.0f / 3504.0f, c = 4096.0f / 3584.0f;
    const float kr = 0.2627f, kb = 0.0593f, kg = 1.0f - kr - kb;
    f.toRgb = {y, 0.0f, c * 2.0f * (1.0f - kr), y, -c * 2.0f * (1.0f - kb) * kb / kg, -c * 2.0f * (1.0f - kr) * kr / kg,
               y, c * 2.0f * (1.0f - kb), 0.0f};
    f.offset = {256.0f / 4096.0f, 0.5f, 0.5f};
    f.black = {256, 2048, 2048};
  }
  else
  {
    // (IPT-PQ-c2 as the metadata of a film have it)
    f.toRgb = {1.0f, 0.0976f, 0.2052f, 1.0f, -0.1139f, 0.1332f, 1.0f, 0.0326f, -0.6769f};
    f.offset = {0.0f, 0.5f, 0.5f};
    f.lms = {3.4367f, -2.5064f, 0.0697f, -0.7913f, 1.9836f, -0.1923f, -0.0259f, -0.0989f, 1.1248f};
    f.affine = false;
    f.black = {0, 2048, 2048};
  }
  return f;
}

static void Sent(CEngine& e)
{
  for (const bool affine : {true, false})
    for (const int after : {0, 1, 2})
    {
      SentFormat f = Transport(affine);
      const int w = 640, h = 362; // the raster
      const int px = 8, py = 12, pw = 620, ph = 340; // the picture on it
      f.active = {px + 2, py + 10, px + pw - 4, py + ph - 20};
      if (after)
      {
        f.lift = after == 2 ? 40 | LIFT_EVEN : 40; // (3.1: on each of its curves)
        f.brighter = {1500, 2400, 2700};
      }
      const auto inside = [&](int x, int y) { return x >= f.active[0] && x < f.active[2] && y >= f.active[1] && y < f.active[3]; };
      const auto luma = [&](int x, int y)
      { return inside(x, y) ? static_cast<unsigned>(f.black[0] + (x * 5 + y * 3) % 3400) : static_cast<unsigned>(f.black[0]); };
      // (of the pair whose even pixel is x)
      const auto chroma = [&](int x, int y, int i)
      { return inside(x, y) ? 2048 + ((x * (i ? 3 : 1) + y * (i ? 1 : 4)) % 900 - 450) / (affine ? 1 : 2) : f.black[1 + i]; };
      const Picture codes = [&](int x, int y)
      {
        const int even = x & ~1;
        std::array<float, 2> c{};
        for (int i = 0; i < 2; ++i)
        {
          c[i] = static_cast<float>(chroma(even, y, i));
          if (x != even && even + 2 < f.active[2])
            c[i] = (c[i] + static_cast<float>(chroma(even + 2, y, i))) * 0.5f;
        }
        if (!inside(x, y) && !affine)
          return std::array<int, 3>{0, 0, 0};
        return RgbCodesOfSent(f, luma(x, y), c[0], c[1]);
      };
      const std::string of = std::string(affine ? "narrow YCbCr" : "IPT") + (after == 2 ? ", black lifted evenly and brighter"
                                                                                     : after    ? ", black lifted and brighter"
                                                                                                : "");
      const Params p = ParamsOf(Pq(), 2, 300, 1000.0);
      // (the region measured begins at an odd column)
      const int x0 = 11, y0 = 5, x1 = 631, y1 = 355;
      const auto ref = Reference(p, [&](int x, int y)
                                 { return codes(x0 + NearestOf(x, p.width, x1 - x0), y0 + NearestOf(y, p.height, y1 - y0)); });
      Pass pass;
      {
        // the planes, whose first texel is where the picture begins
        std::vector<uint16_t> y16(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y)
          for (int x = 0; x < w; ++x)
            y16[static_cast<size_t>(y) * w + x] =
                static_cast<uint16_t>((luma(std::min(x + px, w), y + py) * 65535u + 2048u) / 4096u);
        std::vector<uint16_t> rows(static_cast<size_t>(pw / 2) * (ph / 2) * 4);
        for (int y = 0; y < ph; ++y)
          for (int x = 0; x < pw / 2; ++x)
            for (int i = 0; i < 2; ++i)
              rows[(static_cast<size_t>(y / 2) * (pw / 2) + x) * 4 + (y & 1) * 2 + i] =
                  static_cast<uint16_t>(chroma(px + 2 * x, py + y, i));
        OutputSource src;
        src.kind = OutputSource::Kind::PLANES;
        src.luma = Plane(GL_R16_EXT, GL_RED, GL_UNSIGNED_SHORT, w, h, y16.data());
        src.rows = Plane(GL_RGBA16UI, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, pw / 2, ph / 2, rows.data());
        src.planeX = px;
        src.planeY = py;
        src.x0 = x0;
        src.y0 = y0;
        src.x1 = x1;
        src.y1 = y1;
        src.sent = f;
        expect(MeasureOut(e, src, p, pass), "the planes measured and back");
        if (pass.outputCounts.size() == WORDS)
          (affine ? Compare : CompareNear)(pass.outputCounts, ref, ("planes, " + of).c_str());
        const std::array<GLuint, 2> textures{src.luma, src.rows};
        glDeleteTextures(2, textures.data());
      }
      if (after)
        continue; // (the codes that are packed have it already)
      GLuint tex = 0;
      glGenTextures(1, &tex);
      glBindTexture(GL_TEXTURE_2D, tex);
      glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
      std::vector<uint8_t> raster(static_cast<size_t>(w) * h * 4);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
          const unsigned l = luma(x, y);
          const int c = chroma(x & ~1, y, x & 1);
          uint8_t* to = &raster[(static_cast<size_t>(h - 1 - y) * w + x) * 4]; // the first row the bottom
          to[0] = static_cast<uint8_t>(c >> 4);
          to[1] = static_cast<uint8_t>(l >> 4);
          to[2] = static_cast<uint8_t>((c & 15) << 4 | (l & 15));
        }
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, raster.data());
      GLuint fbo = 0;
      glGenFramebuffers(1, &fbo);
      glBindFramebuffer(GL_FRAMEBUFFER, fbo);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
      OutputSource src;
      src.kind = OutputSource::Kind::PACKED;
      src.framebuffer = fbo;
      src.height = h;
      src.x0 = x0;
      src.y0 = y0;
      src.x1 = x1;
      src.y1 = y1;
      src.sent = f;
      // (every row, as the grid of 300 is taken from the 350 of the copy)
      Params full = p;
      full.height = y1 - y0;
      const auto each = Reference(full, [&](int x, int y) { return codes(x0 + NearestOf(x, p.width, x1 - x0), y0 + y); });
      expect(MeasureOut(e, src, full, pass), "the signal measured and back");
      if (pass.outputCounts.size() == WORDS)
        (affine ? Compare : CompareNear)(pass.outputCounts, each, ("the signal, " + of).c_str());
      // copied before the framebuffer goes, and only then
      expect(e.Take(src, full), "the signal taken");
      expect(!e.Count(0.0), "... and not counted where nothing was copied of it");
      expect(e.Take(src, full) && e.Keep(true) && e.Keep(false), "... copied when it leaves");
      glBindFramebuffer(GL_FRAMEBUFFER, fbo);
      glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
      glClear(GL_COLOR_BUFFER_BIT);
      Pass late;
      expect(e.Count(0.0) && Wait(e, late), "... and counted once it is gone");
      if (late.outputCounts.size() == WORDS)
        expect(late.outputCounts == pass.outputCounts, "... the same");
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glDeleteFramebuffers(1, &fbo);
      glDeleteTextures(1, &tex);
    }
}

// (3.0.1) a picture in a texture that stays: read where it is, and copied where something is about to be drawn over it
static void Stays(CEngine& e)
{
  const int w = 512, h = 288;
  const Picture picture = [&](int x, int y) { return Synthetic(x, y, w, h); };
  const Params p = ParamsOf(Pq(), 2, h, 1000.0);
  GLuint tex = 0;
  const GLuint fbo = Framebuffer(tex, GL_RGB10_A2, w, h, true, picture);
  OutputSource src;
  src.framebuffer = fbo;
  src.texture = tex;
  src.topFirst = true;
  src.x1 = w;
  src.y1 = h;
  Pass read, kept;
  const auto ref = Reference(p, picture);
  expect(MeasureOut(e, src, p, read), "a picture that stays: measured where it is");
  if (read.outputCounts.size() == WORDS)
    Compare(read.outputCounts, ref, "a texture");
  expect(e.Take(src, p) && e.Keep(false) && e.Keep(true), "a picture about to be drawn over: copied");
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  expect(e.Count(0.0) && Wait(e, kept) && kept.outputCounts == read.outputCounts, "... and what is drawn after it is not in it");
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
}

int main()
{
  EGLDisplay dpy = EGL_NO_DISPLAY;
  auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, nullptr);
  EGLint major = 0, minor = 0, n = 0;
  EGLConfig cfg;
  const EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  const EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API) ||
      !eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
  {
    std::printf("FAIL: no EGL display of OpenGL ES 3\nFAILED (1)\n");
    return 1;
  }
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
  {
    std::printf("FAIL: no OpenGL ES 3.1 context\nFAILED (1)\n");
    return 1;
  }
  std::printf("GL_RENDERER %s / %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
              reinterpret_cast<const char*>(glGetString(GL_VERSION)));

  expect(CEngine::LiveObjects() == 0 && CEngine::ReservedBytes() == 0, "closed: nothing made, nothing reserved");
  {
    CEngine closed;
    OutputSource out;
    out.x1 = out.y1 = 16;
    expect(!closed.Take(out, ParamsOf(Pq(), 1, 16, 0.0)) && CEngine::LiveObjects() == 0,
           "closed: a frame asks and nothing is made");
  }
  CEngine e;
  std::string why;
  const bool init = e.Init(why);
  expect(init, ("Init: " + why).c_str());
  if (!init)
  {
    std::printf("FAILED (%d)\n", failed);
    return 1;
  }
  std::printf("while open: %d GL objects, %zu bytes\n", CEngine::LiveObjects(), CEngine::ReservedBytes());
  {
    // (3.0) one program for each frame that asks: the three in one frame held a picture of the film up
    bool one = true;
    for (int i = 0; i < 3; ++i)
    {
      const int before = CEngine::LiveObjects();
      one = !e.Ready() && CEngine::LiveObjects() == before + 1 && one;
    }
    const int all = CEngine::LiveObjects();
    e.Ready();
    expect(one && CEngine::LiveObjects() == all, "the programs: one a frame, three of them");
  }
  bool ready = false;
  for (int i = 0; i < 20000 && !ready; ++i)
  {
    ready = e.Ready();
    if (!ready)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  expect(ready, "the programs linked");
  if (ready)
  {
    ClipGeometry();
    Letterbox(e);
    Output(e);
    Sent(e);
    Stays(e);
    Input(e);
    Aside(e);
    Preview(e);
    Timed(e);
    InFlight(e);
    StateKept(e);
  }
  e.Release();
  if (ready)
  {
    // (3.0.1) closed, its programs stay for the next time: who opens it again in the middle of a film waits for none
    expect(CEngine::HasPrograms() && CEngine::LiveObjects() == 4 && CEngine::ReservedBytes() == 0, "closed again: its programs alone");
    CEngine again;
    again.WantSmall();
    expect(again.Init(why) && again.Ready() && CEngine::LiveObjects() > 4, "opened again: ready at once");
    again.Release();
  }
  CEngine::ForgetPrograms();
  expect(CEngine::LiveObjects() == 0 && CEngine::ReservedBytes() == 0, "... and let go: nothing left");
  expect(glGetError() == GL_NO_ERROR, "no GL error");
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
