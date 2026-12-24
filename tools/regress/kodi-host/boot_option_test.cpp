/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of the settings of the kernel options of the boot menus (windowing/gbm/drm/BootOption.h):
 *  - the option that the connector names, by the kernel's name and by the setting's, and where it is offered: on HDMI as
 *    named, on DisplayPort only the tunnel of AMD behind a passive adaptor that says HDMI;
 *  - what the boot menus say ("internal-disks option NAME": its first line and its exit status), and what the setting then
 *    shows: what a person chose, and where nobody did, what the card does by itself (HADES_BOOT_OPTION_DEFAULT: the Dolby
 *    Vision tunnel is on by itself on a Radeon RX 400 or RX 500 and off on a Vega), never the other way round;
 *  - what is asked of the program: a choice is written as such, also where it is what the card does by itself;
 *  - what a change came to, and the message that says it.
 */
#include "windowing/gbm/drm/BootOption.h"

#include <cstdio>
#include <string>

namespace BO = KODI::WINDOWING::GBM::BOOT_OPTION;
using BO::State;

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
  const BO::Option* dce = BO::OfKernel("amdgpu.dvbridge_dce");
  const BO::Option* gmp = BO::OfKernel("i915.hdmi_hdr_gmp");
  const BO::Option* pcon = BO::OfKernel("i915.pcon_hd_audio");
  Check(dce && gmp && pcon && dce == BO::OfSetting("videoscreen.hadesdvdce") && gmp == BO::OfSetting("videoscreen.hadeshdrgmp") &&
            pcon == BO::OfSetting("audiooutput.hadespconaudio"),
        "the options, by the kernel's name and by the setting's");
  Check(!BO::OfKernel("xe.pcon_hd_audio") && !BO::OfKernel("") && !BO::OfSetting("videoscreen.hadesdvnative"), "no other option");
  if (!dce || !gmp || !pcon)
    return 1;

  // where it is offered
  Check(BO::OfferedOn(*dce, false, {}) && BO::OfferedOn(*gmp, false, {}), "HDMI: as named");
  Check(BO::OfferedOn(*dce, true, 1), "DisplayPort, a passive adaptor that says HDMI: the tunnel of AMD");
  Check(!BO::OfferedOn(*dce, true, 0) && !BO::OfferedOn(*dce, true, 2) && !BO::OfferedOn(*dce, true, {}) &&
            !BO::OfferedOn(*gmp, true, 1),
        "DisplayPort: nothing else");

  // what the boot menus say
  const struct
  {
    int status;
    const char* said;
    State state;
    const char* name;
  } menus[] = {
      {0, "on\nThe option amdgpu.dvbridge_dce is on.\n", State::ON, "on"},
      {0, "off\nThe option ...\n", State::OFF, "off"},
      {0, "default\nNobody chose ...\n", State::DEFAULT, "default"},
      {0, "mixed\n", State::MIXED, "mixed"},
      {0, "other\n", State::OTHER, "other"},
      {0, "", State::FAILED, "failed"},
      {0, "defaults\n", State::FAILED, "failed"},
      {10, "", State::UNAVAILABLE, "unavailable"},
      {11, "default\n", State::UNAVAILABLE, "unavailable"},
      {1, "on\n", State::FAILED, "failed"},
      {-1, "", State::FAILED, "failed"},
  };
  for (const auto& m : menus)
  {
    const State state = BO::StateOf(m.status, m.said);
    Check(state == m.state && std::string(BO::NameOf(state)) == m.name,
          "exit status " + std::to_string(m.status) + ", \"" + m.said + "\": " + BO::NameOf(state));
  }

  // what the card does by itself: only "on" is on (no property, or a word not known: off)
  Check(BO::ByItself("on"), "a Radeon RX 400 or RX 500 has it by itself");
  Check(!BO::ByItself("off") && !BO::ByItself("") && !BO::ByItself("On ") && !BO::ByItself("yes"), "a Vega, and Intel, do not");
  // what the setting shows
  Check(BO::ShownOn(State::DEFAULT, true), "nobody chose, a card that has it by itself: on");
  Check(!BO::ShownOn(State::DEFAULT, false), "nobody chose, a card that does not: off");
  Check(BO::ShownOn(State::ON, true) && BO::ShownOn(State::ON, false), "turned on: on, on any card");
  Check(!BO::ShownOn(State::OFF, true) && !BO::ShownOn(State::OFF, false), "turned off: off, also where the card has it by itself");
  Check(!BO::ShownOn(State::MIXED, true) && !BO::ShownOn(State::OTHER, true) && !BO::ShownOn(State::MIXED, false), "not in every entry: off");
  // whether it is offered
  Check(BO::Offered(dce, State::DEFAULT) && BO::Offered(dce, State::ON) && BO::Offered(dce, State::OFF) &&
            BO::Offered(dce, State::MIXED) && BO::Offered(dce, State::OTHER),
        "offered where the menus can be told");
  Check(!BO::Offered(nullptr, State::DEFAULT) && !BO::Offered(dce, State::UNAVAILABLE) && !BO::Offered(dce, State::FAILED),
        "not where they cannot, nor where the connector names none");

  // what is asked of the program
  const std::vector<std::string> ask = {"/usr/lib/libreelec/internal-disks", "option", "amdgpu.dvbridge_dce"};
  auto with = [&ask](const char* word) {
    auto all = ask;
    all.emplace_back(word);
    return all;
  };
  Check(BO::Arguments(*dce) == ask && BO::Arguments(*dce, true) == with("on") && BO::Arguments(*dce, false) == with("off"),
        "a choice is written as a choice");

  // what a change came to
  Check(BO::OutcomeOf(0) == BO::Outcome::DONE && BO::OutcomeOf(14) == BO::Outcome::BUSY && BO::OutcomeOf(20) == BO::Outcome::AS_IT_WAS &&
            BO::OutcomeOf(21) == BO::Outcome::NOT_CERTAIN && BO::OutcomeOf(22) == BO::Outcome::NOT_CERTAIN &&
            BO::OutcomeOf(-1) == BO::Outcome::AS_IT_WAS,
        "what a change came to");
  Check(BO::MessageOf(BO::Outcome::DONE) == 61094 && BO::MessageOf(BO::Outcome::AS_IT_WAS) == 61095 &&
            BO::MessageOf(BO::Outcome::NOT_CERTAIN) == 61096 && BO::MessageOf(BO::Outcome::BUSY) == 61097,
        "its message");
  Check(std::string(BO::RunningOf("Y\n")) == "on" && std::string(BO::RunningOf("N\n")) == "off" && std::string(BO::RunningOf("")) == "unknown",
        "what the running kernel has");

  std::printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "PASSED");
  return g_failures ? 1 : 0;
}
