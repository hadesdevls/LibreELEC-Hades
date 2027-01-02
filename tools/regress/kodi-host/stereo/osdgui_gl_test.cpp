// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test (2.0, issue #50): the OSD over a 2D video, through the graphics, on Mesa's software OpenGL ES 3 (EGL
// without a window), with Kodi's VideoInGuiPass.h (where the video of a frame is drawn), StereoViews.h (the views of a
// pass), WholeBuffer.h and GuiCompositeClear.h of the tree under test, and the bridge's copy of a picture into the
// window (tools/dvbridge/dvbridge_gl_pack.c, dvbridge_gl_copy_moved(): CDVBridgeGLES::CopyConversion(), which draws an
// HDR video mapped to SDR and an upscaled one into OutputFramebuffer(), the window's buffer).
//
// A frame of Kodi (CApplication::Render()): BeginGuiComposite(); the GUI pass, in which the full-screen window draws
// the video where it is drawn in that pass, with its black bars (CGUIWindowFullScreen::Render(): Render(clear), the
// geometry clear that is Kodi's default), and the OSD over it; where the GUI is composited, EndGuiComposite() (the
// window's buffer cleared black: the bars), the video layer (CGUIWindowFullScreen::RenderEx(): Render(false, 255,
// false), no bars) and the GUI's FBO composited over the window, its colours converted for the output (CompositeGui()).
// A renderer whose video is under a composited GUI (HDR passed through, SDR in a wide container) is no GUI layer: its
// video is drawn in the video layer, after the GUI. In a frame where BeginGuiComposite() fails (no FBO: out of the GPU's
// memory; the composite turned off: a shader that could not be made again for a change of range, or the composite
// ended before the renderer is configured again), the GUI went into the window's buffer itself, and the video drawn
// after it covered it, every frame for as long as that lasts, with what the buffer held before left in the bars. Such a
// frame now draws the video in the GUI pass, under the GUI (CRenderManager::Render(), VideoInGuiPass()).
//
// The window at 1920x1200 (AR glasses: a 16:9 video with bars above and below), and at 1920x1080, in 2D, and at
// 1920x1200 for a 3D video shown in 2D (the stereo mode MONO); the OSD an opaque bar over the bottom of the picture and
// the bar under it, and a panel at 50 % over the picture. Each case: SDR; SDR in a wide container; HDR mapped to SDR
// (the bridge's copy); HDR mapped to SDR in a wide container; HDR passed through; SDR upscaled (the bridge's copy); HDR
// passed through and upscaled; and each that composites with the composite failing: the FBO never made (every frame),
// the composite turned off after a frame, the FBO made in the second frame, the composite back after a frame without
// it. Every pixel of the last frame: the OSD over the picture where they overlap (its colours converted where the GUI
// is composited, as drawn where not), the OSD over the black bar, the picture and the black bars everywhere else
// (nothing of what the buffer held before, green, nor of the FBO's memory, magenta). The frames whose composite does
// not fail: the same bytes as with the rule before. And the callers in the tree (KODI_TREE).
//
// Built with -DOLD_RULE (the video drawn in the GUI pass by a GUI layer only, as before), the cases whose last frame is
// not composited must fail. Prints "ok:"/"FAIL:" lines and "<n> failed".
#include "cores/VideoPlayer/VideoRenderers/VideoInGuiPass.h"
#include "rendering/StereoViews.h"
#include "rendering/gles/GuiCompositeClear.h"
#include "windowing/gbm/WholeBuffer.h"

extern "C"
{
#include "dvbridge_gl_pack.h"
}

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef KODI_TREE
#error "KODI_TREE: the Kodi tree under test"
#endif

using KODI::RENDERING::VideoInGuiPass;
using KODI::RENDERING::STEREO_VIEWS::ForEachView;
namespace GBM = KODI::WINDOWING::GBM;

static int failures = 0;
static void check(bool ok, const std::string& what, const std::string& detail = {})
{
  std::printf("%s: %s%s%s\n", ok ? "ok" : "FAIL", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
  failures += !ok;
}

// ---------------------------------------------------------------------------------------------- GL helpers
static GLuint Compile(GLenum type, const char* src)
{
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, nullptr);
  glCompileShader(s);
  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok)
  {
    char log[1024];
    glGetShaderInfoLog(s, sizeof(log), nullptr, log);
    std::printf("FAIL: shader: %s\n", log);
    ++failures;
  }
  return s;
}
static GLuint Program(const char* vs, const char* fs)
{
  GLuint p = glCreateProgram();
  glAttachShader(p, Compile(GL_VERTEX_SHADER, vs));
  glAttachShader(p, Compile(GL_FRAGMENT_SHADER, fs));
  glBindAttribLocation(p, 0, "pos");
  glBindAttribLocation(p, 1, "tex");
  glLinkProgram(p);
  return p;
}
static const char* VS = "#version 300 es\nin vec2 pos; in vec2 tex; out vec2 t;\n"
                        "void main() { t = tex; gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char* FS_COL = "#version 300 es\nprecision mediump float; uniform vec4 col; in vec2 t; out vec4 c;\n"
                            "void main() { c = col; }\n";
// the composite of the GUI's FBO: its colours (un-premultiplied) converted for the output, here halved, and blended
// over the window by their alpha (CompositeGui(): CGuiCompositeShaderGLES)
static const char* FS_COMPOSITE =
    "#version 300 es\nprecision highp float; uniform sampler2D s; in vec2 t; out vec4 c;\n"
    "void main() { vec4 g = texture(s, t); vec3 rgb = g.a > 0.0 ? g.rgb / g.a : vec3(0.0);\n"
    "  c = vec4(rgb * 0.5, g.a); }\n";
static GLuint g_col = 0, g_composite = 0;

static void Quad(const float pos[8], const float tex[8])
{
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, tex);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glDisableVertexAttribArray(0);
  glDisableVertexAttribArray(1);
}
static GLuint Texture(int w, int h, const std::vector<uint8_t>* data)
{
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data ? data->data() : nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return t;
}
static GLuint Framebuffer(GLuint tex)
{
  GLuint f = 0;
  glGenFramebuffers(1, &f);
  glBindFramebuffer(GL_FRAMEBUFFER, f);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  return f;
}

// ---------------------------------------------------------------------------------------------- the colours
// the picture (its left half and its right half, so that a picture out of place shows), what of the bridge's picture
// is outside its place (never copied), the OSD's bar (opaque) and panel (at 50 %), black, what the window's buffer held
// before the frame (green) and what the FBO's memory held when it was made (magenta)
static const uint8_t PIC_L[3] = {200, 40, 40}, PIC_R[3] = {40, 40, 200}, OUTSIDE[3] = {220, 220, 0};
static const uint8_t OSD[3] = {240, 240, 240}, PANEL[3] = {0, 160, 160}, BLACK[3] = {0, 0, 0};
static const uint8_t MEMORY[3] = {255, 0, 255};
static const float PANEL_ALPHA = 0.5f;

static std::vector<uint8_t> Solid(int w, int h, const uint8_t c[3])
{
  std::vector<uint8_t> d(static_cast<size_t>(w) * h * 4);
  for (size_t i = 0; i < d.size(); i += 4)
  {
    std::memcpy(&d[i], c, 3);
    d[i + 3] = 255;
  }
  return d;
}

struct Rect
{
  int x, y, w, h; // from the top left of the window, as Kodi's rectangles and the bridge's are
  bool In(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// a rectangle of a window w x h whose first row is the bottom one (as the window's buffer is)
static void Fill(const Rect& r, int w, int h, const uint8_t c[3], float alpha = 1.0f)
{
  if (r.w <= 0 || r.h <= 0)
    return;
  const float x0 = 2.0f * r.x / w - 1.0f, x1 = 2.0f * (r.x + r.w) / w - 1.0f;
  const float y0 = 1.0f - 2.0f * (r.y + r.h) / h, y1 = 1.0f - 2.0f * r.y / h;
  const float pos[8] = {x0, y0, x1, y0, x0, y1, x1, y1};
  const float tex[8] = {0, 0, 1, 0, 0, 1, 1, 1};
  glUseProgram(g_col);
  glUniform4f(glGetUniformLocation(g_col, "col"), c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f, alpha);
  Quad(pos, tex);
}

// ---------------------------------------------------------------------------------------------- the frame
struct Case
{
  const char* name;
  bool guiLayer; // CBaseRenderer::IsGuiLayer()
  bool under; // CBaseRenderer::UnderGuiComposite()
  bool copier; // drawn by the bridge's copy (an HDR video mapped to SDR, an upscaled one)
  bool composite; // the window system composites the GUI (SetGuiCompositing(), SetSdrWide())
};
enum class Fail
{
  NONE,
  NO_FBO, // CFrameBufferObject::CreateAndBindToTexture() fails: no memory for the FBO
  OFF, // the composite is off (m_guiCompositing): its shader not made again, or ended before the renderer
};
enum class Rule
{
  NOW,
  BEFORE,
};
struct Output
{
  int w, h;
  RenderStereoMode mode;
  const char* name;
};

struct Scene
{
  Output out;
  Case c;
  Rule rule;
  dvbridge_gl_copier* copier;
  GLuint picture; // the bridge's picture: the window's size, its rows from the top
  Rect place, bar, panel;
  // the window system
  GLuint bufferTex = 0, buffer = 0; // the window's buffer (OutputFramebuffer())
  GLuint fboTex = 0, fbo = 0; // the GUI's FBO
  bool fboClean = false;
  bool passUncomposited = false; // CWinSystemBase::GuiPassUncomposited()
};

// CWinSystemGbmGLESContext::BeginGuiComposite(true), as far as the FBO goes
static bool BeginGuiComposite(Scene& s, Fail fail)
{
  const int w = s.out.w, h = s.out.h;
  s.passUncomposited = true;
  if (!s.c.composite || fail == Fail::OFF)
    return false;
  if (!s.fbo)
  {
    if (fail == Fail::NO_FBO)
      return false;
    const std::vector<uint8_t> memory = Solid(w, h, MEMORY);
    s.fboTex = Texture(w, h, &memory);
    s.fbo = Framebuffer(s.fboTex);
    s.fboClean = false;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, s.fbo);
  if (!s.fboClean)
  {
    GBM::ClearWhole(w, h, 0.0f, 0.0f, 0.0f, 0.0f);
    s.fboClean = true;
  }
  s.passUncomposited = false;
  return true;
}
// EndGuiComposite(): back to the window, cleared to the black of the bars
static void EndGuiComposite(Scene& s)
{
  glBindFramebuffer(GL_FRAMEBUFFER, s.buffer);
  const float black = KODI::RENDERING::GLES::GuiCompositeClearBlack(false, false);
  const GBM::CWholeBuffer whole(s.out.w, s.out.h);
  glClearColor(black, black, black, 0.0f);
  glClear(GL_COLOR_BUFFER_BIT);
}
// CompositeGui(): the FBO over the window (the GUI drew something: the OSD)
static void CompositeGui(Scene& s)
{
  s.fboClean = false;
  glBindFramebuffer(GL_FRAMEBUFFER, s.buffer);
  glViewport(0, 0, s.out.w, s.out.h);
  glEnable(GL_BLEND);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glUseProgram(g_composite);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, s.fboTex);
  const float pos[8] = {-1, -1, 1, -1, -1, 1, 1, 1};
  const float tex[8] = {0, 0, 1, 0, 0, 1, 1, 1};
  Quad(pos, tex);
  glDisable(GL_BLEND);
}

// the renderer: the black bars where it clears (DrawBlackBars(): the window less the destination), and the picture,
// Kodi's own or the bridge's copy into the window's buffer (whatever framebuffer is bound)
static void DrawVideo(Scene& s, bool clear)
{
  const int w = s.out.w, h = s.out.h;
  const Rect& p = s.place;
  glDisable(GL_BLEND);
  if (clear)
  {
    Fill({0, 0, w, p.y}, w, h, BLACK);
    Fill({0, p.y + p.h, w, h - p.y - p.h}, w, h, BLACK);
    Fill({0, p.y, p.x, p.h}, w, h, BLACK);
    Fill({p.x + p.w, p.y, w - p.x - p.w, p.h}, w, h, BLACK);
  }
  if (s.c.copier)
  {
    const dvbridge_gl_rect place{p.x, p.y, p.w, p.h};
    if (!dvbridge_gl_copy_moved(s.copier, s.picture, s.buffer, w, h, &place, &place, 0, 0, true, false))
      check(false, "the bridge's copy of the picture");
  }
  else
  {
    Fill({p.x, p.y, p.w / 2, p.h}, w, h, PIC_L);
    Fill({p.x + p.w / 2, p.y, p.w - p.w / 2, p.h}, w, h, PIC_R);
  }
}
// CRenderManager::Render(clear, flags, alpha, gui)
static void Render(Scene& s, bool clear, bool gui)
{
  const bool inGuiPass = s.rule == Rule::BEFORE
                             ? s.c.guiLayer
                             : VideoInGuiPass(s.c.guiLayer, s.c.under, s.passUncomposited);
  if (!gui && inGuiPass)
    return;
  if (!gui || inGuiPass)
    DrawVideo(s, clear);
}
// the OSD, drawn after the full-screen window in the GUI pass, blended as Kodi's GUI textures are (CGUITextureGLES)
static void DrawOsd(Scene& s)
{
  glEnable(GL_BLEND);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
  Fill(s.bar, s.out.w, s.out.h, OSD);
  Fill(s.panel, s.out.w, s.out.h, PANEL, PANEL_ALPHA);
  glDisable(GL_BLEND);
}
// CApplication::Render()
static void Frame(Scene& s, Fail fail)
{
  const int w = s.out.w, h = s.out.h;
  // what the window's buffer of this frame holds before it is drawn: another frame's (green)
  glBindFramebuffer(GL_FRAMEBUFFER, s.buffer);
  glViewport(0, 0, w, h);
  GBM::ClearWhole(w, h, 0.0f, 1.0f, 0.0f, 1.0f);
  const bool compositing = BeginGuiComposite(s, fail);
  ForEachView(
      s.out.mode, [](RenderStereoView) {},
      [&]
      {
        Render(s, true, true);
        DrawOsd(s);
      });
  if (compositing)
    EndGuiComposite(s);
  Render(s, false, false);
  if (compositing)
    CompositeGui(s);
}

static std::vector<uint8_t> Run(Scene s, const std::vector<Fail>& fails)
{
  const int w = s.out.w, h = s.out.h;
  s.bufferTex = Texture(w, h, nullptr);
  s.buffer = Framebuffer(s.bufferTex);
  for (const Fail f : fails)
    Frame(s, f);
  std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, s.buffer);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &s.buffer);
  glDeleteTextures(1, &s.bufferTex);
  if (s.fbo)
  {
    glDeleteFramebuffers(1, &s.fbo);
    glDeleteTextures(1, &s.fboTex);
  }
  return px;
}

// ---------------------------------------------------------------------------------------------- the last frame
enum Where
{
  OSD_PICTURE,
  OSD_BARS,
  REST,
};
struct Want
{
  int rgb[3];
  int tolerance;
  Where where;
};
// the pixel at (x, y) from the top: the OSD over what is under it (the picture or a black bar), its colours halved
// where the GUI was composited
static Want Expected(const Scene& s, bool composited, int x, int y)
{
  const bool picture = s.place.In(x, y);
  const uint8_t* under = !picture ? BLACK : x < s.place.x + s.place.w / 2 ? PIC_L : PIC_R;
  Want w{};
  for (int i = 0; i < 3; ++i)
  {
    if (s.bar.In(x, y))
      w.rgb[i] = composited ? OSD[i] / 2 : OSD[i];
    else if (s.panel.In(x, y))
      w.rgb[i] = static_cast<int>((composited ? PANEL[i] * 0.5f : PANEL[i]) * PANEL_ALPHA +
                                  under[i] * (1.0f - PANEL_ALPHA) + 0.5f);
    else
      w.rgb[i] = under[i];
  }
  w.tolerance = s.panel.In(x, y) && !s.bar.In(x, y) ? 2 : 0;
  w.where = s.bar.In(x, y) || s.panel.In(x, y) ? (picture ? OSD_PICTURE : OSD_BARS) : REST;
  return w;
}
static void CheckLast(const Scene& s, const std::vector<uint8_t>& px, bool composited, const std::string& name)
{
  const int w = s.out.w, h = s.out.h;
  long wrong[3] = {0, 0, 0}, total[3] = {0, 0, 0};
  std::string first[3];
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
    {
      const uint8_t* p = &px[(static_cast<size_t>(h - 1 - y) * w + x) * 4];
      const Want want = Expected(s, composited, x, y);
      ++total[want.where];
      bool ok = true;
      for (int i = 0; i < 3; ++i)
        ok = ok && std::abs(p[i] - want.rgb[i]) <= want.tolerance;
      if (!ok && wrong[want.where]++ == 0)
      {
        char d[128];
        std::snprintf(d, sizeof(d), "the first at %d,%d: %u,%u,%u, not %d,%d,%d", x, y, p[0], p[1], p[2], want.rgb[0],
                      want.rgb[1], want.rgb[2]);
        first[want.where] = d;
      }
    }
  const auto detail = [&](Where where)
  { return std::to_string(wrong[where]) + " of " + std::to_string(total[where]) + " pixels wrong; " + first[where]; };
  check(wrong[OSD_PICTURE] == 0,
        name + ": the OSD over the picture where they overlap (" +
            (composited ? "its colours converted for the output" : "its colours as drawn") + ")",
        wrong[OSD_PICTURE] ? detail(OSD_PICTURE) : "");
  if (total[OSD_BARS])
    check(wrong[OSD_BARS] == 0, name + ": the OSD over the black bar under the picture",
          wrong[OSD_BARS] ? detail(OSD_BARS) : "");
  check(wrong[REST] == 0,
        name + ": the picture and the black bars everywhere else (nothing the buffer held before, nothing of the "
               "FBO's memory)",
        wrong[REST] ? detail(REST) : "");
}

// ---------------------------------------------------------------------------------------------- the callers
static std::string Read(const std::string& path)
{
  std::ifstream in(path);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
static std::string NoSpace(std::string s)
{
  s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return std::isspace(c); }), s.end());
  return s;
}
static std::string Body(const std::string& text, const std::string& head)
{
  const size_t at = text.find(head + "\n{");
  if (at == std::string::npos)
    return {};
  const size_t end = text.find("\n}\n", at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}
static size_t Count(const std::string& s, const std::string& what)
{
  size_t n = 0;
  for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + what.size()))
    ++n;
  return n;
}
static bool Has(const std::string& s, const std::string& what)
{
  return s.find(what) != std::string::npos;
}
static void Caller()
{
  const std::string tree(KODI_TREE);
  const std::string render = NoSpace(Body(Read(tree + "/xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp"),
                                          "void CRenderManager::Render(bool clear, DWORD flags, DWORD alpha, bool gui)"));
  check(Has(render, "constboolguiLayer=m_pRenderer->IsGuiLayer();constboolinGuiPass=KODI::RENDERING::VideoInGuiPass("
                    "guiLayer,m_pRenderer->UnderGuiComposite(),CServiceBroker::GetWinSystem()->GuiPassUncomposited());") &&
            Count(render, "IsGuiLayer()") == 1,
        "CRenderManager::Render(): where the video is drawn decided once, by VideoInGuiPass() (the renderer and the "
        "window system asked), and by nothing else",
        std::to_string(Count(render, "IsGuiLayer()")) + " IsGuiLayer()");
  check(Has(render, "if(!gui&&inGuiPass)return;") && Has(render, "boolpresented=false;if(!gui||inGuiPass)"),
        "CRenderManager::Render(): the video drawn in the pass that VideoInGuiPass() says, once a frame");
  check(Has(render, "if(presented&&!guiLayer)"),
        "CRenderManager::Render(): the HDR subtitles of a renderer under the composite right after its video, also "
        "where it is drawn in the GUI pass");
  check(Has(render, "if(gui){if(!inGuiPass)m_pRenderer->Update();"),
        "CRenderManager::Render(): the renderer kept up to date in the GUI pass where its video is not drawn there");

  const std::string gles = Read(tree + "/xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const std::string begin = NoSpace(Body(gles, "bool CWinSystemGbmGLESContext::BeginGuiComposite(bool guiWillRender)"));
  const std::string end = "m_guiPassUncomposited=false;returntrue;";
  check(Has(begin, "m_guiPassUncomposited=guiWillRender;if(!m_guiCompositing)returnfalse;") &&
            begin.size() >= end.size() && begin.compare(begin.size() - end.size(), end.size(), end) == 0 &&
            Count(begin, "m_guiPassUncomposited=") == 2 && Count(begin, "returntrue;") == 2,
        "BeginGuiComposite(): a GUI pass that runs is uncomposited from the start, until the FBO is bound and "
        "cleared at its end (a GUI pass left out is none)");
  check(Has(NoSpace(Body(gles, "bool CWinSystemGbmGLESContext::GuiPassUncomposited() const")),
            "if(BridgeDraws())returnfalse;#endifreturnm_guiPassUncomposited;") &&
            Has(NoSpace(Read(tree + "/xbmc/windowing/gbm/WinSystemGbmGLESContext.h")),
                "boolBridgeDraws()const{returnm_outputHandover.HoldsOutput()&&!m_tunnelWindow;}"),
        "GuiPassUncomposited(): never while native output holds the output (its picture is drawn into a frame of "
        "its own)");
  check(Has(NoSpace(Body(Read(tree + "/xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp"),
                         "bool CLinuxRendererGLES::UnderGuiComposite()")),
            "if(m_dvRequested)returnfalse;#endifreturn!IsGuiLayer();"),
        "CLinuxRendererGLES::UnderGuiComposite(): no GUI layer, not native output (Dolby Vision, HDR over the "
        "tunnel: the bridge's frame)");
  check(Has(NoSpace(Read(tree + "/xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender/RendererDRMPRIMEGLES.h")),
            "boolUnderGuiComposite()override{returnm_hdrFboActive;}") &&
            Has(NoSpace(Read(tree + "/xbmc/cores/VideoPlayer/VideoRenderers/BaseRenderer.h")),
                "virtualboolUnderGuiComposite(){returnfalse;}") &&
            Has(NoSpace(Read(tree + "/xbmc/windowing/WinSystem.h")),
                "virtualboolGuiPassUncomposited()const{returnfalse;}"),
        "the other renderers (a plane of their own) and window systems: as before");
  const std::string app = NoSpace(Read(tree + "/xbmc/application/Application.cpp"));
  const size_t a = app.find("BeginGuiComposite(guiWillRender);"), b = app.find("->EndGuiComposite();"),
               c = app.find("GetWindowManager().RenderEx();"), d = app.find("->CompositeGui();");
  const std::string full = NoSpace(Read(tree + "/xbmc/video/windows/GUIWindowFullScreen.cpp"));
  check(a != std::string::npos && b != std::string::npos && c != std::string::npos && d != std::string::npos &&
            a < b && b < c && c < d && Has(full, "appPlayer->Render(clear,255);") &&
            Has(full, "appPlayer->Render(false,255,false);"),
        "CApplication::Render() and CGUIWindowFullScreen: the frame as it is drawn here");
}

int main()
{
  auto getDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay display = getDisplay ? getDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                                  : EGL_NO_DISPLAY;
  EGLint major = 0, minor = 0;
  if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
  {
    std::printf("FAIL: no EGL display without a window (Mesa's surfaceless platform)\n1 failed\n");
    return 1;
  }
  const EGLint configAttribs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                  EGL_RED_SIZE, 8, EGL_NONE};
  EGLConfig config;
  EGLint count = 0;
  eglChooseConfig(display, configAttribs, &config, 1, &count);
  // (OpenGL ES 3.1, as the bridge's copy is drawn with)
  const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext context = count ? eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs) : EGL_NO_CONTEXT;
  if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context))
  {
    std::printf("FAIL: no OpenGL ES 3.1 context\n1 failed\n");
    return 1;
  }
  std::printf("GL_RENDERER %s, GL_VERSION %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
  g_col = Program(VS, FS_COL);
  g_composite = Program(VS, FS_COMPOSITE);
  glUseProgram(g_composite);
  glUniform1i(glGetUniformLocation(g_composite, "s"), 0);
  dvbridge_gl_copier* copier = dvbridge_gl_copier_create();
  if (!copier)
  {
    std::printf("FAIL: no copier of the bridge\n1 failed\n");
    return 1;
  }

#ifdef OLD_RULE
  const Rule rule = Rule::BEFORE;
  std::printf("the rule before the fix (OLD_RULE): it must fail\n");
#else
  const Rule rule = Rule::NOW;
#endif

  // the rule itself, and native output (Dolby Vision, HDR over the tunnel: no GUI layer, not under the composite, and
  // the window system says no uncomposited pass while it holds the output)
  check(VideoInGuiPass(true, false, false) && VideoInGuiPass(true, false, true) && !VideoInGuiPass(false, true, false) &&
            VideoInGuiPass(false, true, true) && !VideoInGuiPass(false, false, true) &&
            !VideoInGuiPass(false, false, false),
        "VideoInGuiPass(): a GUI layer in the GUI pass; a video under the composite there only in a pass that is not "
        "composited; native output and a plane of its own never");

  const Case cases[] = {
      {"SDR", true, false, false, false},
      {"SDR in a wide container", false, true, false, true},
      {"HDR mapped to SDR", true, false, true, false},
      {"HDR mapped to SDR in a wide container", false, true, true, true},
      {"HDR passed through", false, true, false, true},
      {"SDR upscaled", true, false, true, false},
      {"HDR passed through, upscaled", false, true, true, true},
  };
  struct Sequence
  {
    const char* name;
    std::vector<Fail> fails;
  };
  const Sequence failing[] = {
      {"the FBO never made (every frame)", {Fail::NO_FBO, Fail::NO_FBO, Fail::NO_FBO}},
      {"the composite turned off after a frame", {Fail::NONE, Fail::OFF, Fail::OFF}},
      {"the FBO made in the second frame", {Fail::NO_FBO, Fail::NONE}},
      {"the composite back after a frame without it", {Fail::NONE, Fail::OFF, Fail::NONE}},
  };
  const Output outputs[] = {
      {1920, 1200, RenderStereoMode::OFF, "1920x1200 (AR glasses), 2D"},
      {1920, 1080, RenderStereoMode::OFF, "1920x1080, 2D"},
      {1920, 1200, RenderStereoMode::MONO, "1920x1200, a 3D video shown in 2D"},
  };
  for (const Output& out : outputs)
  {
    // the bridge's picture: the window's size, the picture at its place, the rest a colour that is never copied
    const Rect place{0, (out.h - 1080) / 2, 1920, 1080};
    std::vector<float> data(static_cast<size_t>(out.w) * out.h * 4);
    for (int y = 0; y < out.h; ++y)
      for (int x = 0; x < out.w; ++x)
      {
        const uint8_t* c = !place.In(x, y) ? OUTSIDE : x < place.x + place.w / 2 ? PIC_L : PIC_R;
        float* t = &data[(static_cast<size_t>(y) * out.w + x) * 4];
        for (int i = 0; i < 3; ++i)
          t[i] = c[i] / 255.0f;
        t[3] = 1.0f;
      }
    GLuint picture = 0;
    glGenTextures(1, &picture);
    glBindTexture(GL_TEXTURE_2D, picture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, out.w, out.h);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, out.w, out.h, GL_RGBA, GL_FLOAT, data.data());

    for (const Case& c : cases)
    {
      Scene s{out, c, rule, copier, picture, place, {160, out.h - 150, 1600, 110}, {760, 300, 400, 300}};
      const std::string name = std::string(out.name) + ", " + c.name;
      // two frames whose composite does not fail: the OSD over the picture, and the same bytes as before
      const std::vector<Fail> plain{Fail::NONE, Fail::NONE};
      const std::vector<uint8_t> now = Run(s, plain);
      CheckLast(s, now, c.composite, name);
      Scene other = s;
      other.rule = rule == Rule::NOW ? Rule::BEFORE : Rule::NOW;
      check(Run(other, plain) == now, name + ": the same bytes as with the rule before");
      if (!c.composite)
        continue;
      for (const Sequence& q : failing)
        CheckLast(s, Run(s, q.fails), q.fails.back() == Fail::NONE, name + ", " + q.name);
    }
    glDeleteTextures(1, &picture);
  }
  Caller();

  dvbridge_gl_copier_destroy(copier);
  eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(display, context);
  eglTerminate(display);
  std::printf("%d failed\n", failures);
  return failures ? 1 : 0;
}
