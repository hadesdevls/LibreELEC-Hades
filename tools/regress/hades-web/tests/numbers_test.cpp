/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
// What the video analyser gives a phone (HadesScopesNumbers.h): the graphs as numbers, and the picture small and in SDR.
// The counts are made as the shader makes them (AccumulateSample()), of pictures whose answer is known.
#include "HadesScopesDraw.h"
#include "HadesScopesFrames.h"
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
  Check(SmallOf(sdr, 1080, 1920, 0.0).height == 480 && SmallOf(sdr, 3840, 2, 0.0).height == 8 && SmallOf(sdr, 0, 0, 0.0).height == 8,
        "small: tall, flat or none");
  const Small large = SmallOf(sdr, 3840, 1608, 0.0, 1), whole = SmallOf(sdr, 3840, 1608, 0.0, 2), own = SmallOf(sdr, 1280, 536, 0.0, 9);
  Check(large.width == 960 && large.height == 402 && whole.width == 1440 && whole.height == 603 && own.width == 1280 && own.height == 536 &&
            SmallOf(sdr, 320, 240, 0.0, 2).width == 480,
        "small: in the size that is asked for, and no wider than the picture");
  Check(plain.taps == 4 && large.taps == 4 && whole.taps == 3 && own.taps == 1, "small: and no more samples than there are");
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

//! Where a picture is at its limit, a cell of 10 x 10 pixels each
void Clip()
{
  Signal s;
  Params p = ParamsOf(s, 1280, 720, 0.0);
  // the brightest in the first cell and in one of the last row, black in the second one, both in the third
  Counts counts(WORDS);
  for (int y = 0; y < p.height; ++y)
    for (int x = 0; x < p.width; ++x)
    {
      const int c = x * CLIP_COLUMNS / p.width, r = y * CLIP_ROWS / p.height;
      const bool first = x % 2 == 0;
      const int code = (r == 0 && c == 0) || (r == CLIP_ROWS - 1 && c == 5) || (r == 0 && c == 2 && first) ? 1023
                       : r == 0 && (c == 1 || c == 2)                                                         ? 0
                                                                                                              : 512;
      AccumulateSample(counts.data(), p, x, y, code, code, code);
    }
  const auto cells = ClipNumbers(counts.data(), p);
  const auto at = [&cells](int c, int r)
  {
    const int i = r * CLIP_COLUMNS + c;
    return static_cast<Clipped>(cells[static_cast<size_t>(i / 4)] >> (6 - i % 4 * 2) & 3);
  };
  int some = 0;
  for (int r = 0; r < CLIP_ROWS; ++r)
    for (int c = 0; c < CLIP_COLUMNS; ++c)
      some += at(c, r) != Clipped::NO;
  Check(cells.size() == static_cast<size_t>(CLIP_COLUMNS) * CLIP_ROWS / 4 && at(0, 0) == Clipped::HIGH && at(1, 0) == Clipped::LOW &&
            at(2, 0) == Clipped::HIGH && at(5, CLIP_ROWS - 1) == Clipped::HIGH && some == 4,
        "limit: the cells at it, those of the highlights before black, and no others");
  const Detail marks = DetailOf(counts.data(), p, nullptr, s);
  bool same = marks.any;
  for (int r = 0; r < DETAIL_ROWS; ++r)
    for (int c = 0; c < DETAIL_COLUMNS; ++c)
    {
      const Clipped here = at(c * CLIP_COLUMNS / DETAIL_COLUMNS, r * CLIP_ROWS / DETAIL_ROWS);
      same = same && marks.cells[static_cast<size_t>(r * DETAIL_COLUMNS + c)] ==
                         (here == Clipped::HIGH ? Cell::TOP : here == Clipped::LOW ? Cell::BLACK : Cell::CLEAR);
    }
  Check(same, "limit: the same ones that the TV draws");
}

//! What is lost of the detail of the film: said of the cells that the TV draws thick, but for those that are black
void Lost()
{
  Signal pq;
  pq.transfer = Transfer::PQ;
  pq.primaries = Primaries::BT2020;
  // stripes in the film: in a quarter of it all of one light on the screen, in another black, and the rest as they were
  const auto part = [](int x, int y) { return x < 640 ? (y < 360 ? 0 : 1) : 2; };
  const auto stripe = [](int x, int low, int high) { return x / 2 % 2 ? high : low; };
  const Params p = ParamsOf(pq, 1280, 720, 0.0);
  const Counts film = Picture(pq, 1280, 720, [&](int x, int y) { return Grey(part(x, y) == 1 ? stripe(x, 200, 260) : stripe(x, 700, 800)); });
  const Counts shown = Picture(pq, 1280, 720, [&](int x, int y)
                               { return Grey(part(x, y) == 0 ? 640 : part(x, y) == 1 ? 0 : stripe(x, 700, 800)); });
  const Detail detail = DetailOf(shown.data(), p, film.data(), pq);
  auto cells = ClipNumbers(shown.data(), p);
  const auto before = cells;
  const auto at = [](const std::vector<uint8_t>& of, int c, int r)
  { return static_cast<Clipped>(of[static_cast<size_t>((r * CLIP_COLUMNS + c) / 4)] >> (6 - c % 4 * 2) & 3); };
  AddLost(cells, detail);
  Check(std::abs(detail.lostPercent - 50.0) < 1.0 && at(cells, 20, 10) == Clipped::LOST && at(before, 20, 10) == Clipped::NO,
        "lost: detail that goes out as one light, where it is");
  Check(at(before, 20, 60) == Clipped::LOW && at(cells, 20, 60) == Clipped::LOW, "lost: what goes out black is still black");
  Check(at(cells, 100, 10) == Clipped::NO && at(cells, 100, 60) == Clipped::NO, "lost: and nothing where the detail is there");
  auto same = before;
  AddLost(same, DetailOf(shown.data(), p, nullptr, pq));
  Check(same == before, "lost: nothing is said of it where the film was not measured");
  std::vector<uint8_t> none;
  AddLost(none, detail);
  Check(none.empty(), "lost: nor where the display decides it");
  const Shares shares{true, 33.4, 33.2, 33.4, 0.0, 0.0}, most{true, 0.5, 0.0, 99.5, 0.0, 0.0};
  Check(shares.Written() == std::array{33.0, 34.0, 33.0} && most.Written() == std::array{1.0, 0.0, 99.0},
        "shares: as they are written, whole");
}

//! Who looks and how large, and what is done when it takes time from the film
void Sizes()
{
  constexpr int64_t S = 1000000;
  CSmallSize size;
  Check(!size.Now(0) && !size.Now(100 * S), "size: none where nobody looks");
  size.Ask(0, 100 * S);
  size.Ask(2, 101 * S);
  Check(size.Now(102 * S) == 2u && size.Now(103 * S + S / 2) == 2u && size.Now(104 * S) != 2u, "size: the largest that is looked at, while it is");
  size.Ask(0, 104 * S);
  size.Ask(7, 104 * S);
  Check(size.Now(105 * S) == 2u, "size: none is larger than the last");
  Check(!size.Costly(0, 105 * S) && size.Now(105 * S) == 2u, "size: the smallest is not what costs");
  Check(size.Costly(2, 105 * S) && size.Now(105 * S) == 1u && size.Costly(2, 105 * S) && size.Now(105 * S) == 1u,
        "size: too much, one less, and once for the same one");
  Check(size.Costly(1, 106 * S) && size.Now(106 * S) == 0u, "size: and still too much, the smallest");
  const auto after = [&size](int64_t seconds) { size.Ask(2, seconds * S); return size.Now(seconds * S).value_or(9); };
  // (the second time it rested twice as long)
  Check(after(106 + 119) == 0 && after(106 + 120) == 2, "size: tried again later");
  size.Costly(2, 230 * S);
  Check(after(230 + 239) == 1 && after(230 + 240) == 2, "size: and later still each time");
}

//! The light of the last pictures, one by one
void Frames()
{
  const auto word = [](const std::vector<uint8_t>& f, size_t i) { return f[2 * i] | f[2 * i + 1] << 8; };
  CLastPictures last;
  Check(last.Empty() && last.Coded().empty() && last.From() == 0.0, "last: none");
  for (int i = 0; i < 480; ++i)
    last.Add(100.0 + i / 24.0, {static_cast<float>(i), i % 2 ? -1.0f : 100.0f, 1000.0f});
  const auto all = last.Coded();
  Check(all.size() == 289 * CLastPictures::BYTES && std::abs(last.From() - (100.0 + 191 / 24.0)) < 1e-9, "last: those of 12 seconds, and no more");
  Check(word(all, 0) == 0 && word(all, 1) == CLastPictures::CodeOf(191.0f) && word(all, 2) == 65535 &&
            word(all, 3) == CLastPictures::CodeOf(1000.0f) && word(all, 4) == 42 && word(all, 4 * 288) == 12000 &&
            word(all, 4 * 288 + 1) == CLastPictures::CodeOf(479.0f),
        "last: when, the film, the screen and what the curve counts with; and what is not known");
  Check(CLastPictures::CodeOf(10000.0f) == 65534 && CLastPictures::CodeOf(1e6f) == 65534 && CLastPictures::CodeOf(0.0f) == 0 &&
            std::abs(CLastPictures::CodeOf(100.0f) / 65534.0 - 0.508078) < 1e-4 && CLastPictures::CodeOf(NAN) == 65535,
        "last: a light on the scale of ST 2084");
  Check(last.Coded(1.0).size() == 25 * CLastPictures::BYTES, "last: only the newest, for who has the others");
  last.Add(100.0 + 479 / 24.0, {5.0f, 5.0f, 5.0f});
  Check(last.Coded().size() == all.size() && word(last.Coded(), 4 * 288 + 1) == CLastPictures::CodeOf(5.0f), "last: the same one again takes its place");
  last.Add(110.0, {1.0f, 1.0f, 1.0f});
  Check(last.Coded().size() == CLastPictures::BYTES && last.From() == 110.0, "last: back in the film, from there");
  last.Add(112.0, {1.0f, 1.0f, 1.0f});
  Check(last.Coded().size() == CLastPictures::BYTES && last.From() == 112.0, "last: and on to another place");
  last.Add(NAN, {1.0f, 1.0f, 1.0f});
  for (int i = 0; i < 4000; ++i)
    last.Add(112.0 + i / 1000.0, {1.0f, 1.0f, 1.0f});
  Check(last.Coded().size() == CLastPictures::MOST * CLastPictures::BYTES, "last: never more than so many");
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

//! What the TV says of the light, and how far up it draws it: the page is held to the same (analysernumbers), light.txt
void LightOfThePage(const char* file)
{
  using enum Told;
  const auto named = [](const std::string& what, const std::string& where)
  {
    const bool up = what == "up";
    return what == "null"     ? NOTHING
           : what == "same"   ? SAME
           : what == "both"   ? CHANGES
           : where == "above" ? (up ? LIFTS_ABOVE : LOWERS_ABOVE)
           : where == "below" ? (up ? LIFTS_BELOW : LOWERS_BELOW)
           : where == "all"   ? (up ? LIFTS_ALL : LOWERS_ALL)
                              : (up ? LIFTS_SOME : LOWERS_SOME);
  };
  std::ifstream all(file);
  int steps = 0, curves = 0;
  for (std::string line; std::getline(all, line);)
  {
    std::istringstream in(line);
    std::string kind, what, where;
    in >> kind;
    if (kind == "step")
    {
      double light = 0.0, top = 0.0;
      in >> light >> top;
      ++steps;
      Check(AutoScale::StepFor(light, 0.0) == top, "light: how far up a scene is drawn: " + line);
      continue;
    }
    float from = 0.0f;
    std::array<float, 2> point;
    std::vector<std::array<float, 2>> curve;
    in >> what >> where >> from;
    while (in >> point[0] >> point[1])
      curve.push_back(point);
    ++curves;
    const Verdict told = VerdictOf(curve);
    Check(told.told == named(what, where) && std::abs(told.from - from) < 1e-3, "light: what became of it: " + line);
  }
  Check(steps == 12 && curves == 17, "light: every line of light.txt");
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

// Usage: numbers_test <folder of the tests of the page: pixels.txt, shapes.txt, light.txt> [write]
int main(int argc, char** argv)
{
  Histogram();
  Wave();
  Chart();
  Curve();
  Pictures();
  Clip();
  Lost();
  Sizes();
  Frames();
  const std::string page = argc > 1 ? argv[1] : "";
  OfThePage((page + "/pixels.txt").c_str(), argc > 2);
  ShapesOfThePage((page + "/shapes.txt").c_str(), argc > 2);
  LightOfThePage((page + "/light.txt").c_str());
  std::printf("%s: %d failed of %d\n", failed ? "FAILED" : "PASSED", failed, total);
  return failed ? 1 : 0;
}
