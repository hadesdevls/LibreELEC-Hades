/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
// What the video analyser gives a phone (HadesScopesNumbers.h): the graphs as numbers, and the picture small and in SDR.
// The counts are made as the shader makes them (AccumulateSample()), of pictures whose answer is known.
#include "HadesScopesNumbers.h"
#include "windowing/ScreenShape.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using namespace HADES_SCOPES;

namespace
{
int failed = 0, total = 0;
void Check(bool good, const std::string& what)
{
  ++total;
  if (!good)
  {
    ++failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

using Counts = std::vector<uint32_t>;
template<class F>
Counts Picture(const Signal& s, int width, int height, F&& code)
{
  const Params p = ParamsOf(s, width, height, 0.0);
  Counts counts(WORDS);
  for (int y = 0; y < p.height; ++y)
    for (int x = 0; x < p.width; ++x)
    {
      const auto [r, g, b] = code(x * width / p.width, y * height / p.height);
      AccumulateSample(counts.data(), p, x, y, r, g, b);
    }
  return counts;
}
std::array<int, 3> Grey(int code)
{
  return {code, code, code};
}
int Half(const std::vector<uint8_t>& packed, size_t at)
{
  return at % 2 ? packed[at / 2] & 15 : packed[at / 2] >> 4;
}

void Histogram()
{
  // half black (the bars), a quarter of one light, and one sample of another
  const Signal s;
  const Counts counts = Picture(s, 256, 144, [](int x, int y)
                                { return y < 72 ? Grey(0) : x == 0 && y == 143 ? Grey(1000) : y < 108 ? Grey(512) : Grey(700); });
  const auto out = HistogramNumbers(counts.data());
  Check(out.size() == 256 && out[0] == 255 && out[512 / 4] == 255 && out[700 / 4] >= 250, "histogram: the bars do not make the rest small");
  Check(out[1000 / 4] >= 1 && out[1000 / 4] < 20, "histogram: one sample already shows");
  Check(std::ranges::count_if(out, [](uint8_t v) { return v != 0; }) == 4, "histogram: and nothing where there is nothing");
  const Counts none(WORDS);
  Check(std::ranges::all_of(HistogramNumbers(none.data()), [](uint8_t v) { return v == 0; }), "histogram: of nothing");
}

void Wave()
{
  // a ramp of the red from the left, over green at a level and no blue
  const Signal s;
  const Counts counts = Picture(s, 256, 128, [](int x, int) { return std::array<int, 3>{x * 4, 512, 0}; });
  const auto out = WaveNumbers(counts.data(), WAVE_PLANES);
  Check(out.size() == static_cast<size_t>(WAVE_PLANES) * NUMBER_COLUMNS * NUMBER_LEVELS / 2, "waveform: half a byte each");
  const auto at = [&out](int plane, int column, int level)
  { return Half(out, static_cast<size_t>((plane * NUMBER_COLUMNS + column) * NUMBER_LEVELS + level)); };
  bool ramp = true, green = true, blue = true;
  for (int c = 0; c < NUMBER_COLUMNS; ++c)
    for (int l = 0; l < NUMBER_LEVELS; ++l)
    {
      ramp = ramp && (at(1, c, l) > 0) == (l == c / 2);
      green = green && (at(2, c, l) == 15) == (l == 32) && (l == 32 || at(2, c, l) == 0);
      blue = blue && (at(3, c, l) > 0) == (l == 0);
    }
  Check(ramp, "waveform: red goes up from the left, from black at the bottom");
  Check(green && blue, "waveform: green at its level and blue at none");
  Check(WaveNumbers(counts.data(), 1).size() == static_cast<size_t>(NUMBER_COLUMNS) * NUMBER_LEVELS / 2, "waveform: the luminance alone");
}

void Chart()
{
  const Signal s;
  const Counts counts = Picture(s, 256, 128, [](int x, int) { return x < 128 ? std::array<int, 3>{800, 0, 0} : Grey(800); });
  const auto out = ChartNumbers(counts.data());
  std::vector<std::pair<double, double>> seen;
  for (size_t i = 0; i < static_cast<size_t>(NUMBER_CELLS * NUMBER_CELLS); ++i)
    if (Half(out, i))
      seen.emplace_back((static_cast<double>(i % NUMBER_CELLS) + 0.5) * 0.8 / NUMBER_CELLS,
                        (static_cast<double>(i / NUMBER_CELLS) + 0.5) * 0.9 / NUMBER_CELLS);
  const auto near = [&seen](double x, double y)
  { return std::ranges::any_of(seen, [&](const auto& p) { return std::abs(p.first - x) < 0.0125 && std::abs(p.second - y) < 0.015; }); };
  Check(seen.size() == 2 && near(0.64, 0.33) && near(0.3127, 0.329), "colours: the red of BT.709 and the white, where they are");
}

void Curve()
{
  // a mapping that is known: HDR taken into half its light
  Signal from;
  from.transfer = Transfer::PQ;
  from.primaries = Primaries::BT2020;
  const Signal to = from;
  const auto half = [&](int code) { return CodeOfNits(to, NitsOfCode(from, code) / 2.0); };
  const auto ramp = [](int x) { return 200 + x * 2; };
  const Counts in = Picture(from, 256, 128, [&](int x, int) { return Grey(ramp(x)); });
  const Counts out = Picture(to, 256, 128, [&](int x, int) { return Grey(half(ramp(x))); });
  const auto curve = CurveNumbers(in.data(), from, out.data(), to);
  bool right = curve.size() >= 20 && curve.size() <= 60, up = true;
  for (size_t i = 0; i < curve.size(); ++i)
  {
    // (to the code: half the light of a code is between two)
    right = right && std::abs(CodeOfNits(to, curve[i][0] / 2.0) - CodeOfNits(to, curve[i][1])) <= 1;
    up = up && (i == 0 || (curve[i][0] > curve[i - 1][0] && curve[i][1] >= curve[i - 1][1]));
  }
  Check(right, "curve: what became of each light");
  Check(up, "curve: from the darkest up");
  Check(!curve.empty() && curve.front()[0] == static_cast<float>(NitsOfCode(from, 200)) &&
            curve.back()[0] == static_cast<float>(NitsOfCode(from, ramp(255))),
        "curve: from the first light of the picture to the last, and no others");
  const Counts none(WORDS);
  Check(CurveNumbers(none.data(), from, out.data(), to).empty() && CurveNumbers(in.data(), from, none.data(), to).empty(),
        "curve: not without both pictures");
}

void Pictures()
{
  Signal sdr;
  const Small plain = SmallOf(sdr, 3840, 1608, 0.0);
  Check(plain.width == 480 && plain.height == 201 && plain.peak == 1.0f, "small: the shape of the picture");
  Check(SmallOf(sdr, 1080, 1920, 0.0).height == SMALL_MOST_HEIGHT && SmallOf(sdr, 3840, 2, 0.0).height == 8 && SmallOf(sdr, 0, 0, 0.0).height == 8,
        "small: tall, flat or none");
  const auto of = [](const Small& small, int r, int g, int b) { return SmallPixel(small, std::vector<std::array<int, 3>>(16, {r, g, b})); };
  Check(of(plain, 0, 0, 0) == std::array<int, 3>{0, 0, 0} && of(plain, 1023, 1023, 1023) == std::array<int, 3>{255, 255, 255},
        "small: black and white of SDR");
  const auto red = of(plain, 1023, 0, 0);
  const auto some = of(plain, 700, 400, 200);
  const auto coded = [&plain](int code) { return static_cast<int>(SmallCoded(plain.light[static_cast<size_t>(code)]) * 255.0f + 0.5f); };
  Check(red[0] == 255 && red[1] <= 1 && red[2] <= 1 && std::abs(some[0] - coded(700)) <= 1 && std::abs(some[1] - coded(400)) <= 1 &&
            std::abs(some[2] - coded(200)) <= 1,
        "small: a red of BT.709 is that red, and any other of its colours");

  Signal hdr;
  hdr.transfer = Transfer::PQ;
  hdr.primaries = Primaries::BT2020;
  const Small small = SmallOf(hdr, 3840, 2160, 1000.0);
  int last = -1;
  bool up = true, grey = true;
  for (int c = 0; c < CODES; c += 3)
  {
    const auto p = of(small, c, c, c);
    up = up && p[0] >= last;
    last = p[0];
    grey = grey && std::abs(p[0] - p[1]) <= 1 && std::abs(p[1] - p[2]) <= 1;
  }
  Check(up && grey, "small: more light in HDR is never less, and grey stays grey");
  const int peak = of(small, CodeOfNits(hdr, 1000.0), CodeOfNits(hdr, 1000.0), CodeOfNits(hdr, 1000.0))[0];
  const int white = of(small, CodeOfNits(hdr, SMALL_WHITE), CodeOfNits(hdr, SMALL_WHITE), CodeOfNits(hdr, SMALL_WHITE))[0];
  Check(peak >= 254 && white < 250 && white > 200, "small: the peak of HDR is white, and what is under it is told from it");
  const float knee = small.knee;
  Check(SmallLight(knee, small.peak, knee * 0.5f) == knee * 0.5f &&
            std::abs((SmallLight(knee, small.peak, knee + 1e-3f) - knee) / 1e-3f - 1.0f) < 0.05f && SmallLight(knee, small.peak, small.peak) == 1.0f &&
            SmallLight(knee, small.peak, small.peak * 4.0f) == 1.0f,
        "small: below the knee as it is, on from there without a step, and nothing over the white");
  // half the samples black and half white: the light is averaged, not the codes
  std::vector<std::array<int, 3>> mixed(8, {0, 0, 0});
  mixed.resize(16, {1023, 1023, 1023});
  Check(std::abs(SmallPixel(plain, mixed)[0] - static_cast<int>(std::lround(SmallCoded(0.5f) * 255.0f))) <= 1, "small: light is what is averaged");
}

// What the page makes of the small picture, where a person points at it, is tried with these (tests/page): the white of
// it, the knee and the top that it is told, the light of a colour of the picture (cd/m2) and its pixel
void OfThePage(const char* file, bool write)
{
  Check(SmallPeakOf(0.0) == 1000.0 && SmallPeakOf(150.0) == 600.0 && SmallPeakOf(1500.0) == 1500.0 && SmallPeakOf(10000.0) == 4000.0,
        "small: the most that it leaves room for");
  Check(SmallTop(SMALL_WHITE) == 1.5 && SmallTop(SMALL_WHITE * 4) == 4.0, "small: and as so many times its white");
  std::ostringstream all;
  all.precision(9);
  for (const double limit : {0.0, 650.0, 2000.0, -1.0})
  {
    Signal s;
    s.primaries = Primaries::BT709;
    if (limit >= 0)
      s.transfer = Transfer::PQ;
    const double peak = SmallPeakOf(limit);
    const Small small = SmallOf(s, 3840, 2160, peak);
    const double white = s.Hdr() ? SMALL_WHITE : s.sdrWhite;
    for (const std::array<double, 3>& mixed : {std::array{1.0, 1.0, 1.0}, {1.0, 0.8, 0.6}, {0.5, 0.7, 1.0}})
      for (const double light : {0.0, 0.5, 5.0, 25.0, 100.0, 203.0, 400.0, 800.0, 1500.0})
      {
        if (light > (s.Hdr() ? peak : white))
          continue;
        std::array<int, 3> code{};
        std::array<double, 3> has{};
        for (size_t c = 0; c < 3; ++c)
        {
          code[c] = CodeOfNits(s, light * mixed[c]);
          has[c] = NitsOfCode(s, code[c]);
        }
        const auto p = SmallPixel(small, std::vector<std::array<int, 3>>(16, code));
        all << white << ' ' << (s.Hdr() ? SMALL_KNEE : 1.0) << ' ' << (s.Hdr() ? SmallTop(peak) : 1.0) << ' '
            << 0.2126 * has[0] + 0.7152 * has[1] + 0.0722 * has[2] << ' ' << p[0] << ' ' << p[1] << ' ' << p[2] << '\n';
      }
  }
  if (write)
    std::ofstream(file, std::ios::binary) << all.str();
  std::ifstream in(file, std::ios::binary);
  std::ostringstream was;
  was << in.rdbuf();
  Check(was.str() == all.str() && all.str().size() > 1000, "small: the pixels that the page is tried with are those of now");
}

//! What a screen of each shape shows of a frame, for the page to be held to the same: shapes.txt
void ShapesOfThePage(const char* file, bool write)
{
  using namespace KODI::WINDOWING::SCREEN_SHAPE;
  struct Box
  {
    int left = 0, top = 0, right = 0, bottom = 0;
  };
  struct Insets
  {
    float left = 0, top = 0, right = 0, bottom = 0;
  };
  struct Frame
  {
    int iWidth = 0, iHeight = 0, iSubtitles = 0;
    float fPixelRatio = 1.0f;
    Box Overscan;
    Insets guiInsets;
  };
  std::ostringstream all;
  for (const Frame& frame : {Frame{3840, 2160, 2085, 1.0f, {0, 0, 3840, 2160}, {}}, Frame{4096, 2160, 2085, 1.0f, {0, 0, 4096, 2160}, {}},
                             Frame{1920, 1080, 1040, 1.0f, {24, 12, 1900, 1070}, {}}})
    for (const int ratio : {0, 133, 185, 200, 235, 239, 276, 400})
      for (const int at : {0, 1, 2})
        for (const std::array<double, 4>& edge : {std::array{0.0, 0.0, 0.0, 0.0}, {3.5, 0.0, 0.0, 0.0}, {2.0, 5.0, 1.5, 1.5}, {15.0, 15.0, 0.0, 8.1}})
        {
          Frame seen = frame;
          Into(seen, ShapeOf(ratio, at, edge[0], edge[1], edge[2], edge[3]));
          all << ratio << ' ' << at << ' ' << edge[0] << ' ' << edge[1] << ' ' << edge[2] << ' ' << edge[3] << ' ' << frame.iWidth << ' '
              << frame.iHeight << ' ' << frame.Overscan.left << ' ' << frame.Overscan.top << ' ' << frame.Overscan.right << ' '
              << frame.Overscan.bottom << ' ' << seen.Overscan.left << ' ' << seen.Overscan.top << ' ' << seen.Overscan.right << ' '
              << seen.Overscan.bottom << '\n';
        }
  if (write)
    std::ofstream(file, std::ios::binary) << all.str();
  std::ifstream in(file, std::ios::binary);
  std::ostringstream was;
  was << in.rdbuf();
  Check(was.str() == all.str() && all.str().size() > 1000, "shape: those that the page is tried with are those of now");
}
} // namespace

// Usage: numbers_test <folder of the tests of the page: pixels.txt, shapes.txt> [write]
int main(int argc, char** argv)
{
  Histogram();
  Wave();
  Chart();
  Curve();
  Pictures();
  const std::string page = argc > 1 ? argv[1] : "";
  OfThePage((page + "/pixels.txt").c_str(), argc > 2);
  ShapesOfThePage((page + "/shapes.txt").c_str(), argc > 2);
  std::printf("%s: %d failed of %d\n", failed ? "FAILED" : "PASSED", failed, total);
  return failed ? 1 : 0;
}
