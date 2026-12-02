// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// fpdeep_gl_test.cpp (1.3, points 97 and 28, issue #33: a video of HDR10 went out at 8 bits in a frame-packed mode
// of NVIDIA): the buffers of 10 bits that the GPU puts the eyes of a frame-packed frame into (OwnScanout.cpp of the
// tree under test, COwnScanout::Memory::GBM_EYES), on Mesa's llvmpipe (surfaceless EGL, OpenGL ES 3), with
// framebuffers of RGB10_A2 standing for the imported block-linear buffers of 10 bits (row m of one is the line m of
// the buffer, as in fpeyes_gl_test.cpp):
//  - EyesProbe() with bits = 10 passes on buffers of 10 bits, for the frames of 1080p and 720p frame packing and
//    blocks of 16 and 1 GOBs (the right eye from the block row)
//  - it does not pass where the buffer keeps 8 bits (RGBA8): a buffer that would lose the depth is seen. The probe
//    of 8 bits, which is all there was before (-DOLD_RULE: EyesProbe() without its depth), passes there: it cannot
//    tell 8 bits from 10, so this check fails with it
//  - it does not take a depth other than 8 or 10 (half floats are 8 bytes a pixel: other lines)
//  - EyesBlit(): a frame of 10 bits, each line of its own codes (codes that 8 bits do not keep), put into a buffer of
//    10 bits: every pixel of every line of both eyes the same codes, the lines between the eyes and past the right
//    eye untouched
// Prints a FAIL line for each failed check and "<n> failed" last.
#include "windowing/gbm/FramePackedOwn.h"
#include "windowing/gbm/OwnScanout.h"
#include "windowing/gbm/drm/DRMStereo.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <drm_fourcc.h>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace KODI::WINDOWING::GBM;
namespace S = KODI::WINDOWING::GBM::STEREO;

namespace
{
int failures = 0;
int checks = 0;

void check(bool ok, const std::string& what, const std::string& detail = {})
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s%s%s\n", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
  }
}

S::Mode FramePacked(int hdisplay, int vdisplay, int vtotal)
{
  S::Mode m;
  m.clock = 74250;
  m.hdisplay = static_cast<uint16_t>(hdisplay);
  m.vdisplay = static_cast<uint16_t>(vdisplay);
  m.vtotal = static_cast<uint16_t>(vtotal);
  m.htotal = static_cast<uint16_t>(hdisplay + 300);
  m.flags = S::FLAG_3D_FRAME_PACKING;
  return m;
}

// DRM_FORMAT_MOD_NVIDIA_BLOCK_LINEAR_2D(c, s, g, k, h), as fpeyes_gl_test.cpp
uint64_t Bl(uint64_t c, uint64_t s, uint64_t g, uint64_t k, uint64_t h)
{
  return (uint64_t{0x03} << 56) | 0x10 | (h & 0xf) | ((k & 0xff) << 12) | ((g & 0x3) << 20) | ((s & 0x1) << 22) |
         ((c & 0x7) << 23);
}

// A renderbuffer of the format and its framebuffer object
GLuint Target(GLenum format, int width, int height)
{
  GLuint rb = 0, fb = 0;
  glGenRenderbuffers(1, &rb);
  glBindRenderbuffer(GL_RENDERBUFFER, rb);
  glRenderbufferStorage(GL_RENDERBUFFER, format, width, height);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
  check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
        format == GL_RGB10_A2 ? "a framebuffer of RGB10_A2" : "a framebuffer of RGBA8");
  return fb;
}

// The codes of line t of the frame, from its top: each line its own, none a code that 8 bits keep (k * 1023 / 255)
void LineCodes(int t, unsigned int out[3])
{
  auto off8 = [](unsigned int code)
  {
    // (a code that 8 bits keep is one of round(b * 1023 / 255): moved by one)
    const unsigned int back = static_cast<unsigned int>((code * 255 + 511) / 1023);
    return (back * 1023 + 127) / 255 == code ? (code == 1023 ? code - 1 : code + 1) : code;
  };
  out[0] = off8(static_cast<unsigned int>(t * 3 + 1) & 0x3ff);
  out[1] = off8(static_cast<unsigned int>(37 * (t >> 8) + 513) & 0x3ff);
  out[2] = off8(static_cast<unsigned int>(t * 7 + 2) & 0x3ff);
}

void DrawFrame(GLuint frame, int width, int height)
{
  glBindFramebuffer(GL_FRAMEBUFFER, frame);
  glEnable(GL_SCISSOR_TEST);
  for (int t = 0; t < height; ++t)
  {
    unsigned int c[3];
    LineCodes(t, c);
    glScissor(0, height - 1 - t, width, 1);
    glClearColor(c[0] / 1023.0f, c[1] / 1023.0f, c[2] / 1023.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  glDisable(GL_SCISSOR_TEST);
}

std::vector<GLuint> ReadRow10(GLuint fb, int row, int width)
{
  std::vector<GLuint> words(static_cast<size_t>(width));
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
  glReadPixels(0, row, width, 1, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, words.data());
  return words;
}

void Eyes(int width, int eye, int vtotal, uint32_t log2)
{
  const int height = eye + vtotal;
  const S::Mode mode = FramePacked(width == 2048 ? 1920 : width, eye, vtotal);
  const uint32_t pitch = static_cast<uint32_t>(width) * 4; // (4 bytes a pixel, as 8 bits)
  const int right = static_cast<int>(S::BlockLinearRightEyeRow(mode, Bl(0, 1, 2, 0xfe, log2), pitch, 1024));
  const int lines = S::BlockLinearBufferHeight(mode);
  const std::string name = std::to_string(width) + "x" + std::to_string(height) + ", blocks of " +
                           std::to_string(1 << log2) + " GOBs: right eye from line " + std::to_string(right);
  const COwnScanout::EyeRows eyes{eye, vtotal, right};
  check(right > 0 && right + eye <= lines, "the right eye fits a buffer of 10 bits as one of 8 (" + name + ")");
  const GLuint frame = Target(GL_RGB10_A2, width, height);
  const GLuint buffer = Target(GL_RGB10_A2, width, lines);
  const GLuint eight = Target(GL_RGBA8, width, lines);

  std::string failed;
#if defined(OLD_RULE)
  // (before 1.3: the probe of 8 bits alone)
  const bool deepPasses = COwnScanout::EyesProbe(frame, buffer, width, height, eyes, failed);
  failed.clear();
  const bool eightPasses = COwnScanout::EyesProbe(frame, eight, width, height, eyes, failed);
  const bool otherRefused = true;
#else
  const bool deepPasses = COwnScanout::EyesProbe(frame, buffer, width, height, eyes, failed, 10);
  const std::string deepFailed = failed;
  failed.clear();
  const bool eightPasses = COwnScanout::EyesProbe(frame, eight, width, height, eyes, failed, 10);
  std::string other;
  const bool otherRefused = !COwnScanout::EyesProbe(frame, buffer, width, height, eyes, other, 16);
  failed = deepFailed;
#endif
  check(deepPasses, "EyesProbe() of 10 bits passes on buffers of 10 bits (" + name + ")", failed);
  check(!eightPasses, "EyesProbe() of 10 bits does not pass where the buffer keeps 8 bits (" + name + ")");
  check(otherRefused, "EyesProbe() takes no depth but 8 and 10 (" + name + ")");
  while (glGetError() != GL_NO_ERROR)
  {
  }

  // The lines between the eyes and past the right eye, marked: EyesBlit() leaves them
  glBindFramebuffer(GL_FRAMEBUFFER, buffer);
  glDisable(GL_SCISSOR_TEST);
  const unsigned int mark[3] = {77 * 4 + 1, 66 * 4 + 2, 55 * 4 + 3};
  glClearColor(mark[0] / 1023.0f, mark[1] / 1023.0f, mark[2] / 1023.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  DrawFrame(frame, width, height);
  COwnScanout::EyesBlit(frame, buffer, width, height, eyes);
  check(glGetError() == GL_NO_ERROR, "EyesBlit(): no GL error (" + name + ")");

  int wrongLeft = 0, wrongRight = 0, touched = 0;
  for (int row = 0; row < lines; ++row)
  {
    const std::vector<GLuint> got = ReadRow10(buffer, row, width);
    // (row m of the buffer: the left eye's line m, the right eye's line from right, the frame's line vtotal + that)
    const bool left = row < eye;
    const bool rightEye = row >= right && row < right + eye;
    unsigned int want[3];
    if (left)
      LineCodes(row, want);
    else if (rightEye)
      LineCodes(vtotal + (row - right), want);
    else
      for (int c = 0; c < 3; ++c)
        want[c] = mark[c];
    int wrong = 0;
    for (int x = 0; x < width; ++x)
      for (int c = 0; c < 3; ++c)
        wrong += ((got[static_cast<size_t>(x)] >> (10 * c)) & 0x3ff) != want[c];
    if (wrong)
      ++(left ? wrongLeft : rightEye ? wrongRight : touched);
  }
  check(glGetError() == GL_NO_ERROR, "the buffer of 10 bits read back as 10-bit codes (" + name + ")");
  check(wrongLeft == 0, "EyesBlit(): the left eye's codes of 10 bits, every pixel (" + name + ")",
        std::to_string(wrongLeft) + " lines wrong");
  check(wrongRight == 0, "EyesBlit(): the right eye's codes of 10 bits from the block row, every pixel (" + name + ")",
        std::to_string(wrongRight) + " lines wrong");
  check(touched == 0, "EyesBlit(): the lines between the eyes and past the right eye untouched (" + name + ")",
        std::to_string(touched) + " lines touched");
}
} // namespace

int main()
{
  auto getDisplay =
      reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay display =
      getDisplay ? getDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
  EGLint major = 0, minor = 0;
  if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
  {
    std::printf("FAIL: no EGL display without a window (Mesa's surfaceless platform)\n%d failed\n", failures + 1);
    return 1;
  }
  const EGLint configAttribs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                  EGL_RED_SIZE, 8, EGL_NONE};
  EGLConfig config;
  EGLint count = 0;
  eglChooseConfig(display, configAttribs, &config, 1, &count);
  const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  EGLContext context = count ? eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs) : EGL_NO_CONTEXT;
  if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context))
  {
    std::printf("FAIL: no OpenGL ES 3 context\n%d failed\n", failures + 1);
    return 1;
  }
  std::printf("GL_RENDERER %s, GL_VERSION %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
  Eyes(2048, 1080, 1125, 4);
  Eyes(2048, 1080, 1125, 0);
  Eyes(1280, 720, 750, 4);
  eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(display, context);
  eglTerminate(display);
  std::printf("%d checks\n%d failed\n", checks, failures);
  return failures ? 1 : 0;
}
