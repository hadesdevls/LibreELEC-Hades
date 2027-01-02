// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test: how a picture that is shown at half its size is halved (CDVHalvingChoice, xbmc/windowing/gbm/
// DVHalvingChoice.h of the tree under test), fed as CWinSystemGbmGLESContext feeds it: each new picture asked for and
// drawn, its GPU time back three pictures later, and with it the step-down of the fidelity (CDVConvertStep). Checked:
//
//   - a GPU that draws it with room to spare never draws it another way, whatever the other would take;
//   - a Radeon 890M with 3D of Dolby Vision at 48 Hz (17 ms of 20.8 through the texture, 9 without, as zombie10k told it
//     on AVSForum): halved as it is read two seconds after it starts, and the fidelity is never lowered;
//   - a GPU for which that is the slower way goes on as it was, asked twice and not a third time in two hours;
//   - with a clock that changes from one second to the next, the faster way all the same;
//   - a picture drawn again is asked for the same way, and is no part of a comparison; one that is not timed is halved
//     as is known; one that is not halved, or a GPU that gives no times or cannot compile the shader, as before;
//   - a seek in the middle of a comparison begins it again; each level of the fidelity has its own, and begins where
//     another level of the format is;
//   - in the source, every view of a 3D picture is asked for alike, and the times of a comparison are not the step-down's.
// Prints "FAIL:" lines and "HALVING-CHOICE PASSED: <n> checks" or "HALVING-CHOICE FAILED: <n> of <n>".
#include "DVConvertStep.h"
#include "DVHalvingChoice.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <string>

using KODI::WINDOWING::GBM::CDVConvertStep;
using KODI::WINDOWING::GBM::CDVHalvingChoice;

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

constexpr uint64_t PAIR = (UINT64_C(1) << 63) | 77;
constexpr unsigned int LADDER = 0x9;
constexpr double P48 = 1000.0 / 48;

struct Gpu
{
  double apart = 0; // ms of a picture halved through the texture, at level 0
  double asRead = 0;
  double level3 = 1; // what level 3 takes of that
  std::function<double(unsigned int)> held = [](unsigned int) { return 1.0; }; // ... and everything at a picture
  bool times = true;
  bool halved = true; // the picture is shown at half its size
  bool refuses = false; // the GPU does not compile the shader
};

struct Played
{
  unsigned int asRead = 0; // pictures halved as they are read
  unsigned int trials = 0; // comparisons that ended
  unsigned int changes = 0;
  unsigned int firstChange = 0; // the picture at which the way changed
  unsigned int reduced = 0; // pictures at a lower fidelity
  bool last = false;
  CDVHalvingChoice::Verdict verdict;
};

struct Player
{
  CDVHalvingChoice choice;
  CDVConvertStep step;
  int64_t flip = 1;
  struct Sent
  {
    CDVHalvingChoice::Pick pick;
    CDVConvertStep::Frame frame;
    double ms;
  };
  std::deque<Sent> sent;

  Player()
  {
    step.Configure(-1, true);
    step.Restart();
  }

  Played Play(const Gpu& gpu, unsigned int pictures, double period = P48, uint64_t format = PAIR)
  {
    Played film;
    for (unsigned int n = 0; n < pictures; ++n)
    {
      while (sent.size() >= 3)
      {
        const Sent s = sent.front();
        sent.pop_front();
        const auto verdict = choice.Timed(s.pick, s.ms, period);
        if (verdict.decided)
        {
          film.verdict = verdict;
          ++film.trials;
          if (verdict.changed && !film.changes++)
            film.firstChange = n;
        }
        step.Timed(s.frame, s.ms, period, false, s.pick.Comparing());
      }
      const int level = step.Level(format, LADDER);
      const auto pick = choice.Next(format, level, true);
      const bool asRead = pick.asRead && gpu.halved && !gpu.refuses;
      choice.Drew(pick, gpu.halved, asRead);
      const CDVConvertStep::Frame frame{true, format, level, LADDER};
      const double ms = (asRead ? gpu.asRead : gpu.apart) * (level ? gpu.level3 : 1) * gpu.held(n);
      if (gpu.times && choice.Halved())
        sent.push_back({pick, frame, ms});
      step.Committed(frame);
      flip += static_cast<int64_t>((ms > 0.85 * period && n % 4 == 0 ? 2 : 1) * period * 1e6);
      step.Flipped(flip, period);
      film.asRead += pick.asRead ? 1 : 0;
      film.reduced += level ? 1 : 0;
      film.last = pick.asRead;
    }
    return film;
  }
};

int main()
{
  constexpr unsigned int HOUR = 48 * 3600;
  {
    Player p;
    const Played f = p.Play({0.55 * P48, 0.2 * P48}, HOUR);
    Check(f.asRead == 0 && f.trials == 0, "a GPU with room to spare: every picture as before, and nothing is tried");
  }
  {
    Player p;
    const Gpu radeon{17.0, 9.0, 0.66};
    const Played f = p.Play(radeon, HOUR);
    Check(f.last && f.changes == 1 && f.firstChange < 80 && f.asRead > HOUR - 80,
          "the 890M: halved as it is read from picture " + std::to_string(f.firstChange));
    Check(std::fabs(f.verdict.apartMs - 17) < 1e-9 && std::fabs(f.verdict.asReadMs - 9) < 1e-9, "... with what each way took");
    Check(f.reduced == 0, "... and its fidelity is never lowered");
    p.choice.Restart();
    p.step.Ended();
    const Played g = p.Play(radeon, 1000);
    Check(g.asRead == 1000 && g.trials == 0, "... and the next video begins so");
  }
  {
    Player p;
    const Played f = p.Play({14.0, 15.5}, 2 * HOUR);
    Check(f.trials == 2 && f.changes == 0 && !f.last && f.verdict.sure, "the slower way there: asked twice, and never used");
    Check(f.asRead == 2 * 24, "... for the pictures of two comparisons: " + std::to_string(f.asRead));
    Player q;
    const Played g = q.Play({14.0, 13.6}, 2 * HOUR);
    Check(g.trials == 2 && g.changes == 0, "... nor for so little as 3 %");
  }
  {
    // something else held the GPU up while the faster way was drawn: the next comparison says so
    Player p;
    const Played f = p.Play({14.0, 18.0}, 80);
    const Played g = p.Play({14.0, 12.0}, HOUR);
    Check(f.trials == 1 && !f.last && g.changes == 1 && g.last, "one comparison is not believed for good");
  }
  {
    // the clock of the GPU changes once, at any picture of the comparison, up or down
    unsigned int wrong = 0;
    for (const double after : {0.7, 1.3})
      for (const bool slower : {false, true})
        for (unsigned int at = 0; at < 90; ++at)
        {
          Player p;
          Gpu gpu{14.0, slower ? 15.4 : 12.6};
          gpu.held = [&](unsigned int n) { return n < at ? 1.0 : after; };
          const Played f = p.Play(gpu, 120);
          wrong += f.trials && f.last == slower ? 1 : 0;
        }
    Check(wrong == 0, "a clock that changes half way: the slower way in " + std::to_string(wrong) + " of 360");
  }
  {
    unsigned int wrong = 0;
    for (unsigned int seed = 1; seed <= 300; ++seed)
    {
      std::mt19937 random(seed);
      std::uniform_real_distribution<double> even(0, 1);
      double clock = 1;
      Player p;
      Gpu gpu{15.0, 12.5};
      if (seed % 2)
        std::swap(gpu.apart, gpu.asRead);
      // (a clock that wanders, and a picture in eight held up by something else)
      gpu.held = [&](unsigned int)
      {
        clock = 1 + 0.98 * (clock - 1) + 0.04 * (even(random) - 0.5);
        return clock * (even(random) < 0.125 ? 1.8 : 1.0);
      };
      wrong += p.Play(gpu, 120).last != (gpu.asRead < gpu.apart) ? 1 : 0;
    }
    Check(wrong <= 6, "a clock that wanders, pictures held up: the slower way in " + std::to_string(wrong) + " of 300");
  }
  {
    // drawn again (the pause, a film at 24 on a display at 60): the same answer, and the comparison waits
    CDVHalvingChoice c;
    const auto one = [&](double ms)
    {
      const auto pick = c.Next(PAIR, 0, true);
      c.Drew(pick, true, pick.asRead);
      return std::pair(pick, c.Timed(pick, ms, P48));
    };
    unsigned int n = 0;
    while (!one(17).first.Comparing() && ++n < 100)
      ;
    const auto first = c.Next(PAIR, 0, true);
    bool same = first.Comparing() && first.asRead;
    for (int i = 0; i < 500; ++i)
      same = same && c.Next(PAIR, 0, true).asRead == first.asRead;
    Check(n < 20 && same, "a picture drawn again is halved as it was");
    Check(!c.Next(PAIR, 0, false).asRead && !c.Next(PAIR, 0, false).Comparing(), "one that is not timed: as is known");
    c.Restart();
    Check(!c.Next(PAIR, 0, true).Comparing() && !c.Halved(), "a seek: what there was of the comparison is dropped");
    unsigned int ends = 0;
    bool asRead = false;
    for (int i = 0; i < 100; ++i)
    {
      const auto pick = c.Next(PAIR, 0, true);
      c.Drew(pick, true, pick.asRead);
      const auto verdict = c.Timed(pick, pick.asRead ? 9 : 17, P48);
      ends += verdict.decided ? 1 : 0;
      asRead = verdict.decided ? verdict.asRead : asRead;
    }
    Check(ends == 1 && asRead, "... and it is made again");
    Check(c.Next(PAIR, 3, true).asRead && !c.Next(PAIR + 1, 0, true).asRead && !c.Next(0, 0, true).asRead,
          "another level begins where that one is, another format and one not known as before");
  }
  {
    // each level is asked: at level 3 the other way is the faster here
    CDVHalvingChoice c;
    const auto play = [&](int level, double apart, double asRead)
    {
      bool last = false;
      for (int i = 0; i < 200; ++i)
      {
        const auto pick = c.Next(PAIR, level, true);
        c.Drew(pick, true, pick.asRead);
        c.Timed(pick, pick.asRead ? asRead : apart, P48);
        last = pick.asRead;
      }
      return last;
    };
    Check(play(0, 20, 16) && !play(3, 14, 17) && play(0, 20, 16), "each level of the fidelity has a way of its own");
  }
  {
    Player p;
    Gpu gpu{17.0, 9.0, 0.66};
    gpu.times = false;
    Check(p.Play(gpu, HOUR).asRead == 0, "a GPU that gives no times: as before");
    Player q;
    gpu.times = true;
    gpu.halved = false;
    Check(q.Play(gpu, HOUR).asRead == 0, "a picture that is not halved: as before");
    Player r;
    gpu.halved = true;
    gpu.refuses = true;
    const Played f = r.Play(gpu, HOUR);
    Check(f.asRead == 1 && !f.last && f.trials == 0, "a GPU that does not compile the shader: asked once at level 0, " +
                                                        std::to_string(f.asRead) + " times");
  }
  {
    std::ifstream file(KODI_TREE "/xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
    const std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const auto has = [&source](const char* text) { return source.find(text) != std::string::npos; };
    Check(has("  if (begin)\n    m_halvingPick = m_halving.Next(format, level, timed);\n"
              "  m_dvConvertBridge->SetHalving(m_halvingPick.asRead);") &&
              has("HalvingAsk(KODI::UTILS::STEREO3D::TimerBegins(m_stereoRole), format, stepLevel, !apart);") &&
              has("    HalvingAsk(true, format, m_stereoLevel, steps);") &&
              has("  else\n    HalvingAsk(false, format, m_stereoLevel, steps);"),
          "every view of a 3D picture is asked for as its first one");
    Check(has("m_gpuPower && m_gpuPower->MayHelp(),\n                                       timer.halving.Comparing());"),
          "the times of a comparison are not the step-down's");
    Check(has("  if (!m_convStep.Measuring(own) && !m_halving.Halved())\n    return;"),
          "timed also where the fidelity is never to be lowered");
  }
  if (g_failures)
    std::printf("HALVING-CHOICE FAILED: %d of %d\n", g_failures, g_checks);
  else
    std::printf("HALVING-CHOICE PASSED: %d checks\n", g_checks);
  return g_failures ? 1 : 0;
}
