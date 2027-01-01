// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// second_gl_test.cpp: the picture of the first screen drawn for the second one (xbmc/windowing/gbm/SecondScreenGL.cpp,
// with what it reads of xbmc/cores/VideoPlayer/VideoRenderers/HadesScopesGL.cpp) on Mesa's software GPU: the same
// picture to the bit where nothing has to change; smaller, held to the mean of what each pixel covers; larger, with no
// ring; its first row the top, black around it; the narrow range opened; PQ to PQ to the code, HLG to PQ and both to
// SDR held to the formulas of BT.2100, BT.2390 and BT.2087 on the processor; the brightest of a scene followed; the
// signal of native Dolby Vision, in its codes and in its planes, held to RgbCodesOfSent(); what was swapped away after
// Keep() is still drawn; the menus over the film, by how much of it they cover; and all that GL had bound is as it was. Prints a line per failed check and PASSED or
// FAILED (n) last.
#include "windowing/gbm/SecondScreenGL.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#ifndef GL_R16_EXT
#define GL_R16_EXT 0x822A
#endif

using namespace KODI::WINDOWING::GBM::SECOND_SCREEN;
using HADES_SCOPES::OutputSource;
using HADES_SCOPES::SentFormat;
using Rgb = std::array<double, 3>;
using Picture = std::function<Rgb(int x, int y)>; // 0 to 1, y from the top

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

struct Canvas
{
  GLuint texture = 0, framebuffer = 0;
  int w = 0, h = 0;
  GLenum format = 0;
  Canvas(GLenum f, int width, int height) : w(width), h(height), format(f)
  {
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, f, w, h);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  }
  ~Canvas()
  {
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &texture);
  }
  Canvas(const Canvas&) = delete;
  Canvas& operator=(const Canvas&) = delete;
  int Codes() const { return format == GL_RGBA8 ? 255 : 1023; }
  //! \param top its first row is the top
  void Fill(const Picture& picture, bool top)
  {
    glBindTexture(GL_TEXTURE_2D, texture);
    const auto code = [&](double v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0, 1.0) * Codes())); };
    std::vector<uint32_t> data(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
      {
        const Rgb c = picture(x, top ? y : h - 1 - y);
        data[static_cast<size_t>(y) * w + x] = format == GL_RGBA8
                                                   ? code(c[0]) | code(c[1]) << 8 | code(c[2]) << 16 | 0xff000000u
                                                   : code(c[0]) | code(c[1]) << 10 | code(c[2]) << 20 | 0xc0000000u;
      }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA,
                    format == GL_RGBA8 ? GL_UNSIGNED_BYTE : GL_UNSIGNED_INT_2_10_10_10_REV, data.data());
  }
  //! its codes; the first row is the top (as the display reads it)
  std::vector<std::array<int, 3>> Read() const
  {
    std::vector<uint32_t> data(static_cast<size_t>(w) * h);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glReadPixels(0, 0, w, h, GL_RGBA, format == GL_RGBA8 ? GL_UNSIGNED_BYTE : GL_UNSIGNED_INT_2_10_10_10_REV, data.data());
    std::vector<std::array<int, 3>> codes(data.size());
    for (size_t i = 0; i < data.size(); ++i)
      codes[i] = format == GL_RGBA8
                     ? std::array<int, 3>{int(data[i] & 255), int(data[i] >> 8 & 255), int(data[i] >> 16 & 255)}
                     : std::array<int, 3>{int(data[i] & 1023), int(data[i] >> 10 & 1023), int(data[i] >> 20 & 1023)};
    return codes;
  }
};

static OutputSource Window(const Canvas& from, int x0, int y0, int x1, int y1)
{
  OutputSource s;
  s.framebuffer = from.framebuffer;
  s.x0 = x0;
  s.x1 = x1;
  // a window's rows, from its bottom
  s.y0 = from.h - y1;
  s.y1 = from.h - y0;
  s.height = from.h;
  return s;
}

//! The greatest difference in codes with what is wanted, in a box
static double Off(const Canvas& got, const Box& box, const Picture& want)
{
  const auto codes = got.Read();
  double most = 0.0;
  for (int y = box.y0; y < box.y1; ++y)
    for (int x = box.x0; x < box.x1; ++x)
    {
      const Rgb c = want(x - box.x0, y - box.y0);
      for (int i = 0; i < 3; ++i)
        most = std::max(most, std::abs(codes[static_cast<size_t>(y) * got.w + x][i] - std::clamp(c[i], 0.0, 1.0) * got.Codes()));
    }
  return most;
}

static void holds(double off, double most, const std::string& what)
{
  char say[260];
  std::snprintf(say, sizeof(say), "%s: %.2f codes away, at most %.2f", what.c_str(), off, most);
  expect(off <= most, say);
}

static bool Shown(CSecondPicture& p, const OutputSource& from, const Coding& coding, const Canvas& to, const Box& box, const Target& target)
{
  std::string why;
  const bool ok = p.Keep(from, coding, box.Width(), box.Height(), why) && p.Draw(to.framebuffer, to.w, to.h, box, target, why);
  expect(ok, "drawn: " + why);
  return ok;
}

// a picture with something in each pixel: slopes, a grid of lines of one pixel and letters of none
static Rgb Busy(int x, int y)
{
  if (x % 16 == 0 || y % 9 == 0)
    return {1.0, 1.0, 1.0};
  return {(x * 7 % 256) / 255.0, (y * 11 % 256) / 255.0, ((x * 3 + y * 5) % 256) / 255.0};
}

static Rgb Slopes(int x, int y, int w, int h)
{
  return {double(x) / (w - 1), double(y) / (h - 1), double(x + y) / (w + h - 2)};
}

static void Sdr(CSecondPicture& p)
{
  // (of ten bits: with no noise)
  Target sdr;
  sdr.bits = 10;
  Canvas window(GL_RGBA8, 640, 360);
  window.Fill(Busy, false);
  const Box all{0, 0, 640, 360};
  {
    Canvas out(GL_RGBA8, 640, 360);
    if (Shown(p, Window(window, 0, 0, 640, 360), {}, out, all, sdr))
      holds(Off(out, all, Busy), 0.0, "the same size: to the bit, the first row the top");
  }
  {
    // (a frame whose first row is the top, as native Dolby Vision's capture)
    Canvas capture(GL_RGBA8, 640, 360), out(GL_RGBA8, 640, 360);
    capture.Fill(Busy, true);
    OutputSource s = Window(capture, 0, 0, 640, 360);
    s.topFirst = true;
    if (Shown(p, s, {}, out, all, sdr))
      holds(Off(out, all, Busy), 0.0, "from a frame with its top first");
  }
  const auto mean = [](const Picture& picture, double from, double to, double fy, double ty, int w, int h)
  {
    Rgb sum{};
    for (int y = int(fy); y < h && y < ty; ++y)
      for (int x = int(from); x < w && x < to; ++x)
      {
        const double part = (std::min(to, x + 1.0) - std::max(from, double(x))) * (std::min(ty, y + 1.0) - std::max(fy, double(y)));
        if (part <= 0.0)
          continue;
        const Rgb c = picture(x, y);
        for (int i = 0; i < 3; ++i)
          sum[i] += c[i] * part;
      }
    for (double& v : sum)
      v /= (to - from) * (ty - fy);
    return sum;
  };
  for (const auto& [w, h] : {std::pair{320, 180}, {427, 240}, {200, 112}, {160, 90}, {639, 359}})
  {
    Canvas out(GL_RGB10_A2, w, h);
    const Box box{0, 0, w, h};
    const double sx = 640.0 / w, sy = 360.0 / h;
    if (Shown(p, Window(window, 0, 0, 640, 360), {}, out, box, sdr))
      // (a code for the copy in ten bits and half of one for the last rounding; the half of the software GPU is of eight
      // bits: 4 codes of ten more; that of a card is not)
      holds(Off(out, box, [&](int x, int y) { return mean(Busy, x * sx, (x + 1) * sx, y * sy, (y + 1) * sy, 640, 360); }),
            640 % (2 * w) ? 1.5 : 5.0,
            "smaller, " + std::to_string(w) + " x " + std::to_string(h) + ": each pixel the mean of what it covers");
  }
  {
    // larger: flat stays flat, and nothing brighter or darker than what is around it
    const Picture steps = [](int x, int) { return x < 40 ? Rgb{0.2, 0.8, 0.2} : Rgb{0.8, 0.2, 0.6}; };
    Canvas small(GL_RGBA8, 80, 45), out(GL_RGBA8, 200, 112);
    small.Fill(steps, false);
    const Box box{0, 0, 200, 112};
    if (Shown(p, Window(small, 0, 0, 80, 45), {}, out, box, sdr))
    {
      const auto codes = out.Read();
      bool within = true, flat = true;
      int changes = 0;
      for (size_t i = 0; i < codes.size(); ++i)
      {
        const int x = int(i % 200);
        for (int k = 0; k < 3; ++k)
        {
          const int a = int(std::lround(steps(0, 0)[k] * 255)), b = int(std::lround(steps(79, 0)[k] * 255));
          within = within && codes[i][k] >= std::min(a, b) - 1 && codes[i][k] <= std::max(a, b) + 1;
          flat = flat && (x >= 97 || std::abs(codes[i][k] - a) <= 1) && (x < 103 || std::abs(codes[i][k] - b) <= 1);
        }
        changes += i < 200 && x > 0 && std::abs(codes[i][0] - codes[i - 1][0]) > 1;
      }
      expect(within, "larger: no ring at an edge");
      expect(flat, "larger: flat to the sides of it");
      expect(changes >= 2 && changes <= 6, "larger: an edge as sharp as it was");
    }
    // ... and a slope a slope
    Canvas slope(GL_RGB10_A2, 80, 45), wide(GL_RGB10_A2, 240, 135);
    slope.Fill([](int x, int y) { return Slopes(x, y, 80, 45); }, false);
    const Box all3{0, 0, 240, 135};
    if (Shown(p, Window(slope, 0, 0, 80, 45), {}, wide, all3, sdr))
      holds(Off(wide, all3,
                [](int x, int y)
                {
                  const double px = std::clamp((x + 0.5) / 3 - 0.5, 0.0, 79.0), py = std::clamp((y + 0.5) / 3 - 0.5, 0.0, 44.0);
                  return Rgb{px / 79, py / 44, (px + py) / 123};
                }),
            4.5, "larger: a slope stays one");
  }
  {
    // a part of it, in the middle of a screen of another shape
    Canvas out(GL_RGBA8, 400, 300);
    glBindFramebuffer(GL_FRAMEBUFFER, out.framebuffer);
    glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    const Box box{40, 60, 360, 240};
    if (Shown(p, Window(window, 100, 50, 420, 230), {}, out, box, sdr))
    {
      holds(Off(out, box, [](int x, int y) { return Busy(x + 100, y + 50); }), 0.0, "a part of the frame, where it belongs");
      const auto codes = out.Read();
      bool black = true;
      for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 400; ++x)
          black = black && ((x >= 40 && x < 360 && y >= 60 && y < 240) || codes[size_t(y) * 400 + x] == std::array<int, 3>{0, 0, 0});
      expect(black, "black around it");
    }
  }
  {
    // 16 to 235
    Canvas limited(GL_RGBA8, 256, 4), out(GL_RGBA8, 256, 4);
    limited.Fill([](int x, int) { return Rgb{x / 255.0, x / 255.0, x / 255.0}; }, false);
    Coding c;
    c.limited = true;
    const Box box{0, 0, 256, 4};
    if (Shown(p, Window(limited, 0, 0, 256, 4), c, out, box, sdr))
      holds(Off(out, box, [](int x, int) { const double v = (x - 16) / 219.0; return Rgb{v, v, v}; }), 0.65, "16 to 235 opened to 0 to 255");
    // ... for a display of eight bits, with a noise that has no colour and keeps the light: no steps
    Canvas flat(GL_RGB10_A2, 256, 128), eight(GL_RGBA8, 256, 128);
    flat.Fill([](int, int) { return Rgb{402.0 / 1023, 402.0 / 1023, 402.0 / 1023}; }, false);
    c.limitedBits = 10;
    if (Shown(p, Window(flat, 0, 0, 256, 128), c, eight, {0, 0, 256, 128}, {}))
    {
      const double want = (402.0 - 64) / 876 * 255;
      double sum = 0.0;
      bool grey = true, near = true;
      for (const auto& v : eight.Read())
      {
        sum += v[0];
        grey = grey && v[0] == v[1] && v[1] == v[2];
        near = near && std::abs(v[0] - want) < 1.0;
      }
      char say[120];
      std::snprintf(say, sizeof(say), "eight bits: a grey between two codes is both in its measure, %.3f of %.3f", sum / (256 * 128), want);
      expect(std::abs(sum / (256 * 128) - want) < 0.02, say);
      expect(grey && near, "... with no colour, and of the two codes beside it");
    }
  }
  {
    // what is kept is drawn after the buffer is gone
    Canvas out(GL_RGBA8, 640, 360);
    std::string why;
    expect(p.Keep(Window(window, 0, 0, 640, 360), {}, 640, 360, why) && p.Kept(), "kept " + why);
    glBindFramebuffer(GL_FRAMEBUFFER, window.framebuffer);
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    expect(p.Draw(out.framebuffer, 640, 360, all, sdr, why), "drawn " + why);
    holds(Off(out, all, Busy), 0.0, "what was kept, once its buffer is another picture");
    expect(!p.Kept() && !p.Draw(out.framebuffer, 640, 360, all, sdr, why), "once, and not again without another picture");
    window.Fill(Busy, false);
    p.Keep(Window(window, 0, 0, 640, 360), {}, 640, 360, why);
    p.Forget();
    expect(!p.Draw(out.framebuffer, 640, 360, all, sdr, why), "forgotten: nothing is drawn");
    CSecondPicture::Black(out.framebuffer);
    holds(Off(out, all, [](int, int) { return Rgb{}; }), 0.0, "a black screen");
  }
}

// ---- the formulas, on the processor
static double PqTo(double v)
{
  const double m1 = 2610.0 / 16384, m2 = 2523.0 / 32, c1 = 3424.0 / 4096, c2 = 2413.0 / 128, c3 = 2392.0 / 128;
  const double e = std::pow(std::clamp(v, 0.0, 1.0), 1 / m2);
  return 10000 * std::pow(std::max(e - c1, 0.0) / (c2 - c3 * e), 1 / m1);
}
static double ToPq(double l)
{
  const double m1 = 2610.0 / 16384, m2 = 2523.0 / 32, c1 = 3424.0 / 4096, c2 = 2413.0 / 128, c3 = 2392.0 / 128;
  const double t = std::pow(std::clamp(l / 10000, 0.0, 1.0), m1);
  return std::pow((c1 + c2 * t) / (1 + c3 * t), m2);
}
static Rgb Hlg(const Rgb& v)
{
  Rgb s;
  for (int i = 0; i < 3; ++i)
    s[i] = v[i] <= 0.5 ? v[i] * v[i] / 3 : (std::exp((v[i] - 0.55991073) / 0.17883277) + 0.28466892) / 12;
  const double y = std::pow(std::max(0.2627 * s[0] + 0.6780 * s[1] + 0.0593 * s[2], 1e-6), 0.2);
  return {1000 * y * s[0], 1000 * y * s[1], 1000 * y * s[2]};
}
//! BT.2390's curve (EETF) from this peak to this white, all in PQ
static double Curve(double v, double peak, double white)
{
  if (peak <= white)
    return std::min(v, white);
  double e = std::min(v / peak, 1.0);
  const double most = white / peak, knee = 1.5 * most - 0.5;
  if (e > knee)
  {
    const double t = (e - knee) / (1 - knee);
    e = (2 * t * t * t - 3 * t * t + 1) * knee + (t * t * t - 2 * t * t + t) * (1 - knee) + (3 * t * t - 2 * t * t * t) * most;
  }
  return e * peak;
}
//! In the light of BT.709, 1 the white of the display; what BT.709 does not have is outside of 0 to 1
static Rgb ToSdr(Rgb light, double peakPq, double white)
{
  const double most = std::max({light[0], light[1], light[2]});
  const double gain = most > 0 ? PqTo(Curve(ToPq(most), peakPq, ToPq(white))) / most : 0;
  // BT.2087: BT.2020 to BT.709
  static const double M[3][3] = {{1.6605, -0.5876, -0.0728}, {-0.1246, 1.1329, -0.0083}, {-0.0182, -0.1006, 1.1187}};
  Rgb out{};
  for (int i = 0; i < 3; ++i)
  {
    for (int k = 0; k < 3; ++k)
      out[i] += M[i][k] * light[k] * gain / white;
  }
  return out;
}
static double LightOf(const Rgb& c)
{
  return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
}
//! How far a colour is on the way from the grey of its light to the end of BT.709
static double Way(const Rgb& c)
{
  const double y = std::clamp(LightOf(c), 0.0, 1.0);
  double far = 0.0;
  for (const double v : c)
    far = std::max(far, v < y ? (y - v) / std::max(y, 1e-6) : (v - y) / std::max(1 - y, 1e-6));
  return far;
}

static void Hdr(CSecondPicture& p)
{
  const Box all{0, 0, 512, 32};
  const Coding pq{Light::PQ, Gamut::BT2020, false, 8}, hlg{Light::HLG, Gamut::BT2020, false, 8};
  Target hdr;
  hdr.hdr = true;
  hdr.bits = 10;
  const Picture ramps = [](int x, int y)
  {
    const double v = x / 511.0;
    return y < 8 ? Rgb{v, v, v} : y < 16 ? Rgb{v, v * 0.6, v * 0.3} : y < 24 ? Rgb{v * 0.4, v, v * 0.7} : Rgb{0.2, 0.1, v};
  };
  Canvas window(GL_RGB10_A2, 512, 32), out(GL_RGB10_A2, 512, 32);
  window.Fill(ramps, false);
  const auto coded = [](const Rgb& c) { return Rgb{std::lround(c[0] * 1023) / 1023.0, std::lround(c[1] * 1023) / 1023.0, std::lround(c[2] * 1023) / 1023.0}; };
  if (Shown(p, Window(window, 0, 0, 512, 32), pq, out, all, hdr))
    holds(Off(out, all, ramps), 0.5, "PQ to PQ: the same codes");
  if (Shown(p, Window(window, 0, 0, 512, 32), hlg, out, all, hdr))
    holds(Off(out, all, [&](int x, int y) { const Rgb l = Hlg(coded(ramps(x, y))); return Rgb{ToPq(l[0]), ToPq(l[1]), ToPq(l[2])}; }), 1.6,
          "HLG to PQ, as a display of 1000 cd/m2 has it");

  // to SDR: a scene of a flat peak, so that what is measured is known
  for (const double nits : {150.0, 600.0, 1000.0, 4000.0})
  {
    CSecondPicture q;
    std::string why;
    expect(q.Init(why), "programs " + why);
    Target sdr;
    sdr.bits = 10;
    sdr.peak = 4000.0;
    const double peak = ToPq(nits);
    const Picture scene = [&](int x, int y)
    { return x < 100 ? Rgb{peak, peak, peak} : y < 16 ? Rgb{peak * (x - 100) / 411, peak * (x - 100) / 411, peak * (x - 100) / 411}
                                                       : Rgb{peak * (x - 100) / 411, peak * (x - 100) / 420, peak * (x - 100) / 430}; };
    window.Fill(scene, false);
    Canvas low(GL_RGBA8, 512, 32);
    if (!Shown(q, Window(window, 0, 0, 512, 32), pq, low, all, sdr))
      continue;
    const double used = std::max(std::lround(peak * 1023) / 1023.0, ToPq(203));
    const auto codes = low.Read();
    double most = 0.0, dimmer = 0.0;
    int within = 0, outside = 0;
    bool order = true;
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < 512; ++x)
      {
        const Rgb c = coded(scene(x, y));
        const Rgb want = ToSdr({PqTo(c[0]), PqTo(c[1]), PqTo(c[2])}, used, 203);
        const auto& got = codes[size_t(y) * 512 + x];
        if (Way(want) <= 0.9)
        {
          ++within;
          for (int i = 0; i < 3; ++i)
            most = std::max(most, std::abs(got[i] - std::pow(std::clamp(want[i], 0.0, 1.0), 1 / 2.2) * 255));
        }
        else
        {
          // (a colour that does not fit goes towards its grey: its light and the order of its channels stay)
          ++outside;
          const Rgb light{std::pow(got[0] / 255.0, 2.2), std::pow(got[1] / 255.0, 2.2), std::pow(got[2] / 255.0, 2.2)};
          dimmer = std::max(dimmer, std::abs(LightOf(light) - std::clamp(LightOf(want), 0.0, 1.0)));
          order = order && got[0] >= got[1] && got[1] >= got[2];
        }
      }
    const std::string at = "PQ to SDR, " + std::to_string(int(nits)) + " cd/m2: ";
    expect(within > 6000 && (nits <= 203 || outside > 100), at + "colours that fit and colours that do not: " + std::to_string(within) + ", " + std::to_string(outside));
    holds(most, 1.0, at + "BT.2390 to 203, BT.709, gamma 2.2");
    holds(dimmer * 255, 2.6, at + "a colour that does not fit keeps its light");
    expect(order, at + "... and its hue");
    if (nits > 203)
      expect(codes[0][0] >= 253, "its brightest is the white of the display");
    else
      expect(codes[0][0] < 235, "a scene darker than white is not made brighter");
    bool up = true;
    for (int x = 102; x < 512; ++x)
      up = up && codes[x][1] + 1 >= codes[x - 1][1];
    expect(up, "never down where the film goes up");
  }

  // colours that BT.709 does not have: inside, and their channel the greatest one
  {
    CSecondPicture q;
    std::string why;
    q.Init(why);
    const double v = ToPq(150);
    const Picture pure = [&](int x, int) { return x < 170 ? Rgb{v, 0, 0} : x < 340 ? Rgb{0, v, 0} : Rgb{0, 0, v}; };
    window.Fill(pure, false);
    Canvas low(GL_RGBA8, 512, 32);
    if (Shown(q, Window(window, 0, 0, 512, 32), pq, low, all, {}))
    {
      const auto codes = low.Read();
      const auto &r = codes[50], &g = codes[250], &b = codes[450];
      expect(r[0] > 200 && r[0] > r[1] + 80 && r[0] > r[2] + 80 && g[1] > 180 && g[1] > g[0] + 60 && g[1] > g[2] + 60 && b[2] > 150 &&
                 b[2] > b[0] + 80 && b[2] > b[1] + 80,
             "the pure colours of BT.2020 stay red, green and blue");
    }
  }

  // the brightest is followed: a slow change slowly, another scene at once
  {
    CSecondPicture q;
    std::string why;
    q.Init(why);
    Target sdr;
    sdr.peak = 4000.0;
    Canvas low(GL_RGBA8, 512, 32);
    const auto grey = [&](double top, double at)
    {
      const double t = ToPq(top), v = ToPq(at);
      window.Fill([&](int x, int) { return x < 256 ? Rgb{t, t, t} : Rgb{v, v, v}; }, false);
      Shown(q, Window(window, 0, 0, 512, 32), pq, low, all, sdr);
      return low.Read()[400][1];
    };
    const int before = grey(1000, 200);
    const int again = grey(1000, 200);
    expect(std::abs(before - again) <= 1, "the same scene: the same");
    const int step = grey(700, 200);
    int last = step;
    for (int i = 0; i < 200; ++i)
      last = grey(700, 200);
    expect(step - before <= 3 && last > step + 2, "a little darker: the picture follows in some pictures, with no jump");
    const int cut = grey(203, 200);
    CSecondPicture fresh;
    fresh.Init(why);
    window.Fill([&](int x, int) { const double t = ToPq(x < 256 ? 203 : 200); return Rgb{t, t, t}; }, false);
    Shown(fresh, Window(window, 0, 0, 512, 32), pq, low, all, sdr);
    expect(std::abs(cut - low.Read()[400][1]) <= 1, "another scene: at once");
  }

  // Display P3 of SDR for a display of BT.709; and a picture of SDR where the display has HDR
  {
    CSecondPicture q;
    std::string why;
    q.Init(why);
    const Coding p3{Light::SDR, Gamut::P3D65, false, 8};
    const Picture grey = [](int x, int) { const double v = x / 511.0; return Rgb{v, v, v}; };
    window.Fill(grey, false);
    Canvas low(GL_RGBA8, 512, 32);
    if (Shown(q, Window(window, 0, 0, 512, 32), p3, low, all, {}))
      holds(Off(low, all, grey), 1.6, "grey is grey from P3");
    if (Shown(q, Window(window, 0, 0, 512, 32), {}, out, all, hdr))
      holds(Off(out, all, [&](int x, int) { const double v = ToPq(203 * std::pow(std::lround(x / 511.0 * 1023) / 1023.0, 2.2)); return Rgb{v, v, v}; }),
            1.6, "SDR on a display of HDR: its white at 203 cd/m2");
  }
}

// the signal of native Dolby Vision, as scopes_gl_test.cpp makes it
static SentFormat Transport(bool affine)
{
  SentFormat f;
  if (affine)
  {
    const float y = 4096.0f / 3504.0f, c = 4096.0f / 3584.0f, kr = 0.2627f, kb = 0.0593f, kg = 1.0f - kr - kb;
    f.toRgb = {y, 0.0f, c * 2.0f * (1.0f - kr), y, -c * 2.0f * (1.0f - kb) * kb / kg, -c * 2.0f * (1.0f - kr) * kr / kg,
               y, c * 2.0f * (1.0f - kb), 0.0f};
    f.offset = {256.0f / 4096.0f, 0.5f, 0.5f};
    f.black = {256, 2048, 2048};
  }
  else
  {
    f.toRgb = {1.0f, 0.0976f, 0.2052f, 1.0f, -0.1139f, 0.1332f, 1.0f, 0.0326f, -0.6769f};
    f.offset = {0.0f, 0.5f, 0.5f};
    f.lms = {3.4367f, -2.5064f, 0.0697f, -0.7913f, 1.9836f, -0.1923f, -0.0259f, -0.0989f, 1.1248f};
    f.affine = false;
    f.black = {0, 2048, 2048};
  }
  return f;
}

static void Sent(CSecondPicture& p)
{
  const int w = 640, h = 360;
  const Coding pq{Light::PQ, Gamut::BT2020, false, 8};
  Target hdr;
  hdr.hdr = true;
  hdr.bits = 10;
  for (const bool affine : {true, false})
  {
    SentFormat f = Transport(affine);
    const int px = 8, py = 12, pw = 620, ph = 336;
    f.active = {px + 2, py + 10, px + pw - 4, py + ph - 20};
    const auto inside = [&](int x, int y) { return x >= f.active[0] && x < f.active[2] && y >= f.active[1] && y < f.active[3]; };
    const auto luma = [&](int x, int y)
    { return inside(x, y) ? unsigned(f.black[0] + (x * 5 + y * 3) % 3400) : unsigned(f.black[0]); };
    const auto chroma = [&](int x, int y, int i)
    { return inside(x, y) ? 2048 + ((x * (i ? 3 : 1) + y * (i ? 1 : 4)) % 900 - 450) / (affine ? 1 : 2) : f.black[1 + i]; };
    const Picture codes = [&](int x, int y)
    {
      const int even = x & ~1;
      std::array<float, 2> c{};
      for (int i = 0; i < 2; ++i)
      {
        c[i] = float(chroma(even, y, i));
        if (x != even && even + 2 < f.active[2])
          c[i] = (c[i] + float(chroma(even + 2, y, i))) * 0.5f;
      }
      const auto v = HADES_SCOPES::RgbCodesOfSent(f, luma(x, y), c[0], c[1]);
      return Rgb{v[0] / 1023.0, v[1] / 1023.0, v[2] / 1023.0};
    };
    const std::string of = affine ? "narrow YCbCr" : "IPT";
    for (const auto& [x0, x1] : {std::pair{0, 640}, {11, 631}})
    {
      const int y0 = x0 ? 5 : 0, y1 = x0 ? 355 : 360;
      const Box same{0, 0, x1 - x0, y1 - y0};
      Canvas out(GL_RGB10_A2, x1 - x0, y1 - y0);
      const Picture want = [&, x0 = x0](int x, int y) { return codes(x + x0, y + y0); };
      OutputSource s;
      s.x0 = x0;
      s.y0 = y0;
      s.x1 = x1;
      s.y1 = y1;
      s.sent = f;
      {
        std::vector<uint16_t> y16(size_t(w) * h);
        for (int y = 0; y < h; ++y)
          for (int x = 0; x < w; ++x)
            y16[size_t(y) * w + x] = uint16_t((luma(std::min(x + px, w), y + py) * 65535u + 2048u) / 4096u);
        std::vector<uint16_t> rows(size_t(pw / 2) * (ph / 2) * 4);
        for (int y = 0; y < ph; ++y)
          for (int x = 0; x < pw / 2; ++x)
            for (int i = 0; i < 2; ++i)
              rows[(size_t(y / 2) * (pw / 2) + x) * 4 + (y & 1) * 2 + i] = uint16_t(chroma(px + 2 * x, py + y, i));
        GLuint textures[2];
        glGenTextures(2, textures);
        glBindTexture(GL_TEXTURE_2D, textures[0]);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16_EXT, w, h, 0, GL_RED, GL_UNSIGNED_SHORT, y16.data());
        glBindTexture(GL_TEXTURE_2D, textures[1]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16UI, pw / 2, ph / 2, 0, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, rows.data());
        s.kind = OutputSource::Kind::PLANES;
        s.luma = textures[0];
        s.rows = textures[1];
        s.planeX = px;
        s.planeY = py;
        // (what lifts the blacks for the first display is not done for the second one)
        s.sent.lift = 40;
        s.sent.brighter = {1500, 2400, 2700};
        // (the planes are of the picture alone: around it is black)
        if (Shown(p, s, pq, out, same, hdr))
          holds(Off(out, same, [&, x0 = x0](int x, int y) { return inside(x + x0, y + y0) ? want(x, y) : Rgb{}; }), affine ? 1.0 : 2.0, "the planes of Dolby Vision, " + of + (x0 ? ", a part" : ""));
        glDeleteTextures(2, textures);
        s.sent = f;
      }
      Canvas window(GL_RGBA8, w, h);
      window.Fill(
          [&](int x, int y)
          {
            const unsigned l = luma(x, y);
            const int c = chroma(x & ~1, y, x & 1);
            return Rgb{(c >> 4) / 255.0, (l >> 4) / 255.0, ((c & 15) << 4 | (l & 15)) / 255.0};
          },
          false);
      s.kind = OutputSource::Kind::PACKED;
      s.framebuffer = window.framebuffer;
      s.height = h;
      std::string why;
      expect(p.Keep(s, pq, same.Width(), same.Height(), why), "the signal kept " + why);
      glBindFramebuffer(GL_FRAMEBUFFER, window.framebuffer);
      glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
      glClear(GL_COLOR_BUFFER_BIT);
      expect(p.Draw(out.framebuffer, out.w, out.h, same, hdr, why), "the signal drawn " + why);
      holds(Off(out, same, want), affine ? 1.0 : 2.0, "the signal of Dolby Vision in its codes, " + of + (x0 ? ", a part" : ""));
    }
    // half as large each way: the mean of four
    {
      Canvas window(GL_RGBA8, w, h), out(GL_RGB10_A2, 320, 180);
      window.Fill(
          [&](int x, int y)
          {
            const unsigned l = luma(x, y);
            const int c = chroma(x & ~1, y, x & 1);
            return Rgb{(c >> 4) / 255.0, (l >> 4) / 255.0, ((c & 15) << 4 | (l & 15)) / 255.0};
          },
          false);
      OutputSource s;
      s.kind = OutputSource::Kind::PACKED;
      s.framebuffer = window.framebuffer;
      s.height = h;
      s.x1 = w;
      s.y1 = h;
      s.sent = f;
      const Box box{0, 0, 320, 180};
      if (Shown(p, s, pq, out, box, hdr))
        holds(Off(out, box,
                  [&](int x, int y)
                  {
                    Rgb sum{};
                    for (int i = 0; i < 4; ++i)
                    {
                      const Rgb c = codes(2 * x + (i & 1), 2 * y + (i >> 1));
                      for (int k = 0; k < 3; ++k)
                        sum[k] += std::clamp(c[k], 0.0, 1.0) / 4;
                    }
                    return sum;
                  }),
              affine ? 1.5 : 2.5, "the signal half as large, " + of);
    }
  }
}

// ---- the menus over the film
struct Cover
{
  Rgb colour; // of the window that is drawn, 0 to 1
  double a; // how much of the film it covers
};
using Layer = std::function<Cover(int x, int y)>; // y from the top

//! As the interface is drawn into its framebuffer: the first row the bottom, each colour times what it covers, and in a
//! narrow range where the output has one
static void FillMenus(const Canvas& to, const Layer& layer, double scale = 1.0, double black = 0.0)
{
  const auto code = [](double v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
  std::vector<uint32_t> data(size_t(to.w) * to.h);
  for (int y = 0; y < to.h; ++y)
    for (int x = 0; x < to.w; ++x)
    {
      const Cover c = layer(x, to.h - 1 - y);
      uint32_t v = code(c.a) << 24;
      for (int i = 0; i < 3; ++i)
        v |= code((c.colour[i] * scale + black) * c.a) << (8 * i);
      data[size_t(y) * to.w + x] = v;
    }
  glBindTexture(GL_TEXTURE_2D, to.texture);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, to.w, to.h, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
}

//! A bar, a window that lets half through, letters, and nothing elsewhere
static Cover Osd(int x, int y)
{
  if (y >= 300)
    return {{0.1, 0.4, 0.8}, 1.0};
  if (x < 160 && y < 90)
    return {{1.0, 0.6, 0.2}, 0.4};
  if (x % 40 < 3 && y % 24 < 14)
    return {{1.0, 1.0, 1.0}, 1.0};
  return {{0.0, 0.0, 0.0}, 0.0};
}

static Menus All(const Canvas& c)
{
  Menus m;
  m.texture = c.texture;
  m.width = c.w;
  m.height = c.h;
  m.part = {0, 0, c.w, c.h};
  return m;
}

static void MenusOverTheFilm()
{
  CSecondPicture p;
  std::string why;
  expect(p.Init(why), "programs " + why);
  Target sdr;
  sdr.bits = 10;
  const Box all{0, 0, 640, 360};
  Canvas window(GL_RGBA8, 640, 360), gui(GL_RGBA8, 640, 360), out(GL_RGBA8, 640, 360);
  window.Fill(Busy, false);
  FillMenus(gui, Osd);
  const auto over = [](const Layer& layer, const Picture& film, double seen = 1.0)
  {
    return Picture(
        [=](int x, int y)
        {
          const Cover c = layer(x, y);
          const Rgb f = film(x, y);
          Rgb v;
          for (int i = 0; i < 3; ++i)
            v[i] = c.colour[i] * c.a + (1.0 - c.a) * seen * f[i];
          return v;
        });
  };
  const Picture nothing = [](int, int) { return Rgb{}; };
  const auto drawn = [&](const Canvas& to, const Menus& menus, bool changed, const Box& under, const Box& film, double alpha, const std::string& what)
  {
    p.Start();
    const bool ok = p.DrawMenus(to.framebuffer, to.w, to.h, menus, changed, under, film, alpha, sdr, why);
    expect(ok, what + ": " + why);
    return ok;
  };

  expect(!p.DrawMenus(out.framebuffer, 640, 360, {}, true, all, all, 1.0, sdr, why), "no menus: nothing is drawn");
  if (drawn(out, All(gui), true, all, {}, 1.0, "the menus alone"))
    holds(Off(out, all, over(Osd, nothing)), 1.01, "the menus alone, over black");
  // (what they cover whole, and what they leave free, is what it was to the bit)
  const auto exact = [&](const Picture& want)
  {
    const auto codes = out.Read();
    for (int y = 0; y < 360; ++y)
      for (int x = 0; x < 640; ++x)
        if (const double a = Osd(x, y).a; a == 0.0 || a == 1.0)
          for (int i = 0; i < 3; ++i)
            if (codes[size_t(y) * 640 + x][i] != std::lround(want(x, y)[i] * 255))
              return false;
    return true;
  };
  expect(p.Keep(Window(window, 0, 0, 640, 360), {}, 640, 360, why), "kept " + why);
  if (drawn(out, All(gui), false, all, all, 1.0, "over the film"))
  {
    holds(Off(out, all, over(Osd, Busy)), 1.01, "the menus over the film in full screen");
    expect(exact(over(Osd, Busy)), "... each to the bit where the other is not");
  }
  // the picture that was kept last is drawn again: the menus change more often than a film, and a film may be paused
  const Layer other = [](int x, int y) { return y < 200 ? Cover{{0.0, 1.0, 0.0}, 1.0} : Osd(x, y); };
  glBindFramebuffer(GL_FRAMEBUFFER, window.framebuffer);
  glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  FillMenus(gui, other);
  if (drawn(out, All(gui), false, all, all, 1.0, "again"))
    holds(Off(out, all, over(Osd, Busy)), 1.01, "menus that did not change are not read again");
  if (drawn(out, All(gui), true, all, all, 1.0, "again, changed"))
    holds(Off(out, all, over(other, Busy)), 1.01, "menus that changed over the same picture");
  // (the screensaver that only dims: they are darkened whole, and the film, which came dimmed already, is seen through
  // them as much as before)
  Menus dimmed = All(gui);
  dimmed.dim = 0.8;
  const Layer shaded = [&](int x, int y)
  {
    Cover c = other(x, y);
    for (double& v : c.colour)
      v *= 0.2;
    return c;
  };
  if (drawn(out, dimmed, true, all, all, 1.0, "the menus dimmed"))
    holds(Off(out, all, over(shaded, Busy)), 1.01, "the menus dimmed, and not the film under them once more");
  window.Fill(Busy, false);
  FillMenus(gui, Osd);

  // the film in a window of the skin: in its place, and only there
  {
    const Box place{200, 100, 520, 280};
    expect(p.Keep(Window(window, 0, 0, 640, 360), {}, 320, 180, why), "kept " + why);
    const auto quarter = [](int x, int y)
    {
      Rgb sum{};
      for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 3; ++k)
          sum[k] += Busy(2 * x + (i & 1), 2 * y + (i >> 1))[k] / 4;
      return sum;
    };
    const Picture there = [&](int x, int y)
    { return x >= place.x0 && x < place.x1 && y >= place.y0 && y < place.y1 ? quarter(x - place.x0, y - place.y0) : Rgb{}; };
    if (drawn(out, All(gui), true, all, place, 1.0, "in a window"))
      holds(Off(out, all, over(Osd, there)), 2.0, "the film in a window, under what is over it");
    if (drawn(out, All(gui), false, all, place, 0.5, "in a window that fades"))
      holds(Off(out, all, over(Osd, there, 0.5)), 2.0, "... that fades");
    // no window for it now: not seen, and not lost
    expect(p.Keep(Window(window, 0, 0, 640, 360), {}, 640, 360, why), "kept " + why);
    if (drawn(out, All(gui), false, all, {}, 1.0, "no window"))
      holds(Off(out, all, over(Osd, nothing)), 1.01, "no window for the film: black under the menus");
    if (drawn(out, All(gui), false, all, all, 1.0, "in full screen again"))
      holds(Off(out, all, over(Osd, Busy)), 1.01, "... and there when there is one, with no new picture");
  }

  // a narrow range of the first display's is none of the second one's
  for (const int bits : {8, 10})
  {
    const int step = 1 << (bits - 8);
    const double top = 256.0 * step - 1, scale = 219 * step / top, black = 16 * step / top;
    FillMenus(gui, Osd, scale, black);
    Menus m = All(gui);
    m.scale = scale;
    m.black = black;
    if (drawn(out, m, true, all, all, 1.0, "narrow range"))
      holds(Off(out, all, over(Osd, Busy)), 2.0, "menus in the narrow range of " + std::to_string(bits) + " bits: opened");
  }

  // smaller and larger, and on a screen of another shape
  {
    const Layer blocks = [](int x, int y) { return Cover{{(x / 40 % 2) * 1.0, (y / 40 % 2) * 1.0, 0.5}, (x / 80 + y / 80) % 2 ? 1.0 : 0.0}; };
    FillMenus(gui, blocks);
    Canvas half(GL_RGBA8, 320, 180);
    const auto mean = [&](int x, int y)
    {
      Rgb sum{};
      for (int i = 0; i < 4; ++i)
      {
        const Cover c = blocks(2 * x + (i & 1), 2 * y + (i >> 1));
        for (int k = 0; k < 3; ++k)
          sum[k] += c.colour[k] * c.a / 4;
      }
      return sum;
    };
    if (drawn(half, All(gui), true, {0, 0, 320, 180}, {}, 1.0, "smaller"))
      holds(Off(half, {0, 0, 320, 180}, mean), 1.01, "menus half as large: the mean of four");
    // seven times smaller: each line by the part of it that a pixel covers, none left out
    const Layer lines = [](int, int y) { return Cover{{1.0, 1.0, 1.0}, y % 8 == 0 ? 1.0 : 0.0}; };
    Canvas small(GL_RGBA8, 91, 51);
    FillMenus(gui, lines);
    if (drawn(small, All(gui), true, {0, 0, 91, 51}, {}, 1.0, "seven times smaller"))
      holds(Off(small, {0, 0, 91, 51},
                [](int, int y)
                {
                  const double from = y * 360.0 / 51, to = (y + 1) * 360.0 / 51;
                  double sum = 0.0;
                  for (int l = 0; l < 360; l += 8)
                    sum += std::max(0.0, std::min(to, l + 1.0) - std::max(from, double(l)));
                  const double v = sum / (to - from);
                  return Rgb{v, v, v};
                }),
            1.01, "seven times smaller: every thin line by its part");
    Canvas tall(GL_RGBA8, 640, 400);
    glBindFramebuffer(GL_FRAMEBUFFER, tall.framebuffer);
    glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    FillMenus(gui, Osd);
    const Box under{0, 20, 640, 380};
    // (first over all of it: menus that lie elsewhere afterwards leave nothing of that)
    FillMenus(gui, [](int, int) { return Cover{{1.0, 1.0, 1.0}, 1.0}; });
    drawn(tall, All(gui), true, {0, 0, 640, 400}, {}, 1.0, "over all of a taller screen");
    FillMenus(gui, Osd);
    if (drawn(tall, All(gui), true, under, under, 1.0, "a taller screen"))
    {
      holds(Off(tall, under, over(Osd, Busy)), 1.01, "a taller screen: in its middle");
      bool dark = true;
      const auto codes = tall.Read();
      for (int x = 0; x < 640; ++x)
        for (const int y : {0, 19, 380, 399})
          dark = dark && codes[size_t(y) * 640 + x] == std::array<int, 3>{0, 0, 0};
      expect(dark, "... with black above and below");
    }
    Canvas large(GL_RGBA8, 1280, 720);
    const Layer flat = [](int x, int) { return Cover{{0.2, 0.9, 0.4}, x < 320 ? 1.0 : 0.5}; };
    FillMenus(gui, flat);
    if (drawn(large, All(gui), true, {0, 0, 1280, 720}, {}, 1.0, "larger"))
    {
      holds(Off(large, {0, 0, 630, 720}, [&](int, int) { return Rgb{0.2, 0.9, 0.4}; }), 1.01, "larger: flat stays flat");
      holds(Off(large, {650, 0, 1280, 720}, [&](int, int) { return Rgb{0.1, 0.45, 0.2}; }), 1.01, "... on both sides");
    }
  }

  // one eye of a 3D picture: the menus of that eye
  {
    const Layer eyes = [](int x, int y) { return x < 320 ? Cover{Busy(x, y), 1.0} : Cover{{1.0, 0.0, 0.0}, 1.0}; };
    const Layer rows = [](int x, int y) { return y < 180 ? Cover{Busy(x, y), 1.0} : Cover{{1.0, 0.0, 0.0}, 1.0}; };
    Canvas left(GL_RGBA8, 320, 360), upper(GL_RGBA8, 640, 180);
    FillMenus(gui, eyes);
    Menus m = All(gui);
    m.part = {0, 0, 320, 360};
    if (drawn(left, m, true, {0, 0, 320, 360}, {}, 1.0, "the left half"))
      holds(Off(left, {0, 0, 320, 360}, Busy), 0.0, "side by side: the left half of the menus");
    FillMenus(gui, rows);
    m.part = {0, 0, 640, 180};
    if (drawn(upper, m, true, {0, 0, 640, 180}, {}, 1.0, "the upper half"))
      holds(Off(upper, {0, 0, 640, 180}, Busy), 0.0, "one over the other: the upper half");
    // (what lies beside a part does not come into it where it grows)
    Canvas wide(GL_RGBA8, 1280, 720);
    const auto rowsOf = [](int y) { return Rgb{0.0, y % 5 < 2 ? 1.0 : 0.2, (y % 7) / 6.0}; };
    m.part = {0, 0, 320, 360};
    std::vector<std::array<int, 3>> beside[2];
    for (const bool same : {false, true})
    {
      FillMenus(gui, [&](int x, int y) { return Cover{same || x < 320 ? rowsOf(y) : Rgb{1.0, 0.0, 0.0}, 1.0}; });
      if (drawn(wide, m, true, {0, 0, 1280, 720}, {}, 1.0, "the left half, wide"))
        beside[same] = wide.Read();
    }
    expect(!beside[0].empty() && beside[0] == beside[1], "... and nothing of the other eye at its edge");
  }

  // a film of HDR: under the menus as without them
  {
    const Coding pq{Light::PQ, Gamut::BT2020, false, 8};
    CSecondPicture q;
    q.Init(why);
    Canvas hdr(GL_RGB10_A2, 640, 360), plain(GL_RGBA8, 640, 360);
    hdr.Fill([](int x, int y) { const double v = ToPq(800.0 * x / 639); return Rgb{v, v * 0.95, v * (0.8 + 0.2 * y / 359)}; }, false);
    FillMenus(gui, Osd);
    if (Shown(q, Window(hdr, 0, 0, 640, 360), pq, plain, all, sdr) && p.Keep(Window(hdr, 0, 0, 640, 360), pq, 640, 360, why) &&
        drawn(out, All(gui), true, all, all, 1.0, "over HDR"))
    {
      const auto want = plain.Read(), got = out.Read();
      bool film = true, menus = true;
      for (int y = 0; y < 360; ++y)
        for (int x = 0; x < 640; ++x)
          for (int i = 0; i < 3; ++i)
          {
            const Cover c = Osd(x, y);
            const size_t at = size_t(y) * 640 + x;
            film = film && (c.a > 0.0 || got[at][i] == want[at][i]);
            menus = menus && (c.a < 1.0 || got[at][i] == std::lround(c.colour[i] * 255));
          }
      expect(film, "a film of HDR under the menus: as it is without them");
      expect(menus, "... and the menus at their own white");
    }
  }

  p.ForgetAll();
  FillMenus(gui, Osd);
  if (drawn(out, All(gui), false, all, all, 1.0, "forgotten"))
    holds(Off(out, all, over(Osd, nothing)), 1.01, "forgotten: no picture of before, and the menus of now");
}

// all that GL has bound is as it was
static void AsItWas(CSecondPicture& p)
{
  Canvas window(GL_RGBA8, 64, 36), out(GL_RGBA8, 32, 18), other(GL_RGBA8, 8, 8);
  Canvas blank(GL_RGBA8, 64, 36);
  FillMenus(blank, [](int, int) { return Cover{{0.0, 0.0, 0.0}, 0.0}; });
  window.Fill(Busy, false);
  GLuint vao = 0, sampler = 0;
  glGenVertexArrays(1, &vao);
  glGenSamplers(1, &sampler);
  glBindVertexArray(vao);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, other.texture);
  glBindSampler(1, sampler);
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, other.texture);
  glBindSampler(2, sampler);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, window.texture);
  glActiveTexture(GL_TEXTURE3);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, other.framebuffer);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, window.framebuffer);
  glViewport(3, 4, 5, 6);
  glScissor(1, 1, 2, 2);
  glEnable(GL_SCISSOR_TEST);
  glEnable(GL_BLEND);
  glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
  glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
  const Coding pq{Light::PQ, Gamut::BT2020, false, 8};
  std::string why;
  const bool ok = p.Keep(Window(window, 0, 0, 64, 36), pq, 32, 18, why) &&
                  p.Draw(out.framebuffer, 32, 18, {0, 0, 32, 18}, {}, why) &&
                  p.DrawMenus(out.framebuffer, 32, 18, All(blank), true, {0, 0, 32, 18}, {0, 0, 32, 18}, 1.0, {}, why);
  expect(ok, "drawn with a scissor, blending and a mask on " + why);
  const auto is = [](GLenum what, GLint value) { GLint v = -1; glGetIntegerv(what, &v); return v == value; };
  GLint view[4]{};
  glGetIntegerv(GL_VIEWPORT, view);
  GLboolean mask[4]{};
  glGetBooleanv(GL_COLOR_WRITEMASK, mask);
  GLfloat clear[4]{};
  glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
  expect(is(GL_VERTEX_ARRAY_BINDING, GLint(vao)) && is(GL_ACTIVE_TEXTURE, GL_TEXTURE3) && is(GL_CURRENT_PROGRAM, 0), "the program, the vertices and the unit as they were");
  expect(is(GL_READ_FRAMEBUFFER_BINDING, GLint(other.framebuffer)) && is(GL_DRAW_FRAMEBUFFER_BINDING, GLint(window.framebuffer)), "the framebuffers as they were");
  expect(view[0] == 3 && view[1] == 4 && view[2] == 5 && view[3] == 6 && glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_BLEND) &&
             mask[0] && !mask[1] && mask[2] && !mask[3] && clear[0] == 0.25f && clear[2] == 0.75f,
         "the viewport, the scissor, the blending, the mask and the colour as they were");
  for (const GLenum unit : {GL_TEXTURE1, GL_TEXTURE2})
  {
    glActiveTexture(unit);
    expect(is(GL_TEXTURE_BINDING_2D, GLint(other.texture)) && is(GL_SAMPLER_BINDING, GLint(sampler)), "the second and the third unit as they were");
  }
  glActiveTexture(GL_TEXTURE0);
  expect(is(GL_TEXTURE_BINDING_2D, GLint(window.texture)) && is(GL_SAMPLER_BINDING, 0), "the first unit as it was");
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glBindSampler(1, 0);
  glBindSampler(2, 0);
  glBindVertexArray(0);
  // (the mask, the scissor and the blending changed nothing of what was drawn)
  if (ok)
  {
    int lit = 0;
    for (const auto& c : out.Read())
      lit += c[1] > 0;
    expect(lit > 32 * 18 / 2, "... and none of it cut what was drawn");
  }
  glDeleteSamplers(1, &sampler);
  glDeleteVertexArrays(1, &vao);
}

int main()
{
  auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay dpy = get ? get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
  EGLint major = 0, minor = 0, n = 0;
  EGLConfig cfg;
  const EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  const EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API) ||
      !eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
  {
    std::printf("FAIL: no EGL display of OpenGL ES 3\nFAILED (1)\n");
    return 1;
  }
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
  {
    std::printf("FAIL: no OpenGL ES 3.1 context\nFAILED (1)\n");
    return 1;
  }
  std::printf("GL_RENDERER %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
  {
    CSecondPicture p;
    std::string why;
    if (p.Init(why))
    {
      Sdr(p);
      Hdr(p);
      Sent(p);
      MenusOverTheFilm();
      AsItWas(p);
      double ms = -1.0;
      glFinish();
      while ((ms = p.TakeTime()) >= 0.0)
        expect(ms < 60000.0, "a time of the card that is one");
      p.TimesLost();
    }
    else
      expect(false, "the programs: " + why);
    p.Release();
    expect(!p.Keep({}, {}, 1, 1, why), "released: nothing is kept");
  }
  GLenum error = glGetError();
  expect(error == GL_NO_ERROR, "no error of GL is left: " + std::to_string(error));
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(dpy, pb);
  eglDestroyContext(dpy, ctx);
  eglTerminate(dpy);
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed != 0;
}
