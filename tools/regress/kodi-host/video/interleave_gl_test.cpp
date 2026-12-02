// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// interleave_gl_test.cpp (1.3, point 64: interlaced for passive 3D TVs): CStereoRowInterleave of the tree
// (StereoRowInterleave.cpp), on Mesa without a window (OpenGL ES 3), on frames drawn top and bottom in the formats a
// window of Hades has (RGBA8, RGB10_A2, RGBA16F) and in the window's own framebuffer (0: a pbuffer), at 3840x2160,
// 1920x1080, 1920x1200 and 1280x720: each line of the frame afterwards is, byte for byte, the line of the frame drawn
// that STEREO_INTERLEAVE::SourceLine() names (left eye on the first line); a frame of an odd number of lines is left
// as drawn; and the state of GL is the one before. Also the time of one frame (on the processor: llvmpipe, not a
// measure of a graphics card).
// Built with -DOLD_RULE the frame goes out as drawn (Kodi's GLES before: no interlaced), which must fail.
// Prints a FAIL line for each failed check, then "<n> failed".
#include "windowing/gbm/StereoRowInterleave.h"

#include "system_gl.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using KODI::WINDOWING::GBM::CStereoRowInterleave;
namespace IL = KODI::WINDOWING::GBM::STEREO_INTERLEAVE;

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}

enum class Format
{
  RGBA8,
  RGB10_A2,
  RGBA16F
};
const char* Name(Format f)
{
  return f == Format::RGBA8 ? "RGBA8" : f == Format::RGB10_A2 ? "RGB10_A2" : "RGBA16F";
}

// A value for each pixel that differs from line to line and column to column, in the format's own bytes
std::vector<uint8_t> Pattern(Format f, int w, int h)
{
  const size_t bpp = f == Format::RGBA16F ? 8 : 4;
  std::vector<uint8_t> data(static_cast<size_t>(w) * h * bpp);
  for (int y = 0; y < h; ++y)
  {
    for (int x = 0; x < w; ++x)
    {
      uint8_t* p = data.data() + (static_cast<size_t>(y) * w + x) * bpp;
      if (f == Format::RGBA8)
      {
        p[0] = static_cast<uint8_t>(x);
        p[1] = static_cast<uint8_t>(y);
        p[2] = static_cast<uint8_t>(((x >> 8) << 4) | (y >> 8));
        p[3] = static_cast<uint8_t>(x * 7 + y * 13);
      }
      else if (f == Format::RGB10_A2)
      {
        const uint32_t v = (static_cast<uint32_t>(x) & 1023u) | ((static_cast<uint32_t>(y) & 1023u) << 10) |
                           ((static_cast<uint32_t>(x ^ (y * 3)) & 1023u) << 20) |
                           ((static_cast<uint32_t>(y) & 3u) << 30);
        std::memcpy(p, &v, 4);
      }
      else
      {
        // halves between 1 and 2 (finite, exact), from the column and the line
        const uint16_t v[4] = {static_cast<uint16_t>(0x3C00 | (x & 0x3FF)),
                               static_cast<uint16_t>(0x3C00 | (y & 0x3FF)),
                               static_cast<uint16_t>(0x3C00 | ((x >> 10) | ((y >> 10) << 2))),
                               static_cast<uint16_t>(0x3C00 | ((x + y) & 0x3FF))};
        std::memcpy(p, v, 8);
      }
    }
  }
  return data;
}

float Half(uint16_t h)
{
  const int e = (h >> 10) & 0x1F;
  const int m = h & 0x3FF;
  const float s = (h & 0x8000) ? -1.0f : 1.0f;
  return s * std::ldexp(1.0f + m / 1024.0f, e - 15);
}

GLenum Internal(Format f)
{
  return f == Format::RGBA8 ? GL_RGBA8 : f == Format::RGB10_A2 ? GL_RGB10_A2 : GL_RGBA16F;
}
GLenum Type(Format f)
{
  return f == Format::RGBA8 ? GL_UNSIGNED_BYTE : f == Format::RGB10_A2 ? GL_UNSIGNED_INT_2_10_10_10_REV : GL_HALF_FLOAT;
}

// Reads the frame back, line by line in GL's order (the bottom first), in the bytes of the pattern
std::vector<uint8_t> ReadBack(GLuint framebuffer, Format f, int w, int h)
{
  glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
  if (f != Format::RGBA16F)
  {
    std::vector<uint8_t> out(static_cast<size_t>(w) * h * 4);
    glReadPixels(0, 0, w, h, GL_RGBA, Type(f), out.data());
    return out;
  }
  std::vector<float> floats(static_cast<size_t>(w) * h * 4);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, floats.data());
  std::vector<uint8_t> out(floats.size() * sizeof(float));
  std::memcpy(out.data(), floats.data(), out.size());
  return out;
}

// The pattern in the bytes ReadBack() gives
std::vector<uint8_t> AsRead(Format f, const std::vector<uint8_t>& pattern)
{
  if (f != Format::RGBA16F)
    return pattern;
  std::vector<float> floats(pattern.size() / 2);
  for (size_t i = 0; i < floats.size(); ++i)
  {
    uint16_t h;
    std::memcpy(&h, pattern.data() + 2 * i, 2);
    floats[i] = Half(h);
  }
  std::vector<uint8_t> out(floats.size() * sizeof(float));
  std::memcpy(out.data(), floats.data(), out.size());
  return out;
}

// Whether each line of after is the line of before that SourceLine() names (lines of before and after in GL's order)
int WrongLines(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after, int h, size_t lineBytes)
{
  int wrong = 0;
  for (int t = 0; t < h; ++t)
  {
    const int s = IL::SourceLine(t, h);
    const size_t gOut = static_cast<size_t>(h - 1 - t);
    const size_t gIn = static_cast<size_t>(h - 1 - s);
    if (std::memcmp(after.data() + gOut * lineBytes, before.data() + gIn * lineBytes, lineBytes) != 0)
      ++wrong;
  }
  return wrong;
}

bool Run(CStereoRowInterleave& il, GLuint framebuffer, int w, int h, std::string& why)
{
#ifdef OLD_RULE
  (void)il, (void)framebuffer, (void)w, (void)h, (void)why;
  return true; // the frame goes out as drawn
#else
  return il.Apply(framebuffer, w, h, why);
#endif
}

void OneFbo(CStereoRowInterleave& il, Format f, int w, int h)
{
  const std::string name = std::string(Name(f)) + " " + std::to_string(w) + "x" + std::to_string(h);
  GLuint tex = 0;
  GLuint fbo = 0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, Internal(f), w, h);
  const std::vector<uint8_t> pattern = Pattern(f, w, h);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, Type(f), pattern.data());
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
  {
    check(false, name + ": the framebuffer of the test cannot be made");
    return;
  }
  const std::vector<uint8_t> before = ReadBack(fbo, f, w, h);
  check(before == AsRead(f, pattern), name + ": the frame drawn reads back as it was written");

  std::string why;
  const auto t0 = std::chrono::steady_clock::now();
  const bool done = Run(il, fbo, w, h, why);
  glFinish();
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  check(done, name + ": interleaved" + (why.empty() ? "" : " (" + why + ")"));
  const std::vector<uint8_t> after = ReadBack(fbo, f, w, h);
  const size_t lineBytes = after.size() / static_cast<size_t>(h);
  const int wrong = WrongLines(before, after, h, lineBytes);
  check(wrong == 0, name + ": every line is the line of its eye, byte for byte (" + std::to_string(wrong) +
                        " wrong of " + std::to_string(h) + "; " + std::to_string(ms) + " ms on llvmpipe)");
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
}
} // namespace

int main()
{
  EGLDisplay display = EGL_NO_DISPLAY;
  if (auto getPlatformDisplay =
          reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT")))
    display = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
  EGLint major = 0;
  EGLint minor = 0;
  if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
  {
    std::printf("FAIL: no EGL display without a window (Mesa's surfaceless platform)\n1 failed\n");
    return 1;
  }
  const EGLint configAttribs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                  EGL_RED_SIZE,        8,                  EGL_GREEN_SIZE,   8,
                                  EGL_BLUE_SIZE,       8,                  EGL_ALPHA_SIZE,   8,
                                  EGL_NONE};
  EGLConfig config;
  EGLint count = 0;
  eglChooseConfig(display, configAttribs, &config, 1, &count);
  const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  EGLContext context = count ? eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs) : EGL_NO_CONTEXT;
  constexpr int PW = 1920;
  constexpr int PH = 1080;
  const EGLint pbufferAttribs[] = {EGL_WIDTH, PW, EGL_HEIGHT, PH, EGL_NONE};
  EGLSurface surface = count ? eglCreatePbufferSurface(display, config, pbufferAttribs) : EGL_NO_SURFACE;
  if (context == EGL_NO_CONTEXT || surface == EGL_NO_SURFACE || !eglMakeCurrent(display, surface, surface, context))
  {
    std::printf("FAIL: no OpenGL ES 3 context with a pbuffer\n1 failed\n");
    return 1;
  }
  std::printf("GL_RENDERER %s, GL_VERSION %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
#ifdef OLD_RULE
  std::printf("the rule before (OLD_RULE: no interleave): it must fail\n");
#endif

  CStereoRowInterleave il;
  OneFbo(il, Format::RGBA8, 3840, 2160);
  OneFbo(il, Format::RGBA8, 1920, 1200);
  OneFbo(il, Format::RGB10_A2, 1920, 1080);
  OneFbo(il, Format::RGB10_A2, 3840, 2160);
  OneFbo(il, Format::RGBA16F, 1280, 720);
  OneFbo(il, Format::RGBA16F, 3840, 2160);
  OneFbo(il, Format::RGBA8, 1920, 1080); // (the size and format change back: the copy is made again)

  // The window's own framebuffer (0), drawn by a blit from a frame of the pattern
  {
    GLuint tex = 0;
    GLuint fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, PW, PH);
    const std::vector<uint8_t> pattern = Pattern(Format::RGBA8, PW, PH);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, PW, PH, GL_RGBA, GL_UNSIGNED_BYTE, pattern.data());
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, PW, PH, 0, 0, PW, PH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    const std::vector<uint8_t> before = ReadBack(0, Format::RGBA8, PW, PH);
    check(before == pattern, "the window's framebuffer holds the frame drawn");

    // the state that Kodi may have left: it is the same afterwards
    const char* vs = "#version 300 es\nvoid main(){gl_Position=vec4(0.0);}";
    const char* fs = "#version 300 es\nprecision mediump float;out vec4 c;void main(){c=vec4(1.0);}";
    GLuint v = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(v, 1, &vs, nullptr);
    glCompileShader(v);
    GLuint f = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(f, 1, &fs, nullptr);
    glCompileShader(f);
    GLuint program = glCreateProgram();
    glAttachShader(program, v);
    glAttachShader(program, f);
    glLinkProgram(program);
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glUseProgram(program);
    glBindVertexArray(vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glActiveTexture(GL_TEXTURE2);
    glViewport(3, 5, 700, 400);
    glEnable(GL_SCISSOR_TEST);
    glScissor(1, 2, 3, 4);
    glEnable(GL_BLEND);
    glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_TRUE);
    glDisable(GL_DITHER);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);

    std::string why;
    check(Run(il, 0, PW, PH, why), "the window's framebuffer: interleaved" + (why.empty() ? "" : " (" + why + ")"));

    GLint got = 0;
    GLint vp[4] = {};
    GLboolean mask[4] = {};
    glGetIntegerv(GL_CURRENT_PROGRAM, &got);
    bool same = got == static_cast<GLint>(program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &got);
    same = same && got == static_cast<GLint>(vao);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &got);
    same = same && got == GL_TEXTURE2;
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &got);
    same = same && got == static_cast<GLint>(tex);
    glActiveTexture(GL_TEXTURE2);
    glGetIntegerv(GL_VIEWPORT, vp);
    same = same && vp[0] == 3 && vp[1] == 5 && vp[2] == 700 && vp[3] == 400;
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    same = same && mask[0] && !mask[1] && mask[2] && mask[3];
    same = same && glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_BLEND) && !glIsEnabled(GL_DITHER);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &got);
    same = same && got == static_cast<GLint>(fbo);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &got);
    same = same && got == 0;
    check(same, "the state of GL is the one before");

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const std::vector<uint8_t> after = ReadBack(0, Format::RGBA8, PW, PH);
    const int wrong = WrongLines(before, after, PH, static_cast<size_t>(PW) * 4);
    check(wrong == 0, "the window's framebuffer: every line is the line of its eye (" + std::to_string(wrong) +
                          " wrong)");

    // a frame of an odd number of lines: left as drawn
#ifndef OLD_RULE
    const std::vector<uint8_t> beforeOdd = ReadBack(0, Format::RGBA8, PW, PH);
    check(!il.Apply(0, PW, PH - 1, why) && ReadBack(0, Format::RGBA8, PW, PH) == beforeOdd,
          "a frame of an odd number of lines is left as drawn (" + why + ")");
#endif
    il.Release();
    glDeleteProgram(program);
    glDeleteShader(v);
    glDeleteShader(f);
    glDeleteVertexArrays(1, &vao);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
  }
  check(glGetError() == GL_NO_ERROR, "no GL error");

  std::printf("%d failed\n", failures);
  return failures ? 1 : 0;
}
