// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test of CPresentLag (xbmc/windowing/gbm/PresentLag.h): how long after the time
// that the player's clock calls for a frame its flip came, per way of presenting it.
// Build: g++ -std=c++20 -Wall -Wextra -I <tree>/xbmc/windowing/gbm presentlag_test.cpp
// With -DOLD_RULE: before it nothing was measured (the checks then fail).
#ifndef OLD_RULE
#include "PresentLag.h"
using KODI::WINDOWING::GBM::CPresentLag;
#else
#include <cstdint>
#include <string>
class CPresentLag // before: nothing of it was measured
{
public:
  enum class Way { WAITING, AHEAD, ORDINARY, COUNT };
  void Add(Way, int64_t, int64_t) {}
  unsigned int Count(Way) const { return 0; }
  double AverageMs(Way) const { return 0.0; }
  std::string Text(double) const { return {}; }
  void Reset() {}
};
#endif

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

static int failures = 0;

static void Check(const char* what, bool ok)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++failures;
}

int main()
{
  using Way = CPresentLag::Way;
  constexpr int64_t ms = 1000000;
  const int64_t t0 = 5000 * ms;
  CPresentLag lag;
  Check("nothing told: nothing to say", lag.Text(83.4).empty() && lag.Count(Way::WAITING) == 0);
  // the way that waits: flips 41.7 ms before their frames' times; ahead: 0.5 ms after
  for (int i = 0; i < 24; ++i)
  {
    const int64_t due = t0 + i * 41708333;
    lag.Add(Way::WAITING, due, due - 41708333 + (i % 2) * ms);
    lag.Add(Way::AHEAD, due, due + ms / 2);
  }
  Check("each way is counted apart", lag.Count(Way::WAITING) == 24 && lag.Count(Way::AHEAD) == 24 &&
                                         lag.Count(Way::ORDINARY) == 0);
  Check("a picture before its time is a negative time", std::fabs(lag.AverageMs(Way::WAITING) + 41.2) < 0.1);
  Check("... one after it, positive", std::fabs(lag.AverageMs(Way::AHEAD) - 0.5) < 0.01);
  lag.Add(Way::ORDINARY, t0, t0 + 3000 * ms);
  lag.Add(Way::ORDINARY, t0, t0 - 2500 * ms);
  lag.Add(Way::ORDINARY, 0, t0);
  lag.Add(Way::ORDINARY, t0, 0);
  Check("times more than 2 s apart, or not known, are left out", lag.Count(Way::ORDINARY) == 0);
  const std::string text = lag.Text(125.1);
  std::printf("text: %s\n", text.c_str());
  Check("the line has, per way, the average, the least, the most and how many, and the latency Kodi takes",
        text.find("-41.2 ms (-41.7 to -40.7) over 24 frames presented the way that waits") != std::string::npos &&
            text.find("0.5 ms (0.5 to 0.5) over 24 frames presented a frame ahead") != std::string::npos &&
            text.find("of the ordinary output") == std::string::npos &&
            text.find("125.1 ms ahead of their flips") != std::string::npos);
  lag.Reset();
  Check("after a reset, nothing", lag.Text(1.0).empty());
#ifndef OLD_RULE
  // the A/V offset, with the settings of the user that move it: the audio offset (ms) and the latency of
  // advancedsettings.xml (ms), counted in it as the frames are chosen with them
  CPresentLag av;
  for (int i = 0; i < 10; ++i)
  {
    const int64_t due = t0 + i * 41708333;
    av.Add(Way::WAITING, due, due - 140 * ms, CPresentLag::AvSettings{-100.0, 0.0});
  }
  const std::string avText = av.AvText();
  std::printf("A/V: %s\n", avText.c_str());
  Check("the A/V line says the audio offset and the latency in it, and what they move it by",
        avText.find("-140.0 ms (-140.0 to -140.0) over 10 frames, the way that waits") != std::string::npos &&
            avText.find("the audio offset of the video's settings, -0.100 s, and the video latency of "
                        "advancedsettings.xml, 0 ms, which move it by -100.0 ms") != std::string::npos &&
            avText.find("changed") == std::string::npos);
  av.Add(Way::WAITING, t0, t0 - 40 * ms, CPresentLag::AvSettings{0.0, 25.0});
  const std::string changedText = av.AvText();
  Check("settings changed in the time: said, with those at its end",
        changedText.find("+0.000 s, and the video latency of advancedsettings.xml, 25 ms, which move it by -25.0 ms "
                         "(as they are at the end: they changed in this time)") != std::string::npos);
  CPresentLag left;
  left.Add(Way::WAITING, 0, t0, CPresentLag::AvSettings{-100.0, 0.0});
  Check("an offset left out says nothing of the settings", left.AvText().empty());
  av.Reset();
  av.Add(Way::AHEAD, t0, t0 + 2 * ms, CPresentLag::AvSettings{});
  Check("after a reset, the settings of the time after it",
        av.AvText().find("+0.000 s, and the video latency of advancedsettings.xml, 0 ms, which move it by +0.0 ms") !=
                std::string::npos &&
            av.AvText().find("changed") == std::string::npos);
#endif
#ifndef OLD_RULE
  // (3.0.1) what the player information says of picture and sound: the offset without what the user's settings move
  // it by, once enough frames were counted, and of one setting alone
  CPresentLag sync;
  const CPresentLag::AvSettings moved{-100.0, 20.0}; // (an audio offset of -100 ms and 20 ms of latency: -120 ms)
  for (int i = 0; i < 47; ++i)
    sync.Add(i % 2 ? Way::AHEAD : Way::WAITING, t0 + i * ms, t0 + i * ms - 117 * ms, moved);
  Check("47 frames: not said yet", !sync.WithoutSettingsMs());
  sync.Add(Way::AHEAD, t0, t0 - 117 * ms, moved);
  Check("48 of them, 117 ms before their sound with -120 ms of the settings: 3 ms after it without them",
        sync.WithoutSettingsMs() && std::abs(*sync.WithoutSettingsMs() - 3.0) < 1e-6);
  sync.Add(Way::AHEAD, t0, t0, CPresentLag::AvSettings{});
  Check("the settings changed in between: not said", !sync.WithoutSettingsMs());
  CPresentLag plain;
  for (int i = 0; i < 60; ++i)
    plain.Add(Way::ORDINARY, t0, t0 + 2 * ms);
  Check("no settings known: not said", !plain.WithoutSettingsMs());
#endif
  std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
  return failures != 0;
}
