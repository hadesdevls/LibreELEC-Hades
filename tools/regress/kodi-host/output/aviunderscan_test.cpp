/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  aviunderscan_test.cpp: AviUnderscan.h (videoscreen.hadesaviunderscan): the value of
 *  nvidia-modeset.hades_avi_underscan as the kernel prints it, and what is done with the setting:
 *  nothing where the driver has no such parameter or it is as the setting wants it; written, and the
 *  output turned off and on only where it is on, drives an HDMI display and no Dolby Vision goes out
 *  (which says underscanned in any case). Every case against a table written here, and the rule
 *  that sets the output again wherever the value changes must fail.
 *  Prints FAIL lines and AVIUNDERSCAN-TEST PASSED or FAILED last.
 */

#include "AviUnderscan.h"

#include <cstdio>
#include <optional>

using namespace KODI::WINDOWING::GBM::AVI_UNDERSCAN;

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

static const char* Name(Act act)
{
  switch (act)
  {
    case Act::NOTHING:
      return "nothing";
    case Act::WRITE:
      return "write";
    case Act::WRITE_AND_SET_AGAIN:
      return "write and set again";
  }
  return "?";
}

// the table: what is wanted for each case, written out
static Act Wanted(std::optional<bool> parameter, bool wanted, bool outputOn, bool hdmi, bool dv)
{
  if (!parameter.has_value())
    return Act::NOTHING; // the driver in use has no such parameter
  if (parameter.value() == wanted)
    return Act::NOTHING; // as it is
  if (outputOn && hdmi && !dv)
    return Act::WRITE_AND_SET_AGAIN; // an AVI InfoFrame that changes now
  return Act::WRITE;
}

int main()
{
  // the text of a boolean parameter of the kernel
  CHECK(ValueOf("Y") == std::optional<bool>(true), "Y is on");
  CHECK(ValueOf("N") == std::optional<bool>(false), "N is off");
  for (const char* other : {"", "y", "n", "1", "0", "YES", "Y\n", " Y"})
    CHECK(!ValueOf(other).has_value(), "\"%s\" is no value", other);

  // every case
  const std::optional<bool> parameters[] = {std::nullopt, false, true};
  int setAgain = 0;
  int oldRuleDiffers = 0;
  for (const auto& parameter : parameters)
    for (int wanted = 0; wanted < 2; wanted++)
      for (int on = 0; on < 2; on++)
        for (int hdmi = 0; hdmi < 2; hdmi++)
          for (int dv = 0; dv < 2; dv++)
          {
            const Act got = Decide(parameter, wanted, on, hdmi, dv);
            const Act want = Wanted(parameter, wanted, on, hdmi, dv);
            CHECK(got == want, "parameter %s, setting %d, output %s, %s, %s: %s (wanted %s)",
                  parameter ? (*parameter ? "Y" : "N") : "none", wanted, on ? "on" : "off",
                  hdmi ? "HDMI" : "no HDMI", dv ? "Dolby Vision" : "no Dolby Vision", Name(got),
                  Name(want));
            setAgain += got == Act::WRITE_AND_SET_AGAIN;
            // the other way: a rule that sets the output again wherever the value changes
            const Act oldRule = !parameter || *parameter == static_cast<bool>(wanted)
                                    ? Act::NOTHING
                                    : Act::WRITE_AND_SET_AGAIN;
            oldRuleDiffers += oldRule != want;
          }
  // the output set again in 2 of the 48 cases: the value changes either way, the output on, HDMI,
  // no Dolby Vision
  CHECK(setAgain == 2, "the output set again in %d cases (2 wanted)", setAgain);
  // that rule is wrong where the value changes and the output is off, not HDMI or in Dolby Vision:
  // 2 values times 7
  CHECK(oldRuleDiffers == 14, "the rule that always sets the output again differs in %d cases (14 wanted)",
        oldRuleDiffers);

  // the named cases of the setting
  CHECK(Decide(false, true, true, true, false) == Act::WRITE_AND_SET_AGAIN,
        "turned on in SDR on an HDMI display: sent now");
  CHECK(Decide(true, false, true, true, false) == Act::WRITE_AND_SET_AGAIN,
        "turned off in SDR on an HDMI display: sent now");
  CHECK(Decide(false, true, true, true, true) == Act::WRITE,
        "turned on in Dolby Vision: written, the screen left as it is");
  CHECK(Decide(false, true, false, true, false) == Act::WRITE,
        "turned on with the output off: written, sent when it is on");
  CHECK(Decide(false, true, true, false, false) == Act::WRITE,
        "turned on with a DisplayPort display: written only");
  CHECK(Decide(false, false, true, true, false) == Act::NOTHING,
        "the start of a default system: nothing, the output left as it is");
  CHECK(Decide(std::nullopt, true, true, true, false) == Act::NOTHING,
        "another driver: nothing");
  CHECK(LOOK_AFTER_MS >= 500 && LOOK_AFTER_MS <= 3000, "looked at %d ms after the first frame",
        LOOK_AFTER_MS);
  CHECK(std::string_view(PARAMETER) == "/sys/module/nvidia_modeset/parameters/hades_avi_underscan",
        "the parameter of nvidia-modeset");

  std::printf("%d checks, %d failed\n", checks, fails);
  if (fails)
    std::printf("AVIUNDERSCAN-TEST FAILED (%d)\n", fails);
  else
    std::printf("AVIUNDERSCAN-TEST PASSED\n");
  return fails ? 1 : 0;
}
