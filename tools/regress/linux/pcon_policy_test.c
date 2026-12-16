// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// pcon_policy_test.c: the policy of Dolby Vision through a DisplayPort to HDMI converter on i915
// (intel_dv_pcon_policy.h, as the patches of the recipe make it), on the host: which ports can carry
// it, the route to the HDMI sink that the detect found (a branch device, a converter that does not
// declare itself where the display takes Dolby Vision Standard, the LSPCON of the board), the lists,
// and the verdict that the connector gives user space. Built by run-linux.sh against the header (POLICY_H) with shims of linux/types.h and
// linux/string.h; prints one line per failed check and a summary; status 1 if one failed.
#include <stdio.h>
#include <string.h>

#include POLICY_H

static int checks, failed;

#define CHECK(cond)                                                    \
  do                                                                   \
  {                                                                    \
    ++checks;                                                          \
    if (!(cond))                                                       \
    {                                                                  \
      ++failed;                                                        \
      printf("FAILED line %d: %s\n", __LINE__, #cond);                 \
    }                                                                  \
  } while (0)

#define R_NONE INTEL_DV_PCON_ROUTE_NONE
#define R_BRANCH INTEL_DV_PCON_ROUTE_BRANCH
#define R_HIDDEN INTEL_DV_PCON_ROUTE_HIDDEN
#define R_LSPCON INTEL_DV_PCON_ROUTE_LSPCON

int main(void)
{
  static const u8 mc2800_oui[3] = {0x00, 0x60, 0xad};
  static const u8 mc2800_id[6] = {'M', 'C', '2', '8', '0', '0'};
  static const u8 zero_oui[3] = {0, 0, 0};

  // the ports: (display version, enable_dv_lab, dv_pcon, eDP, port A)
  CHECK(intel_dv_pcon_candidate(9, true, -1, false, false)); // UHD 6xx: a NUC8's USB-C, its LSPCON
  CHECK(intel_dv_pcon_candidate(10, true, -1, false, false)); // Gemini Lake
  CHECK(intel_dv_pcon_candidate(11, true, -1, false, false));
  CHECK(intel_dv_pcon_candidate(20, true, 1, false, false));
  CHECK(!intel_dv_pcon_candidate(9, true, -1, false, true)); // port A: no gamut metadata DIP before 11
  CHECK(!intel_dv_pcon_candidate(10, true, -1, false, true));
  CHECK(intel_dv_pcon_candidate(11, true, -1, false, true)); // from 11 on every port has one
  CHECK(!intel_dv_pcon_candidate(8, true, -1, false, false)); // no tunnel before 9 at all
  CHECK(!intel_dv_pcon_candidate(9, false, -1, false, false)); // enable_dv_lab off
  CHECK(!intel_dv_pcon_candidate(9, true, 0, false, false)); // dv_pcon=0
  CHECK(!intel_dv_pcon_candidate(12, true, 1, true, false)); // eDP

  // the route: (LSPCON in the VBT, it is up and says it sends HDR InfoFrames, branch device,
  // downstream port of the HDMI type, HDMI sink, i915 trains it to FRL)
  CHECK(intel_dv_pcon_route_of(false, false, true, true, true, true, false) == R_BRANCH);
  CHECK(intel_dv_pcon_route_of(false, false, true, false, true, true, false) == R_NONE); // a DP-to-VGA one
  CHECK(intel_dv_pcon_route_of(false, false, true, true, true, true, true) == R_NONE); // i915 trains it to FRL
  CHECK(intel_dv_pcon_route_of(false, false, false, false, true, true, false) == R_HIDDEN); // the cable
  // a DisplayPort display whose one EDID, with the HDMI block, serves its HDMI inputs too: no
  // converter for it without Dolby Vision Standard
  CHECK(intel_dv_pcon_route_of(false, false, false, false, true, false, false) == R_NONE);
  // the Dolby block is no condition of a converter that declares itself, nor of the LSPCON
  CHECK(intel_dv_pcon_route_of(false, false, true, true, true, false, false) == R_BRANCH);
  CHECK(intel_dv_pcon_route_of(true, true, true, true, true, false, false) == R_LSPCON);
  CHECK(intel_dv_pcon_route_of(false, false, false, false, false, true, false) == R_NONE); // a DP display
  CHECK(intel_dv_pcon_route_of(false, false, true, true, false, true, false) == R_NONE); // a DVI sink
  CHECK(intel_dv_pcon_route_of(true, true, true, true, true, true, false) == R_LSPCON);
  CHECK(intel_dv_pcon_route_of(true, true, false, false, true, true, false) == R_LSPCON);
  CHECK(intel_dv_pcon_route_of(true, false, true, true, true, true, false) == R_NONE); // no HDR from it
  CHECK(intel_dv_pcon_route_of(true, true, true, true, false, true, false) == R_NONE); // no HDMI sink

  // the lists: (route, the VBT says HDMI, the board listed, the converter listed)
  CHECK(intel_dv_pcon_listed(R_BRANCH, true, true, false));
  CHECK(!intel_dv_pcon_listed(R_BRANCH, false, true, false)); // the board's list: its HDMI port only
  CHECK(intel_dv_pcon_listed(R_BRANCH, false, false, true));
  CHECK(!intel_dv_pcon_listed(R_BRANCH, true, false, false));
  CHECK(!intel_dv_pcon_listed(R_HIDDEN, true, true, true)); // no list names it
  CHECK(!intel_dv_pcon_listed(R_NONE, true, true, true));
  CHECK(intel_dv_pcon_listed(R_LSPCON, false, false, true)); // by its identity and firmware
  CHECK(!intel_dv_pcon_listed(R_LSPCON, true, true, false)); // not by the board's list

  // the verdict: (dv_pcon, route, listed)
  CHECK(intel_dv_pcon_verdict(-1, R_NONE, true) == INTEL_DV_PCON_NONE);
  CHECK(intel_dv_pcon_verdict(1, R_NONE, false) == INTEL_DV_PCON_NONE);
  CHECK(intel_dv_pcon_verdict(0, R_BRANCH, true) == INTEL_DV_PCON_NONE);
  CHECK(intel_dv_pcon_verdict(0, R_LSPCON, false) == INTEL_DV_PCON_NONE);
  CHECK(intel_dv_pcon_verdict(-1, R_BRANCH, true) == INTEL_DV_PCON_LISTED);
  CHECK(intel_dv_pcon_verdict(-1, R_BRANCH, false) == INTEL_DV_PCON_UNLISTED);
  CHECK(intel_dv_pcon_verdict(1, R_BRANCH, false) == INTEL_DV_PCON_FORCED);
  CHECK(intel_dv_pcon_verdict(-1, R_HIDDEN, false) == INTEL_DV_PCON_UNLISTED);
  CHECK(intel_dv_pcon_verdict(1, R_HIDDEN, false) == INTEL_DV_PCON_FORCED);
  CHECK(intel_dv_pcon_verdict(-1, R_LSPCON, false) == INTEL_DV_PCON_UNLISTED);
  CHECK(intel_dv_pcon_verdict(-1, R_LSPCON, true) == INTEL_DV_PCON_LISTED);
  // ... as the driver asks them, from what the detect read
  CHECK(intel_dv_pcon_verdict(-1, R_HIDDEN, intel_dv_pcon_listed(R_HIDDEN, true, true, true)) ==
        INTEL_DV_PCON_UNLISTED);
  CHECK(intel_dv_pcon_verdict(-1, intel_dv_pcon_route_of(true, true, true, true, true, true, false),
                              intel_dv_pcon_listed(R_LSPCON, true, true, false)) ==
        INTEL_DV_PCON_UNLISTED); // the reporter's NUC8, through its LSPCON
  CHECK(intel_dv_pcon_verdict(-1, intel_dv_pcon_route_of(false, false, false, false, true, true, false),
                              false) == INTEL_DV_PCON_UNLISTED); // ... and through the cable
  CHECK(intel_dv_pcon_verdict(-1, intel_dv_pcon_route_of(true, false, true, true, true, true, false),
                              false) == INTEL_DV_PCON_NONE); // an LSPCON without HDR

  // what user space is offered of a verdict, and the signalling
  CHECK(!intel_dv_pcon_takes(INTEL_DV_PCON_NONE));
  CHECK(intel_dv_pcon_takes(INTEL_DV_PCON_UNLISTED));
  CHECK(intel_dv_pcon_takes(INTEL_DV_PCON_LISTED));
  CHECK(intel_dv_pcon_takes(INTEL_DV_PCON_FORCED));
  CHECK(intel_dv_pcon_signalling_ok(false, false));
  CHECK(!intel_dv_pcon_signalling_ok(true, false));
  CHECK(!intel_dv_pcon_signalling_ok(false, true));

  // the list of boards, and the list of converters (empty: no LSPCON or cable on it)
  CHECK(intel_dv_pcon_board_listed("Intel Corporation", "CM11EBV58W") != NULL);
  CHECK(intel_dv_pcon_board_listed("Intel Corp", "CM11EBV58W") == NULL);
  CHECK(intel_dv_pcon_board_listed("Intel Corporation", "NUC8BEB") == NULL);
  CHECK(intel_dv_pcon_board_listed(NULL, "CM11EBV58W") == NULL);
  CHECK(intel_dv_pcon_converter_listed(mc2800_oui, mc2800_id, 0x22, 1, 78) == NULL);
  CHECK(intel_dv_pcon_converter_listed(zero_oui, mc2800_id, 0x22, 1, 78) == NULL);

  // the words of the kernel log
  CHECK(strcmp(intel_dv_pcon_verdict_name(INTEL_DV_PCON_UNLISTED), "unlisted") == 0);
  CHECK(strcmp(intel_dv_pcon_verdict_name(INTEL_DV_PCON_FORCED), "forced") == 0);
  CHECK(strstr(intel_dv_pcon_where(R_LSPCON, true), "LSPCON") != NULL);
  CHECK(strstr(intel_dv_pcon_where(R_HIDDEN, false), "USB-C to HDMI cable") != NULL);
  CHECK(strstr(intel_dv_pcon_where(R_BRANCH, true), "on the board") != NULL);
  CHECK(strstr(intel_dv_pcon_where(R_BRANCH, false), "plugged into the port") != NULL);

  printf("pcon policy: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
