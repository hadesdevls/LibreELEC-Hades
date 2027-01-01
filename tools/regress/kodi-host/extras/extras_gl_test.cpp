/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades: what a picture is given besides being drawn as it is, on the software GPU, with the code of a tree
 * (VideoRenderers/PictureExtrasGLES.cpp over tools/dvbridge/dvbridge_gl_deband.c and dvbridge_gl_pack.c):
 *  1. the bands of an 8-bit picture (CExtrasGLES::Smooth()), in the three ways that Kodi has its planes, at an odd size:
 *     a slow ramp rounded to 8 bits comes out nearer to the ramp, no sample ever more than half a code from its own (so
 *     that rounding gives the video back), and a flat plane, an edge, a texture, grain and an ordered dither of one code
 *     come out as they went in, to the last of 16 bits; planes of another size are refused; nothing of the GL state is
 *     changed; a picture asked for again is not drawn again; and what is drawn a strip at a time for its time (Try())
 *     is the same, sample for sample, while nothing says that a picture is there;
 *  2. the sharpness (Begin(), End()) against a model computed here in double precision: each pixel away from the mean of
 *     the 3 x 3 around it by its luma, under the level of grain not at all, never past the lightest and the darkest of the
 *     nine, the three channels by the same amount; nothing outside the picture is read or written; it is refused while
 *     blending; and dithered to fewer levels, the mean of a flat picture is kept and each pixel has one of those levels;
 *  3. a copier that has sharpened copies afterwards without it, byte for byte as one that never did.
 * usage: extras_gl_test       (EGL surfaceless, OpenGL ES 3; each failure prints FAIL; the last line says EXTRAS-GL
 * PASSED or FAILED)
 */
#include "PictureExtrasGLES.h"

#include "system_gl.h"

#ifndef GL_RGBA16_EXT
#define GL_RGBA16_EXT 0x805B
#endif

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

extern "C"
{
#include "dvbridge_gl_pack.h"
}

using KODI::PICTURE_EXTRAS::CExtrasGLES;

namespace
{
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

bool Context()
{
  const auto get =
      reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  const EGLDisplay dpy = get ? get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
  const EGLint config[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  const EGLint three[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLConfig cfg;
  EGLint n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_ES_API) ||
      !eglChooseConfig(dpy, config, &cfg, 1, &n) || n < 1)
    return false;
  const EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, three);
  const EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, size);
  return ctx != EGL_NO_CONTEXT && pb != EGL_NO_SURFACE && eglMakeCurrent(dpy, pb, pb, ctx);
}

GLuint Program(const char* fragment)
{
  const char* vertex = "#version 300 es\nvoid main() { vec2 p = vec2(float((gl_VertexID & 1) << 2) - 1.0, "
                       "float((gl_VertexID & 2) << 1) - 1.0); gl_Position = vec4(p, 0.0, 1.0); }\n";
  const GLuint program = glCreateProgram();
  for (const auto& [type, source] : {std::pair<GLenum, const char*>{GL_VERTEX_SHADER, vertex}, {GL_FRAGMENT_SHADER, fragment}})
  {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    glAttachShader(program, shader);
    glDeleteShader(shader);
  }
  glLinkProgram(program);
  GLint ok = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  Check(ok != 0, "a shader of the test links");
  return program;
}

struct Target
{
  GLuint texture = 0, framebuffer = 0;
  int w, h;
  Target(GLenum format, int width, int height) : w(width), h(height)
  {
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "a framebuffer of the test");
  }
  ~Target()
  {
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &texture);
  }
};

// a texture as a shader of Kodi reads it
std::vector<float> AsRead(GLuint texture, int w, int h)
{
  static const GLuint program = Program("#version 300 es\nprecision highp float; uniform highp sampler2D t; out vec4 c;\n"
                                        "void main() { c = texelFetch(t, ivec2(gl_FragCoord.xy), 0); }\n");
  Target to(GL_RGBA32F, w, h);
  glViewport(0, 0, w, h);
  glDisable(GL_BLEND);
  glDisable(GL_SCISSOR_TEST);
  glUseProgram(program);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, texture);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  std::vector<float> v(static_cast<size_t>(w) * h * 4);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, v.data());
  return v;
}
std::vector<float> AsRead(const Target& t)
{
  return AsRead(t.texture, t.w, t.h);
}

// ---------------------------------------------------------------------------------------------- the bands
constexpr int W = 333, H = 187, CW = (W + 1) / 2, CH = (H + 1) / 2;
using Plane = std::vector<uint8_t>;
using Code = std::function<double(int, int)>; //!< of a plane, before it is rounded

Plane Rounded(const Code& code, int w, int h)
{
  Plane p(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      p[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(std::lround(code(x, y)));
  return p;
}

GLuint Texture(GLenum internal, GLenum format, int w, int h, const void* data)
{
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internal), w, h, 0, format, GL_UNSIGNED_BYTE, data);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return t;
}

enum class Layout
{
  YV12, //!< CLinuxRendererGLES::CreateYV12Texture(): Cr in the alpha of a plane of its own
  NV12, //!< CreateNV12Texture(): Cb and Cr in luminance and alpha
  RG, //!< the planes of VAAPI: GL_R8 and GL_RG8
};
const char* const LAYOUTS[] = {"YV12", "NV12", "R8 and RG8"};

// what comes out of a picture of these planes, as Kodi's shaders read it: Y, Cb, Cr in codes of 65535
bool Smoothed(CExtrasGLES& extras, Layout l, const Plane (&in)[3], std::vector<float> (&out)[3], uint64_t picture = 0, unsigned int parts = 0)
{
  std::array<CExtrasGLES::Plane, 3> planes{};
  std::vector<uint8_t> both;
  for (size_t i = 0; i < in[1].size(); ++i)
  {
    both.push_back(in[1][i]);
    both.push_back(in[2][i]);
  }
  GLuint t[3] = {};
  const bool planar = l == Layout::YV12;
  if (l == Layout::RG)
  {
    t[0] = Texture(GL_R8, GL_RED, W, H, in[0].data());
    t[1] = Texture(GL_RG8, GL_RG, CW, CH, both.data());
  }
  else
  {
    t[0] = Texture(GL_LUMINANCE, GL_LUMINANCE, W, H, in[0].data());
    t[1] = planar ? Texture(GL_LUMINANCE, GL_LUMINANCE, CW, CH, in[1].data())
                  : Texture(GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, CW, CH, both.data());
    if (planar)
      t[2] = Texture(GL_ALPHA, GL_ALPHA, CW, CH, in[2].data());
  }
  planes[0] = {t[0], W, H};
  planes[1] = {t[1], CW, CH};
  planes[2] = {t[2], CW, CH};
  bool ok = parts != 0 || extras.Smooth(picture, W, H, planes, planar, l != Layout::RG);
  for (unsigned int part = 0; ok && part < parts; ++part)
    ok = extras.Try(W, H, planes, planar, l != Layout::RG, parts, part, 1);
  for (int p = 0; ok && p < 3; ++p)
  {
    const auto& plane = extras.Smoothed(p);
    Check(plane.width == (p ? CW : W) && plane.height == (p ? CH : H), "a plane given back has the size of its own");
    const std::vector<float> read = AsRead(plane.texture, plane.width, plane.height);
    // (the channel that gles_yuv2rgb_basic.frag reads, by the layout)
    const int channel = l == Layout::RG ? (p == 2 ? 1 : 0) : p == 2 ? 3 : 1;
    out[p].clear();
    for (size_t i = 0; i < read.size() / 4; ++i)
      out[p].push_back(static_cast<float>(std::lround(read[4 * i + channel] * 65535)));
  }
  glDeleteTextures(3, t);
  return ok;
}

void TestBands()
{
  CExtrasGLES extras;
  unsigned int seed = 5;
  const auto random = [&seed]
  {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<double>((seed >> 8) & 0xffff) / 65535.0;
  };
  struct Case
  {
    const char* name;
    Code code;
    bool ramp;
  };
  const Case cases[] = {
      {"a slow ramp", [](int x, int y) { return 60 + 0.05 * x + 0.011 * y; }, true},
      {"a ramp aslant", [](int x, int y) { return 90 + 0.031 * x - 0.043 * y; }, true},
      {"flat", [](int, int) { return 77.0; }, false},
      {"an edge", [](int x, int y) { return 3 * x + y < 420 ? 100.0 : 140.0; }, false},
      {"a small edge", [](int x, int) { return x < 90 ? 100.0 : 102.0; }, false},
      {"grain", [&random](int, int) { return 60 + 12 * random(); }, false},
      {"texture", [](int x, int y) { return 120 + 20 * std::sin(x * 1.1 + y * 0.3) + 9 * std::cos(y * 0.9); }, false},
      {"an ordered dither", [](int x, int y) { return 50.0 + ((x + y) & 1); }, false},
  };
  for (const Layout l : {Layout::YV12, Layout::NV12, Layout::RG})
    for (const Case& c : cases)
    {
      const std::string what = std::string(LAYOUTS[static_cast<int>(l)]) + ", " + c.name + ": ";
      // (the chroma: the same turned over, and the same moved, so that one is never read for another)
      const Code cb = [&c](int x, int y) { return 200 - c.code(2 * x, 2 * y); };
      const Code cr = [&c](int x, int y) { return 20 + c.code(2 * x, 2 * y); };
      const Plane in[3] = {Rounded(c.code, W, H), Rounded(cb, CW, CH), Rounded(cr, CW, CH)};
      std::vector<float> out[3];
      if (!Smoothed(extras, l, in, out))
      {
        Check(false, what + "not drawn");
        continue;
      }
      const Code* codes[3] = {&c.code, &cb, &cr};
      for (int p = 0; p < 3; ++p)
      {
        const int w = p ? CW : W;
        double most = 0, before = 0, after = 0;
        size_t moved = 0;
        for (size_t i = 0; i < in[p].size(); ++i)
        {
          const double own = in[p][i], now = static_cast<double>(out[p][i]) / 257.0;
          most = std::max(most, std::fabs(now - own));
          moved += out[p][i] != in[p][i] * 257.0f ? 1 : 0;
          if (c.ramp)
          {
            const double truth = (*codes[p])(static_cast<int>(i % w), static_cast<int>(i / w));
            before += (own - truth) * (own - truth);
            after += (now - truth) * (now - truth);
          }
        }
        const std::string which = what + "plane " + std::to_string(p);
        Check(most < 0.4999, which + " goes " + std::to_string(most) + " of a code from its own");
        if (c.ramp)
          Check(std::sqrt(after / before) < (p ? 0.75 : 0.6), which + " is " + std::to_string(std::sqrt(after / before)) +
                                                     " times as far from the ramp as before");
        else
          Check(moved == 0, which + ": " + std::to_string(moved) + " samples changed");
      }
      // the same a strip at a time, with every lookup made (no lookup of these pictures is followed by one that a stop
      // would have left out: only then are the random numbers after it others)
      const Plane none[3] = {Plane(W * H, 9), Plane(CW * CH, 9), Plane(CW * CH, 9)};
      std::vector<float> strips[3];
      for (const unsigned int parts : {1u, 32u})
      {
        Check(Smoothed(extras, l, none, strips, 5) && Smoothed(extras, l, in, strips, 0, parts) && !extras.Has(5) &&
                  strips[0] == out[0] && strips[1] == out[1] && strips[2] == out[2],
              what + "in " + std::to_string(parts) + " strips, the same samples");
      }
    }

  // the two channels of one texture with nothing in common: what ends in one goes on in the other
  for (const Layout l : {Layout::YV12, Layout::NV12, Layout::RG})
    for (const int ramp : {1, 2})
    {
      const Code slow = [&cases](int x, int y) { return cases[1].code(2 * x, 2 * y); };
      const Plane bands = Rounded(slow, CW, CH), grain = Rounded(cases[5].code, CW, CH);
      const Plane in[3] = {Rounded(cases[2].code, W, H), ramp == 1 ? bands : grain, ramp == 2 ? bands : grain};
      const std::string what = std::string(LAYOUTS[static_cast<int>(l)]) + ", a ramp in " + (ramp == 1 ? "Cb" : "Cr") + " only: ";
      std::vector<float> out[3];
      if (!Smoothed(extras, l, in, out))
      {
        Check(false, what + "not drawn");
        continue;
      }
      double before = 0, after = 0;
      size_t moved = 0;
      for (size_t i = 0; i < bands.size(); ++i)
      {
        const double truth = slow(static_cast<int>(i % CW), static_cast<int>(i / CW));
        const double now = static_cast<double>(out[ramp][i]) / 257.0;
        before += (bands[i] - truth) * (bands[i] - truth);
        after += (now - truth) * (now - truth);
        moved += out[3 - ramp][i] != grain[i] * 257.0f ? 1 : 0;
      }
      Check(std::sqrt(after / before) < 0.75, what + std::to_string(std::sqrt(after / before)) + " times as far from it as before");
      Check(moved == 0, what + std::to_string(moved) + " samples of the grain changed");
    }

  // a picture asked for again; planes of another size; the state
  const Plane in[3] = {Rounded(cases[0].code, W, H), Rounded(cases[0].code, CW, CH), Rounded(cases[0].code, CW, CH)};
  const Plane other[3] = {Rounded(cases[2].code, W, H), Rounded(cases[2].code, CW, CH), Rounded(cases[2].code, CW, CH)};
  std::vector<float> a[3], b[3];
  Check(Smoothed(extras, Layout::NV12, in, a, 7) && extras.Has(7) && !extras.Has(0) && !extras.Has(8), "picture 7 is there");
  Check(Smoothed(extras, Layout::NV12, other, b, 7) && a[0] == b[0], "asked for again, it is not drawn again");
  Check(Smoothed(extras, Layout::NV12, other, b, 8) && a[0] != b[0] && extras.Has(8), "the next one is");
  const GLuint small = Texture(GL_LUMINANCE, GL_LUMINANCE, 64, 64, in[0].data());
  const GLuint program = Program("#version 300 es\nprecision highp float; out vec4 c; void main() { c = vec4(1.0); }\n");
  glUseProgram(program);
  glEnable(GL_BLEND);
  glEnable(GL_SCISSOR_TEST);
  glScissor(3, 4, 5, 6);
  glViewport(1, 2, 30, 40);
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, small);
  glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
  const GLuint planes[2] = {Texture(GL_LUMINANCE, GL_LUMINANCE, W, H, in[0].data()),
                            Texture(GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, CW, CH / 2, in[0].data())};
  glBindTexture(GL_TEXTURE_2D, small);
  const std::array<CExtrasGLES::Plane, 3> given{{{planes[0], W, H}, {planes[1], CW, CH}, {}}};
  Check(extras.Smooth(9, W, H, given, false, true) && extras.Try(W, H, given, false, true, 32, 29, 3),
        "drawn, and tried, with a state of its own set");
  GLint v[4], value = 0;
  GLboolean mask[4];
  glGetIntegerv(GL_VIEWPORT, v);
  bool kept = v[0] == 1 && v[1] == 2 && v[2] == 30 && v[3] == 40;
  glGetIntegerv(GL_SCISSOR_BOX, v);
  kept = kept && v[0] == 3 && v[3] == 6 && glIsEnabled(GL_BLEND) && glIsEnabled(GL_SCISSOR_TEST);
  glGetIntegerv(GL_CURRENT_PROGRAM, &value);
  kept = kept && value == static_cast<GLint>(program);
  glGetIntegerv(GL_ACTIVE_TEXTURE, &value);
  kept = kept && value == GL_TEXTURE2;
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &value);
  kept = kept && value == static_cast<GLint>(small);
  glGetBooleanv(GL_COLOR_WRITEMASK, mask);
  kept = kept && mask[0] && !mask[1] && mask[2] && !mask[3];
  Check(kept, "the GL state of who asks is as it was");
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glDisable(GL_BLEND);
  glDisable(GL_SCISSOR_TEST);
  glActiveTexture(GL_TEXTURE0);
  CExtrasGLES refuses;
  const std::array<CExtrasGLES::Plane, 3> wrong{{{small, 64, 64}, {small, 64, 64}, {}}};
  Check(!refuses.Smooth(1, 64, 64, wrong, false, true) && refuses.SmoothFailed() && !refuses.Has(1),
        "chroma that is not half the size is refused");
  glDeleteTextures(1, &small);
  glDeleteTextures(2, planes);
  glDeleteProgram(program);
}

// ---------------------------------------------------------------------------------------------- the sharpness
constexpr int WW = 400, WH = 220; // the window
constexpr int PX = 37, PY = 21, PW = 300, PH = 160; // where the picture is in it, from its lower corner

using Rgb = std::array<double, 3>;
std::vector<Rgb> Picture(int kind)
{
  std::vector<Rgb> p;
  unsigned int seed = 11;
  const auto random = [&seed]
  {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<double>((seed >> 8) & 0xffff) / 65535.0;
  };
  for (int y = 0; y < PH; ++y)
    for (int x = 0; x < PW; ++x)
    {
      Rgb c{};
      if (kind == 0) // anything
        c = {random(), random(), random()};
      else if (kind == 1) // soft edges in colour, and fine detail
      {
        const double s = 1 / (1 + std::exp(-(x + 0.5 * y - 150) / 1.5)), d = 0.03 * std::sin(x * 1.3) * std::sin(y * 1.1);
        c = {0.2 + 0.6 * s + d, 0.7 - 0.4 * s + d, 0.3 + 0.1 * s + d};
      }
      else // grain under the level, on a flat ground
      {
        const double g = 0.5 + 0.35 / 255 * (2 * random() - 1);
        c = {g, g, g};
      }
      for (double& v : c)
        v = std::lround(v * 65535) / 65535.0;
      p.push_back(c);
    }
  return p;
}

const std::array<float, 3> LUMA{0.2126f, 0.7152f, 0.0722f};
double Y(const Rgb& c)
{
  return static_cast<double>(LUMA[0]) * c[0] + static_cast<double>(LUMA[1]) * c[1] + static_cast<double>(LUMA[2]) * c[2];
}

struct Around
{
  double low = 9, high = -9, detail = 0;
};
Around At(const std::vector<Rgb>& p, int x, int y)
{
  Around a;
  double sum = 0, weight = 0;
  for (int j = -1; j <= 1; ++j)
    for (int i = -1; i <= 1; ++i)
    {
      const double q = Y(p[static_cast<size_t>(std::clamp(y + j, 0, PH - 1)) * PW + std::clamp(x + i, 0, PW - 1)]);
      const double w = std::exp(-(i * i + j * j) / 2.0);
      a.low = std::min(a.low, q);
      a.high = std::max(a.high, q);
      sum += q * w;
      weight += w;
    }
  a.detail = Y(p[static_cast<size_t>(y) * PW + x]) - sum / weight;
  return a;
}

// the picture drawn where it goes in the window, by a program that a caller may bind
void DrawPicture(const std::vector<Rgb>& picture)
{
  static const GLuint program =
      Program("#version 300 es\nprecision highp float; uniform highp sampler2D t; uniform ivec4 at; out vec4 c;\n"
              "void main() { ivec2 p = ivec2(gl_FragCoord.xy) - at.xy;\n"
              "  if (p.x < 0 || p.y < 0 || p.x >= at.z || p.y >= at.w) discard; c = texelFetch(t, p, 0); }\n");
  std::vector<float> data;
  for (const Rgb& c : picture)
    for (int i = 0; i < 4; ++i)
      data.push_back(i < 3 ? static_cast<float>(c[i]) : 1.0f);
  GLuint t = 0;
  glGenTextures(1, &t);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, PW, PH, 0, GL_RGBA, GL_FLOAT, data.data());
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glUseProgram(program);
  glUniform4i(glGetUniformLocation(program, "at"), PX, PY, PW, PH);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glBindTexture(GL_TEXTURE_2D, 0);
  glDeleteTextures(1, &t);
}

const float X4[4] = {PX, PX + PW, PX + PW, PX}, Y4[4] = {PY, PY, PY + PH, PY + PH};

void Fill(const Target& window)
{
  glBindFramebuffer(GL_FRAMEBUFFER, window.framebuffer);
  glViewport(0, 0, WW, WH);
  glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
}

void TestSharpness()
{
  CExtrasGLES extras;
  Target window(GL_RGBA16_EXT, WW, WH);
  for (int kind = 0; kind < 3; ++kind)
    for (const float strength : {0.3f, 1.0f})
    {
      const std::string what = std::string(kind == 0 ? "noise" : kind == 1 ? "edges and detail" : "faint grain") + " at " +
                               std::to_string(strength).substr(0, 3) + ": ";
      const std::vector<Rgb> picture = Picture(kind);
      Fill(window);
      Check(extras.Begin(), what + "begun");
      DrawPicture(picture);
      Check(extras.End(X4, Y4, strength, LUMA, 0.0f), what + "copied");
      GLint bound = 0;
      glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &bound);
      Check(bound == static_cast<GLint>(window.framebuffer), what + "the framebuffer of before is bound again");
      const std::vector<float> out = AsRead(window);
      double worst = 0, past = 0, apart = 0, change = 0;
      bool outside = true;
      for (int y = 0; y < WH; ++y)
        for (int x = 0; x < WW; ++x)
        {
          const float* o = &out[(static_cast<size_t>(y) * WW + x) * 4];
          const int px = x - PX, py = y - PY;
          if (px < 0 || py < 0 || px >= PW || py >= PH)
          {
            outside = outside && std::fabs(o[0] - 0.25f) < 1e-5f && std::fabs(o[1] - 0.5f) < 1e-5f &&
                      std::fabs(o[2] - 0.75f) < 1e-5f;
            continue;
          }
          const Rgb& c = picture[static_cast<size_t>(py) * PW + px];
          const Around a = At(picture, px, py);
          const double noise = 1.5 / 255;
          const double part = std::clamp((std::fabs(a.detail) - 0.5 * noise) / (1.5 * noise), 0.0, 1.0);
          const double step = std::clamp(Y(c) + static_cast<double>(strength) * a.detail * part, a.low, a.high) - Y(c);
          Rgb now{};
          bool held = false;
          for (int i = 0; i < 3; ++i)
          {
            now[i] = static_cast<double>(o[i]);
            worst = std::max(worst, std::fabs(now[i] - std::clamp(c[i] + step, 0.0, 1.0)));
            held = held || c[i] + step < 0 || c[i] + step > 1;
            change = std::max(change, std::fabs(now[i] - c[i]));
          }
          if (!held)
          {
            past = std::max({past, Y(now) - a.high, a.low - Y(now)});
            apart = std::max(apart, std::fabs((now[0] - c[0]) - (now[2] - c[2])));
          }
        }
      Check(worst < 6e-5, what + std::to_string(worst) + " from the model at most");
      Check(past < 3e-5, what + "never past the lightest and the darkest around a pixel (" + std::to_string(past) + ")");
      Check(apart < 6e-5, what + "the three channels take the same step");
      Check(outside, what + "nothing is written outside the picture");
      Check(kind == 2 ? change < 3e-5 : change > 0.004, what + "changed by " + std::to_string(change * 255) + " codes at most");
    }
  // not while blending: nothing changed
  Fill(window);
  glEnable(GL_BLEND);
  Check(!extras.Begin() && !extras.SharpenFailed(), "refused while it blends, and asked again after");
  glDisable(GL_BLEND);
  // dithered to the 8 bits of a link, in the scale of a window of 10
  Target ten(GL_RGB10_A2, WW, WH);
  std::vector<Rgb> flat(static_cast<size_t>(PW) * PH, Rgb{0.4567, 0.31, 0.9});
  Fill(ten);
  Check(extras.Begin(), "begun into 10 bits");
  DrawPicture(flat);
  Check(extras.End(X4, Y4, 0.5f, LUMA, 1023.0f / 4), "copied into 10 bits");
  const std::vector<float> out = AsRead(ten);
  double sum[3] = {};
  bool levels = true;
  for (int y = PY; y < PY + PH; ++y)
    for (int x = PX; x < PX + PW; ++x)
      for (int i = 0; i < 3; ++i)
      {
        const float v = out[(static_cast<size_t>(y) * WW + x) * 4 + i];
        sum[i] += static_cast<double>(v);
        levels = levels && std::lround(v * 1023) % 4 == 0;
      }
  bool mean = true;
  for (int i = 0; i < 3; ++i)
    mean = mean && std::fabs(sum[i] / (PW * PH) - flat[0][i]) < 0.02 / 255;
  Check(levels, "each pixel has a code whose two lower bits, which the link drops, are 0");
  Check(mean, "and their mean is the picture's");
}

void TestCopierBack()
{
  const std::vector<Rgb> picture = Picture(1);
  Target from(GL_RGBA16F, WW, WH);
  Fill(from);
  DrawPicture(picture);
  std::vector<float> out[2];
  for (int i = 0; i < 2; ++i)
  {
    dvbridge_gl_copier* copier = dvbridge_gl_copier_create();
    Target to(GL_RGBA8, WW, WH);
    if (i == 1)
    {
      dvbridge_gl_copier_sharpen(copier, 1.0f, LUMA.data());
      dvbridge_gl_copier_levels(copier, 63.0f);
      Check(dvbridge_gl_copier_sharpens(copier) &&
                dvbridge_gl_copy(copier, from.texture, to.framebuffer, WW, WH, 0, 0, WW, WH, false, false),
            "a copy that sharpens");
      const std::vector<float> sharp = AsRead(to);
      Check(sharp != out[0], "... is another picture");
      dvbridge_gl_copier_sharpen(copier, 0.0f, LUMA.data());
      dvbridge_gl_copier_levels(copier, 0.0f);
      Check(!dvbridge_gl_copier_sharpens(copier), "strength 0 is none");
    }
    Check(dvbridge_gl_copy(copier, from.texture, to.framebuffer, WW, WH, 0, 0, WW, WH, false, false), "a copy");
    out[i] = AsRead(to);
    dvbridge_gl_copier_destroy(copier);
  }
  Check(out[0] == out[1], "and the copy after it is that of a copier that never sharpened");
}
} // namespace

int main()
{
  if (!Context())
  {
    std::printf("FAIL: no OpenGL ES 3 context\nEXTRAS-GL FAILED\n");
    return 1;
  }
  std::printf("GL_RENDERER %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
  TestBands();
  TestSharpness();
  TestCopierBack();
  Check(glGetError() == GL_NO_ERROR, "no GL error is left");
  std::printf("%d checks, %d failed\n", g_checks, g_failures);
  std::printf("EXTRAS-GL %s\n", g_failures ? "FAILED" : "PASSED");
  return g_failures ? 1 : 0;
}
