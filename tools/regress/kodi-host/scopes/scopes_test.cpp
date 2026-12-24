// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// scopes_test.cpp: the arithmetic of the video analyser (xbmc/cores/VideoPlayer/VideoRenderers/HadesScopes.h of the
// Kodi tree) with pictures made here: the curves (PQ, HLG, SDR) at their known points, the weights of the
// primaries (a signal's own in its luminance), a grey ramp whose luminance comes back as its own codes, colour bars of SDR in limited range in the
// waveform, colours of BT.709, P3 and BT.2020 where the CIE chart has them, the highlights at the output's limit
// and the shadows at black (the marks and their parts), the numbers of a pass, Y'CbCr of the input to R'G'B', the
// grid of samples of a picture, the history, the pictures of the graphs, and the cadence: at most four passes a
// second, one a second in pause (whatever the GPU), none for a second after a late frame, lighter and then rarer when late or costly,
// stopped where late frames keep following the lightest passes. Prints a line per failed check, PASSED or
// FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/HadesScopes.h"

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
  { return acc[OFF_WAVE + (static_cast<uint32_t>(plane) * WAVE_COLUMNS + column) * WAVE_LEVELS + level]; };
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
  img.Reset(512, 256);
  DrawWaveform(img, acc.data(), WaveMode::PARADE, 72, s);
  // (the white bar in the red part, the blue bar, column 208, in the blue part)
  const uint32_t red = img.Get(10, 255 - (hi >> 2)), blue = img.Get(340 + 208 * 170 / 256, 255 - (hi >> 2));
  expect((red >> 24) && ((red >> 16) & 0xFF) > 0x80 && (red & 0xFF) < 0x40, "the parade: red on the left");
  expect((blue >> 24) && (blue & 0xFF) > 0x80 && ((blue >> 16) & 0xFF) < 0x40, "the parade: blue on the right");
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
  Image img, empty;
  img.Reset(256, 288);
  empty.Reset(256, 288);
  DrawChromaticity(img, acc.data(), nullptr);
  const std::vector<uint32_t> none(WORDS, 0);
  DrawChromaticity(empty, none.data(), nullptr);
  const auto dots = [&](double x, double y)
  {
    const int px = static_cast<int>(x / CIE_X_SPAN * 256), py = 287 - static_cast<int>(y / CIE_Y_SPAN * 288);
    int n = 0;
    for (int j = py - 3; j <= py + 3; ++j)
      for (int i = px - 3; i <= px + 3; ++i)
        n += img.Get(i, j) != empty.Get(i, j);
    return n;
  };
  // (the greens are corners of the triangles, drawn over their dots: their dots are looked for around them)
  int all = 0;
  for (size_t i = 0; i < img.pixels.size(); ++i)
    all += img.pixels[i] != empty.pixels[i];
  expect(dots(0.170, 0.797) >= 2 && dots(0.300, 0.600) >= 2 && all == dots(0.170, 0.797) + dots(0.300, 0.600),
         "the chart: dots where the samples are, none elsewhere");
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
  Image marks;
  const bool any = DrawClipMarks(marks, acc.data(), p);
  expect(any && marks.Get(0, 0) == 0x90FF2020u && marks.Get(127, 71) == 0x902060FFu && marks.Get(127, 0) == 0u,
         "the marks: red top left, blue bottom right, none elsewhere");
  expect(marks.Get(63, 35) == 0x90FF2020u && marks.Get(64, 35) == 0u && marks.Get(63, 36) == 0u,
         "the marks end where the quarter does");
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

static void HistoryAndGraphs()
{
  History h;
  for (int i = 0; i < 300; ++i)
    h.Add({static_cast<float>(i), 1.0f, -1.0f, -1.0f});
  expect(h.Count() == HISTORY && h.At(0).outPeak == 60.0f && h.At(HISTORY - 1).outPeak == 299.0f,
         "the history keeps the last 240");
  Image img;
  img.Reset(480, 120);
  DrawHistory(img, h, true, 100.0);
  bool lit = false;
  for (int y = 0; y < 120; ++y)
    lit = lit || img.Get(479, y) == DRAW::LUMA;
  expect(lit, "the history: the newest peak on the right");
  Signal s;
  s.transfer = Transfer::PQ;
  const Params p = ParamsOf(s, 1, 16, 1000.0);
  const auto acc = Count(p, [](int x, int) { return std::array<int, 3>{x * 4, x * 4, x * 4}; });
  Image hist;
  hist.Reset(512, 160);
  DrawHistogram(hist, 0, 160, acc.data(), s, 1020, p.highCode);
  expect(hist.Get(static_cast<int>((p.highCode + 0.5) * 512 / 1024.0), 80) == DRAW::LIMIT, "the histogram: the limit");
  expect(hist.Get(static_cast<int>(1020.5 * 512 / 1024.0), 80) == DRAW::PEAK, "the histogram: the peak");
  expect(hist.Get(100, 159) == DRAW::FILL, "the histogram: filled");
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
    Cadence c;
    expect(c.Frame(0, 16667, false, true, true) == Cadence::Skip::BUSY, "busy: no pass");
    expect(c.Frame(16667, 16667, false, false, false) == Cadence::Skip::NOT_READY, "not ready: no pass");
  }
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
  HistoryAndGraphs();
  TheCadence();
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
