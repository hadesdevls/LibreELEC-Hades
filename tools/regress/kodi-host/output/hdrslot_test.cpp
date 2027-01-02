/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  hdrslot_test.cpp: HdrSlot.h (videoscreen.hadeshdrslot): the parameter of i915 and of xe, and of no
 *  other driver; its value as the kernel prints it; where the setting is shown (over HDMI, where the
 *  parameter can be written, and not where the choice of display version 9 is); and what is done with
 *  it: nothing where the driver has no such parameter or it is as the setting wants it, written
 *  otherwise, and the output set again only while HDR metadata go out over HDMI. Every case against a
 *  table written here; then the parameter itself, in a file.
 *  Prints FAIL lines and HDRSLOT-TEST PASSED or FAILED last.
 */

#include "HdrSlot.h"

#include <cstdio>
#include <cstdlib>
#include <set>

#include <sys/stat.h>

using namespace KODI::WINDOWING::GBM::HDR_SLOT;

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

// the table: what is wanted for each case, written out
static Act Wanted(std::optional<int> parameter, int setting, bool hdrOut)
{
  if (!parameter.has_value())
    return Act::NOTHING; // the driver in use has no such parameter
  if (setting < 0 || setting > 4)
    return Act::NOTHING; // no value of the setting
  if (parameter.value() == setting)
    return Act::NOTHING; // as it is
  return hdrOut ? Act::WRITE_AND_SET_AGAIN : Act::WRITE;
}

int main(int argc, char** argv)
{
  CHECK(Parameter("i915") == "/sys/module/i915/parameters/hdmi_hdr_slot", "i915's own");
  CHECK(Parameter("xe") == "/sys/module/xe/parameters/hdmi_hdr_slot", "xe's own");
  for (const char* other : {"", "amdgpu", "nvidia-drm", "i915x", "radeon", "../i915"})
    CHECK(Parameter(other).empty(), "%s has no such parameter", other);

  for (int i = 0; i <= 4; i++)
    CHECK(ValueOf(std::to_string(i)) == std::optional<int>(i), "%d is a slot", i);
  for (const char* other : {"", "5", "-1", "Y", "N", "00", "1\n", " 1", "10"})
    CHECK(!ValueOf(other).has_value(), "\"%s\" is no slot", other);

  for (int writable = 0; writable < 2; writable++)
    for (int nine = 0; nine < 2; nine++)
      for (const char* type : {"HDMI-A", "HDMI-B", "DP", "eDP", "DVI-D", "Unknown", ""})
      {
        const bool hdmi = type[0] == 'H';
        CHECK(Offered(writable, type, nine) == (writable && hdmi && !nine),
              "shown: writable %d, %s, display version 9 %d", writable, type, nine);
      }

  int setAgain = 0;
  int always = 0;
  for (const std::optional<int> parameter : {std::optional<int>{}, std::optional<int>{0}, std::optional<int>{1},
                                             std::optional<int>{2}, std::optional<int>{3}, std::optional<int>{4}})
    for (int setting = -1; setting <= 5; setting++)
      for (int hdr = 0; hdr < 2; hdr++)
      {
        const Act got = Decide(parameter, setting, hdr);
        const Act want = Wanted(parameter, setting, hdr);
        CHECK(got == want, "parameter %d, setting %d, %s: %d (wanted %d)", parameter.value_or(-1), setting,
              hdr ? "HDR goes out" : "no HDR", static_cast<int>(got), static_cast<int>(want));
        setAgain += got == Act::WRITE_AND_SET_AGAIN;
        // the other way: a rule that sets the output again whatever goes out
        always += (got == Act::NOTHING ? Act::NOTHING : Act::WRITE_AND_SET_AGAIN) != want;
      }
  CHECK(setAgain == 20, "the output is set again in 20 cases (%d)", setAgain);
  CHECK(always == 20, "a rule that sets it again whatever goes out differs in 20 cases (%d)", always);

  // each slot has a name of its own in the log
  std::set<std::string> names;
  for (int i = 0; i <= 4; i++)
    names.insert(Name(i));
  CHECK(names.size() == 5, "five names (%zu)", names.size());

  // the parameter, in a file
  const std::string file = std::string(argc > 1 ? argv[1] : ".") + "/hdmi_hdr_slot";
  CHECK(!Read("").has_value() && !Writable(""), "no parameter, nothing read");
  CHECK(!Read(file + "-none").has_value(), "a parameter that is not there");
  {
    std::ofstream out(file);
    out << "0\n";
  }
  CHECK(Read(file) == std::optional<int>(0), "0 as the kernel prints it, with its end of line");
  for (int i = 4; i >= 0; i--)
    CHECK(Write(file, i) && Read(file) == std::optional<int>(i), "%d written and read", i);
  {
    std::ofstream out(file);
    out << "7\n";
  }
  CHECK(!Read(file).has_value(), "another value is no slot");
  std::remove(file.c_str());

  std::printf("%d checks\nHDRSLOT-TEST %s\n", checks, fails ? "FAILED" : "PASSED");
  return fails ? 1 : 0;
}
