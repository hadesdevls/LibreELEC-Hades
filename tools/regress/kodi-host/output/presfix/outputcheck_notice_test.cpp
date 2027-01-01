// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: what a Dolby Vision video says when the last "Check the Dolby Vision output" keeps it from
// native output (OutputCheckVerdict.h: Parse() of the reason, RefusalNotice()).
//
// Issues #271 and #273: a check whose measure was disturbed said not-exact, Kodi turned native Dolby Vision off on
// that output, and nothing told the user why: System Info stopped listing Dolby Vision. The video now says it, once
// for each report, with which check, when it was made, what it found, and how it is made again or cleared.
//
// g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -I<kodi>/xbmc/windowing/gbm outputcheck_notice_test.cpp
#include "OutputCheckVerdict.h"

#include <cstdio>
#include <optional>
#include <string>

using namespace KODI::WINDOWING::GBM::OUTPUT_CHECK;

namespace
{
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

bool Has(const std::string& text, const std::string& part)
{
  return text.find(part) != std::string::npos;
}

// A report as hades-output-check writes it (the shape of output-check.c's finish() and verdict_text())
const char* const REPORT = "result: not-exact\n"
                           "reason: unstable,transformed\n"
                           "summary: the output of the card changed between frames of the same picture\n"
                           "meaning: the display pipe does not pass the bytes through as they are\n"
                           "check: with the Dolby Vision tunnel, seed 0x4861646573\n"
                           "device: /dev/dri/card0, driver amdgpu, output HDMI-A-1, CRTC 89 (index 0), primary "
                           "plane 41\n"
                           "system: 7.4.0-rc5 #1 SMP PREEMPT Wed Dec  2 19:25:17 UTC 2026\n"
                           "parameters: amdgpu.dvbridge=Y amdgpu.dvbridge_dce=N\n"
                           "reason: a later line of the same name is not the reason\n";
} // namespace

int main()
{
  const Report report = Parse(REPORT);
  Check(report.result == "not-exact", "the result is read: " + report.result);
  Check(report.reason == "unstable,transformed", "the reason is read, the first after the result: " + report.reason);
  Check(report.driver == "amdgpu" && report.output == "HDMI-A-1", "the driver and the output are read");
  {
    const Report before = Parse("reason: before the result\nresult: not-exact\n");
    Check(before.reason.empty(), "a reason before the result is not taken: " + before.reason);
  }

  const std::string notice = RefusalNotice(report, "2026-12-02 22:30:31 UTC");
  Check(Has(notice, "native Dolby Vision is not used on HDMI-A-1"), "it names the output: " + notice);
  Check(Has(notice, "Dolby Vision plays converted to HDR10"), "it says what happens instead");
  Check(Has(notice, "\"Check the Dolby Vision output\" (LibreELEC settings > System > Check picture and sound)"),
        "it names the check and where it is made");
  Check(Has(notice, "made 2026-12-02 22:30:31 UTC"), "it says when the check was made");
  Check(Has(notice, "said not-exact (unstable,transformed;"), "it says what the check found");
  Check(Has(notice, RESULT_FILE), "it names the report");
  Check(Has(notice, "Making the check again replaces the report and its verdict"), "it says how to make it again");
  Check(Has(notice, "deleting the report clears it"), "it says how to clear it");
  Check(Has(notice, "with another kernel (an update) it is not taken"), "it says what sets it aside");

  {
    Report bare = report;
    bare.reason.clear();
    bare.output.clear();
    const std::string text = RefusalNotice(bare, "");
    Check(Has(text, "made at a time that could not be read"), "no time: said so: " + text);
    Check(Has(text, "said not-exact (no reason given;"), "no reason: said so");
    Check(Has(text, "is not used on this output"), "no output named: this output");
  }

  // the report keeps native output away only as Judge() says, as before: the same kernel and parameters
  {
    Now now;
    now.driver = "amdgpu";
    now.output = "HDMI-A-1";
    now.system = "7.4.0-rc5 #1 SMP PREEMPT Wed Dec  2 19:25:17 UTC 2026";
    const auto same = [](const std::string& name) -> std::optional<std::string>
    { return name == "amdgpu.dvbridge" ? "Y" : "N"; };
    Check(Judge(report, now, same) == Verdict::NOT_EXACT, "the same system: not-exact");
    now.system = "7.4.0-rc5 #1 SMP PREEMPT Fri Dec 11 10:00:00 UTC 2026";
    Check(Judge(report, now, same) == Verdict::OTHER_SYSTEM, "another kernel: not taken");
  }

  if (g_failures)
    std::printf("OUTPUTCHECK-NOTICE-TEST: %d checks, %d failed\n", g_checks, g_failures);
  else
    std::printf("OUTPUTCHECK-NOTICE-TEST PASSED: %d checks\n", g_checks);
  return g_failures ? 1 : 0;
}
