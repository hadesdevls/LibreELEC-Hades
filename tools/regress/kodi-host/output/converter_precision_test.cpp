// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
//
// Compare Hades' Low-Latency pixel packer with an independent integer reference.
// --pattern emits the first four rows of a 3840x2160 raster, after mapping and composition.
// --capture GPU ADAPTER REVISION FIRMWARE DISPLAY RATE checks a matching decoded capture
// from stdin. Neither mode talks to a connector or changes the policy for an adapter.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
constexpr int WIDTH = 3840;
constexpr int ROWS = 4;
constexpr int PEAK = 4095;
using RGB = std::array<int, 3>;
using Codes = std::array<int, 4>; // Y even, Cb, Y odd, Cr
using Chain = std::array<std::string, 6>;
using Avi = std::array<unsigned int, 17>;
using Vsif = std::array<unsigned int, 31>;

int checks = 0;
int failures = 0;

void Check(bool ok, const char* message)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", message);
  }
}

void Require(bool ok, const char* message)
{
  if (!ok)
    throw std::runtime_error(message);
}

RGB Pattern(int x, int row)
{
  if (row == 0)
  {
    // Each of the 3,505 legal luma codes, including black and white.
    const int gray = ((x % 3505) * PEAK + 1752) / 3504;
    return {gray, gray, gray};
  }
  if (row == 3)
  {
    // Near neutral, with all 16 low nibbles of Cb and Cr.
    const int offset = (x / 2) % 128 - 64;
    return {2048 + offset, 2048, 2048 - offset};
  }
  // A four-level RGB cube, first as bars and then with opposite colors in a pair.
  int k = row == 1 ? x / 60 : (x / 2) % 64;
  if (row == 2 && (x & 1))
    k = 63 - k;
  return {1365 * (k / 16), 1365 * ((k / 4) % 4), 1365 * (k % 4)};
}

Codes Reference(const RGB& left, const RGB& right)
{
  // BT.2020 non-constant luminance. Keep the exact rational until final rounding.
  constexpr int64_t unit = 10000;
  constexpr int64_t red = 2627;
  constexpr int64_t blue = 593;
  const auto weight = [&](const RGB& p)
  { return red * p[0] + (unit - red - blue) * p[1] + blue * p[2]; };
  const auto y = [&](const RGB& p)
  { return 256 + static_cast<int>((3504 * weight(p) + unit * PEAK / 2) / (unit * PEAK)); };
  const auto c = [&](int component, int64_t coefficient)
  {
    const int64_t divisor = 2 * (unit - coefficient) * PEAK;
    const int64_t delta = 3584 * (unit * component - weight(left));
    return static_cast<int>((2048 * divisor + delta + divisor / 2) / divisor);
  };
  return {y(left), c(left[2], blue), y(right), c(left[0], red)};
}

struct Comparison
{
  int changed = 0;
  Codes maximum{};

  void Compare(int x, int row, const Codes& actual)
  {
    const auto expected = Reference(Pattern(x, row), Pattern(x + 1, row));
    for (size_t i = 0; i < actual.size(); ++i)
    {
      const int error = std::abs(actual[i] - expected[i]);
      changed += error != 0;
      maximum[i] = std::max(maximum[i], error);
    }
  }

  bool Exact() const
  {
    std::printf("%d components differ out of %d, maximum Y0/Cb/Y1/Cr differences %d/%d/%d/%d\n",
                changed, 2 * WIDTH * ROWS, maximum[0], maximum[1], maximum[2], maximum[3]);
    return changed == 0;
  }
};

void EmitPattern()
{
  for (int row = 0; row < ROWS; ++row)
    for (int x = 0; x < WIDTH; ++x)
    {
      const auto p = Pattern(x, row);
      std::printf("%d %d %d %d %d\n", row, x, p[0], p[1], p[2]);
    }
}

int Vic(std::string_view rate)
{
  if (rate == "24000/1001" || rate == "24")
    return 93;
  if (rate == "25")
    return 94;
  if (rate == "30000/1001" || rate == "30")
    return 95;
  if (rate == "48000/1001" || rate == "48")
    return 114;
  if (rate == "50")
    return 96;
  if (rate == "60000/1001" || rate == "60")
    return 97;
  return 0;
}

template<size_t N>
bool Packet(std::istream& in, std::array<unsigned int, N>& bytes)
{
  std::string hex;
  if (!(in >> std::setw(2 * N + 1) >> hex) || hex.size() != 2 * N)
    return false;
  for (size_t i = 0; i < N; ++i)
  {
    const char* first = hex.data() + 2 * i;
    const auto parsed = std::from_chars(first, first + 2, bytes[i], 16);
    if (parsed.ec != std::errc{} || parsed.ptr != first + 2)
      return false;
  }
  return (std::accumulate(bytes.begin(), bytes.end(), 0u) & 255u) == 0;
}

// Hades' own Low-Latency signaling (linux-9948, drm_dvbridge_ll_avi and _vsif).
// This is a comparison to a fixed reference, not an attempt to infer a sink's capabilities.
bool Signal(const Avi& a, const Vsif& v, unsigned int vic)
{
  return vic != 0 && a[0] == 0x82 && a[1] == 2 && a[2] == 13 && (a[4] >> 5) == 1 &&
         (a[5] >> 6) == 3 && (a[6] & 0x7c) == 0x60 && a[7] == vic && (a[8] & 0xcf) == 0 &&
         v[0] == 0x81 && v[1] == 1 && v[2] == 27 && v[4] == 0x46 && v[5] == 0xd0 &&
         v[6] == 0 && v[7] == 3 && std::all_of(v.begin() + 8, v.end(), [](auto b) { return b == 0; });
}

bool Identified(std::string value)
{
  const std::string letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
  if (value.empty() || value.size() > 64 || letters.find(value.front()) == std::string::npos ||
      value.find_first_not_of(letters + "_.-") != std::string::npos)
    return false;
  for (char& c : value)
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  return value != "unknown" && value != "none" && value != "na";
}

bool Capture(std::istream& in, const Chain& wanted, bool report = false)
{
  std::string word;
  if (!(in >> std::setw(32) >> word) || word != "HADES-422-1")
    return false;
  if (!std::all_of(wanted.begin(), wanted.end() - 1, Identified))
    return false;
  for (const auto& value : wanted)
    if (value.empty() || value.size() > 64 || !(in >> std::setw(65) >> word) || word != value)
      return false;
  if (!(in >> std::setw(32) >> word) || word != "3840x2160/12/no-hdr-packet")
    return false;
  Avi a{};
  Vsif v{};
  if (!Packet(in, a) || !Packet(in, v) || !Signal(a, v, Vic(wanted.back())))
    return false;
  Comparison result;
  for (int row = 0; row < ROWS; ++row)
    for (int x = 0; x < WIDTH; x += 2)
    {
      int line = 0, pixel = 0;
      if (!(in >> line >> pixel) || line != row || pixel != x)
        return false;
      Codes values{};
      for (int& n : values)
        if (!(in >> n) || n < 0 || n > PEAK)
          return false;
      result.Compare(x, row, values);
    }
  in >> std::ws;
  return in.eof() && !in.bad() && (report ? result.Exact() : result.changed == 0);
}

std::string Source(const char* filename)
{
  std::ifstream file(std::string(KODI_TREE) + "/tools/dvbridge/" + filename);
  Require(file.good(), "could not open a packer shader");
  return std::string(std::istreambuf_iterator<char>(file), {});
}

GLuint Shader(GLenum type, const char* filename)
{
  const auto source = Source(filename);
  const char* text = source.c_str();
  const GLuint shader = glCreateShader(type);
  glShaderSource(shader, 1, &text, nullptr);
  glCompileShader(shader);
  GLint ok = GL_FALSE;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok)
  {
    char message[1024] = {};
    glGetShaderInfoLog(shader, sizeof(message), nullptr, message);
    std::fprintf(stderr, "%s\n", message);
    throw std::runtime_error("packer shader did not compile");
  }
  return shader;
}

using Texel = std::array<uint8_t, 4>;
using Pixels = std::vector<Texel>;

Pixels Render()
{
  const auto getDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
      eglGetProcAddress("eglGetPlatformDisplayEXT"));
  Require(getDisplay != nullptr, "no EGL platform display extension");
  const auto display = getDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
  EGLint major, minor, count;
  EGLConfig config;
  constexpr EGLint attr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE,
                              EGL_PBUFFER_BIT, EGL_NONE};
  constexpr EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  Require(display != EGL_NO_DISPLAY && eglInitialize(display, &major, &minor) &&
              eglBindAPI(EGL_OPENGL_ES_API) && eglChooseConfig(display, attr, &config, 1, &count) &&
              count == 1,
          "no EGL/GLES3 configuration");
  const auto context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
  Require(context != EGL_NO_CONTEXT && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context),
          "could not make GLES context current");
  std::printf("renderer: %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
  const GLuint program = glCreateProgram();
  const GLuint vertex = Shader(GL_VERTEX_SHADER, "pack_gles300.vert");
  const GLuint fragment = Shader(GL_FRAGMENT_SHADER, "pack_gles300.frag");
  glAttachShader(program, vertex);
  glAttachShader(program, fragment);
  glLinkProgram(program);
  GLint linked = GL_FALSE;
  glGetProgramiv(program, GL_LINK_STATUS, &linked);
  Require(linked, "could not link packer");
  glUseProgram(program);
  std::vector<std::array<float, 4>> source;
  for (int row = 0; row < ROWS; ++row)
    for (int x = 0; x < WIDTH; ++x)
    {
      const auto rgb = Pattern(x, row);
      source.push_back({rgb[0] / 4095.0f, rgb[1] / 4095.0f, rgb[2] / 4095.0f, 1.0f});
    }
  GLuint textures[2], fbo;
  glGenTextures(2, textures);
  glBindTexture(GL_TEXTURE_2D, textures[1]);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, WIDTH, ROWS);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
  Require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "incomplete framebuffer");
  glBindTexture(GL_TEXTURE_2D, textures[0]);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, WIDTH, ROWS, 0, GL_RGBA, GL_FLOAT, source.data());
  // A newly linked program has zeroed uniforms. No packets, lift, extra brightness or GUI.
  glUniform1i(glGetUniformLocation(program, "pq_input"), 0);
  glDisable(GL_DITHER);
  glViewport(0, 0, WIDTH, ROWS);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  Pixels output(WIDTH * ROWS);
  glReadPixels(0, 0, WIDTH, ROWS, GL_RGBA, GL_UNSIGNED_BYTE, output.data());
  Require(glGetError() == GL_NO_ERROR, "GLES packer or readback failed");
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(2, textures);
  glDeleteProgram(program);
  glDeleteShader(vertex);
  glDeleteShader(fragment);
  Require(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) &&
              eglDestroyContext(display, context) && eglTerminate(display),
          "could not release EGL");
  return output;
}

Codes Samples(const Texel& a, const Texel& b)
{
  return {16 * a[1] + (a[2] & 15), 16 * a[0] + a[2] / 16,
          16 * b[1] + (b[2] & 15), 16 * b[0] + b[2] / 16};
}

template<size_t N>
std::string SyntheticPacket(std::array<unsigned int, N> bytes)
{
  bytes[3] = (0u - std::accumulate(bytes.begin(), bytes.end(), 0u)) & 255;
  std::ostringstream hex;
  for (const auto b : bytes)
    hex << std::hex << std::setfill('0') << std::setw(2) << b;
  return hex.str();
}

void Test()
{
  Check(Reference({0, 0, 0}, {PEAK, PEAK, PEAK}) == Codes{256, 2048, 3760, 2048},
        "limited black and white");
  Check(Reference({PEAK, 0, 0}, {0, PEAK, 0}) == Codes{1177, 1548, 2632, 3840},
        "red chroma and independent green luma");
  Check(Reference({0, 0, PEAK}, {PEAK, 0, 0}) == Codes{464, 3840, 1177, 1904},
        "blue chroma and independent red luma");
  const auto output = Render();
  Comparison result;
  std::array<unsigned int, 4> lowBits{};
  std::ostringstream frame;
  for (int row = 0; row < ROWS; ++row)
    for (int x = 0; x < WIDTH; x += 2)
    {
      const size_t i = row * WIDTH + x;
      const auto actual = Samples(output[i], output[i + 1]);
      result.Compare(x, row, actual);
      frame << row << ' ' << x;
      for (size_t c = 0; c < actual.size(); ++c)
      {
        lowBits[c] |= 1u << (actual[c] & 15);
        frame << ' ' << actual[c];
      }
      frame << '\n';
    }
  Check(result.Exact(), "BT.2020, limited range, even chroma and 12-bit packing");
  for (const auto mask : lowBits)
    Check(mask == 0xffffu, "all low nibbles exercised");

  const Chain chain{"gpu", "adapter", "r1", "v1", "sink", "24000/1001"};
  const std::string header = "HADES-422-1 gpu adapter r1 v1 sink 24000/1001 3840x2160/12/no-hdr-packet\n";
  const Avi avi{0x82, 2, 13, 0, 0x20, 0xe8, 0x60, 93};
  const Vsif ll{0x81, 1, 27, 0, 0x46, 0xd0, 0, 3};
  const auto packets = SyntheticPacket(avi) + '\n' + SyntheticPacket(ll) + '\n';
  const auto accepts = [&](const std::string& text)
  {
    std::istringstream stream(text);
    return Capture(stream, chain);
  };
  const auto good = header + packets + frame.str();
  Check(accepts(good), "software capture with matching synthetic InfoFrames");
  auto other = chain;
  for (auto& id : other)
  {
    const auto saved = id;
    id += "-changed";
    std::istringstream input(good);
    Check(!Capture(input, other), "a change of chain or timing does not match");
    id = saved;
  }
  for (const auto& [index, change] :
       std::array<std::pair<int, int>, 5>{{{4, 0x20}, {5, 0x40}, {6, 0x10}, {7, 1}, {8, 0x40}}})
  {
    auto altered = avi;
    altered[index] ^= change;
    Check(!accepts(header + SyntheticPacket(altered) + '\n' + SyntheticPacket(ll) + '\n' + frame.str()),
          "reject other AVI fields even with a valid checksum");
  }
  auto standard = ll;
  standard[7] = 2;
  Check(!accepts(header + SyntheticPacket(avi) + '\n' + SyntheticPacket(standard) + '\n' + frame.str()),
        "a Standard VSIF cannot qualify Low-Latency");
  Check(!accepts(good + "0") && !accepts(good.substr(0, good.size() - 80)),
        "reject extra or missing samples");
  auto bad = good;
  bad[header.size() + 6] = 'b';
  Check(!accepts(bad), "reject a bad checksum");
  bad = good;
  bad.replace(header.size() + packets.size(), 7, "0 0 257");
  Check(!accepts(bad), "one code at black matters");
  bad = good;
  bad.replace(header.size() + packets.size(), 3, "0 2");
  Check(!accepts(bad), "out-of-order pairs must be rejected");
  bad = good;
  bad.replace(bad.find("/12/"), 4, "/10/");
  Check(!accepts(bad), "a 10-bit capture does not certify 12-bit precision");
  bad = good;
  bad.replace(bad.find("no-hdr-packet"), 13, "hdr-packet");
  Check(!accepts(bad), "a second HDR signal is not part of the reference");
  bad = good;
  bad.replace(bad.find("r1"), 2, "unknown");
  other[2] = "unknown";
  std::istringstream incomplete(bad);
  Check(!Capture(incomplete, other), "an unknown adapter revision cannot identify a chain");
}

} // namespace

int main(int argc, char** argv)
{
  try
  {
    if (argc == 2 && std::string_view(argv[1]) == "--pattern")
    {
      EmitPattern();
      return std::ferror(stdout) ? 1 : 0;
    }
    if (argc == 8 && std::string_view(argv[1]) == "--capture")
    {
      const Chain expected{argv[2], argv[3], argv[4], argv[5], argv[6], argv[7]};
      const bool match = Capture(std::cin, expected, true);
      std::puts(match ? "CAPTURE MATCHES THIS PATTERN ONLY" : "CAPTURE INCOMPLETE OR DIFFERENT");
      return match ? 0 : 1;
    }
    Require(argc == 1, "expected --pattern or --capture GPU ADAPTER REVISION FIRMWARE DISPLAY RATE");
    Test();
    std::printf("%d checks, %d failed\n", checks, failures);
    std::puts(failures ? "CONVERTER-PRECISION FAILED" : "CONVERTER-PRECISION PASSED");
    return failures ? 1 : 0;
  }
  catch (const std::exception& e)
  {
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    return 1;
  }
}
