/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  dp420_test.cpp: DVBRIDGE::LINK::Hdr420Value() of drm/DVBridgeLink.h, the value of DVBRIDGE_HDR_YCBCR420 that Kodi
 *  sets for HDR: every value of videoscreen.hadeshdr420 from -1 to 3, with and without a colour format that the user
 *  chose, with a driver that offers "converter" (linux-9884) and one that does not, against the rule written here
 *  (8-bit RGB or a chosen format: "never"; the value that takes a DisplayPort to HDMI converter too: "converter" where
 *  the driver offers it, "deep" where it does not; anything else: "deep"). And what did not change: the default and
 *  8-bit RGB give the same with or without "converter", and every answer is a name of the kernel header. Prints FAIL
 *  lines and DP420-TEST PASSED or FAILED last.
 */

#include "drm/DVBridgeLink.h"

#include <cstdio>
#include <cstring>

static int fails = 0;
static int checks = 0;

#define CHECK(cond, ...) \
  do \
  { \
    checks++; \
    if (!(cond)) \
    { \
      fails++; \
      std::printf("FAIL (line %d): ", __LINE__); \
      std::printf(__VA_ARGS__); \
      std::printf("\n"); \
    } \
  } while (0)

// the rule, written again: what each value of the setting asks of the driver
static const char* Wanted(int setting, bool chosen, bool offered)
{
  if (chosen)
    return "never";
  switch (setting)
  {
    case 1:
      return "never";
    case 2:
      return offered ? "converter" : "deep";
    default:
      return "deep";
  }
}

static bool Same(const char* a, const char* b)
{
  return a && b && std::strcmp(a, b) == 0;
}

int main()
{
  for (int setting = -1; setting <= 3; ++setting)
    for (int chosen = 0; chosen < 2; ++chosen)
      for (int offered = 0; offered < 2; ++offered)
      {
        const char* got = DVBRIDGE::LINK::Hdr420Value(setting, chosen != 0, offered != 0);
        const char* want = Wanted(setting, chosen != 0, offered != 0);
        CHECK(Same(got, want), "setting %d, a colour format chosen %d, \"converter\" offered %d: %s, wanted %s",
              setting, chosen, offered, got ? got : "(null)", want);
        CHECK(Same(got, "deep") || Same(got, "never") || Same(got, "converter"),
              "setting %d, chosen %d, offered %d: %s is no value of DVBRIDGE_HDR_YCBCR420", setting, chosen,
              offered, got ? got : "(null)");
      }
  // the default and 8-bit RGB ask what they asked before linux-9884, with or without "converter"
  for (int setting = 0; setting <= 1; ++setting)
    for (int chosen = 0; chosen < 2; ++chosen)
      CHECK(Same(DVBRIDGE::LINK::Hdr420Value(setting, chosen != 0, true),
                 DVBRIDGE::LINK::Hdr420Value(setting, chosen != 0, false)),
            "setting %d, chosen %d: not the same with and without \"converter\"", setting, chosen);
  // ... and "converter" only where the user asked for it
  CHECK(Same(DVBRIDGE::LINK::Hdr420Value(0, false, true), "deep"), "the default asks for \"deep\"");
  CHECK(Same(DVBRIDGE::LINK::Hdr420Value(2, false, true), "converter"),
        "the value for a DisplayPort converter asks for \"converter\"");
  std::printf("%d checks, %d failed\n", checks, fails);
  std::printf("DP420-TEST %s\n", fails ? "FAILED" : "PASSED");
  return fails ? 1 : 0;
}
