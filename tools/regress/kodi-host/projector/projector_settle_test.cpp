// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// projector_settle_test (1.3, list point 58, JonnyVee's "projector no response" now and then with a JVC): when the
// projector control of Hades talks to a projector around a change of the output, with ProjectorPolicy.h of the tree
// under test.
//  - a kind of signal is taken once the output has lasted 3 s, its kind and its mode: the refresh rate of a video is
//    set once its first picture is decoded, after the video has begun (CVideoPlayer sets m_HasVideo when it opens the
//    stream, CRenderManager::UpdateResolution() switches after Configure()), and at its end; before, the 3 s were
//    counted from the change of the kind alone, and a picture mode could go out while the output changed;
//  - for 20 s after the output changed, a talk that fails as a projector that is locking onto the new signal does
//    (no answer, busy, no connection) is asked again 2 s later with no notice (QuietRetry()), and a command it did not
//    answer is sent again (CommandRefused()); a password, an address or an answer of another protocol is said at
//    once, and every failure once the output has settled, as before;
//  - a talk begins at least 1 s after the last one ended (TalkGapSeconds()), as two commands of one talk.
// Where the tree under test has no such rule (the tree before), its check fails and says so ("absent").
// Prints "ok: ..." or "FAIL: ..." per check and "PROJECTOR-SETTLE PASSED" or "PROJECTOR-SETTLE FAILED (n)".

#include "network/ProjectorLink.h"
#include "network/ProjectorPolicy.h"

#include <cstdio>
#include <string>

using namespace PROJECTOR;

namespace
{
int g_fails = 0;
bool g_absent = false;

void Check(bool ok, const std::string& what)
{
  if (!ok)
    g_fails++;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
}

// (the tree before has no mode in Update(), and none of the rules below: each is asked only where it is)
template<typename F>
concept HasMode = requires(F f, std::string m) { f.Update(0.0, Signal::SDR, m); };
template<typename F>
concept HasSettling = requires(const F f) {
  { f.Settling(0.0) } -> std::same_as<bool>;
};

template<typename F>
Signal Update(F& f, double t, Signal kind, const std::string& mode)
{
  if constexpr (HasMode<F>)
    return f.Update(t, kind, mode);
  else
    return f.Update(t, kind);
}
template<typename F>
bool Settling(const F& f, double t)
{
  if constexpr (HasSettling<F>)
    return f.Settling(t);
  else
  {
    g_absent = true;
    return false;
  }
}

//! the kinds taken while a kind and an output mode are fed every 0.25 s (the thread of the control) from t0 to t1,
//! each with the time it was taken
std::string Taken(CSignalFollow& f, double t0, double t1, Signal kind, const std::string& mode)
{
  std::string taken;
  for (double t = t0; t < t1 - 1e-9; t += 0.25)
    if (const Signal k = Update(f, t, kind, mode); k != Signal::NONE)
      taken += std::string(taken.empty() ? "" : ",") + SignalName(k) + "@" + std::to_string(t).substr(0, 5);
  return taken;
}
} // namespace

// rules of the tree under test, or none: an overload of ours is chosen only where the tree has none
namespace absent
{
inline bool QuietRetry(...)
{
  g_absent = true;
  return false;
}
inline bool CommandRefused(...)
{
  g_absent = true;
  return true;
}
template<typename T = void>
double TalkGapSeconds()
{
  g_absent = true;
  return 0.0;
}
} // namespace absent

int main()
{
  using namespace absent;
  const std::string gui = "3840x2160@60.000", film = "3840x2160@23.976";

  // ---- a film in SDR with a mode of its own for the menus: the video begins at 10 s, the output switches to its
  // refresh rate at 12 s (its first picture decoded; a stream from the network takes longer), the film ends at 40 s
  // and the output switches back at 40.5 s
  {
    CSignalFollow f;
    std::string got = Taken(f, 0.0, 10.0, Signal::MENUS, gui);
    got += "/" + Taken(f, 10.0, 12.0, Signal::SDR, gui);
    got += "/" + Taken(f, 12.0, 40.0, Signal::SDR, film);
    const bool settlingAfterSwitch = Settling(f, 13.0) && Settling(f, 31.75);
    const bool settledLater = !Settling(f, 32.25) && !g_absent;
    got += "/" + Taken(f, 40.0, 40.5, Signal::MENUS, film);
    got += "/" + Taken(f, 40.5, 60.0, Signal::MENUS, gui);
    Check(got == "SDR of the menus@3.000//SDR@15.00//SDR of the menus@43.50",
          "the mode of the film goes out 3 s after the output switched to its rate (15 s), not 3 s after the video "
          "began (13 s, while the output changed), and the menus' 3 s after it switched back (" +
              got + ")");
    Check(settlingAfterSwitch && settledLater,
          std::string("the output is settling for 20 s after it switched (12 s to 32 s)") +
              (g_absent ? ": absent" : ""));
  }
  g_absent = false;

  // ---- a refresh rate that changes and a kind that does not: nothing sent, as before
  {
    CSignalFollow f;
    std::string got = Taken(f, 0.0, 10.0, Signal::HDR10, film);
    got += "/" + Taken(f, 10.0, 30.0, Signal::HDR10, "3840x2160@24.000");
    Check(got == "HDR10@3.000/", "a change of the rate alone sends no mode again (" + got + ")");
  }

  // ---- an HDR film: HDR goes out with its first picture, after the switch; the mode 3 s after it, as before
  {
    CSignalFollow f;
    std::string got = Taken(f, 0.0, 10.0, Signal::SDR, gui);
    got += "/" + Taken(f, 10.0, 11.0, Signal::SDR, film);
    got += "/" + Taken(f, 11.0, 30.0, Signal::HDR10, film);
    Check(got == "SDR@3.000//HDR10@14.00", "HDR10 taken 3 s after it went out (" + got + ")");
  }

  // ---- what a talk that fails while the output settles does
  {
    g_absent = false;
    const bool quiet = QuietRetry(Failure::NO_ANSWER, true) && QuietRetry(Failure::BUSY, true) &&
                       QuietRetry(Failure::UNREACHABLE, true);
    Check(quiet && !g_absent, std::string("while the output settles, no answer, busy or no connection is asked again "
                                          "quietly") +
                                  (g_absent ? ": absent" : ""));
    g_absent = false;
    const bool said = !QuietRetry(Failure::PASSWORD_REFUSED, true) && !QuietRetry(Failure::PASSWORD_NEEDED, true) &&
                      !QuietRetry(Failure::ADDRESS, true) && !QuietRetry(Failure::PROTOCOL, true) &&
                      !QuietRetry(Failure::STOPPED, true);
    const bool settled = !QuietRetry(Failure::NO_ANSWER, false) && !QuietRetry(Failure::BUSY, false) &&
                         !QuietRetry(Failure::UNREACHABLE, false);
    Check(said && settled && !g_absent,
          "a password, an address or another protocol is said at once, and every failure once the output has "
          "settled, as before");
    g_absent = false;
    const bool again = !CommandRefused(Failure::NO_ANSWER, true);
    const bool kept = CommandRefused(Failure::NO_ANSWER, false) && CommandRefused(Failure::REJECTED, true) &&
                      CommandRefused(Failure::NOT_AVAILABLE, true) && CommandRefused(Failure::PROTOCOL, true) &&
                      !CommandRefused(Failure::UNREACHABLE, false);
    Check(again && !g_absent, std::string("a command not answered while the output settles is sent again") +
                                  (g_absent ? ": absent" : ""));
    Check(kept, "a command refused, or not answered once the output has settled, is not sent again, as before");
    g_absent = false;
    const double gap = TalkGapSeconds();
    Check(gap == Timeouts{}.gapMs / 1000.0 && gap == 1.0 && !g_absent,
          "a talk begins at least 1 s after the last one ended, as two commands of one talk (" + std::to_string(gap) +
              " s)");
  }

  std::printf(g_fails ? "PROJECTOR-SETTLE FAILED (%d)\n" : "PROJECTOR-SETTLE PASSED\n", g_fails);
  return g_fails ? 1 : 0;
}
