/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of the 3D LUT of each display (windowing/gbm/DisplayLut.h): which outputs take a LUT and
 * of which kind (the SDR that Kodi's own renderer draws too; never native Dolby Vision that the TV maps, HDR that the
 * display maps itself, nor the videos of the DRM PRIME decoder), a LUT whose file says it was made for another kind of
 * picture refused, the LUTs of each display
 * kept apart (one display's never applied to another), and the line of the player information. And a calibration that is
 * a matrix (DisplayLutMatrix.h): what text is one, the .cube made of it, point by point, and how far a picture through it
 * is from the matrix itself (in dE ITP, ITU-R BT.2124: 1 is what an eye just sees).
 *   g++ -std=c++20 -Wall -Wextra -Werror -I <kodi>/xbmc -o t display_lut_test.cpp && ./t
 */
#include "windowing/gbm/DisplayLut.h"
#include "windowing/gbm/DisplayLutMatrix.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

using namespace KODI::WINDOWING::GBM::DISPLAY_LUT;
static int g_checks = 0, g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

//! The points of a .cube, red first
static std::vector<std::array<double, 3>> PointsOf(const std::string& cube, std::string& head)
{
  std::vector<std::array<double, 3>> points;
  for (size_t at = 0; at < cube.size();)
  {
    const size_t end = cube.find('\n', at);
    const char* line = cube.c_str() + at;
    if (*line >= '0' && *line <= '9')
    {
      char* next = nullptr;
      std::array<double, 3> rgb{};
      rgb[0] = std::strtod(line, &next);
      rgb[1] = std::strtod(next, &next);
      rgb[2] = std::strtod(next, nullptr);
      points.push_back(rgb);
    }
    else
      head.append(cube, at, end + 1 - at);
    at = end + 1;
  }
  return points;
}

//! Between them, as it is drawn: in tetrahedra
static std::array<double, 3> Through(const std::vector<std::array<double, 3>>& points, const std::array<double, 3>& in)
{
  constexpr int N = MATRIX_POINTS;
  std::array<int, 3> i{}, order{0, 1, 2};
  std::array<double, 3> f{}, out{};
  for (size_t c = 0; c < 3; ++c)
  {
    i[c] = std::min(static_cast<int>(in[c] * (N - 1)), N - 2);
    f[c] = in[c] * (N - 1) - i[c];
  }
  std::sort(order.begin(), order.end(), [&f](int a, int b) { return f[a] > f[b]; });
  double before = 1.0;
  for (int step = 0; step <= 3; ++step)
  {
    const double here = step < 3 ? f[order[step]] : 0.0;
    const auto& point = points[static_cast<size_t>((i[2] * N + i[1]) * N + i[0])];
    for (size_t c = 0; c < 3; ++c)
      out[c] += (before - here) * point[c];
    before = here;
    if (step < 3)
      ++i[order[step]];
  }
  return out;
}

//! ITU-R BT.2124, of two signals: SDR of 100 cd/m2 in BT.709, or PQ in BT.2020
static double DeltaE(Transfer transfer, const std::array<double, 3>& a, const std::array<double, 3>& b)
{
  const auto itp = [transfer](const std::array<double, 3>& rgb)
  {
    double r = ToLight(transfer, std::clamp(rgb[0], 0.0, 1.0)), g = ToLight(transfer, std::clamp(rgb[1], 0.0, 1.0)),
           u = ToLight(transfer, std::clamp(rgb[2], 0.0, 1.0));
    if (transfer != Transfer::PQ)
    {
      const std::array<double, 3> in{r, g, u};
      r = (0.6274 * in[0] + 0.3293 * in[1] + 0.0433 * in[2]) / 100.0;
      g = (0.0691 * in[0] + 0.9195 * in[1] + 0.0114 * in[2]) / 100.0;
      u = (0.0164 * in[0] + 0.0880 * in[1] + 0.8956 * in[2]) / 100.0;
    }
    const auto pq = [](double light) { return ToSignal(Transfer::PQ, std::max(light, 0.0)); };
    const double l = pq((1688 * r + 2146 * g + 262 * u) / 4096), m = pq((683 * r + 2951 * g + 462 * u) / 4096),
                 s = pq((99 * r + 309 * g + 3688 * u) / 4096);
    return std::array<double, 3>{(l + m) / 2, (6610 * l - 13613 * m + 7003 * s) / 8192, (17933 * l - 17390 * m - 543 * s) / 4096};
  };
  const auto x = itp(a), y = itp(b);
  return 720 * std::sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]));
}

static void Matrices()
{
  std::string why;
  const Matrix want{0.98, 0.02, 0.0, 0.01, 0.97, 0.02, -0.01, 0.0, 0.95};
  for (const char* text : {"0.98 0.02 0 0.01 0.97 0.02 -0.01 0 0.95", "0.98,0.02,0\n0.01,0.97,0.02\r\n-0.01,0,0.95\r\n",
                           "[[0.98, 0.02, 0.0], [0.01, 0.97, 0.02], [-0.01, 0.0, 0.95]]", "0,98 0,02 0\n0,01 0,97 0,02\n-0,01 0 0,95",
                           "0,98; 0,02; 0; 0,01; 0,97; 0,02; -0,01; 0; 0,95", "# of my meter\n+0.98\t2e-2 0 0\n0.01 0.97 0.02 0\n-0.01 0 0.95 0"})
  {
    const auto got = ParseMatrix(text, why);
    Check(got && *got == want, std::string("matrix: ") + text + " is not taken as it is");
  }
  for (const char* text : {"", "0.98", "1 0 0 0 1 0 0 0", "1 0 0 0 1 0 0 0 1 0", "1 0 0 0 1 0 0 0 x", "1 0 0 0 1 0 0 0 nan", "1 0 0 0 1 0 0 0 inf",
                           "1 0 0 0 1 0 0 0 9", "1 0 0 0.1 0 1 0 0 0 0 1 0", "1 0 0 0 1 0 0 0 1e999", "1 0 0 0 1 0 0 0 1.0.0", "LUT_3D_SIZE 2"})
  {
    why.clear();
    Check(!ParseMatrix(text, why) && !why.empty(), std::string("matrix: ") + text + " is taken for one");
  }
  Check(std::abs(ToSignal(Transfer::PQ, 0.01) - 0.508078) < 1e-6 && std::abs(ToLight(Transfer::PQ, 0.508078) - 0.01) < 1e-7 &&
            std::abs(ToSignal(Transfer::PQ, 1.0) - 1.0) < 1e-12 && ToLight(Transfer::PQ, 0.0) == 0.0,
        "matrix: PQ as SMPTE ST 2084 has it (100 cd/m2 is 0.508078)");
  // (a red of 50 % whose light is taken to nine tenths, in a gamma of 2.4: 0.5 x 0.9 ^ (1 / 2.4))
  const auto red = ThroughMatrix({0.9, 0, 0, 0, 1, 0, 0, 0, 1}, Transfer::GAMMA_24, {0.5, 0.25, 0});
  Check(std::abs(red[0] - 0.478525) < 1e-5 && std::abs(red[1] - 0.25) < 1e-12 && red[2] == 0.0,
        "matrix: the light of red, and only it");
  const auto crossed = ThroughMatrix({1, 0, 0, 0.1, 1, 0, 0, 0, 1}, Transfer::GAMMA_22, {1, 0, 0});
  Check(std::abs(crossed[1] - 0.351119) < 1e-5 && crossed[2] == 0.0, "matrix: a row makes one of the colours that go out");

  struct Case
  {
    const char* what;
    Matrix matrix;
  };
  // (what a meter gives for a good display; and BT.709 shown by a display of DCI-P3)
  for (const Case& one : {Case{"a small correction", {0.97, 0.02, 0.01, 0.015, 0.965, 0.02, -0.01, 0.03, 0.90}},
                          Case{"BT.709 on a display of DCI-P3", {0.8225, 0.1774, 0, 0.0332, 0.9669, 0, 0.0171, 0.0724, 0.9108}}})
    for (const Transfer transfer : {Transfer::GAMMA_24, Transfer::GAMMA_22, Transfer::PQ})
    {
      const std::string name = std::string(one.what) + (transfer == Transfer::PQ ? ", PQ" : transfer == Transfer::GAMMA_24 ? ", 2.4" : ", 2.2");
      std::string head;
      const std::string cube = CubeOf(one.matrix, transfer, "a \"b\"\nc");
      const auto points = PointsOf(cube, head);
      Check(points.size() == size_t{65} * 65 * 65 && head.starts_with("TITLE \"a  b  c\"\n# LibreELEC Hades: full range\n") && head.ends_with("\nLUT_3D_SIZE 65\n") &&
                cube.size() < size_t{16} << 20,
            name + ": a .cube of 65 points a side, that says its range");
      if (points.size() != size_t{65} * 65 * 65)
        continue;
      double apart = 0.0, worst = 0.0, sum = 0.0;
      for (int k = 0; k < 65 * 65 * 65; k += 11)
      {
        const auto exact = ThroughMatrix(one.matrix, transfer, {k % 65 / 64.0, k / 65 % 65 / 64.0, k / 65 / 65 / 64.0});
        for (size_t c = 0; c < 3; ++c)
          apart = std::max(apart, std::abs(exact[c] - points[static_cast<size_t>(k)][c]));
      }
      Check(apart <= 0.51e-6, name + ": its points are the matrix");
      std::mt19937 random(1);
      std::uniform_real_distribution<double> any(0.0, 1.0);
      constexpr int COLOURS = 100000;
      for (int k = 0; k < COLOURS; ++k)
      {
        const std::array<double, 3> in{any(random), any(random), any(random)};
        const double e = DeltaE(transfer, Through(points, in), ThroughMatrix(one.matrix, transfer, in));
        worst = std::max(worst, e);
        sum += e;
      }
      std::printf("matrix, %s: dE ITP %.3f at most, %.4f on average, of %d colours\n", name.c_str(), worst, sum / COLOURS, COLOURS);
      Check(worst < 1.5 && sum / COLOURS < 0.03, name + ": a picture through it is not seen apart from the matrix itself");
    }
}

int main()
{
  Matrices();

  // --- which outputs take a LUT, and of which kind
  Check(TakeOf(Output::SDR_MAPPED).lut && TakeOf(Output::SDR_MAPPED).kind == Kind::SDR,
        "HDR or Dolby Vision mapped to SDR takes the LUT for SDR");
  Check(TakeOf(Output::SDR_AS_IS).lut && TakeOf(Output::SDR_AS_IS).kind == Kind::SDR,
        "an SDR video drawn by the bridge takes the LUT for SDR");
  Check(TakeOf(Output::HDR_MAPPED).lut && TakeOf(Output::HDR_MAPPED).kind == Kind::HDR,
        "HDR mapped to the display takes the LUT for HDR");
  Check(TakeOf(Output::DV_LOW_LATENCY).lut && TakeOf(Output::DV_LOW_LATENCY).kind == Kind::HDR,
        "Dolby Vision Low-Latency takes the LUT for HDR");
  Check(!TakeOf(Output::DV_TV_LED).lut && TakeOf(Output::DV_TV_LED).why == Reason::TV_LED,
        "native Dolby Vision that the TV maps takes none, and says why");
  Check(!TakeOf(Output::HDR_DISPLAY_MAPS).lut && TakeOf(Output::HDR_DISPLAY_MAPS).why == Reason::DISPLAY_MAPS,
        "HDR that the display maps itself takes none, and says why");
  Check(TakeOf(Output::KODI_SDR).lut && TakeOf(Output::KODI_SDR).kind == Kind::SDR,
        "an SDR picture that Kodi's own renderer draws (an SDR video, HDR tone mapped by its shaders) takes the LUT "
        "for SDR");
  Check(!TakeOf(Output::KODI_HDR).lut && TakeOf(Output::KODI_HDR).why == Reason::DISPLAY_MAPS &&
            TakeOf(Output::KODI_HDR).kind == Kind::HDR,
        "HDR that Kodi's renderer passes through to the display takes none: the display maps it, and says why");
  Check(!TakeOf(Output::PRIME).lut && TakeOf(Output::PRIME).why == Reason::PRIME_DECODER &&
            TakeOf(Output::PRIME).kind == Kind::SDR,
        "a video of the DRM PRIME decoder takes none (no pass of Kodi's video shaders), and says why");
  Check(!TakeOf(Output::NONE).lut && TakeOf(Output::NONE).why == Reason::NONE, "no video: nothing");
  // (3.0: what the user adjusted is the display's SDR, not SDR inside its HDR)
  Check(!TakeOf(Output::SDR_IN_HDR).lut && TakeOf(Output::SDR_IN_HDR).why == Reason::IN_HDR &&
            TakeOf(Output::SDR_IN_HDR).kind == Kind::SDR && static_cast<int>(Reason::IN_HDR) == static_cast<int>(Reason::LOADING) + 1,
        "an SDR picture that goes out inside HDR takes none, and says why, with a reason after those of before");

  // --- what a file says it was made for
  std::string why;
  Check(Fits(Kind::HDR, SIGNAL_UNKNOWN, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT709) == Reason::NONE,
        "HDR: a .cube that says nothing is taken for the kind it is chosen for");
  Check(Fits(Kind::HDR, SIGNAL_PQ, GAMUT_BT2020, GAMUT_BT709, GAMUT_BT709) == Reason::NONE,
        "HDR: a LUT of PQ in BT.2020 fits");
  Check(Fits(Kind::HDR, SIGNAL_SDR, GAMUT_BT709, GAMUT_BT709, GAMUT_BT709, &why) == Reason::OTHER_KIND &&
            why.find("SDR") != std::string::npos,
        "HDR: a LUT of SDR is refused, and why names SDR");
  Check(Fits(Kind::HDR, SIGNAL_HLG, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT709) == Reason::OTHER_KIND,
        "HDR: a LUT of HLG is refused (the output that the bridge maps is PQ)");
  Check(Fits(Kind::HDR, SIGNAL_PQ, GAMUT_P3_D65, GAMUT_BT709, GAMUT_BT709) == Reason::OTHER_KIND,
        "HDR: a LUT whose primaries are not BT.2020 is refused");
  Check(Fits(Kind::SDR, SIGNAL_PQ, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT709, &why) == Reason::OTHER_KIND &&
            why.find("PQ") != std::string::npos,
        "SDR: a LUT of PQ is refused, and why names PQ");
  Check(Fits(Kind::SDR, SIGNAL_HLG, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT709) == Reason::OTHER_KIND,
        "SDR: a LUT of HLG is refused");
  Check(Fits(Kind::SDR, SIGNAL_UNKNOWN, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT709) == Reason::NONE,
        "SDR: a .cube made (the setting says) for BT.709, on an SDR output in BT.709, fits");
  Check(Fits(Kind::SDR, SIGNAL_UNKNOWN, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT2020, &why) == Reason::OTHER_KIND &&
            why.find("setting") != std::string::npos,
        "SDR: a .cube made for BT.709 on an SDR output in BT.2020 is refused, and why says the setting said it");
  Check(Fits(Kind::SDR, SIGNAL_UNKNOWN, GAMUT_UNKNOWN, GAMUT_BT2020, GAMUT_BT2020) == Reason::NONE,
        "SDR: a .cube made (the setting says) for BT.2020 on an SDR output in BT.2020 fits");
  Check(Fits(Kind::SDR, SIGNAL_SDR, GAMUT_P3_D65, GAMUT_BT709, GAMUT_P3_D65) == Reason::NONE,
        "SDR: a file that says DCI-P3 fits an SDR output in DCI-P3 whatever the setting says");
  Check(Fits(Kind::SDR, SIGNAL_SDR, GAMUT_BT709, GAMUT_P3_D65, GAMUT_P3_D65, &why) == Reason::OTHER_KIND &&
            why.find("its file says so") != std::string::npos,
        "SDR: a file that says BT.709 is refused on an SDR output in DCI-P3, whatever the setting says");
  // (a 1D LUT alone, a curve of each channel: any gamut, its signal still checked)
  Check(Fits(Kind::SDR, SIGNAL_UNKNOWN, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT2020, nullptr, true) == Reason::NONE,
        "SDR: a 1D LUT alone (.cal, LUT_1D_SIZE) fits an SDR output in BT.2020, whatever the gamut setting says");
  Check(Fits(Kind::SDR, SIGNAL_UNKNOWN, GAMUT_UNKNOWN, GAMUT_BT2020, GAMUT_P3_D65, nullptr, true) == Reason::NONE,
        "SDR: a 1D LUT alone fits an SDR output in DCI-P3");
  Check(Fits(Kind::SDR, SIGNAL_PQ, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT709, nullptr, true) == Reason::OTHER_KIND,
        "SDR: a 1D LUT that says it is of PQ is still refused");
  Check(Fits(Kind::HDR, SIGNAL_SDR, GAMUT_UNKNOWN, GAMUT_BT709, GAMUT_BT709, nullptr, true) == Reason::OTHER_KIND,
        "HDR: a 1D LUT that says it is of SDR is still refused");
  Check(GamutOfSetting(0) == GAMUT_BT709 && GamutOfSetting(1) == GAMUT_BT2020 && GamutOfSetting(2) == GAMUT_P3_D65 &&
            GamutOfSetting(7) == GAMUT_BT709,
        "the gamut of the settings of SDR (0 BT.709, 1 BT.2020, 2 DCI-P3; anything else BT.709)");

  // --- the LUTs of each display
  const std::string lg = "LG Electronics / LG TV SSCR2", jvc = "JVC KENWOOD / DLA-NZ8";
  CDisplayLutMemory m;
  Check(m.Text().empty() && m.Of(lg, Kind::SDR).empty() && !m.Knows(lg), "nothing noted at first");
  Check(m.Remember(lg, Kind::HDR, "/storage/luts/lg-hdr.cube"), "the LUT for HDR of the TV noted");
  Check(!m.Remember(lg, Kind::HDR, "/storage/luts/lg-hdr.cube"), "the same again: nothing changes");
  Check(m.Remember(jvc, Kind::SDR, "/storage/luts/jvc-sdr.3dlut"), "the LUT for SDR of the projector noted");
  Check(m.Of(lg, Kind::HDR) == "/storage/luts/lg-hdr.cube" && m.Of(lg, Kind::SDR).empty() &&
            m.Of(jvc, Kind::SDR) == "/storage/luts/jvc-sdr.3dlut" && m.Of(jvc, Kind::HDR).empty(),
        "each display has its own LUTs of each kind");
  Check(PathFor(m, jvc, Kind::HDR, "/storage/luts/lg-hdr.cube").empty(),
        "the projector has no LUT for HDR: the TV's, in the setting, is not applied to it");
  Check(PathFor(m, lg, Kind::HDR, "") == "/storage/luts/lg-hdr.cube", "the TV's own LUT, whatever the setting");
  Check(PathFor(m, "Unknown / Display", Kind::SDR, "/x.cube").empty(),
        "a display not seen has no LUT, whatever the setting");
  Check(PathFor(m, "", Kind::SDR, "/x.cube") == "/x.cube",
        "a display not known by its EDID (no key): the setting's LUT");
  CDisplayLutMemory n;
  n.Parse(m.Text() + "garbage line\nkey\tother\t/p\n\t\tx\nkey\tsdr\t\n" + "a\tsdr\tb\tc\n");
  Check(n.Text() == m.Text(), "the file read back as it was written; lines that are not of it left out");
  n.Parse(std::string("x\tsdr\t/a.cube\r\n"));
  Check(n.Of("x", Kind::SDR) == "/a.cube", "a line that ends in CR LF");
  Check(m.Remember(lg, Kind::HDR, ""), "the LUT for HDR of the TV taken away");
  Check(m.Of(lg, Kind::HDR).empty() && m.Of(jvc, Kind::SDR) == "/storage/luts/jvc-sdr.3dlut",
        "... and nothing else changes");
  Check(!m.Remember(lg, Kind::SDR, "/a\tb.cube") && !m.Remember("", Kind::SDR, "/a.cube"),
        "a path with a tab, or no display: not noted");
  // (a file that was deleted, and that two displays had)
  CDisplayLutMemory two;
  two.Remember(lg, Kind::SDR, "/a.cube");
  two.Remember(lg, Kind::HDR, "/b.cube");
  two.Remember(jvc, Kind::HDR, "/a.cube");
  Check(two.Paths() == std::vector<std::string>{"/a.cube", "/b.cube", "/a.cube"}, "the files of all the displays");
  Check(two.Forget("/a.cube") && two.Paths() == std::vector<std::string>{"/b.cube"} && two.Of(lg, Kind::HDR) == "/b.cube" &&
            !two.Forget("/a.cube"),
        "a file that was deleted is of no display, and the others stay");
  CDisplayLutMemory big;
  for (size_t i = 0; i <= CDisplayLutMemory::LIMIT; ++i)
    big.Remember("display " + std::to_string(i), Kind::SDR, "/lut" + std::to_string(i) + ".cube");
  Check(!big.Knows("display 0") && big.Knows("display 1") &&
            big.Knows("display " + std::to_string(CDisplayLutMemory::LIMIT)),
        "the displays used last are kept, LIMIT of them");

  // --- the line of the player information
  Check(Line("/storage/luts/a.cube", Reason::APPLIED, "x") == "a.cube", "applied: the name of the file");
  Check(Line("/storage/luts/a.cube", Reason::TV_LED, "not applied: Dolby Vision that the TV maps") ==
            "not applied: Dolby Vision that the TV maps",
        "not applied: why (the file is in kodi.log)");
  Check(Line("/storage/luts/a.cube", Reason::OFF, "x").empty() && Line("", Reason::APPLIED, "x").empty() &&
            Line("/a.cube", Reason::NONE, "x").empty(),
        "off, no LUT, or nothing to say: no line");
  // Hades: a LUT being read off the render thread, or its table put on the GPU: its word, not a fault
  Check(Line("/storage/luts/a.3dlut", Reason::LOADING, "loading") == "loading",
        "a LUT being read or put on the GPU: the player information says loading");
  Check(Reason::LOADING != Reason::UNREADABLE && Reason::LOADING != Reason::GPU_FAILED &&
            static_cast<int>(Reason::LOADING) == static_cast<int>(Reason::GPU_FAILED) + 1,
        "loading is a reason of its own, after those of before (the texts of the window system are in this order)");
  Check(Line("/l/LG C5 #1 2026-11-24 22-00 2.2 F-S XYZLUT+MTX.cube", Reason::APPLIED, "") == "LG C5 #1 2026-...XYZLUT+MTX.cube" &&
            Line("/l/LG C5 #1 2026-11-24 22-00 2.2 F-S XYZLUT+MTX.cube", Reason::APPLIED, "").size() == LINE_NAME,
        "a long name: its first and last characters, with ... between them, in one line of the row");
  {
    // a name of letters of two bytes in UTF-8 (U+00E1), with one of one byte among them: cut between whole letters
    std::string accented;
    for (int i = 0; i < 20; ++i)
      accented += i == 10 ? std::string("x") : std::string("\xc3\xa1");
    accented += ".cube";
    const std::string cut = ShortName(accented);
    bool whole = cut.size() <= LINE_NAME && cut.find("...") != std::string::npos;
    for (size_t i = 0; i < cut.size(); ++i)
    {
      const auto c = static_cast<unsigned char>(cut[i]);
      if (c == 0xC3 && (i + 1 >= cut.size() || static_cast<unsigned char>(cut[i + 1]) != 0xA1))
        whole = false;
      if (c == 0xA1 && (i == 0 || static_cast<unsigned char>(cut[i - 1]) != 0xC3))
        whole = false;
    }
    Check(whole && ShortName(std::string(LINE_NAME, 'a')) == std::string(LINE_NAME, 'a'),
          "a name cut between whole UTF-8 letters; one of LINE_NAME kept whole");
  }
  // (3.0: with the display's own adjustment by hand besides the file)
  Check(Line("/l/a.cube", Reason::APPLIED, "x", "by hand") == "a.cube + by hand" &&
            Line("/l/a.cube", Reason::TV_LED, "not applied", "by hand") == "not applied" &&
            Line("/l/LG C5 #1 2026-11-24 22-00 2.2 F-S XYZLUT+MTX.cube", Reason::APPLIED, "", "by hand").size() <= LINE_NAME,
        "what is set by hand besides the file is said after its name, in the same line, and only where the file is applied");
  Check(FileName("smb://nas/luts/b.3dl") == "b.3dl" && FileName("C:\\luts\\c.cube") == "c.cube" &&
            FileName("d.cube") == "d.cube",
        "the name of a file without its folders");

  std::printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "PASSED");
  return g_failures ? 1 : 0;
}
