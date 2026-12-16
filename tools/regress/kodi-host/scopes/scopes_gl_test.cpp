// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// scopes_gl_test.cpp: the GPU side of the video analyser (xbmc/cores/VideoPlayer/VideoRenderers/HadesScopesGL.cpp
// of the Kodi tree) with Mesa's software GPU (EGL surfaceless, OpenGL ES 3.1 compute), held to the reference of
// HadesScopes.h (Accumulate()): a picture of 10 bits in a window's framebuffer (rows from the bottom) copied at its
// own size, the same picture in a framebuffer of 16 bits whose first row is the top (native Dolby Vision's capture),
// a 4K picture sampled to 2048 x 1152 (every sample a pixel of it), and the input from the planes of Y'CbCr (P010,
// and three 8-bit planes); nothing exists before Init() and after Release(), the picture read is left as it was,
// the state of GL is put back, and no more than three passes are in flight. Prints a line per failed check and
// PASSED or FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/HadesScopesGL.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>

#include <chrono>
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
  expect(same(OFF_WAVE + WAVE_COLUMNS * WAVE_LEVELS, OFF_CIE), line);
  std::snprintf(line, sizeof(line), "%s: the clip marks", what);
  expect(same(OFF_CLIP_HIGH, WORDS), line);
  const uint64_t lum = Moved(gpu, ref, OFF_HIST_Y, OFF_HIST_Y + CODES);
  const uint64_t wave = Moved(gpu, ref, OFF_WAVE, OFF_WAVE + WAVE_COLUMNS * WAVE_LEVELS);
  const uint64_t chart = Moved(gpu, ref, OFF_CIE, OFF_CLIP_HIGH);
  std::printf("%s: %u samples; luminance moved %llu, its waveform %llu, chart %llu (of %u)\n", what, total,
              static_cast<unsigned long long>(lum), static_cast<unsigned long long>(wave),
              static_cast<unsigned long long>(chart), ref[W_CIE_TOTAL]);
  std::snprintf(line, sizeof(line), "%s: the luminance and the chart, at most one sample in 2000 elsewhere", what);
  expect(lum * 2000 <= total && wave * 2000 <= total && chart * 2000 <= ref[W_CIE_TOTAL] + 1 &&
             gpu[W_CIE_TOTAL] == ref[W_CIE_TOTAL],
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
  if (!e.MeasureOutput(src, p))
    return false;
  e.Submit(0.0);
  return Wait(e, pass);
}

static Signal Pq()
{
  Signal s;
  s.transfer = Transfer::PQ;
  s.primaries = Primaries::BT2020;
  return s;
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
    expect(e.MeasureOutput(src, p), "a pass in flight");
    e.Submit(0.0);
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
    bool ok = q.outputCounts[W_TOTAL] == 2048u * 1152u;
    for (int g : greys)
      ok = ok && q.outputCounts[OFF_HIST_MAX + g] == 1024u * 576u;
    expect(ok, "4K: 2048 x 1152 samples, a quarter each grey");
    // the top left quarter (100) in the left half of the waveform, the bottom left (700) too
    expect(q.outputCounts[OFF_WAVE + (1u * WAVE_COLUMNS + 10) * WAVE_LEVELS + (100 >> 2)] == 8u * 576u &&
               q.outputCounts[OFF_WAVE + (1u * WAVE_COLUMNS + 10) * WAVE_LEVELS + (700 >> 2)] == 8u * 576u,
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
  const Params p = ParamsOf(Pq(), density, RowsFor(density, w, h), 0.0);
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
  expect(e.MeasureOutput(out, po), "with the output of its frame");
  e.Submit(0.0);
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
  expect(e.MeasureInput(in8, p8) && e.MeasureOutput(out, po), "8-bit planes measured");
  e.Submit(0.0);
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
    e.MeasureOutput(out, p);
    e.Submit(0.0);
  }
  expect(e.Busy() && !e.MeasureOutput(out, p), "three passes in flight at most");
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
  e.MeasureOutput(out, ParamsOf(Pq(), 1, 144, 0.0));
  e.Submit(0.0);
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
    expect(!closed.MeasureOutput(out, ParamsOf(Pq(), 1, 16, 0.0)) && CEngine::LiveObjects() == 0,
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
    Output(e);
    Input(e);
    InFlight(e);
    StateKept(e);
  }
  e.Release();
  expect(CEngine::LiveObjects() == 0 && CEngine::ReservedBytes() == 0, "closed again: nothing left");
  expect(glGetError() == GL_NO_ERROR, "no GL error");
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
