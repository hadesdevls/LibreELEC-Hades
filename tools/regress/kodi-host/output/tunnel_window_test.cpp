// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// tunnel_window_test.cpp (3.1.1): the HDR10 that Hades makes, over the tunnel at 12 bits (HDR10TunnelWindow.h), and
// what reaches the display of it on a link of 8 bits.
//
// Gradients in PQ, made in floating point as the bridge makes a converted picture, go the four ways that they have on
// an Intel link that carries RGB at 8 bits, each with the code of the tree (dvbridge_gl_pack.c):
//   cut       copied into the window of 10 bits, whose 2 lower bits the pipe drops: 3.1 and before, for what the
//             bridge converts or adapts
//   dithered  ... copied into the codes of 8 bits with its dither (dvbridge_gl_copier_levels(), LinkDither.h)
//   ten       ... on a link of 10 bits, the ordinary output where there is no limit
//   window    copied into the window of 16 bits and packed as YCbCr 4:2:2 at 12 bits (dvbridge_gl_pack_no_metadata())
// and each is decoded as the display decodes it. What is measured, in codes of 10 bits: the error of a pixel, and the
// bands: how far the mean of 32 x 32 pixels is from the picture's, after the offset of the whole gradient, which is what
// is left to see of a step once the eye blurs it.
// The menus in HDR10 on such a link are measured too, as the GUI composite of the tree draws them (u_link).
// Then the rule: what the window takes, its works, and the name that a slow one is kept under.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

extern "C"
{
#include "dvbridge_gl_pack.h"
}

#include "windowing/gbm/HDR10TunnelWindow.h"
#include "windowing/gbm/LinkDither.h"
#include "windowing/gbm/MeasuredLatency.h"

#ifndef GL_RGBA16_EXT
#define GL_RGBA16_EXT 0x805B
#endif

namespace
{
constexpr int W = 3840;
constexpr int H = 2160;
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
  EGLConfig cfg;
  EGLint n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_ES_API) ||
      !eglChooseConfig(dpy, config, &cfg, 1, &n) || n < 1)
    return false;
  const EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, three);
  return ctx != EGL_NO_CONTEXT && eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
}

struct Target
{
  GLuint texture = 0, framebuffer = 0;
  explicit Target(GLenum format)
  {
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, format, W, H);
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
  Target(const Target&) = delete;
  Target& operator=(const Target&) = delete;
};

using Rgb = std::array<double, 3>;

// Four gradients of a quarter of the height each, in PQ: the shadows of a dark scene, a sky, a skin going into a shadow,
// and a white that burns out
constexpr int GRADIENTS = 4;
constexpr const char* NAMES[GRADIENTS] = {"shadows", "sky", "skin", "white"};
constexpr double FROM[GRADIENTS][3] = {{0.06, 0.06, 0.06}, {0.44, 0.48, 0.53}, {0.38, 0.33, 0.30}, {0.58, 0.58, 0.58}};
constexpr double TO[GRADIENTS][3] = {{0.11, 0.11, 0.11}, {0.48, 0.51, 0.55}, {0.47, 0.42, 0.38}, {0.63, 0.63, 0.63}};

Rgb Picture(int x, int y)
{
  const int g = y * GRADIENTS / H;
  const double t = (x + 0.25 * (y % (H / GRADIENTS))) / (W + 0.25 * H / GRADIENTS);
  return {FROM[g][0] + (TO[g][0] - FROM[g][0]) * t, FROM[g][1] + (TO[g][1] - FROM[g][1]) * t,
          FROM[g][2] + (TO[g][2] - FROM[g][2]) * t};
}

struct Measured
{
  double mean = 0, most = 0, bands = 0;
};

using Decoded = std::vector<std::array<float, 3>>;

std::array<Measured, GRADIENTS> Measure(const char* way, const Decoded& out)
{
  std::array<Measured, GRADIENTS> all;
  constexpr int SIDE = 32;
  for (int g = 0; g < GRADIENTS; ++g)
  {
    Measured& m = all[g];
    const int y0 = g * H / GRADIENTS, y1 = (g + 1) * H / GRADIENTS;
    std::vector<std::array<double, 3>> blocks;
    size_t n = 0;
    for (int by = y0; by + SIDE <= y1; by += SIDE)
      for (int bx = 0; bx + SIDE <= W; bx += SIDE)
      {
        std::array<double, 3> block{};
        for (int y = by; y < by + SIDE; ++y)
          for (int x = bx; x < bx + SIDE; ++x)
          {
            const Rgb want = Picture(x, y);
            for (int c = 0; c < 3; ++c)
            {
              const double e = (out[static_cast<size_t>(y) * W + x][c] - want[c]) * 1023.0;
              block[c] += e / (SIDE * SIDE);
              m.mean += std::fabs(e);
              m.most = std::max(m.most, std::fabs(e));
              ++n;
            }
          }
        blocks.push_back(block);
      }
    m.mean /= static_cast<double>(n);
    for (int c = 0; c < 3; ++c)
    {
      double offset = 0;
      for (const auto& b : blocks)
        offset += b[c] / static_cast<double>(blocks.size());
      for (const auto& b : blocks)
        m.bands = std::max(m.bands, std::fabs(b[c] - offset));
    }
    std::printf("%-8s %-7s error of a pixel %.3f mean %.3f most | bands %.3f (codes of 10 bits)\n", way, NAMES[g],
                m.mean, m.most, m.bands);
  }
  return all;
}

void Draw(Target& picture)
{
  std::vector<float> texels(static_cast<size_t>(W) * H * 4);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
    {
      const Rgb p = Picture(x, y);
      float* const t = &texels[(static_cast<size_t>(y) * W + x) * 4];
      for (int c = 0; c < 3; ++c)
        t[c] = static_cast<float>(p[c]);
      t[3] = 1.0f;
    }
  glBindTexture(GL_TEXTURE_2D, picture.texture);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, texels.data());
}

//! What the display gets of a window of 10 bits on a link of bits
Decoded OfWindow10(const Target& window, int bits)
{
  std::vector<uint32_t> codes(static_cast<size_t>(W) * H);
  glBindFramebuffer(GL_FRAMEBUFFER, window.framebuffer);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, codes.data());
  Decoded out(codes.size());
  const unsigned int dropped = 10 - bits;
  const float top = static_cast<float>((1 << bits) - 1);
  for (size_t i = 0; i < codes.size(); ++i)
    for (int c = 0; c < 3; ++c)
      out[i][c] = static_cast<float>(((codes[i] >> (10 * c)) & 1023) >> dropped) / top;
  return out;
}

//! ... and of the transport, which it takes for YCbCr 4:2:2 at 12 bits in limited range (BT.2020, the chroma at the
//! even pixels and between them for the others)
Decoded OfTransport(const Target& transport)
{
  std::vector<std::array<uint8_t, 4>> texels(static_cast<size_t>(W) * H);
  glBindFramebuffer(GL_FRAMEBUFFER, transport.framebuffer);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
  Decoded out(texels.size());
  constexpr double KR = 0.2627, KB = 0.0593, KG = 1.0 - KR - KB;
  for (int y = 0; y < H; ++y)
  {
    const auto at = [&](int x) -> const std::array<uint8_t, 4>& { return texels[static_cast<size_t>(y) * W + x]; };
    const auto chroma = [&](int x) {
      const auto& p = at(x);
      return (16 * p[0] + p[2] / 16 - 2048) / 3584.0;
    };
    for (int x = 0; x < W; ++x)
    {
      const auto& p = at(x);
      const double luma = (16 * p[1] + (p[2] & 15) - 256) / 3504.0;
      const int even = x & ~1, next = std::min(even + 2, W - 2);
      const double f = (x & 1) * 0.5;
      const double cb = chroma(even) * (1 - f) + chroma(next) * f;
      const double cr = chroma(even + 1) * (1 - f) + chroma(next + 1) * f;
      const double r = luma + 2 * (1 - KR) * cr, b = luma + 2 * (1 - KB) * cb;
      auto& o = out[static_cast<size_t>(y) * W + x];
      o = {static_cast<float>(r), static_cast<float>((luma - KR * r - KB * b) / KG), static_cast<float>(b)};
    }
  }
  return out;
}

std::string Shader(const char* name, const char* folder = "/tools/dvbridge/")
{
  std::ifstream file(std::string(KODI_TREE) + folder + name);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

void TestPictures()
{
  Target picture(GL_RGBA32F);
  Draw(picture);
  dvbridge_gl_copier* const copier = dvbridge_gl_copier_create();
  dvbridge_gl_packer* const packer = dvbridge_gl_packer_create(Shader("pack_gles300.vert").c_str(),
                                                               Shader("pack_gles300.frag").c_str());
  Check(copier && packer, "the copy and the packer of the bridge");
  if (!copier || !packer)
    return;
  const auto copied = [&](Target& to, float levels) {
    dvbridge_gl_copier_levels(copier, levels);
    return dvbridge_gl_copy(copier, picture.texture, to.framebuffer, W, H, 0, 0, W, H, false, false);
  };
  std::array<Measured, GRADIENTS> cut, dithered, ten, window;
  {
    Target to(GL_RGB10_A2);
    Check(copied(to, 0.0f), "copied into the window of 10 bits");
    ten = Measure("ten", OfWindow10(to, 10));
    cut = Measure("cut", OfWindow10(to, 8));
    Check(copied(to, KODI::WINDOWING::GBM::LINK_DITHER::Quant()), "... into the codes of 8 bits");
    const Decoded as10 = OfWindow10(to, 10);
    bool fours = true;
    for (const auto& p : as10)
      for (const float v : p)
        fours = fours && std::lround(v * 1023) % 4 == 0;
    Check(fours, "the 2 lower bits that the pipe drops are 0");
    dithered = Measure("dithered", OfWindow10(to, 8));
  }
  {
    Target into(GL_RGBA16_EXT);
    Target transport(GL_RGBA8);
    Check(dvbridge_gl_copy_levels(into.framebuffer) == 0, "the bridge copies its values as they are into the window of 16 bits");
    Check(copied(into, 0.0f), "... and does");
    Check(dvbridge_gl_pack_no_metadata(packer, into.texture, transport.framebuffer, W, H, false), "the window packed");
    window = Measure("window", OfTransport(transport));
  }
  for (int g = 0; g < GRADIENTS; ++g)
  {
    const std::string name = NAMES[g];
    Check(window[g].most < 0.6, name + ": every pixel of the window within 0.6 of a code of 10 bits");
    Check(window[g].mean < ten[g].mean, name + ": ... nearer than a link of 10 bits");
    // (half a step of the chroma of 12 bits in blue: 2 x (1 - 0.0593) / 3584 x 1023 / 2 = 0.27 of a code)
    Check(window[g].bands < 0.28, name + ": ... and no step left but the chroma's, of 12 bits");
    Check(cut[g].bands > 1.0, name + ": 8 bits cut off show bands");
    Check(dithered[g].bands < 0.1 * cut[g].bands, name + ": the dither takes them away");
    Check(dithered[g].mean > 10 * window[g].mean, name + ": ... and leaves its noise, that the window has not");
  }
  dvbridge_gl_copier_destroy(copier);
  dvbridge_gl_packer_destroy(packer);
  Check(glGetError() == GL_NO_ERROR, "no GL error is left");
}

GLuint Program(const char* vertex, const char* fragment)
{
  const GLuint program = glCreateProgram();
  for (const auto& [type, name] : {std::pair{GL_VERTEX_SHADER, vertex}, std::pair{GL_FRAGMENT_SHADER, fragment}})
  {
    std::string source = Shader(name, "/system/shaders/GLES/2.0/");
    // (Kodi puts its defines under the line of the version, and the comment above it away)
    source.erase(0, source.find("#version"));
    const char* const text = source.c_str();
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    glAttachShader(program, shader);
  }
  glLinkProgram(program);
  GLint ok = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  Check(ok, "the shader of the GUI composite");
  return program;
}

// The menus in HDR10: a dark background that goes from one grey to another, opaque, a strip of it half covered, and
// black, over the black window
void TestMenus()
{
  Target gui(GL_RGBA32F);
  std::vector<float> texels(static_cast<size_t>(W) * H * 4);
  const auto alpha = [](int y) { return y >= 1400 && y < 1700 ? 0.5f : 1.0f; };
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
    {
      const float v = y >= 1700 ? 0.0f : 0.10f + 0.06f * (static_cast<float>(x) + 0.5f * static_cast<float>(y)) / W;
      float* const t = &texels[(static_cast<size_t>(y) * W + x) * 4];
      for (int c = 0; c < 3; ++c)
        t[c] = v * alpha(y);
      t[3] = alpha(y);
    }
  glBindTexture(GL_TEXTURE_2D, gui.texture);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, texels.data());
  const GLuint program = Program("gles_gui_composite.vert", "gles_gui_composite.frag");
  const auto draw = [&](const Target& to, float link) {
    glBindFramebuffer(GL_FRAMEBUFFER, to.framebuffer);
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program);
    const auto at = [&](const char* name) { return glGetUniformLocation(program, name); };
    const GLfloat proj[16] = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, -1, -1, 0, 1};
    glUniformMatrix4fv(at("u_proj"), 1, GL_FALSE, proj);
    glUniform1i(at("u_samp"), 0);
    glUniform1i(at("u_lutDegamma"), 1);
    glUniform1i(at("u_lutTF"), 2);
    glUniform1f(at("u_pqPeak"), 0.0203f);
    glUniform1f(at("u_guiGamma"), 2.4f);
    Check(at("u_link") >= 0, "the composite takes the codes of the link");
    glUniform3f(at("u_link"), link, W, H);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, gui.texture);
    const GLfloat corners[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
    for (const char* name : {"a_pos", "a_tex"})
    {
      const GLint place = glGetAttribLocation(program, name);
      glVertexAttribPointer(place, 2, GL_FLOAT, GL_FALSE, 0, corners);
      glEnableVertexAttribArray(place);
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisable(GL_BLEND);
    glUseProgram(0);
  };
  // (what it is before it goes into any window)
  Target exact(GL_RGBA32F);
  draw(exact, 0.0f);
  std::vector<float> want(texels.size());
  glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, want.data());
  Target to(GL_RGB10_A2);
  // (the code c of 8 bits stands for 4c of 1023 in the window and for c of 255 at the display: 0.3 % of gain that any
  // picture has on such a link, which is no band)
  constexpr double GAIN = 1023.0 / 4.0 / 255.0;
  const auto bands = [&](const char* way) {
    const Decoded out = OfWindow10(to, 8);
    double offset = 0, most = 0;
    std::vector<double> blocks;
    for (int by = 0; by + 32 <= 1400; by += 32)
      for (int bx = 0; bx + 32 <= W; bx += 32)
      {
        double e = 0;
        for (int y = by; y < by + 32; ++y)
          for (int x = bx; x < bx + 32; ++x)
          {
            const size_t i = static_cast<size_t>(y) * W + x;
            e += (out[i][1] - GAIN * want[4 * i + 1]) * 1023.0 / 1024.0;
          }
        blocks.push_back(e);
        offset += e;
      }
    offset /= static_cast<double>(blocks.size());
    for (const double b : blocks)
      most = std::max(most, std::fabs(b - offset));
    std::printf("%-8s menus   bands %.3f (codes of 10 bits), offset %.3f\n", way, most, offset);
    return std::pair{most, std::fabs(offset)};
  };
  draw(to, 0.0f);
  const auto cut = bands("cut");
  const Decoded before = OfWindow10(to, 10);
  draw(to, KODI::WINDOWING::GBM::LINK_DITHER::Quant());
  const auto dithered = bands("dithered");
  const Decoded after = OfWindow10(to, 10);
  Check(cut.first > 1.0, "the menus in HDR10 cut to 8 bits show bands");
  Check(dithered.first < 0.15 * cut.first, "... and dithered, none");
  Check(dithered.second < 0.1 && cut.second > 1.0, "... at the brightness that they have");
  bool fours = true, same = true, black = true;
  for (size_t i = 0; i < after.size(); ++i)
  {
    const int y = static_cast<int>(i / W);
    fours = fours && (y >= 1400 || std::lround(after[i][1] * 1023) % 4 == 0);
    same = same && (y < 1400 || y >= 1700 || after[i] == before[i]);
    black = black && (y < 1700 || after[i][1] == 0.0f);
  }
  Check(fours, "the 2 lower bits of the menus that the pipe drops are 0");
  Check(same, "what is half covered stays as it was");
  Check(black, "black stays black");
  glDeleteProgram(program);
  Check(glGetError() == GL_NO_ERROR, "no GL error is left by the menus");
}

void TestRule()
{
  using namespace KODI::WINDOWING::GBM::HDR10_TUNNEL;
  using namespace KODI::WINDOWING::GBM;
  WindowFacts f;
  f.gles3 = f.norm16 = true;
  f.width = f.modeWidth = 3840;
  f.height = f.modeHeight = 2160;
  Check(WindowFits(f), "a window of 3840x2160 in a mode of that size");
  const auto without = [&](const char* what, auto&& change) {
    WindowFacts g = f;
    change(g);
    Check(!WindowFits(g), std::string("no window: ") + what);
  };
  without("it could not be made", [](auto& g) { g.off = true; });
  without("no OpenGL ES 3", [](auto& g) { g.gles3 = false; });
  without("no pictures of 16 bits", [](auto& g) { g.norm16 = false; });
  without("buffers of Kodi's own", [](auto& g) { g.ownBuffers = true; });
  without("a window of 1080 lines", [](auto& g) { g.width = 1920, g.height = 1080; });
  without("a mode of 1080 lines", [](auto& g) { g.modeWidth = 1920, g.modeHeight = 1080; });
  without("4096x2160", [](auto& g) { g.width = g.modeWidth = 4096; });
  without("no mode", [](auto& g) { g.modeWidth = g.modeHeight = 0; });
  Check(WindowTakes(true, false, true, false) && WindowTakes(false, true, true, false), "PQ and HLG in BT.2020");
  Check(!WindowTakes(false, false, true, false), "not SDR");
  Check(!WindowTakes(true, false, false, false), "not other primaries: the display is told BT.2020");
  Check(!WindowTakes(true, false, true, true), "not a 3D video");

  std::set<unsigned int> codes;
  std::set<std::string> names;
  const std::string mode = CLatencyMemory::Name(0x0123456789abcdefull, 3840, 2160, 23976, false,
                                                CMeasuredLatency::Way::ORDINARY);
  for (int i = 0; i < 16; ++i)
  {
    const Work w{static_cast<Drawn>(i / 4), (i & 2) != 0, (i & 1) != 0};
    codes.insert(w.Code());
    const std::string name = SlowName(mode, w);
    names.insert(name);
    int value = 0;
    std::string kept = CLatencyMemory::Put("", mode, 2);
    kept = CLatencyMemory::Put(kept, name, 1);
    Check(CLatencyMemory::Get(kept, name, value) && value == 1 && CLatencyMemory::Get(kept, mode, value) && value == 2,
          "a slow window is kept beside what the mode needs, and read again");
  }
  Check(codes.size() == 16 && !codes.count(0) && names.size() == 16 && !names.count(mode),
        "each work has its own name, and none is the mode's");
  Check(SlowName("", {}).empty() && SlowName("0123456789abcdef", {}).empty() && SlowName("x" + mode, {}).empty(),
        "a name that is not one gives none");
  Check(IsLarge(3840, 1600) && IsLarge(1920, 1440) && !IsLarge(1920, 1088) && !IsLarge(1440, 1080),
        "larger than 1080 lines or not");
}
} // namespace

int main()
{
  TestRule();
  if (!Context())
  {
    std::printf("FAIL: no OpenGL ES 3 context\nTUNNEL-WINDOW-TEST FAILED\n");
    return 1;
  }
  std::printf("GL_RENDERER %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
  TestPictures();
  TestMenus();
  std::printf("%d checks, %d failed\n", g_checks, g_failures);
  std::printf("TUNNEL-WINDOW-TEST %s\n", g_failures ? "FAILED" : "PASSED");
  return g_failures ? 1 : 0;
}
