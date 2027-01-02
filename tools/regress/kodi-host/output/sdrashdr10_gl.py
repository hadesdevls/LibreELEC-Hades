#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Emit a C++ test of an SDR video sent in HDR10 (videoscreen.hadessdrashdr10) as the window system draws it.

The functions are those of the tree under test (WinSystemGbmGLESContext.cpp: what is decided for a video, the
framebuffer of its picture, its conversion into the window), with the shaders of the tree (gles_gui_composite) on Mesa's
software OpenGL ES 3 and the curve of tools/dvbridge. The settings, the display and Kodi's framebuffer class are
modeled. The colours expected are made here in doubles, from BT.1886, BT.2087, ST 2084 and the formula of the curve.
"""
import sys
from pathlib import Path

k = Path(sys.argv[1])
gbm = k / 'xbmc/windowing/gbm'
window = (gbm / 'WinSystemGbmGLESContext.cpp').read_text()
header = (gbm / 'WinSystemGbmGLESContext.h').read_text()
shader = (k / 'xbmc/rendering/gles/GuiCompositeShaderGLES.cpp').read_text()


def function(src, signature):
    assert src.count('\n' + signature) == 1, signature
    i = src.index('\n' + signature)
    return src[i:src.index('\n}', i)] + '\n}'


def between(src, start, end):
    i = src.index(start)
    return src[i:src.index(end, i)]


print(r'''
#include "HDR10TunnelWindow.h"
#include "SdrAsHdr10.h"
#include "WholeBuffer.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
extern "C" {
#include "dvbridge_graphics.h"
}
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#define DVBRIDGE_BRIGHTER_MIDTONES 2
static int failures = 0, checks = 0;
static void check(bool ok, const std::string& what, const std::string& detail = {})
{
  ++checks;
  std::printf("%s: %s%s%s\n", ok ? "ok" : "FAIL", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
  failures += !ok;
}

enum { LOGINFO, LOGWARNING };
static int warnings = 0;
struct CLog
{
  template<typename... T> static void Log(int level, const char*, T&&...) { warnings += level == LOGWARNING; }
};
namespace StringUtils { template<typename... T> std::string Format(const char* f, T&&...) { return f; } }
namespace UTILS { double PqLevelToNits(unsigned code)
{
  const double p = std::pow(code / 4095.0, 1 / 78.84375);
  return 10000 * std::pow(std::fmax(p - 0.8359375, 0) / (18.8515625 - 18.6875 * p), 1 / 0.1593017578125);
} }

// ---- what Kodi gives: the settings, the display, the video
static std::map<std::string, int> values;
static int asked = 0; // what is asked of the display, of the output and of the other settings
struct CSettings
{
  static constexpr const char* SETTING_VIDEOSCREEN_HADESDVHDR10MAP = "map";
  static constexpr const char* SETTING_VIDEOSCREEN_HADESDVHDR10PEAK = "peak";
  bool GetSetting(const std::string& id) const { return values.count(id) != 0; }
  int GetInt(const std::string& id) const { return values.at(id); }
};
static std::shared_ptr<CSettings> SettingsNow() { return std::make_shared<CSettings>(); }
static bool Hdr10MenusAsSdrSetting() { ++asked; return false; }
static void DVBrighterShape(const std::shared_ptr<CSettings>&, unsigned, int& start, int& held)
{
  start = values["start"];
  held = values["held"];
}
static std::string DVBrighterShapeText(int, int) { return {}; }
enum class RenderStereoMode { OFF, ON };
struct Gfx { RenderStereoMode GetStereoMode() const { return RenderStereoMode::OFF; } };
static Gfx& GetGfxContext() { static Gfx g; return g; }
struct VideoPicture
{
  unsigned video = 1;
  bool sdr = true;
  int iWidth = 1920, iHeight = 1080;
  void SetParams(const VideoPicture& p) { *this = p; }
};
static unsigned ProfileVideoOf(const VideoPicture& p) { return p.video; }

// ---- Kodi's framebuffer, and the composite shader with the sources of the tree
static bool fboFails = false;
struct CFrameBufferObject
{
  GLuint fbo = 0, tex = 0;
  bool valid = false;
  bool IsValid() const { return valid; }
  bool Initialize() { glGenFramebuffers(1, &fbo); return !fboFails; }
  bool CreateAndBindToTexture(GLenum target, int w, int h, GLenum format, GLenum type)
  {
    glGenTextures(1, &tex);
    glBindTexture(target, tex);
    glTexImage2D(target, 0, format, w, h, 0, GL_RGBA, type, nullptr);
    for (GLenum p : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
      glTexParameteri(target, p, GL_LINEAR);
    for (GLenum p : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T})
      glTexParameteri(target, p, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, tex, 0);
    return valid = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  }
  bool BeginRender() { glBindFramebuffer(GL_FRAMEBUFFER, fbo); return valid; }
  GLuint Texture() const { return tex; }
  void Cleanup()
  {
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fbo = tex = 0;
    valid = false;
  }
};
static GLuint Compile(GLenum type, const std::string& file, const std::string& defines)
{
  std::ifstream f(std::string(KODI_TREE) + "/system/shaders/GLES/2.0/" + file);
  std::stringstream s;
  s << f.rdbuf();
  std::string src = s.str();
  src.insert(src.find('\n', src.find("#version")) + 1, defines);
  const GLuint id = glCreateShader(type);
  const char* p = src.c_str();
  glShaderSource(id, 1, &p, nullptr);
  glCompileShader(id);
  GLint ok = 0;
  glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
  check(ok != 0, file + " compiles");
  return id;
}
class CGuiCompositeShaderGLES
{
public:
  CGuiCompositeShaderGLES(int white, const std::string& defines) : m_white(white)
  {
    m_prog = glCreateProgram();
    glAttachShader(m_prog, Compile(GL_VERTEX_SHADER, "gles_gui_composite.vert", defines));
    glAttachShader(m_prog, Compile(GL_FRAGMENT_SHADER, "gles_gui_composite.frag", defines));
    glLinkProgram(m_prog);
  }
  bool IsPQ() const { return pq; }
  bool CanExpand() const { return At("u_expand") >= 0; }
  int GetReferenceWhite() const { return m_white; }
  float GetGamma() const { return 2.4f; }
  static const char* CurveName(float) { return ""; }
  void SetProjection(const GLfloat* p) { m_proj = p; }
  void SetExpansion(unsigned int knee, unsigned int white, unsigned int top);
  void ClearExpansion() { SetExpansion(0, 0, 0); }
  GLint GetPosLoc() const { return glGetAttribLocation(m_prog, "a_pos"); }
  GLint GetTexLoc() const { return glGetAttribLocation(m_prog, "a_tex"); }
  // (as OnEnabled() of the tree sets them, for PQ)
  void Enable()
  {
    glUseProgram(m_prog);
    glUniformMatrix4fv(At("u_proj"), 1, GL_FALSE, m_proj);
    glUniform1i(At("u_samp"), 0);
    glUniform1f(At("u_ootfGamma"), 0.0f);
    glUniform1f(At("u_pqPeak"), 0.0203f * m_white / 100.0f);
    glUniform1f(At("u_hlgWhite"), 1.0f);
    glUniform1f(At("u_sdrWide"), 0.0f);
    glUniform1f(At("u_guiGamma"), 2.4f);
    glUniform3f(At("u_expand"), m_expand[0], m_expand[1], m_expand[2]);
  }
  void Disable() { glUseProgram(0); }
  bool Expands() const { return m_expand[2] > 0; }
  bool pq = true;

private:
  GLint At(const char* n) const { return glGetUniformLocation(m_prog, n); }
  GLuint m_prog = 0;
  int m_white;
  const GLfloat* m_proj = nullptr;
  float m_expand[3]{};
};
''')
print(function(shader, 'void CGuiCompositeShaderGLES::SetExpansion('))
print(r'''
using KODI::WINDOWING::GBM::CHdr10Menus;
using KODI::WINDOWING::GBM::ClearWhole;
using KODI::WINDOWING::GBM::CSdrAsHdr10;
static CHdr10Menus::Metadata told;
static void Hdr10PictureOf(VideoPicture&, const CHdr10Menus::Metadata& m, int, int) { told = m; }
struct CWinSystemGbm
{
  int sent = 0;
  bool takes = true;
  bool SetHDR(const VideoPicture*) { ++sent; return takes; }
};
constexpr int EGL_ES3 = 1;
#undef EGL_OPENGL_ES3_BIT
#define EGL_OPENGL_ES3_BIT EGL_ES3
struct CWinSystemGbmGLESContext : CWinSystemGbm
{
  int m_nWidth = 96, m_nHeight = 64, m_renderableType = EGL_ES3;
  bool m_guiCompositing = true, m_linkDither = false;
  bool hdrOn = true, display = true;
  double declared = 1000;
  int white = 100;
  unsigned hotplugs = 1;
  std::unique_ptr<CGuiCompositeShaderGLES> m_compositeShader;
  bool IsHDRDisplaySettingEnabled() { ++asked; return hdrOn; }
  bool Hdr10MenusDisplay() { ++asked; return display; }
  double DisplayHdrPeak() const { ++asked; return declared; }
  unsigned DVMenusHotplugs() const { return hotplugs; }
  int GuiWhiteForOutput() const { return white; }
  bool DVMenusSdrPicture(const VideoPicture& p) const { return p.sdr; }
  // (3.1.1) the tunnel takes the picture that it would be made into: only the work is asked
  bool tunnel = false;
  bool Hdr10TunnelWanted(const VideoPicture& p, const KODI::WINDOWING::GBM::HDR10_TUNNEL::Work* work)
  {
    return tunnel && work && work->drawn == KODI::WINDOWING::GBM::HDR10_TUNNEL::Drawn::SDR && !work->upscaled &&
           work->large == (p.iWidth > 1920);
  }
  void NoteSourceColour(const VideoPicture*) {}
  CFrameBufferObject m_dvMenusSdrFbo;
  int m_dvMenusSdrFboWidth = 0, m_dvMenusSdrFboHeight = 0;
  unsigned m_dvMenusSdrPass = 1, m_dvMenusSdrCleared = 0, m_dvMenusSdrDrawn = 0;
  bool m_dvMenusSdrFboFailed = false, m_dvMenusSdrBound = false;
  GLint m_dvMenusSdrPrevious = 0;
  bool BindSdrVideoFbo(const char* whose);
  void DrawSdrVideoInto(GLuint target, int width, int height, bool topFirst, const dvbridge_graphics_range* expand);
  bool SdrAsHdr10Wanted(const VideoPicture& picture, float fps);
  void SdrAsHdr10Picture(const VideoPicture& picture, VideoPicture& output);
  bool SdrAsHdr10Begin(const VideoPicture& picture, float fps);
  void SdrAsHdr10Failed(const char* why);
  bool BeginSdrAsHdr10Video();
  void EndSdrAsHdr10Video();
''')
print(between(header, '  struct SdrAsHdr10Choice\n', '\n  std::atomic<const char*> m_sdrAsHdr10Shown'))
print('  std::atomic<const char*> m_sdrAsHdr10Shown{""};\n};')
for name in ('CWinSystemGbmGLESContext::SdrAsHdr10Choice CWinSystemGbmGLESContext::SdrAsHdr10Now(',
             'bool CWinSystemGbmGLESContext::SdrAsHdr10Wanted(', 'bool CWinSystemGbmGLESContext::SdrAsHdr10Range(',
             'void CWinSystemGbmGLESContext::SdrAsHdr10Picture(', 'bool CWinSystemGbmGLESContext::SdrAsHdr10Begin(',
             'void CWinSystemGbmGLESContext::SdrAsHdr10Failed(', 'void CWinSystemGbmGLESContext::SdrAsHdr10Update(',
             'void CWinSystemGbmGLESContext::SdrAsHdr10KeepLink8(',
             'bool CWinSystemGbmGLESContext::BeginSdrAsHdr10Video(',
             'void CWinSystemGbmGLESContext::EndSdrAsHdr10Video(', 'bool CWinSystemGbmGLESContext::BindSdrVideoFbo(',
             'void CWinSystemGbmGLESContext::DrawSdrVideoInto('):
    code = function(window, name)
    if 'SdrAsHdr10Picture(' in name:
        # (what of the picture the model has not: its HDR10+ and its range)
        for line in ('  output.hdr10PlusVsif.reset();\n', '  output.color_range = 0;\n'):
            assert code.count(line) == 1, line
            code = code.replace(line, '')
    print(code)
print(r'''
// ------------------------------------------------------------------------------------------ the colours expected
using Rgb = std::array<double, 3>;
static double Pq(double nits)
{
  const double p = std::pow(std::fmax(nits, 0) / 10000, 0.1593017578125);
  return std::pow((0.8359375 + 18.8515625 * p) / (1 + 18.6875 * p), 78.84375);
}
// the picture's code (0..1023, BT.709, full range) as PQ of BT.2020 with its white at nits, and on the curve where
// top is above the white (PQ signals)
static Rgb Expected(const std::array<int, 3>& code, double nits, double knee, double white, double top, bool limited)
{
  Rgb light{}, out{};
  for (int i = 0; i < 3; ++i)
    light[i] = nits * std::pow(code[i] / 1023.0, 2.4);
  const double m[3][3] = {{0.627403896, 0.329283038, 0.043313066},
                          {0.069097289, 0.919540395, 0.011362316},
                          {0.016391439, 0.088013308, 0.895595253}};
  for (int i = 0; i < 3; ++i)
    out[i] = Pq(m[i][0] * light[0] + m[i][1] * light[1] + m[i][2] * light[2]);
  const double y = 0.2627 * out[0] + 0.6780 * out[1] + 0.0593 * out[2];
  if (top > white && y > knee)
  {
    const double u = std::fmin((y - knee) / (white - knee), 1);
    const double up = y >= white ? std::fmax(y, top) - y : (top - white) * u * u;
    for (double& c : out)
      c = std::fmin(c + up, top);
  }
  if (limited)
    for (double& c : out)
      c = (c * 876 + 64) / 1023;
  return out;
}

// ---- the picture the renderer draws: patches of colours of their own, so that a mirrored one is seen, between bars
constexpr int BAR = 8, PATCH = 8;
static std::array<int, 3> Code(int column, int row)
{
  static const int tones[] = {0, 40, 128, 300, 512, 700, 860, 940, 1000, 1023, 600, 90};
  const int a = tones[column % 12], b = tones[(column * 5 + row * 3) % 12], c = tones[(column + row * 7) % 12];
  return row % 2 ? std::array<int, 3>{a, b, c} : std::array<int, 3>{a, a, a};
}
static void DrawPicture(int w, int h, double scale = 1.0, double alpha = 1.0)
{
  const GLboolean had = glIsEnabled(GL_SCISSOR_TEST);
  GLint box[4];
  glGetIntegerv(GL_SCISSOR_BOX, box);
  glEnable(GL_SCISSOR_TEST);
  for (int y = BAR; y < h - BAR; y += PATCH)
    for (int x = 0; x < w; x += PATCH)
    {
      const auto c = Code(x / PATCH, y / PATCH);
      glScissor(x, y, PATCH, PATCH);
      glClearColor(static_cast<float>(c[0] * scale / 1023), static_cast<float>(c[1] * scale / 1023),
                   static_cast<float>(c[2] * scale / 1023), static_cast<float>(alpha));
      glClear(GL_COLOR_BUFFER_BIT);
    }
  glScissor(box[0], box[1], box[2], box[3]);
  if (!had)
    glDisable(GL_SCISSOR_TEST);
}

static GLuint windowFbo = 0, windowTex = 0;
static void MakeWindow(int w, int h, float black)
{
  if (!windowFbo)
  {
    glGenFramebuffers(1, &windowFbo);
    glGenTextures(1, &windowTex);
  }
  glBindTexture(GL_TEXTURE_2D, windowTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glBindFramebuffer(GL_FRAMEBUFFER, windowFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, windowTex, 0);
  glDisable(GL_SCISSOR_TEST);
  glViewport(0, 0, w, h);
  glClearColor(black, black, black, 0);
  glClear(GL_COLOR_BUFFER_BIT);
}
static std::vector<float> ReadWindow(int w, int h)
{
  std::vector<float> px(static_cast<size_t>(w) * h * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, windowFbo);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, px.data());
  return px;
}

struct Mode { int value; const char* name; };
static void Frames(bool limited)
{
  const std::string range = limited ? "limited range" : "full range";
  for (const int white : {100, 200, 50})
    for (const Mode mode : {Mode{1, "as mastered"}, Mode{2, "highlights"}, Mode{3, "highlights and mid-tones"}})
      for (const int start : {0, 200})
      {
        if (start && (mode.value == 1 || white != 100))
          continue;
        CWinSystemGbmGLESContext w;
        w.white = white;
        w.m_compositeShader = std::make_unique<CGuiCompositeShaderGLES>(
            white, limited ? "#define KODI_LIMITED_RANGE\n#define KODI_LIMITED_SCALE (876.0 / 1023.0)\n"
                             "#define KODI_LIMITED_BLACK (64.0 / 1023.0)\n"
                           : "");
        values = {{CSdrAsHdr10::SETTING, mode.value}, {"start", start}, {"held", 0}};
        const float black = limited ? 64.0f / 1023.0f : 0.0f;
        MakeWindow(w.m_nWidth, w.m_nHeight, black);
        VideoPicture p;
        const std::string what = std::string(mode.name) + ", white " + std::to_string(white) + " %, " + range +
                                 (start ? ", from 200 cd/m2" : "");
        VideoPicture out;
        w.SdrAsHdr10Picture(p, out);
        if (!w.SdrAsHdr10Wanted(p, 24) || !w.SdrAsHdr10Begin(p, 24))
        {
          check(false, what, "not started");
          continue;
        }
        dvbridge_graphics_range r{};
        dvbridge_graphics_range_of(2.03 * white, &r);
        if (mode.value > 1)
          dvbridge_graphics_range_expanded_shaped(2.03 * white, mode.value == 3, start, 0,
                                                  dvbridge_graphics_pq_code(1000), &r, nullptr);
        // the box and the blending that the GUI's pass leaves
        glEnable(GL_SCISSOR_TEST);
        glScissor(3, 5, 7, 9);
        glEnable(GL_BLEND);
        glViewport(1, 2, 33, 44);
        const bool begun = w.BeginSdrAsHdr10Video();
        GLint bound = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
        check(begun && bound != static_cast<GLint>(windowFbo), what + ": drawn into a framebuffer of its own");
        DrawPicture(w.m_nWidth, w.m_nHeight);
        w.EndSdrAsHdr10Video();
        GLint after = 0, view[4]{}, box[4]{};
        GLboolean mask[4]{};
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &after);
        glGetIntegerv(GL_VIEWPORT, view);
        glGetIntegerv(GL_SCISSOR_BOX, box);
        glGetBooleanv(GL_COLOR_WRITEMASK, mask);
        check(after == static_cast<GLint>(windowFbo) && glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_BLEND) &&
                  view[0] == 1 && view[1] == 2 && view[2] == 33 && view[3] == 44 && box[0] == 3 && box[2] == 7 &&
                  mask[0] && mask[3] && !w.m_compositeShader->Expands() && glGetError() == GL_NO_ERROR,
              what + ": the state of GL is left as it was");
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        const auto px = ReadWindow(w.m_nWidth, w.m_nHeight);
        double worst = 0, brightest = 0;
        int bars = 0, alphas = 0;
        for (int y = 0; y < w.m_nHeight; ++y)
          for (int x = 0; x < w.m_nWidth; ++x)
          {
            const float* got = &px[(y * w.m_nWidth + x) * 4];
            if (y < BAR || y >= w.m_nHeight - BAR)
            {
              bars += got[0] != black || got[1] != black || got[2] != black || got[3] != 0.0f;
              continue;
            }
            const Rgb want = Expected(Code(x / PATCH, y / PATCH), 2.03 * white, r.knee / 4095.0, r.white / 4095.0,
                                      r.top / 4095.0, limited);
            for (int i = 0; i < 3; ++i)
            {
              worst = std::fmax(worst, std::fabs(got[i] - want[i]));
              brightest = std::fmax(brightest, limited ? (got[i] * 1023 - 64) / 876 : got[i]);
            }
            alphas += got[3] != 1.0f;
          }
        // (the framebuffer holds the picture in 10 bits, exactly the codes drawn here)
        char detail[96];
        std::snprintf(detail, sizeof(detail), "at most %.3f of a 10-bit code away", worst * 1023);
        check(worst * 1023 < 0.25, what + ": every colour in its place and as it must be", detail);
        check(bars == 0 && alphas == 0, what + ": the bars stay as they were, the picture is opaque");
        const double top = UTILS::PqLevelToNits(static_cast<unsigned>(std::lround(brightest * 4095)));
        std::snprintf(detail, sizeof(detail), "MaxCLL %d, drawn %.1f cd/m2", told.maxCll, top);
        check(std::fabs(told.maxCll - top) <= 0.006 * top + 0.5 && told.maxLuminance >= told.maxCll, what + ": the "
              "display is told the brightest level drawn", detail);
        const char* shown = w.m_sdrAsHdr10Shown;
        check(std::string(shown) == (r.top == 0 ? "exact" : mode.value == 3 ? "midtones" : "highlights"),
              what + ": what the player information says", shown);

        // two fields blended in a frame: the second over the first, converted whole (not PQ blended)
        MakeWindow(w.m_nWidth, w.m_nHeight, black);
        ++w.m_dvMenusSdrPass;
        w.BeginSdrAsHdr10Video();
        DrawPicture(w.m_nWidth, w.m_nHeight, 0.25);
        w.EndSdrAsHdr10Video();
        w.BeginSdrAsHdr10Video();
        GLuint kept = 0;
        glReadPixels(9 * PATCH, 3 * PATCH + 1, 1, 1, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, &kept);
        check(std::abs(static_cast<int>(kept & 1023) - Code(9, 3)[0] / 4) <= 1 && glGetError() == GL_NO_ERROR,
              what + ": a second pass of the frame keeps the first");
        DrawPicture(w.m_nWidth, w.m_nHeight);
        w.EndSdrAsHdr10Video();
        const auto again = ReadWindow(w.m_nWidth, w.m_nHeight);
        check(again == px, what + ": ... and the frame is that of the whole picture");

        // the same conversion under the menus in Dolby Vision (DVMenusDrawSdrVideo()): into the picture of the bridge,
        // whose first row is the top, and whose alpha stays that of a pixel that nothing is drawn over
        MakeWindow(w.m_nWidth, w.m_nHeight, black);
        glClearColor(0, 0, 0, 2);
        glClear(GL_COLOR_BUFFER_BIT);
        w.DrawSdrVideoInto(windowFbo, w.m_nWidth, w.m_nHeight, true, r.top ? &r : nullptr);
        const auto bridge = ReadWindow(w.m_nWidth, w.m_nHeight);
        int off = 0;
        for (int y = BAR; y < w.m_nHeight - BAR; ++y)
          for (int x = 0; x < w.m_nWidth; ++x)
            for (int i = 0; i < 4; ++i)
              off += std::fabs(bridge[(y * w.m_nWidth + x) * 4 + i] -
                               (i < 3 ? px[((w.m_nHeight - 1 - y) * w.m_nWidth + x) * 4 + i] : 2.0f)) > 1e-4f;
        check(off == 0, what + ": in the picture of the bridge, the same colours, top first");
        w.m_dvMenusSdrFbo.Cleanup();
      }
}

static void Decisions()
{
  VideoPicture p;
  {
    CWinSystemGbmGLESContext w;
    values = {{CSdrAsHdr10::SETTING, 0}, {"map", 1}, {"peak", 800}};
    asked = warnings = 0;
    bool any = false;
    for (unsigned v = 1; v < 6; ++v)
      for (int n = 0; n < 3; ++n)
      {
        p.video = v;
        any = any || w.SdrAsHdr10Wanted(p, 24);
      }
    check(!any && asked == 0, "off: never sent in HDR10, and nothing is asked of the display",
          std::to_string(asked) + " asked");
    values.erase(CSdrAsHdr10::SETTING);
    p.video = 9;
    check(!w.SdrAsHdr10Wanted(p, 24) && asked == 0, "no such setting: off");
    check(!w.BeginSdrAsHdr10Video() && !w.m_dvMenusSdrFbo.IsValid() && warnings == 0,
          "off: a picture is not drawn into another framebuffer");
  }
  values = {{CSdrAsHdr10::SETTING, 2}};
  {
    CWinSystemGbmGLESContext w;
    p.video = 1;
    p.sdr = false;
    check(!w.SdrAsHdr10Wanted(p, 24), "a picture that is not SDR of BT.709 in 2D stays as it was");
    p.sdr = true;
    check(w.SdrAsHdr10Wanted(p, 24), "an SDR video is sent in HDR10");
    values[CSdrAsHdr10::SETTING] = 0;
    check(w.SdrAsHdr10Wanted(p, 24), "the setting is read once a video");
    p.video = 2;
    check(!w.SdrAsHdr10Wanted(p, 24), "... and again for the next one");
    values[CSdrAsHdr10::SETTING] = 2;
    p.video = 3;
    w.hdrOn = false;
    check(!w.SdrAsHdr10Wanted(p, 24), "not with Kodi's HDR output off");
    p.video = 4;
    w.hdrOn = true;
    w.display = false;
    check(!w.SdrAsHdr10Wanted(p, 24), "not to a display without HDR10");
    p.video = 5;
    w.display = true;
    w.m_renderableType = 0;
    check(!w.SdrAsHdr10Wanted(p, 24), "not without OpenGL ES 3");
  }
  {
    // the peak: the display's, the one by hand while the mapping it is of is on, none
    CWinSystemGbmGLESContext w;
    w.declared = 600;
    p.video = 1;
    check(w.SdrAsHdr10Now(1).peak == 600 && w.SdrAsHdr10Now(1).peakKnown, "the peak that the display declares");
    values["map"] = 1;
    values["peak"] = 800;
    check(w.SdrAsHdr10Now(2).peak == 800, "the peak by hand while the mapping is on");
    values["map"] = 0;
    check(w.SdrAsHdr10Now(3).peak == 600, "... and not while it is off");
    w.declared = 0;
    check(w.SdrAsHdr10Now(4).peak == 1000 && !w.SdrAsHdr10Now(4).peakKnown, "no peak declared: 1000 cd/m2");
    values.erase("map");
    values.erase("peak");
  }
  {
    // the framebuffer or the composite fails: nothing drawn into the window, and the video goes out in SDR
    CWinSystemGbmGLESContext w;
    w.m_compositeShader = std::make_unique<CGuiCompositeShaderGLES>(100, "");
    MakeWindow(w.m_nWidth, w.m_nHeight, 0);
    p.video = 1;
    check(w.SdrAsHdr10Wanted(p, 24) && w.SdrAsHdr10Begin(p, 24), "started");
    fboFails = true;
    warnings = 0;
    const bool begun = w.BeginSdrAsHdr10Video();
    fboFails = false;
    GLint bound = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
    check(!begun && bound == static_cast<GLint>(windowFbo) && !w.SdrAsHdr10Wanted(p, 24),
          "no framebuffer: not drawn, and the rest of the video goes out in SDR");
    check(warnings == 2, "... said once", std::to_string(warnings) + " warnings");
    p.video = 2;
    check(w.SdrAsHdr10Wanted(p, 24), "... the next video is tried again");
    w.m_compositeShader->pq = false;
    check(!w.SdrAsHdr10Begin(p, 24), "not where the GUI is not composited into PQ");
    w.m_compositeShader.reset();
    check(!w.SdrAsHdr10Begin(p, 24), "not without the composite of the GUI");
  }
  {
    // an Intel link that carries HDR at 8 bits, at the rate of the video
    CWinSystemGbmGLESContext w;
    w.m_compositeShader = std::make_unique<CGuiCompositeShaderGLES>(100, "");
    p.video = 1;
    w.SdrAsHdr10Wanted(p, 59.94f);
    w.SdrAsHdr10Begin(p, 59.94f);
    w.SdrAsHdr10Update();
    check(w.SdrAsHdr10Wanted(p, 59.94f) && w.sent == 0, "a link of 10 bits: nothing changes, nothing is sent again");
    w.m_linkDither = true;
    w.SdrAsHdr10Update();
    w.SdrAsHdr10Update();
    check(!w.SdrAsHdr10Wanted(p, 59.94f) && w.m_sdrAsHdr10Link8.size() == 1, "a link of 8 bits: in SDR");
    p.video = 2;
    check(!w.SdrAsHdr10Wanted(p, 59.94f), "... and the next video at that rate");
    check(w.SdrAsHdr10Wanted(p, 23.976f), "... but not one at another rate");
    w.tunnel = true;
    check(w.SdrAsHdr10Wanted(p, 59.94f), "... nor where it goes over the tunnel at 12 bits");
    p.iWidth = 3840;
    check(w.SdrAsHdr10Wanted(p, 59.94f), "... a 4K one too, asked as such");
    p.iWidth = 1920;
    w.tunnel = false;
    check(!w.SdrAsHdr10Wanted(p, 59.94f), "... and no more once the tunnel does not take it");
    ++w.hotplugs;
    check(w.SdrAsHdr10Wanted(p, 59.94f), "... until the display changes");
  }
  {
    // the white of the GUI changes while the video plays
    CWinSystemGbmGLESContext w;
    w.m_compositeShader = std::make_unique<CGuiCompositeShaderGLES>(100, "");
    p.video = 1;
    w.SdrAsHdr10Wanted(p, 24);
    w.SdrAsHdr10Begin(p, 24);
    w.white = 150;
    w.SdrAsHdr10Update();
    w.SdrAsHdr10Update();
    dvbridge_graphics_range r{};
    dvbridge_graphics_range_expanded_shaped(2.03 * 150, false, 0, 0, dvbridge_graphics_pq_code(1000), &r, nullptr);
    check(w.sent == 1 && told.maxCll == std::lround(UTILS::PqLevelToNits(r.top)),
          "another white of the GUI: the display is told its metadata, once", std::to_string(told.maxCll));
    w.takes = false;
    w.white = 200;
    w.SdrAsHdr10Update();
    check(!w.SdrAsHdr10Wanted(p, 24), "... and where it is not taken, the video goes out in SDR");
  }
}

int main()
{
  const auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  const EGLDisplay d = get ? get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
  EGLint major, minor;
  const EGLint attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  if (!eglInitialize(d, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return std::printf("FAIL: no EGL\n"), 1;
  const EGLContext c = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attrs);
  if (!eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c))
    return std::printf("FAIL: no OpenGL ES 3\n"), 1;
  Frames(false);
  Frames(true);
  Decisions();
  std::printf("%d checks\n%d failed\n", checks, failures);
  eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(d, c);
  eglTerminate(d);
  return failures ? 1 : 0;
}
''')
