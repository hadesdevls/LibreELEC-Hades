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
  expect(MaxDensityFor(3840) == 8 && RowsFor(8, 3840, 2160) == 1152, "4K: 2048 x 1152 samples");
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
  expect(steady.Take({Told::LOWERS_ABOVE, 171.3}).from == 170.0 && steady.Take({Told::LOWERS_ABOVE, 182.0}).from == 170.0 &&
             steady.Take({Told::LOWERS_ABOVE, 204.0}).from == 200.0,
         "two figures, and a light that is about the same stays as it was said");
  expect(steady.Take({Told::SAME, 0.0}).told == Told::LOWERS_ABOVE && steady.Take({Told::SAME, 0.0}).told == Told::LOWERS_ABOVE &&
             steady.Take({Told::SAME, 0.0}).told == Told::SAME,
         "another thing is said once it has been so for three passes");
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
  expect(!alone.compared && alone.cells[0] == Cell::BLACK, "the film not measured: what is black is marked, and nothing said to be lost");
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

static void TheCadence()
{
  const double period = 1e6 / 60.0;
  {
    Cadence c;
    int passes = 0;
    for (int f = 0; f < 600; ++f)
      passes += c.Frame(static_cast<int64_t>(f * period), period, false, false, true) == Cadence::Skip::NONE;
    expect(passes >= 40 && passes <= 41, "four passes a second (ten seconds)");
    Cadence paused;
    passes = 0;
    for (int f = 0; f < 600; ++f)
      passes += paused.Frame(static_cast<int64_t>(f * period), period, true, false, true) == Cadence::Skip::NONE;
    expect(passes == 10, "one a second in pause");
  }
  {
    Cadence c;
    int64_t t = 0;
    c.Frame(t, period, false, false, true);
    t += static_cast<int64_t>(period * 2.0); // late
    expect(c.Frame(t, period, false, false, true) == Cadence::Skip::LATE, "a late frame: no pass");
    expect(c.Density() == 4, "a late frame: lighter passes");
    bool none = true;
    for (; t < 1000000 - 2 * period; t += static_cast<int64_t>(period))
      none = none && c.Frame(t, period, false, false, true) != Cadence::Skip::NONE;
    expect(none, "none for a second after it");
  }
  {
    Cadence c(8);
    c.Cost(0, 0.2 * period, 0.0, period);
    expect(c.Density() == 4, "a costly pass: lighter");
    c.Cost(0, 0.2 * period, 0.0, period);
    c.Cost(0, 0.2 * period, 0.0, period);
    c.Cost(0, 0.2 * period, 0.0, period);
    expect(c.Density() == 1 && c.Interval() == 2 * Cadence::BASE_US, "as light as it gets, then rarer");
    Cadence cheap(7);
    cheap.Cost(0, 0.2 * period, 0.0, period);
    expect(cheap.Density() == 3, "7 halves to 3");
    int64_t t = 0;
    for (; t <= Cadence::CLEAN_US + static_cast<int64_t>(period); t += static_cast<int64_t>(period))
      cheap.Frame(t, period, false, false, true);
    cheap.Cost(t, 0.01 * period, 0.0, period);
    cheap.Cost(t, 0.01 * period, 0.0, period);
    cheap.Cost(t, 0.01 * period, 0.0, period);
    expect(cheap.Density() == 7, "cheap again: back to the most, never past it");
  }
  {
    Cadence c;
    int64_t t = 0;
    bool stopped = false;
    for (int i = 0; i < 200 && !stopped; ++i)
    {
      // a pass, then the next frame late
      for (int f = 0; f < 600; ++f)
      {
        t += static_cast<int64_t>(period);
        if (c.Frame(t, period, false, false, true) == Cadence::Skip::NONE)
          break;
      }
      t += static_cast<int64_t>(period * 2.5);
      stopped = c.Frame(t, period, false, false, true) == Cadence::Skip::STOPPED;
    }
    expect(stopped && c.Stopped() && c.Density() == 1 && c.Interval() == Cadence::MAX_US,
           "late frames that keep following the lightest, rarest passes stop them");
    // (3.0) in pause nothing can come late: a pass a second, however far apart the frames are drawn, and none again
    // once the video goes on
    int passes = 0;
    for (int i = 0; i < 40; ++i)
      passes += c.Frame(t += 100000, period, true, false, true) == Cadence::Skip::NONE;
    expect(passes >= 3 && passes <= 4, "stopped, in pause: one a second");
    expect(c.Frame(t += 100000, period, false, false, true) == Cadence::Skip::STOPPED, "stopped again when it goes on");
    const uint64_t lates = c.Lates();
    c.Frame(t += static_cast<int64_t>(period), period, false, false, true);
    expect(c.Lates() == lates, "the first frame after a pause is not a late one");
    c.Frame(t += 100000, period, true, false, true);
    expect(c.Lates() == lates, "nor the first one in pause");
  }
  {
    // (2.0) late frames that hold every pass off for more than a second are said (Late()); one late frame, which
    // holds them off for less, never is; the first pass after them ends it
    const auto frames = [&](Cadence& c, int64_t& t, int64_t until, int64_t lateEvery, bool& said)
    {
      int64_t lastLate = t;
      while (t < until)
      {
        const bool late = lateEvery > 0 && t - lastLate >= lateEvery;
        t += static_cast<int64_t>(late ? period * 2.0 : period);
        if (late)
          lastLate = t;
        c.Frame(t, period, false, false, true);
        said = said || c.Late(t);
      }
    };
    Cadence one;
    int64_t t = 0;
    bool said = false;
    frames(one, t, 2000000, 0, said);
    t += static_cast<int64_t>(period * 2.0);
    one.Frame(t, period, false, false, true);
    frames(one, t, 6000000, 0, said);
    expect(!said, "one late frame: not said");
    Cadence many;
    t = 0;
    said = false;
    frames(many, t, 1000000, 0, said);
    const int64_t first = t;
    bool early = false;
    frames(many, t, first + 900000, 500000, early);
    frames(many, t, first + 3000000, 500000, said);
    expect(!early && said && many.Late(t), "late frames every half a second: said after more than a second, not before");
    t += static_cast<int64_t>(period);
    many.Frame(t, period, false, false, true);
    const bool still = many.Late(t);
    for (const int64_t end = t + 1100000; t < end;)
    {
      t += static_cast<int64_t>(period);
      many.Frame(t, period, false, false, true);
    }
    expect(still && !many.Late(t), "said while the late frames hold the passes off; no longer once frames are on time "
                                   "for a second");
  }
  {
    // (3.0) somebody who looks from a phone alone: a pass every 480 ms at most, each frame told to the cadence all the
    // same. One told only every 480 ms took each of them for a late one, and rested for the film's sake after 10 s
    for (const double hz : {23.976, 24.0, 25.0, 50.0, 59.94, 60.0})
    {
      const double each = 1e6 / hz;
      Cadence c;
      int passes = 0;
      int64_t last = -1;
      int64_t nearest = INT64_MAX;
      for (int f = 0; f < static_cast<int>(60 * hz); ++f)
      {
        const int64_t t = static_cast<int64_t>(f * each);
        if (c.Frame(t, each, false, false, true, 480000) != Cadence::Skip::NONE)
          continue;
        ++passes;
        if (last >= 0)
          nearest = std::min(nearest, t - last);
        last = t;
      }
      expect(passes >= 115 && passes <= 126 && nearest >= 480000 && c.Lates() == 0 && !c.Stopped(),
             "from afar: a pass every 480 ms or a little more for a minute, no frame taken for a late one");
    }
    Cadence slow;
    slow.Cost(0, 0.2 * period, 0.0, period);
    slow.Cost(0, 0.2 * period, 0.0, period);
    slow.Cost(0, 0.2 * period, 0.0, period);
    slow.Cost(0, 0.2 * period, 0.0, period);
    slow.Cost(0, 0.2 * period, 0.0, period);
    expect(slow.Interval() == 4 * Cadence::BASE_US, "a GPU that has little time: rarer still");
    int passes = 0;
    for (int f = 0; f < 300; ++f)
      passes += slow.Frame(static_cast<int64_t>(f * period), period, false, false, true, 480000) == Cadence::Skip::NONE;
    expect(passes == 5, "... and what is asked for from afar never makes it more often (one a second)");
    Cadence paused;
    passes = 0;
    for (int f = 0; f < 600; ++f)
      passes += paused.Frame(static_cast<int64_t>(f * period), period, true, false, true, 480000) == Cadence::Skip::NONE;
    expect(passes == 10, "from afar in pause: one a second, as before");
  }
  {
    // (3.0) ... and the film on the screen goes first, on a GPU that has no time for both: the second frame that comes
    // late right after a pass is the last one that somebody afar costs, and the first one if they look again
    const auto look = [&](Cadence& c, int64_t& t, bool seek)
    {
      // passes, each with the frame after it late; how many before it stops, in 100 of them
      for (int late = 1; late <= 100; ++late)
      {
        for (int f = 0; f < 600; ++f)
          if (c.Frame(t += static_cast<int64_t>(period), period, false, false, true, 480000) == Cadence::Skip::NONE)
            break;
        c.Frame(t += static_cast<int64_t>(period * 2.5), period, false, false, true, 480000);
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
    expect(look(c, t, false) == 2 && c.StoppedNow(), "from afar: stopped at the second late frame after a pass");
    expect(c.Frame(t += static_cast<int64_t>(period), period, false, false, true, 480000) == Cadence::Skip::STOPPED &&
               !c.StoppedNow(),
           "... it stays so, and only that frame is the one that stopped it");
    Cadence again;
    again.Wary();
    t = 0;
    expect(look(again, t, false) == 1, "looked at again in the same video: at the first one");
    again.Cut(true, false);
    expect(!again.Stopped() && look(again, t, false) == 2, "another video begins anew");
    Cadence rare;
    t = 0;
    for (int i = 0; i < 20; ++i)
    {
      while (rare.Frame(t += static_cast<int64_t>(period), period, false, false, true, 480000) != Cadence::Skip::NONE)
        ;
      rare.Frame(t += static_cast<int64_t>(period * 2.5), period, false, false, true, 480000);
      for (const int64_t end = t + Cadence::CLEAN_US + 1000000; t < end;)
        rare.Frame(t += static_cast<int64_t>(period), period, false, false, true, 480000);
    }
    expect(!rare.Stopped(), "one now and then, of something else: not stopped");
    Cadence seeks;
    t = 0;
    expect(look(seeks, t, true) == 0 && look(seeks, t, false) == 2,
           "a frame late because of a seek is not a pass's: none of a hundred stops it, nor counts for the next one");
    Cadence before;
    t = 0;
    int stopped = 0;
    for (int i = 0; i < 50; ++i)
    {
      while (before.Frame(t += static_cast<int64_t>(period), period, false, false, true, 480000) != Cadence::Skip::NONE &&
             !before.Stopped())
        ;
      before.Cut(false, false);
      before.Frame(t += 700000, period, false, false, true, 480000);
      stopped += before.Stopped();
    }
    expect(stopped == 0 && before.Lates() == 0, "... nor one whose seek is known before it is told");
    Cadence dialog;
    t = 0;
    int lates = 0;
    while (!dialog.Stopped() && lates < 100)
    {
      while (dialog.Frame(t += static_cast<int64_t>(period), period, false, false, true) != Cadence::Skip::NONE)
        ;
      dialog.Frame(t += static_cast<int64_t>(period * 2.5), period, false, false, true);
      ++lates;
    }
    expect(lates == 7, "the dialog, that somebody opened over the film, makes its passes lighter first, as before");
  }
  {
    Cadence c;
    expect(c.Frame(0, 16667, false, true, true) == Cadence::Skip::BUSY, "busy: no pass");
    expect(c.Frame(16667, 16667, false, false, false) == Cadence::Skip::NOT_READY, "not ready: no pass");
  }
}

// What the film leaves for somebody who looks from a phone (times in ms)
void TheRoom()
{
  const double film = 1000.0 / 24, sixty = 1000.0 / 60;
  struct Took
  {
    std::vector<double> direct{}, picture{}, covered{}, pass{};
    bool ahead = false;
  };
  const auto of = [](const Took& t)
  {
    FilmRoom r;
    for (const double ms : t.pass)
      r.Pass(ms);
    for (const double ms : t.covered)
      r.Frame(ms, FilmFrame::COVERED, t.ahead);
    for (const double ms : t.picture)
      r.Frame(ms, FilmFrame::PICTURE, t.ahead);
    for (const double ms : t.direct)
      r.Frame(ms, FilmFrame::DIRECT, t.ahead);
    return r;
  };
  expect(!FilmRoom().Fits(film, true, true, true) && !FilmRoom().Fits(film, true, false, true),
         "room: nothing before a frame of the film was timed");
  expect(FilmRoom().Fits(film, true, true, false) && FilmRoom().Fits(film, false, false, false) &&
             of({.pass = {8}}).Fits(sixty, false, false, false) && !of({.pass = {9}}).Fits(sixty, false, false, false),
         "room: frames that are never timed: as before, but no pass of more than half of the time");
  // an RTX 4080 SUPER at 24 Hz: about 5 ms packed as it is drawn, 23 to 36 as a picture, 6.4 a pass
  const FilmRoom strong = of({.direct = {4.8, 5.2, 4.8, 7.1}, .picture = {23, 28, 36, 27, 36}, .pass = {6.4, 6.2}});
  expect(strong.Fits(film, true, true, true), "room: the picture in one frame and the pass in the next fit");
  expect(!strong.Fits(film, true, false, true), "... and not the two in one");
  expect(!strong.Fits(sixty, true, true, true), "... nor the picture alone at 60 Hz");
  expect(of({.direct = {4.8}}).Fits(film, true, true, true) && !of({.direct = {11}}).Fits(film, true, true, true),
         "room: no picture was seen yet: tried only where the film leaves most of the time");
  expect(!of({.direct = {4.8}}).Fits(sixty, true, true, true) &&
             of({.direct = {4.8}, .covered = {9, 10}}).Fits(sixty, true, true, true) &&
             !of({.direct = {4.8}, .covered = {16, 17}}).Fits(sixty, true, true, true),
         "... or where one with the menus over it was seen to fit");
  const std::vector<double> full{30, 31, 30, 32};
  expect(!of({.direct = full, .pass = {4}}).Fits(film, true, true, true), "room: a GPU that the film fills: nothing is tried");
  expect(!of({.direct = full, .picture = {39, 40}, .pass = {4}}).Fits(film, true, true, true),
         "... nor once a picture was seen to take too long");
  expect(of({.direct = full, .picture = {39, 40}, .pass = {4}, .ahead = true}).Fits(film, true, true, true),
         "... but presented a frame ahead, one that is slow fits");
  expect(!of({.direct = full, .picture = {60, 61}, .pass = {4}, .ahead = true}).Fits(film, true, true, true),
         "... though not any one");
  expect(!of({.direct = {35, 35}, .picture = {20, 20}, .pass = {4}}).Fits(film, true, true, true),
         "room: the pass beside the film of the next frame has to fit too");
  expect(of({.picture = {20, 20}, .pass = {8}}).Fits(film, true, true, true) &&
             !of({.picture = {30, 30}, .pass = {8}}).Fits(film, true, true, true),
         "... also where every frame is made as a picture");
  expect(of({.direct = {5}, .covered = {24, 25}, .pass = {8}}).Fits(film, true, false, true) &&
             !of({.direct = {5}, .picture = {20}, .covered = {30, 31}, .pass = {8}}).Fits(film, true, false, true),
         "room: a frame with the menus over it, and the pass, together");
  // a picture that Hades maps is read as it goes out
  expect(of({.direct = {20, 21}, .pass = {8}}).Fits(film, false, false, false) &&
             !of({.direct = {32, 33}, .pass = {8}}).Fits(film, false, false, false),
         "room: a film that Hades maps, and the pass, together");
  expect(of({.direct = {30, 30}}).Fits(film, false, false, false) && !of({.direct = {32, 32}}).Fits(film, false, false, false),
         "room: before a pass came back, one is taken to cost as much as some");
  FilmRoom one = of({.direct = {5, 5, 5, 5}, .picture = {28, 28, 28, 60}, .pass = {6}});
  expect(one.Fits(film, true, true, true), "room: a single long frame says little");
  one.Frame(58, FilmFrame::PICTURE, false);
  expect(!one.Fits(film, true, true, true), "... two of the last eight do not");
  for (int i = 0; i < 7; ++i)
    one.Frame(28, FilmFrame::PICTURE, false);
  expect(one.Fits(film, true, true, true), "... and they are forgotten");
  one = of({.direct = {5}, .covered = {39, 39}, .pass = {6}});
  one.Frame(20, FilmFrame::PICTURE, false);
  expect(!one.Fits(film, true, false, true), "room: the menus over the film take too much");
  for (int i = 0; i < 48; ++i)
    one.Frame(5, FilmFrame::DIRECT, false);
  expect(one.Fits(film, true, false, true), "... and once they are gone for a while, it no longer counts");
  one = of({.direct = full, .picture = {39, 40}, .pass = {4}});
  one.Another();
  one.Frame(5, FilmFrame::DIRECT, false);
  expect(one.Fits(film, true, true, true), "room: another film: nothing of the one before it");

  // the cadence with it
  const double period = film * 1000;
  Cadence c;
  int64_t t = 0;
  bool any = false, said = false;
  for (int f = 0; f < 240; ++f)
  {
    any |= c.Frame(t += static_cast<int64_t>(period), period, false, false, true, 480000, false) == Cadence::Skip::NONE;
    said |= c.Late(t);
  }
  expect(!any && said && !c.Stopped() && c.Lates() == 0 && c.Skipped(Cadence::Skip::NO_ROOM) == 240,
         "no room: no pass, it is said, and nothing is stopped");
  expect(c.Frame(t += static_cast<int64_t>(period), period, true, false, true, 480000, false) == Cadence::Skip::NONE,
         "... in pause there is");
  expect(!c.Late(t), "... and it is no longer said");
  for (int f = 0; f < 60 && !any; ++f)
    any = c.Frame(t += static_cast<int64_t>(period), period, false, false, true, 480000, true) == Cadence::Skip::NONE;
  expect(any, "... and once there is while it plays, it measures again");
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
  TheWholeFilm();
  TheCadence();
  TheRoom();
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
