// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// scopes_test.cpp: the arithmetic of the video analyser and what it draws (HadesScopes.h and HadesScopesDraw.h in
// xbmc/cores/VideoPlayer/VideoRenderers of the Kodi tree) with pictures made here: the curves (PQ, HLG, SDR) at their known points, the weights of the
// primaries (a signal's own in its luminance), a grey ramp whose luminance comes back as its own codes, colour bars of SDR in limited range in the
// waveform, colours of BT.709, P3 and BT.2020 where the CIE chart has them, the highlights at the output's limit
// and the shadows at black (the marks and their parts), the numbers of a pass, Y'CbCr of the input to R'G'B', the
// grid of samples of a picture, the black bars that count nowhere, and the cadence: at most four passes a
// second, one a second in pause (whatever the GPU), none for a second after a late frame, lighter and then rarer when late or costly,
// stopped where late frames keep following the lightest passes. (3.0) What is drawn against what was measured: the scale
// that follows the scene, the lines against the curve that the picture was made with, a silhouette that ends where the
// light does, the waveform's rows, the cells of the chart and how much is inside each gamut, the shadows and the
// highlights by the peak of the mastering, what loses detail (and what only reaches the top), and the film by the
// second. Each both ways: with what it looks for, and without it. Prints a line per failed check, PASSED or
// FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/HadesScopesDraw.h"
#include "cores/VideoPlayer/VideoRenderers/HadesScopesRoom.h"

#include <cstdio>
#include <random>
#include <vector>

using namespace HADES_SCOPES;

static int failed = 0;
static void expect(bool ok, const char* what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what);
    ++failed;
  }
}
static bool near(double a, double b, double tolerance)
{
  return std::abs(a - b) <= tolerance;
}

// a grid of samples: f(x, y) gives the three codes
template<typename F>
static std::vector<uint32_t> Count(const Params& p, F f)
{
  std::vector<uint16_t> rgb(static_cast<size_t>(p.width) * p.height * 3);
  for (int y = 0; y < p.height; ++y)
    for (int x = 0; x < p.width; ++x)
    {
      const std::array<int, 3> c = f(x, y);
      for (int i = 0; i < 3; ++i)
        rgb[(static_cast<size_t>(y) * p.width + x) * 3 + i] = static_cast<uint16_t>(c[i]);
    }
  std::vector<uint32_t> acc(WORDS, 0);
  Accumulate(acc.data(), p, rgb.data());
  return acc;
}

static void Curves()
{
  expect(near(NitsToPq(100.0), 0.508078, 2e-5), "PQ: 100 cd/m2 is 0.5081");
  expect(near(NitsToPq(1000.0), 0.751827, 2e-5), "PQ: 1000 cd/m2 is 0.7518");
  expect(near(NitsToPq(10000.0), 1.0, 1e-9), "PQ: 10000 cd/m2 is 1");
  for (double n : {0.01, 1.0, 100.0, 203.0, 1000.0, 4000.0, 10000.0})
    expect(near(PqToNits(NitsToPq(n)), n, n * 1e-6), "PQ there and back");
  expect(near(SceneToHlg(1.0 / 12.0), 0.5, 1e-9), "HLG: 1/12 of the scene is 0.5");
  expect(near(SceneToHlg(1.0), 1.0, 1e-6), "HLG: all of it is 1");
  Signal hlg;
  hlg.transfer = Transfer::HLG;
  expect(near(NitsOfLinear(hlg, HlgToScene(0.75)), 203.0, 0.5), "HLG: 75 % is 203 cd/m2 on a 1000 cd/m2 display");
  Signal sdr;
  sdr.limited = true;
  expect(IreOfCode(sdr, 940) == 100.0 && IreOfCode(sdr, 64) == 0.0, "SDR limited: 940 is 100 IRE, 64 is 0");
  expect(near(NitsOfCode(sdr, 940), 100.0, 1e-9), "SDR: white is 100 cd/m2");
  const auto w709 = LuminanceWeights(Primaries::BT709);
  const auto w2020 = LuminanceWeights(Primaries::BT2020);
  expect(near(w709[0], 0.2126, 1e-4) && near(w709[1], 0.7152, 1e-4) && near(w709[2], 0.0722, 1e-4),
         "BT.709 weights 0.2126 0.7152 0.0722");
  expect(near(w2020[0], 0.2627, 1e-4) && near(w2020[1], 0.6780, 1e-4) && near(w2020[2], 0.0593, 1e-4),
         "BT.2020 weights 0.2627 0.6780 0.0593");
}

// the luminance of a signal by the weights of its own primaries: pure green of BT.2020 (PQ, 1000 cd/m2) counts at
// 0.6780 of its light, where BT.709's weight (0.7152) gives a code about six higher
static void WeightsOfTheSignal()
{
  Signal s;
  s.transfer = Transfer::PQ;
  s.primaries = Primaries::BT2020;
  const Params p = ParamsOf(s, 1, 4, 0.0);
  const int green = CodeOfNits(s, 1000.0);
  const auto acc = Count(p, [green](int, int) { return std::array<int, 3>{0, green, 0}; });
  const int want = CodeOfNits(s, 678.0), of709 = CodeOfNits(s, 715.2);
  expect(of709 - want >= 4, "BT.2020's weight of green and BT.709's: codes apart");
  expect(acc[OFF_HIST_Y + want - 1] + acc[OFF_HIST_Y + want] + acc[OFF_HIST_Y + want + 1] == acc[W_TOTAL] &&
             acc[W_TOTAL] > 0,
         "pure green of BT.2020: its luminance by BT.2020's weights");
}

static void GreyRamp()
{
  for (Transfer tr : {Transfer::PQ, Transfer::HLG, Transfer::SDR})
    for (bool limited : {false, true})
    {
      Signal s;
      s.transfer = tr;
      s.primaries = tr == Transfer::SDR ? Primaries::BT709 : Primaries::BT2020;
      s.limited = limited;
      const Params p = ParamsOf(s, 4, 64, 0.0);
      // column x: code x (0-1023)
      const auto acc = Count(p, [](int x, int) { return std::array<int, 3>{x, x, x}; });
      bool same = true;
      for (int c = 0; c < CODES; ++c)
        same = same && acc[OFF_HIST_MAX + c] == 64u &&
               (acc[OFF_HIST_Y + c] == 64u ||
                // (codes at or below black, at or above white: one light each, counted at black's code or white's)
                (limited && (c <= 64 || c >= 940)));
      if (limited)
        same = same && acc[OFF_HIST_Y + 64] == 65u * 64u && acc[OFF_HIST_Y + 940] == 84u * 64u;
      expect(same, "a grey comes back as its own code in the luminance");
      expect(acc[W_TOTAL] == 1024u * 64u, "every sample counted");
      expect(acc[W_MAX_CODE] == 1023u && 1023 - acc[W_MIN_CODE_INV] == 0u, "the greatest and the least code");
    }
}

static void Bars()
{
  Signal s;
  s.limited = true;
  const Params p = ParamsOf(s, 2, 36, 0.0);
  // 75 % bars of SDR: white, yellow, cyan, green, magenta, red, blue, black, 64 columns of samples each
  const int hi = CodeOfNorm(s, 0.75), lo = 64;
  const std::array<std::array<int, 3>, 8> bars = {{{hi, hi, hi}, {hi, hi, lo}, {lo, hi, hi}, {lo, hi, lo},
                                                   {hi, lo, hi}, {hi, lo, lo}, {lo, lo, hi}, {lo, lo, lo}}};
  const auto acc = Count(p, [&](int x, int) { return bars[x / 64]; });
  const auto wave = [&](int plane, int column, int level)
  { return WaveCount(acc.data(), plane, column, level); };
  bool parade = true;
  for (int column = 0; column < WAVE_COLUMNS; ++column)
  {
    const auto& b = bars[column / 32];
    for (int plane = 1; plane <= 3; ++plane)
      parade = parade && wave(plane, column, b[plane - 1] >> 2) == 2u * 36u;
  }
  expect(parade, "the parade: each bar's R, G and B at their levels, every sample of the column");
  expect(wave(0, 0, hi >> 2) == 72u, "the luminance of the white bar at 75 %");
  expect(wave(0, 255, 64 >> 2) == 72u, "the luminance of the black bar at black");
  const int yellow = CodeOfLinear(p.table, p.weights[0] * p.table[hi] + p.weights[1] * p.table[hi] + p.weights[2] * p.table[lo],
                                  p.black, p.white);
  expect(wave(0, 40, yellow >> 2) == 72u && yellow < hi && yellow > CodeOfNorm(s, 0.6),
         "the luminance of yellow below white's, above 60 %");
  Image img;
  Scale scale;
  scale.percent = true;
  constexpr int height = 200;
  // (the row of a light, and the pixels of a column that have something)
  const auto row = [&](int code) { return static_cast<int>((1.0 - scale.OfCode(s, (code >> 2) * 4)) * height) - 1; };
  const auto lit = [&](int x)
  {
    int n = 0;
    for (int y = 0; y < height; ++y)
      n += (img.Get(x, y) >> 24) != 0;
    return n;
  };
  const auto near3 = [](uint32_t c, int r, int g, int b)
  {
    return std::abs(static_cast<int>(c >> 16 & 255) - r) <= 3 && std::abs(static_cast<int>(c >> 8 & 255) - g) <= 3 &&
           std::abs(static_cast<int>(c & 255) - b) <= 3;
  };
  DrawWave(img, acc.data(), s, scale, WaveMode::LUMA, height);
  expect(img.width == WAVE_COLUMNS && (img.Get(10, row(hi)) >> 24) > 0x80 && near3(img.Get(10, row(hi)), 247, 246, 242) &&
             lit(10) <= 3,
         "the wave of the light: the white bar at 75 %, and nowhere else");
  expect((img.Get(250, height - 1) >> 24) > 0x80 && lit(250) == 1, "the wave of the light: the black bar at the foot");
  DrawWave(img, acc.data(), s, scale, WaveMode::PARADE, height);
  expect(img.width == 4 * STRIP_COLUMNS, "apart: the light, red, green and blue, side by side");
  // (the red bar, columns 80 to 95 of 128: up in the red strip, down in the green and in the blue one)
  expect(near3(img.Get(STRIP_COLUMNS + 88, row(hi)), 255, 112, 98) && lit(STRIP_COLUMNS + 88) <= 3 &&
             (img.Get(2 * STRIP_COLUMNS + 88, row(hi)) >> 24) == 0 &&
             (img.Get(2 * STRIP_COLUMNS + 88, height - 1) >> 24) > 0x80 && (img.Get(3 * STRIP_COLUMNS + 88, row(hi)) >> 24) == 0,
         "apart: red has its bar in the strip of red alone");
  expect(near3(img.Get(3 * STRIP_COLUMNS + 104, row(hi)), 112, 158, 255), "apart: blue in the strip of blue");
  DrawWave(img, acc.data(), s, scale, WaveMode::RGB, height);
  const uint32_t white = img.Get(10, row(hi));
  expect(std::min({white >> 16 & 255, white >> 8 & 255, white & 255}) > 170 && near3(img.Get(176, row(hi)), 255, 112, 98),
         "together: where the three are, near white; where red alone is, red");
}

static int ChartCell(const std::vector<uint32_t>& acc, double x, double y, int around)
{
  const int bx = static_cast<int>(x / CIE_X_SPAN * CIE_BINS), by = static_cast<int>(y / CIE_Y_SPAN * CIE_BINS);
  int n = 0;
  for (int j = by - around; j <= by + around; ++j)
    for (int i = bx - around; i <= bx + around; ++i)
      if (i >= 0 && j >= 0 && i < CIE_BINS && j < CIE_BINS)
        n += static_cast<int>(acc[OFF_CIE + j * CIE_BINS + i]);
  return n;
}

static void Chart()
{
  Signal s;
  s.transfer = Transfer::PQ;
  s.primaries = Primaries::BT2020;
  const Params p = ParamsOf(s, 1, 64, 0.0);
  const int lit = CodeOfNits(s, 100.0);
  // left half: BT.2020's green; right half: BT.709's green, carried in BT.2020
  Mat3 to2020{};
  Invert(RgbToXyz(Primaries::BT2020), to2020);
  const Mat3 from709 = RgbToXyz(Primaries::BT709);
  std::array<double, 3> g709{};
  for (int i = 0; i < 3; ++i)
    g709[i] = to2020[i * 3] * from709[1] + to2020[i * 3 + 1] * from709[4] + to2020[i * 3 + 2] * from709[7];
  std::array<int, 3> g709codes{};
  for (int i = 0; i < 3; ++i)
    g709codes[i] = CodeOfNits(s, 100.0 * std::max(g709[i], 0.0));
  const auto acc = Count(p,
                         [&](int x, int)
                         {
                           if (x < 128)
                             return std::array<int, 3>{0, lit, 0};
                           return g709codes;
                         });
  expect(acc[W_CIE_TOTAL] == 64u * 256u / CIE_EVERY, "one sample in 8 to the chart");
  const int at2020 = ChartCell(acc, 0.170, 0.797, 1);
  const int at709 = ChartCell(acc, 0.300, 0.600, 1);
  expect(at2020 == 64 * 128 / 8, "BT.2020's green where BT.2020 has it");
  expect(at709 == 64 * 128 / 8, "BT.709's green where BT.709 has it");
  const auto dark = Count(p, [](int, int) { return std::array<int, 3>{1, 1, 1}; });
  expect(dark[W_CIE_TOTAL] == 0u, "the near-black left out of the chart");
  Image img;
  DrawCells(img, acc.data(), nullptr);
  int all = 0;
  for (const uint32_t pixel : img.pixels)
    all += (pixel >> 24) != 0;
  const auto dot = [&](double x, double y)
  {
    int n = 0;
    for (int j = -1; j <= 1; ++j)
      for (int i = -1; i <= 1; ++i)
        n += (img.Get(static_cast<int>(x / CIE_X_SPAN * CIE_BINS) + i, CIE_BINS - 1 - static_cast<int>(y / CIE_Y_SPAN * CIE_BINS) + j) >> 24) != 0;
    return n;
  };
  expect(dot(0.170, 0.797) >= 1 && dot(0.300, 0.600) >= 1 && all == dot(0.170, 0.797) + dot(0.300, 0.600),
         "the chart: cells where the samples are, none elsewhere");
  // half of the picture is BT.2020's green, which no other gamut has; the other half is in all of them
  expect(near(InsidePercent(acc.data(), Primaries::BT709), 50.0, 1e-9) &&
             near(InsidePercent(acc.data(), Primaries::P3D65), 50.0, 1e-9) &&
             near(InsidePercent(acc.data(), Primaries::BT2020), 100.0, 1e-9),
         "how much is inside each gamut");
  expect(InsidePercent(dark.data(), Primaries::BT709) == -1.0, "a picture without colour is not said to be inside any");
  // a colour of the film that does not go out is there too, in grey
  DrawCells(img, dark.data(), acc.data());
  expect((img.Get(static_cast<int>(0.170 / CIE_X_SPAN * CIE_BINS), CIE_BINS - 1 - static_cast<int>(0.797 / CIE_Y_SPAN * CIE_BINS)) &
          0xFFFFFF) == 0xA9B4C8,
         "the chart: a colour that only the film has");
  // the names of the triangles, in the places that the window gives the chart and at 4K too
  for (const auto& [width, height, named] :
       {std::tuple{440, 360, std::array{true, true, true}}, {440, 376, std::array{true, true, true}},
        {240, 168, std::array{true, true, false}}, {330, 208, std::array{false, true, false}}})
    for (const int times : {1, 2})
    {
      const double tall = 14.0 * times;
      Mask mask;
      mask.Reset(width * times, height * times);
      DrawChartFrame(mask, std::max(1.4, height * times / 190.0), named, tall);
      const ChartPlace at(mask.width, mask.height);
      double before = -tall, ends = 0.0;
      for (const size_t t : {2u, 1u, 0u})
      {
        const NamePlace name = NameOf(at, t, named, tall);
        if (!named[t])
        {
          expect(mask.cover[static_cast<size_t>(name.y) * mask.width + static_cast<size_t>(name.to - 1.0)] == 0,
                 "no line to a name that is not there");
          continue;
        }
        int under = 0, line = 0, far = 0;
        for (int y = static_cast<int>(name.y - tall / 2.0); y < name.y + tall / 2.0; ++y)
          for (int x = static_cast<int>(name.name); x < std::min(name.name + 5.0 * tall, 1.0 * mask.width); ++x)
            under += mask.cover[static_cast<size_t>(y) * mask.width + x] > 0;
        for (int x = static_cast<int>(name.from) + 1; x < static_cast<int>(name.to); ++x, ++far)
          line += mask.cover[static_cast<size_t>(name.y) * mask.width + x] > 60;
        const auto c = ChromaticitiesOf(TRIANGLES[t].gamut);
        expect(under == 0, "the chart: a name with nothing under it");
        expect(far >= 0.3 * tall && line == far && name.name + TRIANGLES[t].letters * tall < mask.width, "the chart: a line to it, and room for it");
        expect(name.from - at.X(c[2]) < 0.5 * tall && near(name.y, at.Y(c[3]), 1e-9) && name.y - before >= 1.1 * tall &&
                   (name.y - before >= 1.6 * tall || name.name >= ends + 0.3 * tall),
               "the chart: beside the corner that it is of, and clear of the one above");
        before = name.y;
        ends = name.name + (TRIANGLES[t].letters + 20.0 / 14.0) * tall; // (with the dot of the display after it)
      }
    }
  // which of them a display is: by all of its corners, as its block gives them (in steps of 1/256)
  const auto declared = [](Primaries gamut, size_t moved = 6, double by = 0.0)
  {
    const auto c = ChromaticitiesOf(gamut);
    std::array<double, 6> xy{};
    for (size_t i = 0; i < 6; ++i)
      xy[i] = std::floor(c[i] * 256.0) / 256.0 + (i == moved ? by : 0.0);
    return xy;
  };
  expect(TriangleOf(declared(Primaries::BT709)) == 0 && TriangleOf(declared(Primaries::P3D65)) == 1 &&
             TriangleOf(declared(Primaries::BT2020)) == 2,
         "a display that is one of the three");
  expect(TriangleOf({}) == -1 && TriangleOf(declared(Primaries::P3D65, 0, 0.03)) == -1 &&
             TriangleOf(declared(Primaries::P3D65, 3, -0.03)) == -1 && TriangleOf(declared(Primaries::P3D65, 5, 0.03)) == -1,
         "a display that is none of them, or does not say");
}

static void Clipping()
{
  Signal s;
  s.transfer = Transfer::PQ;
  s.primaries = Primaries::BT2020;
  const Params p = ParamsOf(s, 2, 72, 1000.0);
  expect(p.highCode == CodeOfNits(s, 1000.0), "the limit of the highlights at the display's 1000 cd/m2");
  // the top left quarter at 4000 cd/m2 (above the limit), the bottom right quarter black, the rest 100 cd/m2
  const int over = CodeOfNits(s, 4000.0), mid = CodeOfNits(s, 100.0);
  const auto acc = Count(p,
                         [&](int x, int y)
                         {
                           if (x < 256 && y < 36)
                             return std::array<int, 3>{over, over, over};
                           if (x >= 256 && y >= 36)
                             return std::array<int, 3>{0, 0, 0};
                           return std::array<int, 3>{mid, mid, mid};
                         });
  const Stats st = StatsOf(acc.data(), s);
  expect(near(st.highPercent, 25.0, 1e-9) && near(st.lowPercent, 25.0, 1e-9), "a quarter at the limit, a quarter black");
  expect(near(st.peakNits, 4000.0, 40.0), "the peak 4000 cd/m2");
  expect(near(st.averageNits, (4000.0 + 2 * 100.0) / 4.0, 15.0), "the average of the brightest channel");
  Signal hlg;
  hlg.transfer = Transfer::HLG;
  const Params ph = ParamsOf(hlg, 1, 8, 1000.0);
  const int ref = CodeOfNorm(hlg, 0.75);
  const auto ha = Count(ph, [&](int, int) { return std::array<int, 3>{ref, ref, ref}; });
  expect(near(StatsOf(ha.data(), hlg).peakNits, 203.0, 2.0), "HLG: 75 % reads 203 cd/m2");
  expect(ph.highCode == 1023, "HLG: the limit at the top of the signal");
}

static void Input()
{
  YcbcrFormat f10{10, false, Matrix::BT2020};
  expect(RgbCodesOfYcbcr(f10, 940, 512, 512) == std::array<int, 3>{1023, 1023, 1023}, "10-bit limited white");
  expect(RgbCodesOfYcbcr(f10, 64, 512, 512) == std::array<int, 3>{0, 0, 0}, "10-bit limited black");
  YcbcrFormat f8{8, false, Matrix::BT709};
  const auto red = RgbCodesOfYcbcr(f8, 63, 102, 240);
  expect(red[0] >= 1015 && red[1] <= 8 && red[2] <= 8, "8-bit BT.709 red");
  YcbcrFormat full{8, true, Matrix::BT601};
  expect(RgbCodesOfYcbcr(full, 255, 128, 128)[1] == 1023, "8-bit full white");
  expect(MaxDensityFor(3840) == 15 && RowsFor(15, 3840, 2160) == 2160 && RowsFor(8, 3840, 2160) == 1152 &&
             MaxDensityFor(1920) == 7,
         "4K: every pixel of it (3.0.1)");
  expect(MaxDensityFor(1920) == 7 && RowsFor(7, 1920, 1080) == 1008, "1080p: 1792 x 1008 samples");
  expect(MaxDensityFor(720) == 2 && RowsFor(2, 1920, 800) == 213, "a wide picture keeps its shape");
}

// (3.0) the black bars of a film count nowhere, however much of the picture they are
static void BarsCountNowhere()
{
  Signal s;
  s.transfer = Transfer::PQ;
  s.primaries = Primaries::BT2020;
  Params p = ParamsOf(s, 2, 144, 1000.0);
  const int lit = CodeOfNits(s, 100.0);
  const auto picture = [&](int, int y) { return y < 18 || y >= 126 ? std::array<int, 3>{0, 0, 0} : std::array<int, 3>{lit, lit, lit}; };
  const auto whole = Count(p, picture);
  p.clipFirst = 18;
  p.clipEnd = 126;
  const auto acc = Count(p, picture);
  expect(whole[OFF_HIST_MAX] == 36u * 512u && near(StatsOf(whole.data(), s).averageNits, 75.0, 1.0),
         "bars that nobody knows of count as black");
  const Stats st = StatsOf(acc.data(), s);
  expect(acc[W_TOTAL] == 108u * 512u && acc[OFF_HIST_MAX] == 0u && acc[OFF_HIST_Y] == 0u &&
             near(st.averageNits, 100.0, 1.0) && st.lowPercent == 0.0,
         "bars: not in the figures");
  uint32_t wave = 0;
  for (int column = 0; column < WAVE_COLUMNS; ++column)
    wave += WaveCount(acc.data(), 0, column, 0);
  expect(wave == 0u, "bars: not in the waveform");
  expect(SpanOf(acc.data(), 0, 0).second < 0 || SpanOf(acc.data(), 0, 0).first == lit, "bars: not in what may lose detail");
}

static void TheScale()
{
  Signal pq, sdr;
  pq.transfer = Transfer::PQ;
  Scale scale;
  scale.topNits = 1000.0;
  expect(near(scale.Of(pq, 1000.0), 1.0, 1e-9) && near(scale.Of(pq, 0.0), 0.0, 1e-6) && scale.Of(pq, 4000.0) == 1.0,
         "the scale: from black to its top");
  for (const double nits : {0.1, 5.0, 170.0, 640.0})
    expect(near(scale.At(scale.Of(pq, nits)), nits, nits * 1e-6), "the scale: there and back");
  Scale percent;
  percent.percent = true;
  expect(near(percent.Of(sdr, NitsOfLinear(sdr, LinearOfNorm(sdr, 0.75))), 0.75, 1e-6) && percent.At(0.75) == 75.0,
         "the scale of SDR: percent of its signal");
  expect(AutoScale::StepFor(90.0, 0.0) == 100.0 && AutoScale::StepFor(101.0, 0.0) == 200.0 &&
             AutoScale::StepFor(1000.0, 0.0) == 1000.0 && AutoScale::StepFor(1001.0, 0.0) == 2000.0 &&
             AutoScale::StepFor(9999.0, 0.0) == 10000.0,
         "the steps: the least that has room");
  expect(AutoScale::StepFor(0.0, 640.0) == 10.0 && AutoScale::StepFor(4.9, 640.0) == 10.0 &&
             AutoScale::StepFor(5.0, 640.0) == 100.0 && AutoScale::StepFor(4.0, 7.0) == 10.0 && AutoScale::StepFor(60.0, 80.0) == 100.0,
         "a scene with nothing over 5 has a scale of 10; no display is a step under 100");
  expect(AutoScale::StepFor(500.0, 640.0) == 640.0 && AutoScale::StepFor(700.0, 640.0) == 1000.0 &&
             AutoScale::StepFor(300.0, 640.0) == 400.0,
         "the peak of the display is a step too, where it is the least with room");
  AutoScale a;
  expect(a.Take(90.0, 640.0, 0.0) == 100.0 && a.Take(3000.0, 640.0, 0.25) == 4000.0, "up at once");
  expect(a.Take(90.0, 640.0, 1.0) == 4000.0 && a.Take(90.0, 640.0, 6.9) == 4000.0, "down: not before six seconds");
  expect(a.Take(3500.0, 640.0, 7.0) == 4000.0 && a.Take(90.0, 640.0, 7.5) == 4000.0 && a.Take(90.0, 640.0, 13.0) == 4000.0,
         "down: a light that needs it starts the six seconds again");
  expect(a.Take(90.0, 640.0, 13.6) == 2000.0 && a.Take(90.0, 640.0, 14.0) == 2000.0 && a.Take(90.0, 640.0, 19.7) == 1000.0 &&
             a.Take(90.0, 640.0, 25.8) == 640.0 && a.Take(90.0, 640.0, 31.9) == 400.0 && a.Take(90.0, 640.0, 38.0) == 200.0 &&
             a.Take(90.0, 640.0, 44.1) == 100.0 && a.Take(90.0, 640.0, 60.0) == 100.0,
         "down: a step at a time, by the display's peak too");
  expect(a.Take(2.0, 80.0, 61.0) == 100.0 && a.Take(2.0, 80.0, 67.1) == 10.0 && a.Take(6.0, 80.0, 67.3) == 100.0,
         "down to that of a dim scene, and up at once");
}

static double Knee(double nits)
{
  return nits <= 170.0 ? nits : 170.0 + (640.0 - 170.0) * (1.0 - std::exp(-(nits - 170.0) / (640.0 - 170.0)));
}

//! A ramp of greys in the light of the scale, from black to most, as the film has it and as map makes it
template<typename F>
static std::pair<std::vector<uint32_t>, std::vector<uint32_t>> Mapped(const Signal& s, double most, F map)
{
  const Params p = ParamsOf(s, 4, 64, 640.0);
  const auto nits = [&](int x) { return PqToNits(NitsToPq(most) * x / 1023.0); };
  const auto grey = [&](double n) { const int c = CodeOfNits(s, n); return std::array<int, 3>{c, c, c}; };
  return {Count(p, [&](int x, int) { return grey(nits(x)); }), Count(p, [&](int x, int) { return grey(map(nits(x))); })};
}

static void WhereEachLightGoes()
{
  Signal s;
  s.transfer = Transfer::PQ;
  s.primaries = Primaries::BT2020;
  Scale scale;
  scale.topNits = 1000.0;
  const auto linesOf = [&](const auto& two) {
    return LinesOf(CurveNumbers(two.first.data(), s, two.second.data(), s), two.first.data(), s, s, scale);
  };
  const auto saysOf = [&](const auto& two) { return VerdictOf(CurveNumbers(two.first.data(), s, two.second.data(), s)); };
  {
    const auto lines = linesOf(Mapped(s, 1000.0, Knee));
    bool right = lines.size() >= 45, moved = true;
    for (const Line& line : lines)
    {
      const double wanted = scale.Of(s, Knee(scale.At(line.from)));
      right = right && near(line.to, wanted, 0.006);
      moved = moved && (std::abs(line.from - wanted) > MOVED + 0.006 ? line.moved
                                                                     : std::abs(line.from - wanted) > MOVED - 0.006 || !line.moved);
    }
    expect(right, "each line ends where the curve takes its light");
    expect(moved, "the lines that move are those that the curve moves");
    const Verdict v = saysOf(Mapped(s, 1000.0, Knee));
    // (the light where the curve has just moved it as much as anybody can tell: 4 % or so)
    double wanted = 170.0;
    while (NitsToPq(wanted) - NitsToPq(Knee(wanted)) < 0.005)
      wanted += 0.1;
    expect(v.told == Told::LOWERS_ABOVE && near(v.from, wanted, 0.08 * wanted), "what is above some light is lowered: that light");
  }
  {
    const auto lines = linesOf(Mapped(s, 1000.0, [](double n) { return n; }));
    bool straight = lines.size() >= 45;
    for (const Line& line : lines)
      straight = straight && !line.moved && near(line.to, line.from, 0.004);
    expect(straight && saysOf(Mapped(s, 1000.0, [](double n) { return n; })).told == Told::SAME,
           "nothing done: every line straight, and said so");
    expect(saysOf(Mapped(s, 1000.0, [](double n) { return n * 0.98; })).told == Told::SAME &&
               saysOf(Mapped(s, 1000.0, [](double n) { return n * 0.88; })).told != Told::SAME,
           "a fiftieth less of light is nothing that anybody sees; an eighth less is");
    const auto moving = [&](double part)
    {
      const auto some = linesOf(Mapped(s, 1000.0, [part](double n) { return n * part; }));
      return std::pair{std::ranges::count_if(some, &Line::moved), std::ssize(some)};
    };
    expect(moving(0.98).first == 0 && moving(0.8).first * 10 > moving(0.8).second * 9 && moving(0.8).second >= 45,
           "and so are its lines: none moves for a fiftieth, nearly all for a fifth");
  }
  {
    const auto lines = linesOf(Mapped(s, 100.0, [](double n) { return n; }));
    bool none = !lines.empty();
    for (const Line& line : lines)
      none = none && scale.At(line.from) <= 115.0;
    expect(none, "no line for a light that the picture does not have");
    const std::vector<uint32_t> nothing(WORDS, 0);
    expect(LinesOf({}, nothing.data(), s, s, scale).empty() && VerdictOf({}).told == Told::NOTHING,
           "nothing measured of the film: no line and nothing said");
  }
  expect(saysOf(Mapped(s, 1000.0, [](double n) { return n * 0.6; })).told == Told::LOWERS_ALL, "all of it lowered");
  // (the page of a phone says the same of the same numbers: hades-web/tests/page/light.txt)
  const auto said = [](const std::vector<std::array<float, 2>>& all, Told told, double from = 0.0)
  {
    const Verdict is = VerdictOf(all);
    return is.told == told && near(is.from, from, 1e-3);
  };
  expect(said({{1, 1}, {10, 10}, {50, 50}, {100, 140}, {200, 320}}, Told::LIFTS_ABOVE, 50.0) &&
             said({{1, 1.5}, {5, 7}, {20, 20}, {100, 100}, {500, 500}}, Told::LIFTS_BELOW, 20.0) &&
             said({{1, .6}, {5, 3}, {20, 20}, {100, 100}}, Told::LOWERS_BELOW, 20.0) &&
             said({{1, 2}, {10, 15}, {100, 130}, {300, 380}}, Told::LIFTS_ALL) &&
             said({{1, .5}, {10, 7}, {100, 70}, {300, 180}}, Told::LOWERS_ALL) &&
             said({{1, 1.5}, {10, 12}, {100, 100}, {500, 400}}, Told::CHANGES) &&
             // (black stays, as it always does: all of the light that there is moves)
             said({{0, 0}, {1008, 100}}, Told::LOWERS_ALL) && said({{0, 0}, {.01, .01}}, Told::NOTHING),
         "each of the things that it can say");
  expect(said({{1, 1}, {5, 5}, {20, 30}, {50, 70}, {100, 100}, {500, 500}}, Told::LIFTS_SOME) &&
             said({{1, 1}, {5, 5}, {20, 12}, {50, 30}, {100, 100}, {500, 500}}, Told::LOWERS_SOME),
         "that some goes up and some down is said only where there is some of each");
  {
    Stats film, shown;
    film.peakNits = 1536.0;
    film.averageNits = 243.0;
    shown.peakNits = 1509.0; // (two codes less: as 8 bits round it)
    shown.averageNits = 180.0;
    Settle(film, shown);
    expect(shown.peakNits == 1536.0 && shown.averageNits == 180.0,
           "a picture that goes out as it came has the figures of the film, but for what is not the same");
  }
  SteadyVerdict steady;
  expect(steady.Take({Told::LOWERS_ABOVE, 171.3}, 0.0).from == 170.0 &&
             steady.Take({Told::LOWERS_ABOVE, 182.0}, 1.0).from == 170.0 &&
             steady.Take({Told::LOWERS_ABOVE, 204.0}, 2.0).from == 200.0,
         "two figures, and a light that is about the same stays as it was said");
  // (3.0.1) by the clock, as many passes as there are in it: one of 24 a second is said no sooner than one of 4
  const auto saidAfter = [](double each, bool flickers)
  {
    SteadyVerdict v;
    double t = 0.0;
    v.Take({Told::LOWERS_ABOVE, 100.0}, t);
    for (int i = 0; i < 1000; ++i)
      if (v.Take({flickers && i % 8 == 7 ? Told::LOWERS_ABOVE : Told::NOTHING, 100.0}, t += each).told == Told::NOTHING)
        return t;
    return -1.0;
  };
  expect(near(saidAfter(1.0 / 24, false), SteadyVerdict::HOLD_S, 0.09) && near(saidAfter(0.25, false), 1.0, 0.01) &&
             saidAfter(1.0 / 24, true) < 0.0,
         "another thing is said once it has been so for a moment, whatever comes between");
  // drawn: from the film's place on the first row to the display's on the last
  Mask moves, stays;
  moves.Reset(1000, 60);
  stays.Reset(1000, 1);
  DrawLines(moves, stays, {{0.5, 0.3, true}, {0.8, 0.8, false}}, 2.0);
  const auto ink = [](const Mask& mask, int y, int from, int to)
  {
    int sum = 0;
    for (int x = from; x < to; ++x)
      sum += mask.At(x, y);
    return sum;
  };
  expect(ink(moves, 0, 495, 505) > 400 && ink(moves, 0, 0, 1000) == ink(moves, 0, 495, 505) && ink(moves, 59, 295, 305) > 400 &&
             ink(moves, 59, 0, 1000) == ink(moves, 59, 295, 305) && ink(moves, 30, 390, 410) > 400,
         "a line that moves: drawn from one to the other");
  expect(ink(stays, 0, 795, 805) > 400 && ink(stays, 0, 0, 1000) == ink(stays, 0, 795, 805), "a line that stays: where it is");
  // a small graph has fewer of them, that can be told apart; a large one has them all
  std::vector<Line> all;
  for (int i = 0; i < LINES; ++i)
    all.push_back({static_cast<double>(i) / (LINES - 1), static_cast<double>(i) / (LINES - 1), false});
  const auto drawn = [&](int width)
  {
    Mask m, s1;
    m.Reset(width, 10);
    s1.Reset(width, 1);
    DrawLines(m, s1, all, 1.7);
    int runs = 0;
    for (int x = 0; x < width; ++x)
      runs += s1.At(x, 0) > 0 && (x == 0 || s1.At(x - 1, 0) == 0);
    return runs;
  };
  expect(drawn(1236) == LINES && drawn(424) == (LINES + 1) / 2, "as many lines as can be told apart");
}

static void TheLightOfAScene()
{
  Signal s;
  s.transfer = Transfer::PQ;
  Scale scale;
  scale.topNits = 1000.0;
  const Params p = ParamsOf(s, 4, 32, 0.0);
  constexpr int width = 1280;
  for (const double peak : {4.0, 100.0, 500.0, 990.0})
  {
    const auto acc = Count(p, [&](int x, int) { const int c = CodeOfNits(s, PqToNits(NitsToPq(peak) * x / 1023.0)); return std::array<int, 3>{c, c, c}; });
    const Shape shape = ShapeOf(acc.data(), s, scale, width);
    const int end = static_cast<int>(std::ceil(scale.OfCode(s, CodeOfNits(s, peak) + 1) * width));
    bool past = false, all = true;
    for (int x = 0; x < width; ++x)
      (x >= end ? past : all) = x >= end ? past || shape.heights[static_cast<size_t>(x)] > 0.0f
                                         : all && shape.heights[static_cast<size_t>(x)] > 0.0f;
    expect(!past && all, "the silhouette: all of the light, and nothing past the brightest");
    Mask up, down;
    up.Reset(width, 50);
    down.Reset(width, 50);
    DrawShape(up, shape, true);
    DrawShape(down, shape, false);
    bool drawn = false, stands = true, same = true;
    for (int y = 0; y < 50; ++y)
      for (int x = 0; x < width; ++x)
      {
        drawn = drawn || (x >= end && up.At(x, y));
        same = same && up.At(x, y) == down.At(x, 49 - y);
      }
    for (int x = 0; x + 1 < end; ++x)
      stands = stands && up.At(x, 49) == 255;
    expect(!drawn && stands && same, "the silhouette drawn: standing on its foot, or hanging from it, and nothing past its end");
  }
  // the rows of the graph: shared by two lights, with room for the lines between them; or all of one that is alone
  {
    bool shared = true, whole = true;
    for (int rows = 3; rows <= 600; ++rows)
    {
      const LightRows two = RowsOfLight(rows, true), one = RowsOfLight(rows, false);
      shared = shared && two.side > 0 && two.between > 0 && 2 * two.side + two.between == rows;
      whole = whole && one.side == rows && one.between == 0;
    }
    expect(shared && RowsOfLight(200, true).side == 75, "two lights: the same height each, and what is left between them");
    expect(whole, "a light that is alone has the whole height");
  }
  // SDR on the scale of an HDR film: its white is not the end of the scale, and nothing of it is past it
  {
    const Signal sdr;
    const auto white = Count(ParamsOf(sdr, 4, 32, 0.0), [&](int x, int) { return std::array<int, 3>{x, x, x}; });
    const int end = static_cast<int>(scale.OfCode(sdr, CODES - 1) * width) + 1;
    const Shape shape = ShapeOf(white.data(), sdr, scale, width);
    Image wave;
    DrawWave(wave, white.data(), sdr, scale, WaveMode::RGB, 200);
    bool past = false, above = false;
    for (int x = end; x < width; ++x)
      past = past || shape.heights[static_cast<size_t>(x)] > 0.0f;
    for (int y = 0; y < static_cast<int>((1.0 - scale.OfCode(sdr, CODES - 1)) * 200.0); ++y)
      above = above || (wave.Get(WAVE_COLUMNS - 1, y) >> 24) != 0;
    expect(end < width * 7 / 10 && !past && shape.heights[static_cast<size_t>(end) - 1] > 0.0f && !above &&
               (wave.Get(WAVE_COLUMNS - 1, static_cast<int>((1.0 - scale.OfCode(sdr, CODES - 1)) * 200.0)) >> 24) != 0,
           "the white of SDR, on the scale of an HDR film: up to it, and nothing past it");
  }
  // a scene that is black but for a little: what is not black is still seen
  const int lit = CodeOfNits(s, 200.0);
  const auto acc = Count(p, [&](int x, int) { const int c = x < 1000 ? 0 : lit; return std::array<int, 3>{c, c, c}; });
  const Shape shape = ShapeOf(acc.data(), s, scale, width);
  expect(shape.heights[0] > 0.99f && shape.heights[static_cast<size_t>(scale.OfCode(s, lit + 1) * width)] > 0.99f &&
             shape.heights[width / 3] == 0.0f,
         "a black scene does not make everything else small, and has nothing where there is no light");
}

static void ShadowsAndHighlights()
{
  Signal s;
  s.transfer = Transfer::PQ;
  const Params p = ParamsOf(s, 2, 32, 0.0);
  // a quarter at 1, a half at 40, a quarter at 300 cd/m2
  const auto acc = Count(p, [&](int x, int) { const int c = CodeOfNits(s, x < 128 ? 1.0 : x < 384 ? 40.0 : 300.0); return std::array<int, 3>{c, c, c}; });
  const Shares at1000 = SharesOf(acc.data(), s, 1000.0);
  expect(at1000.valid && at1000.shadows == 25.0 && at1000.middle == 50.0 && at1000.highlights == 25.0,
         "shadows, midtones and highlights of a film mastered at 1000 cd/m2");
  expect(near(NitsToPq(at1000.low) * 3.0, NitsToPq(1000.0), 1e-6) && near(NitsToPq(at1000.high) * 1.5, NitsToPq(1000.0), 1e-6),
         "their cuts: thirds of the scale up to the peak of the mastering");
  const Shares at10000 = SharesOf(acc.data(), s, 10000.0);
  expect(at10000.high > at1000.high && at10000.highlights == 0.0, "mastered at 10,000: other cuts, and other shares");
  expect(SharesOf(acc.data(), s, 0.0).high == at1000.high, "a film that does not say it: 1000 cd/m2");
  const std::vector<uint32_t> nothing(WORDS, 0);
  expect(!SharesOf(nothing.data(), s, 1000.0).valid, "nothing measured, nothing said");
}

//! Black, and what the display cannot show: seen as what they are
static void TheEdgesOfTheShape()
{
  Signal s;
  s.transfer = Transfer::PQ;
  Scale scale;
  scale.topNits = 1000.0;
  const Params p = ParamsOf(s, 4, 64, 640.0);
  // a tenth is black, and of the rest there is more the brighter it is
  const auto acc = Count(p, [&](int x, int) {
    const int c = x < 102 ? 0 : CodeOfNits(s, PqToNits(NitsToPq(1000.0) * std::sqrt((x - 102) / 921.0)));
    return std::array<int, 3>{c, c, c};
  });
  const Shape shape = ShapeOf(acc.data(), s, scale, 1000);
  double step = 0.0;
  bool down = true;
  for (size_t x = 1; x < 30; ++x)
  {
    step = std::max(step, static_cast<double>(std::abs(shape.heights[x] - shape.heights[x - 1])));
    down = down && shape.heights[x] <= shape.heights[x - 1] + 0.02;
  }
  expect(shape.heights[0] == 1.0f && shape.heights[40] < 0.95f && down && step < 0.12, "black goes down into the rest without a step");
  // (all of it is there: what black adds to the rest is what there is of it)
  const Scale& at = scale;
  const double reach = ReachOf(s, 640.0, at);
  expect(reach == 640.0 && ReachOf(s, 0.0, at) == 0.0 && ReachOf(s, 1200.0, at) == 0.0, "how far the display reaches, where it is on the scale");
  Signal sdr, hlg;
  hlg.transfer = Transfer::HLG;
  Scale percent;
  percent.percent = true;
  expect(near(ReachOf(sdr, 0.0, at), NitsOfLinear(sdr, 1.0), 1e-9) && ReachOf(hlg, 640.0, at) == 0.0 && ReachOf(sdr, 0.0, percent) == 0.0,
         "SDR next to the light of an HDR film: its white; nothing where nobody knows");
  Mask whole, cut;
  whole.Reset(1000, 100);
  cut.Reset(1000, 100);
  const double to = at.Of(s, reach);
  DrawShape(whole, shape, false);
  DrawShape(cut, shape, false, 1.0, to);
  const int edge = static_cast<int>(to * 1000.0);
  bool same = true, faint = true;
  for (int x = 0; x < 990; ++x)
    if (x < edge - 1)
      same = same && cut.At(x, 0) == whole.At(x, 0);
    else if (x > edge + 1)
      faint = faint && near(cut.At(x, 0), 0.3 * whole.At(x, 0), 1.5);
  expect(same && faint && whole.At(edge + 5, 0) > 200, "what is sent and the display cannot show is faint, and the rest as it is");
  // the piece of the marks that explains them: strokes in a frame, and not a full square
  Mask hatch;
  hatch.Reset(40, 40);
  DrawHatch(hatch);
  double ink = 0.0;
  for (const uint8_t c : hatch.cover)
    ink += c / 255.0 / 1600.0;
  expect(hatch.At(1, 20) > 200 && hatch.At(38, 20) > 200 && hatch.At(20, 1) > 200 && hatch.At(20, 38) > 200 && ink > 0.3 && ink < 0.7,
         "the piece of the marks beside what is said of them");
}

static void WhatLosesDetail()
{
  Signal s;
  s.transfer = Transfer::PQ;
  const Params p = ParamsOf(s, 4, 576, 640.0);
  // a film with fine detail all over (a pattern of four samples), at some light
  const auto film = [&](double nits, int step) {
    return [&s, nits, step](int x, int y) { const int c = CodeOfNits(s, nits) + ((x + y) % 4) * step; return std::array<int, 3>{c, c, c}; };
  };
  const auto flat = [&](double nits) { return [&s, nits](int, int) { const int c = CodeOfNits(s, nits); return std::array<int, 3>{c, c, c}; }; };
  const auto fine = Count(p, film(900.0, 10)), same = Count(p, flat(640.0)), kept = Count(p, film(400.0, 4));
  const Detail lost = DetailOf(same.data(), p, fine.data(), s);
  expect(lost.compared && lost.lostPercent == 100.0 && lost.any && lost.cells[0] == Cell::LOST,
         "points that differ in the film and come out the same: detail lost");
  const Detail less = DetailOf(kept.data(), p, fine.data(), s);
  expect(less.compared && less.lostPercent == 0.0 && !less.any, "lowered, but still different: nothing lost");
  const auto white = Count(p, flat(700.0));
  const Detail top = DetailOf(same.data(), p, white.data(), s);
  expect(top.lostPercent == 0.0 && top.any && top.cells[0] == Cell::TOP, "at the top, but flat in the film too: nothing lost");
  const auto dark = Count(p, film(0.004, 5)), black = Count(p, flat(0.0));
  expect(DetailOf(black.data(), p, dark.data(), s).lostPercent == 0.0, "darker than anybody sees: not said to be lost");
  const Detail alone = DetailOf(black.data(), p, nullptr, s);
  expect(!alone.compared && !alone.any, "the film not measured: what is black is not marked, nor said to be lost");
  const Detail alight = DetailOf(same.data(), p, nullptr, s);
  expect(!alight.compared && alight.cells[0] == Cell::TOP && alight.lostPercent == 0.0, "... and what is at the top is marked");
  // a block with a speck at the limit is not marked: the marks would be much more than what is said of them
  const auto speck = [&](int part) {
    return Count(p, [&s, part](int x, int y) { const int c = CodeOfNits(s, (x * 7 + y * 3) % 16 < part ? 700.0 : 200.0); return std::array<int, 3>{c, c, c}; });
  };
  const auto few = speck(1), many = speck(8);
  expect(!DetailOf(few.data(), p, few.data(), s).any && DetailOf(many.data(), p, many.data(), s).any,
         "marked where an eighth of a block is at the limit, not for a speck of it");
  Mask light, thick, none;
  for (Mask* mask : {&light, &thick, &none})
    mask->Reset(DETAIL_COLUMNS * 2, DETAIL_ROWS * 2);
  DrawMarks(light, top, 6);
  DrawMarks(thick, lost, 6);
  DrawMarks(none, less, 6);
  const auto ink = [](const Mask& mask) { double sum = 0.0; for (const uint8_t c : mask.cover) sum += c; return sum; };
  expect(ink(none) == 0.0 && ink(light) > 0.0 && ink(thick) > 2.5 * ink(light), "the marks: thicker where detail is lost, none where nothing is");
}

//! The codes in BT.2020 of a light of these primaries, in cd/m2
static std::array<int, 3> CodesOf(const Signal& s, Primaries from, std::array<double, 3> rgb)
{
  Mat3 to2020{};
  Invert(RgbToXyz(Primaries::BT2020), to2020);
  const Mat3 m = RgbToXyz(from);
  std::array<double, 3> xyz{}, out{};
  std::array<int, 3> codes{};
  for (int i = 0; i < 3; ++i)
    xyz[i] = m[i * 3] * rgb[0] + m[i * 3 + 1] * rgb[1] + m[i * 3 + 2] * rgb[2];
  for (int i = 0; i < 3; ++i)
  {
    out[i] = to2020[i * 3] * xyz[0] + to2020[i * 3 + 1] * xyz[1] + to2020[i * 3 + 2] * xyz[2];
    codes[i] = CodeOfNits(s, std::max(out[i], 0.0));
  }
  return codes;
}

// (3.1) What a film has past BT.709, past P3 and past 1000 cd/m2
static void PastTheOldTv()
{
  Signal s;
  s.transfer = Transfer::PQ;
  s.primaries = Primaries::BT2020;
  const Params p = ParamsOf(s, 1, 64, 0.0);
  const auto green2020 = CodesOf(s, Primaries::BT2020, {0, 100, 0}), greenP3 = CodesOf(s, Primaries::P3D65, {0, 100, 0}),
             green709 = CodesOf(s, Primaries::BT709, {0, 100, 0}), grey = CodesOf(s, Primaries::BT709, {50, 50, 50});
  const std::array<int, 3> black{0, 0, 0};
  auto past = PastOf(Count(p, [&](int x, int) { return x < 64 ? green2020 : x < 128 ? greenP3 : x < 192 ? green709 : grey; }).data(), s);
  expect(near(past[0], 50.0, 1e-3) && near(past[1], 25.0, 1e-3) && past[2] == 0.0f, "past BT.709 a half, past P3 a quarter of it");
  const auto words = Count(p, [&](int x, int) { return x < 16 ? green2020 : black; });
  past = PastOf(words.data(), s);
  expect(near(past[0], 6.25, 1e-3) && InsidePercent(words.data(), Primaries::BT709) == 0.0, "of all the picture, and not of what has colour in it");
  past = PastOf(Count(p, [&](int, int) { return black; }).data(), s);
  expect(past[0] == 0.0f && past[1] == 0.0f && past[2] == 0.0f, "a black picture has nothing past it, and that is known");
  // the six colours on the edge of BT.709, with the noise of a codec: none of them was past it
  std::mt19937 random(7);
  std::uniform_int_distribution<int> noise(-2, 2);
  const std::array<std::array<double, 3>, 6> edge{{{80, 0, 0}, {0, 80, 0}, {0, 0, 80}, {80, 80, 0}, {80, 0, 80}, {0, 80, 80}}};
  const auto noisy = Count(p,
                           [&](int x, int)
                           {
                             auto codes = CodesOf(s, Primaries::BT709, edge[static_cast<size_t>(x * 6 / 256)]);
                             for (int& c : codes)
                               c = std::clamp(c + noise(random), 0, 1023);
                             return codes;
                           });
  past = PastOf(noisy.data(), s);
  expect(past[0] < 1.0f && past[1] == 0.0f, "the noise of a codec on the edge of BT.709 is not past it");
  // light: 0.1 % of 16384 is 16.4
  const auto lights = [&](double nits, int count)
  {
    const int code = CodeOfNits(s, nits);
    return PastOf(Count(p, [&](int x, int y) { return y * 256 + x < count ? std::array{code, code, code} : grey; }).data(), s)[2];
  };
  expect(lights(1200.0, 17) == 100.0f && lights(1200.0, 16) == 0.0f, "a light past 1000 cd/m2 in a part of a thousand, and no less");
  expect(lights(1030.0, 9999) == 0.0f, "a film made for 1000 cd/m2, a step over it, is not past it");
  Signal old;
  const Params q = ParamsOf(old, 1, 64, 0.0);
  past = PastOf(Count(q, [](int, int) { return std::array{900, 0, 0}; }).data(), old);
  expect(past == std::array{-1.0f, -1.0f, -1.0f}, "of a signal that is BT.709 there is nothing to say");
  Signal hlg = s;
  hlg.transfer = Transfer::HLG;
  past = PastOf(Count(ParamsOf(hlg, 1, 64, 0.0), [](int, int) { return std::array{940, 940, 940}; }).data(), hlg);
  expect(past[2] == 0.0f, "HLG ends at 1000 cd/m2");

  // by the second
  FilmLight film;
  const auto add = [&](double second, std::array<float, 3> one) { film.Add({1.0f, 1.0f, -1.0f, -1.0f, second, one}); };
  for (int i = 0; i < 24; ++i)
    add(1.0 + i / 24.0, {i % 2 ? 60.0f : 40.0f, 20.0f, i < 12 ? 100.0f : 0.0f});
  for (int second = 2; second < 10; ++second)
    add(second, {0.0f, 0.0f, 0.0f});
  add(50.0, {-1.0f, -1.0f, -1.0f});
  expect(film.Past() == std::array{-1.0, -1.0, -1.0}, "nothing is said of nine seconds");
  add(30.0, {0.0f, 0.0f, 0.0f});
  auto all = film.Past();
  expect(near(all[0], 5.0, 1e-4) && near(all[1], 2.0, 1e-4) && near(all[2], 5.0, 1e-4),
         "each second counts the same, with one picture or with many, and what was not measured does not");
  for (int again = 0; again < 100; ++again)
    add(2.0, {0.0f, 0.0f, 0.0f});
  expect(film.Past() == all, "... and once, seen however many times");
  expect(ToldOf({-1.0, -1.0, -1.0}) == PastTold::NOTHING && ToldOf({0.9, 0.0, 0.0}) == PastTold::INSIDE &&
             ToldOf({1.0, 0.9, 0.0}) == PastTold::PAST_709 && ToldOf({7.0, 1.0, 0.0}) == PastTold::PAST_P3,
         "what is said of it, from one part of a hundred on");
}

static void TheWholeFilm()
{
  FilmLight film;
  const auto add = [&](double second, float outPeak, float outAverage, float inPeak, float inAverage)
  { film.Add({outPeak, outAverage, inPeak, inAverage, second}); };
  add(10.2, 200.0f, 20.0f, 400.0f, 30.0f);
  add(10.7, 100.0f, 40.0f, 900.0f, 50.0f);
  add(3.0, 50.0f, 5.0f, -1.0f, -1.0f);
  add(-1.0, 9000.0f, 9000.0f, -1.0f, -1.0f);
  Signal pq;
  pq.transfer = Transfer::PQ;
  FilmLight black;
  expect(black.Peak(true) == -1.0 && black.Peak(false) == -1.0, "no peak before the first measurement");
  black.Add({0.0f, 0.0f, -1.0f, -1.0f, 0.0});
  expect(black.Peak(false) == 0.0 && black.Peak(true) == -1.0, "black output with no input reading");
  black.Add({0.0f, 0.0f, 0.0f, 0.0f, 0.25});
  expect(black.Peak(true) == 0.0 && black.Average(true, pq) == 0.0, "a black frame has a measured peak of zero");
  const auto& all = film.Seconds();
  expect(all.size() == 2 && all[0].at == 3 && all[1].at == 10, "by the second, in the order of the film; none without a time");
  expect(all[1].outPeak == 200.0f && all[1].outAverage == 30.0f && all[1].inPeak == 900.0f && all[1].inAverage == 40.0f,
         "a second: the most that it had, and the mean of its averages");
  expect(all[0].inPeak == -1.0f && film.Peak(true) == 900.0 && film.Peak(false) == 200.0 && film.Average(false, pq) == 17.5 &&
             film.Average(true, pq) == 40.0,
         "the film as far as seen, without what was not measured of it");
  // in SDR a picture has its average in percent of its white: so has the film, and one of a single picture has the same
  Signal sdr;
  FilmLight one;
  Stats seen;
  seen.averageIre = 61.0;
  seen.averageNits = 147.0;
  const auto percent = [&](double nits) { return 100.0 * NormOfLinear(sdr, LinearOfNits(sdr, nits)); };
  one.Add({1.0f, static_cast<float>(AverageOf(sdr, seen)), -1.0f, -1.0f, 1.0});
  expect(near(percent(one.Average(false, sdr)), 61.0, 0.01), "the average of a film in SDR is that of its picture, in percent");
  seen.averageIre = 21.0;
  one.Add({1.0f, static_cast<float>(AverageOf(sdr, seen)), -1.0f, -1.0f, 2.0});
  expect(near(percent(one.Average(false, sdr)), 41.0, 0.01) && AverageOf(pq, seen) == 147.0,
         "... and of two, what is between them; in HDR it is the light");
  Signal s;
  s.transfer = Transfer::PQ;
  Scale scale;
  scale.topNits = 1000.0;
  Mask in, out, average;
  for (Mask* mask : {&in, &out, &average})
    mask->Reset(100, 100);
  DrawFilm(in, out, average, all, s, s, scale, 20.0);
  const auto tall = [](const Mask& mask, int x) { int n = 0; for (int y = 0; y < mask.height; ++y) n += mask.At(x, y) > 127; return n; };
  expect(std::abs(tall(in, 52) - 100.0 * scale.Of(s, 900.0)) <= 1.0 && std::abs(tall(out, 52) - 100.0 * scale.Of(s, 200.0)) <= 1.0 &&
             std::abs(tall(average, 52) - 100.0 * scale.Of(s, 30.0)) <= 1.0 && tall(out, 17) > 0,
         "the film drawn: each second at its place, as tall as its light");
  expect(tall(in, 17) == 0 && tall(out, 49) == 0 && tall(out, 55) == 0 && tall(out, 80) == 0, "nothing where nothing was seen");
  // measured every two seconds: seen without a break; and what was skipped stays so
  FilmLight slow;
  for (const double second : {2.0, 4.0, 7.0, 12.0})
    slow.Add({200.0f, 30.0f, 400.0f, 40.0f, second});
  for (Mask* mask : {&in, &out, &average})
    mask->Reset(100, 100);
  DrawFilm(in, out, average, slow.Seconds(), s, s, scale, 20.0);
  bool joined = true, skipped = true;
  for (int x = 10; x < 40; ++x)
    joined = joined && tall(out, x) == tall(out, 10) && tall(in, x) == tall(in, 10) && tall(average, x) == tall(average, 10);
  for (int x = 40; x < 60; ++x)
    skipped = skipped && tall(out, x) == 0;
  expect(joined && tall(out, 10) > 0 && skipped && tall(out, 60) > 0, "a slow measure is not a comb, and what was skipped is not seen");
  FilmLight channel;
  for (int i = 0; i <= static_cast<int>(FilmLight::MOST) + 4; ++i)
    channel.Add({1.0f, 1.0f, -1.0f, -1.0f, static_cast<double>(i)});
  expect(channel.Seconds().size() == FilmLight::MOST && channel.Seconds().front().at == 5, "a channel that never ends keeps its last hours");
}

//! A GPU that draws a film and counts what it is asked for: a pass with its frame, or after it, and what is drawn over it
struct Gpu
{
  double hz = 24000.0 / 1001; //!< of the output
  int shown = 1; //!< refreshes that each picture stays
  double filmMs = 5.0;
  double fullMs = 6.0; //!< a pass of every pixel
  double leastMs = 0.4; //!< ... and what one takes that has none
  double withFrame = 0.1; //!< of a pass, that its frame waits for
  double redrawMs = 0.0; //!< what the graphs of a pass take of the next frame
  bool timed = true;
  bool saysFilm = true;
  bool ahead = false;
  bool afar = false;
  double hiccupS = 0.0; //!< a frame that comes late every so often, whatever is measured
  int64_t t = 0;
  int64_t start = 0;
  double debtMs = 0.0; //!< of work before, that this frame waits for
  double lastHiccup = 0.0;
  uint64_t picture = 0;
  int refresh = 0;
  int passes = 0;
  int late = 0;

  double PassMs(int density) const { return leastMs + fullMs * density * density / (MAX_DENSITY * MAX_DENSITY); }
  Cadence::Tick Tick(double periodUs) const
  {
    Cadence::Tick k;
    k.now = t;
    k.periodUs = periodUs;
    k.picture = picture;
    k.afar = afar;
    k.ahead = ahead;
    k.filmUs = saysFilm ? filmMs * 1000.0 : -1.0;
    return k;
  }
  //! So many seconds of it
  void Play(Cadence& c, double seconds)
  {
    const double period = 1e6 / hz;
    passes = late = 0;
    if (!timed)
      c.Untimed();
    double at = static_cast<double>(t);
    for (const double end = at + seconds * 1e6; at < end;)
    {
      if (refresh++ % shown == 0)
        ++picture;
      double work = filmMs + debtMs;
      debtMs = 0.0;
      if (hiccupS > 0.0 && (at - lastHiccup) / 1e6 >= hiccupS)
      {
        lastHiccup = at;
        work += 1.2 * period / 1000.0;
      }
      if (c.Frame(Tick(period)) == Cadence::Skip::NONE)
      {
        ++passes;
        const double pass = PassMs(c.Density());
        work += withFrame * pass;
        // (what does not fit in this refresh is taken from the next)
        debtMs = redrawMs + std::max(0.0, work + (1.0 - withFrame) * pass - period / 1000.0);
        if (timed)
          c.Cost(c.Density(), pass * 1000.0, withFrame * pass * 1000.0);
      }
      const double takes = std::max(1.0, std::ceil(work / (period / 1000.0) - (ahead ? 1.0 : 0.0) - 1e-9));
      late += takes > 1.0;
      at += takes * period;
      t = static_cast<int64_t>(at);
    }
  }
};

// Every picture once, with as many samples as the film leaves time for (3.0.1)
static void TheCadence()
{
  const double period = 1e6 / 60.0;
  const auto tick = [](int64_t now, double each, uint64_t picture, bool paused = false)
  {
    Cadence::Tick k;
    k.now = now;
    k.periodUs = each;
    k.picture = picture;
    k.paused = paused;
    return k;
  };
  {
    // a GPU with time to spare (native Dolby Vision packed as it is drawn; and with the menus over it)
    for (const double film : {5.0, 18.0, 23.0})
      for (const bool afar : {false, true})
      {
        Gpu g{.filmMs = film, .afar = afar};
        Cadence c;
        g.Play(c, 2.0);
        const int soon = g.passes;
        g.Play(c, 60.0);
        expect(soon >= 46 && g.passes >= 1437 && c.Density() == MAX_DENSITY && c.Lates() == 0,
               "time to spare: every picture, and every pixel of it, from the first moment");
      }
    // the same film on an output of 60 Hz, with each picture shown two or three times; and one of 60 pictures
    Gpu many{.hz = 60.0, .shown = 3, .filmMs = 3.0};
    Cadence c;
    many.Play(c, 30.0);
    expect(many.passes >= 599 && many.passes <= 601 && c.Lates() == 0, "a picture that stays for three refreshes is measured once");
    Gpu sixty{.hz = 60.0, .filmMs = 5.0};
    Cadence s;
    sixty.Play(s, 30.0);
    expect(sixty.passes >= 1795 && s.Density() == MAX_DENSITY && s.Lates() == 0, "sixty pictures a second: each of them too");
  }
  {
    // less time: fewer samples of every picture, before a picture is left out
    int before = MAX_DENSITY;
    for (const double film : {10.0, 24.0, 30.0, 33.0})
    {
      Gpu g{.filmMs = film, .fullMs = 24.0};
      Cadence c;
      g.Play(c, 60.0);
      expect(g.passes >= 1437 && c.Lates() == 0 && c.Density() <= before, "less time: every picture still, of fewer samples");
      before = c.Density();
    }
    expect(before > 0 && before < 8, "... far fewer");
    Gpu full{.filmMs = 35.2, .fullMs = 24.0, .leastMs = 1.0};
    Cadence c;
    full.Play(c, 60.0);
    expect(full.passes >= 240 && full.passes < 1437 && c.Density() == 1 && c.Lates() == 0,
           "almost none: the fewest samples, and not of every picture");
    // a film that fills the period: nobody afar costs it a frame; who opens it on the screen sees something
    Gpu none{.filmMs = 40.0, .fullMs = 24.0, .afar = true};
    Cadence far;
    none.Play(far, 60.0);
    expect(none.passes == 0 && far.Late(none.t) && !far.Stopped() && far.Skipped(Cadence::Skip::NO_ROOM) > 1400,
           "no time: nothing for somebody afar, and it is said");
    none.filmMs = 10.0;
    none.Play(far, 5.0);
    expect(none.passes > 100 && !far.Late(none.t), "... until there is");
    Gpu slow{.filmMs = 45.0, .fullMs = 24.0, .ahead = true};
    Cadence over;
    slow.Play(over, 60.0);
    expect(slow.late == 0 && over.Density() == 1, "a frame ahead has time for one that is slow");
  }
  {
    // one pass that took forty milliseconds, once (its programs were being made): it does not speak for all of them
    Gpu g{.filmMs = 5.0, .afar = true};
    Cadence c;
    g.Play(c, 1.0);
    for (int density = 1; density <= MAX_DENSITY; ++density)
      for (int i = 0; i < 40; ++i)
        c.Cost(density, 40000.0, 40000.0);
    g.Play(c, 2.0);
    const int stuck = g.passes;
    const bool said = c.Late(g.t);
    g.Play(c, 10.0);
    expect(stuck == 0 && said, "passes known to take too long: none, and it is said");
    expect(g.passes >= 160 && !c.Late(g.t) && c.Density() == MAX_DENSITY, "... until one is tried again");
    // ... and where they do take that long, one is tried less and less
    Gpu slow{.filmMs = 5.0, .fullMs = 40.0, .leastMs = 60.0, .afar = true};
    Cadence seldom;
    slow.Play(seldom, 240.0);
    expect(slow.passes >= 3 && slow.passes <= 12, "what never fits is tried a few times in four minutes");
  }
  {
    // the video goes on after a pause: no pass at once, and then from the least samples up, a step at a time
    Cadence c;
    int64_t t = 0;
    uint64_t picture = 0;
    const double film = 1e6 / 24.0;
    const auto play = [&](double seconds)
    {
      std::vector<int> seen;
      for (const int64_t end = t + static_cast<int64_t>(seconds * 1e6); t < end;)
        if (c.Frame(tick(t += static_cast<int64_t>(film), film, ++picture)) == Cadence::Skip::NONE)
        {
          seen.push_back(c.Density());
          c.Cost(c.Density(), 2000.0, 2000.0);
        }
      return seen;
    };
    play(20.0);
    expect(c.Density() == MAX_DENSITY, "before the pause: all of it");
    for (int i = 0; i < 100; ++i)
      c.Frame(tick(t += 100000, film, picture, true));
    expect(play(0.9).empty(), "after a pause: no pass in the first second");
    const auto after = play(20.0);
    int most = 0;
    for (size_t i = 1; i < after.size(); ++i)
      most = std::max(most, after[i] - after[i - 1]);
    expect(!after.empty() && after.front() < MAX_DENSITY / 2 && after.back() == MAX_DENSITY && most < MAX_DENSITY,
           "... then up from few samples to all of them, never all at once");
  }
  {
    // the film becomes heavier, and lighter again: with no frame late
    Gpu g{.filmMs = 8.0, .fullMs = 18.0};
    Cadence c;
    g.Play(c, 10.0);
    const int most = c.Density();
    g.filmMs = 30.0;
    g.Play(c, 10.0);
    const int less = c.Density();
    const int kept = g.passes;
    g.filmMs = 8.0;
    g.Play(c, 10.0);
    expect(most == MAX_DENSITY && less < most && kept >= 235 && c.Density() == most && c.Lates() == 0,
           "a film that takes more for a while: fewer samples meanwhile, and no frame late");
  }
  {
    // what cannot be known before (the graphs drawn over the film, a GPU that does not say what anything takes): late
    // frames tell it, a few and rarer each time, and it settles where there are none
    for (const bool timed : {true, false})
    {
      Gpu g{.filmMs = 26.0, .fullMs = 30.0, .redrawMs = 9.0, .timed = timed, .saysFilm = timed};
      Cadence c;
      g.Play(c, 60.0);
      const int first = g.late;
      g.Play(c, 240.0);
      expect(first <= 8 && g.late <= 6 && g.passes >= 240 && !c.Stopped(), "what nobody says: a few late frames find it out");
    }
  }
  {
    // late frames that have nothing to do with it: where there is time to spare they do not take the passes away
    Gpu g{.filmMs = 5.0, .hiccupS = 15.0};
    Cadence c;
    g.Play(c, 300.0);
    expect(g.late >= 19 && c.Density() == MAX_DENSITY && !c.Stopped() && g.passes >= 6900,
           "late frames of the film's own: the passes go on");
    // ... but where each pass is followed by one, they do
    Cadence guilty;
    int64_t t = 0;
    uint64_t picture = 0;
    int lates = 0;
    while (!guilty.Stopped() && lates < 100)
    {
      Cadence::Tick k = tick(t, period, ++picture);
      k.filmUs = 1000.0;
      if (guilty.Frame(k) == Cadence::Skip::NONE)
      {
        guilty.Cost(guilty.Density(), 500.0, 50.0);
        t += static_cast<int64_t>(2.5 * period);
        ++lates;
      }
      else
        t += static_cast<int64_t>(period);
    }
    expect(guilty.Stopped() && lates <= 14, "one after each pass: they stop, whatever the times say");
  }
  {
    Cadence c;
    int64_t t = 0;
    c.Frame(tick(t, period, 1));
    t += static_cast<int64_t>(period * 2.0); // late
    expect(c.Frame(tick(t, period, 2)) == Cadence::Skip::LATE, "a late frame: no pass");
    expect(c.StepNow() == Cadence::FIRST + 1, "a late frame after a pass, where nothing is known of the times: a step down");
    bool none = true;
    uint64_t picture = 2;
    for (const int64_t end = t + Cadence::COOL_US - static_cast<int64_t>(period); t < end;)
      none = c.Frame(tick(t += static_cast<int64_t>(period), period, ++picture)) != Cadence::Skip::NONE && none;
    expect(none, "none for a moment after it");
  }
  {
    // in pause: the picture that stands, at once with every sample, and once a second
    Gpu g{.filmMs = 30.0, .fullMs = 24.0};
    Cadence c;
    g.Play(c, 10.0);
    const int playing = c.Density();
    int passes = 0;
    const double each = 1e6 / 24.0;
    for (int f = 0; f < 240; ++f)
    {
      passes += c.Frame(tick(g.t += static_cast<int64_t>(each), each, g.picture, true)) == Cadence::Skip::NONE;
      if (f == 0)
        expect(passes == 1 && playing < MAX_DENSITY && c.Density() == MAX_DENSITY, "in pause: every pixel, at once");
    }
    expect(passes >= 9 && passes <= 11, "... and once a second");
    // (one at a time: each one is measured when it comes, and once)
    int stepped = 0, again = 0;
    for (int step = 0; step < 12; ++step)
    {
      ++g.picture;
      auto busy = tick(g.t += static_cast<int64_t>(each), each, g.picture, true);
      busy.busy = step % 3 == 0;
      const bool waited = c.Frame(busy) == Cadence::Skip::BUSY;
      const bool now = !waited || c.Frame(tick(g.t += static_cast<int64_t>(each), each, g.picture, true)) == Cadence::Skip::NONE;
      stepped += now && waited == busy.busy && c.Density() == MAX_DENSITY;
      again += c.Frame(tick(g.t += static_cast<int64_t>(each), each, g.picture, true)) == Cadence::Skip::NONE;
    }
    expect(stepped == 12, "in pause, another picture: measured as it comes, or as soon as the one before is back");
    expect(again == 0, "... and once");
    const uint64_t lates = c.Lates();
    c.Frame(tick(g.t += 700000, each, g.picture));
    expect(c.Lates() == lates, "the first frame after a pause is not a late one");
  }
  {
    Cadence c;
    int64_t t = 0;
    uint64_t picture = 0;
    bool stopped = false;
    int lates = 0;
    for (; lates < 200 && !stopped; ++lates)
    {
      for (int most = 100000; c.Frame(tick(t += static_cast<int64_t>(period), period, ++picture)) != Cadence::Skip::NONE && --most;)
        ;
      stopped = c.Frame(tick(t += static_cast<int64_t>(period * 2.5), period, ++picture)) == Cadence::Skip::STOPPED;
    }
    expect(stopped && c.Stopped() && c.StepNow() == Cadence::LAST && lates <= 10,
           "late frames that keep following the lightest, rarest passes stop them");
    int passes = 0;
    for (int i = 0; i < 40; ++i)
      passes += c.Frame(tick(t += 100000, period, picture, true)) == Cadence::Skip::NONE;
    expect(passes >= 3 && passes <= 5, "stopped, in pause: one a second");
    expect(c.Frame(tick(t += 100000, period, ++picture)) == Cadence::Skip::STOPPED, "stopped again when it goes on");
    const uint64_t before = c.Lates();
    c.Frame(tick(t += 100000, period, picture, true));
    expect(c.Lates() == before, "nor is the first one in pause a late one");
  }
  {
    // (2.0) late frames that hold every pass off for more than a second are said (Late()); one late frame, which
    // holds them off for less, never is; the first pass after them ends it
    uint64_t picture = 0;
    const auto frames = [&](Cadence& c, int64_t& t, int64_t until, int64_t lateEvery, bool& said)
    {
      int64_t lastLate = t;
      while (t < until)
      {
        const bool late = lateEvery > 0 && t - lastLate >= lateEvery;
        t += static_cast<int64_t>(late ? period * 2.0 : period);
        if (late)
          lastLate = t;
        c.Frame(tick(t, period, ++picture));
        said = said || c.Late(t);
      }
    };
    Cadence one;
    int64_t t = 0;
    bool said = false;
    frames(one, t, 2000000, 0, said);
    t += static_cast<int64_t>(period * 2.0);
    one.Frame(tick(t, period, ++picture));
    frames(one, t, 6000000, 0, said);
    expect(!said, "one late frame: not said");
    Cadence many;
    t = 0;
    said = false;
    frames(many, t, 1000000, 0, said);
    const int64_t first = t;
    bool early = false;
    frames(many, t, first + 900000, 200000, early);
    frames(many, t, first + 3000000, 200000, said);
    expect(!early && said && many.Late(t), "late frames all the time: said after more than a second, not before");
    frames(many, t, t + 400000, 0, said);
    expect(!many.Late(t), "... and no longer once a pass comes back");
    Cadence idle;
    t = 0;
    frames(idle, t, 3000000, 200000, said);
    const bool held = idle.Late(t) && !idle.Stopped();
    for (int i = 0; i < 40; ++i)
    {
      Cadence::Tick k = tick(t += static_cast<int64_t>(period), period, ++picture);
      k.wanted = false;
      idle.Frame(k);
    }
    expect(held && !idle.Stopped() && !idle.Late(t), "... nor while the one who looks has all that they can take");
  }
  {
    // (3.0) somebody who looks from a phone alone: as many as they take, and each frame told to the cadence all the same.
    // One told only now and then took each of them for a late one, and rested for the film's sake
    for (const double hz : {23.976, 24.0, 25.0, 50.0, 59.94, 60.0})
    {
      const double each = 1e6 / hz;
      Cadence c;
      int passes = 0;
      int64_t last = -1;
      for (int f = 0; f < static_cast<int>(60 * hz); ++f)
      {
        Cadence::Tick k = tick(static_cast<int64_t>(f * each), each, static_cast<uint64_t>(f + 1));
        k.afar = true;
        k.wanted = last < 0 || k.now - last >= 480000;
        if (c.Frame(k) != Cadence::Skip::NONE)
          continue;
        ++passes;
        last = k.now;
      }
      expect(passes >= 115 && passes <= 126 && c.Lates() == 0 && !c.Stopped(),
             "from afar, one taken every 480 ms: no frame taken for a late one");
    }
  }
  {
    // (3.0) ... and the film on the screen goes first, on a GPU that has no time for both: the third frame that comes
    // late right after a pass is the last one that somebody afar costs, and the first one if they look again
    uint64_t picture = 0;
    const auto far = [&](int64_t now, double each)
    {
      Cadence::Tick k = tick(now, each, ++picture);
      k.afar = true;
      return k;
    };
    const auto look = [&](Cadence& c, int64_t& t, bool seek)
    {
      // passes, each with the frame after it late; how many before it stops, in 100 of them
      for (int late = 1; late <= 100; ++late)
      {
        for (int f = 0; f < 6000; ++f)
          if (c.Frame(far(t += static_cast<int64_t>(period), period)) == Cadence::Skip::NONE)
            break;
        c.Frame(far(t += static_cast<int64_t>(period * 2.5), period));
        if (seek)
        {
          const bool stopped = c.Stopped();
          if (c.Cut(false, true) != stopped)
            return -1;
        }
        if (c.Stopped())
          return late;
      }
      return 0;
    };
    Cadence c;
    int64_t t = 0;
    expect(look(c, t, false) == 3 && c.StoppedNow(), "from afar: stopped at the third late frame after a pass");
    expect(c.Frame(far(t += static_cast<int64_t>(period), period)) == Cadence::Skip::STOPPED && !c.StoppedNow(),
           "... it stays so, and only that frame is the one that stopped it");
    Cadence again;
    again.Wary();
    t = 0;
    expect(look(again, t, false) == 1, "looked at again in the same video: at the first one");
    again.Cut(true, false);
    expect(!again.Stopped() && look(again, t, false) == 3, "another video begins anew");
    Cadence rare;
    t = 0;
    for (int i = 0; i < 20; ++i)
    {
      for (int most = 100000; rare.Frame(far(t += static_cast<int64_t>(period), period)) != Cadence::Skip::NONE && --most;)
        ;
      rare.Frame(far(t += static_cast<int64_t>(period * 2.5), period));
      for (const int64_t end = t + Cadence::CLEAN_US + 1000000; t < end;)
        rare.Frame(far(t += static_cast<int64_t>(period), period));
    }
    expect(!rare.Stopped(), "one now and then, of something else: not stopped");
    Cadence seeks;
    t = 0;
    expect(look(seeks, t, true) == 0 && look(seeks, t, false) == 3,
           "a frame late because of a seek is not a pass's: none of a hundred stops it, nor counts for the next one");
    Cadence before;
    t = 0;
    int stopped = 0;
    for (int i = 0; i < 50; ++i)
    {
      for (int most = 100000; before.Frame(far(t += static_cast<int64_t>(period), period)) != Cadence::Skip::NONE && !before.Stopped() && --most;)
        ;
      before.Cut(false, false);
      before.Frame(far(t += 700000, period));
      stopped += before.Stopped();
    }
    expect(stopped == 0 && before.Lates() == 0, "... nor one whose seek is known before it is told");
  }
  {
    Cadence c;
    Cadence::Tick k = tick(0, 16667, 1);
    k.busy = true;
    expect(c.Frame(k) == Cadence::Skip::BUSY, "busy: no pass");
    k = tick(16667, 16667, 2);
    k.ready = false;
    expect(c.Frame(k) == Cadence::Skip::NOT_READY, "not ready: no pass");
    k = tick(33334, 16667, 3);
    k.wanted = false;
    expect(c.Frame(k) == Cadence::Skip::WAIT, "nobody takes them: none more");
    // a picture that gives fewer columns than there are of the densest
    Gpu g{.filmMs = 3.0};
    Cadence small(7);
    g.Play(small, 10.0);
    expect(small.Density() == 7, "never more than the picture has");
  }
}

// What the film takes of the GPU (times in ms)
static void TheRoom()
{
  FilmRoom r;
  expect(r.Film() < 0.0 && !r.Ahead(), "room: nothing is known before a frame of the film was timed");
  for (const double ms : {4.8, 5.2, 4.8, 7.1})
    r.Frame(ms, FilmFrame::DIRECT, false);
  expect(near(r.Film(), 5.2, 1e-9), "room: a single long frame says little");
  r.Frame(23.0, FilmFrame::COVERED, false);
  expect(near(r.Film(), 23.0, 1e-9), "... and the menus over the film are another matter, from the first frame with them");
  r.Frame(5.0, FilmFrame::DIRECT, false);
  expect(near(r.Film(), 5.2, 1e-9), "... which is over once they are gone");
  r.Frame(9.0, FilmFrame::COVERED, true);
  expect(near(r.Film(), 9.0, 1e-9) && r.Ahead(), "... and what they took before is not what they take now");
  for (int i = 0; i < 8; ++i)
    r.Frame(12.0, FilmFrame::COVERED, true);
  expect(near(r.Film(), 12.0, 1e-9), "room: the last eight");
  r.Another();
  expect(r.Film() < 0.0 && !r.Ahead(), "room: another film: nothing of the one before it");
}

int main()
{
  Curves();
  WeightsOfTheSignal();
  GreyRamp();
  Bars();
  Chart();
  Clipping();
  Input();
  BarsCountNowhere();
  TheScale();
  WhereEachLightGoes();
  TheLightOfAScene();
  ShadowsAndHighlights();
  TheEdgesOfTheShape();
  WhatLosesDetail();
  PastTheOldTv();
  TheWholeFilm();
  TheCadence();
  TheRoom();
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
