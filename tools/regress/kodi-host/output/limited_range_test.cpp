// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test: the limited range that Kodi makes itself has the codes of the depth of its output (utils/LimitedRange.h):
// black and white at 16 and 235 of 255, 64 and 940 of 1023, 256 and 3760 of 4095. Drawn by the shaders of the tree on
// Mesa's software OpenGL ES 3 (llvmpipe, EGL without a window), every code of a grey ramp:
//   - the video: gles_yuv2rgb_basic.frag with the matrix of CConvertMatrix (its own source), into 8 and 10 bits and
//     into floating point for a link of 8, 10 and 12: a limited grey of the depth of the output comes out as the same
//     code, below black and above white too; with Kodi's dither to 8 bits black and white are one flat code;
//   - the 3D LUT (gles_lut3d.frag, an identity) between them: the same codes;
//   - the GUI (gles_shader_texture.frag, _noalpha, _noblend): black and white exact and no grey a code off (its
//     mediump is 16 bits on llvmpipe, so not always the nearest code); in 8 bits the bytes of the constants of before;
//   - full range: the matrix is the same, bit for bit, whatever the depth, and the GUI's codes go out as they are;
//   - the copy of the Dolby Vision bridge (dvbridge_gl_pack.c) into the 16-bit floating point of its window, by the
//     depth of the link;
//   - the black that a composited frame is cleared to, the scopes' black and white, and a screenshot of a limited
//     output made full (the lines of CaptureConvert.cpp, expand_range.inc).
// With -DOLD_RULE the constants of before: those of 10 bits for the video, those of 8 for the GUI, whatever the depth.
//
// Built with -DKODI_TREE="<tree>". Prints "ok:"/"FAIL:" lines and "<n> failed".
#include "cores/VideoPlayer/VideoRenderers/HadesScopes.h"
#include "cores/VideoPlayer/VideoRenderers/VideoShaders/ConversionMatrix.h"
#include "cores/VideoPlayer/VideoRenderers/VideoShaders/dither.h"
#include "rendering/gles/GuiCompositeClear.h"
#include "utils/LimitedRange.h"

extern "C"
{
#include "dvbridge_gl_pack.h"
}

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace LR = KODI::UTILS::LIMITED_RANGE;

#ifdef OLD_RULE
static int VideoBits(int) { return 10; }
static int GuiBits(int) { return 8; }
#else
static int VideoBits(int bits) { return bits; }
static int GuiBits(int bits) { return bits; }
#endif

static int failures = 0;
static void check(bool ok, const std::string& what, const std::string& detail = {})
{
  std::printf("%s: %s%s%s\n", ok ? "ok" : "FAIL", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
  failures += !ok;
}

static std::string Read(const std::string& name)
{
  std::ifstream f(std::string(KODI_TREE) + "/system/shaders/GLES/2.0/" + name);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
// CShader::LoadSource() (the defines after #version) and InsertSource()
static std::string Load(const std::string& name, const std::string& defines)
{
  std::string s = Read(name);
  return s.insert(s.find('\n', s.find("#version")) + 1, defines);
}
static void Insert(std::string& s, const std::string& name, const std::string& before)
{
  s.insert(s.find(before), Read(name));
}
static GLuint Program(const std::string& fragment)
{
  static const char vertex[] = "#version 100\nattribute vec2 pos;\nvarying vec2 m_cordY, m_cordU, m_cordV;\n"
                               "varying vec4 m_cord0;\nvoid main()\n{\n  gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);\n"
                               "  m_cordY = m_cordU = m_cordV = pos;\n  m_cord0 = vec4(pos, 0.0, 1.0);\n}\n";
  const GLuint p = glCreateProgram();
  const char* sources[] = {vertex, fragment.c_str()};
  for (int i = 0; i < 2; ++i)
  {
    const GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
    glShaderSource(s, 1, &sources[i], nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    char log[2048] = "";
    if (!ok)
      glGetShaderInfoLog(s, sizeof(log), nullptr, log);
    if (!ok)
      check(false, "a shader compiles", log);
    glAttachShader(p, s);
  }
  glBindAttribLocation(p, 0, "pos");
  glLinkProgram(p);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok)
    check(false, "a program links");
  glUseProgram(p);
  return p;
}
static GLuint Texture(int unit, int w, int h, GLenum inner, GLenum format, GLenum type, const void* data)
{
  GLuint t = 0;
  glGenTextures(1, &t);
  glActiveTexture(GL_TEXTURE0 + unit);
  glBindTexture(GL_TEXTURE_2D, t);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, inner, w, h, 0, format, type, data);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  return t;
}

// what was drawn, in codes of the target (8 or 10 bits), or of bits (floating point of 16 or 32), RGBA a pixel
struct Drawn
{
  int w, h;
  std::vector<double> codes;
  double At(int x, int y, int c) const { return codes[(static_cast<size_t>(y) * w + x) * 4 + c]; }
};
static Drawn Into(int target, int bits, int w, int h, const std::function<void(GLuint)>& draw)
{
  GLuint fb = 0;
  const GLenum inner = target == 8 ? GL_RGBA8 : target == 10 ? GL_RGB10_A2 : target == 16 ? GL_RGBA16F : GL_RGBA32F;
  const GLenum type = target == 8 ? GL_UNSIGNED_BYTE : target == 10 ? GL_UNSIGNED_INT_2_10_10_10_REV : GL_FLOAT;
  GLuint t = Texture(7, w, h, inner, GL_RGBA, type, nullptr);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    check(false, "the framebuffer is complete");
  glViewport(0, 0, w, h);
  draw(fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  Drawn out{w, h, std::vector<double>(static_cast<size_t>(w) * h * 4)};
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  if (target == 8)
  {
    std::vector<unsigned char> p(out.codes.size());
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p.data());
    std::copy(p.begin(), p.end(), out.codes.begin());
  }
  else if (target == 10)
  {
    std::vector<uint32_t> p(out.codes.size() / 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, p.data());
    for (size_t i = 0; i < p.size(); ++i)
      for (int c = 0; c < 4; ++c)
        out.codes[i * 4 + c] = c == 3 ? p[i] >> 30 : (p[i] >> (10 * c)) & 1023;
  }
  else
  {
    std::vector<float> p(out.codes.size());
    glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, p.data());
    for (size_t i = 0; i < p.size(); ++i)
      out.codes[i] = static_cast<double>(p[i]) * ((1 << bits) - 1);
  }
  if (glGetError() != GL_NO_ERROR)
    check(false, "drawn without an error of GL");
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  glDeleteTextures(1, &t);
  return out;
}
static void Quad()
{
  static const GLfloat pos[] = {0, 0, 1, 0, 0, 1, 1, 1};
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
  glEnableVertexAttribArray(0);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// a video of limited greys, one code of srcBits a column, h rows; drawn as BaseYUV2RGBGLSLShader draws it for codes of
// codeBits: with Kodi's dither to 8 bits, or the 3D LUT (an identity), where asked
static Drawn Video(int srcBits, int target, int linkBits, int codeBits, int h = 1, bool dither = false, bool lut = false)
{
  const int n = 1 << srcBits;
  std::string defines = "#define XBMC_YV12_HI\n";
  if (dither)
    defines += "#define XBMC_DITHER\n";
  if (lut)
    defines += "#define KODI_LUT3D_TEXTURE texture2D\n";
  std::string f = Load("gles_yuv2rgb_basic.frag", defines);
  Insert(f, "gles_dither_uniforms.frag", "void main()");
  if (lut)
  {
    Insert(f, "gles_lut3d.frag", "void main()");
    Insert(f, "gles_lut3d_body.frag", "gl_FragColor");
  }
  Insert(f, "gles_dither_body.frag", "gl_FragColor");
  const GLuint p = Program(f);
  std::vector<float> y(n);
  const float unit = srcBits > 8 ? 65535.0f : 255.0f;
  for (int i = 0; i < n; ++i)
    y[i] = static_cast<float>(i) / unit;
  const float neutral = static_cast<float>(128 << (srcBits - 8)) / unit;
  GLuint t[4] = {Texture(0, n, 1, GL_R32F, GL_RED, GL_FLOAT, y.data()),
                 Texture(1, 1, 1, GL_R32F, GL_RED, GL_FLOAT, &neutral)};
  CConvertMatrix m;
  m.SetSourceColorSpace(AVCOL_SPC_BT709).SetSourceLimitedRange(true).SetSourceBitDepth(srcBits);
  m.SetSourceTextureBitDepth(srcBits).SetDestinationBlack(0.0f).SetDestinationContrast(1.0f);
  Matrix4 mat = m.SetDestinationLimitedRange(true).SetDestinationBitDepth(codeBits).GetYuvMat();
  glUniformMatrix4fv(glGetUniformLocation(p, "m_yuvmat"), 1, GL_FALSE, mat.ToRaw());
  glUniform1i(glGetUniformLocation(p, "m_sampY"), 0);
  glUniform1i(glGetUniformLocation(p, "m_sampU"), 1);
  glUniform1i(glGetUniformLocation(p, "m_sampV"), 1);
  glUniform1f(glGetUniformLocation(p, "m_alpha"), 1.0f);
  if (dither)
  {
    std::vector<float> d(static_cast<size_t>(dither_size) * dither_size);
    for (size_t i = 0; i < d.size(); ++i)
      d[i] = static_cast<float>(dither_matrix[i]) / 65535.0f;
    t[2] = Texture(4, dither_size, dither_size, GL_R32F, GL_RED, GL_FLOAT, d.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glUniform1f(glGetUniformLocation(p, "m_ditherEnabled"), 1.0f);
    glUniform1i(glGetUniformLocation(p, "m_dither"), 4);
    glUniform1f(glGetUniformLocation(p, "m_ditherquant"), 255.0f);
    glUniform2f(glGetUniformLocation(p, "m_dithersize"), dither_size, dither_size);
  }
  if (lut)
  {
    float table[2 * 4 * 4];
    for (int i = 0; i < 8; ++i)
    {
      const int r = i & 1, b = (i >> 1) & 1, g = i >> 2;
      const float v[4] = {static_cast<float>(r), static_cast<float>(g), static_cast<float>(b), 1.0f};
      std::copy(v, v + 4, table + 4 * i);
    }
    t[3] = Texture(5, 4, 2, GL_RGBA32F, GL_RGBA, GL_FLOAT, table);
    const LR::Range range = LR::Of(codeBits);
    glUniform1i(glGetUniformLocation(p, "m_lut3d"), 5);
    glUniform4f(glGetUniformLocation(p, "m_lut3dGrid"), 1.0f, 2.0f, 0.25f, 0.5f);
    glUniform2f(glGetUniformLocation(p, "m_lut3dIn"), 1.0f, 0.0f);
    glUniform4f(glGetUniformLocation(p, "m_lut3dShaper"), 0.0f, 0.0f, 0.0f, 0.0f);
    glUniform2f(glGetUniformLocation(p, "m_lut3dOut"), 1.0f, 0.0f);
    glUniform4f(glGetUniformLocation(p, "m_lut3dSignal"), range.scale, range.black, 1.0f, 0.0f);
  }
  const Drawn out = Into(target, linkBits, n, h, [](GLuint) { Quad(); });
  glDeleteTextures(4, t);
  glUseProgram(0);
  glDeleteProgram(p);
  return out;
}

// the largest distance of a drawn code from the code of the source, in codes of the output
static std::string Greys(const Drawn& d, int srcBits, int outBits, double within)
{
  double worst = 0.0;
  int at = 0, wrong = 0;
  for (int x = 0; x < d.w; ++x)
    for (int c = 0; c < 3; ++c)
    {
      const double want = std::min(std::ldexp(x, outBits - srcBits), std::ldexp(1.0, outBits) - 1.0);
      const double off = std::fabs(d.At(x, 0, c) - want);
      wrong += off > within;
      if (off > worst)
      {
        worst = off;
        at = x;
      }
    }
  char line[120];
  std::snprintf(line, sizeof(line), "%d of %d wrong, %.4g off at most (code %d)", wrong, 3 * d.w, worst, at);
  return (wrong ? "! " : "") + std::string(line);
}
static void Same(const std::string& said, const std::string& what)
{
  check(said[0] != '!', what, said);
}

// a GUI shader over 256 greys (a column each) of 4 alphas
static Drawn Gui(const std::string& name, int target, const std::string& defines, bool before = false)
{
  std::string f = Load(name, defines);
  if (before)
    for (const auto& [now, was] : {std::pair{"KODI_LIMITED_SCALE", "(235.0 - 16.0) / 255.0"},
                                   std::pair{"KODI_LIMITED_BLACK", "16.0 / 255.0"}})
      for (size_t i; (i = f.find(now, f.find("void main"))) != std::string::npos;)
        f.replace(i, std::strlen(now), was);
  const GLuint p = Program(f);
  std::vector<unsigned char> g(256 * 4 * 4);
  for (int y = 0; y < 4; ++y)
    for (int x = 0; x < 256; ++x)
      for (int c = 0; c < 4; ++c)
        g[(y * 256 + x) * 4 + c] = static_cast<unsigned char>(c == 3 ? 255 - 85 * y : x);
  GLuint t = Texture(0, 256, 4, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, g.data());
  glUniform1i(glGetUniformLocation(p, "m_samp0"), 0);
  glUniform4f(glGetUniformLocation(p, "m_unicol"), 1.0f, 1.0f, 1.0f, 1.0f);
  glUniform1f(glGetUniformLocation(p, "m_pma"), 1.0f);
  const Drawn out = Into(target, target, 256, 4, [](GLuint) { Quad(); });
  glDeleteTextures(1, &t);
  glUseProgram(0);
  glDeleteProgram(p);
  return out;
}

int main()
{
  auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay dpy = get ? get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
  EGLint major = 0, minor = 0, n = 0;
  EGLConfig cfg{};
  const EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  EGLContext ctx = EGL_NO_CONTEXT;
  const bool gl = dpy != EGL_NO_DISPLAY && eglInitialize(dpy, &major, &minor) && eglBindAPI(EGL_OPENGL_ES_API) &&
                  eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) && n > 0 &&
                  (ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr)) != EGL_NO_CONTEXT &&
                  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
  check(gl, "OpenGL ES 3 on llvmpipe");
  if (!gl)
    return 1;

  // ---- the video
  Same(Greys(Video(8, 8, 8, VideoBits(8)), 8, 8, 0), "video of 8 bits into 8: every grey keeps its code");
  Same(Greys(Video(8, 10, 10, VideoBits(10)), 8, 10, 0), "video of 8 bits into 10: every grey at 4 times its code");
  Same(Greys(Video(10, 10, 10, VideoBits(10)), 10, 10, 0), "video of 10 bits into 10: every grey keeps its code");
  for (const int bits : {8, 10, 12})
    Same(Greys(Video(bits, 32, bits, VideoBits(bits)), bits, bits, 0.01),
         "video of " + std::to_string(bits) + " bits, floating point for a link of as many: the same codes");
  {
    const Drawn d = Video(10, 8, 8, VideoBits(8), dither_size, true);
    const auto flat = [&](int x) {
      std::pair<double, double> lohi{1e9, -1e9};
      for (int y = 0; y < d.h; ++y)
        lohi = {std::min(lohi.first, d.At(x, y, 0)), std::max(lohi.second, d.At(x, y, 0))};
      return lohi;
    };
    const auto black = flat(64), white = flat(940);
    char line[80];
    std::snprintf(line, sizeof(line), "black %g to %g, white %g to %g", black.first, black.second, white.first,
                  white.second);
    check(black == std::pair{16.0, 16.0} && white == std::pair{235.0, 235.0},
          "video of 10 bits, dithered to 8: black and white are one code", line);
  }
  Same(Greys(Video(8, 8, 8, VideoBits(8), 1, false, true), 8, 8, 0), "... with a 3D LUT that changes nothing, 8 bits");
  Same(Greys(Video(10, 10, 10, VideoBits(10), 1, false, true), 10, 10, 0), "... with that 3D LUT, 10 bits");

  // ---- full range: the depth changes nothing
  {
    bool same = true;
    float first[16] = {};
    for (const int bits : {10, 8, 12, 16})
    {
      CConvertMatrix m;
      m.SetSourceColorSpace(AVCOL_SPC_BT709).SetSourceLimitedRange(true).SetSourceBitDepth(10);
      m.SetSourceTextureBitDepth(10).SetDestinationBlack(0.0f).SetDestinationContrast(1.0f);
      Matrix4 mat = m.SetDestinationLimitedRange(false).SetDestinationBitDepth(bits).GetYuvMat();
      if (bits == 10)
        std::memcpy(first, mat.ToRaw(), sizeof(first));
      same = same && std::memcmp(first, mat.ToRaw(), sizeof(first)) == 0;
    }
    check(same, "full range: the matrix is the same bytes at every depth");
  }

  // ---- the GUI
  for (const char* name : {"gles_shader_texture.frag", "gles_shader_texture_noalpha.frag",
                           "gles_shader_texture_noblend.frag"})
  {
    const std::string shader = name;
    for (const int bits : {8, 10})
    {
      const Drawn d = Gui(shader, bits, LR::Defines(GuiBits(bits)));
      const int step = 1 << (bits - 8);
      double worst = 0.0;
      for (int x = 0; x < 256; ++x)
        for (int c = 0; c < 3; ++c)
          worst = std::max(worst, std::fabs(d.At(x, 0, c) - (16 * step + 219 * step * x / 255.0)));
      char line[80];
      std::snprintf(line, sizeof(line), "%.3f off at most, black %g, white %g", worst, d.At(0, 0, 0), d.At(255, 0, 0));
      check(worst < 1.0 && d.At(0, 0, 0) == 16 * step && d.At(255, 0, 0) == 235 * step,
            shader + " into " + std::to_string(bits) + " bits: black and white exact, no grey a code off", line);
    }
    check(Gui(shader, 8, LR::Defines(8)).codes == Gui(shader, 8, LR::Defines(8), true).codes,
          shader + " into 8 bits: the bytes of before, at every alpha");
    const Drawn full = Gui(shader, 8, "");
    int wrong = 0;
    for (int x = 0; x < 256; ++x)
      wrong += full.At(x, 0, 0) != x;
    check(wrong == 0, shader + " in full range: the codes as they are");
  }

  // ---- the copy of the Dolby Vision bridge into floating point
  {
    dvbridge_gl_copier* c = dvbridge_gl_copier_create();
    std::vector<float> g(256 * 4);
    for (int x = 0; x < 256; ++x)
      for (int k = 0; k < 4; ++k)
        g[x * 4 + k] = k == 3 ? 1.0f : static_cast<float>(x) / 255.0f;
    GLuint t = Texture(0, 256, 1, GL_RGBA32F, GL_RGBA, GL_FLOAT, g.data());
    for (const int bits : {10, 8, 12, 10})
    {
#ifndef OLD_RULE
      dvbridge_gl_copier_code_bits(c, bits);
#endif
      bool copied = false;
      const Drawn d = Into(16, bits, 256, 1, [&](GLuint fb) {
        const dvbridge_gl_rect all{0, 0, 256, 1}, part{8, 0, 248, 1};
        copied = dvbridge_gl_copy_area(c, t, fb, 256, 1, &part, &all, false, true);
      });
      const int step = 1 << (bits - 8);
      const double band = std::fabs(d.At(0, 0, 0) - 16 * step); // (that the picture does not cover)
      double worst = 0.0;
      for (int x = 8; x < 256; ++x)
        worst = std::max(worst, std::fabs(d.At(x, 0, 1) - (16 * step + 219 * step * x / 255.0)));
      // (a step of a 16-bit float below 1, and below 1/8, in codes: llvmpipe cuts, it does not round)
      const double within = std::ldexp(1.0, bits - 11), withinBand = std::ldexp(1.0, bits - 14);
      char line[100];
      std::snprintf(line, sizeof(line), "%.4g off at most, %.4g allowed; the black beside it %.4g, %.4g", worst, within,
                    band, withinBand);
      check(copied && worst < within && band < withinBand, "the bridge's copy for a link of " + std::to_string(bits) + " bits", line);
    }
    glDeleteTextures(1, &t);
    dvbridge_gl_copier_destroy(c);
  }

  // ---- the black of a composited frame
  {
    namespace G = KODI::RENDERING::GLES;
    check(G::GuiCompositeClearBlack(8, false) == 16.0f / 255.0f && G::GuiCompositeClearBlack(10, false) == 64.0f / 1023.0f &&
              G::GuiCompositeClearBlack(12, false) == 256.0f / 4095.0f,
          "the black of a composited frame is that of the depth");
    check(G::GuiCompositeClearBlack(0, false) == 0.0f && G::GuiCompositeClearBlack(10, true) == 0.0f,
          "... none in full range, nor over a video plane");
  }

  // ---- the scopes, and a screenshot made full range
  {
    namespace S = HADES_SCOPES;
    S::Signal s;
    s.limited = true;
    const bool ten = S::NormOfCode(s, 64) == 0.0 && S::NormOfCode(s, 940) == 1.0 && S::CodeOfNorm(s, 1.0) == 940;
    s.limitedBits = VideoBits(8);
    check(ten && S::CodeOfNorm(s, 0.0) == 64 && S::CodeOfNorm(s, 1.0) == 943 &&
              std::fabs(S::NormOfCode(s, 235 * 1023.0 / 255) - 1.0) < 1e-9,
          "the scopes: white is code 940 of a 10-bit output, 235 of 255 of an 8-bit one");
    for (const int bits : {8, 10, 12})
    {
      struct
      {
        struct
        {
          int rangeBits;
        } color;
      } result{{VideoBits(bits)}};
      const int step = 1 << (bits - 8);
      std::vector<uint8_t> out(16);
      const auto value = [&](int code) { return static_cast<uint16_t>(std::lround(code * 65535.0 / (256 * step - 1))); };
      const uint16_t in[8] = {value(16 * step), value(235 * step), value(0), 7, value(255 * step), 0, 0, 7};
      std::memcpy(out.data(), in, 16);
#include "expand_range.inc"
      uint16_t got[8];
      std::memcpy(got, out.data(), 16);
      char line[80];
      std::snprintf(line, sizeof(line), "black %d, white %d", got[0], got[1]);
      check(got[0] == 0 && got[1] == 65535 && got[2] == 0 && got[3] == 7 && got[4] == 65535,
            "a screenshot of a limited output of " + std::to_string(bits) + " bits, made full", line);
    }
  }
  std::printf("%d failed\n", failures);
  return failures != 0;
}
