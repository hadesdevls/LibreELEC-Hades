// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades 1.3.2, host test: the end of the HDR signalling that the driver refused, asked for once more by another
// request of SetHDR() without a picture (the renderer of the video that goes) while the refused one waits to be
// asked for again (CHDRSignal::EndRetry of HDRSignal.h, with CModesetRetry as the tree has them).
//
// The case of a report (amdgpu, the end of native Dolby Vision): the settle in the renderer's own SetHDR() found
// the end refused ("asked for again ... 6 times in all"), the same SetHDR() took the metadata away again, and the
// change of mode 1.4 s later carried it. The end had gone out, and the log never said so: the request had started
// the count again, and an end taken with no refusal says nothing. Here the refusals go on: the end that goes out
// says after how many, and six commits of it in all are the bound, whichever request carried each.
//
// Against the header before (each request of the end starts again), the checks of cases 1 and 2 fail.
//
// g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -I<kodi>/xbmc -I<kodi>/xbmc/windowing/gbm
#include "HDRSignal.h"

#include <chrono>
#include <cstdio>
#include <string>

using KODI::WINDOWING::GBM::CHDRSignal;
using EndRetry = CHDRSignal::EndRetry;
using Then = EndRetry::Then;
using Settled = CHDRSignal::Settled;
using Clock = EndRetry::Clock;

namespace
{
int g_failures = 0, g_checks = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}
constexpr uint64_t HDR = 77; // the blob of the HDR metadata that the kernel keeps
constexpr unsigned int CModesetRetryAttempts()
{
  return KODI::WINDOWING::GBM::CModesetRetry::ATTEMPTS;
}
} // namespace

int main()
{
  const auto t0 = Clock::now();
  using std::chrono::seconds;

  // 1. the report: refused, the renderer asks for the end again itself, the change of mode carries it
  {
    EndRetry r;
    r.Requested(false, true); // the end (no picture, metadata taken away)
    const Then first = r.Found(Settled::OTHER, 0, HDR, t0);
    Check(first == Then::AGAIN && r.Refusals() == 1, "1: the first refusal is AGAIN, 1 refusal");
    r.Requested(false, true); // the renderer of the video that goes: SetHDR(nullptr)
    Check(!r.AsksAgain(t0, false, true, false),
          "1: nothing asks for the end again before the request that carries it is settled");
    const Then end = r.Found(Settled::TAKEN, 0, 0, t0 + seconds(1));
    Check(end == Then::TAKEN, "1: the end went out (TAKEN)");
    Check(r.Refusals() == 1, "1: ... after 1 refusal, which the log says (it said " +
                                 std::to_string(r.Refusals()) + ")");
  }

  // 2. the bound: six commits of the end in all, whichever request carried each (a request of the renderer
  // between the retries does not start the count again)
  {
    EndRetry r;
    auto t = t0;
    r.Requested(false, true);
    Then then = r.Found(Settled::OTHER, 0, HDR, t); // 1
    r.Requested(false, true); // the renderer's own request
    then = r.Found(Settled::OTHER, 0, HDR, t); // 2
    unsigned int asked = 0;
    for (int i = 0; i < 20 && then == Then::AGAIN; ++i)
    {
      t += seconds(3);
      if (!r.AsksAgain(t, false, true, false))
        continue;
      ++asked;
      r.AskedAgain(true);
      then = r.Found(Settled::OTHER, 0, HDR, t);
    }
    Check(then == Then::GIVEN_UP, "2: given up");
    Check(r.Refusals() == CModesetRetryAttempts(), "2: after " + std::to_string(r.Refusals()) +
                                                      " refusals, the bound is " +
                                                      std::to_string(CModesetRetryAttempts()));
    Check(asked == CModesetRetryAttempts() - 2, "2: asked again " + std::to_string(asked) + " times");
  }

  // 3. after it was given up, the next end starts from the start
  {
    EndRetry r;
    auto t = t0;
    r.Requested(false, true);
    Then then = r.Found(Settled::OTHER, 0, HDR, t);
    for (int i = 0; i < 20 && then == Then::AGAIN; ++i)
    {
      t += seconds(3);
      if (r.AsksAgain(t, false, true, false))
      {
        r.AskedAgain(true);
        then = r.Found(Settled::OTHER, 0, HDR, t);
      }
    }
    Check(then == Then::GIVEN_UP, "3: given up first");
    r.Requested(false, true);
    then = r.Found(Settled::OTHER, 0, HDR, t);
    Check(then == Then::AGAIN && r.Refusals() == 1, "3: a new end after it counts from 1");
  }

  // 4. a video that starts meanwhile stops it, as before; and an end taken at once says nothing
  {
    EndRetry r;
    r.Requested(false, true);
    r.Found(Settled::OTHER, 0, HDR, t0);
    r.Requested(true, false);
    Check(!r.AsksAgain(t0 + seconds(3), false, true, false), "4: a video that starts stops it");
    Check(r.Found(Settled::TAKEN, 0, 0, t0 + seconds(3)) == Then::NOTHING, "4: nothing followed");
    EndRetry s;
    s.Requested(false, true);
    Check(s.Found(Settled::TAKEN, 0, 0, t0) == Then::TAKEN && s.Refusals() == 0,
          "4: taken at once: TAKEN with no refusal (silent)");
  }

  std::printf("%d checks, %d failed\n", g_checks, g_failures);
  if (!g_failures)
    std::printf("HDREND-CARRY-TEST PASSED\n");
  return g_failures ? 1 : 0;
}
