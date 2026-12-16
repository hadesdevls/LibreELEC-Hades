// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// repeat_gl_test <Kodi tree> [bench]: a picture of the two passes of Kodi's GLES renderer shown again with nothing
// changed, copied from what its last showing drew (RepeatedPictureGLES.h of the tree), on Mesa's software OpenGL ES 3
// (EGL without a window).
// - Each presentation of a renderer that copies, against the same presentation drawn again by both passes: byte for
//   byte over the whole window, with the subtitles drawn over it after, in each cadence (25 fps at 50 Hz, 24 at 60,
//   50 at 50, a pause, a picture late), after each change (the colour settings, a zoom, a crop, the window's format),
//   at a place between pixels, into a viewport that is not at the corner, into three framebuffers in turn and into the
//   window's own (a pbuffer), of 8 and of 10 bits; and where it must not copy (an edge at a pixel's centre, blended).
//   What was copied and what was kept, counted exactly.
// - The second pass is Kodi's: gles_videofilter.vert and gles_convolution-6x6.frag of the tree with its dither
//   (XBMC_DITHER, dither.h) and the kernel of Lanczos3 (ConvolutionKernels.cpp of the tree), placed by the GUI's camera
//   (CRenderSystemGLES::SetCameraPosition()). The first pass stands in for Kodi's YUV shader: a picture of noise drawn
//   at its own size into a framebuffer of half floats, with a contrast for the colour settings.
// - A copy lost (its framebuffer deleted, as a context that went leaves it): not used, nothing copied until the
//   renderer is set up again, no GL error left. The first pass's framebuffer drawn over by a capture of another
//   picture: the picture shown is drawn again, so that it still has it (CaptureVideoOwnSize() reads it).
// - The GL state that each presentation leaves (the framebuffers bound, the viewport, the scissor, the renderbuffer
//   bound); the formats that are copied (CRepeatCopyGLES::KeptFormat()); the pixels that a quad writes
//   (CoveredPixels()).
// With "bench": the time of each presentation of a picture of 1920x1080 into a window of 3840x2160, drawn again and
// copied, in each cadence (the median of rounds in turn), of the key alone, and of each piece.

#include "RepeatedPictureGLES.h"
#include "VideoShaders/ConvolutionKernels.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2ext.h>
#include <GLES3/gl3.h>
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "VideoShaders/dither.h"

using KODI::REPEAT::CoveredPixels;
using KODI::REPEAT::CRepeatCadence;
using KODI::REPEAT::CRepeatCopyGLES;
using KODI::REPEAT::Rect;
using KODI::REPEAT::RepeatKey;

namespace
{
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void Check(bool ok, const char* fmt, ...)
{
  ++g_checks;
  if (ok)
    return;
  ++g_failures;
  va_list ap;
  va_start(ap, fmt);
  std::printf("FAIL: ");
  std::vprintf(fmt, ap);
  std::printf("\n");
  va_end(ap);
}

// ---------------------------------------------------------------------------------------------------------------
// Kodi's shaders, put together as CShader::LoadSource() and InsertSource() do

std::string Slurp(const std::string& path)
{
  std::ifstream f(path, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return f ? s.str() : std::string();
}

std::string Load(const std::string& tree, const std::string& name, const std::string& defines)
{
  std::string s = Slurp(tree + "/system/shaders/GLES/2.0/" + name);
  const size_t v = s.find("#version");
  size_t at = 0;
  if (v != std::string::npos && s.find('\n', v) != std::string::npos)
    at = s.find('\n', v) + 1;
  s.insert(at, defines);
  return s;
}

bool Insert(std::string& s, const std::string& tree, const std::string& name, const std::string& loc)
{
  const std::string t = Slurp(tree + "/system/shaders/GLES/2.0/" + name);
  const size_t at = s.find(loc);
  if (t.empty() || at == std::string::npos)
    return false;
  s.insert(at, t);
  return true;
}

GLuint Compile(GLenum type, const std::string& src, const char* what)
{
  const GLuint sh = glCreateShader(type);
  const char* p = src.c_str();
  glShaderSource(sh, 1, &p, nullptr);
  glCompileShader(sh);
  GLint ok = 0;
  glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
  if (!ok)
  {
    char log[4096];
    glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
    Check(false, "%s does not compile: %.600s", what, log);
    glDeleteShader(sh);
    return 0;
  }
  return sh;
}

GLuint Link(const std::string& vs, const std::string& fs, const char* what)
{
  const GLuint v = Compile(GL_VERTEX_SHADER, vs, what);
  const GLuint f = Compile(GL_FRAGMENT_SHADER, fs, what);
  if (!v || !f)
    return 0;
  const GLuint p = glCreateProgram();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glLinkProgram(p);
  glDeleteShader(v);
  glDeleteShader(f);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok)
  {
    char log[4096];
    glGetProgramInfoLog(p, sizeof(log), nullptr, log);
    Check(false, "%s does not link: %.600s", what, log);
    return 0;
  }
  return p;
}

// ---------------------------------------------------------------------------------------------------------------
// The GUI's camera (CRenderSystemGLES::SetCameraPosition(), at the centre of the viewport) and gluProject() as
// CMatrixGL::Project() does it: column-major 4x4 matrices of floats

struct Mat4
{
  float m[16];
};

Mat4 Identity()
{
  Mat4 r{};
  r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
  return r;
}

Mat4 Mul(const Mat4& a, const Mat4& b)
{
  Mat4 r{};
  for (int c = 0; c < 4; ++c)
    for (int row = 0; row < 4; ++row)
    {
      float s = 0.0f;
      for (int k = 0; k < 4; ++k)
        s += a.m[k * 4 + row] * b.m[c * 4 + k];
      r.m[c * 4 + row] = s;
    }
  return r;
}

Mat4 Translate(float x, float y, float z)
{
  Mat4 r = Identity();
  r.m[12] = x;
  r.m[13] = y;
  r.m[14] = z;
  return r;
}

Mat4 LookAt(float ex, float ey, float ez, float cx, float cy, float cz, float ux, float uy, float uz)
{
  float f[3] = {cx - ex, cy - ey, cz - ez};
  const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
  for (float& v : f)
    v /= fl;
  float s[3] = {f[1] * uz - f[2] * uy, f[2] * ux - f[0] * uz, f[0] * uy - f[1] * ux};
  const float sl = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
  for (float& v : s)
    v /= sl;
  const float u[3] = {s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};
  Mat4 r = Identity();
  r.m[0] = s[0];
  r.m[4] = s[1];
  r.m[8] = s[2];
  r.m[1] = u[0];
  r.m[5] = u[1];
  r.m[9] = u[2];
  r.m[2] = -f[0];
  r.m[6] = -f[1];
  r.m[10] = -f[2];
  return Mul(r, Translate(-ex, -ey, -ez));
}

Mat4 Frustum(float l, float r, float b, float t, float n, float f)
{
  Mat4 m{};
  m.m[0] = 2 * n / (r - l);
  m.m[5] = 2 * n / (t - b);
  m.m[8] = (r + l) / (r - l);
  m.m[9] = (t + b) / (t - b);
  m.m[10] = -(f + n) / (f - n);
  m.m[11] = -1;
  m.m[14] = -2 * f * n / (f - n);
  return m;
}

struct Camera
{
  Mat4 model;
  Mat4 proj;
};

Camera CameraOf(const GLint viewport[4])
{
  const float w = viewport[2] * 0.5f;
  const float h = viewport[3] * 0.5f;
  Camera c;
  c.model = Mul(Translate(-w, +h, 0), LookAt(0.0f, 0.0f, -2.0f * h, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f));
  c.proj = Frustum(-w * 0.5f, w * 0.5f, -h * 0.5f, h * 0.5f, h, 100 * h);
  return c;
}

void MulVec(const Mat4& a, const float in[4], float out[4])
{
  for (int i = 0; i < 4; ++i)
    out[i] = in[0] * a.m[0 * 4 + i] + in[1] * a.m[1 * 4 + i] + in[2] * a.m[2 * 4 + i] + in[3] * a.m[3 * 4 + i];
}

bool Project(float x, float y, const Camera& c, const GLint viewport[4], float& wx, float& wy)
{
  float in[4] = {x, y, 0.0f, 1.0f};
  float out[4];
  MulVec(c.model, in, out);
  MulVec(c.proj, out, in);
  if (in[3] == 0.0f)
    return false;
  in[0] /= in[3];
  in[1] /= in[3];
  in[0] = in[0] * 0.5f + 0.5f;
  in[1] = in[1] * 0.5f + 0.5f;
  wx = in[0] * viewport[2] + viewport[0];
  wy = in[1] * viewport[3] + viewport[1];
  return true;
}

// ---------------------------------------------------------------------------------------------------------------
// What is shown, and where

struct Place
{
  float x0, y0, x1, y1;
};

struct Showing
{
  uint64_t picture{0}; //!< 0: none
  int look{0}; //!< the colour settings: a contrast
  Place dest{0, 0, 0, 0}; //!< where, in the GUI's coordinates of the viewport (y down); all zero: all of it
  Place crop{0, 0, 0, 0}; //!< the part of the picture shown, in its pixels; all zero: all of it
  bool blend{false}; //!< drawn blended (an alpha below 255)
};

//! A window: framebuffers of a format in turn (a swap chain), or (none of them) the framebuffer of a pbuffer, 0
struct Window
{
  int w{0};
  int h{0};
  GLenum format{0};
  GLint viewport[4]{};
  std::vector<GLuint> fbs;
  std::vector<GLuint> rbs;
  size_t turn{0};
  EGLDisplay dpy{EGL_NO_DISPLAY};
  EGLSurface surface{EGL_NO_SURFACE};
  EGLContext ctx{EGL_NO_CONTEXT};

  //! (the pbuffer made current, where it is one)
  void Use() const
  {
    if (surface != EGL_NO_SURFACE)
      eglMakeCurrent(dpy, surface, surface, ctx);
  }

  GLuint Next()
  {
    if (fbs.empty())
      return 0;
    turn = (turn + 1) % fbs.size();
    return fbs[turn];
  }
};

Window MakeWindow(int w, int h, GLenum format, int n, GLsizei samples = 0)
{
  Window win;
  win.w = w;
  win.h = h;
  win.format = format;
  win.viewport[0] = win.viewport[1] = 0;
  win.viewport[2] = w;
  win.viewport[3] = h;
  for (int i = 0; i < n; ++i)
  {
    GLuint rb = 0;
    GLuint fb = 0;
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    if (samples)
      glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, format, w, h);
    else
      glRenderbufferStorage(GL_RENDERBUFFER, format, w, h);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    win.fbs.push_back(fb);
    win.rbs.push_back(rb);
  }
  glBindRenderbuffer(GL_RENDERBUFFER, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return win;
}

void FreeWindow(Window& win)
{
  if (!win.fbs.empty())
    glDeleteFramebuffers(static_cast<GLsizei>(win.fbs.size()), win.fbs.data());
  if (!win.rbs.empty())
    glDeleteRenderbuffers(static_cast<GLsizei>(win.rbs.size()), win.rbs.data());
  win.fbs.clear();
  win.rbs.clear();
}

//! The window's pixels, as they are kept: 8 bits a channel, or 10 (and 2 of alpha) in one word
std::vector<uint8_t> Read(const Window& win, GLuint fb)
{
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
  std::vector<uint8_t> px(static_cast<size_t>(win.w) * win.h * 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  if (win.format == GL_RGB10_A2)
    glReadPixels(0, 0, win.w, win.h, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, px.data());
  else
    glReadPixels(0, 0, win.w, win.h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  return px;
}

size_t Differ(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
  if (a.size() != b.size())
    return a.size() + b.size();
  size_t n = 0;
  for (size_t i = 0; i < a.size(); i += 4)
    n += std::memcmp(&a[i], &b[i], 4) != 0;
  return n;
}

// ---------------------------------------------------------------------------------------------------------------
// The pictures and the programs

struct Gl
{
  std::string tree;
  GLuint first{0}; //!< the stand-in of the YUV shader
  GLuint scale{0}; //!< Kodi's second pass
  GLuint overlay{0}; //!< the subtitles
  GLuint kernel{0};
  GLuint dither{0};
  int pw{0};
  int ph{0};
  std::map<uint64_t, GLuint> pictures;

  GLuint Picture(uint64_t serial)
  {
    auto it = pictures.find(serial);
    if (it != pictures.end())
      return it->second;
    std::vector<uint8_t> px(static_cast<size_t>(pw) * ph * 4);
    uint32_t s = static_cast<uint32_t>(serial * 2654435761u) | 1u;
    for (size_t i = 0; i < px.size(); ++i)
    {
      s ^= s << 13;
      s ^= s >> 17;
      s ^= s << 5;
      // (noise over a gradient: an edge everywhere, for the kernel's lobes)
      px[i] = static_cast<uint8_t>(((s >> 24) & 0x7F) + (i / 4 % pw) * 128 / pw);
    }
    GLuint t = 0;
    glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pw, ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    pictures[serial] = t;
    return t;
  }

  void Forget()
  {
    for (auto& p : pictures)
      glDeleteTextures(1, &p.second);
    pictures.clear();
  }
};

bool MakePrograms(Gl& gl)
{
  const std::string quadVs = "#version 100\n"
                             "attribute vec2 pos;\nattribute vec2 uv;\nuniform vec2 size;\nvarying vec2 v;\n"
                             "void main() { gl_Position = vec4(pos / size * 2.0 - 1.0, 0.0, 1.0); v = uv; }\n";
  gl.first = Link(quadVs,
                  "#version 100\nprecision highp float;\nuniform sampler2D pic;\nuniform float contrast;\n"
                  "varying vec2 v;\n"
                  "void main() { vec3 c = texture2D(pic, v).rgb;\n"
                  "  gl_FragColor = vec4(c * contrast + (1.0 - contrast) * 0.5, 1.0); }\n",
                  "the first pass");
  gl.overlay = Link(quadVs,
                    "#version 100\nprecision mediump float;\nuniform vec4 colour;\nvarying vec2 v;\n"
                    "void main() { gl_FragColor = colour; }\n",
                    "the subtitles");
  // Kodi's: ConvolutionFilterShader(VS_SCALINGMETHOD_LANCZOS3, dither) where EXT_color_buffer_float is
  std::string fs = Load(gl.tree, "gles_convolution-6x6.frag", "#define HAS_FLOAT_TEXTURE\n#define XBMC_DITHER\n");
  const bool put = Insert(fs, gl.tree, "gles_dither_uniforms.frag", "void main()") &&
                   Insert(fs, gl.tree, "gles_dither_body.frag", "gl_FragColor");
  Check(put, "the dither of the tree is put into gles_convolution-6x6.frag");
  gl.scale = Link(Load(gl.tree, "gles_videofilter.vert", ""), fs, "Kodi's second pass (Lanczos3, dithered)");

  // its kernel (ConvolutionFilterShader::OnCompiledAndLinked()) and Kodi's dither (CLinuxRendererGLES)
  CConvolutionKernel kernel(VS_SCALINGMETHOD_LANCZOS3, 256);
  glGenTextures(1, &gl.kernel);
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, gl.kernel);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, kernel.GetSize(), 1, 0, GL_RGBA, GL_FLOAT, kernel.GetFloatPixels());
  glGenTextures(1, &gl.dither);
  glActiveTexture(GL_TEXTURE3);
  glBindTexture(GL_TEXTURE_2D, gl.dither);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R16_EXT, dither_size, dither_size, 0, GL_RED, GL_UNSIGNED_SHORT, dither_matrix);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glActiveTexture(GL_TEXTURE0);
  return gl.first && gl.overlay && gl.scale && glGetError() == GL_NO_ERROR;
}

//! CRenderSystemGLES::SetViewPort(): the viewport and the scissor box
void SetViewPort(const GLint v[4])
{
  glScissor(v[0], v[1], v[2], v[3]);
  glViewport(v[0], v[1], v[2], v[3]);
}

void Quad(GLuint program, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1)
{
  const GLfloat pos[8] = {x0, y0, x1, y0, x1, y1, x0, y1};
  const GLfloat uv[8] = {u0, v0, u1, v0, u1, v1, u0, v1};
  const GLint p = glGetAttribLocation(program, "pos");
  const GLint t = glGetAttribLocation(program, "uv");
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glVertexAttribPointer(p, 2, GL_FLOAT, GL_FALSE, 0, pos);
  glEnableVertexAttribArray(p);
  if (t >= 0)
  {
    glVertexAttribPointer(t, 2, GL_FLOAT, GL_FALSE, 0, uv);
    glEnableVertexAttribArray(t);
  }
  glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
  glDisableVertexAttribArray(p);
  if (t >= 0)
    glDisableVertexAttribArray(t);
}

// ---------------------------------------------------------------------------------------------------------------
// A renderer as CLinuxRendererGLES::Render() draws a picture of the two passes (RQ_MULTIPASS), copying or not

class CRenderer
{
public:
  CRenderer(Gl& gl, bool copies) : m_gl(gl), m_copies(copies)
  {
    glGenTextures(1, &m_fboTex);
    glBindTexture(GL_TEXTURE_2D, m_fboTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, gl.pw, gl.ph, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &m_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_fboTex, 0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
          "the first pass's framebuffer of half floats is complete");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  ~CRenderer()
  {
    copy.Release();
    glDeleteFramebuffers(1, &m_fbo);
    glDeleteTextures(1, &m_fboTex);
  }

  //! As a new video, or the renderer flushed (Flush()): what was kept is not shown again
  void Flush()
  {
    copy.Reset();
    cadence.Reset();
  }

  //! A presentation into fb, the window (KODI::RENDERING::OutputFramebuffer()), or with output false a capture into
  //! another framebuffer; the garbage of the frame where it is not drawn over
  void Present(const Window& win, GLuint fb, const Showing& s, unsigned frame, bool output = true)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    // what the buffer of the swap chain had: nothing to count on (a colour of this frame)
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(static_cast<float>(frame * 37 % 101) / 100, static_cast<float>(frame * 53 % 97) / 96,
                 static_cast<float>(frame * 11 % 89) / 88, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    // Kodi's frame: the scissor test on, the viewport and its scissor box
    glEnable(GL_SCISSOR_TEST);
    SetViewPort(win.viewport);
    const Place d = DestOf(win, s);
    BlackBars(win, d);
    if (s.blend)
    {
      glEnable(GL_BLEND);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    else
      glDisable(GL_BLEND);

    // (CLinuxRendererGLES::Render(), RepeatKeyOf())
    RepeatKey key;
    const bool repeatable = m_copies && KeyOf(win, s, d, output, key);
    const bool keep = repeatable && cadence.Keep(key.picture);
    const bool repeated = repeatable && fboPicture == key.picture && copy.Restore(key);
    if (repeated)
    {
      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_2D, 0);
      glUseProgram(0);
      if (output)
        ++restores;
    }
    else
    {
      FirstPass(s);
      SecondPass(win, s, d);
      fboPicture = repeatable ? key.picture : 0;
      if (output)
        ++draws;
    }
    if (repeatable && !repeated)
    {
      if (keep)
        copy.Keep(key);
      else
        copy.Drop();
    }
    if (output)
      Subtitles(win, frame);
  }

  //! (the bench: the key of a showing, and nothing else)
  bool Key(const Window& win, const Showing& s, RepeatKey& key) { return KeyOf(win, s, DestOf(win, s), true, key); }

  //! The first pass's framebuffer, as CaptureVideoOwnSize() reads it
  std::vector<uint16_t> OwnSize()
  {
    std::vector<uint16_t> px(static_cast<size_t>(m_gl.pw) * m_gl.ph * 4);
    GLint read = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_fbo);
    glReadPixels(0, 0, m_gl.pw, m_gl.ph, GL_RGBA, GL_HALF_FLOAT, px.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
    return px;
  }

  // (the pieces, for the bench)
  void FirstPass(const Showing& s);
  void SecondPass(const Window& win, const Showing& s, const Place& d);

  CRepeatCadence cadence;
  CRepeatCopyGLES copy;
  uint64_t fboPicture{0};
  unsigned draws{0};
  unsigned restores{0};

private:
  static Place DestOf(const Window& win, const Showing& s)
  {
    if (s.dest.x1 > s.dest.x0)
      return s.dest;
    return Place{0, 0, static_cast<float>(win.viewport[2]), static_cast<float>(win.viewport[3])};
  }
  Place CropOf(const Showing& s) const
  {
    if (s.crop.x1 > s.crop.x0)
      return s.crop;
    return Place{0, 0, static_cast<float>(m_gl.pw), static_cast<float>(m_gl.ph)};
  }

  //! (CBaseRenderer: the bars around the picture, not over it; its pixels at an edge are left as they were)
  static void BlackBars(const Window& win, const Place& d)
  {
    const GLint* v = win.viewport;
    const GLint x0 = v[0] + static_cast<GLint>(std::floor(d.x0));
    const GLint x1 = v[0] + static_cast<GLint>(std::ceil(d.x1));
    const GLint y0 = v[1] + v[3] - static_cast<GLint>(std::ceil(d.y1));
    const GLint y1 = v[1] + v[3] - static_cast<GLint>(std::floor(d.y0));
    glClearColor(0, 0, 0, 1);
    const GLint bars[4][4] = {{v[0], v[1], x0 - v[0], v[3]},
                              {x1, v[1], v[0] + v[2] - x1, v[3]},
                              {v[0], v[1], v[2], y0 - v[1]},
                              {v[0], y1, v[2], v[1] + v[3] - y1}};
    for (const auto& b : bars)
      if (b[2] > 0 && b[3] > 0)
      {
        glScissor(b[0], b[1], b[2], b[3]);
        glClear(GL_COLOR_BUFFER_BIT);
      }
    SetViewPort(win.viewport);
  }

  //! RepeatKeyOf(): whether this showing can be copied, and what it is drawn with
  bool KeyOf(const Window& win, const Showing& s, const Place& d, bool output, RepeatKey& key)
  {
    if (s.picture == 0 || !output || glIsEnabled(GL_BLEND))
      return false;
    key.format = CRepeatCopyGLES::KeptFormat();
    if (key.format == 0)
      return false;
    SetViewPort(win.viewport);
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    GLint scissor[4];
    const bool scissorOn = glIsEnabled(GL_SCISSOR_TEST);
    if (scissorOn)
      glGetIntegerv(GL_SCISSOR_BOX, scissor);
    const Camera c = CameraOf(viewport);
    // (m_rotatedDestCoords: top left, top right, bottom right, bottom left)
    const float gx[4] = {d.x0, d.x1, d.x1, d.x0};
    const float gy[4] = {d.y0, d.y0, d.y1, d.y1};
    float x[4];
    float y[4];
    for (int i = 0; i < 4; ++i)
      if (!Project(gx[i], gy[i], c, viewport, x[i], y[i]))
        return false;
    if (!CoveredPixels(x, y, viewport, scissorOn ? scissor : nullptr, key.rect))
      return false;
    if (s.look != m_look)
    {
      m_look = s.look;
      ++m_lookChanges;
    }
    const Place crop = CropOf(s);
    key.picture = s.picture;
    key.inputs.Clear();
    key.inputs.Add(crop.x0).Add(crop.y0).Add(crop.x1).Add(crop.y1).Add(m_gl.pw).Add(m_gl.ph);
    key.inputs.Add(static_cast<uint64_t>(m_lookChanges)).Add(m_fboTex);
    return true;
  }

  void Subtitles(const Window& win, unsigned frame)
  {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(m_gl.overlay);
    glUniform2f(glGetUniformLocation(m_gl.overlay, "size"), static_cast<float>(win.w), static_cast<float>(win.h));
    glUniform4f(glGetUniformLocation(m_gl.overlay, "colour"), 0.9f, 0.9f, static_cast<float>(frame % 7) / 7, 0.6f);
    const GLint* v = win.viewport;
    Quad(m_gl.overlay, v[0] + v[2] * 0.1f, v[1] + v[3] * 0.05f, v[0] + v[2] * 0.9f, v[1] + v[3] * 0.2f, 0, 0, 1, 1);
    glUseProgram(0);
    glEnable(GL_BLEND);
  }

  Gl& m_gl;
  bool m_copies;
  GLuint m_fbo{0};
  GLuint m_fboTex{0};
  int m_look{-1};
  unsigned m_lookChanges{0};
};

//! RenderToFBO(): the picture at its own size into the framebuffer of half floats, the part shown of it
void CRenderer::FirstPass(const Showing& s)
{
  GLint target = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
  GLint viewport[4];
  glGetIntegerv(GL_VIEWPORT, viewport);
  const Place crop = CropOf(s);
  const float cw = crop.x1 - crop.x0;
  const float ch = crop.y1 - crop.y0;
  glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
  glViewport(0, 0, m_gl.pw, m_gl.ph);
  glScissor(0, 0, m_gl.pw, m_gl.ph);
  glUseProgram(m_gl.first);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_gl.Picture(s.picture));
  glUniform1i(glGetUniformLocation(m_gl.first, "pic"), 0);
  glUniform1f(glGetUniformLocation(m_gl.first, "contrast"), 1.0f - 0.05f * s.look);
  glUniform2f(glGetUniformLocation(m_gl.first, "size"), static_cast<float>(m_gl.pw), static_cast<float>(m_gl.ph));
  Quad(m_gl.first, 0, 0, cw, ch, crop.x0 / m_gl.pw, crop.y0 / m_gl.ph, crop.x1 / m_gl.pw, crop.y1 / m_gl.ph);
  glUseProgram(0);
  glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(target));
  SetViewPort(viewport);
}

//! RenderFromFBO(): Kodi's convolution into the window, at the place of the picture, through the GUI's camera
void CRenderer::SecondPass(const Window& win, const Showing& s, const Place& d)
{
  const Place crop = CropOf(s);
  const GLuint p = m_gl.scale;
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_fboTex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, m_gl.kernel);
  glActiveTexture(GL_TEXTURE3);
  glBindTexture(GL_TEXTURE_2D, m_gl.dither);
  glActiveTexture(GL_TEXTURE0);
  glUseProgram(p);
  const Camera c = CameraOf(win.viewport);
  glUniformMatrix4fv(glGetUniformLocation(p, "m_proj"), 1, GL_FALSE, c.proj.m);
  glUniformMatrix4fv(glGetUniformLocation(p, "m_model"), 1, GL_FALSE, c.model.m);
  glUniform1f(glGetUniformLocation(p, "m_alpha"), 1.0f);
  glUniform1i(glGetUniformLocation(p, "img"), 0);
  glUniform1i(glGetUniformLocation(p, "kernelTex"), 2);
  glUniform2f(glGetUniformLocation(p, "stepxy"), 1.0f / m_gl.pw, 1.0f / m_gl.ph);
  glUniform1f(glGetUniformLocation(p, "m_ditherEnabled"), 1.0f);
  glUniform1i(glGetUniformLocation(p, "m_dither"), 3);
  glUniform1f(glGetUniformLocation(p, "m_ditherquant"), win.format == GL_RGB10_A2 ? 1023.0f : 255.0f);
  glUniform2f(glGetUniformLocation(p, "m_dithersize"), static_cast<float>(dither_size),
              static_cast<float>(dither_size));
  const float imgw = (crop.x1 - crop.x0) / m_gl.pw;
  const float imgh = (crop.y1 - crop.y0) / m_gl.ph;
  const GLfloat vert[4][3] = {{d.x0, d.y0, 0}, {d.x1, d.y0, 0}, {d.x1, d.y1, 0}, {d.x0, d.y1, 0}};
  const GLfloat tex[4][2] = {{0, 0}, {imgw, 0}, {imgw, imgh}, {0, imgh}};
  const GLubyte idx[4] = {0, 1, 3, 2};
  const GLint vl = glGetAttribLocation(p, "m_attrpos");
  const GLint tl = glGetAttribLocation(p, "m_attrcord");
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glVertexAttribPointer(vl, 3, GL_FLOAT, GL_FALSE, 0, vert);
  glVertexAttribPointer(tl, 2, GL_FLOAT, GL_FALSE, 0, tex);
  glEnableVertexAttribArray(vl);
  glEnableVertexAttribArray(tl);
  glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, idx);
  glDisableVertexAttribArray(tl);
  glDisableVertexAttribArray(vl);
  glUseProgram(0);
  glBindTexture(GL_TEXTURE_2D, 0);
}

// ---------------------------------------------------------------------------------------------------------------

struct Counts
{
  unsigned draws;
  unsigned restores;
  unsigned kept;
};

//! What went wrong in the presentations of a sequence, each kind on one line
struct Issues
{
  std::string bytes;
  std::string state;
  std::string own;
};

void Report(const char* name, const Issues& is)
{
  Check(is.bytes.empty(), "%s: presentations that differ from the picture drawn again:%s", name, is.bytes.c_str());
  Check(is.state.empty(), "%s: the GL state left by presentations:%s", name, is.state.c_str());
}

//! A presentation by each renderer, the one that copies into win and the one that draws again into ref; their bytes
//! compared, and the state that the one that copies leaves
void PresentBoth(Issues& is,
                 size_t i,
                 CRenderer& r,
                 Window& win,
                 CRenderer& ref,
                 Window& refWin,
                 const Showing& s,
                 unsigned& frame)
{
  win.Use();
  GLuint sentinel = 0;
  glGenRenderbuffers(1, &sentinel);
  glBindRenderbuffer(GL_RENDERBUFFER, sentinel);
  const GLuint fb = win.Next();
  r.Present(win, fb, s, frame);
  GLint draw = -1;
  GLint read = -1;
  GLint rb = -1;
  GLint viewport[4];
  GLint scissor[4];
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
  glGetIntegerv(GL_RENDERBUFFER_BINDING, &rb);
  glGetIntegerv(GL_VIEWPORT, viewport);
  glGetIntegerv(GL_SCISSOR_BOX, scissor);
  const GLenum err = glGetError();
  std::string why;
  if (draw != static_cast<GLint>(fb) || read != static_cast<GLint>(fb))
    why += " the window not bound for drawing and reading,";
  if (!glIsEnabled(GL_SCISSOR_TEST) || std::memcmp(viewport, win.viewport, sizeof(viewport)) != 0 ||
      std::memcmp(scissor, win.viewport, sizeof(scissor)) != 0)
    why += " the scissor, the viewport or the scissor box not as Kodi set them,";
  if (rb != static_cast<GLint>(sentinel))
    why += " another renderbuffer bound,";
  if (err != GL_NO_ERROR)
    why += " a GL error,";
  if (!why.empty())
    is.state += " " + std::to_string(i) + ":" + why;
  glBindRenderbuffer(GL_RENDERBUFFER, 0);
  glDeleteRenderbuffers(1, &sentinel);
  const std::vector<uint8_t> got = Read(win, fb);

  refWin.Use();
  const GLuint rfb = refWin.Next();
  ref.Present(refWin, rfb, s, frame);
  const std::vector<uint8_t> want = Read(refWin, rfb);
  const size_t n = Differ(got, want);
  if (n != 0)
    is.bytes += " " + std::to_string(i) + " (" + std::to_string(n) + " pixels)";
  ++frame;
}

void Expect(const char* name, const CRenderer& r, const Counts& before, const Counts& want)
{
  const unsigned d = r.draws - before.draws;
  const unsigned c = r.restores - before.restores;
  const unsigned k = r.copy.Kept() - before.kept;
  Check(d == want.draws && c == want.restores && k == want.kept,
        "%s: drawn %u, copied %u, kept %u; not %u, %u, %u", name, d, c, k, want.draws, want.restores, want.kept);
  Check(r.copy.Restored() == r.restores, "%s: the copy says %u copied, the renderer %u", name, r.copy.Restored(),
        r.restores);
}

Counts Now(const CRenderer& r)
{
  return Counts{r.draws, r.restores, r.copy.Kept()};
}

std::vector<Showing> Cadence(uint64_t& serial, const std::vector<int>& times)
{
  std::vector<Showing> v;
  for (int n : times)
  {
    ++serial;
    for (int i = 0; i < n; ++i)
    {
      Showing s;
      s.picture = serial;
      v.push_back(s);
    }
  }
  return v;
}

void Sequence(const char* kind,
              const char* name,
              CRenderer& r,
              Window& win,
              CRenderer& ref,
              Window& refWin,
              const std::vector<Showing>& shows,
              const Counts& want,
              unsigned& frame)
{
  char full[256];
  std::snprintf(full, sizeof(full), "%s, %s", kind, name);
  r.Flush();
  const Counts before = Now(r);
  Issues is;
  for (size_t i = 0; i < shows.size(); ++i)
    PresentBoth(is, i, r, win, ref, refWin, shows[i], frame);
  Report(full, is);
  Expect(full, r, before, want);
}

//! Every sequence, into a window (n framebuffers in turn, or the pbuffer's own) and a reference of its format
void Sequences(const char* kind, Gl& gl, Window& win, Window& refWin, unsigned& frame)
{
  CRenderer r(gl, true);
  CRenderer ref(gl, false);
  uint64_t serial = 0;

  Sequence(kind, "25 fps at 50 Hz", r, win, ref, refWin, Cadence(serial, {2, 2, 2, 2, 2, 2}), {7, 5, 6}, frame);
  Sequence(kind, "24 fps at 60 Hz", r, win, ref, refWin, Cadence(serial, {3, 2, 3, 2}), {5, 5, 4}, frame);
  Sequence(kind, "50 fps at 50 Hz", r, win, ref, refWin, Cadence(serial, {1, 1, 1, 1, 1, 1, 1, 1}), {8, 0, 0},
           frame);
  Sequence(kind, "a pause", r, win, ref, refWin, Cadence(serial, {8}), {2, 6, 1}, frame);
  Sequence(kind, "a picture late", r, win, ref, refWin, Cadence(serial, {1, 1, 2, 1, 1, 1}), {7, 0, 2}, frame);

  {
    std::vector<Showing> v = Cadence(serial, {5});
    v[2].look = v[3].look = v[4].look = 1;
    Sequence(kind, "the colour settings changed in a pause", r, win, ref, refWin, v, {3, 2, 2}, frame);
  }
  {
    std::vector<Showing> v = Cadence(serial, {5});
    const float w = static_cast<float>(win.viewport[2]);
    const float h = static_cast<float>(win.viewport[3]);
    for (size_t i = 2; i < v.size(); ++i)
      v[i].dest = Place{w * 0.125f, h * 0.125f, w * 0.875f, h * 0.875f};
    Sequence(kind, "zoomed in a pause", r, win, ref, refWin, v, {3, 2, 2}, frame);
  }
  {
    std::vector<Showing> v = Cadence(serial, {5});
    for (size_t i = 2; i < v.size(); ++i)
      v[i].crop = Place{8, 4, static_cast<float>(gl.pw - 8), static_cast<float>(gl.ph - 4)};
    Sequence(kind, "cropped in a pause", r, win, ref, refWin, v, {3, 2, 2}, frame);
  }
  {
    std::vector<Showing> v = Cadence(serial, {4});
    for (auto& s : v)
      s.dest = Place{10.3f, 20.7f, 600.3f, 340.2f};
    Sequence(kind, "a pause, placed between pixels", r, win, ref, refWin, v, {2, 2, 1}, frame);
  }
  {
    std::vector<Showing> v = Cadence(serial, {4});
    for (auto& s : v)
      s.dest = Place{10.5f, 20.0f, 600.0f, 340.0f};
    Sequence(kind, "a pause, an edge at the centre of a pixel", r, win, ref, refWin, v, {4, 0, 0}, frame);
  }
  {
    std::vector<Showing> v = Cadence(serial, {4});
    for (auto& s : v)
      s.blend = true;
    Sequence(kind, "a pause, blended", r, win, ref, refWin, v, {4, 0, 0}, frame);
  }
  {
    // (the window's viewport not at its corner: the copy is not the window, its scissor box not the copy's)
    GLint saved[4];
    std::memcpy(saved, win.viewport, sizeof(saved));
    const GLint inner[4] = {40, 24, win.w - 80, win.h - 48};
    std::memcpy(win.viewport, inner, sizeof(inner));
    std::memcpy(refWin.viewport, inner, sizeof(inner));
    Sequence(kind, "a pause, in a viewport that is not at the corner", r, win, ref, refWin, Cadence(serial, {4}),
             {2, 2, 1}, frame);
    std::memcpy(win.viewport, saved, sizeof(saved));
    std::memcpy(refWin.viewport, saved, sizeof(saved));
  }
  {
    // a capture of another picture into another framebuffer between: the first pass's framebuffer is drawn over, and
    // the picture shown after it is drawn again (it has that picture again for CaptureVideoOwnSize())
    char full[256];
    std::snprintf(full, sizeof(full), "%s, a capture of another picture in a pause", kind);
    r.Flush();
    const Counts before = Now(r);
    const uint64_t shown = ++serial;
    const uint64_t other = ++serial;
    Showing s;
    s.picture = shown;
    Issues is;
    PresentBoth(is, 0, r, win, ref, refWin, s, frame);
    PresentBoth(is, 1, r, win, ref, refWin, s, frame);
    win.Use();
    Window capture = MakeWindow(win.w, win.h, GL_RGBA8, 1);
    Showing c;
    c.picture = other;
    r.Present(capture, capture.Next(), c, frame++, false);
    FreeWindow(capture);
    for (size_t i = 2; i < 4; ++i)
    {
      PresentBoth(is, i, r, win, ref, refWin, s, frame);
      if (r.OwnSize() != ref.OwnSize())
        is.own += " " + std::to_string(i);
    }
    Report(full, is);
    Check(is.own.empty(),
          "%s: the first pass's framebuffer has another picture than the one shown (CaptureVideoOwnSize()) after "
          "presentations%s",
          full, is.own.c_str());
    Expect(full, r, before, {3, 1, 2});
  }
  {
    // the copy lost, as a context that went leaves it: not used, nothing copied until the renderer is set up again
    char full[256];
    std::snprintf(full, sizeof(full), "%s, the copy lost in a pause", kind);
    const std::vector<Showing> v = Cadence(serial, {9});
    r.Flush();
    Counts before = Now(r);
    Issues is;
    for (size_t i = 0; i < 3; ++i)
      PresentBoth(is, i, r, win, ref, refWin, v[i], frame);
    Expect(full, r, before, {2, 1, 1});
    GLuint lost = r.copy.Framebuffer();
    Check(lost != 0, "%s: a copy was made", full);
    glDeleteFramebuffers(1, &lost);
    before = Now(r);
    for (size_t i = 3; i < 6; ++i)
      PresentBoth(is, i, r, win, ref, refWin, v[i], frame);
    Expect(full, r, before, {3, 0, 0});
    Check(r.copy.Failed(), "%s: the copy is marked failed", full);
    // (set up again: Flush(), UpdateVideoFilter(), LoadShaders())
    r.copy.Reset();
    r.cadence.Reset();
    before = Now(r);
    for (size_t i = 6; i < 9; ++i)
      PresentBoth(is, i, r, win, ref, refWin, v[i], frame);
    Expect(full, r, before, {2, 1, 1});
    Check(!r.copy.Failed(), "%s: copied again once set up again", full);
    Report(full, is);
  }
}

// ---------------------------------------------------------------------------------------------------------------

void CoveredPixelsChecks()
{
  const GLint vp[4] = {0, 0, 640, 360};
  Rect r{};
  auto rect = [&](float x0, float y0, float x1, float y1, const GLint* scissor = nullptr)
  {
    // (as projected: y up, top left, top right, bottom right, bottom left)
    const float x[4] = {x0, x1, x1, x0};
    const float y[4] = {y1, y1, y0, y0};
    return CoveredPixels(x, y, vp, scissor, r);
  };
  Check(rect(10, 20, 110, 70) && r == Rect{10, 20, 110, 70}, "whole pixels: the rectangle itself");
  Check(rect(10.3f, 20.7f, 110.3f, 70.2f) && r == Rect{10, 21, 110, 70},
        "between pixels: the pixels whose centres are inside (%d %d %d %d)", r[0], r[1], r[2], r[3]);
  Check(rect(9.6f, 20, 110, 70) && r == Rect{10, 20, 110, 70}, "an edge at 9.6: the first pixel 10 (%d)", r[0]);
  Check(rect(9.4f, 20, 110, 70) && r == Rect{9, 20, 110, 70}, "an edge at 9.4: the first pixel 9 (%d)", r[0]);
  Check(!rect(10.5f, 20, 110, 70), "an edge at the centre of a pixel: not");
  Check(!rect(10.45f, 20, 110, 70) && !rect(10.56f, 20, 110, 70) && !rect(10, 20, 110, 70.46f),
        "an edge nearer than 1/16 of a pixel to a centre: not");
  Check(rect(10.43f, 20, 110, 70) && rect(10.57f, 20, 110, 70), "an edge 1/16 of a pixel or more from a centre");
  {
    const float x[4] = {110, 110, 10, 10};
    const float y[4] = {70, 20, 20, 70};
    Check(CoveredPixels(x, y, vp, nullptr, r) && r == Rect{10, 20, 110, 70}, "the corners from another one");
  }
  {
    const float x[4] = {10, 110, 110, 10};
    const float y[4] = {70, 20, 70, 20};
    Check(!CoveredPixels(x, y, vp, nullptr, r), "corners out of their order around it: not");
  }
  {
    const float x[4] = {10.1f, 110, 110, 10.4f};
    const float y[4] = {70, 70, 20, 20};
    Check(CoveredPixels(x, y, vp, nullptr, r) && r == Rect{10, 20, 110, 70},
          "an edge that leans, between the same centres: the same pixels");
  }
  {
    const float x[4] = {10.3f, 110, 110, 10.7f};
    const float y[4] = {70, 70, 20, 20};
    Check(!CoveredPixels(x, y, vp, nullptr, r), "an edge that leans across a centre: not");
  }
  {
    const float x[4] = {10, 110, 120, 10};
    const float y[4] = {70, 70, 20, 20};
    Check(!CoveredPixels(x, y, vp, nullptr, r), "a corner out of the rectangle: not");
  }
  Check(!rect(10, 20, 10.2f, 70), "no pixel: not");
  Check(!rect(std::nanf(""), 20, 110, 70) && !rect(-1e9f, 20, 110, 70), "a corner that is no number, or far: not");
  Check(!rect(600, 20, 641, 70) && !rect(-1, 20, 100, 70), "out of the viewport: not");
  Check(rect(600, 20, 640, 70) && r == Rect{600, 20, 640, 70}, "to the viewport's edge");
  const GLint box[4] = {0, 0, 320, 360};
  Check(!rect(300, 20, 330, 70, box) && rect(290, 20, 320, 70, box), "out of the scissor box: not; inside it");

  // through the GUI's camera: a place of whole pixels of the GUI, whole pixels of the window
  const GLint inner[4] = {40, 24, 560, 312};
  for (const GLint* v : {vp, inner})
  {
    const Camera c = CameraOf(v);
    const float gx[4] = {0, static_cast<float>(v[2]), static_cast<float>(v[2]), 0};
    const float gy[4] = {0, 0, static_cast<float>(v[3]), static_cast<float>(v[3])};
    float x[4];
    float y[4];
    bool ok = true;
    for (int i = 0; i < 4; ++i)
      ok = ok && Project(gx[i], gy[i], c, v, x[i], y[i]);
    Check(ok && CoveredPixels(x, y, v, v, r) && r == Rect{v[0], v[1], v[0] + v[2], v[1] + v[3]},
          "the whole viewport %dx%d at %d,%d through the GUI's camera: all of it (%d %d %d %d)", v[2], v[3], v[0],
          v[1], r[0], r[1], r[2], r[3]);
  }
}

void KeptFormatChecks(EGLDisplay dpy, EGLContext ctx, const std::vector<std::pair<EGLConfig, const char*>>& configs)
{
  struct Case
  {
    GLenum format;
    GLsizei samples;
    GLenum want;
    const char* name;
  };
  const Case cases[] = {{GL_RGBA8, 0, GL_RGBA8, "RGBA8"},
                        {GL_RGB8, 0, GL_RGBA8, "RGB8"},
                        {GL_RGB10_A2, 0, GL_RGB10_A2, "RGB10_A2"},
                        {GL_RGBA16F, 0, 0, "RGBA16F"},
                        {GL_RGB565, 0, 0, "RGB565"},
                        {GL_SRGB8_ALPHA8, 0, 0, "SRGB8_ALPHA8"},
                        {GL_RGBA8, 4, 0, "RGBA8 of 4 samples"}};
  for (const Case& c : cases)
  {
    Window w = MakeWindow(64, 32, c.format, 1, c.samples);
    glBindFramebuffer(GL_FRAMEBUFFER, w.fbs[0]);
    const GLenum got = CRepeatCopyGLES::KeptFormat();
    Check(got == c.want, "a framebuffer of %s: kept as 0x%x, not 0x%x", c.name, got, c.want);
    if (c.format == GL_RGBA8 && c.samples == 0)
    {
      glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
      Check(CRepeatCopyGLES::KeptFormat() == 0, "RGBA8 with a channel not written: not kept");
      glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      glEnable(GL_RASTERIZER_DISCARD);
      Check(CRepeatCopyGLES::KeptFormat() == 0, "RGBA8 with the rasterizer discarding: not kept");
      glDisable(GL_RASTERIZER_DISCARD);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    FreeWindow(w);
  }
  {
    GLuint fb = 0;
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    Check(CRepeatCopyGLES::KeptFormat() == 0, "a framebuffer without a colour buffer: not kept");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
  }
  glGetError();
  // the window's own framebuffer, of each config (EGL_KHR_no_config_context)
  for (const auto& [cfg, name] : configs)
  {
    const EGLint attr[] = {EGL_WIDTH, 64, EGL_HEIGHT, 32, EGL_NONE};
    EGLSurface s = eglCreatePbufferSurface(dpy, cfg, attr);
    if (s == EGL_NO_SURFACE || !eglMakeCurrent(dpy, s, s, ctx))
    {
      Check(false, "a pbuffer of %s", name);
      continue;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    const GLenum got = CRepeatCopyGLES::KeptFormat();
    const std::string n = name;
    const GLenum want = n.rfind("8888", 0) == 0 || n.rfind("8880", 0) == 0     ? GL_RGBA8
                        : n.rfind("1010102", 0) == 0 || n.rfind("1010100", 0) == 0 ? GL_RGB10_A2
                                                                                     : 0;
    Check(got == (n.find("samples") != std::string::npos ? 0 : want), "the window's own framebuffer, %s: 0x%x", name,
          got);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
    eglDestroySurface(dpy, s);
  }
}

EGLConfig FindConfig(EGLDisplay dpy, int r, int g, int b, int a, int samples, bool fixed = true)
{
  EGLConfig cfgs[512];
  EGLint n = 0;
  const EGLint attr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  if (!eglChooseConfig(dpy, attr, cfgs, 512, &n))
    return nullptr;
  for (EGLint i = 0; i < n; ++i)
  {
    EGLint v[6] = {};
    eglGetConfigAttrib(dpy, cfgs[i], EGL_RED_SIZE, &v[0]);
    eglGetConfigAttrib(dpy, cfgs[i], EGL_GREEN_SIZE, &v[1]);
    eglGetConfigAttrib(dpy, cfgs[i], EGL_BLUE_SIZE, &v[2]);
    eglGetConfigAttrib(dpy, cfgs[i], EGL_ALPHA_SIZE, &v[3]);
    eglGetConfigAttrib(dpy, cfgs[i], EGL_SAMPLES, &v[4]);
    eglGetConfigAttrib(dpy, cfgs[i], EGL_DEPTH_SIZE, &v[5]);
    EGLint type = EGL_COLOR_COMPONENT_TYPE_FIXED_EXT;
    eglGetConfigAttrib(dpy, cfgs[i], EGL_COLOR_COMPONENT_TYPE_EXT, &type);
    if (v[0] == r && v[1] == g && v[2] == b && v[3] == a && v[4] == samples && v[5] == 0 &&
        (type == EGL_COLOR_COMPONENT_TYPE_FIXED_EXT) == fixed)
      return cfgs[i];
  }
  return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------

double Ms(std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b)
{
  return std::chrono::duration<double, std::milli>(b - a).count();
}

double Median(std::vector<double> v)
{
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

//! The time of the GPU and of the CPU that a presentation takes, the picture drawn again by both passes against copied
//! where it can be: 1920x1080 into 3840x2160, Lanczos3 and dithered. Each cadence is presented ROUNDS times by each
//! renderer, in turns of A B B A (neither always first, as a GPU that shares its threads with other work is not as
//! fast at each moment), each round timed whole with each presentation finished; the median of the rounds is told,
//! with the fastest and the slowest.
void Bench(Gl& gl)
{
  constexpr int ROUNDS = 8;
  gl.Forget();
  gl.pw = 1920;
  gl.ph = 1080;
  Window win = MakeWindow(3840, 2160, GL_RGBA8, 3);
  Window refWin = MakeWindow(3840, 2160, GL_RGBA8, 3);
  CRenderer r(gl, true);
  CRenderer ref(gl, false);
  uint64_t serial = 0;
  unsigned frame = 0;
  struct Run
  {
    const char* name;
    std::vector<int> times;
  };
  // (each program and each copy made once before anything is timed: the shaders that the software GPU compiles as it
  // first draws them, the copy's renderbuffer)
  {
    const std::vector<Showing> warm = Cadence(serial, {3});
    for (const Showing& s : warm)
    {
      ref.Present(refWin, refWin.Next(), s, frame);
      r.Present(win, win.Next(), s, frame);
      ++frame;
    }
    glFinish();
  }
  const Run runs[] = {{"25 fps at 50 Hz", {2, 2, 2, 2, 2, 2}},
                      {"24 fps at 60 Hz", {3, 2, 3, 2, 3}},
                      {"50 fps at 50 Hz", {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
                      {"a pause", {12}}};
  for (const Run& run : runs)
  {
    const std::vector<Showing> shows = Cadence(serial, run.times);
    for (const Showing& s : shows)
      gl.Picture(s.picture);
    glFinish();
    std::vector<double> theirs;
    std::vector<double> mine;
    Counts before{};
    Counts after{};
    // one sequence by one renderer, each presentation finished as the swap of a frame would; its time a presentation
    // (both from the same frame: the same garbage and the same subtitles at each presentation)
    auto present = [&](CRenderer& who, Window& into, unsigned from) {
      auto t0 = std::chrono::steady_clock::now();
      for (const Showing& s : shows)
      {
        who.Present(into, into.Next(), s, from++);
        glFinish();
      }
      return Ms(t0, std::chrono::steady_clock::now()) / shows.size();
    };
    for (int round = 0; round < ROUNDS; ++round)
    {
      // (as a new video: nothing kept from the round before)
      r.Flush();
      before = Now(r);
      if (round % 4 == 0 || round % 4 == 3)
      {
        theirs.push_back(present(ref, refWin, frame));
        mine.push_back(present(r, win, frame));
      }
      else
      {
        mine.push_back(present(r, win, frame));
        theirs.push_back(present(ref, refWin, frame));
      }
      frame += static_cast<unsigned>(shows.size());
      after = Now(r);
    }
    const size_t n = Differ(Read(win, win.fbs[win.turn]), Read(refWin, refWin.fbs[refWin.turn]));
    Check(n == 0, "bench, %s: the last presentation the same bytes (%zu pixels differ)", run.name, n);
    const double t = Median(theirs);
    const double m = Median(mine);
    std::printf("BENCH %s: drawn again %.1f ms a presentation, copied %.1f ms (%.0f %% less); median of %d rounds in "
                "turn (drawn again %.1f to %.1f, copied %.1f to %.1f); of %zu, %u drawn, %u copied, %u kept\n",
                run.name, t, m, 100.0 * (t - m) / t, ROUNDS, *std::min_element(theirs.begin(), theirs.end()),
                *std::max_element(theirs.begin(), theirs.end()), *std::min_element(mine.begin(), mine.end()),
                *std::max_element(mine.begin(), mine.end()), shows.size(), after.draws - before.draws,
                after.restores - before.restores, after.kept - before.kept);
  }
  // what looking at a presentation costs where nothing is copied: the queries of the key, 10000 times
  {
    Showing s;
    s.picture = ++serial;
    const GLuint fb = win.Next();
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glEnable(GL_SCISSOR_TEST);
    SetViewPort(win.viewport);
    glDisable(GL_BLEND);
    glFinish();
    RepeatKey key;
    unsigned found = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 10000; ++i)
      found += r.Key(win, s, key) ? 1 : 0;
    glFinish();
    const double us = Ms(t0, std::chrono::steady_clock::now()) * 1000 / 10000;
    Check(found == 10000, "bench: the key of a whole picture found each time (%u of 10000)", found);
    std::printf("BENCH the key of a presentation (its GL queries and the place of the picture): %.2f us\n", us);
  }
  // each piece, 8 times; the median
  {
    Showing s;
    s.picture = ++serial;
    gl.Picture(s.picture);
    const GLuint fb = win.Next();
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glEnable(GL_SCISSOR_TEST);
    SetViewPort(win.viewport);
    glDisable(GL_BLEND);
    glFinish();
    const Place d{0, 0, 3840, 2160};
    std::vector<double> first;
    std::vector<double> second;
    std::vector<double> keep;
    std::vector<double> back;
    RepeatKey key;
    key.picture = s.picture;
    key.rect = Rect{0, 0, 3840, 2160};
    key.format = GL_RGBA8;
    for (int i = 0; i < 8; ++i)
    {
      auto t0 = std::chrono::steady_clock::now();
      r.FirstPass(s);
      glFinish();
      auto t1 = std::chrono::steady_clock::now();
      r.SecondPass(win, s, d);
      glFinish();
      auto t2 = std::chrono::steady_clock::now();
      r.copy.Keep(key);
      glFinish();
      auto t3 = std::chrono::steady_clock::now();
      r.copy.Restore(key);
      glFinish();
      auto t4 = std::chrono::steady_clock::now();
      first.push_back(Ms(t0, t1));
      second.push_back(Ms(t1, t2));
      keep.push_back(Ms(t2, t3));
      back.push_back(Ms(t3, t4));
    }
    std::printf("BENCH pieces, 1920x1080 into 3840x2160, the median of 8: first pass %.1f ms, second pass (Lanczos3, "
                "dithered) %.1f ms, kept %.1f ms, copied back %.1f ms\n",
                Median(first), Median(second), Median(keep), Median(back));
  }
  FreeWindow(win);
  FreeWindow(refWin);
  gl.Forget();
}
} // unnamed namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::fprintf(stderr, "usage: repeat_gl_test <Kodi tree> [bench]\n");
    return 2;
  }
  const bool bench = argc > 2 && std::strcmp(argv[2], "bench") == 0;
  Gl gl;
  gl.tree = argv[1];

  EGLDisplay dpy = EGL_NO_DISPLAY;
  auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  if (get)
    dpy = get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
  EGLint major = 0;
  EGLint minor = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API) ||
      !std::strstr(eglQueryString(dpy, EGL_EXTENSIONS), "EGL_KHR_no_config_context"))
  {
    std::printf("FAIL: no EGL display of OpenGL ES with EGL_KHR_no_config_context\n");
    return 1;
  }
  const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctxAttr);
  const EGLConfig c8888 = FindConfig(dpy, 8, 8, 8, 8, 0);
  const EGLConfig c1010102 = FindConfig(dpy, 10, 10, 10, 2, 0);
  if (ctx == EGL_NO_CONTEXT || !c8888 || !c1010102)
  {
    std::printf("FAIL: no OpenGL ES 3 context, or no pbuffer of 8 and of 10 bits\n");
    return 1;
  }
  if (!eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx))
  {
    std::printf("FAIL: the context is not made current without a surface\n");
    return 1;
  }
  const char* ext = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
  if (!std::strstr(ext, "GL_EXT_color_buffer_float") || !std::strstr(ext, "GL_EXT_texture_norm16"))
  {
    std::printf("FAIL: no GL_EXT_color_buffer_float or GL_EXT_texture_norm16\n");
    return 1;
  }
  std::printf("GL_RENDERER %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
  gl.pw = 320;
  gl.ph = 180;
  if (!MakePrograms(gl))
  {
    std::printf("FAIL: the programs\n");
    return 1;
  }

  if (bench)
  {
    Bench(gl);
    if (g_failures)
    {
      std::printf("FAILED (%d of %d checks)\n", g_failures, g_checks);
      return 1;
    }
    std::printf("ALL PASSED: the bench, %d checks\n", g_checks);
    return 0;
  }

  CoveredPixelsChecks();
  {
    std::vector<std::pair<EGLConfig, const char*>> configs;
    const struct
    {
      int r, g, b, a, samples;
      const char* name;
    } want[] = {{8, 8, 8, 8, 0, "8888"},
                {8, 8, 8, 0, 0, "8880"},
                {10, 10, 10, 2, 0, "1010102"},
                {10, 10, 10, 0, 0, "1010100"},
                {5, 6, 5, 0, 0, "565"},
                {8, 8, 8, 8, 4, "8888, 4 samples"}};
    for (const auto& w : want)
    {
      const EGLConfig c = FindConfig(dpy, w.r, w.g, w.b, w.a, w.samples);
      Check(c != nullptr, "a config of %s", w.name);
      if (c)
        configs.emplace_back(c, w.name);
    }
    const EGLConfig half = FindConfig(dpy, 16, 16, 16, 16, 0, false);
    if (half)
      configs.emplace_back(half, "16161616 of floats");
    KeptFormatChecks(dpy, ctx, configs);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
  }

  unsigned frame = 1;
  // three framebuffers of the window in turn, of 8 and of 10 bits
  for (const GLenum format : {GL_RGBA8, GL_RGB10_A2})
  {
    Window win = MakeWindow(640, 360, format, 3);
    Window refWin = MakeWindow(640, 360, format, 1);
    Sequences(format == GL_RGBA8 ? "3 framebuffers of RGBA8" : "3 framebuffers of RGB10_A2", gl, win, refWin, frame);
    FreeWindow(win);
    FreeWindow(refWin);
  }
  // the window's own framebuffer (a pbuffer), of 8 and of 10 bits; the picture drawn again into another of its config
  for (const auto& [cfg, format] : {std::pair{c8888, GLenum{GL_RGBA8}}, std::pair{c1010102, GLenum{GL_RGB10_A2}}})
  {
    const EGLint attr[] = {EGL_WIDTH, 640, EGL_HEIGHT, 360, EGL_NONE};
    EGLSurface s = eglCreatePbufferSurface(dpy, cfg, attr);
    EGLSurface rs = eglCreatePbufferSurface(dpy, cfg, attr);
    if (s == EGL_NO_SURFACE || rs == EGL_NO_SURFACE || !eglMakeCurrent(dpy, s, s, ctx))
    {
      Check(false, "two pbuffers of 640x360");
      continue;
    }
    Window win = MakeWindow(640, 360, format, 0);
    Window refWin = MakeWindow(640, 360, format, 0);
    win.dpy = refWin.dpy = dpy;
    win.ctx = refWin.ctx = ctx;
    win.surface = s;
    refWin.surface = rs;
    Sequences(format == GL_RGBA8 ? "the window's own framebuffer of 8 bits"
                                 : "the window's own framebuffer of 10 bits",
              gl, win, refWin, frame);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
    eglDestroySurface(dpy, s);
    eglDestroySurface(dpy, rs);
  }
  // the window's format changed in a pause: kept again in the other
  {
    Window w8 = MakeWindow(640, 360, GL_RGBA8, 3);
    Window r8 = MakeWindow(640, 360, GL_RGBA8, 1);
    Window w10 = MakeWindow(640, 360, GL_RGB10_A2, 3);
    Window r10 = MakeWindow(640, 360, GL_RGB10_A2, 1);
    CRenderer r(gl, true);
    CRenderer ref(gl, false);
    Showing s;
    s.picture = 1000;
    const char* name = "the window's format changed in a pause";
    const Counts before = Now(r);
    Issues is;
    for (size_t i = 0; i < 3; ++i)
      PresentBoth(is, i, r, w8, ref, r8, s, frame);
    for (size_t i = 3; i < 6; ++i)
      PresentBoth(is, i, r, w10, ref, r10, s, frame);
    Report(name, is);
    Expect(name, r, before, {3, 3, 2});
    FreeWindow(w8);
    FreeWindow(r8);
    FreeWindow(w10);
    FreeWindow(r10);
  }

  if (g_failures)
  {
    std::printf("FAILED (%d of %d checks)\n", g_failures, g_checks);
    return 1;
  }
  std::printf("ALL PASSED: %d checks\n", g_checks);
  return 0;
}
