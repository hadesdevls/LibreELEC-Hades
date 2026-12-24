// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Test the active part of the intermediate frame. Do not let identical unused
// pixels on two paths make a reused crop look right when both paths read them.
#include "RepeatedPictureGLES.h"
#include "VideoShaders/ConvolutionKernels.h"
#include "VideoShaders/FilterExtent.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <type_traits>

namespace
{
using Shaders::GLES::CFilterExtent;
constexpr int W = 192, H = 108;
using Image = std::vector<uint32_t>;
struct Crop
{
  const char* name;
  float x, y, w, h;
  int ow, oh;
  bool repeat = true;
};
constexpr Crop cases[] = {{"complete", 0, 0, W, H, 384, 216},
                          {"container-185", 0, 2, W, 104, 384, 208},
                          {"container-239", 0, 14, W, 80, 384, 160},
                          {"sides", 24, 0, 144, H, 288, 216},
                          {"left-eye", 0, 0, 96, H, 192, 216, false},
                          {"right-eye", 96, 0, 96, H, 192, 216, false},
                          {"preview", 8, 4, 176, 100, 132, 75},
                          {"zoom", 7.25f, 4.625f, 174.25f, 96.75f, 384, 216},
                          {"half", 19.75f, 11.75f, 152.5f, 84.5f, 384, 216},
                          {"pan", 16.25f, 10.25f, 152.5f, 84.5f, 384, 216},
                          {"half-below", 11, 8, 168.499f, 91.499f, 384, 216},
                          {"half-above", 11, 8, 168.501f, 91.501f, 384, 216},
                          {"odd", 13, 7, 167, 95, 287, 163},
                          {"field", 0, 0, W, H / 2, 384, 216, false},
                          {"thin", 13, 19, 1, 1, 32, 18},
                          {"single", 13, 19, 0.25f, 0.25f, 16, 9},
                          {"restore", 0, 0, W, H, 384, 216}};
constexpr size_t N = std::size(cases);
std::array<unsigned, N> covered{};
std::array<unsigned, N> rejected{};
void Need(bool ok, const char* at)
{
  if (!ok)
  {
    std::fprintf(stderr, "setup error: %s GL %#x EGL %#x\n", at, glGetError(), eglGetError());
    std::exit(2);
  }
}
struct Context
{
  EGLDisplay display = EGL_NO_DISPLAY;
  EGLContext context = EGL_NO_CONTEXT;
  EGLSurface surface = EGL_NO_SURFACE;
  Context()
  {
    const auto platform = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
        eglGetProcAddress("eglGetPlatformDisplayEXT"));
    Need(platform != nullptr, "platform display");
    display = platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    Need(display != EGL_NO_DISPLAY && eglInitialize(display, nullptr, nullptr), "display");
    const EGLint cfg[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                          EGL_OPENGL_ES3_BIT_KHR, EGL_NONE};
    const EGLint attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLConfig config;
    EGLint n = 0;
    Need(eglBindAPI(EGL_OPENGL_ES_API) && eglChooseConfig(display, cfg, &config, 1, &n) && n == 1,
         "config");
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, attrs);
    surface = eglCreatePbufferSurface(display, config, size);
    Need(surface != EGL_NO_SURFACE && context != EGL_NO_CONTEXT &&
             eglMakeCurrent(display, surface, surface, context),
         "context");
    const auto* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    Need(renderer && std::string(renderer).find("llvmpipe") != std::string::npos, "software rendering");
    std::printf("renderer %s\n", renderer);
    glDisable(GL_DITHER);
    glDisable(GL_BLEND);
  }
  ~Context()
  {
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, context);
    eglDestroySurface(display, surface);
    eglTerminate(display);
  }
};
std::string Read(const std::string& tree, const std::string& name)
{
  std::ifstream in(tree + "/system/shaders/GLES/2.0/" + name);
  std::ostringstream result;
  result << in.rdbuf();
  Need(!result.str().empty(), name.c_str());
  return result.str();
}
GLuint Program(const std::string& vert, const std::string& frag)
{
  GLuint p = glCreateProgram();
  char errors[2048]{};
  for (GLenum stage : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER})
  {
    GLuint shader = glCreateShader(stage);
    const char* src = (stage == GL_VERTEX_SHADER ? vert : frag).c_str();
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok)
      glGetShaderInfoLog(shader, sizeof(errors), nullptr, errors);
    Need(ok, errors);
    glAttachShader(p, shader);
    glDeleteShader(shader);
  }
  glLinkProgram(p);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok)
    glGetProgramInfoLog(p, sizeof(errors), nullptr, errors);
  Need(ok, errors);
  return p;
}
struct Surface
{
  GLuint fbo = 0, tex = 0;
  int w, h;
  GLenum format;
  Surface(int width, int height, GLenum fmt) : w(width), h(height), format(fmt)
  {
    glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, fmt, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &fbo);
    Bind();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    Need(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "target");
  }
  void Bind() const
  {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
  }
  Image Pixels() const
  {
    Bind();
    Image data(w * h);
    glReadPixels(0, 0, w, h, GL_RGBA,
                 format == GL_RGBA8 ? GL_UNSIGNED_BYTE : GL_UNSIGNED_INT_2_10_10_10_REV, data.data());
    Need(glGetError() == GL_NO_ERROR, "pixels");
    return data;
  }
  ~Surface()
  {
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
  }
};
void Draw(GLuint p, float x, float y, float w, float h, float u, float v, float uEnd, float vEnd)
{
  const float pos[][2] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
  const float uv[][2] = {{u, v}, {uEnd, v}, {uEnd, vEnd}, {u, vEnd}};
  const GLubyte strip[] = {0, 1, 3, 2};
  const GLint a = glGetAttribLocation(p, "m_attrpos"), b = glGetAttribLocation(p, "m_attrcord");
  Need(a >= 0 && b >= 0, "locations");
  glVertexAttribPointer(a, 2, GL_FLOAT, GL_FALSE, 0, pos);
  glVertexAttribPointer(b, 2, GL_FLOAT, GL_FALSE, 0, uv);
  glEnableVertexAttribArray(a);
  glEnableVertexAttribArray(b);
  glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, strip);
  glDisableVertexAttribArray(a);
  glDisableVertexAttribArray(b);
  Need(glGetError() == GL_NO_ERROR, "draw");
}
void Start(GLuint p, float w, float h)
{
  const float ortho[] = {2 / w, 0, 0, 0, 0, 2 / h, 0, 0, 0, 0, 1, 0, -1, -1, 0, 1};
  const float identity[] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  glUseProgram(p);
  glUniformMatrix4fv(glGetUniformLocation(p, "m_proj"), 1, GL_FALSE, ortho);
  glUniformMatrix4fv(glGetUniformLocation(p, "m_model"), 1, GL_FALSE, identity);
}
constexpr const char* pattern = R"(
#version 100
precision highp float;
varying vec2 cord;
void main()
{
  vec2 c = floor(cord * vec2(192.0, 108.0));
  float line = mod(c.x, 2.0);
  float row = mod(c.y, 2.0);
  float ring = step(0.5, fract(length(c - vec2(96.0, 54.0)) / 8.0));
  gl_FragColor = vec4(0.22 + vec3(line, row, ring)*0.56, 1.0);
})";
struct Kernel
{
  GLuint p = 0, table = 0, noise = 0;
  bool dither;
  Kernel(const std::string& tree, int size, bool quantized) : dither(quantized)
  {
    const std::string name = size == 4 ? "gles_convolution-4x4.frag" : "gles_convolution-6x6.frag";
    std::string shader = Read(tree, name);
    const auto* defines =
        dither ? "#define XBMC_DITHER\n#define KODI_CLAMP_OUTPUT\n" : "#define HAS_FLOAT_TEXTURE\n";
    shader.insert(shader.find('\n', shader.find("#version")) + 1, defines);
    shader.insert(shader.find("void main()"), Read(tree, "gles_dither_uniforms.frag"));
    shader.insert(shader.find("gl_FragColor"), Read(tree, "gles_dither_body.frag"));
    p = Program(Read(tree, "gles_videofilter.vert"), shader);
    CConvolutionKernel kernel(size == 4 ? VS_SCALINGMETHOD_LANCZOS2 : VS_SCALINGMETHOD_LANCZOS3, 256);
    glGenTextures(1, &table);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, table);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (dither)
    {
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                   kernel.GetUint8Pixels());
      // A fixed ordered pattern, so every showing uses the same offsets at the same places.
      std::array<float, 64> data;
      for (int i = 0; i < 64; ++i)
        data[i] = float((i * 23) % 64) / (16 * 64);
      glGenTextures(1, &noise);
      glActiveTexture(GL_TEXTURE3);
      glBindTexture(GL_TEXTURE_2D, noise);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, 8, 8, 0, GL_RED, GL_FLOAT, data.data());
    }
    else
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 256, 1, 0, GL_RGBA, GL_FLOAT, kernel.GetFloatPixels());
    Need(glGetError() == GL_NO_ERROR, "table");
    glActiveTexture(GL_TEXTURE0);
  }
  ~Kernel()
  {
    glDeleteTextures(1, &noise);
    glDeleteTextures(1, &table);
    glDeleteProgram(p);
  }
};
struct Delta
{
  int pixels = 0, peak = 0, interior = 0;
};
Delta Compare(const Crop& c, const Image& a, const Image& b, int bits)
{
  Delta d;
  for (int k = 0; k < c.ow * c.oh; ++k)
    if (a[k] != b[k])
    {
      d.pixels++;
      int x = k % c.ow, y = k / c.ow;
      if ((x + 0.5f) * c.w / c.ow < c.w - 4 && (y + 0.5f) * c.h / c.oh < c.h - 4)
        d.interior++;
      for (int channel = 0; channel < 3; ++channel)
      {
        int mask = (1 << bits) - 1;
        int diff =
            std::abs(int((a[k] >> (bits * channel)) & mask) - int((b[k] >> (bits * channel)) & mask));
        d.peak = std::max(d.peak, diff);
      }
    }
  return d;
}

// Leave the allocation fixed while changing the part of the picture that is
// shown. The first pass writes stripes and rings at known source positions.
template <typename Component>
void Test(size_t index, int taps, int bits, GLuint first, const Kernel& k, const Kernel& reference,
          KODI::REPEAT::CRepeatCopyGLES& copy, Surface& fbo)
{
  const auto& c = cases[index];
  using Pixel = std::array<Component, 4>;
  static_assert(sizeof(Pixel) == 4 * sizeof(Component));
  using Samples = std::vector<Pixel>;
  constexpr GLenum component = std::is_same_v<Component, float> ? GL_FLOAT : GL_UNSIGNED_BYTE;
  auto read = [&]()
  {
    fbo.Bind();
    Samples data(W * H);
    glReadPixels(0, 0, W, H, GL_RGBA, component, data.data());
    Need(glGetError() == GL_NO_ERROR, "first pass");
    return data;
  };
  Surface win(c.ow, c.oh, bits == 8 ? GL_RGBA8 : GL_RGB10_A2);
  const float u = c.x / W, v = c.y / H, uEnd = (c.x + c.w) / W, vEnd = (c.y + c.h) / H;
  const float w = (uEnd - u) * W, h = (vEnd - v) * H;
  const int aw = std::max(1L, std::lround(w)), ah = std::max(1L, std::lround(h));
  const CFilterExtent width(w), height(h);
  auto source = [&](float filler)
  {
    fbo.Bind();
    glClearColor(filler, filler, filler, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    Start(first, W, H);
    Draw(first, 0, 0, width.Span(), height.Span(), u, v, width.End(u, uEnd), height.End(v, vEnd));
    return read();
  };
  auto scale = [&](const Kernel& kernel, bool bounded)
  {
    const auto p = kernel.p;
    win.Bind();
    Start(p, win.w, win.h);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, kernel.table);
    if (kernel.dither)
    {
      glActiveTexture(GL_TEXTURE3);
      glBindTexture(GL_TEXTURE_2D, kernel.noise);
      glUniform1f(glGetUniformLocation(p, "m_ditherEnabled"), 1.0f);
      glUniform1i(glGetUniformLocation(p, "m_dither"), 3);
      glUniform1f(glGetUniformLocation(p, "m_ditherquant"), float((1 << bits) - 1));
      glUniform2f(glGetUniformLocation(p, "m_dithersize"), 8, 8);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, fbo.tex);
    glUniform1i(glGetUniformLocation(p, "img"), 0);
    glUniform1i(glGetUniformLocation(p, "kernelTex"), 2);
    glUniform1f(glGetUniformLocation(p, "m_alpha"), 1);
    glUniform2f(glGetUniformLocation(p, "stepxy"), 1.0f / W, 1.0f / H);
    glUniform2f(glGetUniformLocation(p, "m_padding"),
                bounded ? CFilterExtent::Padding(w, W, 1.f / W) : 0.0f,
                bounded ? CFilterExtent::Padding(h, H, 1.f / H) : 0.0f);
    Draw(p, 0, 0, c.ow, c.oh, 0, 0, w / W, h / H);
    return win.Pixels();
  };
  KODI::REPEAT::RepeatKey key;
  key.picture = 1;
  key.rect = {0, 0, win.w, win.h};
  key.inputs.Add(c.x).Add(c.y).Add(c.x + c.w).Add(c.y + c.h);
  key.format = KODI::REPEAT::CRepeatCopyGLES::KeptFormat();
  Need(key.format == win.format, "format");
  if (c.repeat)
    Need(!copy.Restore(key), "changed crop");
  else
    copy.Drop();

  const Samples packed = source(0);
  const Image a = scale(k, true);
  bool reuse = true;
  if (c.repeat)
  {
    Need(copy.Keep(key), "keep");
    for (int i = 0; i < 2; ++i)
    {
      // Two lines over the picture must never come back with the video.
      win.Bind();
      glEnable(GL_SCISSOR_TEST);
      glScissor(0, i * 2, win.w, 2);
      glClearColor(1, 0, 1, 1);
      glClear(GL_COLOR_BUFFER_BIT);
      glDisable(GL_SCISSOR_TEST);
      Need(win.Pixels() != a, "overlay");
      reuse &= copy.Restore(key) && win.Pixels() == a && read() == packed;
    }
    win.Bind();
    auto moved = key;
    moved.inputs.Clear();
    moved.inputs.Add(c.x + .25f).Add(c.y).Add(c.x + c.w + .25f).Add(c.y + c.h);
    reuse &= !copy.Restore(moved);
    auto next = key;
    ++next.picture;
    reuse &= !copy.Restore(next);
  }
  const Samples other = source(1);
  const Image b = scale(k, true);

  // Independent reference: fill the unused texture with copies of the
  // last column and row, then sample without a shader limit.
  int missing = 0, phase = 0;
  Samples edge(W * H);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
    {
      const int i = y * W + x;
      if (x < aw && y < ah)
      {
        missing += packed[i][3] == 0 || packed[i] != other[i];
        const int rx = int(c.x + x + 0.5f * std::min(1.0f, c.w));
        const int ry = int(c.y + y + 0.5f * std::min(1.0f, c.h));
        constexpr float middle = component == GL_FLOAT ? 0.5f : 127.0f;
        phase += (packed[i][0] > middle) != (rx % 2 == 1) || (packed[i][1] > middle) != (ry % 2 == 1);
      }
      edge[i] = packed[std::min(y, ah - 1) * W + std::min(x, aw - 1)];
    }
  glBindTexture(GL_TEXTURE_2D, fbo.tex);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, component, edge.data());
  const Image expected = scale(reference, false);
  const Delta guard = Compare(c, a, b, bits), border = Compare(c, a, expected, bits);
  const bool ok = !guard.pixels && !border.pixels && !missing && !phase && reuse;
  const unsigned feature = (taps == 6 ? 4u : 0u) | (bits == 10 ? 2u : 0u) | unsigned(k.dither);
  const unsigned mask = 1u << feature;
  Need(!(covered[index] & mask), "duplicate coverage");
  covered[index] |= mask;
  if (!ok)
    rejected[index] |= mask;
  std::printf("detail %s %d %d %d %s drawn=%dx%d guard=%d/%d border=%d/%d interior=%d missing=%d "
              "phase=%d reuse=%d\n",
              ok ? "ok" : "FAIL", taps, bits, k.dither, c.name, aw, ah, guard.pixels, guard.peak,
              border.pixels, border.peak, guard.interior + border.interior, missing, phase, reuse);
}
} // namespace
int main(int argc, char** argv)
{
  if (argc != 2)
    return 2;
  Context ctx;
  const std::string tree = argv[1];
  GLuint first = Program(Read(tree, "gles_videofilter.vert"), pattern);
  for (int taps : {4, 6})
    for (bool dither : {false, true})
    {
      Kernel kernel(tree, taps, dither);
      Kernel reference(tree, taps, dither);
      for (int bits : {8, 10})
      {
        Surface fbo(W, H, dither ? GL_RGBA16F : GL_RGBA8);
        KODI::REPEAT::CRepeatCopyGLES copy;
        int held = 0;
        for (size_t i = 0; i < N; ++i)
        {
          if (dither)
            Test<float>(i, taps, bits, first, kernel, reference, copy, fbo);
          else
            Test<uint8_t>(i, taps, bits, first, kernel, reference, copy, fbo);
          held += cases[i].repeat;
        }
        Need(int(copy.Kept()) == held && int(copy.Restored()) == held * 2, "reuse count");
      }
    }
  glDeleteProgram(first);
  glUseProgram(0);
  int failures = 0;
  for (size_t i = 0; i < N; ++i)
  {
    Need(covered[i] == 0xff, "all eight paths");
    failures += rejected[i] != 0;
    std::printf("%s: %zu %s\n", rejected[i] ? "FAIL" : "ok", i + 1, cases[i].name);
  }
  std::printf("CROP-GL %zu cases, 8 paths each, %d failed\n", N, failures);
  return failures != 0;
}
