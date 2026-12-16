// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// deeprgb_gl_test.cpp (2.0): the checks of Kodi's own buffers of 16-bit components for HDR as RGB at 12 bits on
// amdgpu (DeepRgb.h; OwnScanout.cpp of the tree under test as it is), on Mesa's llvmpipe (surfaceless EGL, OpenGL
// ES 3 with EXT_texture_norm16):
//  - the formats: XB48 and AB48 are buffers of 16 bits, of 16-bit components (IsUnorm16()), not half floats
//    (IsFloat(), which names AB4H and XB4H alone), and Kodi takes them (Supported())
//  - COwnScanout::Probe() and FlipProbe() with 12-bit codes (PROBE_CODES12): a renderbuffer of RGBA16 gives them
//    back, written and read as 16-bit values, and flipped by the GPU from one into another; one of RGB10_A2 or of
//    RGBA8 is refused, and the probe says why; one of R16, read as 16-bit values, is refused by the comparison of
//    the codes; the probes leave the buffer black and the framebuffer that was bound
// Prints a FAIL line for each failed check and "<n> failed" last.
#include "windowing/gbm/OwnScanout.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <drm_fourcc.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#ifndef GL_RGBA16_EXT
#define GL_RGBA16_EXT 0x805B
#endif
#ifndef GL_R16_EXT
#define GL_R16_EXT 0x822A
#endif

using namespace KODI::WINDOWING::GBM;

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

// A framebuffer with a renderbuffer of that format, or 0 where this GL cannot draw into it
GLuint Target(GLenum format, int width, int height, GLuint& renderbuffer)
{
  GLuint fb = 0;
  glGenRenderbuffers(1, &renderbuffer);
  glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
  glRenderbufferStorage(GL_RENDERBUFFER, format, width, height);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderbuffer);
  const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  while (glGetError() != GL_NO_ERROR)
    ;
  if (status != GL_FRAMEBUFFER_COMPLETE)
  {
    glDeleteFramebuffers(1, &fb);
    glDeleteRenderbuffers(1, &renderbuffer);
    renderbuffer = 0;
    return 0;
  }
  return fb;
}

void Formats()
{
  check(COwnScanout::Bits(DRM_FORMAT_XBGR16161616) == 16 && COwnScanout::Bits(DRM_FORMAT_ABGR16161616) == 16,
        "Bits(): XB48 and AB48 are buffers of 16 bits");
  check(COwnScanout::IsUnorm16(DRM_FORMAT_XBGR16161616) && COwnScanout::IsUnorm16(DRM_FORMAT_ABGR16161616),
        "IsUnorm16(): XB48 and AB48");
  check(!COwnScanout::IsFloat(DRM_FORMAT_XBGR16161616) && !COwnScanout::IsFloat(DRM_FORMAT_ABGR16161616),
        "IsFloat(): XB48 and AB48 are not half floats");
  check(COwnScanout::IsFloat(DRM_FORMAT_XBGR16161616F) && COwnScanout::IsFloat(DRM_FORMAT_ABGR16161616F) &&
            !COwnScanout::IsUnorm16(DRM_FORMAT_XBGR16161616F) && !COwnScanout::IsUnorm16(DRM_FORMAT_ABGR16161616F),
        "IsFloat(), IsUnorm16(): the half floats as before");
  check(!COwnScanout::IsUnorm16(DRM_FORMAT_XRGB2101010) && !COwnScanout::IsUnorm16(DRM_FORMAT_ARGB8888),
        "IsUnorm16(): no format of 10 or 8 bits");
  check(COwnScanout::Supported(DRM_FORMAT_XBGR16161616) && COwnScanout::Supported(DRM_FORMAT_ABGR16161616),
        "Supported(): XB48 and AB48");
}

void Probes()
{
  const char* extensions = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
  const bool norm16 = extensions && std::strstr(extensions, "GL_EXT_texture_norm16");
  check(norm16, "this GL has EXT_texture_norm16 (renderbuffers of RGBA16, read as 16-bit values)");
  if (!norm16)
    return;
  constexpr int N = 64;
  GLuint rb16 = 0, rb16b = 0, rb10 = 0, rb10b = 0, rb8 = 0;
  const GLuint sixteen = Target(GL_RGBA16_EXT, N, N, rb16);
  const GLuint sixteenb = Target(GL_RGBA16_EXT, N, N, rb16b);
  const GLuint ten = Target(GL_RGB10_A2, N, N, rb10);
  const GLuint tenb = Target(GL_RGB10_A2, N, N, rb10b);
  const GLuint eight = Target(GL_RGBA8, N, N, rb8);
  check(sixteen && sixteenb && ten && tenb && eight, "renderbuffers of RGBA16, RGB10_A2 and RGBA8 on this GL");
  if (!sixteen || !sixteenb || !ten || !tenb || !eight)
    return;
  std::string failed;
  check(COwnScanout::Probe(sixteen, 12, failed), "Probe(): a buffer of 16-bit components gives 12-bit codes back",
        failed);
  failed.clear();
  check(COwnScanout::FlipProbe(sixteen, sixteenb, N, N, 12, failed),
        "FlipProbe(): 12-bit codes flipped by the GPU from one buffer of 16-bit components into another", failed);
  failed.clear();
  check(!COwnScanout::Probe(ten, 12, failed) && !failed.empty(),
        "Probe(): a probe of 12 bits refuses a buffer of 10 bits, and says why", failed);
  failed.clear();
  check(!COwnScanout::Probe(eight, 12, failed) && !failed.empty(),
        "Probe(): a probe of 12 bits refuses a buffer of 8 bits, and says why", failed);
  failed.clear();
  check(!COwnScanout::FlipProbe(ten, tenb, N, N, 12, failed) && !failed.empty(),
        "FlipProbe(): a probe of 12 bits refuses buffers of 10 bits, and says why", failed);
  failed.clear();
  check(COwnScanout::Probe(ten, 10, failed), "Probe(): a buffer of 10 bits as before", failed);
  // (buffers of 10 and of 8 bits are refused here before the codes are compared: this GL does not read them as 16-bit
  // values. One of red alone in 16 bits reads as such and keeps no green or blue: its codes are compared, and refused)
  GLuint rbRed = 0;
  const GLuint red = Target(GL_R16_EXT, N, N, rbRed);
  check(red != 0, "a renderbuffer of R16 on this GL");
  if (red)
  {
    failed.clear();
    check(!COwnScanout::Probe(red, 12, failed) &&
              failed.find("a 12-bit value did not come back as it was written") != std::string::npos,
          "Probe(): a probe of 12 bits refuses a buffer that is read as 16-bit values and does not keep the codes, by "
          "comparing them",
          failed);
    glDeleteFramebuffers(1, &red);
    glDeleteRenderbuffers(1, &rbRed);
  }
  GLint bound = -1;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
  check(bound == 0, "the probes put back the framebuffer that was bound");
  uint16_t px[4] = {9, 9, 9, 9};
  glBindFramebuffer(GL_FRAMEBUFFER, sixteen);
  glReadPixels(0, N - 1, 1, 1, GL_RGBA, GL_UNSIGNED_SHORT, px);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  check(px[0] == 0 && px[1] == 0 && px[2] == 0, "the buffer of 16-bit components is black after the probes");
  for (GLuint fb : {sixteen, sixteenb, ten, tenb, eight})
    glDeleteFramebuffers(1, &fb);
  for (GLuint rb : {rb16, rb16b, rb10, rb10b, rb8})
    glDeleteRenderbuffers(1, &rb);
}
} // namespace

int main()
{
  Formats();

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
  Probes();
  eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(display, context);
  eglTerminate(display);
  std::printf("%d checks\n%d failed\n", checks, failures);
  return failures ? 1 : 0;
}
