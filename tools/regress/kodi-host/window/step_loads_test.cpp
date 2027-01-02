// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test: when the fidelity step-down of a picture goes back up (CDVStepDown::Return, xbmc/windowing/gbm/DVStepDown.h
// of the tree under test), played over the loads that a GPU has in two hours of film. The load of a GPU is what the
// faithful picture takes of the refresh at each moment, what the levels take of that, the scenes (a slow wander and some
// noise), and, for an integrated one that is not pressed, the seconds in which its clock is higher. Each load is played
// from several beginnings. Checked:
//
//   - a GPU that the faithful picture almost fits (a Radeon 890M, 3D of Dolby Vision at 48 Hz, as zombie10k told it on
//     AVSForum) does not go up into it time after time for the seconds in which its clock is higher;
//   - one that it does not fit tries it once more, and not in the next film, nor in the next session;
//   - one held up for some seconds, at the start or later, is back at the faithful picture minutes later, wherever those
//     seconds fall, and not at the lower level for the rest of the film (nor the next ones);
//   - scenes that take turns, a load that grows, one that gets lighter, and one close to what still fits;
//   - HDR10 at 60 Hz on a GeForce GT 1030, whose first level does not help;
//   - Dolby Vision rebuilt as HDR10 or SDR (CDVConvertStep): the next video waits a minute again.
// Prints one line per load, "FAIL:" lines, and "STEP-LOADS PASSED: <n> checks" or "STEP-LOADS FAILED: <n> of <n>".
#include "DVConvertStep.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <random>
#include <string>

using KODI::WINDOWING::GBM::CDVConvertStep;
using KODI::WINDOWING::GBM::CDVStepDown;
using Pace = CDVStepDown::Pace;

static int g_checks = 0;
static int g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

constexpr uint64_t FORMAT = (UINT64_C(1) << 63) | 64;
constexpr unsigned int SEEDS = 6;
constexpr double FILM = 7200; // seconds

struct Load
{
  const char* name;
  double rate; // new pictures a second, one a refresh
  unsigned int ladder;
  std::array<double, CDVStepDown::LEVELS> takes; // what each level takes of the faithful picture
  std::function<double(double, unsigned int)> need; // ... which takes this part of the refresh at a second of the film
  double flutter; // seconds between two of a higher clock, for a level below the faithful one (0: none)
};

struct Played
{
  unsigned int ups = 0;
  unsigned int late = 0;
  double lastLow = 0; // the last second at a level below the faithful one
  int level = 0;
};

template<typename Level, typename Took>
static Played Play(const Load& load, unsigned int seed, Level level, Took took)
{
  std::mt19937 random(seed);
  std::normal_distribution<double> bell(0, 1);
  std::uniform_real_distribution<double> even(0, 1);
  const double period = 1000 / load.rate;
  Played film;
  double wander = 0, clock = 1, left = 0;
  const auto pictures = static_cast<unsigned int>(FILM * load.rate);
  for (unsigned int n = 0; n < pictures; ++n)
  {
    const double t = n / load.rate;
    film.level = level();
    wander = 0.995 * wander + 0.002 * bell(random);
    if (left > 0)
    {
      left -= 1 / load.rate;
      if (left <= 0)
        clock = 1;
    }
    else if (load.flutter > 0 && even(random) < 1 / (load.flutter * load.rate))
    {
      clock = 0.45 + 0.3 * even(random);
      left = 1 + 3 * even(random);
    }
    const double ms = period * load.need(t, seed) * load.takes[static_cast<size_t>(film.level)] *
                      (film.level ? clock : 1) * (1 + wander + 0.015 * bell(random));
    // (one that waits for its flip has less than the whole period)
    const bool late = ms > period * (0.86 + 0.03 * bell(random));
    film.late += late ? 1 : 0;
    if (film.level > 0)
      film.lastLow = t;
    const CDVStepDown::Step step = took(film.level, ms, late, period);
    film.ups += step.changed && step.to < step.from ? 1 : 0;
  }
  return film;
}

static Played Play(CDVStepDown& steps, const Load& load, unsigned int seed)
{
  steps.Restart();
  return Play(
      load, seed, [&] { return steps.Draw(FORMAT, load.ladder).level; },
      [&](int level, double ms, bool late, double period)
      {
        const auto step = steps.Measured(FORMAT, level, ms, period, Pace::WAITING, false, true, load.ladder);
        steps.Presented(FORMAT, level, late, Pace::WAITING, load.ladder);
        return step;
      });
}

struct Most
{
  unsigned int ups = 0, late = 0, low = 0;
  double lastLow = 0;
};

// Every beginning of a load: the most of each that one of them had, and how many were below the faithful picture at the end
static Most Every(const Load& load)
{
  Most most;
  for (unsigned int seed = 1; seed <= SEEDS; ++seed)
  {
    CDVStepDown steps;
    const Played film = Play(steps, load, seed);
    most.ups = std::max(most.ups, film.ups);
    most.late = std::max(most.late, film.late);
    most.lastLow = std::max(most.lastLow, film.lastLow);
    most.low += film.level > 0 ? 1 : 0;
  }
  std::printf("%-28s up %u times at most, %5u pictures late, below the faithful picture until second %4.0f, %u of %u at "
              "the end\n",
              load.name, most.ups, most.late, most.lastLow, most.low, SEEDS);
  return most;
}

int main()
{
  const auto always = [](double part) { return [part](double, unsigned int) { return part; }; };
  const auto turns = [](double light, double heavy, double lasts, double heavyLasts)
  {
    return [=](double t, unsigned int seed)
    {
      const double both = lasts + heavyLasts;
      const auto n = static_cast<unsigned int>(t / both);
      return t - n * both < lasts * (0.6 + 0.8 * (((n + seed) * 2654435761u % 1000) / 1000.0)) ? light : heavy;
    };
  };

  {
    const Load load = {"tight, a clock that changes", 48, 0x9, {1, 1, 1, 0.65}, always(0.815), 40};
    const Most m = Every(load);
    Check(m.ups <= 2 && m.low == SEEDS, "a 3D video that almost fits does not go up again and again");
  }
  {
    const Load load = {"too slow", 24, 0x9, {1, 1, 1, 0.65}, always(0.95), 60};
    const Most m = Every(load);
    Check(m.ups == 1 && m.low == SEEDS, "what does not fit is measured a second time, and not a third");
    CDVStepDown steps;
    Play(steps, load, 1);
    const std::string known = steps.Known();
    Check(Play(steps, load, 2).ups == 0, "... nor in the next film");
    CDVStepDown session;
    Check(session.Recall(known) && session.Known() == known && Play(session, load, 2).ups == 0,
          "... nor in the next session: '" + known + "'");
    CDVStepDown build;
    Check(build.Recall(known, true) && Play(build, load, 2).ups == 1, "... but in that of another build it is");
  }
  for (const double lasts : {1.5, 2.0, 2.3, 2.7, 3.5, 5.0})
  {
    const auto held = [lasts](double t, unsigned int seed)
    { return t > 60 + 0.37 * seed && t < 60 + 0.37 * seed + lasts ? 1.5 : 0.6; };
    const Most m = Every({"held up for some seconds", 24, 0x9, {1, 1, 1, 0.8}, held, 0});
    Check(m.low == 0 && m.lastLow < 300, "back from some seconds in which something else held the GPU up");
    const auto start = [lasts](double t, unsigned int seed) { return t < lasts + 2 + 0.11 * seed ? 1.3 : 0.65; };
    const Most s = Every({"held up as it starts", 24, 0xf, {1, 0.97, 0.94, 0.75}, start, 0});
    Check(s.low == 0 && s.lastLow < 400, "back from a start in which something else held the GPU up");
  }
  {
    const Most m = Every({"scenes that take turns", 24, 0x9, {1, 1, 1, 0.65}, turns(0.55, 0.95, 120, 60), 60});
    Check(m.ups <= 6, "two minutes light, one heavy: up into a few of the 40 heavy ones");
    const Most s = Every({"... short ones", 24, 0x9, {1, 1, 1, 0.65}, turns(0.55, 0.95, 20, 20), 60});
    Check(s.ups <= 3, "twenty seconds of each: hardly ever");
  }
  {
    const Most m = Every({"grows", 24, 0x9, {1, 1, 1, 0.65}, [](double t, unsigned int) { return 0.5 + 0.5 * t / FILM; }, 60});
    Check(m.ups <= 2 && m.low == SEEDS, "a load that grows: down where it no longer fits, and there it stays");
  }
  {
    const Most m = Every({"light after an hour", 24, 0x9, {1, 1, 1, 0.65},
                          [](double t, unsigned int) { return t < 3600 ? 0.95 : 0.6; }, 60});
    Check(m.low == 0 && m.lastLow > 3600 && m.lastLow < 3720, "a load that gets lighter: back up within two minutes");
    const Most n = Every({"... by little", 24, 0x9, {1, 1, 1, 0.65},
                          [](double t, unsigned int) { return t < 60 ? 0.95 : std::fmod(t, 6) < 3 ? 0.66 : 0.75; }, 0});
    Check(n.low == 0 && n.lastLow < 100, "one that fits by little: the windows over that little do not begin the count again");
  }
  {
    const Most m = Every({"HDR10 at 60 on a GT 1030", 60, 0x7, {1, 0.945, 0.47, 1}, always(0.845), 0});
    Check(m.ups <= 2 && m.low == SEEDS, "HDR10 that does not fit stays at its level 2");
    const Most n = Every({"... light after 10 minutes", 60, 0x7, {1, 0.945, 0.47, 1},
                          [](double t, unsigned int) { return t < 600 ? 0.9 : 0.6; }, 0});
    Check(n.low == 0 && n.lastLow < 660, "... and is back at the faithful one where it fits");
  }
  {
    // as CWinSystemGbmGLESContext feeds it, over two videos: the first leaves a long wait behind
    CDVConvertStep steps;
    steps.Configure(-1, true);
    int64_t flip = 1;
    const auto play = [&](const Load& load, unsigned int seed)
    {
      CDVConvertStep::Frame frame;
      return Play(
          load, seed,
          [&]
          {
            frame = {true, FORMAT, steps.Level(FORMAT, load.ladder), load.ladder};
            return frame.level;
          },
          [&](int, double ms, bool late, double period)
          {
            const auto step = steps.Timed(frame, ms, period);
            steps.Committed(frame);
            flip += static_cast<int64_t>((late ? 2 : 1) * period * 1e6);
            steps.Flipped(flip, period);
            return step;
          });
    };
    const Played first = play({"turns", 24, 0x9, {1, 1, 1, 0.65}, turns(0.55, 0.95, 120, 60), 0}, 3);
    steps.Ended();
    const Played second = play({"start", 24, 0x9, {1, 1, 1, 0.65},
                                [](double t, unsigned int) { return t < 20 ? 0.95 : 0.55; }, 0}, 1);
    Check(first.ups >= 3 && second.level == 0 && second.lastLow < 150,
          "rebuilt as HDR10 or SDR: a wait that one video made long is not that of the next (until second " +
              std::to_string(static_cast<int>(second.lastLow)) + ")");
  }
  if (g_failures)
    std::printf("STEP-LOADS FAILED: %d of %d\n", g_failures, g_checks);
  else
    std::printf("STEP-LOADS PASSED: %d checks\n", g_checks);
  return g_failures ? 1 : 0;
}
