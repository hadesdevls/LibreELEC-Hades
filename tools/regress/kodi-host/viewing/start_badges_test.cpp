/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Host test of the badges of a video that starts (utils/StartBadges.h): what they say of what goes out, and when and
// for how long they are on the screen.

#include "utils/StartBadges.h"

#include <iostream>
#include <string>

using namespace KODI::UTILS::START_BADGES;

static int g_failed = 0;
static int g_checks = 0;

static void Check(const std::string& what, bool ok)
{
  ++g_checks;
  std::cout << (ok ? "ok   " : "FAIL ") << what << "\n";
  g_failed += !ok;
}

static void Says(const std::string& what, const Badge& badge, const std::string& want)
{
  const std::string got = badge.name + (badge.detail.empty() ? "" : " / " + badge.detail);
  Check(what + ": \"" + got + "\"", got == want);
}

//! The ms that the badges are on the screen in the next "ms", a frame every 20 ms
static uint32_t Seen(CShow& show, uint32_t& now, uint32_t ms, bool free = true)
{
  uint32_t seen = 0;
  for (const uint32_t end = now + ms; now < end; now += 20)
    seen += show.Visible(now, free) ? 20 : 0;
  return seen;
}

int main()
{
  // the picture that goes out
  Says("1 Dolby Vision with its FEL", PictureOf("dolbyvision", true, "FEL", "dolbyvision"), "Dolby Vision / FEL");
  Says("2 with its MEL", PictureOf("dolbyvision", true, "MEL", "dolbyvision"), "Dolby Vision / MEL");
  Says("3 a FEL whose layer is missing is not named", PictureOf("dolbyvision", true, "FELGAP", "dolbyvision"),
       "Dolby Vision");
  Says("4 nor a MEL that is not decoded", PictureOf("dolbyvision", true, "MELSKIP", "dolbyvision"), "Dolby Vision");
  Says("5 a base layer alone", PictureOf("dolbyvision", true, "BL", "dolbyvision"), "Dolby Vision");
  Says("6 a Dolby Vision film sent in HDR10 says HDR10", PictureOf("hdr10", false, "FEL", "dolbyvision"), "HDR10");
  Says("7 HDR10+", PictureOf("hdr10plus", false, "", "hdr10plus"), "HDR10+");
  Says("8 HLG", PictureOf("hlg", false, "", "hlg"), "HLG");
  Says("9 an HDR film sent in SDR says SDR", PictureOf("sdr", false, "", "hdr10"), "SDR");
  Says("10 an SDR video says nothing of it", PictureOf("sdr", false, "", "sdr"), "");
  Says("11 nor one that is not known", PictureOf("sdr", false, "", ""), "");
  Says("12 an output that is not known", PictureOf("", false, "FEL", "dolbyvision"), "");

  // the sound that goes out
  Says("13 Atmos over TrueHD", PassedThrough("truehd", "truehd_atmos"), "Dolby Atmos / TrueHD");
  Says("14 TrueHD without it", PassedThrough("truehd", "truehd"), "Dolby TrueHD");
  Says("15 Atmos over Dolby Digital+", PassedThrough("eac3", "eac3_ddp_atmos"), "Dolby Atmos / Dolby Digital+");
  Says("16 Atmos that Kodi encodes again to Dolby Digital", PassedThrough("ac3", "truehd_atmos"), "Dolby Digital");
  Says("17 DTS:X", PassedThrough("dtshd_ma", "dtshd_ma_x"), "DTS:X / DTS-HD MA");
  Says("18 the core of DTS:X", PassedThrough("dts", "dtshd_ma_x"), "DTS");
  Says("19 a kind that has no name", PassedThrough("", "truehd_atmos"), "");
  Says("20 decoded, by the channels sent", Decoded(8), "PCM / 7.1");
  Says("21 decoded, a layout without a name", Decoded(0), "");
  Says("21b decoded, the layout that it was opened with", Decoded(3, "3.0"), "PCM / 3.0");

  // when
  const Badges film{{"Dolby Vision", "FEL"}, {"Dolby Atmos", "TrueHD"}};
  uint32_t now = 1000;
  CShow show;
  show.Update(now, true, 1, false, {});
  Check("22 not while the output settles", Seen(show, now, 2000) == 0);
  show.Update(now, true, 1, true, film);
  Check("23 six seconds once it has, and never again for this video", Seen(show, now, 60000) == CShow::SHOWN_MS);
  show.Update(now, true, 2, true, film);
  Check("24 again for the next video", Seen(show, now, 60000) == CShow::SHOWN_MS);
  show.Update(now, true, 3, true, film);
  uint32_t seen = Seen(show, now, 2000);
  const uint32_t covered = Seen(show, now, 5000, false);
  Check("25 they make way for the controls, and the time stands still meanwhile",
        seen == 2000 && covered == 0 && Seen(show, now, 60000) == 4000);
  show.Update(now, true, 4, true, film);
  Check("26 controls open for long: the start of the video has passed",
        Seen(show, now, 21000, false) == 0 && Seen(show, now, 60000) == 0);
  show.Update(now, true, 5, true, film);
  seen = Seen(show, now, 2000);
  show.Update(now, true, 5, false, film);
  const uint32_t changing = Seen(show, now, 1500);
  show.Update(now, true, 5, true, {{"HDR10", ""}, {"PCM", "7.1"}});
  const uint32_t rest = Seen(show, now, 60000);
  Check("27 what goes out changes: gone at once, then what it is now",
        seen == 2000 && changing == 0 && rest == 4000 && show.Shown().picture.name == "HDR10");
  show.Update(now, true, 6, true, {});
  Check("28 nothing known: nothing shown", Seen(show, now, 3000) == 0);
  show.Update(now, true, 7, true, film);
  seen = Seen(show, now, 1000);
  show.Update(now, true, std::nullopt, true, film);
  Check("29 the video stops: gone at once", seen == 1000 && Seen(show, now, 3000) == 0);
  show.Update(now, false, 8, true, film);
  Check("30 off, the default: nothing", Seen(show, now, 10000) == 0);
  show.Update(now, true, 8, true, film);
  Check("31 turned on during a video: from the next one", Seen(show, now, 10000) == 0);
  show.Update(now, true, 9, true, film);
  seen = Seen(show, now, 1000);
  show.Update(now, false, 9, true, film);
  Check("32 turned off while they are shown: gone", seen == 1000 && Seen(show, now, 3000) == 0);

  std::cout << g_checks << " checks, " << g_failed << " failed\n";
  if (g_failed)
    return 1;
  std::cout << "ALL PASSED\n";
  return 0;
}
