/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of what the settings say of a display, kept for each one (windowing/gbm/DisplayValues.h, 3.0):
 * one display's values never shown for another, what is made by hand starting at nothing on a new one and what is declared
 * staying as it was; nothing changed for who has one display; and the file, read as it was written.
 *   g++ -std=c++20 -Wall -Wextra -Werror -I <kodi>/xbmc -o t display_values_test.cpp && ./t
 */
#include "windowing/gbm/DisplayValues.h"

#include <cstdio>
#include <set>
#include <string>

using namespace KODI::WINDOWING::GBM::DISPLAY_VALUES;

static int g_checks = 0, g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

int main()
{
  const std::string fine = "videoscreen.hadesfinehdr", peak = "videoscreen.hadesdvhdr10peak";
  Values defaults;
  std::set<std::string> ids;
  for (const Entry& e : Entries())
  {
    defaults[e.setting] = "";
    ids.insert(e.setting);
  }
  defaults[peak] = "0";
  Check(ids.size() == Entries().size() && EntryOf(fine) && EntryOf(fine)->own && EntryOf(peak) && !EntryOf(peak)->own &&
            !EntryOf("videoscreen.hadessaturation"),
        "each setting once; the fine adjustment is made by hand, the light is declared, the film's colour is not of a display");
  // one display: from the first time on, what it had
  Values now = defaults;
  now[fine] = "black=0.4";
  now[peak] = "800";
  CDisplayValues kept;
  Check(kept.Empty() && kept.For("A", now, defaults) == now, "with nothing kept, the display in use keeps what the settings have");
  for (const auto& [id, value] : now)
    kept.Remember("A", id, value);
  Check(kept.For("A", now, defaults) == now, "... and from then on it is its own");
  // another one
  Values other = kept.For("B", now, defaults);
  Check(other[fine].empty() && other[peak] == "800", "on a new display, what is made by hand starts at nothing and what is declared stays");
  Check(kept.Remember("B", fine, "white=-10") && kept.Remember("B", peak, "120") && !kept.Remember("B", peak, "120"), "a change is noted, once");
  Values b = now;
  b[fine] = "white=-10";
  b[peak] = "120";
  Values a = kept.For("A", b, defaults);
  Check(a[fine] == "black=0.4" && a[peak] == "800", "back on the first one, its own values");
  Values again = kept.For("B", a, defaults);
  Check(again[fine] == "white=-10" && again[peak] == "120", "... and on the other, its own");
  Check(kept.For("", b, defaults) == b, "a display that cannot be told from others changes nothing");
  // the file
  CDisplayValues read;
  read.Parse(kept.Text());
  Check(read.Text() == kept.Text() && !read.Empty() && read.For("A", b, defaults) == a, "the file is read as it was written, empty values too");
  Check(!kept.Remember("A\tB", fine, "x") && !kept.Remember("A", fine, "x\ny") && !kept.Remember("", fine, "x") &&
            !kept.Remember("A", "videoscreen.hadessaturation", "5"),
        "a name or a value that would break the file, and a setting of the film, are not noted");
  read.Parse("nothing\nA\tvideoscreen.other\t1\n\tvideoscreen.hadesfinehdr\t1\nA\tvideoscreen.hadesfinehdr\tblack=1\textra\r\n"
             "C\tvideoscreen.hadesfinehdr\tblack=1\r\n");
  Check(read.Text() == "C\tvideoscreen.hadesfinehdr\tblack=1\n", "of a file touched by hand, only the lines that are whole");
  CDisplayValues many;
  for (int i = 0; i < 40; ++i)
  {
    if (i % 10 == 0)
      many.Remember("one", fine, "black=" + std::to_string(i));
    many.Remember("D" + std::to_string(i), fine, "white=-1");
  }
  Values first = many.For("one", defaults, defaults), gone = many.For("D0", defaults, defaults), last = many.For("D39", defaults, defaults);
  Check(first[fine] == "black=30" && gone[fine].empty() && last[fine] == "white=-1", "32 displays at most: the ones used last stay");
  std::printf(g_failures ? "FAILED: %d of %d\n" : "PASSED: %d failed of %d\n", g_failures, g_checks);
  return g_failures ? 1 : 0;
}
