/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Host test of the wait for a slow display (windowing/gbm/DisplayWait.h): what is kept for which display and
// connection, when a video goes on, what ends the wait, and which change of the signal starts one.

#include "windowing/gbm/DisplayWait.h"

#include <iostream>
#include <string>

using namespace KODI::WINDOWING::GBM;
using namespace KODI::WINDOWING::GBM::DISPLAY_WAIT;

static int g_failed = 0;
static int g_checks = 0;

static void Check(const std::string& what, bool ok)
{
  ++g_checks;
  std::cout << (ok ? "ok   " : "FAIL ") << what << "\n";
  g_failed += !ok;
}

//! The first ms from the change at which the resources are told that the display is back
static int64_t Back(CDisplayWait wait, int64_t from, bool video)
{
  for (int64_t t = from; t < from + 60000; ++t)
    if (wait.Over(t, video))
      return t - from;
  return -1;
}

int main()
{
  // what is kept
  const std::string jvc = Key("HDMI-A-1", "JVC / DLA-NZ7"), tv = Key("HDMI-A-2", "GSM / LG TV SSCR2");
  DISPLAY_MODES::CDisplayModeMemory memory;
  memory.Remember(jvc, "9");
  Check("1 the display on its connection", SecondsOf(memory, jvc) == 9);
  Check("2 the same display on another connection does not wait",
        SecondsOf(memory, Key("HDMI-A-2", "JVC / DLA-NZ7")) == 0);
  Check("3 another display does not wait", SecondsOf(memory, tv) == 0);
  Check("4 a display or a connection that is not known has no key",
        Key("HDMI-A-1", "").empty() && Key("", "JVC / DLA-NZ7").empty() && SecondsOf(memory, "") == 0);
  DISPLAY_MODES::CDisplayModeMemory read;
  read.Parse(memory.Text());
  Check("5 written and read again", SecondsOf(read, jvc) == 9);
  read.Parse(jvc + "\t900\n" + tv + "\t-3\nDP-1: A / B\t7 s\nDP-2: A / B\tx\n");
  Check("6 a file changed by hand: never more than the longest wait, never less than none",
        SecondsOf(read, jvc) == MAX_SECONDS && SecondsOf(read, tv) == 0 &&
            SecondsOf(read, "DP-1: A / B") == 0 && SecondsOf(read, "DP-2: A / B") == 0);

  // when the display is back
  CDisplayWait wait;
  wait.Start(1000, 0, 0);
  Check("7 off: at once, as before", Back(wait, 1000, true) == 0 && !wait.Holds(1000, true));
  wait.Start(1000, 2500, 0);
  Check("8 Kodi's own delay alone: as before", Back(wait, 1000, true) == 2500 &&
                                                    Back(wait, 1000, false) == 2500 &&
                                                    !wait.Holds(2000, true) && !wait.Holds(3500, true));
  wait.Start(1000, 0, 9000);
  Check("9 a video waits", Back(wait, 1000, true) == 9000 && wait.Holds(1000, true));
  Check("10 without a video nothing waits", Back(wait, 1000, false) == 0 && !wait.Holds(1000, false));
  Check("11 the seconds of the notice", wait.Left(1000) == 9 && wait.Left(1001) == 9 && wait.Left(9001) == 1);
  wait.Start(1000, 2500, 9000);
  Check("12 with Kodi's delay: the longer of the two, not their sum",
        Back(wait, 1000, true) == 9000 && Back(wait, 1000, false) == 2500 && !wait.Holds(3499, true) &&
            wait.Holds(3500, true));
  wait.Start(1000, 12000, 9000);
  Check("13 ... whichever it is", Back(wait, 1000, true) == 12000 && !wait.Holds(12999, true));
  wait.Start(1000, 0, 3600000);
  Check("14 never longer than the longest", Back(wait, 1000, true) == MAX_SECONDS * 1000);
  wait.Start(1000, 0, 9000);
  wait.End();
  Check("15 OK ends it", wait.Over(1500, true) && !wait.Holds(1500, true));
  wait.Start(1000, 2500, 9000);
  wait.End();
  Check("16 ... and not Kodi's own delay", !wait.Over(1500, true) && wait.Over(3500, true));
  wait.Start(1000, 0, 9000);
  wait.Start(5000, 0, 9000);
  Check("17 another change: from it", Back(wait, 5000, true) == 9000);

  // a change of the kind of signal
  CSignalChange signal;
  Check("18 the first signal seen is no change", !signal.Changed(0) && !signal.Changed(0));
  Check("19 SDR to PQ is", signal.Changed(2) && !signal.Changed(2));
  Check("20 the first of a video", signal.FirstOf(7));
  Check("21 not again for the same video", signal.Changed(-1) && !signal.FirstOf(7));
  Check("22 the next video", signal.Changed(2) && signal.FirstOf(8) && !signal.FirstOf(8));

  std::cout << g_checks << " checks, " << g_failed << " failed\n";
  if (g_failed)
    return 1;
  std::cout << "ALL PASSED\n";
  return 0;
}
