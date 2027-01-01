// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test: what an add-on draws (a visualisation, a screensaver) while the GUI is drawn into the FBO of the composite
// (HDR passed through, SDR of a wide gamut, the menus in Dolby Vision), through the graphics, on Mesa's software
// OpenGL ES 3 (llvmpipe, EGL with a pbuffer for the window's framebuffer), with Kodi's AddonDraw.h of the tree under
// test (KODI::WINDOWING::GBM::CAddonDraw), and its callers in the tree.
//
// Kodi binds the GUI's FBO for the GUI pass and asks an add-on to draw at the viewport it gives it. projectM at its
// default render scale and screensaver.shadertoy bind the window's framebuffer (0) and draw there; the window's buffer
// is cleared after the pass and the FBO composited over it, so their picture was lost, with the rest of the GUI of that
// frame (the window left bound), and a frame in which only an add-on drew was not composited at all: black.
//
// The window's framebuffer holds what an old frame left (magenta here); the FBO holds the GUI drawn before the add-on:
// transparent, and a band of the skin's background under the add-on's viewport. Cases:
//  A. an add-on that binds the window's framebuffer, sets its own viewport and draws a part of the viewport it was
//     given, with an alpha of 0: in the FBO, what it drew, opaque; the rest of its viewport the GUI that was under it,
//     opaque (nothing of the old frame); outside its viewport nothing changed; the FBO and the viewport bound again;
//  B. an add-on that draws into what is bound: what it drew, nothing else changed;
//  C. outside the GUI pass into the FBO: nothing done (the binding the add-on left stays, as before);
//  D. an add-on that leaves a framebuffer of its own bound: the FBO bound again, nothing carried;
//  E. nested calls kept apart, an end without its beginning doing nothing;
//  F. the scissor test, its box, the colour mask and the clear colour as the add-on left them.
// Built with -DOLD_RULE, nothing is done (as before the fix), which must fail. And the callers in the tree (KODI_TREE):
// CWinSystemGbmGLESContext's CaptureStateBlock() and ApplyStateBlock() in the GUI pass into the FBO only, a frame in
// which an add-on drew counted as GUI drawn.
// Prints "ok:"/"FAIL:" lines and "<n> failed".
#include "windowing/gbm/AddonDraw.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef KODI_TREE
#error "KODI_TREE: the Kodi tree under test"
#endif

namespace GBM = KODI::WINDOWING::GBM;
using Done = GBM::CAddonDraw::Done;

#ifdef OLD_RULE
// before: Kodi saved nothing of the framebuffers around an add-on
struct CDrawBefore
{
  void Begin(bool, GLuint, GLint, GLint) {}
  Done End(bool, GLuint, GLint, GLint) { return Done::NONE; }
};
using CDraw = CDrawBefore;
#else
using CDraw = GBM::CAddonDraw;
#endif

static int failures = 0;
static void check(bool ok, const std::string& what, const std::string& detail = {})
{
  std::printf("%s: %s%s%s\n", ok ? "ok" : "FAIL", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
  failures += !ok;
}

static std::string Read(const std::string& path)
{
  std::ifstream f(std::string(KODI_TREE) + "/" + path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

enum
{
  W = 128,
  H = 96
};
// the viewport Kodi gives the add-on (GL coordinates), the part of it the add-on draws, the skin's band under it
static const GLint VIEW[4] = {16, 8, 64, 48};
static const GLint PART[4] = {24, 16, 32, 24};
static const GLint BAND[4] = {0, 0, 40, H};

struct Px
{
  int r, g, b, a;
  bool operator==(const Px& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};

static bool In(const GLint r[4], int x, int y)
{
  return x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3];
}

static void Fill(const GLint r[4], float red, float green, float blue, float alpha)
{
  glEnable(GL_SCISSOR_TEST);
  glScissor(r[0], r[1], r[2], r[3]);
  glClearColor(red, green, blue, alpha);
  glClear(GL_COLOR_BUFFER_BIT);
}

static GLuint gui, own, guiTex, ownTex;

// the frame before the add-on: the window's buffer of an old frame, the GUI drawn so far into the FBO, the FBO and
// Kodi's viewport bound
static void Frame()
{
  const GLint whole[4] = {0, 0, W, H};
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  Fill(whole, 1.0f, 0.0f, 1.0f, 1.0f);
  glBindFramebuffer(GL_FRAMEBUFFER, gui);
  Fill(whole, 0.0f, 0.0f, 0.0f, 0.0f);
  Fill(BAND, 40 / 255.0f, 80 / 255.0f, 120 / 255.0f, 1.0f);
  glDisable(GL_SCISSOR_TEST); // (CaptureStateBlock())
  glViewport(VIEW[0], VIEW[1], VIEW[2], VIEW[3]);
}

static std::vector<Px> Gui()
{
  std::vector<unsigned char> b(W * H * 4);
  GLint read = 0;
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, gui);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, b.data());
  glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
  std::vector<Px> px(W * H);
  for (int i = 0; i < W * H; ++i)
    px[i] = {b[i * 4], b[i * 4 + 1], b[i * 4 + 2], b[i * 4 + 3]};
  return px;
}

// the GUI as Frame() leaves it, at a pixel
static Px Before(int x, int y)
{
  return In(BAND, x, y) ? Px{40, 80, 120, 255} : Px{0, 0, 0, 0};
}

static bool Bound(GLuint fb)
{
  GLint d = -1, r = -1;
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &d);
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &r);
  return d == static_cast<GLint>(fb) && r == static_cast<GLint>(fb);
}

static bool ViewportIs(const GLint v[4])
{
  GLint now[4];
  glGetIntegerv(GL_VIEWPORT, now);
  return now[0] == v[0] && now[1] == v[1] && now[2] == v[2] && now[3] == v[3];
}

int main()
{
  EGLDisplay dpy = EGL_NO_DISPLAY;
  auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  if (get)
    dpy = get(0x31DD, EGL_DEFAULT_DISPLAY, nullptr);
  EGLint major, minor, n = 0;
  EGLConfig cfg;
  const EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8,
                            EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  const EGLint pbAttr[] = {EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API) ||
      !eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
  {
    std::printf("FAIL: no EGL display of OpenGL ES 3 with an RGBA8 pbuffer\n");
    return 1;
  }
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
  {
    std::printf("FAIL: no OpenGL ES 3 context\n");
    return 1;
  }
  for (GLuint* fb : {&gui, &own})
  {
    GLuint& tex = fb == &gui ? guiTex : ownTex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
    glGenFramebuffers(1, fb);
    glBindFramebuffer(GL_FRAMEBUFFER, *fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  }

  // A. an add-on that draws into the window's framebuffer
  {
    CDraw draw;
    Frame();
    draw.Begin(true, 0, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, 0); // (libprojectM's RenderFrame(0))
    glViewport(0, 0, W, H);
    Fill(PART, 200 / 255.0f, 100 / 255.0f, 50 / 255.0f, 0.0f);
    glDisable(GL_SCISSOR_TEST);
    const Done done = draw.End(true, 0, W, H);
    check(done == Done::CARRIED, "A: an add-on that drew into the window's framebuffer: carried into the FBO");
    check(Bound(gui) && ViewportIs(VIEW), "A: the FBO and the viewport Kodi gave bound again");
    const std::vector<Px> px = Gui();
    int drawn = 0, under = 0, outside = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x)
      {
        const Px p = px[y * W + x];
        if (In(PART, x, y))
          drawn += !(p == Px{200, 100, 50, 255});
        else if (In(VIEW, x, y))
        {
          const Px b = Before(x, y);
          under += !(p == Px{b.r, b.g, b.b, 255});
        }
        else
          outside += !(p == Before(x, y));
      }
    check(drawn == 0, "A: what it drew is in the FBO, opaque (its alpha of 0 is not the window's)",
          std::to_string(drawn) + " pixels are not");
    check(under == 0, "A: the rest of its viewport is the GUI that was under it, opaque, nothing of an old frame",
          std::to_string(under) + " pixels are not");
    check(outside == 0, "A: outside its viewport the FBO is as the GUI left it", std::to_string(outside) + " pixels are not");
  }

  // B. an add-on that draws into what is bound
  {
    CDraw draw;
    Frame();
    draw.Begin(true, 0, W, H);
    Fill(PART, 0.0f, 1.0f, 0.0f, 1.0f);
    glDisable(GL_SCISSOR_TEST);
    const Done done = draw.End(true, 0, W, H);
    const std::vector<Px> px = Gui();
    int wrong = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x)
        wrong += !(px[y * W + x] == (In(PART, x, y) ? Px{0, 255, 0, 255} : Before(x, y)));
    check(done == Done::DRAWN && wrong == 0 && Bound(gui) && ViewportIs(VIEW),
          "B: an add-on that drew into what was bound: what it drew, nothing else changed, counted as drawn",
          std::to_string(wrong) + " pixels differ");
  }

  // C. outside the GUI pass into the FBO
  {
    CDraw draw;
    Frame();
    draw.Begin(false, 0, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    Fill(PART, 0.0f, 0.0f, 1.0f, 1.0f);
    glDisable(GL_SCISSOR_TEST);
    const Done done = draw.End(false, 0, W, H);
    const std::vector<Px> px = Gui();
    int wrong = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x)
        wrong += !(px[y * W + x] == Before(x, y));
    check(done == Done::NONE && wrong == 0 && Bound(0),
          "C: outside the GUI pass into the FBO nothing is done: the add-on's binding stays, the FBO untouched");
  }

  // D. an add-on that leaves a framebuffer of its own bound
  {
    CDraw draw;
    Frame();
    draw.Begin(true, 0, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, own);
    Fill(PART, 1.0f, 1.0f, 0.0f, 1.0f);
    glDisable(GL_SCISSOR_TEST);
    const Done done = draw.End(true, 0, W, H);
    const std::vector<Px> px = Gui();
    int wrong = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x)
        wrong += !(px[y * W + x] == Before(x, y));
    check(done == Done::RESTORED && wrong == 0 && Bound(gui) && ViewportIs(VIEW),
          "D: an add-on that left a framebuffer of its own bound: the FBO bound again, nothing carried");
  }

  // E. nested, and an end without its beginning
  {
    CDraw draw;
    Frame();
    const Done alone = draw.End(true, 0, W, H);
    draw.Begin(false, 0, W, H); // (CGUIWindowScreensaver: at its start, outside a frame)
    draw.Begin(true, 0, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    Fill(PART, 1.0f, 1.0f, 1.0f, 1.0f);
    glDisable(GL_SCISSOR_TEST);
    const Done inner = draw.End(true, 0, W, H);
    const Done outer = draw.End(true, 0, W, H);
    check(alone == Done::NONE && inner == Done::CARRIED && outer == Done::NONE && Bound(gui),
          "E: nested calls kept apart; an end without its beginning does nothing");
  }

  // F. the state the add-on left
  {
    CDraw draw;
    Frame();
    draw.Begin(true, 0, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    Fill(PART, 1.0f, 1.0f, 1.0f, 1.0f);
    glScissor(3, 4, 5, 6);
    glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_TRUE);
    glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
    draw.End(true, 0, W, H);
    GLint box[4];
    GLboolean mask[4];
    GLfloat clear[4];
    glGetIntegerv(GL_SCISSOR_BOX, box);
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    check(glIsEnabled(GL_SCISSOR_TEST) && box[0] == 3 && box[1] == 4 && box[2] == 5 && box[3] == 6 && mask[0] &&
              !mask[1] && mask[2] && mask[3] && clear[0] == 0.25f && clear[1] == 0.5f && clear[2] == 0.75f &&
              glGetError() == GL_NO_ERROR,
          "F: the scissor test and box, the colour mask and the clear colour as the add-on left them; no GL error");
    const std::vector<Px> px = Gui();
    int wrong = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x)
        wrong += In(PART, x, y) && !(px[y * W + x] == Px{255, 255, 255, 255});
    check(wrong == 0, "F: what it drew carried in all its channels, whatever colour mask it left",
          std::to_string(wrong) + " pixels are not");
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  }

  // the callers in the tree
  const std::string ctxSrc = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const std::string ctxH = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.h");
  check(ctxH.find("  void CaptureStateBlock() override;\n  void ApplyStateBlock() override;") != std::string::npos &&
            ctxSrc.find("  CRenderSystemGLES::CaptureStateBlock();\n") != std::string::npos &&
            ctxSrc.find("  m_addonDraw.Begin(m_guiFboDrawing || m_menusDrawing, "
                        "KODI::RENDERING::OutputFramebuffer(), m_nWidth, m_nHeight);") != std::string::npos,
        "CaptureStateBlock(): CAddonDraw::Begin() in the GUI pass into the FBO, after Kodi's own");
  const size_t end = ctxSrc.find("      m_addonDraw.End(m_guiFboDrawing || m_menusDrawing, "
                                 "KODI::RENDERING::OutputFramebuffer(), m_nWidth, m_nHeight);");
  const size_t count = ctxSrc.find("  if (done != Done::NONE)\n    ++m_GUIElementCount;");
  const size_t base = ctxSrc.find("  CRenderSystemGLES::ApplyStateBlock();\n}");
  check(end != std::string::npos && count != std::string::npos && base != std::string::npos && end < count &&
            count < base,
        "ApplyStateBlock(): CAddonDraw::End() before Kodi's own, and a frame in which an add-on drew counted as GUI drawn");
  // Only a successful bind starts the pass. On failure the wide SDR menu pass must end as well.
  const auto startGui = ctxSrc.find("bool CWinSystemGbmGLESContext::BeginGuiComposite(bool guiWillRender)\n{");
  const auto endGui = ctxSrc.find("\n}\n", startGui);
  const auto guiBody = endGui == std::string::npos ? std::string{} : ctxSrc.substr(startGui, endGui - startGui);
  const auto reset = guiBody.find("  m_guiBackDrawn = false; // (Hades: EndGuiComposite())\n  m_guiFboDrawing = false;");
  const auto failure = guiBody.find("  const auto failed = [this]()\n  {\n#ifdef HAVE_DVBRIDGE\n"
                                    "    SdrMenusEnd(true);\n#endif\n    return false;\n  };");
  const auto bind = guiBody.find("  if (!m_guiFbo.BeginRender())\n    return failed();\n"
                                 "  // Hades: the GUI of this frame goes into the FBO from here "
                                 "(what an add-on draws: CaptureStateBlock())\n  m_guiFboDrawing = true;\n");
  const auto drawing = guiBody.find("m_guiFboDrawing = true;");
  const auto ready = guiBody.find("  m_guiPassUncomposited = false;\n  return true;");
  check(reset < failure && failure < bind && bind < drawing && drawing < ready && ready != std::string::npos &&
            guiBody.rfind("m_guiFboDrawing = true;") == drawing &&
            ctxSrc.find("void CWinSystemGbmGLESContext::EndGuiComposite()\n{\n  m_guiFboDrawing = false;", endGui) !=
                std::string::npos,
        "the GUI pass into the FBO: from BeginGuiComposite() once the FBO is bound, to EndGuiComposite()");

  glDeleteFramebuffers(1, &gui);
  glDeleteFramebuffers(1, &own);
  glDeleteTextures(1, &guiTex);
  glDeleteTextures(1, &ownTex);
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(dpy, pb);
  eglDestroyContext(dpy, ctx);
  eglTerminate(dpy);
  std::printf("%d failed\n", failures);
  return failures ? 1 : 0;
}
