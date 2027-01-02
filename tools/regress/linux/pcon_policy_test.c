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
#define R_LS INTEL_DV_PCON_ROUTE_LSPCON_LS
#define F_OK INTEL_DV_LSPCON_LS_OK
#define F_MODE INTEL_DV_LSPCON_LS_MODE
#define F_HPD INTEL_DV_LSPCON_LS_HPD
#define F_DDC INTEL_DV_LSPCON_LS_DDC
#define F_DISPLAY INTEL_DV_LSPCON_LS_DISPLAY
#define F_EDID INTEL_DV_LSPCON_LS_EDID
#define F_GONE INTEL_DV_LSPCON_LS_GONE
#define F_PCON INTEL_DV_LSPCON_LS_PCON

int main(void)
{
  static const u8 mc2800_oui[3] = {0x00, 0x60, 0xad};
  static const u8 mc2800_id[6] = {'M', 'C', '2', '8', '0', '0'};
  static const u8 zero_oui[3] = {0, 0, 0};
  static const u8 parade_oui[3] = {0x00, 0x1c, 0xf8};
  static const u8 ps175_id[6] = {'P', 'S', '1', '7', '5', 0};
  static const u8 mc2900_id[6] = {'M', 'C', '2', '9', '0', '0'};
  int f, g;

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

  // the route: (LSPCON in the VBT, it is up and says it sends HDR InfoFrames, it is up and is an
  // MCDP2800, branch device, downstream port of the HDMI type, HDMI sink, the display takes Dolby
  // Vision)
  CHECK(intel_dv_pcon_route_of(false, false, false, true, true, true, true) == R_BRANCH);
  CHECK(intel_dv_pcon_route_of(false, false, false, true, false, true, true) == R_NONE); // a DP-to-VGA one
  CHECK(intel_dv_pcon_route_of(false, false, false, false, false, true, true) == R_HIDDEN); // the cable
  // a DisplayPort display whose one EDID, with the HDMI block, serves its HDMI inputs too: no
  // converter for it without Dolby Vision
  CHECK(intel_dv_pcon_route_of(false, false, false, false, false, true, false) == R_NONE);
  // the Dolby block is no condition of a converter that declares itself, nor of the LSPCON
  CHECK(intel_dv_pcon_route_of(false, false, false, true, true, true, false) == R_BRANCH);
  CHECK(intel_dv_pcon_route_of(true, true, false, true, true, true, false) == R_LSPCON);
  CHECK(intel_dv_pcon_route_of(false, false, false, false, false, false, true) == R_NONE); // a DP display
  CHECK(intel_dv_pcon_route_of(false, false, false, true, true, false, true) == R_NONE); // a DVI sink
  CHECK(intel_dv_pcon_route_of(true, true, false, true, true, true, true) == R_LSPCON);
  CHECK(intel_dv_pcon_route_of(true, true, false, false, false, true, true) == R_LSPCON);
  CHECK(intel_dv_pcon_route_of(true, false, false, true, true, true, true) == R_NONE); // no HDR from it
  CHECK(intel_dv_pcon_route_of(true, true, false, true, true, false, true) == R_NONE); // no HDMI sink

  // the lists: (route, the VBT says HDMI, the board listed, the converter listed, i915 trains it to FRL)
  CHECK(intel_dv_pcon_listed(R_BRANCH, true, true, false, false));
  CHECK(!intel_dv_pcon_listed(R_BRANCH, false, true, false, false)); // the board's list: its HDMI port only
  CHECK(intel_dv_pcon_listed(R_BRANCH, false, false, true, false));
  CHECK(!intel_dv_pcon_listed(R_BRANCH, true, false, false, false));
  CHECK(!intel_dv_pcon_listed(R_HIDDEN, true, true, true, false)); // no list names it
  CHECK(!intel_dv_pcon_listed(R_NONE, true, true, true, false));
  CHECK(intel_dv_pcon_listed(R_LSPCON, false, false, true, false)); // by its identity and firmware
  CHECK(!intel_dv_pcon_listed(R_LSPCON, true, true, false, false)); // not by the board's list
  // one that i915 trains to FRL: nobody has seen it switch to TMDS and back, whatever the lists say
  CHECK(!intel_dv_pcon_listed(R_BRANCH, true, true, true, true));
  CHECK(intel_dv_pcon_verdict(-1, R_BRANCH, intel_dv_pcon_listed(R_BRANCH, true, true, true, true)) ==
        INTEL_DV_PCON_UNLISTED);
  // who trains it: (display version, FRL of the converter, its link from the source, HDMI 2.1 display)
  CHECK(!intel_dv_pcon_trains_frl(9, 40, true, true)); // issue 57: a 9th generation Core i3
  CHECK(!intel_dv_pcon_trains_frl(11, 40, true, true));
  CHECK(intel_dv_pcon_trains_frl(12, 40, true, true));
  CHECK(intel_dv_pcon_trains_frl(20, 24, true, true));
  CHECK(!intel_dv_pcon_trains_frl(12, 0, true, true)); // an HDMI 2.0 converter
  CHECK(!intel_dv_pcon_trains_frl(12, 40, false, true)); // one that chooses its link by itself
  CHECK(!intel_dv_pcon_trains_frl(12, 40, true, false)); // an HDMI 2.0 display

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
  CHECK(intel_dv_pcon_verdict(-1, R_HIDDEN, intel_dv_pcon_listed(R_HIDDEN, true, true, true, false)) ==
        INTEL_DV_PCON_UNLISTED);
  CHECK(intel_dv_pcon_verdict(-1, intel_dv_pcon_route_of(true, true, false, true, true, true, true),
                              intel_dv_pcon_listed(R_LSPCON, true, true, false, false)) ==
        INTEL_DV_PCON_UNLISTED); // the reporter's NUC8, through its LSPCON
  CHECK(intel_dv_pcon_verdict(-1, intel_dv_pcon_route_of(false, false, false, false, false, true, true),
                              false) == INTEL_DV_PCON_UNLISTED); // ... and through the cable
  CHECK(intel_dv_pcon_verdict(-1, intel_dv_pcon_route_of(true, false, false, true, true, true, true),
                              false) == INTEL_DV_PCON_NONE); // an LSPCON without HDR

  // what user space is offered of a verdict, and the signalling
  CHECK(!intel_dv_pcon_takes(INTEL_DV_PCON_NONE));
  CHECK(intel_dv_pcon_takes(INTEL_DV_PCON_UNLISTED));
  CHECK(intel_dv_pcon_takes(INTEL_DV_PCON_LISTED));
  CHECK(intel_dv_pcon_takes(INTEL_DV_PCON_FORCED));
  // Standard goes through every route; Low-Latency through an adapter, a hub or a cable, and not
  // through an LSPCON, whose InfoFrames and modes are its own; the HDMI 1.4b signal through none
  {
    static const enum intel_dv_pcon_route routes[] = {R_BRANCH, R_HIDDEN, R_LSPCON, R_LS};
    unsigned int i;

    for (i = 0; i < sizeof(routes) / sizeof(routes[0]); i++)
    {
      CHECK(intel_dv_pcon_signalling_ok(routes[i], false, false));
      CHECK(!intel_dv_pcon_signalling_ok(routes[i], false, true));
      CHECK(!intel_dv_pcon_signalling_ok(routes[i], true, true));
    }
  }
  CHECK(intel_dv_pcon_signalling_ok(R_BRANCH, true, false));
  CHECK(intel_dv_pcon_signalling_ok(R_HIDDEN, true, false));
  CHECK(!intel_dv_pcon_signalling_ok(R_LSPCON, true, false));
  CHECK(!intel_dv_pcon_signalling_ok(R_LS, true, false));
  CHECK(!intel_dv_pcon_signalling_ok(R_NONE, true, false));

  // the list of boards (the list of converters is the one of every driver: pcon_common_test.c)
  CHECK(intel_dv_pcon_board_listed("Intel Corporation", "CM11EBV58W") != NULL);
  CHECK(intel_dv_pcon_board_listed("Intel Corp", "CM11EBV58W") == NULL);
  CHECK(intel_dv_pcon_board_listed("Intel Corporation", "NUC8BEB") == NULL);
  CHECK(intel_dv_pcon_board_listed(NULL, "CM11EBV58W") == NULL);

  // the level-shifter mode of an MCDP2800 (INTEL_DV_PCON_ROUTE_LSPCON_LS). The chip, by its DPCD:
  // the OUI of MegaChips and the id "MC2800", any revision
  CHECK(intel_dv_lspcon_is_mcdp2800(mc2800_oui, mc2800_id));
  CHECK(!intel_dv_lspcon_is_mcdp2800(parade_oui, ps175_id)); // a Parade PS175
  CHECK(!intel_dv_lspcon_is_mcdp2800(parade_oui, mc2800_id)); // the id without the OUI
  CHECK(!intel_dv_lspcon_is_mcdp2800(mc2800_oui, mc2900_id)); // another chip of MegaChips
  CHECK(!intel_dv_lspcon_is_mcdp2800(zero_oui, mc2800_id));
  CHECK(!intel_dv_lspcon_is_mcdp2800(NULL, mc2800_id));
  // its route is the level-shifter mode, whatever it says of HDR InfoFrames and never its PCON
  // mode; an HDMI sink only; not where the VBT names no LSPCON (a plugged converter of the chip)
  CHECK(intel_dv_pcon_route_of(true, true, true, true, true, true, true) == R_LS);
  CHECK(intel_dv_pcon_route_of(true, false, true, true, true, true, true) == R_LS);
  CHECK(intel_dv_pcon_route_of(true, true, true, false, false, true, false) == R_LS);
  CHECK(intel_dv_pcon_route_of(true, true, true, true, true, false, true) == R_NONE);
  CHECK(intel_dv_pcon_route_of(false, false, true, true, true, true, true) == R_BRANCH);
  // the lists and the verdict, as for the PCON route: unlisted, so only where user space asks
  CHECK(intel_dv_pcon_listed(R_LS, false, false, true, false));
  CHECK(!intel_dv_pcon_listed(R_LS, true, true, false, false));
  CHECK(intel_dv_pcon_verdict(-1, R_LS, false) == INTEL_DV_PCON_UNLISTED);
  CHECK(intel_dv_pcon_verdict(0, R_LS, false) == INTEL_DV_PCON_NONE);
  CHECK(intel_dv_pcon_verdict(1, R_LS, false) == INTEL_DV_PCON_FORCED);
  // ... the NUC7i7BN of the measurement (MCDP2800 hardware 2.2, firmware 1.77), as the driver asks
  CHECK(intel_dv_pcon_verdict(-1,
                              intel_dv_pcon_route_of(true, true,
                                                     intel_dv_lspcon_is_mcdp2800(mc2800_oui, mc2800_id),
                                                     true, true, true, true),
                              intel_dv_pcon_listed(R_LS, true, true, false, false)) ==
        INTEL_DV_PCON_UNLISTED);

  // the switch to the level-shifter mode, read back: (mode register, HPD, EDID read, the same EDID)
  CHECK(intel_dv_lspcon_ls_entered(true, true, true, true) == F_OK);
  CHECK(intel_dv_lspcon_ls_entered(false, true, true, true) == F_MODE);
  CHECK(intel_dv_lspcon_ls_entered(true, false, true, true) == F_HPD);
  CHECK(intel_dv_lspcon_ls_entered(true, true, false, true) == F_DDC);
  CHECK(intel_dv_lspcon_ls_entered(true, true, true, false) == F_DISPLAY);
  CHECK(intel_dv_lspcon_ls_entered(false, false, false, false) == F_MODE);
  // ... and back to the PCON mode: (mode register, native AUX)
  CHECK(intel_dv_lspcon_pcon_back(true, true) == F_OK);
  CHECK(intel_dv_lspcon_pcon_back(false, true) == F_PCON);
  CHECK(intel_dv_lspcon_pcon_back(true, false) == F_PCON);
  CHECK(intel_dv_lspcon_pcon_back(false, false) == F_PCON);
  // the end of the output goes back, unless the same commit sends the tunnel again
  CHECK(intel_dv_lspcon_back_to_pcon(false));
  CHECK(!intel_dv_lspcon_back_to_pcon(true));
  // no native AUX in the level-shifter mode: resume, IRQ_HPD, link checks keep away
  CHECK(intel_dv_lspcon_native_aux_ok(false));
  CHECK(!intel_dv_lspcon_native_aux_ok(true));

  // a detection in the level-shifter mode: (HPD, a drop within the hold, EDID read, the same EDID)
  CHECK(intel_dv_lspcon_ls_detect(true, false, true, true) == F_OK);
  CHECK(intel_dv_lspcon_ls_detect(false, true, false, false) == F_OK); // a TV's drop, held
  CHECK(intel_dv_lspcon_ls_detect(false, false, false, false) == F_GONE); // past the hold: TV off
  CHECK(intel_dv_lspcon_ls_detect(true, false, false, false) == F_EDID);
  CHECK(intel_dv_lspcon_ls_detect(true, false, true, false) == F_DISPLAY); // another display

  // a refusal about the chip, or about the display
  CHECK(intel_dv_lspcon_ls_chip(F_MODE));
  CHECK(intel_dv_lspcon_ls_chip(F_DDC));
  CHECK(intel_dv_lspcon_ls_chip(F_PCON));
  CHECK(!intel_dv_lspcon_ls_chip(F_OK));
  CHECK(!intel_dv_lspcon_ls_chip(F_HPD));
  CHECK(!intel_dv_lspcon_ls_chip(F_DISPLAY));
  CHECK(!intel_dv_lspcon_ls_chip(F_EDID));
  CHECK(!intel_dv_lspcon_ls_chip(F_GONE));
  // ... and how it ends: (refusal, a detection in PCON read an EDID, of another display)
  CHECK(intel_dv_lspcon_ls_unblock(F_GONE, true, false) == F_OK); // the TV is back
  CHECK(intel_dv_lspcon_ls_unblock(F_HPD, true, false) == F_OK);
  CHECK(intel_dv_lspcon_ls_unblock(F_DISPLAY, true, true) == F_OK);
  CHECK(intel_dv_lspcon_ls_unblock(F_GONE, false, false) == F_GONE); // nothing read
  CHECK(intel_dv_lspcon_ls_unblock(F_MODE, true, false) == F_MODE); // the chip, the same display
  CHECK(intel_dv_lspcon_ls_unblock(F_PCON, true, false) == F_PCON);
  CHECK(intel_dv_lspcon_ls_unblock(F_DDC, true, false) == F_DDC);
  CHECK(intel_dv_lspcon_ls_unblock(F_DDC, true, true) == F_OK); // another display
  CHECK(intel_dv_lspcon_ls_unblock(F_MODE, false, true) == F_MODE);
  CHECK(intel_dv_lspcon_ls_unblock(F_OK, false, false) == F_OK);

  // a request goes out through the level-shifter mode: (route, verdict, refusal, Standard signalling)
  CHECK(intel_dv_lspcon_ls_takes(R_LS, INTEL_DV_PCON_UNLISTED, F_OK, true));
  CHECK(intel_dv_lspcon_ls_takes(R_LS, INTEL_DV_PCON_FORCED, F_OK, true));
  CHECK(intel_dv_lspcon_ls_takes(R_LS, INTEL_DV_PCON_LISTED, F_OK, true));
  CHECK(!intel_dv_lspcon_ls_takes(R_LS, INTEL_DV_PCON_NONE, F_OK, true));
  CHECK(!intel_dv_lspcon_ls_takes(R_LS, INTEL_DV_PCON_UNLISTED, F_MODE, true));
  CHECK(!intel_dv_lspcon_ls_takes(R_LS, INTEL_DV_PCON_UNLISTED, F_GONE, true));
  CHECK(!intel_dv_lspcon_ls_takes(R_LS, INTEL_DV_PCON_UNLISTED, F_OK, false)); // Low-Latency, 1.4b
  CHECK(!intel_dv_lspcon_ls_takes(R_LSPCON, INTEL_DV_PCON_UNLISTED, F_OK, true)); // a PS175
  CHECK(!intel_dv_lspcon_ls_takes(R_BRANCH, INTEL_DV_PCON_LISTED, F_OK, true));
  CHECK(!intel_dv_lspcon_ls_takes(R_HIDDEN, INTEL_DV_PCON_FORCED, F_OK, true));

  // its TMDS clock (kHz): what the chip declares, at most 340 MHz; 165 MHz where it declares
  // nothing. 2160p30 (297 MHz) goes, 2160p60 (594 MHz) does not.
  CHECK(intel_dv_lspcon_ls_max_tmds(600000) == 340000);
  CHECK(intel_dv_lspcon_ls_max_tmds(340000) == 340000);
  CHECK(intel_dv_lspcon_ls_max_tmds(300000) == 300000);
  CHECK(intel_dv_lspcon_ls_max_tmds(165000) == 165000);
  CHECK(intel_dv_lspcon_ls_max_tmds(0) == 165000);
  CHECK(intel_dv_lspcon_ls_max_tmds(-22) == 165000);
  CHECK(intel_dv_lspcon_ls_max_tmds(600000) >= 297000 && intel_dv_lspcon_ls_max_tmds(600000) < 594000);

  // why, for DVBRIDGE_REFUSED and the kernel log: a sentence of its own for each refusal
  for (f = F_OK + 1; f < INTEL_DV_LSPCON_LS_COUNT; f++)
  {
    CHECK(strcmp(intel_dv_lspcon_ls_why(f), "unknown") != 0);
    for (g = F_OK; g < f; g++)
      CHECK(strcmp(intel_dv_lspcon_ls_why(f), intel_dv_lspcon_ls_why(g)) != 0);
  }
  CHECK(strstr(intel_dv_lspcon_ls_why(F_GONE), "hpd_hold_ms") != NULL);
  CHECK(strstr(intel_dv_pcon_where(R_LS, true), "level-shifter") != NULL);
  CHECK(strstr(intel_dv_pcon_where(R_LS, true), "MCDP2800") != NULL);

  // the words of the kernel log
  CHECK(strcmp(intel_dv_pcon_verdict_name(INTEL_DV_PCON_UNLISTED), "unlisted") == 0);
  CHECK(strcmp(intel_dv_pcon_verdict_name(INTEL_DV_PCON_FORCED), "forced") == 0);
  CHECK(strstr(intel_dv_pcon_where(R_LSPCON, true), "LSPCON") != NULL);
  CHECK(strstr(intel_dv_pcon_where(R_HIDDEN, false), "USB-C to HDMI cable") != NULL);
  CHECK(strstr(intel_dv_pcon_where(R_BRANCH, true), "on the board") != NULL);
  CHECK(strstr(intel_dv_pcon_where(R_BRANCH, false), "plugged into the port") != NULL);

  // why there is no route
  CHECK(intel_dv_pcon_skip_reason(0, 1, 1, 1, 1, 1) == INTEL_DV_SKIP_DISABLED);
  CHECK(intel_dv_pcon_skip_reason(1, 0, 1, 1, 1, 1) == INTEL_DV_SKIP_SINK);
  CHECK(intel_dv_pcon_skip_reason(1, 1, 1, 0, 1, 1) == INTEL_DV_SKIP_INACTIVE);
  CHECK(intel_dv_pcon_skip_reason(1, 1, 1, 1, 1, 1) == INTEL_DV_SKIP_AUX);
  CHECK(intel_dv_pcon_skip_reason(1, 1, 1, 1, 0, 1) == INTEL_DV_SKIP_HDR);
  CHECK(intel_dv_pcon_skip_reason(1, 1, 0, 0, 0, 0) == INTEL_DV_SKIP_PORT);
  CHECK(intel_dv_pcon_skip_reason(1, 1, 0, 0, 0, 1) == INTEL_DV_SKIP_NONE);

  printf("pcon policy: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
