/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// All of it at once: the calibration of the player (xbmc/windowing/gbm/measure) with hades-meter as it is, that reads a
// meter that is not there (player_test.py), which looks at a display made of spectra. What comes out is judged by the
// light of that display and the eye of the standard observer, and not by what the meter said.
//   player_test METER-SOCKET DISPLAY-SOCKET KIND-OF-DISPLAY COLOURS PEAK

#include "MeterLink.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace KODI::WINDOWING::GBM::MEASURE;

namespace
{
class Display
{
public:
  explicit Display(const char* path)
  {
    sockaddr_un at{};
    at.sun_family = AF_UNIX;
    std::strncpy(at.sun_path, path, sizeof at.sun_path - 1);
    m_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (connect(m_fd, reinterpret_cast<sockaddr*>(&at), sizeof at) != 0)
      std::abort();
  }
  ~Display() { close(m_fd); }
  std::string Ask(const std::string& line)
  {
    std::string out;
    if (send(m_fd, line.data(), line.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(line.size()))
      std::abort();
    for (char c; recv(m_fd, &c, 1, 0) == 1 && c != '\n';)
      out += c;
    return out;
  }
  // the signal that gets to it; what it is in XYZ
  Vec Show(const Vec& signal)
  {
    char line[100];
    std::snprintf(line, sizeof line, "show %.9f %.9f %.9f\n", signal[0], signal[1], signal[2]);
    Vec out{};
    std::sscanf(Ask(line).c_str(), "%lf %lf %lf", &out[0], &out[1], &out[2]);
    return out;
  }

private:
  int m_fd;
};

class Bench : public IBench
{
public:
  Bench(Display& display, CMeterLink& link) : m_display(display), m_link(link) {}
  bool Show(const Patch& patch) override
  {
    m_display.Show(patch.with == With::ALL ? m_correction(patch.signal) : patch.with == With::GREYS ? m_correction.greys(patch.signal) : patch.signal);
    return true;
  }
  Reading Read() override
  {
    double seconds = 0.0;
    const Reading reading = m_link.Read(&seconds);
    m_clock += seconds + 0.5;
    return reading;
  }
  void Take(const Correction& correction) override { m_correction = correction; }
  void Wait(double seconds) override { m_clock += seconds; }
  double Clock() override { return m_clock; }
  bool Stopped() override { return false; }
  bool Recover() override
  {
    ++recovered;
    std::string error = m_link.Again();
    return error.empty() && Black().empty();
  }
  void Progress(Stage, int, int) override {}
  std::string Black()
  {
    if (m_link.What().black != CMeterLink::Meter::Black::MUST)
      return {};
    m_display.Ask("cover\n");
    const std::string error = m_link.Black();
    m_display.Ask("uncover\n");
    return error;
  }
  int recovered = 0;

private:
  Display& m_display;
  CMeterLink& m_link;
  Correction m_correction;
  double m_clock = 0.0;
};
} // namespace

int main(int argc, char** argv)
{
  if (argc < 6)
    return 2;
  Display display(argv[2]);
  CMeterLink link(argv[1], 20.0);
  std::string error = link.Open();
  Bench bench(display, link);
  if (error.empty())
    error = link.Choose(argv[3]);
  if (error.empty())
    error = bench.Black();
  if (!error.empty())
  {
    printf("error %s\n", error.c_str());
    return 1;
  }
  Wanted wanted;
  wanted.transfer = Transfer::GAMMA_22;
  wanted.colours = std::atoi(argv[4]);
  wanted.ownWhite = link.What().alike;
  CCalibration calibration(bench);
  const Result result = calibration.Calibrate(wanted);

  // colours that it was not made with
  std::mt19937 r(21);
  std::uniform_real_distribution<double> u;
  const Vec black = display.Show({});
  const CTarget without(wanted.transfer, wanted.gamut, display.Show({1, 1, 1})[1], black), with(wanted.transfer, wanted.gamut, display.Show(result.correction({1, 1, 1}))[1], black);
  double before = 0.0, after = 0.0, greys = 0.0;
  // (and of greys, how far they are from the white that is there, whichever it is)
  double tint = 0.0, tintLeft = 0.0;
  const auto from = [&](const Vec& xyz, const CTarget& target, const Vec& white, const Vec& signal)
  {
    const double light = target.Xyz(signal)[1] / white[1];
    return DeltaItp(xyz, {white[0] * light, white[1] * light, white[2] * light});
  };
  const Vec whiteWas = display.Show({1, 1, 1}), whiteIs = display.Show(result.correction({1, 1, 1}));
  constexpr int MANY = 120;
  for (int i = 0; i < MANY; ++i)
  {
    Vec signal{0.15 + 0.8 * u(r), 0.15 + 0.8 * u(r), 0.15 + 0.8 * u(r)};
    if (i % 3 == 0)
      signal = {signal[0], signal[0], signal[0]};
    before += DeltaItp(display.Show(signal), without.Xyz(signal)) / MANY;
    const double now = DeltaItp(display.Show(result.correction(signal)), with.Xyz(signal));
    after += now / MANY;
    if (i % 3)
      continue;
    greys += now / (MANY / 3);
    tint += from(display.Show(signal), without, whiteWas, signal) / (MANY / 3);
    tintLeft += from(display.Show(result.correction(signal)), with, whiteIs, signal) / (MANY / 3);
  }
  printf("result %s %s kind %s kept %d%d readings %zu recovered %d before %.3f after %.3f greys %.3f own %.3f %.3f\n", WhyId(result.why), result.error.empty() ? "-" : result.error.c_str(), link.Chosen().c_str(),
         result.greys, result.cube, result.lines.size(), bench.recovered, before, after, greys, tint, tintLeft);
  return result.why == Why::DONE ? 0 : 1;
}
