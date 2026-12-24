/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

// Displays that are not there, and a meter that looks at them: what each one shows is known without a reading of it, so
// a calibration can be judged by the truth, and not by what its own meter told it.

#include "Calibration.h"

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace SIM
{
using namespace KODI::WINDOWING::GBM::MEASURE;

struct Display
{
  Gamut own = BT709; // its primaries, and its white with the same signal in all three
  double peak = 200.0; // cd/m2 of a small window
  double black = 0.05;
  Vec gamma{2.2, 2.2, 2.2};
  Vec gain{1.0, 1.0, 1.0}; // of its white
  Vec bend{}; // of each curve, in the middle
  double wave = 0.0; // a ripple of its curves, that no simple curve follows
  bool pq = false; // takes PQ
  double knee = 1.0; // PQ: from which share of its peak it holds its light back
  bool maps = true; // it shows the colours of the signal's gamut that it has; if not, each signal with its own primary
  Gamut signal = BT709;
  double whitePixel = 0.0; // the share of a grey that a white pixel gives, that its colours do not have
  Xy whiteAt{0.300, 0.320}; // ... and its colour
  double crosstalk = 0.0; // light that a mix loses
  double fall = 0.0; // how much less light a whole white screen has than a small window
  double warm = 0.0; // by how much its light changes as it warms up
  double warmSeconds = 600.0;
  double blueWarm = 0.0; // ... and its blue besides: a share of its white's Z
  double image = 0.0; // light that a bright window loses for some seconds
  double delay = 0.05; // until it starts to change
  double slow = 0.03; // and how long it takes, going down three times as much
  int bits = 10;
  double room = 0.0; // cd/m2 of the room's light on it
};

struct Meter
{
  double floor = 0.0008; // cd/m2
  double share = 0.0015;
  Mat wrong{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}; // how its eyes are from those of the standard observer
  double bright = 0.6; // seconds that it takes for what is bright,
  double dark = 5.0; // and at most
  Vec white{1, 1, 1}; // of the light of a white pixel, what it sees of each of the three, in the place of `wrong`
  // it counts the edges of a sensor of light (a Spyder): how many in a second for each cd/m2 (0: it does not), and how
  // many more in the dark than its matrix knows of
  double hertz = 0.0;
  double idle = 0.0;
};

class Bench : public IBench
{
public:
  Bench(const Display& display, const Meter& meter, uint32_t seed) : m_d(display), m_m(meter), m_random(seed)
  {
    m_own = MatrixOf(m_d.own);
    m_from = MatrixOf(m_d.signal);
    m_back = Inverse(MatrixOf({m_d.own.red, m_d.own.green, m_d.own.blue, m_d.signal.white}));
  }

  // what the display gives for a signal that gets to it, with nothing of what changes with time
  Vec Truth(const Vec& in) const
  {
    const double steps = std::pow(2.0, m_d.bits) - 1.0;
    Vec light{};
    if (m_d.pq)
    {
      for (size_t c = 0; c < 3; ++c)
        light[c] = PqLight(std::round(std::clamp(in[c], 0.0, 1.0) * steps) / steps) / m_d.peak;
      if (m_d.maps)
        light = m_back * (m_from * light);
      for (size_t c = 0; c < 3; ++c)
      {
        double v = std::max(light[c], 0.0);
        if (v > m_d.knee)
          v = m_d.knee + (1.0 - m_d.knee) * (1.0 - std::exp(-(v - m_d.knee) / (1.0 - m_d.knee + 1e-9)));
        v = std::min(v, 1.0);
        v = std::pow(v, m_d.gamma[c] / 2.2);
        light[c] = Bent(v, c);
      }
    }
    else
    {
      for (size_t c = 0; c < 3; ++c)
      {
        const double v = std::round(std::clamp(in[c], 0.0, 1.0) * steps) / steps;
        light[c] = Bent(std::pow(v, m_d.gamma[c]), c);
      }
      if (m_d.maps)
      {
        light = m_back * (m_from * light);
        for (double& one : light)
          one = std::clamp(one, 0.0, 1.0);
      }
    }
    for (size_t c = 0; c < 3; ++c)
      light[c] *= m_d.gain[c];
    const double grey = std::min({light[0], light[1], light[2]}), all = light[0] + light[1] + light[2];
    const double lost = 1.0 - m_d.crosstalk * (all > 0.0 ? 1.0 - std::max({light[0], light[1], light[2]}) / all : 0.0);
    Vec xyz = m_own * light * (m_d.peak * (1.0 - m_d.whitePixel) * lost);
    // a white pixel that comes in with the greys, more the brighter they are
    xyz = xyz + FromXy(m_d.whiteAt, m_d.peak * m_d.whitePixel * grey * (0.7 + 0.3 * grey));
    return xyz + FromXy(D65, m_d.black + m_d.room);
  }

  bool Show(const Patch& patch) override
  {
    ++shows;
    Pass(0.03);
    if (failShow && shows >= failShow)
      return false;
    m_before = Now();
    if (patch.signal != m_patch.signal)
      m_lit = 0.0;
    m_patch = patch;
    m_at = m_clock;
    // (now and then what is asked for gets there late, or somebody walks by: a reading is of two things at once)
    if (late > 0.0 && std::uniform_real_distribution<double>()(m_luck) < late)
      m_at += 0.3 + 0.9 * std::uniform_real_distribution<double>()(m_luck);
    return true;
  }

  Vec Over(const Patch& patch) const
  {
    return patch.with == With::ALL ? taken(patch.signal) : patch.with == With::GREYS ? taken.greys(patch.signal) : patch.signal;
  }

  Vec Now() const
  {
    const Vec to = Truth(Over(m_patch));
    Vec xyz = to;
    const double since = m_clock - m_at - m_d.delay;
    if (since < 0.0)
      xyz = m_before;
    else
      for (size_t c = 0; c < 3; ++c)
        xyz[c] = to[c] + (m_before[c] - to[c]) * std::exp(-since / (m_before[c] > to[c] ? 3.0 * m_d.slow : m_d.slow));
    // a window that is on, and the time since it was turned on
    const double part = (m_d.fall ? 1.0 - m_d.fall * std::pow(std::clamp(m_patch.window, 0.0, 1.0) * to[1] / m_d.peak, 1.5) : 1.0) *
                        (1.0 + m_d.warm * std::exp(-m_clock / m_d.warmSeconds)) * (1.0 - m_heat);
    xyz = xyz * part;
    const double z = xyz[2] * m_d.blueWarm * std::exp(-m_clock / m_d.warmSeconds);
    xyz = xyz + Vec{0.19, 0.076, 1.0} * z;
    if (moved)
      xyz = xyz * movedTo;
    return xyz;
  }

  Reading Read() override
  {
    ++reads;
    if (goneAt && reads == goneAt)
      m_gone = true;
    if (m_gone)
      return {"gone", {}};
    if (errorAt && reads >= errorAt && (!errorTimes || reads < errorAt + errorTimes))
      return {error, {}};
    if (moveAt && reads >= moveAt)
      moved = true;
    const double y = Now()[1];
    double seconds = std::clamp(m_m.bright * std::pow(50.0 / std::max(y, 1e-6), 0.4), m_m.bright, m_m.dark);
    if (m_m.hertz > 0.0)
    {
      // (two seconds; where it has seen few edges, up to a hundred; where it has seen none to speak of, 16.8 more)
      const double edges = 2.0 * (m_m.hertz * y + COUNTS_DARK);
      seconds = 2.0 + (edges <= 6.0 ? 16.8 : edges < 100.0 ? 2.0 * (100.0 / edges - 0.8) : 0.0);
    }
    // (it sees the light of all that time)
    Vec sum{};
    constexpr int parts = 12;
    for (int i = 0; i < parts; ++i)
    {
      Pass(seconds / parts);
      sum = sum + Now() * (1.0 / parts);
    }
    std::normal_distribution<double> normal;
    const double both = normal(m_random) * m_m.share;
    Vec xyz = m_m.wrong * sum;
    if (m_d.whitePixel > 0.0 && m_m.white != Vec{1, 1, 1})
    {
      const Vec white = White() * (sum[1] / std::max(Truth(Over(m_patch))[1], 1e-9)), as = m_m.wrong * white;
      for (size_t c = 0; c < 3; ++c)
        xyz[c] += white[c] * m_m.white[c] - as[c];
    }
    for (double& one : xyz)
      one = one * (1.0 + both + 0.3 * m_m.share * normal(m_random)) + (m_m.hertz > 0.0 ? 0.0 : m_m.floor * normal(m_random));
    if (m_m.hertz > 0.0)
      for (double& one : xyz)
        one = Counted(one, seconds);
    if (stuck)
      xyz = {42.0, 44.0, 48.0};
    if (notANumber && reads == notANumber)
      xyz[1] = std::nan("");
    return {{}, xyz};
  }

  void Take(const Correction& correction) override
  {
    taken = correction;
    ++takes;
  }
  void Wait(double seconds) override { Pass(seconds); }
  double Clock() override { return m_clock; }
  bool Stopped() override { return stopAt && shows + reads >= stopAt; }
  bool Recover() override
  {
    Pass(3.0);
    ++recovered;
    if (!comesBack)
      return false;
    m_gone = false;
    return true;
  }
  void Progress(Stage stage, int done, int of) override
  {
    ordered = ordered && (static_cast<int>(stage) > m_stage || (static_cast<int>(stage) == m_stage && done >= m_done)) && done <= of;
    m_stage = static_cast<int>(stage);
    m_done = done;
  }

  Correction taken;
  int shows = 0, reads = 0, takes = 0, recovered = 0;
  int failShow = 0, goneAt = 0, errorAt = 0, errorTimes = 0, moveAt = 0, stopAt = 0, notANumber = 0;
  std::string error = "misread";
  bool comesBack = true, stuck = false, moved = false, ordered = true;
  double movedTo = 0.5;
  double late = 0.0; // the share of the colours that get to the screen late
  double longest = 0.0; // seconds that one colour of more than 100 cd/m2 was on the screen
  Patch Last() const { return m_patch; }
  void Luck(unsigned seed) { m_luck.seed(seed); }

private:
  static constexpr double COUNTS_DARK = 0.1; // edges in a second that it has in the dark, which its matrix knows of

  // of what is on the screen, the light that is of the white pixel
  Vec White() const
  {
    Bench none(*this);
    none.m_d.whitePixel = 0.0;
    const Vec in = Over(m_patch), all = Truth(in), others = none.Truth(in) * (1.0 - m_d.whitePixel);
    return {std::max(all[0] - others[0], 0.0), std::max(all[1] - others[1], 0.0), std::max(all[2] - others[2], 0.0)};
  }

  // the edges from the first to the last of each of its two counts, and the time that there is between them
  double Counted(double light, double seconds)
  {
    std::normal_distribution<double> normal;
    const double rate = light * m_m.hertz + COUNTS_DARK + m_m.idle;
    double sum = 0.0, time = 0.0;
    for (const double part : {2.0, seconds - 2.0})
      if (part > 0.0 && rate > 0.0)
      {
        const double first = std::uniform_real_distribution<double>()(m_random) / rate;
        if (first < part && static_cast<int>((part - first) * rate) > 0)
        {
          sum += rate * part * (1.0 + 0.002 * normal(m_random));
          time += part;
        }
      }
    return std::max(((time > 0.0 ? sum / time : 0.0) - COUNTS_DARK) / m_m.hertz, 0.0);
  }

  double Bent(double v, size_t c) const
  {
    const double e = std::pow(std::clamp(v, 0.0, 1.0), 1.0 / 2.2);
    const double bent = e + m_d.bend[c] * e * (1.0 - e) * 4.0 * 0.25 + m_d.wave * std::sin(19.0 * e + 2.0 * static_cast<double>(c)) * e * (1.0 - e);
    return std::pow(std::clamp(bent, 0.0, 1.0), 2.2);
  }

  void Pass(double seconds)
  {
    m_clock += seconds;
    const double y = Truth(Over(m_patch))[1];
    if (y > 100.0)
    {
      m_lit += seconds;
      longest = std::max(longest, m_lit);
    }
    else
      m_lit = 0.0;
    // what a bright window loses comes and goes in some seconds
    if (m_d.image > 0.0)
      m_heat += (m_d.image * std::min(y / m_d.peak, 1.0) - m_heat) * (1.0 - std::exp(-seconds / 12.0));
  }

  Display m_d;
  Meter m_m;
  std::mt19937 m_random, m_luck{7};
  Mat m_own{}, m_from{}, m_back{};
  double m_clock = 0.0, m_at = 0.0, m_heat = 0.0, m_lit = 0.0;
  Vec m_before = FromXy(D65, 0.01);
  Patch m_patch;
  bool m_gone = false;
  int m_stage = -1, m_done = 0;
};

struct Judged { Error all, reach; double greys = 0; };

// Colours that no calibration was made with, against the truth: how far each is from what it should be, and by how much
// that is worse than the best that this display can do
inline Judged Judge(const Bench& bench, const Wanted& w, double white, const Vec& black, const Correction& c, uint32_t seed, int count, bool best)
{
  const CTarget target(w.transfer, w.gamut, white, black);
  const Mat p3 = Inverse(MatrixOf(w.gamut)) * MatrixOf(P3);
  std::mt19937 r(seed);
  std::uniform_real_distribution<double> u;
  std::vector<double> away, over;
  double greys = 0;
  int n = 0;
  for (int i = 0; i < count; ++i)
  {
    Vec s{u(r), u(r), u(r)};
    const double g = (s[0] + s[1] + s[2]) / 3, part = i % 3 == 0 ? 0.0 : i % 3 == 1 ? 0.35 : 0.9;
    for (double& one : s) one = (g + part * (one - g)) * target.Top();
    if (w.transfer == Transfer::PQ && part > 0)
    {
      const Vec l = p3 * Vec{PqLight(s[0]), PqLight(s[1]), PqLight(s[2])};
      s = {PqSignal(l[0]), PqSignal(l[1]), PqSignal(l[2])};
    }
    const Vec want = target.Xyz(s);
    Vec in = c(s);
    const double e = DeltaItp(bench.Truth(in), want);
    away.push_back(e);
    if (part == 0) { greys += e; ++n; }
    if (!best) continue;
    double left = e;
    for (double step = 0.08; step > 0.0008; step *= 0.5)
      for (int again = 0; again < 6; ++again)
      {
        bool moved = false;
        for (int k = 0; k < 26; ++k)
        {
          const int q = k < 13 ? k : k + 1;
          const Vec to{std::clamp(in[0] + step * (q % 3 - 1), 0., 1.), std::clamp(in[1] + step * (q / 3 % 3 - 1), 0., 1.), std::clamp(in[2] + step * (q / 9 - 1), 0., 1.)};
          if (const double t = DeltaItp(bench.Truth(to), want); t < left - 1e-3) { left = t; in = to; moved = true; }
        }
        if (!moved) break;
      }
    over.push_back(e - left);
  }
  const auto of = [](std::vector<double> v) { if (v.empty()) return Error{}; std::sort(v.begin(), v.end()); double s = 0; for (double x : v) s += x; return Error{s / v.size(), v[v.size() * 9 / 10], v.back()}; };
  return {of(away), of(over), greys / n};
}

// one of the displays that there are, at random
inline Display Random(std::mt19937& r, bool hdr, std::string& name)
{
  std::uniform_real_distribution<double> u;
  std::normal_distribution<double> g;
  const auto in = [&](double a, double b) { return a + (b - a) * u(r); };
  Display d;
  const int kind = static_cast<int>(u(r) * 5);
  const auto near = [&](Xy at, double by) { return Xy{at.x + by * g(r), at.y + by * g(r)}; };
  static const char* names[] = {"lcd", "lcd wide", "woled", "qd-oled", "projector"};
  name = names[kind];
  d.signal = hdr ? BT2020 : BT709;
  d.pq = hdr;
  d.gain = {in(0.8, 1), in(0.85, 1), in(0.75, 1)};
  d.gamma = {in(2.0, 2.5), 0, 0}; d.gamma[1] = d.gamma[0] + 0.06 * g(r); d.gamma[2] = d.gamma[0] + 0.08 * g(r);
  if (hdr) d.gamma = {2.2 * in(0.95, 1.05), 2.2 * in(0.95, 1.05), 2.2 * in(0.95, 1.05)};
  d.bend = {0.03 * g(r), 0.03 * g(r), 0.03 * g(r)};
  d.wave = 0.008 * std::abs(g(r));
  d.maps = u(r) < 0.6;
  d.warm = 0.02 * g(r);
  d.warmSeconds = in(200, 1500);
  d.blueWarm = 0.01 * g(r);
  d.delay = in(0.02, 0.2);
  d.slow = in(0.002, 0.05);
  d.bits = u(r) < 0.2 ? 8 : 10;
  if (hdr) d.bits = 10;
  switch (kind)
  {
    case 0: d.own = {near({0.640, 0.332}, 0.006), near({0.305, 0.605}, 0.008), near({0.152, 0.058}, 0.004), near(D65, 0.006)}; d.black = in(0.03, 0.3); d.peak = in(90, 350); break;
    case 1: d.own = {near({0.678, 0.315}, 0.006), near({0.262, 0.680}, 0.010), near({0.150, 0.055}, 0.004), near(D65, 0.006)}; d.black = in(0.01, 0.1); d.peak = in(200, 1500); break;
    case 2: d.own = {near({0.675, 0.322}, 0.004), near({0.272, 0.675}, 0.008), near({0.147, 0.055}, 0.003), near(D65, 0.006)}; d.black = 0.0005; d.peak = in(120, 900); d.whitePixel = in(0.1, 0.4); d.image = in(0, 0.05); d.fall = 0.6; break;
    case 3: d.own = {near({0.685, 0.310}, 0.004), near({0.235, 0.715}, 0.008), near({0.142, 0.050}, 0.003), near(D65, 0.006)}; d.black = 0.0005; d.peak = in(150, 1000); d.crosstalk = in(0, 0.08); d.image = in(0, 0.03); d.fall = 0.6; break;
    default: d.own = {near({0.650, 0.330}, 0.01), near({0.300, 0.620}, 0.01), near({0.150, 0.055}, 0.005), near(D65, 0.01)}; d.black = in(0.01, 0.05); d.peak = in(30, 120); d.crosstalk = in(0, 0.04); d.room = in(0, 0.03); break;
  }
  if (hdr) { d.knee = in(0.5, 0.95); d.peak *= kind == 4 ? 1.0 : 2.0; }
  if (!hdr && kind != 0 && !d.maps && u(r) < 0.3) d.signal = P3;
  return d;
}

} // namespace SIM
