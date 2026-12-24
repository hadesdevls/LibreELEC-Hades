// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test: a batch of the GUI's text drawn by Kodi's OpenGL ES font renderer (CGUIFontTTFGLES::LastEnd() of the tree
// under test, its text compiled here: fontbatch_gen in run-kodi-host.sh), on Mesa's software OpenGL ES 3 (llvmpipe,
// EGL with a pbuffer), with the GUI shaders of the tree (system/shaders/GLES/2.0) and the render system's rules for
// them (CRenderSystemGLES: a shader enabled is current, DisableGUIShader() makes the default method current and no
// program bound; the locations are those that the GL gives each program).
//
// CGUIFontTTF::End() calls LastEnd() even where Begin() skipped FirstBegin() (a font that has not cached a glyph yet:
// a button's empty second label), and other draws may run between a font's FirstBegin() and its LastEnd(). LastEnd()
// took its attribute locations from whatever shader was current: after a texture, the default one, whose fragment
// shader reads neither the colour nor the texture coordinates. Mesa keeps those inputs; a driver may leave them out
// (-1; the error is seen in logs with NVIDIA's), and -1 given to glEnableVertexAttribArray() is GL_INVALID_VALUE,
// which libplacebo, run next by the Dolby Vision bridge, took for its own error. The render system here gives the
// locations as such a driver does: -1 for an input whose varying the method's fragment shader does not read. Cases:
//  A. a font that has not cached a glyph, right after a texture: no OpenGL error (the premise: the default method's
//     fragment shader of the tree reads neither m_colour nor m_cord0, and the fonts' read both);
//  B. a batch whose shader, texture and blending other draws changed after its FirstBegin(): no error, and its text
//     drawn with its own texture, colour and blending;
//  C. a batch drawn right after its FirstBegin(), clipped by scissors and by the clip shader: the same;
//  D. an input that the shader's compiler left out (-1, as a driver may): no error;
//  E. (2.1) a batch of a font whose glyph texture holds emoji (RGBA): its own colours, through the shaders for them.
// Built with -DOLD_RULE, LastEnd() as it was (its calls, in its order), which must fail.
// Prints "ok:"/"FAIL:" lines and "<n> failed".
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef KODI_TREE
#error "KODI_TREE: the Kodi tree under test"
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

// ---- what LastEnd() reads of Kodi, as Kodi has it for this
struct SVertex
{
  float x, y, z;
  unsigned char r, g, b, a;
  float u, v;
};

struct CRect
{
  float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
  CRect() = default;
  CRect(float a, float b, float c, float d) : x1(a), y1(b), x2(c), y2(d) {}
  bool IsEmpty() const { return (x2 - x1) * (y2 - y1) == 0; }
  CRect& Intersect(const CRect& r)
  {
    x1 = std::clamp(x1, r.x1, r.x2);
    x2 = std::clamp(x2, r.x1, r.x2);
    y1 = std::clamp(y1, r.y1, r.y2);
    y2 = std::clamp(y2, r.y1, r.y2);
    return *this;
  }
};

struct TransformMatrix
{
};

class CMatrixGL
{
public:
  CMatrixGL() { Identity(); }
  explicit CMatrixGL(const TransformMatrix&) { Identity(); }
  void MultMatrixf(const CMatrixGL& b)
  {
    float r[16];
    for (int c = 0; c < 4; ++c)
      for (int row = 0; row < 4; ++row)
      {
        float s = 0;
        for (int k = 0; k < 4; ++k)
          s += m[k * 4 + row] * b.m[c * 4 + k];
        r[c * 4 + row] = s;
      }
    std::copy(r, r + 16, m);
  }
  void Translatef(float x, float y, float z)
  {
    CMatrixGL t;
    t.m[12] = x;
    t.m[13] = y;
    t.m[14] = z;
    MultMatrixf(t);
  }
  void Scalef(float x, float y, float z)
  {
    CMatrixGL t;
    t.m[0] = x;
    t.m[5] = y;
    t.m[10] = z;
    MultMatrixf(t);
  }
  operator const GLfloat*() const { return m; }

private:
  void Identity()
  {
    std::fill(m, m + 16, 0.0f);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
  }
  float m[16];
};

struct CMatrixGLStack
{
  CMatrixGL Get() const { return CMatrixGL(); }
};
static CMatrixGLStack glMatrixProject, glMatrixModview;

class CGraphicContext
{
public:
  CRect StereoCorrection(const CRect& r) const { return r; }
  CRect GetScissors() const { return CRect(-1, -1, 1, 1); }
  float GetGUIScaleX() const { return 1.0f; }
  float GetGUIScaleY() const { return 1.0f; }
  float ScaleFinalXCoord(float x, float) const { return x; }
  float ScaleFinalYCoord(float, float y) const { return y; }
  const TransformMatrix& GetGUIMatrix() const { return m_gui; }
  float GetTransformDepth() const { return 0.0f; }

private:
  TransformMatrix m_gui;
};

class CWinSystemBase
{
public:
  CGraphicContext& GetGfxContext() { return m_context; }

private:
  CGraphicContext m_context;
};

enum class ShaderMethodGLES
{
  SM_DEFAULT,
  SM_TEXTURE,
  SM_FONTS,
  SM_FONTS_SHADER_CLIP,
  SM_FONTS_RGBA,
  SM_FONTS_RGBA_SHADER_CLIP,
  SM_MAX
};

class CRenderSystemBase
{
public:
  virtual ~CRenderSystemBase() = default;
  static unsigned int m_GUIElementCount;
};
unsigned int CRenderSystemBase::m_GUIElementCount = 0;

// the render system's GUI shaders: the tree's files, compiled and linked as they are; each method's locations as the
// GL gives them (as CGLESShader takes them after linking)
class CRenderSystemGLES : public CRenderSystemBase
{
public:
  bool Make()
  {
    static const char* const FILES[][2] = {{"gles_shader.vert", "gles_shader_default.frag"},
                                           {"gles_shader.vert", "gles_shader_texture.frag"},
                                           {"gles_shader_simple.vert", "gles_shader_fonts.frag"},
                                           {"gles_shader_clip.vert", "gles_shader_fonts.frag"},
                                           {"gles_shader_simple.vert", "gles_shader_fonts.frag"},
                                           {"gles_shader_clip.vert", "gles_shader_fonts.frag"}};
    for (int i = 0; i < static_cast<int>(ShaderMethodGLES::SM_MAX); ++i)
    {
      m_frag[i] = Read(std::string("system/shaders/GLES/2.0/") + FILES[i][1]);
      const GLuint v = Compile(GL_VERTEX_SHADER, FILES[i][0]);
      const bool rgba = i >= static_cast<int>(ShaderMethodGLES::SM_FONTS_RGBA);
      const GLuint f = Compile(GL_FRAGMENT_SHADER, FILES[i][1], rgba ? "#define KODI_FONTS_RGBA 1\n" : "");
      if (!v || !f)
        return false;
      m_program[i] = glCreateProgram();
      glAttachShader(m_program[i], v);
      glAttachShader(m_program[i], f);
      glLinkProgram(m_program[i]);
      GLint linked = 0;
      glGetProgramiv(m_program[i], GL_LINK_STATUS, &linked);
      if (!linked)
      {
        std::printf("FAIL: %s + %s not linked\n", FILES[i][0], FILES[i][1]);
        return false;
      }
    }
    return true;
  }
  void EnableGUIShader(ShaderMethodGLES method)
  {
    m_method = method;
    glUseProgram(m_program[static_cast<int>(method)]);
    const GLint model = glGetUniformLocation(Current(), "m_model");
    const GLint proj = glGetUniformLocation(Current(), "m_proj");
    const GLint coord = glGetUniformLocation(Current(), "m_coord0Matrix");
    const CMatrixGL identity;
    for (GLint l : {model, proj, coord})
      glUniformMatrix4fv(l, 1, GL_FALSE, identity);
  }
  void DisableGUIShader()
  {
    glUseProgram(0);
    m_method = ShaderMethodGLES::SM_DEFAULT;
  }
  GLint GUIShaderGetPos() { return glGetAttribLocation(Current(), "m_attrpos"); }
  GLint GUIShaderGetCol() { return m_dropColour ? -1 : Input("m_attrcol", "m_colour"); }
  GLint GUIShaderGetCoord0() { return Input("m_attrcord0", "m_cord0"); }
  GLint GUIShaderGetClip() { return glGetUniformLocation(Current(), "m_shaderClip"); }
  GLint GUIShaderGetCoordStep() { return glGetUniformLocation(Current(), "m_cordStep"); }
  GLint GUIShaderGetMatrix() { return glGetUniformLocation(Current(), "m_matrix"); }
  GLint GUIShaderGetDepth() { return glGetUniformLocation(Current(), "m_depth"); }
  CRect ClipRectToScissorRect(const CRect& r) { return r; }
  void SetScissors(const CRect&) {}
  //! whether the fragment shader of a method reads a varying (by its text)
  bool Reads(ShaderMethodGLES method, const char* varying) const
  {
    return m_frag[static_cast<int>(method)].find(varying) != std::string::npos;
  }
  //! D: the colour input as a driver that left it out gives it
  bool m_dropColour = false;

private:
  GLuint Current() const { return m_program[static_cast<int>(m_method)]; }
  // an input as a driver that leaves out what the fragment shader does not read gives it
  GLint Input(const char* name, const char* varying) const
  {
    return Reads(m_method, varying) ? glGetAttribLocation(Current(), name) : -1;
  }
  // (the defines go after the #version, as CGLESShader puts them)
  static GLuint Compile(GLenum type, const char* file, const char* defines = "")
  {
    std::string text = Read(std::string("system/shaders/GLES/2.0/") + file);
    const size_t version = text.find("#version");
    if (version != std::string::npos)
      text.insert(text.find('\n', version) + 1, defines);
    if (text.empty())
    {
      std::printf("FAIL: no system/shaders/GLES/2.0/%s in the tree\n", file);
      return 0;
    }
    const GLuint s = glCreateShader(type);
    const char* source = text.c_str();
    glShaderSource(s, 1, &source, nullptr);
    glCompileShader(s);
    GLint compiled = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &compiled);
    if (!compiled)
    {
      char log[1024] = {};
      glGetShaderInfoLog(s, sizeof(log), nullptr, log);
      std::printf("FAIL: %s not compiled: %s\n", file, log);
      return 0;
    }
    return s;
  }
  GLuint m_program[static_cast<int>(ShaderMethodGLES::SM_MAX)] = {};
  std::string m_frag[static_cast<int>(ShaderMethodGLES::SM_MAX)];
  ShaderMethodGLES m_method = ShaderMethodGLES::SM_DEFAULT;
};

static CWinSystemBase g_winSystem;
static CRenderSystemGLES g_renderSystem;

class CServiceBroker
{
public:
  static CWinSystemBase* GetWinSystem() { return &g_winSystem; }
  static CRenderSystemBase* GetRenderSystem() { return &g_renderSystem; }
};

struct CVertexBuffer
{
  GLuint bufferHandle = 0;
  size_t size = 0;
};

namespace
{
constexpr size_t ELEMENT_ARRAY_MAX_CHAR_INDEX = 1000;
} // namespace

// the members of the font that LastEnd() reads
class CGUIFontTTFGLES
{
public:
  struct CTranslatedVertices
  {
    float m_translateX = 0;
    float m_translateY = 0;
    float m_translateZ = 0;
    float m_offsetX = 0;
    float m_offsetY = 0;
    const CVertexBuffer* m_vertexBuffer = nullptr;
    CRect m_clip;
  };
  void LastEnd();
  static void CreateStaticVertexBuffers()
  {
    if (m_elementArrayHandle)
      return;
    std::vector<GLushort> index;
    for (GLushort c = 0; c < ELEMENT_ARRAY_MAX_CHAR_INDEX; ++c)
      for (GLushort k : {0, 1, 2, 2, 3, 0})
        index.push_back(static_cast<GLushort>(4 * c + k));
    glGenBuffers(1, &m_elementArrayHandle);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_elementArrayHandle);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, index.size() * sizeof(GLushort), index.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  }
  std::vector<CTranslatedVertices> m_vertexTrans;
  std::vector<SVertex> m_vertex;
  bool m_scissorClip{false};
  bool m_colorTexture{false};
  GLuint m_nTexture = 0;
  unsigned int m_textureWidth{4};
  unsigned int m_textureHeight{4};
  static GLuint m_elementArrayHandle;
};
GLuint CGUIFontTTFGLES::m_elementArrayHandle = 0;

#ifndef OLD_RULE
// the tree's CGUIFontTTFGLES::LastEnd(), as it is there
#include "lastend.inc"
#else
// LastEnd() before: its calls, in its order (the locations of the shader current when it runs)
void CGUIFontTTFGLES::LastEnd()
{
  assert(m_vertex.empty());
  CWinSystemBase* const winSystem = CServiceBroker::GetWinSystem();
  CRenderSystemGLES* renderSystem = dynamic_cast<CRenderSystemGLES*>(CServiceBroker::GetRenderSystem());
  GLint posLoc = renderSystem->GUIShaderGetPos();
  GLint colLoc = renderSystem->GUIShaderGetCol();
  GLint tex0Loc = renderSystem->GUIShaderGetCoord0();
  GLint clipUniformLoc = renderSystem->GUIShaderGetClip();
  GLint coordStepUniformLoc = renderSystem->GUIShaderGetCoordStep();
  GLint matrixUniformLoc = renderSystem->GUIShaderGetMatrix();
  GLint depthLoc = renderSystem->GUIShaderGetDepth();
  CreateStaticVertexBuffers();
  glEnableVertexAttribArray(posLoc);
  glEnableVertexAttribArray(colLoc);
  glEnableVertexAttribArray(tex0Loc);
  if (!m_vertexTrans.empty())
  {
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_elementArrayHandle);
    CGraphicContext& context = winSystem->GetGfxContext();
    for (size_t i = 0; i < m_vertexTrans.size(); i++)
    {
      if (!m_scissorClip)
      {
        const CRect& c = m_vertexTrans[i].m_clip;
        const float clipBoundaries[4] = {c.x1, c.y1, c.x2, c.y2};
        glUniform4fv(clipUniformLoc, 1, clipBoundaries);
        const float textureSteps[4] = {1.f / m_textureWidth, 1.f / m_textureHeight, 1.f, 1.f};
        glUniform4fv(coordStepUniformLoc, 1, textureSteps);
      }
      CMatrixGL matrix = glMatrixProject.Get();
      matrix.MultMatrixf(glMatrixModview.Get());
      glUniform1f(depthLoc, context.GetTransformDepth());
      glUniformMatrix4fv(matrixUniformLoc, 1, GL_FALSE, matrix);
      glBindBuffer(GL_ARRAY_BUFFER, m_vertexTrans[i].m_vertexBuffer->bufferHandle);
      glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, sizeof(SVertex),
                            reinterpret_cast<GLvoid*>(offsetof(SVertex, x)));
      glVertexAttribPointer(colLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SVertex),
                            reinterpret_cast<GLvoid*>(offsetof(SVertex, r)));
      glVertexAttribPointer(tex0Loc, 2, GL_FLOAT, GL_FALSE, sizeof(SVertex),
                            reinterpret_cast<GLvoid*>(offsetof(SVertex, u)));
      glDrawElements(GL_TRIANGLES, 6 * m_vertexTrans[i].m_vertexBuffer->size, GL_UNSIGNED_SHORT, 0);
      CRenderSystemBase::m_GUIElementCount++;
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  }
  glDisableVertexAttribArray(posLoc);
  glDisableVertexAttribArray(colLoc);
  glDisableVertexAttribArray(tex0Loc);
  renderSystem->DisableGUIShader();
}
#endif

enum
{
  W = 32,
  H = 32
};

static std::string Errors()
{
  std::string s;
  for (int i = 0; i < 16; ++i)
  {
    const GLenum e = glGetError();
    if (e == GL_NO_ERROR)
      break;
    char b[16];
    std::snprintf(b, sizeof(b), "%s0x%04x", s.empty() ? "" : " ", e);
    s += b;
  }
  return s;
}

static GLuint g_glyphs = 0, g_pictures = 0, g_other = 0;

// what other draws leave: the default method current and no program (DisableGUIShader()), another texture bound
// (transparent), blending off and another blend function
static void OtherDraws()
{
  g_renderSystem.EnableGUIShader(ShaderMethodGLES::SM_TEXTURE);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, g_other);
  glBlendFunc(GL_ONE, GL_ZERO);
  glDisable(GL_BLEND);
  g_renderSystem.DisableGUIShader();
}

// what FirstBegin() leaves of a font whose glyph texture is up to date: its shader current (and before, its blending
// and its texture bound, which LastEnd() now sets up itself)
static void FirstBegin(const CGUIFontTTFGLES& font)
{
  using M = ShaderMethodGLES;
  g_renderSystem.EnableGUIShader(font.m_colorTexture ? M::SM_FONTS_RGBA : M::SM_FONTS);
  if (!font.m_scissorClip)
    g_renderSystem.EnableGUIShader(font.m_colorTexture ? M::SM_FONTS_RGBA_SHADER_CLIP : M::SM_FONTS_SHADER_CLIP);
#ifdef OLD_RULE
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
  glEnable(GL_BLEND);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, font.m_nTexture);
#endif
}

// a batch of one glyph over the middle of the pbuffer, red (white for an emoji), its texture at 128 of 255
static void Batch(CGUIFontTTFGLES& font, bool white = false)
{
  static CVertexBuffer quads[2];
  CVertexBuffer& g_quad = quads[white];
  if (!g_quad.bufferHandle)
  {
    const float c[4][4] = {{-0.5f, -0.5f, 0, 0}, {0.5f, -0.5f, 1, 0}, {0.5f, 0.5f, 1, 1}, {-0.5f, 0.5f, 0, 1}};
    SVertex v[4];
    for (int i = 0; i < 4; ++i)
      v[i] = SVertex{c[i][0], c[i][1], 0.0f, 255, static_cast<unsigned char>(white ? 255 : 0),
                     static_cast<unsigned char>(white ? 255 : 0), 255, c[i][2], c[i][3]};
    glGenBuffers(1, &g_quad.bufferHandle);
    glBindBuffer(GL_ARRAY_BUFFER, g_quad.bufferHandle);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    g_quad.size = 1;
  }
  font.m_vertexTrans.clear();
  CGUIFontTTFGLES::CTranslatedVertices t;
  t.m_vertexBuffer = &g_quad;
  t.m_clip = CRect(-1, -1, 1, 1);
  font.m_vertexTrans.push_back(t);
}

// the framebuffer before a case: blue, alpha 0
static void Clear()
{
  glDisable(GL_BLEND);
  glClearColor(0, 0, 1, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  Errors();
}

// the middle pixel against red at 128/255 blended by the font's factors over blue at alpha 0: 128, 0, 127, 128
static void Pixel(const std::string& what, const std::array<int, 4>& want = {128, 0, 127, 128})
{
  unsigned char p[4] = {};
  glReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  bool ok = true;
  for (int i = 0; i < 4; ++i)
    ok = ok && std::abs(p[i] - want[i]) <= 2;
  char b[96];
  std::snprintf(b, sizeof(b), "%d %d %d %d, not %d %d %d %d", p[0], p[1], p[2], p[3], want[0], want[1], want[2],
                want[3]);
  check(ok, what, ok ? "" : b);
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
  std::printf("GL_RENDERER: %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
  if (!g_renderSystem.Make())
  {
    std::printf("1 failed\n");
    return 1;
  }
  glViewport(0, 0, W, H);
  // the glyph texture, alpha only as Kodi's (XB_FMT_A8), and another one, transparent
  {
    std::vector<unsigned char> a(16, 128);
    glGenTextures(1, &g_glyphs);
    glBindTexture(GL_TEXTURE_2D, g_glyphs);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, 4, 4, 0, GL_ALPHA, GL_UNSIGNED_BYTE, a.data());
    // (a glyph of an emoji: yellow, at 128)
    std::vector<unsigned char> picture;
    for (int i = 0; i < 16; ++i)
      picture.insert(picture.end(), {255, 200, 0, 128});
    glGenTextures(1, &g_pictures);
    glBindTexture(GL_TEXTURE_2D, g_pictures);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, picture.data());
    const unsigned char none[4] = {0, 0, 0, 0};
    glGenTextures(1, &g_other);
    glBindTexture(GL_TEXTURE_2D, g_other);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, none);
    const std::string e = Errors();
    if (!e.empty())
      std::printf("note: errors while setting up: %s\n", e.c_str());
  }

  // A. a font that has not cached a glyph, right after a texture
  {
    using M = ShaderMethodGLES;
    const CRenderSystemGLES& r = g_renderSystem;
    check(!r.Reads(M::SM_DEFAULT, "m_colour") && !r.Reads(M::SM_DEFAULT, "m_cord0") &&
              r.Reads(M::SM_FONTS, "m_colour") && r.Reads(M::SM_FONTS, "m_cord0"),
          "A. premise: the default fragment shader reads neither the colour nor the texture coordinates, "
          "the fonts' both");
    Clear();
    OtherDraws();
    CGUIFontTTFGLES font;
    font.LastEnd();
    const std::string e = Errors();
    check(e.empty(), "A. a font without a glyph texture ends right after a texture: no OpenGL error", e);
  }
  // B. a batch whose shader, texture and blending other draws changed after its FirstBegin()
  {
    Clear();
    CGUIFontTTFGLES font;
    font.m_scissorClip = true;
    font.m_nTexture = g_glyphs;
    Batch(font);
    FirstBegin(font);
    OtherDraws();
    font.LastEnd();
    const std::string e = Errors();
    check(e.empty(), "B. a batch after other draws: no OpenGL error", e);
    Pixel("B. a batch after other draws: its text in its colour, through its texture, blended by its factors");
  }
  // C. a batch right after its FirstBegin(), clipped by scissors and by the clip shader
  for (const bool scissor : {true, false})
  {
    Clear();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_other);
    CGUIFontTTFGLES font;
    font.m_scissorClip = scissor;
    font.m_nTexture = g_glyphs;
    Batch(font);
    FirstBegin(font);
    font.LastEnd();
    const std::string how = scissor ? "C. a batch clipped by scissors" : "C. a batch clipped by the clip shader";
    const std::string e = Errors();
    check(e.empty(), how + ": no OpenGL error", e);
    Pixel(how + ": its text");
  }
  // D. an input that the shader's compiler left out
  {
    Clear();
    CGUIFontTTFGLES font;
    font.m_scissorClip = true;
    font.m_nTexture = g_glyphs;
    Batch(font);
    FirstBegin(font);
    g_renderSystem.m_dropColour = true;
    font.LastEnd();
    g_renderSystem.m_dropColour = false;
    const std::string e = Errors();
    check(e.empty(), "D. a batch whose shader has no colour input (-1): no OpenGL error", e);
  }
  // E. a batch of a font whose texture holds emoji: yellow (255 200 0) at 128/255 blended over blue, through white vertices
  for (const bool scissor : {true, false})
  {
    Clear();
    CGUIFontTTFGLES font;
    font.m_scissorClip = scissor;
    font.m_colorTexture = true;
    font.m_nTexture = g_pictures;
    Batch(font, true);
    FirstBegin(font);
    font.LastEnd();
    const std::string how = scissor ? "E. a batch with emoji clipped by scissors" : "E. a batch with emoji clipped by the clip shader";
    const std::string e = Errors();
    check(e.empty(), how + ": no OpenGL error", e);
    Pixel(how + ": in their own colours", {128, 100, 127, 128});
  }
  std::printf("%d failed\n", failures);
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglTerminate(dpy);
  return failures ? 1 : 0;
}
