/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The calibration of the player (xbmc/windowing/gbm/measure) on displays that are not there, judged by what each of
// them shows and not by what its meter said (displays.h).
//   calibration_test maths | faults | random HOW-MANY | own HOW-MANY | report

#include "displays.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

extern "C"
{
#include "dvbridge_lut.h"
}

using namespace SIM;

namespace
{
std::mutex g_print;
int g_good = 0, g_bad = 0;

__attribute__((format(printf, 2, 3))) bool Check(bool good, const char* format, ...)
{
  std::lock_guard<std::mutex> lock(g_print);
  va_list args;
  va_start(args, format);
  printf(good ? "ok: " : "FAIL: ");
  vprintf(format, args);
  puts("");
  fflush(stdout);
  va_end(args);
  ++(good ? g_good : g_bad);
  return good;
}

bool Near(double a, double b, double by)
{
  return std::abs(a - b) <= by;
}

// ------------------------------------------------------------------------------------------------------------- numbers

void Maths()
{
  // BT.2100, table 4 and what is known of it
  Check(Near(PqSignal(100.0), 0.508078, 1e-6) && Near(PqSignal(1000.0), 0.751827, 1e-6) && Near(PqSignal(10000.0), 1.0, 1e-12) && Near(PqSignal(0.0), 0.0, 1e-6),
        "PQ: 100, 1000 and 10000 cd/m2 are 0.508078, 0.751827 and 1");
  double most = 0.0;
  for (double v = 0.0; v <= 1.0; v += 0.001)
    most = std::max(most, std::abs(PqSignal(PqLight(v)) - v));
  Check(most < 1e-6, "PQ: there and back (%.1e)", most);
  const Mat to = MatrixOf(BT2020);
  Check(Near(to[1][0], 0.2627, 5e-5) && Near(to[1][1], 0.6780, 5e-5) && Near(to[1][2], 0.0593, 5e-5), "BT.2020: the light of red, green and blue is 0.2627, 0.6780 and 0.0593");
  const Mat hd = MatrixOf(BT709);
  Check(Near(hd[1][0], 0.2126, 5e-5) && Near(hd[1][1], 0.7152, 5e-5) && Near(hd[1][2], 0.0722, 5e-5), "BT.709: 0.2126, 0.7152 and 0.0722");
  const Vec white = ItpOf(FromXy(D65, 100.0));
  Check(Near(white[0], 0.508078, 2e-4) && std::abs(white[1]) < 1e-4 && std::abs(white[2]) < 1e-4, "ICtCp: a white of 100 cd/m2 is 0.5081, 0, 0 (%.5f %.5f %.5f)", white[0], white[1], white[2]);
  // (a step of the last bit of 12 is under what is seen; one of 8 bits in PQ is over it)
  Check(DeltaItp(FromXy(D65, PqLight(0.5)), FromXy(D65, PqLight(0.5 + 1 / 4095.0))) < 0.2 && DeltaItp(FromXy(D65, PqLight(0.5)), FromXy(D65, PqLight(0.5 + 1 / 255.0))) > 2.5,
        "the difference of two lights: a step of 12 bits is not seen and one of 8 is");
  // CIEDE2000: pairs of the test data of Sharma, Wu and Dalal (Color Research and Application 30(1), 2005)
  const Vec by = {95.047, 100.0, 108.883};
  const auto light = [&by](const Vec& lab)
  {
    const double fy = (lab[0] + 16.0) / 116.0, f[3] = {fy + lab[1] / 500.0, fy, fy - lab[2] / 200.0};
    Vec out{};
    for (size_t i = 0; i < 3; ++i)
      out[i] = by[i] * (f[i] > 6.0 / 29.0 ? f[i] * f[i] * f[i] : (116.0 * f[i] - 16.0) * 27.0 / 24389.0);
    return out;
  };
  struct
  {
    Vec a, b;
    double away;
  } const pairs[] = {{{50.0, 2.6772, -79.7751}, {50.0, 0.0, -82.7485}, 2.0425}, {{50.0, -1.3802, -84.2814}, {50.0, 0.0, -82.7485}, 1.0000},
                     {{50.0, 0.0, 0.0}, {50.0, -1.0, 2.0}, 2.3669},             {{50.0, 2.4900, -0.0010}, {50.0, -2.4900, 0.0009}, 7.1792},
                     {{50.0, 2.5, 0.0}, {50.0, 0.0, -2.5}, 4.3065},             {{50.0, 2.5, 0.0}, {73.0, 25.0, -18.0}, 27.1492},
                     {{60.2574, -34.0099, 36.2677}, {60.4626, -34.1751, 39.4387}, 1.2644}, {{22.7233, 20.0904, -46.6940}, {23.0331, 14.9730, -42.5619}, 2.0373}};
  for (const auto& pair : pairs)
    Check(Near(Delta2000(light(pair.a), light(pair.b), by), pair.away, 1e-3), "CIEDE2000 of a published pair is %.4f (%.4f)", pair.away, Delta2000(light(pair.a), light(pair.b), by));

  // targets
  const Vec black = FromXy(D65, 0.05);
  const CTarget hdtv(Transfer::BT1886, BT709, 100.0, black), pq(Transfer::PQ, BT2020, 600.0, black);
  Check(Near(hdtv.Xyz({1, 1, 1})[1], 100.0, 1e-9) && Near(hdtv.Xyz({0, 0, 0})[1], 0.05, 1e-9), "BT.1886: from the black of the display to its white");
  // (its formula, with the numbers of its annex)
  const double a = std::pow(std::pow(100.0, 1 / 2.4) - std::pow(0.05, 1 / 2.4), 2.4), b = std::pow(0.05, 1 / 2.4) / (std::pow(100.0, 1 / 2.4) - std::pow(0.05, 1 / 2.4));
  Check(Near(hdtv.Xyz({0.5, 0.5, 0.5})[1], a * std::pow(0.5 + b, 2.4), 0.02) && Near(hdtv.Xyz({0.1, 0.1, 0.1})[1], a * std::pow(0.1 + b, 2.4), 0.002), "BT.1886: its formula");
  Check(Near(pq.Xyz({0.5, 0.5, 0.5})[1], PqLight(0.5) + 0.05 * (1 - PqLight(0.5) / 600), 1e-6) && Near(pq.Xyz({0.9, 0.9, 0.9})[1], 600.0, 1e-9), "PQ: its light, up to what the display has");

  // curves
  std::mt19937 r(3);
  std::uniform_real_distribution<double> u;
  bool up = true, back = true, past = true;
  for (int n = 0; n < 300; ++n)
  {
    std::vector<std::pair<double, double>> points{{0.0, 0.0}};
    while (points.size() < 12)
      points.emplace_back(points.back().first + 0.01 + u(r), points.back().second + (u(r) < 0.2 ? 0.0 : u(r)));
    const CCurve curve(points);
    double last = -1.0;
    for (double x = -0.5; x < points.back().first + 0.5; x += 0.01)
    {
      const double y = curve(x);
      up = up && y >= last - 1e-12;
      past = past && y >= 0.0 && y <= points.back().second;
      last = y;
      back = back && Near(curve(curve.Where(y)), y, 1e-6);
    }
  }
  Check(up, "a curve through points that go up goes up");
  Check(past, "... and never past them");
  Check(back, "... and back");

  // the files, as the program that draws them reads them (tools/dvbridge/dvbridge_lut.c)
  Correction c;
  c.greys.at.resize(Greys::POINTS);
  for (size_t i = 0; i < Greys::POINTS; ++i)
    for (size_t k = 0; k < 3; ++k)
      c.greys.at[i][k] = std::pow(static_cast<double>(i) / (Greys::POINTS - 1), 1.0 + 0.1 * static_cast<double>(k));
  c.cube.side = 17;
  for (int b3 = 0; b3 < 17; ++b3)
    for (int g = 0; g < 17; ++g)
      for (int r3 = 0; r3 < 17; ++r3)
        c.cube.at.push_back({std::pow(r3 / 16.0f, 1.2f), std::pow(g / 16.0f, 0.9f) * 0.95f, 0.03f + 0.9f * static_cast<float>(b3) / 16.0f});
  const auto read = [](const std::string& text, const char* name)
  {
    char why[200] = "";
    // (the caller says that values are those of video, and the file, that they are not)
    dvbridge_lut* lut = dvbridge_lut_parse(text.data(), text.size(), name, {16.0f / 255.0f, 235.0f / 255.0f}, why, sizeof why);
    Check(lut && lut->range_declared && dvbridge_lut_shows(lut, why, sizeof why), "%s: Hades reads it, in full range (%s)", name, why);
    return lut;
  };
  dvbridge_lut *greys = read(c.greys.Text("a \"name\"\n"), "greys.cube"), *cube = read(c.cube.Text("colours"), "colours.cube");
  double away = 0.0, awayCube = 0.0;
  for (int i = 0; greys && cube && i < 5000; ++i)
  {
    const Vec in{u(r), u(r), u(r)}, own = c.greys(in), ownCube = c.cube(in);
    const float at[3] = {static_cast<float>(in[0]), static_cast<float>(in[1]), static_cast<float>(in[2])};
    float out[3];
    dvbridge_lut_at(greys, at, out);
    for (size_t k = 0; k < 3; ++k)
      away = std::max(away, std::abs(static_cast<double>(out[k]) - own[k]));
    dvbridge_lut_at(cube, at, out);
    for (size_t k = 0; k < 3; ++k)
      awayCube = std::max(awayCube, std::abs(static_cast<double>(out[k]) - ownCube[k]));
  }
  Check(greys && greys->curve_only && away < 2e-5, "a colour through the table of greys is the same there and here (%.1e)", away);
  Check(cube && cube->size == 17 && awayCube < 2e-5, "... and through the 3D LUT (%.1e)", awayCube);
  dvbridge_lut_free(&greys);
  dvbridge_lut_free(&cube);
}

// ------------------------------------------------------------------------------------------- what goes wrong, and what does not

Display Some(bool hdr = false)
{
  Display d;
  d.own = {{0.678, 0.315}, {0.262, 0.680}, {0.150, 0.055}, {0.303, 0.318}};
  d.gain = {1.0, 0.95, 0.9};
  d.black = 0.02;
  d.peak = hdr ? 700.0 : 220.0;
  d.pq = hdr;
  d.signal = hdr ? BT2020 : BT709;
  d.maps = hdr; // (in SDR it shows everything with its own colours, which are too strong)
  return d;
}

struct Run
{
  Bench bench;
  Result result;
  Run(const Display& d, const std::function<void(Bench&)>& change, bool all = true, const Meter& m = {}, int colours = 60) : bench(d, m, 5)
  {
    change(bench);
    CCalibration calibration(bench);
    Wanted wanted;
    wanted.transfer = d.pq ? Transfer::PQ : d.gamma[0] == 2.4 ? Transfer::GAMMA_24 : Transfer::BT1886;
    wanted.gamut = d.signal;
    wanted.colours = colours;
    result = all ? calibration.Calibrate(wanted) : calibration.Check(wanted);
  }
  bool Dark() const { return bench.Last().signal == Vec{} && bench.Last().with == With::NOTHING; }
  // nothing is given, nothing is left on, and the screen is black (if it can be drawn)
  bool Clean() const { return !result.Better() && result.correction.greys.at.empty() && !result.correction.cube.side && bench.taken.greys.at.empty() && !bench.taken.cube.side && (Dark() || result.why == Why::SCREEN); }
};

void Faults()
{
  const Run good(Some(), [](Bench&) {});
  const int reads = good.bench.reads;
  Check(good.result.why == Why::DONE && good.result.greys && good.result.cube && good.bench.taken.cube.side == 33 && good.Dark(), "a display with its white off is put right (%d readings)", reads);
  Check(good.bench.ordered, "what it says of how far it is never goes back");

  {
    const Run check(Some(), [](Bench&) {}, false);
    const Facts& f = check.result.facts;
    Check(check.result.why == Why::DONE && check.bench.takes == 0 && check.Dark() && check.bench.reads < 30, "looking at the meter changes nothing, and takes %d readings", check.bench.reads);
    Check(Near(f.white, 210.7, 1.5) && Near(f.red.x, 0.678, 0.01) && Near(f.green.y, 0.680, 0.012) && Near(f.blue.x, 0.150, 0.004) && Near(f.black[1], 0.02, 0.002),
          "... and says what the display has (white %.0f, red %.3f %.3f, green %.3f %.3f, blue %.3f %.3f)", f.white, f.red.x, f.red.y, f.green.x, f.green.y, f.blue.x, f.blue.y);
  }

  for (const bool hdr : {false, true})
  {
    Display d = Some(hdr);
    d.gamma = {2.3, 2.3, 2.3};
    Bench bench(d, {}, 5);
    CCalibration calibration(bench);
    const Result look = calibration.Look({hdr ? Transfer::PQ : Transfer::BT1886, d.signal});
    const Facts& f = look.facts;
    const double white = bench.Truth({1.0, 1.0, 1.0})[1];
    const Judged is = Judge(bench, {hdr ? Transfer::PQ : Transfer::BT1886, d.signal}, white, FromXy(D65, d.black), {}, 9, 600, false);
    Check(look.why == Why::DONE && bench.takes == 0 && !look.Better() && look.correction.greys.at.empty() && !look.correction.cube.side && bench.Last().signal == Vec{} && bench.reads < 80,
          "%s: measured alone, nothing is made nor tried, in %d readings and %.0f s", hdr ? "HDR" : "SDR", bench.reads, look.seconds);
    Check(Near(f.white, white, 0.02 * white) && Near(f.black[1], d.black, 0.003) && Near(f.red.x, d.own.red.x, 0.012) && Near(f.green.y, d.own.green.y, 0.012) && Near(f.blue.x, d.own.blue.x, 0.006) &&
              (hdr ? !(f.gamma > 0.0) : Near(f.gamma, 2.3, 0.06)),
          "... it says what it has: white %.0f of %.0f, black %.4f, gamma %.2f", f.white, white, f.black[1], f.gamma);
    Check(look.before.mean > 0.6 * is.all.mean && look.before.mean < 1.7 * is.all.mean && Near(look.after.mean, 0.0, 1e-12), "... and how far it is: %.2f, and over all of its colours %.2f", look.before.mean, is.all.mean);
    const std::string report = CCalibration::Report(look, {hdr ? Transfer::PQ : Transfer::BT1886, d.signal}, "a meter", "a display");
    Check(report.find("Measured alone") != std::string::npos && report.find("with the") == std::string::npos && report.find("nan") == std::string::npos, "... which is what its report has");
  }

  const auto ends = [](const char* what, Why why, const Run& run, const char* error = "")
  { Check(run.result.why == why && run.result.error == error && run.Clean(), "%s: \"%s\" %s, nothing is kept, and the screen is black", what, WhyId(run.result.why), run.result.error.c_str()); };
  for (const int at : {4, reads / 8, reads / 3, reads * 2 / 3, reads - 3})
  {
    ends(("unplugged at reading " + std::to_string(at)).c_str(), Why::METER, Run(Some(), [at](Bench& b) { b.goneAt = at; b.comesBack = false; }), "gone");
    const Run back(Some(), [at](Bench& b) { b.goneAt = at; });
    Check(back.result.why == Why::DONE && back.result.cube && back.bench.recovered == 1, "unplugged at reading %d and plugged in again: it goes on from there", at);
    ends(("ended by hand after " + std::to_string(2 * at) + " steps").c_str(), Why::STOPPED, Run(Some(), [at](Bench& b) { b.stopAt = 2 * at; }));
    ends(("a screen that cannot be drawn at " + std::to_string(at)).c_str(), Why::SCREEN, Run(Some(), [at](Bench& b) { b.failShow = at; }));
    ends(("a meter that never sees at " + std::to_string(at)).c_str(), Why::METER, Run(Some(), [at](Bench& b) { b.errorAt = at; }), "misread");
    const Run once(Some(), [at](Bench& b) { b.errorAt = at; b.errorTimes = 2; });
    Check(once.result.why == Why::DONE && once.result.cube, "a meter that misses two readings at %d: they are read again", at);
    const Run none(Some(), [at](Bench& b) { b.notANumber = at; });
    Check(none.result.why == Why::DONE && none.result.cube, "a reading that is not a number at %d: it is read again", at);
  }
  for (const int at : {reads / 8, reads / 3, reads * 2 / 3, reads - 20})
  {
    ends(("the meter falls at reading " + std::to_string(at)).c_str(), Why::MOVED, Run(Some(), [at](Bench& b) { b.moveAt = at; b.movedTo = 0.02; }));
    ends(("the brightness is changed at reading " + std::to_string(at)).c_str(), Why::MOVED, Run(Some(), [at](Bench& b) { b.moveAt = at; b.movedTo = 0.7; }));
  }
  ends("a meter that says the same whatever it sees", Why::SAME, Run(Some(), [](Bench& b) { b.stuck = true; }));
  {
    Display off = Some();
    off.peak = 0.3;
    ends("a meter that looks at a display that is off", Why::SAME, Run(off, [](Bench&) {}));
    Display room = Some();
    room.room = 8.0;
    ends("a lamp on the screen", Why::ROOM, Run(room, [](Bench&) {}));
    Meter nervous;
    nervous.share = 0.1;
    ends("readings that are all over the place", Why::DANCES, Run(Some(), [](Bench&) {}, true, nervous));
    Display swapped = Some();
    std::swap(swapped.own.red, swapped.own.blue);
    ends("a display with its red and blue changed over", Why::ODD, Run(swapped, [](Bench&) {}));
  }
  {
    // a display that has nothing to put right: it is not made worse for the sake of doing something
    Display right;
    right.own = BT709;
    right.gamma = {2.4, 2.4, 2.4};
    right.black = 0.0005;
    const Run run(right, [](Bench&) {});
    const Judged is = Judge(run.bench, {Transfer::GAMMA_24}, run.result.white, FromXy(D65, 0.0005), run.result.correction, 9, 600, false);
    Check(run.result.why == Why::DONE && !run.result.Better() && run.Clean() && is.all.mean < 0.4, "a display that is right is left as it is (%.2f away)", is.all.mean);
  }
  {
    // the greys alone, on displays that show everything with their own colours, which are too strong: the greys are put right,
    // and the strong ones, that were far off, are no reason to leave them all as they were
    int put = 0;
    double before = 0.0, after = 0.0, all = 0.0, allAfter = 0.0;
    for (const double gamma : {2.0, 2.1, 2.2, 2.3})
    {
      Display d = Some();
      d.gamma = {gamma + 0.08, gamma, gamma - 0.08};
      const Run run(d, [](Bench&) {}, true, {}, 0);
      const Judged was = Judge(run.bench, {Transfer::BT1886}, run.result.facts.white, FromXy(D65, d.black), {}, 9, 600, false),
                   is = Judge(run.bench, {Transfer::BT1886}, run.result.white, FromXy(D65, d.black), run.result.correction, 9, 600, false);
      put += run.result.greys && !run.result.cube && run.result.greysAfter.mean < 2.0;
      before += was.greys / 4.0;
      after += is.greys / 4.0;
      all += was.all.mean / 4.0;
      allAfter += is.all.mean / 4.0;
    }
    Check(put == 4 && after < 1.2 && allAfter < all, "the greys alone, on displays with colours of their own: %d of 4 are put right, their greys from %.1f to %.2f, and all of their colours from %.1f to %.1f", put, before, after, all, allAfter);
  }
  {
    // (without a reference every few readings: 2.4 and 3.9)
    Display warms = Some();
    warms.warm = -0.12;
    warms.blueWarm = 0.08;
    warms.warmSeconds = 150.0;
    const Run run(warms, [](Bench&) {});
    const Judged is = Judge(run.bench, {Transfer::BT1886}, run.result.white, FromXy(D65, warms.black), run.result.correction, 9, 600, true);
    Check(run.result.why == Why::DONE && run.result.cube && is.reach.mean < 1.0 && is.greys < 1.3, "a display that warms up while it is read: %.2f over the best that it can, its greys %.2f", is.reach.mean, is.greys);
  }
  {
    // one colour in twenty gets to the screen late, or somebody walks by: that reading is of two things at once
    // (believing them all: 3 of the 12 are put right)
    double over = 0.0, most = 0.0;
    int done = 0, read = 0, usual = 0;
    for (const unsigned seed : {1u, 2u, 3u, 4u, 5u, 6u})
      for (const bool hdr : {false, true})
      {
        const Wanted wanted{hdr ? Transfer::PQ : Transfer::BT1886, hdr ? BT2020 : BT709};
        const Run run(Some(hdr), [seed](Bench& b) { b.late = 0.05; b.Luck(seed); });
        const Judged is = Judge(run.bench, wanted, run.result.white, FromXy(D65, Some(hdr).black), run.result.correction, 7, 450, true);
        done += run.result.why == Why::DONE && run.result.Better();
        over += is.reach.mean / 12.0;
        most = std::max(most, is.reach.mean);
        read += run.bench.reads;
        usual += Run(Some(hdr), [](Bench&) {}).bench.reads;
      }
    Check(done == 12 && over < 1.0 && most < 1.6, "a colour in twenty that gets to the screen late: %d of 12 are put right, %.2f over the best that they can and %.2f the worst, with %d readings instead of %d", done, over, most, read, usual);
  }
  {
    const Run run(Some(true), [](Bench&) {});
    Check(run.bench.longest < CCalibration::MOST_ON, "in HDR nothing bright is still for longer than %.0f s", run.bench.longest);
    const std::string report = CCalibration::Report(run.result, {Transfer::PQ, BT2020, 60, 33, 0.1}, "a meter", "a display");
    Check(report.size() > 5000 && report.find("Ended: done") != std::string::npos && report.find("the 3D LUT") != std::string::npos && report.find("nan") == std::string::npos,
          "the report says it (%zu bytes)", report.size());
    const Run bad(Some(), [](Bench& b) { b.goneAt = 90; b.comesBack = false; });
    Check(CCalibration::Report(bad.result, {}, "a meter", "a display").find("Ended: meter: gone") != std::string::npos, "... also when it went wrong");
  }
}

// -------------------------------------------------------------------------------------------- displays of all kinds, at random

void Many(int many)
{
  std::atomic<int> next{0};
  struct Sum
  {
    int count = 0, worse = 0, kept = 0;
    double before = 0, after = 0, over = 0, most = 0, greys = 0, minutes = 0, longest = 0;
  };
  std::map<bool, Sum> sums;
  std::vector<std::thread> threads;
  const unsigned workers = std::max(1, std::atoi(getenv("REGRESS_JOBS") ? getenv("REGRESS_JOBS") : "4"));
  for (unsigned t = 0; t < workers; ++t)
    threads.emplace_back(
        [&]
        {
          for (int i; (i = next++) < many;)
          {
            std::mt19937 r(5000 + static_cast<unsigned>(i));
            std::uniform_real_distribution<double> u;
            const bool hdr = i % 2;
            std::string name;
            const Display d = Random(r, hdr, name);
            Meter m;
            m.share = 0.0005 + 0.0035 * u(r);
            m.floor = 0.0003 + 0.0027 * u(r);
            Wanted w;
            w.transfer = hdr ? Transfer::PQ : i % 4 ? Transfer::BT1886 : Transfer::GAMMA_22;
            w.gamut = hdr ? BT2020 : BT709;
            w.colours = i % 5 == 0 ? 60 : 120;
            Bench bench(d, m, 100 + static_cast<unsigned>(i));
            CCalibration calibration(bench);
            const Result result = calibration.Calibrate(w);
            const Vec black = FromXy(D65, d.black + d.room);
            const Judged before = Judge(bench, w, result.facts.white, black, {}, 5, 450, false), after = Judge(bench, w, result.white, black, result.correction, 5, 450, true);
            const bool worse = result.Better() && after.all.mean > before.all.mean;
            Check(result.why == Why::DONE && !worse && bench.ordered && bench.longest < CCalibration::MOST_ON,
                  "%3d %-9s %s \"%s\" kept %s%s, %2.0f min, white %4.0f to %4.0f | away %5.2f -> %5.2f, and %5.2f/%5.2f/%5.2f over the best that it can | greys %5.2f -> %5.2f", i, name.c_str(),
                  hdr ? "HDR" : "SDR", WhyId(result.why), result.greys ? "G" : "-", result.cube ? "C" : "-", result.seconds / 60, result.facts.white, result.white, before.all.mean, after.all.mean,
                  after.reach.mean, after.reach.most, after.reach.worst, before.greys, after.greys);
            std::lock_guard<std::mutex> lock(g_print);
            Sum& sum = sums[hdr];
            ++sum.count;
            sum.worse += worse;
            sum.kept += result.Better();
            sum.before += before.all.mean;
            sum.after += after.all.mean;
            sum.over += after.reach.mean;
            sum.most = std::max(sum.most, after.reach.mean);
            sum.greys += after.greys;
            sum.minutes += result.seconds / 60;
          }
        });
  for (std::thread& one : threads)
    one.join();
  for (const auto& [hdr, sum] : sums)
  {
    const double n = sum.count;
    Check(sum.worse == 0 && sum.over / n < 1.2 && sum.greys / n < 1.3 && sum.after / n < 0.3 * sum.before / n && sum.minutes / n < 16.0,
          "%s, %d displays: %d are worse, %d kept something; %.2f away before, %.2f after (%.2f over the best that they can, the worst one %.2f), greys %.2f; %.0f minutes", hdr ? "HDR" : "SDR", sum.count,
          sum.worse, sum.kept, sum.before / n, sum.after / n, sum.over / n, sum.most, sum.greys / n, sum.minutes / n);
  }
}

// ------------------------------------------------------------------------ with the display's own white (Wanted::ownWhite)

// A meter that is not told what the light of a display is made of, as a Spyder3 reads: the matrices that spectra of
// displays give with filters like its own, and those that ArgyllCMS has of five displays, are as far from right as these.
// It counts, so that the dark takes it 19 s
Meter Blind(std::mt19937& r)
{
  std::normal_distribution<double> normal;
  std::uniform_real_distribution<double> u;
  static const Mat mean{{{1.20, -0.06, -0.04}, {0.01, 0.985, -0.005}, {0.0, 0.0, 0.95}}}, by{{{0.13, 0.05, 0.025}, {0.06, 0.04, 0.012}, {0.03, 0.04, 0.05}}};
  static const Vec white{1.10, 0.98, 0.96}, whiteBy{0.05, 0.04, 0.06};
  Meter m;
  m.share = 0.0005 + 0.0025 * u(r);
  for (size_t i = 0; i < 3; ++i)
  {
    for (size_t k = 0; k < 3; ++k)
      m.wrong[i][k] = mean[i][k] + by[i][k] * std::clamp(normal(r), -2.0, 2.0);
    m.white[i] = white[i] + whiteBy[i] * std::clamp(normal(r), -2.0, 2.0);
  }
  m.hertz = std::pow(10.0, 1.0 + u(r));
  m.idle = 0.1 * (2.0 * u(r) - 1.0);
  return m;
}

// Judged as any other: by what the display shows, against the white that is right, which nobody told that meter
void Own(int many)
{
  struct Sum
  {
    int count = 0, done = 0, given = 0, some = 0, wrong = 0;
    double before = 0, after = 0, greys = 0, greysAfter = 0, most = 0, light = 0, minutes = 0, told = 0, longest = 0;
  };
  std::map<bool, Sum> sums;
  std::atomic<int> next{0};
  std::vector<std::thread> threads;
  const unsigned workers = std::max(1, std::atoi(getenv("REGRESS_JOBS") ? getenv("REGRESS_JOBS") : "4"));
  for (unsigned t = 0; t < workers; ++t)
    threads.emplace_back(
        [&]
        {
          for (int i; (i = next++) < many;)
          {
            std::mt19937 r(90000 + static_cast<unsigned>(i));
            const bool hdr = i % 2;
            std::string name;
            const Display d = Random(r, hdr, name);
            Wanted w{hdr ? Transfer::PQ : Transfer::BT1886, hdr ? BT2020 : BT709};
            const Wanted right = w;
            w.ownWhite = true;
            Bench bench(d, Blind(r), 700 + static_cast<unsigned>(i));
            const Result result = CCalibration(bench).Calibrate(w);
            const double was = bench.Truth({1, 1, 1})[1], is = bench.Truth(result.correction({1, 1, 1}))[1];
            const Vec black = bench.Truth({0, 0, 0});
            const Judged before = Judge(bench, right, was, black, {}, 3, 400, false), after = Judge(bench, right, is, black, result.correction, 3, 400, false);
            const double more = after.all.mean - before.all.mean;
            std::lock_guard<std::mutex> lock(g_print);
            Sum& sum = sums[hdr];
            ++sum.count;
            sum.done += result.why == Why::DONE;
            sum.wrong += result.cube || result.correction.cube.side || !bench.ordered;
            sum.longest = std::max(sum.longest, bench.longest);
            sum.given += result.Better();
            sum.some += more > 0.5;
            sum.most = std::max(sum.most, more);
            sum.before += before.all.mean;
            sum.after += after.all.mean;
            sum.greys += before.greys;
            sum.greysAfter += after.greys;
            sum.light += is / was;
            sum.minutes += result.seconds / 60;
            sum.told += result.greysAfter.mean;
          }
        });
  for (std::thread& one : threads)
    one.join();
  for (const auto& [hdr, sum] : sums)
  {
    const double n = sum.count;
    Check(sum.done == sum.count && !sum.wrong && sum.given > (hdr ? 0.75 : 0.95) * n && sum.after < 0.8 * sum.before && sum.greysAfter < 0.67 * sum.greys && sum.light > 0.95 * n && sum.longest < 60.0,
          "%s, %d displays and a meter that cannot say which white is right: %d done, %d with more than their greys changed, %d are given a correction; %.2f away before and %.2f after, their greys %.2f and %.2f "
          "(told: %.2f); %.3f of their light, in %.0f minutes, and nothing bright still for more than %.0f s",
          hdr ? "HDR" : "SDR", sum.count, sum.done, sum.wrong, sum.given, sum.before / n, sum.after / n, sum.greys / n, sum.greysAfter / n, sum.told / n, sum.light / n, sum.minutes / n, sum.longest);
    Check(sum.some < 0.04 * n && sum.most < 3.0, "... %d of them are further than they were by more than 0.5, and the one that is the most, by %.2f", sum.some, sum.most);
  }

  // what it says and what it does with one of them: a white that is far from the right one, and greys that are not of it
  Display d = Some();
  d.gain = {1.0, 0.85, 1.0};
  d.gamma = {2.32, 2.2, 2.12};
  Meter m;
  m.wrong = {{{1.2, -0.06, -0.04}, {0.0, 0.98, 0.0}, {0.0, 0.0, 0.95}}};
  Wanted w{Transfer::BT1886, BT709};
  w.ownWhite = true;
  Bench bench(d, m, 5);
  const Result look = CCalibration(bench).Look(w), made = CCalibration(bench).Calibrate(w);
  const Xy white = XyOf(bench.Truth({1, 1, 1})), now = XyOf(bench.Truth(made.correction({1, 1, 1})));
  const auto apart = [&](const std::function<Vec(const Vec&)>& by)
  {
    // (from the lightest grey to the darkest, how far the colour of each is from that of the white)
    double most = 0.0;
    const Xy own = XyOf(bench.Truth(by({1, 1, 1})));
    for (const double v : {0.3, 0.45, 0.6, 0.8})
    {
      const Xy one = XyOf(bench.Truth(by({v, v, v})));
      most = std::max(most, std::hypot(one.x - own.x, one.y - own.y));
    }
    return most;
  };
  const double was = apart([](const Vec& v) { return v; }), is = apart(made.correction);
  Check(look.why == Why::DONE && !look.Better() && look.greysBefore.mean > 3.0 && look.aim.x > 0.2, "measured alone with that meter: its greys are %.1f from its own white", look.greysBefore.mean);
  Check(made.greys && !made.cube && is < 0.25 * was && std::hypot(now.x - white.x, now.y - white.y) < 0.6 * was,
        "its greys are of its own white: up to %.4f from it, and %.4f before; that white went from %.4f %.4f to %.4f %.4f, and D65 is at 0.3127 0.3290", is, was, white.x, white.y, now.x, now.y);
  const std::string report = CCalibration::Report(made, w, "a meter", "a display"), alone = CCalibration::Report(look, w, "a meter", "a display"), usual = CCalibration::Report(made, {}, "a meter", "a display");
  Check(report.find("to its own white") != std::string::npos && report.find("a white at x") != std::string::npos && report.find("3D LUT") == std::string::npos && report.find("nan") == std::string::npos &&
            alone.find("a white at x") != std::string::npos && usual.find("own white") == std::string::npos && usual.find("a white at x") == std::string::npos,
        "... and its report says what it was measured against");

  // greys that are all of one colour, which is not D65: that meter has nothing to put right in them
  Display even = Some();
  even.gain = {1.0, 0.9, 1.0};
  even.gamma = {2.4, 2.4, 2.4};
  even.black = 0.0005;
  Bench other(even, m, 6);
  w.transfer = Transfer::GAMMA_24;
  const Result none = CCalibration(other).Calibrate(w);
  Check(none.why == Why::DONE && !none.Better() && none.correction.greys.at.empty() && other.taken.greys.at.empty() && none.greysBefore.mean < 1.0,
        "a display whose greys are all of one colour is left as it is, whichever that is (%.2f away)", none.greysBefore.mean);
}

} // namespace

int main(int argc, char** argv)
{
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "maths")
    Maths();
  else if (what == "faults")
    Faults();
  else if (what == "random")
    Many(argc > 2 ? std::atoi(argv[2]) : 100);
  else if (what == "own")
    Own(argc > 2 ? std::atoi(argv[2]) : 600);
  else if (what == "report")
    puts(CCalibration::Report(Run(Some(true), [](Bench&) {}).result, {Transfer::PQ, BT2020, 60, 33, 0.1}, "a meter", "a display").c_str());
  else
    return 2;
  printf("%s: %d failed of %d checks\n", g_bad ? "FAILED" : "PASSED", g_bad, g_good + g_bad);
  return g_bad ? 1 : 0;
}
