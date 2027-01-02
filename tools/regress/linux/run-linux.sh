#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-linux.sh: the host tests of Hades' patches to Linux, on the source of the recipe at REGRESS_LE_REF (its archive
# checked against PKG_SHA256), with no kernel built:
#   dcnhdr10plus  HDR10+ on AMD (linux-9953): every function of a generation of DCN that sends the packets of a
#           stream, or stops them, over HDMI or DisplayPort, deals with the one of HDR10+ (dcn_packets.py). A
#           generation that Linux adds with functions of its own (DCN 6.0 in 7.3) takes HDR10+ and sends nothing until
#           the patch covers it too. Only the source files of dc/dio and dc/hpo are unpacked, with what the patches
#           of the recipe change there, in the order of scripts/unpack and with -F0. At least 19 functions are
#           looked at, as many as in 7.4-rc5. And the other way: without what the patch that adds hdr10plus to
#           dcn60_dio_stream_encoder.c (found by its content, not by its number) changes in that file, as it was
#           before 1.3, the two functions of DCN 6.0 must be found.
#   intelhdmi  Check HDMI audio setup and pin encoding on a simulated codec (linux-9894, 9895 and 9903).
#           Exercise the display driver's HPD, SCDC and
#           port timing on a system resume, a normal mode change and an input change (linux-9902), and how long
#           the port is off at a change of mode through an AV receiver, and at every other one (linux-9908), with 13
#           mutants of the two.
#   converterlayout  the sound of a port of Tiger Lake's display through a converter to HDMI (linux-9845, linux-9915): the steps of issues 56, 76 and 94
#   pconlink         the HDMI link of a converter that i915 trains to FRL, in TMDS for Dolby Vision and back (linux-9916): issue 57, on a model of the converter
#   eldrefresh       another list of a display's sound after a hotplug, given to the audio driver without a mode set on i915 (linux-9917): issue 84
#                 on a model of the display that stops for good when the layout changes while it sends, what is left
#                 as it was, the pin of a port that is stopped, the display turned off and on when it stopped all the
#                 same, and 42 variants that the test catches
#   hdmiclock  the pixel clock and the audio clock of HDMI on amdgpu (linux-9850 to 9852): the functions of the driver
#           that make them (hdmi_clock.py), with every patch of the recipe and without those three, on every mode of
#           CTA-861 and HDMI at its two rates, in each encoding and depth that TMDS carries: none further from the exact
#           clock than before, the whole rates to the unit, and DisplayPort as it was but for 90 MHz. And the other way:
#           each mutant of hdmi_clock.py, caught by a check. `hdmi_clock.py <source> table` writes the clock of each mode
#           before and now, and vblank_rate.py (not a stage) reads on a PC the rate that its output really has.
#   steammachine  the HDMI-CEC (linux-9990) and the light bar (linux-9992) of the Steam Machine: both drivers and the
#                 kernel's CEC notifier on made-up ports, DMI and controller (steam_machine.py, steam_machine_test.c), and
#                 18 variants of them that must be caught; and the options of the kernel that build them
#   displaycodec  the codec of the display that does not answer an Intel controller (linux-9843) and the link at the
#           shutdown of a virtual machine (linux-9844): the functions of the patched intel.c, compiled with a model of
#           the controller, its links and a codec that comes back after the power, the link, D3 or nothing
#           (hda_display_codec.py). Ten variants, each caught by a check.
#   pconpolicy  Dolby Vision through a DisplayPort to HDMI converter on i915 (intel_dv_pcon_policy.h: linux-9976,
#           9890, 9900, 9901): the header, which only the patches make, from every part of them for it in the order of
#           scripts/unpack and with -F0, built on the host with a test (pcon_policy_test.c) of the ports that can
#           carry the tunnel (display version 9 on, port A from 11), the route to the HDMI sink (a branch device of
#           the HDMI type, a converter that does not declare itself, the LSPCON of the board that says it sends HDR
#           InfoFrames), the lists and the verdict. And the other way: each mutant of pcon_policy.py (a rule taken
#           out or turned around) built in place of the header, and the test must fail on every one.
#   pconcommon  what every driver says in the same way of Dolby Vision through a DisplayPort to HDMI converter
#           (drm_dvbridge_pcon.h: linux-9830 and after), made as pconpolicy makes its header and built with a test
#           (pcon_common_test.c) of the route to the HDMI sink, the verdict, the list of converters, the 47 bytes of
#           DVBRIDGE_DV_CONVERTER_ID and the capabilities of the DPCD that they carry (linux-9887: what is kept of the
#           downstream ports for what the receiver capabilities declare), the refusals through a converter and the
#           InfoFrame SDP. And the other way: each mutant of MUTANTS_COMMON in pcon_policy.py, caught by a check.
#   pconid  what i915 and amdgpu do by themselves with a converter: the capabilities of the DPCD in its identity
#           (linux-9887), Low-Latency through it (linux-9912) and the list of converters, each with its own graphics
#           (linux-9913): the five files of the drivers that do it, unpacked from the archive of the recipe with what every patch of the recipe
#           changes in them (in the order of scripts/unpack, with -F0), and the rules of pcon_id_src.py on them: where
#           each driver gives the bytes that its detect read before the identity is packed, and where amdgpu keeps them,
#           cleared first; the connectors that have Low-Latency, its two InfoFrames, and the VSC SDP and MSA of amdgpu. And the other way: each mutant of pcon_id_src.py made in them, caught by a rule.
#   lspconls  Dolby Vision through the level-shifter mode of the LSPCON of the board, an MCDP2800, on i915 (linux-9834,
#           9835): the five files of i915 that it changes, unpacked from the archive of the recipe with what every
#           patch of the recipe changes in them (in the order of scripts/unpack, with -F0), and the rules of
#           lspcon_ls_src.py on them: where the driver switches the chip and reads each switch back, what it does when
#           a switch or a detection finds something wrong, and what keeps away from the chip's native AUX while it is
#           in that mode. And the other way: each mutant of lspcon_ls_src.py made in them, caught by a rule.
#   dphdr   HDR over DisplayPort SST on i915 and amdgpu (linux-9881 to 9886): the files of the drivers that run the HDR10
#           depth guard over DisplayPort, make YCbCr there and take the rule of HDR in YCbCr 4:2:0, unpacked from the
#           archive of the recipe with what every patch of the recipe changes in them (in the order of scripts/unpack,
#           with -F0), and the rules of dp_hdr_src.py on them: where the guard runs on the configuration as computed,
#           what it refuses (fewer than 10 bits per component with HDR10 metadata, nothing else), what it answers in
#           DVBRIDGE_LINK_FORMAT, and on which connectors it is attached, once; the colorimetry and the matrix of
#           BT.2020 YCbCr over DisplayPort on i915; and where 4:2:0 is tried for an HDMI sink behind a converter, what
#           it looks at, when it is kept, and that only "converter" lets it through there while every other link keeps
#           "deep". And the other way: each mutant of dp_hdr_src.py made in them, caught by a rule.
#   dphdr10plus  HDR10+ over DisplayPort on i915 (linux-9867): the functions that compute, write and read back the
#           InfoFrame SDPs of a DisplayPort port, cut out of the sources of the recipe (unpacked and patched as for
#           dphdr) and run over registers that are an array (dp_hdr10plus.py, dp_hdr10plus_test.c), on eight display
#           versions. Without HDR10+: every read and write of a register, for each configuration and from each to each
#           other, is the one of the same source without the patch that sends it (found by its content). With it: the
#           bytes of each slot, that the HDR packet stays in the slot that DisplayPort sends, that the vendor slot is
#           never written, what stops for the metadata of the next scene
#           (their packet alone), the way back to HDR10 and to the tunnel, the read back that the driver's check of the
#           state compares, and what is refused. And the other way: each mutant of dp_hdr10plus.py caught by a check.
#   hdmihdrslot  the slot of the HDR metadata over HDMI on i915 and xe (hdmi_hdr_slot, linux-9907, 9919): the functions that
#           choose it, compute, write, change and read back the InfoFrames of an HDMI port, cut out of the sources of the
#           recipe (unpacked and patched as for dphdr) and run over registers that are an array (hdmi_hdr_slot.py,
#           hdmi_hdr_slot_test.c), on eight display versions, five displays and five modes. With the choice as it comes:
#           every read and write of a register, for each configuration and for its changes, is the one of the same source
#           without those patches (found by their content). With them: the metadata in the slot that was asked for and in no
#           other (or in three of them at once, and in two at every moment of a change), the vendor one only where HDR10+,
#           3D, its end and the HDMI VIC do not need it, the mode said once, the slot kept for as long as the mode and HDR
#           are, the start and the end of HDR, the read back, and what the file hades_output tells of it (issue #98's owner
#           reads it in the diagnostics). And the other way: each mutant of hdmi_hdr_slot.py caught by a check.
#   dvunread  Dolby Vision tried on a display whose Dolby block is of a version above 2, on i915 and amdgpu (linux-9869),
#           and its Standard form on one whose block says Low-Latency only (linux-9909):
#           the EDID rule of drm_dvbridge.h on 200000 EDIDs made of known data blocks (dv_unread_test.c), with the same
#           answers as the recipe without those patches (found by their content) for everything that is no trial, and
#           which display is tried; and the rules of dv_unread.py on the sources of the two drivers: the property is off
#           and only where the tunnel goes, what it is refused with, who drops it, and that nothing but the rule of the
#           display reads it. And the other way: each mutant of dv_unread.py caught by a check.
#   dcetunnel  Dolby Vision on AMD DCE 11.2 and 12 (the byte tunnel of linux-9969, 9970, 9888, 9889, 9280 and 9281, and
#           where linux-9905 offers it by itself): the display core of the source, with what every patch of the recipe
#           changes in drivers/gpu/drm/amd and include/linux/hdmi.h (in the order of scripts/unpack and with -F0), built
#           on the host over a fake register file (dce/t_main.c, dce/build.sh): without the tunnel, the same register writes, in the same order and from
#           the same functions, as the same source without linux-9281 (found by its content); with it, the registers of
#           the tunnel through each input path of amdgpu.dvbridge_dce_input, the way out, the InfoFrames, the read back,
#           the CRC and the checks of amdgpu_dm; the way in and out on a pipe that DC keeps from the mode before (the
#           dynamic expansion of the formatter, linux-9906), and what a bad read back refuses, and until when
#           (linux-9907). And the other way: each mutation of dce/mutate.py, on a copy of the
#           source, caught by the ordinary scenarios or by the checks of the tunnel.
#   sealrules  the seal of the disk of the system (hades_seal_rules.h, made by linux-9820 and read by 9820 to 9829 and
#           9836 to 9839, and 9930 to 9933): the header, which only the patches make, from every part of them for it in the order of
#           scripts/unpack and with -F0, built on the host with a test (seal_rules_test.c) of what may still reach a sealed
#           disk or a disk of the PC (SCSI, ATA, NVMe and MMC commands, usbfs, control transfers and drivers of its USB
#           device), the EFI variables that may be written and the entries that BootNext may name, the changes on the boot
#           partition, the path of the key's slot,
#           the lockdown that the seal needs, the disks of the PC, the openings and bios of a block device, the partition
#           that the firmware started from and the partitions of the system, where firmware may come from, and what would
#           give a device that is not sealed new firmware (NVMe, SCSI, ATA);
#           what is let through is checked as well as what is kept out. And the other way: one mutant for each check
#           marked "seal-check:" in the header (seal_rules.py), built in place of it, and the test must fail on every one.
#   cscmatrix  the RGB to limited range YCbCr matrices of i915 (linux-9940, 9853) and of amdgpu (linux-9854): the
#           tables in the patched sources, decoded as each display engine holds them and set against the exact matrices of
#           BT.709, BT.2020 and BT.601 over the RGB cube (csc_matrix.py): a grey neutral at every level, black, white and
#           grey on their codes (on amdgpu at 8, 10 and 12 bits, with any dither), the worst colour within a bound; and
#           what the table of amdgpu rests on: nothing sets the denormalisation, and the framebuffer comes in with zero
#           expansion. And the other way: each mutant of csc_matrix.py, the tables as they were among them, caught by a rule.
#   outputline  hades_output, the line of debugfs that says what a CRTC of i915, xe or amdgpu sends now (linux-9855 to
#           9857): the functions of both drivers that make it, run on outputs whose packets are written here byte by byte
#           (output_line.py, output_line_test.c): SDR, HDR10, HLG, HDR10+, the Dolby Vision tunnels, over HDMI, DVI,
#           DisplayPort and a converter; packets that are off or of another display; every lock given back; and 26
#           variants that the test catches
#   vendorend  the end of Dolby Vision and of 3D said to the display on amdgpu (linux-9910 of default/): what fills the
#           vendor packet of a stream, cut out of the driver (amd_vendor_end.py, amd_vendor_end_test.c), through the commits
#           and the flips that go from one signal to another, with a display that takes no silence for an end: the Dolby
#           InfoFrame without its signal bit or the HDMI one without a format, until an HDMI VIC, ALLM or another signal
#           needs the slot, never to a display that was in neither; and 16 variants that the test catches
#   joinroc  the channel that MediaTek's MT7921, MT7922 and MT7925 keep for a join (linux-9911 of default/): the functions of
#           both drivers (join_roc.py, join_roc_test.c) over a firmware of the test, in the order in which mac80211 calls
#           them: without a password the station is authorized before the join is complete, with one after its handshake; a
#           join refused, asked for twice, over its time, or with the channel in the hands of another; and 8 variants that
#           the test catches in both
#   raidrules  the disks of a SATA controller of AMD in RAID mode (hades_raid_rules.h, made by linux-9875 and 9876): the
#           header, which only the patches make, built on the host with a test (raid_rules_test.c) that gives it disks: which
#           are certainly a disk on their own (a GPT whole twice, the second copy in the last sector of the disk, nothing of
#           it outside) and which are left alone: a copy that is missing, of another size, that is not the same or not
#           whole, an MBR, an empty disk, one that cannot be read, the two halves of a mirror, and the disks of RAID 0
#           volumes of 2 to 4 disks with blocks of 64, 128 and 256 KiB and NTFS inside; and the commands that a disk of
#           such a controller still takes, none of which writes. And the other way: one mutant for each check marked
#           "raid-check:" in the header, and the test must fail on every one.
# usage: run-linux.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Needs REGRESS_SOURCES (linux/linux-default-<version>.tar.gz) for dcnhdr10plus, intelhdmi, displaycodec, steammachine, converterlayout, pconlink, eldrefresh, hdmiclock, pconid, lspconls, dphdr, dphdr10plus, hdmihdrslot, dvunread, cscmatrix, outputline, vendorend and dcetunnel; pconpolicy,
# pconcommon, sealrules and raidrules need only the recipe and a C compiler. Writes only under $REGRESS_WORK/linux.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init linux
subset=
if [ "${REGRESS_LINUX_SUBSET:-0}" = 1 ] && [ "${1:-}" = all ]; then
  subset=$(mktemp -d "$RG_W/tmp/kernel.XXXXXXXX") || rg_fail "kernel work directory"
fi

# The list command must succeed in full. Do not trust a partially written
# list or let a repeated name stand in for a missing test.
mutation_list() {
  local values
  values=$("$@") && [ -n "$values" ] || return 1
  printf '%s\n' "$values" | awk '{
    for (i = 1; i <= NF; i++) {
      if ($i !~ /^[a-zA-Z0-9_.-]+$/ || seen[$i]++) exit 1
      print $i
      n++
    }
  } END { if (!n) exit 1 }'
}
L60=dio/dcn60/dcn60_dio_stream_encoder.c

# packets <source> [<file>]: the patches of the recipe on a source (but their part for <file>), then the functions
packets() {
  RG_TREE=$RG_W/le $RG_PY "$HERE/dcn_packets.py" patch "$@" && $RG_PY "$HERE/dcn_packets.py" sweep "$1"
}

# kernel_archive <LibreELEC tree>: the archive of the kernel of Generic in REGRESS_SOURCES, checked against its
# PKG_SHA256; or, with status 1, why not
kernel_archive() {
  local ver sha name tb
  read -r ver sha name < <($RG_PY "$HERE/dcn_packets.py" recipe "$1/packages/linux/package.mk")
  [ -n "$ver" ] && [ ${#sha} = 64 ] && [ -n "$name" ] || { echo "no version or hash of linux at $REGRESS_LE_REF"; return 1; }
  tb=$(rg_source linux "$name") || { echo "no $name in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { echo "sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
  if [ -z "$subset" ]; then echo "$tb"; return; fi
  # One decompression per source hash. Each test extracts its original
  # selection from the private archive and patches its own copy.
  local archive=$subset/$sha.tar
  if [ ! -e "$archive" ]; then
    mkdir "$subset/source" &&
      tar -xf "$tb" --strip-components=1 -C "$subset/source" --wildcards \
          '*/drivers/gpu/drm/amd/display/*' '*/drivers/gpu/drm/amd/include/*' '*/include/linux/hdmi.h' \
          '*/sound/hda/codecs/hdmi/'{hdmi.c,intelhdmi.c,eld.c,hdmi_local.h} '*/sound/hda/controllers/intel.c' \
          '*/drivers/gpu/drm/i915/display/intel_'{atomic,audio,ddi,dp,hdmi,lspcon,color,display_driver,display_debugfs}.c \
          '*/drivers/gpu/drm/amd/amdgpu/amdgpu_display.c' \
          '*/drivers/gpu/drm/i915/display/intel_display_types.h' '*/drivers/gpu/drm/drm_edid.c' \
          '*/drivers/gpu/drm/i915/display/intel_display_regs.h' '*/drivers/video/hdmi.c' &&
      tar -cf "$subset/part" -C "$subset" source &&
      tar -df "$subset/part" -C "$subset" &&
      mv "$subset/part" "$archive" &&
      sha256sum "$archive" > "$archive.sha256" || { echo "kernel subset failed"; return 1; }
    rg_rm "$subset/source"
  fi
  sha256sum -c --status "$archive.sha256" || { echo "kernel subset differs"; return 1; }
  echo "$archive"
}

stage_displaycodec() {
  local T=$RG_W/le-displaycodec S=$RG_W/displaycodec L=$RG_W/logs/displaycodec.log tb
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item displaycodec FAILED "no kernel recipe"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item displaycodec FAILED "$tb"; return 1; }
  rg_fresh "$S"
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/sound/hda/controllers/intel.c' ||
    { rg_item displaycodec FAILED "unpack $tb"; return 1; }
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/hda_display_codec.py" "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_last "$L")" = 'PASS: display codec of an Intel controller' ] &&
     [ "$(rg_san "$L")" = 0 ] && ! grep -aq '^FAIL' "$L" && [ "$(grep -ac ': caught by [1-9]' "$L")" = 10 ]; then
    rg_item displaycodec PASSED "the display codec that does not answer, and the link at the shutdown of a virtual machine"
  else
    rg_item displaycodec FAILED "exit $(rg_exit "$L"), $(rg_last "$L")"
  fi
}

stage_steammachine() {
  local T=$RG_W/le-steammachine S=$RG_W/steammachine L=$RG_W/logs/steammachine.log tb
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux projects/Generic/linux ||
    { rg_item steammachine FAILED "no kernel recipe"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item steammachine FAILED "$tb"; return 1; }
  rg_fresh "$S"
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/media/cec/platform/cros-ec/cros-ec-cec.c' \
    '*/drivers/media/cec/core/cec-notifier.c' || { rg_item steammachine FAILED "unpack $tb"; return 1; }
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/steam_machine.py" "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_last "$L")" = 'PASS: HDMI-CEC and light bar of the Steam Machine' ] &&
     [ "$(rg_san "$L")" = 0 ] && ! grep -aq '^FAIL' "$L" && [ "$(grep -ac ': caught by [1-9]' "$L")" = 18 ]; then
    rg_item steammachine PASSED "$(grep -a '^the drivers: ' "$L" | cut -d' ' -f3) checks of the CEC and the light bar, 18 variants caught"
  else
    rg_item steammachine FAILED "exit $(rg_exit "$L"), $(rg_last "$L")"
  fi
}

stage_pconlink() {
  local T=$RG_W/le-pconlink S=$RG_W/pconlink L=$RG_W/logs/pconlink.log tb
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item pconlink FAILED "no kernel recipe"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item pconlink FAILED "$tb"; return 1; }
  rg_fresh "$S"
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_'{dp,ddi}.c \
    '*/drivers/gpu/drm/i915/display/intel_display_types.h' '*/drivers/gpu/drm/display/drm_dp_helper.c' \
    '*/include/drm/display/drm_dp.h' || { rg_item pconlink FAILED "unpack $tb"; return 1; }
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/pcon_link.py" "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] &&
     [ "$(rg_last "$L")" = "PASS: the HDMI link of a converter around Dolby Vision on i915, 11 variants caught" ]; then
    rg_item pconlink PASSED "$(grep -a -m1 '^Patched kernel:' "$L" | cut -d' ' -f4) checks of the HDMI link of a converter around Dolby Vision on i915, 11 variants caught"
  else
    rg_item pconlink FAILED "exit $(rg_exit "$L"), $(rg_last "$L")"
  fi
}

stage_eldrefresh() {
  local T=$RG_W/le-eldrefresh S=$RG_W/eldrefresh L=$RG_W/logs/eldrefresh.log tb
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item eldrefresh FAILED "no kernel recipe"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item eldrefresh FAILED "$tb"; return 1; }
  rg_fresh "$S"
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_'{ddi,display}.c ||
    { rg_item eldrefresh FAILED "unpack $tb"; return 1; }
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/eld_refresh.py" "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] &&
     [ "$(rg_last "$L")" = "PASS: another list of a display's sound without a mode set on i915, 9 variants caught" ]; then
    rg_item eldrefresh PASSED "$(grep -a -m1 '^Patched kernel:' "$L" | cut -d' ' -f4) checks of another list of a display's sound without a mode set on i915, 9 variants caught"
  else
    rg_item eldrefresh FAILED "exit $(rg_exit "$L"), $(rg_last "$L")"
  fi
}

stage_converterlayout() {
  local T=$RG_W/le-converterlayout S=$RG_W/converterlayout L=$RG_W/logs/converterlayout.log tb
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item converterlayout FAILED "no kernel recipe"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item converterlayout FAILED "$tb"; return 1; }
  rg_fresh "$S"
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/sound/hda/codecs/hdmi/'{hdmi,intelhdmi}.c \
    '*/drivers/gpu/drm/i915/display/intel_'{audio,ddi}.c ||
    { rg_item converterlayout FAILED "unpack $tb"; return 1; }
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/converter_layout.py" "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] &&
     [ "$(rg_last "$L")" = "PASS: the sound of a port of Tiger Lake's display through a converter, 60 variants caught" ]; then
    rg_item converterlayout PASSED "the sound of a port of Tiger Lake's display through a converter to HDMI"
  else
    rg_item converterlayout FAILED "exit $(rg_exit "$L"), $(rg_last "$L")"
  fi
}

stage_intelhdmi() {
  local T=$RG_W/le S=$RG_W/hdmi L=$RG_W/logs/intelhdmi.log tb
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item intelhdmi FAILED "no kernel recipe"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item intelhdmi FAILED "$tb"; return 1; }
  rg_fresh "$S"
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/sound/hda/codecs/hdmi/'{hdmi.c,intelhdmi.c,eld.c,hdmi_local.h} \
    '*/drivers/gpu/drm/i915/display/intel_'{ddi,hdmi,display_driver}.c \
    '*/drivers/gpu/drm/i915/display/intel_display_types.h' ||
    { rg_item intelhdmi FAILED "unpack $tb"; return 1; }
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/intel_audio.py" "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_last "$L")" = 'PASS: Intel HDMI audio' ] &&
     [ "$(grep -c '^== exit ' "$L")" = 1 ] && [ "$(rg_san "$L")" = 0 ] &&
     ! grep -aq '^FAIL' "$L" && awk -F ' Checks ' '
       NF == 2 {
         split($2, words, " ")
         if ($1 in seen || words[1] !~ /^[0-9]+$/ || words[1] + 0 < 17595) exit 1
         if (!checks) checks = words[1]
         if (words[1] != checks) exit 1
         if ($1 == "Current driver" ? $2 != checks : $2 !~ /^[0-9]+ caught .+/) exit 1
         seen[$1] = 1
         n++
       }
       END {
         if (n != 25 || !seen["Current driver"] || !seen["Before the fixes"] ||
             !seen["Before checking pin encoding"]) exit 1
       }' "$L"; then
    rg_item intelhdmi PASSED "Intel HDMI audio, hotplug and stream setup"
  else
    rg_item intelhdmi FAILED "exit $(rg_exit "$L"), $(rg_last "$L")"
  fi
  L=$RG_W/logs/intelresume.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/hdmi_resume.py" "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_last "$L")" = 'PASS: Intel HDMI resume' ] &&
     grep -qx '432 combinations: pulse length, both TMDS bits, policy and resume' "$L" &&
     grep -qx 'PASS: retries, caps, independent links and cleanup' "$L" &&
     grep -qx 'PASS: the off time at a change of mode' "$L" &&
     grep -qx 'PASS: automatic, after system resume and after a change of mode' "$L" &&
     grep -qx '13 mutants of a link set up again and of a change of mode caught' "$L" &&
     grep -qx 'PASS: HDMI static metadata on fastset and audio enable' "$L" &&
     grep -qx '5 changes to static metadata handling caught' "$L" &&
     [ "$(grep -c '^policy [0-3]: reads [12], repairs 1, additional time off [0-9]* ms$' "$L")" = 4 ] &&
     ! grep -aq '^FAIL' "$L"; then
    rg_item intelresume PASSED "Intel HDMI hotplug and repair after system resume"
  else
    rg_item intelresume FAILED "exit $(rg_exit "$L"), $(rg_last "$L")"
  fi
  rg_rm "$T" "$S"
}

stage_hdmiclock() {
  local T=$RG_W/le S=$RG_W/clock L=$RG_W/logs/hdmiclock.log tb n
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item hdmiclock FAILED "no kernel recipe"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item hdmiclock FAILED "$tb"; return 1; }
  rg_fresh "$S"
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/amd/display/dc/dce/dce_'{clock_source,audio}.[ch] \
    '*/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm_connector.c' '*/drivers/gpu/drm/drm_edid.c' ||
    { rg_item hdmiclock FAILED "unpack $tb"; return 1; }
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/hdmi_clock.py" "$S"
  n=$(grep -ac '^caught ' "$L")
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_last "$L")" = 'PASS: clocks of HDMI on amdgpu' ] && [ "$(rg_san "$L")" = 0 ] &&
     ! grep -aq '^FAIL' "$L" && [ "$n" -ge 11 ]; then
    rg_item hdmiclock PASSED "$(grep -a -m1 '^without ' "$L"); $n mutants caught"
  else
    rg_item hdmiclock FAILED "exit $(rg_exit "$L"), $(grep -a -m1 '^FAIL' "$L" || rg_last "$L")"
  fi
  rg_rm "$T" "$S"
}

stage_dcnhdr10plus() {
  local T=$RG_W/le S=$RG_W/src M=$RG_W/mutant tb L n
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item dcnhdr10plus FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item dcnhdr10plus FAILED "$tb"; return 1; }
  rg_fresh "$S" "$M"
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/amd/display/dc/dio/*' \
    '*/drivers/gpu/drm/amd/display/dc/hpo/*' || { rg_item dcnhdr10plus FAILED "unpack $tb"; return 1; }
  cp -a "$S/." "$M"
  L=$RG_W/logs/dcnhdr10plus.log
  rg_log "$L" packets "$S"
  n=$(sed -n 's/^\([0-9]*\) functions of DCN.*/\1/p' "$L")
  if [ "$(rg_exit "$L")" = 0 ] && [ "${n:-0}" -ge 19 ]; then
    rg_item dcnhdr10plus PASSED "$(grep -a -m1 'functions of DCN' "$L"); $(grep -a -m1 '^patches' "$L")"
  else
    rg_item dcnhdr10plus FAILED "exit $(rg_exit "$L"); $(grep -a 'functions of DCN' "$L"); $(grep -a '^WITHOUT' "$L" | tr '\n' ';') $(rg_last "$L")"
  fi
  # Keep the patched encoders. Compare their slots with the capability of the
  # connector built from the very same recipe, including its negative cases.
  L=$RG_W/logs/amdhdmislots.log
  if tar -xf "$tb" --strip-components=1 -C "$S" --wildcards \
      '*/drivers/gpu/drm/amd/display/amdgpu_dm/'{amdgpu_dm.c,amdgpu_dm.h,amdgpu_dm_connector.c} \
      '*/drivers/gpu/drm/amd/display/include/'{dal_types.h,signal_types.h}; then
    rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/amd_slots.py" "$S"
    if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_last "$L")" = 'PASS: AMD HDMI slots and admission' ]; then
      rg_item amdhdmislots PASSED "AMD HDMI slots and admission"
    else
      rg_item amdhdmislots FAILED "exit $(rg_exit "$L"), $(rg_last "$L")"
    fi
  else
    rg_item amdhdmislots FAILED "unpack display manager"
  fi
  # the other way: DCN 6.0 as it was before the patch covered it
  L=$RG_W/logs/dcnhdr10plus-mutant.log
  rg_log "$L" packets "$M" "$L60"
  if [ "$(rg_exit "$L")" = 1 ] && grep -a -q '^left out: 1 part ' "$L" && [ "$(grep -a -c '^WITHOUT' "$L")" = 2 ] &&
     [ "$(grep -a -c "^WITHOUT $L60: " "$L")" = 2 ]; then
    rg_item dcnhdr10plus.mutant PASSED "without its part for DCN 6.0, both functions are found: $(grep -a '^WITHOUT' "$L" | cut -d' ' -f3 | tr '\n' ' ')"
  else
    rg_item dcnhdr10plus.mutant FAILED "exit $(rg_exit "$L"); $(grep -a '^left out' "$L"); $(grep -a '^WITHOUT' "$L" | tr '\n' ';') $(rg_last "$L")"
  fi
  rg_rm "$T" "$S" "$M"
}

# pcon_run <header> <exe> [<test>]: the test of the policy (or <test>) built against a header (shims of linux/types.h and
# linux/string.h, next to <exe>), and run
pcon_run() {
  local inc=${2%/*}/inc
  mkdir -p "$inc/linux" || return 1
  printf '#include <stdbool.h>\n#include <stddef.h>\n#include <stdint.h>\ntypedef uint8_t u8;\ntypedef uint16_t u16;\ntypedef uint32_t u32;\ntypedef uint64_t u64;\n' > "$inc/linux/types.h"
  printf '#include <string.h>\n' > "$inc/linux/string.h"
  gcc -std=gnu11 -O1 -Wall -Wextra -Werror -I"$inc" "-DPOLICY_H=\"$1\"" -o "$2" "$HERE/${3:-pcon_policy_test.c}" && "$2"
}

# Each short probe has its own directory, including the generated headers.
# A status file is required even for an expected failure. Only the parent
# counts results, in the same order as in a serial run.
control_batch() {
  local kind=$1 dir=$2 name limit=1
  shift 2
  if [ "${REGRESS_LINUX_PARALLEL:-0}" = 1 ]; then
    [[ $RG_JOBS =~ ^[1-9][0-9]{0,2}$ ]] || return 1
    limit=$RG_JOBS
  fi
  [ "$#" -gt 0 ] && mkdir "$dir" || return 1
  for name in "$@"; do
    [[ $name =~ ^[a-zA-Z0-9_-][a-zA-Z0-9_.-]*$ ]] && mkdir "$dir/$name" || return 1
    while [ "$(jobs -r | wc -l)" -ge "$limit" ]; do wait -n; done
    (
      case $kind in
        pconpolicy) pcon_run "$D/mutants/$name.h" "$dir/$name/t" ;;
        pconcommon) pcon_run "$D/mutants/$name.h" "$dir/$name/t" pcon_common_test.c ;;
        sealrules) seal_run "$D/mutants/$name.h" "$dir/$name/t" ;;
        raidrules) seal_run "$D/mutants/$name.h" "$dir/$name/t" raid_rules_test.c ;;
        *) $RG_PY "$HERE/$kind.py" check "$S" "$name" ;;
      esac > "$dir/$name/log" 2>&1
      echo "$?" > "$dir/$name/exit"
    ) &
  done
  wait
}
control_failed() {
  local dir=$1 label=$2 number
  [ "$(cat "$dir/exit")" = 1 ] && [ "$(rg_san "$dir/log")" = 0 ] || return 1
  number=$(grep -ac '^FAILED ' "$dir/log")
  [ "$number" -gt 0 ] &&
    tail -n 1 "$dir/log" | grep -qE "^$label: [1-9][0-9]* (checks|rules), $number failed$"
}
stage_pconpolicy() {
  local T=$RG_W/le D=$RG_W/pcon L m n made total=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item pconpolicy FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$D" "$D/mutants"
  L=$RG_W/logs/pconpolicy.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/pcon_policy.py" header "$D/intel_dv_pcon_policy.h"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/pconpolicy-test.log && rg_log "$L" pcon_run "$D/intel_dv_pcon_policy.h" "$D/test"
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^pcon policy: [1-9][0-9]* checks, 0 failed$' "$L"; then
    rg_item pconpolicy PASSED "$(grep -a -m1 '^header:' "$RG_W/logs/pconpolicy.log"); $(grep -a -m1 '^pcon policy:' "$L")"
  else
    rg_item pconpolicy FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED|no patch)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant of the header made, and caught by a check of the test (not by its build)
  L=$RG_W/logs/pconpolicy-mutants.log
  rg_log "$L" $RG_PY "$HERE/pcon_policy.py" mutants "$D/intel_dv_pcon_policy.h" "$D/mutants"
  made=$(grep -a -c '^mutant ' "$L")
  local -a names=()
  for m in "$D"/mutants/*.h; do
    [ -e "$m" ] && names+=("$(basename "$m" .h)")
  done
  control_batch pconpolicy "$D/tests" "${names[@]}" || rg_fail "pconpolicy queue"
  for n in "${names[@]}"; do
    total=$((total + 1))
    if control_failed "$D/tests/$n" "pcon policy" && grep -aq '^FAILED line' "$D/tests/$n/log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED line' "$D/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n: $(tail -n 1 "$D/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$(rg_exit "$L")" = 0 ] && [ "$made" -ge 10 ] && [ "$total" = "$made" ] && [ "$caught" = "$total" ]; then
    rg_item pconpolicy.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item pconpolicy.mutants FAILED "exit $(rg_exit "$L"); made $made, built $total, caught $caught; not caught:${missed:- none}; $(grep -a '^MUTANT' "$L" | tr '\n' ';')"
  fi
  rg_rm "$T" "$D"
}

stage_pconcommon() {
  local T=$RG_W/le-common D=$RG_W/pcon-common L m n made total=0 caught=0 missed=
  local H=$D/drm_dvbridge_pcon.h C=pcon_common_test.c
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item pconcommon FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$D" "$D/mutants"
  L=$RG_W/logs/pconcommon.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/pcon_policy.py" header-common "$H"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/pconcommon-test.log && rg_log "$L" pcon_run "$H" "$D/test" $C
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^pcon common: [1-9][0-9]* checks, 0 failed$' "$L"; then
    rg_item pconcommon PASSED "$(grep -a -m1 '^header:' "$RG_W/logs/pconcommon.log"); $(grep -a -m1 '^pcon common:' "$L")"
  else
    rg_item pconcommon FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED|no patch)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant of the header made, and caught by a check of the test (not by its build)
  L=$RG_W/logs/pconcommon-mutants.log
  rg_log "$L" $RG_PY "$HERE/pcon_policy.py" mutants-common "$H" "$D/mutants"
  made=$(grep -a -c '^mutant ' "$L")
  local -a names=()
  for m in "$D"/mutants/*.h; do
    [ -e "$m" ] && names+=("$(basename "$m" .h)")
  done
  control_batch pconcommon "$D/tests" "${names[@]}" || rg_fail "pconcommon queue"
  for n in "${names[@]}"; do
    total=$((total + 1))
    if control_failed "$D/tests/$n" "pcon common" && grep -aq '^FAILED line' "$D/tests/$n/log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED line' "$D/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n: $(tail -n 1 "$D/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$(rg_exit "$L")" = 0 ] && [ "$made" -ge 41 ] && [ "$total" = "$made" ] && [ "$caught" = "$total" ]; then
    rg_item pconcommon.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item pconcommon.mutants FAILED "exit $(rg_exit "$L"); made $made, built $total, caught $caught; not caught:${missed:- none}; $(grep -a '^MUTANT' "$L" | tr '\n' ';')"
  fi
  rg_rm "$T" "$D"
}

stage_pconid() {
  local T=$RG_W/le-pconid S=$RG_W/src-pconid L tb x n total=0 made=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item pconid FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item pconid FAILED "$tb"; return 1; }
  rg_fresh "$S"
  # (the patterns are for tar, not for the shell)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_dp.c' \
    '*/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm_connector.c' \
    '*/drivers/gpu/drm/amd/display/dc/link/protocols/link_dp_capability.c' \
    '*/drivers/gpu/drm/i915/display/intel_atomic.c' '*/drivers/gpu/drm/amd/display/dc/core/dc_resource.c'
  x=$?
  set +f
  [ $x = 0 ] || { rg_item pconid FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/pconid.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/pcon_id_src.py" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/pconid-check.log && rg_log "$L" $RG_PY "$HERE/pcon_id_src.py" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^pcon id source: [1-9][0-9]* rules, 0 failed$' "$L"; then
    rg_item pconid PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/pconid.log"); $(grep -a -m1 '^pcon id source:' "$L")"
  else
    rg_item pconid FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made in the patched files, and caught by a rule (status 1 with a FAILED line; 2: not made)
  L=$RG_W/logs/pconid-mutants.log
  : > "$L"
  local names
  names=$(mutation_list $RG_PY "$HERE/pcon_id_src.py" mutants) || rg_fail "pconid list"
  local dir
  dir=$(mktemp -d "$RG_W/tmp/pconid.XXXXXXXX") || rg_fail "pconid directory"
  control_batch pcon_id_src "$dir/tests" $names || rg_fail "pconid queue"
  for n in $names; do
    total=$((total + 1))
    x=$(cat "$dir/tests/$n/exit") || rg_fail "no status for $n"
    [ "$x" != 2 ] && made=$((made + 1))
    if control_failed "$dir/tests/$n" "pcon id source"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$dir/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$dir/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$total" -ge 30 ] && [ "$made" = "$total" ] && [ "$caught" = "$total" ]; then
    rg_item pconid.mutants PASSED "$caught of $total mutants caught by a rule: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item pconid.mutants FAILED "made $made of $total, caught $caught; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S"
}

stage_lspconls() {
  local T=$RG_W/le-ls S=$RG_W/src-ls L tb f n x total=0 made=0 caught=0 missed=
  local files="intel_audio intel_ddi intel_dp intel_hdmi intel_lspcon" globs=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item lspconls FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item lspconls FAILED "$tb"; return 1; }
  rg_fresh "$S"
  for f in $files; do globs="$globs */drivers/gpu/drm/i915/display/$f.c"; done
  # (the patterns are for tar, not for the shell)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards $globs
  x=$?
  set +f
  [ $x = 0 ] || { rg_item lspconls FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/lspconls.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/lspcon_ls_src.py" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/lspconls-check.log && rg_log "$L" $RG_PY "$HERE/lspcon_ls_src.py" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^lspcon ls source: [1-9][0-9]* rules, 0 failed$' "$L"; then
    rg_item lspconls PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/lspconls.log"); $(grep -a -m1 '^lspcon ls source:' "$L")"
  else
    rg_item lspconls FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made in the patched files, and caught by a rule (status 1 with a FAILED line; 2: not made)
  L=$RG_W/logs/lspconls-mutants.log
  : > "$L"
  local names
  names=$(mutation_list $RG_PY "$HERE/lspcon_ls_src.py" mutants) || rg_fail "lspconls list"
  local dir
  dir=$(mktemp -d "$RG_W/tmp/lspconls.XXXXXXXX") || rg_fail "lspconls directory"
  control_batch lspcon_ls_src "$dir/tests" $names || rg_fail "lspconls queue"
  for n in $names; do
    total=$((total + 1))
    x=$(cat "$dir/tests/$n/exit") || rg_fail "no status for $n"
    [ "$x" != 2 ] && made=$((made + 1))
    if control_failed "$dir/tests/$n" "lspcon ls source"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$dir/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$dir/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$total" -ge 20 ] && [ "$made" = "$total" ] && [ "$caught" = "$total" ]; then
    rg_item lspconls.mutants PASSED "$caught of $total mutants caught by a rule: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item lspconls.mutants FAILED "made $made of $total, caught $caught; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S"
}

stage_dphdr() {
  local T=$RG_W/le-dphdr S=$RG_W/src-dphdr L tb x n total=0 made=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item dphdr FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item dphdr FAILED "$tb"; return 1; }
  rg_fresh "$S"
  # (the patterns are for tar, not for the shell; amdgpu_dm_dvbridge_refused.c and drm_dvbridge_hdr.h are made by the
  # patches)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_dp.c' \
    '*/drivers/gpu/drm/i915/display/intel_color.c' '*/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm_connector.c' \
    '*/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm.c'
  x=$?
  set +f
  [ $x = 0 ] || { rg_item dphdr FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/dphdr.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/dp_hdr_src.py" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/dphdr-check.log && rg_log "$L" $RG_PY "$HERE/dp_hdr_src.py" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^dp hdr source: [1-9][0-9]* rules, 0 failed$' "$L"; then
    rg_item dphdr PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/dphdr.log"); $(grep -a -m1 '^dp hdr source:' "$L")"
  else
    rg_item dphdr FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made in the patched files, and caught by a rule (status 1 with a FAILED line; 2: not made)
  L=$RG_W/logs/dphdr-mutants.log
  : > "$L"
  local names
  names=$(mutation_list $RG_PY "$HERE/dp_hdr_src.py" mutants) || rg_fail "dphdr list"
  local dir
  dir=$(mktemp -d "$RG_W/tmp/dphdr.XXXXXXXX") || rg_fail "dphdr directory"
  control_batch dp_hdr_src "$dir/tests" $names || rg_fail "dphdr queue"
  for n in $names; do
    total=$((total + 1))
    x=$(cat "$dir/tests/$n/exit") || rg_fail "no status for $n"
    [ "$x" != 2 ] && made=$((made + 1))
    if control_failed "$dir/tests/$n" "dp hdr source"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$dir/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$dir/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$total" -ge 57 ] && [ "$made" = "$total" ] && [ "$caught" = "$total" ]; then
    rg_item dphdr.mutants PASSED "$caught of $total mutants caught by a rule: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item dphdr.mutants FAILED "made $made of $total, caught $caught; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S"
}

stage_dphdr10plus() {
  local T=$RG_W/le-dphdr10plus S=$RG_W/src-dphdr10plus L tb x n total=0 made=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item dphdr10plus FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item dphdr10plus FAILED "$tb"; return 1; }
  rg_fresh "$S"
  # (the patterns are for tar, not for the shell; intel_hdr10plus.h and drm_hdr10plus.h are made by the patches)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_dp.c' \
    '*/drivers/gpu/drm/i915/display/intel_hdmi.c' '*/drivers/gpu/drm/i915/display/intel_ddi.c' \
    '*/drivers/gpu/drm/i915/display/intel_display_regs.h' '*/drivers/video/hdmi.c' '*/include/linux/hdmi.h'
  x=$?
  set +f
  [ $x = 0 ] || { rg_item dphdr10plus FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/dphdr10plus.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/dp_hdr10plus.py" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/dphdr10plus-check.log && rg_log "$L" $RG_PY "$HERE/dp_hdr10plus.py" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] && ! grep -aq '^FAILED' "$L" &&
     grep -aq '^without HDR10+: the same [1-9][0-9]* reads and writes of registers as before$' "$L" &&
     grep -aq '^dp hdr10plus: [1-9][0-9]* checks, 0 failed$' "$L"; then
    rg_item dphdr10plus PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/dphdr10plus.log"); $(grep -a -m1 '^without' "$L"); $(grep -a -m1 '^dp hdr10plus:' "$L")"
  else
    rg_item dphdr10plus FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED|NOT BUILT)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made, built, and caught by a check (status 1 with a FAILED line)
  L=$RG_W/logs/dphdr10plus-mutants.log
  : > "$L"
  local names
  names=$(mutation_list $RG_PY "$HERE/dp_hdr10plus.py" mutants) || rg_fail "dphdr10plus list"
  local dir
  dir=$(mktemp -d "$RG_W/tmp/dphdr10plus.XXXXXXXX") || rg_fail "dphdr10plus directory"
  control_batch dp_hdr10plus "$dir/tests" $names || rg_fail "dphdr10plus queue"
  for n in $names; do
    total=$((total + 1))
    x=$(cat "$dir/tests/$n/exit") || rg_fail "no status for $n"
    [ "$x" != 2 ] && made=$((made + 1))
    if control_failed "$dir/tests/$n" "dp hdr10plus"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$dir/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$dir/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$total" -ge 34 ] && [ "$made" = "$total" ] && [ "$caught" = "$total" ]; then
    rg_item dphdr10plus.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item dphdr10plus.mutants FAILED "made $made of $total, caught $caught; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S"
}

stage_hdmihdrslot() {
  local T=$RG_W/le-hdmihdrslot S=$RG_W/src-hdmihdrslot L tb x n total=0 made=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item hdmihdrslot FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item hdmihdrslot FAILED "$tb"; return 1; }
  rg_fresh "$S"
  # (the patterns are for tar, not for the shell; the headers of Hades are made by the patches)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_hdmi.c' '*/drivers/gpu/drm/i915/display/intel_ddi.c' \
    '*/drivers/gpu/drm/i915/display/intel_display_regs.h' '*/drivers/gpu/drm/i915/display/intel_display_debugfs.c' \
    '*/drivers/video/hdmi.c' '*/include/linux/hdmi.h'
  x=$?
  set +f
  [ $x = 0 ] || { rg_item hdmihdrslot FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/hdmihdrslot.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/hdmi_hdr_slot.py" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/hdmihdrslot-check.log && rg_log "$L" $RG_PY "$HERE/hdmi_hdr_slot.py" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] && ! grep -aq '^FAILED' "$L" &&
     grep -aq '^as it comes: the same [1-9][0-9]* reads and writes of registers as before$' "$L" &&
     grep -aq '^hdmi hdr slot: [1-9][0-9]* checks, 0 failed$' "$L"; then
    rg_item hdmihdrslot PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/hdmihdrslot.log"); $(grep -a -m1 '^as it comes' "$L"); $(grep -a -m1 '^hdmi hdr slot:' "$L")"
  else
    rg_item hdmihdrslot FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED|NOT BUILT)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made, built, and caught by a check (status 1 with a FAILED line)
  L=$RG_W/logs/hdmihdrslot-mutants.log
  : > "$L"
  local names
  names=$(mutation_list $RG_PY "$HERE/hdmi_hdr_slot.py" mutants) || rg_fail "hdmihdrslot list"
  local dir
  dir=$(mktemp -d "$RG_W/tmp/hdmihdrslot.XXXXXXXX") || rg_fail "hdmihdrslot directory"
  control_batch hdmi_hdr_slot "$dir/tests" $names || rg_fail "hdmihdrslot queue"
  for n in $names; do
    total=$((total + 1))
    x=$(cat "$dir/tests/$n/exit") || rg_fail "no status for $n"
    [ "$x" != 2 ] && made=$((made + 1))
    if control_failed "$dir/tests/$n" "hdmi hdr slot"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$dir/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$dir/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$total" -ge 30 ] && [ "$made" = "$total" ] && [ "$caught" = "$total" ]; then
    rg_item hdmihdrslot.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item hdmihdrslot.mutants FAILED "made $made of $total, caught $caught; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S"
}

stage_dvunread() {
  local T=$RG_W/le-dvunread S=$RG_W/src-dvunread L tb x n total=0 made=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item dvunread FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item dvunread FAILED "$tb"; return 1; }
  rg_fresh "$S"
  # (the patterns are for tar, not for the shell; drm_dvbridge.h and amdgpu_dm_dvbridge_refused.c are made by the patches)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_atomic.c' \
    '*/drivers/gpu/drm/i915/display/intel_hdmi.c' '*/drivers/gpu/drm/i915/display/intel_display_types.h' \
    '*/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm_connector.c' \
    '*/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm.c' '*/drivers/gpu/drm/amd/amdgpu/amdgpu_display.c'
  x=$?
  set +f
  [ $x = 0 ] || { rg_item dvunread FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/dvunread.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/dv_unread.py" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/dvunread-check.log && rg_log "$L" $RG_PY "$HERE/dv_unread.py" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] && ! grep -aq '^FAILED' "$L" &&
     grep -aq '^without the trial: the same answers as before to 200000 EDIDs$' "$L" &&
     grep -aq '^dv unread: [1-9][0-9]* checks, 0 failed$' "$L"; then
    rg_item dvunread PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/dvunread.log"); $(grep -a -m1 '^without' "$L"); $(grep -a -m1 '^dv unread:' "$L")"
  else
    rg_item dvunread FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED|NOT BUILT)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made, built, and caught by a check (status 1 with a FAILED line)
  L=$RG_W/logs/dvunread-mutants.log
  : > "$L"
  local names
  names=$(mutation_list $RG_PY "$HERE/dv_unread.py" mutants) || rg_fail "dvunread list"
  local dir
  dir=$(mktemp -d "$RG_W/tmp/dvunread.XXXXXXXX") || rg_fail "dvunread directory"
  control_batch dv_unread "$dir/tests" $names || rg_fail "dvunread queue"
  for n in $names; do
    total=$((total + 1))
    x=$(cat "$dir/tests/$n/exit") || rg_fail "no status for $n"
    [ "$x" != 2 ] && made=$((made + 1))
    if control_failed "$dir/tests/$n" "dv unread"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$dir/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$dir/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$total" -ge 32 ] && [ "$made" = "$total" ] && [ "$caught" = "$total" ]; then
    rg_item dvunread.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item dvunread.mutants FAILED "made $made of $total, caught $caught; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S"
}

# A failed comparison, an interrupted process and a sanitizer report are
# not evidence that a mutation was detected.
dce_rejection() {
  local D=$1 normal=$2 comparison=$3 tunnel=$4 count by=
  [ "$normal" = 0 ] && [ "$(rg_san "$D/normal-mut.txt")" = 0 ] &&
    grep -q '^== end: ' "$D/out-mut/normal.log" && [ "$(rg_san "$D/tunnel-mut.txt")" = 0 ] || return 1
  case $comparison in 0) ;; 1) by=" normal-writes" ;; *) return 1 ;; esac
  [ "$(rg_san "$D/tunnel-mut.err")" = 0 ] && [ -s "$D/tunnel-mut.txt" ] || return 1
  count=$(grep -ac '^FAIL: ' "$D/tunnel-mut.txt")
  case $tunnel in
    0) [ "$count" = 0 ] || return 1 ;;
    1) [ "$count" -gt 0 ] || return 1
       by="$by tunnel($count failures)" ;;
    *) return 1 ;;
  esac
  [ "$(grep -c '^tunnel:' "$D/tunnel-mut.txt")" = 1 ] &&
    tail -n 1 "$D/tunnel-mut.txt" | grep -Eq "^tunnel: [1-9][0-9]* checks, $count failures$" || return 1
  echo "$by"
}
stage_dcetunnel() {
  unset DCE_OBJECTS
  local T=$RG_W/le D=$RG_W/dce X=$HERE/dce tb L n m by rb rn rt total=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item dcetunnel FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item dcetunnel FAILED "$tb"; return 1; }
  rg_fresh "$D"
  mkdir -p "$D/new" "$D/base" "$D/shim/include/linux" || return 1
  tar -xf "$tb" --strip-components=1 -C "$D/new" --wildcards '*/drivers/gpu/drm/amd/display/*' \
    '*/drivers/gpu/drm/amd/include/*' '*/include/linux/hdmi.h' || { rg_item dcetunnel FAILED "unpack $tb"; return 1; }
  cp -a "$D/new/." "$D/base"
  L=$RG_W/logs/dcetunnel-patch.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$X/patch.py" "$D/new"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/dcetunnel-patch-base.log &&
    rg_log "$L" env RG_TREE="$T" $RG_PY "$X/patch.py" "$D/base" without
  [ "$(rg_exit "$L")" = 0 ] || { rg_item dcetunnel FAILED "exit $(rg_exit "$L"); $(rg_last "$L")"; rg_rm "$T" "$D"; return 1; }
  # the shim: its own headers, the part of linux/hdmi.h that the display core uses, and os_types.h of the display core
  cp -a "$X/shim/." "$D/shim" &&
    $RG_PY "$X/gen-hdmi.py" "$D/new/include/linux/hdmi.h" > "$D/shim/include/linux/hdmi.h" &&
    cp "$X/shim/os_types.h" "$D/new/drivers/gpu/drm/amd/display/dc/os_types.h" &&
    cp "$X/shim/os_types.h" "$D/base/drivers/gpu/drm/amd/display/dc/os_types.h" || { rg_item dcetunnel FAILED "shim"; return 1; }
  L=$RG_W/logs/dcetunnel-build.log
  rg_log "$L" sh -c 'bash "$1/build.sh" "$2/base" "$2/out-base" base "$2/shim" && bash "$1/build.sh" "$2/new" "$2/out-new" new "$2/shim"' \
    sh "$X" "$D"
  if [ "$(rg_exit "$L")" != 0 ]; then
    rg_item dcetunnel.normal FAILED "build: $(grep -a -E '^(COMPILE-FAILED|PATCH|no )' "$L" | head -n 3 | tr '\n' ';') $(rg_last "$L")"
    rg_item dcetunnel FAILED "not built"
    rg_item dcetunnel.mutants NOT-RUN "not built"
    rg_rm "$T" "$D"
    return 1
  fi
  # without the tunnel, the tree without linux-9281 and the tree with it write the same registers, in the same order,
  # from the same functions of the display core
  ASAN_OPTIONS=detect_leaks=0 "$D/out-base/t" normal "$D/out-base/normal.log" > "$RG_W/logs/dcetunnel-base-normal.txt" 2>&1
  rb=$?
  ASAN_OPTIONS=detect_leaks=0 "$D/out-new/t" normal "$D/out-new/normal.log" > "$RG_W/logs/dcetunnel-new-normal.txt" 2>&1
  rn=$?
  ASAN_OPTIONS=detect_leaks=0 "$D/out-new/t" tunnel > "$RG_W/logs/dcetunnel-new-tunnel.txt" 2>&1
  rt=$?
  n=$(grep -a -c -v '^==' "$D/out-new/normal.log" 2> /dev/null)
  if [ $rb = 0 ] && [ $rn = 0 ] && cmp -s "$D/out-base/normal.log" "$D/out-new/normal.log" && [ "${n:-0}" -ge 1000 ] &&
     [ "$(rg_san "$RG_W/logs/dcetunnel-base-normal.txt")" = 0 ] && [ "$(rg_san "$RG_W/logs/dcetunnel-new-normal.txt")" = 0 ]; then
    rg_item dcetunnel.normal PASSED "ordinary scenarios on DCE 11.2 and 12, without and with linux-9281: the same $n register writes, in the same order, from the same functions; $(grep -a -m1 '^left out' "$RG_W/logs/dcetunnel-patch-base.log"); $(tail -n 1 "$D/out-new/normal.log")"
  else
    rg_item dcetunnel.normal FAILED "exit $rb (without linux-9281), $rn (with it); $(cmp "$D/out-base/normal.log" "$D/out-new/normal.log" 2>&1 | head -n 1); $(rg_last "$RG_W/logs/dcetunnel-new-normal.txt")"
  fi
  L=$RG_W/logs/dcetunnel-new-tunnel.txt
  if [ $rt = 0 ] && grep -a -q '^tunnel: [1-9][0-9]* checks, 0 failures$' "$L" && ! grep -a -q '^FAIL' "$L" && [ "$(rg_san "$L")" = 0 ]; then
    rg_item dcetunnel PASSED "the tunnel on DCE 11.2 and 12, through each input path: $(grep -a '^tunnel: ' "$L" | tail -n 1)"
  else
    rg_item dcetunnel FAILED "$(grep -a -m3 '^FAIL' "$L" | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: each mutation of mutate.py, on a copy of the tree with linux-9281, is caught by the ordinary
  # scenarios (a run that fails or writes other registers) or by the checks of the tunnel
  L=$RG_W/logs/dcetunnel-mutants.log
  : > "$L"
  local names
  names=$(mutation_list $RG_PY "$X/mutate.py" --list) || rg_fail "DCE mutation list"
  unset DCE_OBJECTS
  if [ "${REGRESS_DCE_CCACHE:-0}" = 1 ]; then
    DCE_OBJECTS=$(mktemp -d "$RG_W/tmp/dce.XXXXXXXX") || rg_fail "DCE cache"
    export DCE_OBJECTS
  fi
  ( cd "$D/new" && find . -type f -print0 | sort -z | xargs -0 sha256sum -- ) > "$D/before.sha256" ||
    rg_fail "DCE reference before the mutations"
  for m in $names; do
    total=$((total + 1))
    rg_rm "$D/mut" "$D/out-mut"
    cp -al "$D/new" "$D/mut" || rg_fail "DCE tree for $m"
    if ! $RG_PY "$X/mutate.py" "$D/mut" "$m" > /dev/null 2>> "$L"; then
      echo "NOT APPLIED $m" >> "$L"; missed="$missed $m"; continue
    fi
    if ! bash "$X/build.sh" "$D/mut" "$D/out-mut" new "$D/shim" > "$D/build-mut.txt" 2>&1; then
      echo "NOT BUILT $m: $(tail -n 1 "$D/build-mut.txt")" >> "$L"; missed="$missed $m"; continue
    fi
    by=""
    ASAN_OPTIONS=detect_leaks=0 "$D/out-mut/t" normal "$D/out-mut/normal.log" > "$D/normal-mut.txt" 2>&1
    rn=$?
    cmp -s "$D/out-base/normal.log" "$D/out-mut/normal.log"
    rb=$?
    # Driver diagnostics on stderr can land halfway through a buffered FAIL line.
    ASAN_OPTIONS=detect_leaks=0 "$D/out-mut/t" tunnel > "$D/tunnel-mut.txt" 2> "$D/tunnel-mut.err"
    rt=$?
    if ! by=$(dce_rejection "$D" "$rn" "$rb" "$rt"); then
      echo "INVALID $m: normal=$rn comparison=$rb tunnel=$rt" >> "$L"
      cat "$D/normal-mut.txt" "$D/tunnel-mut.txt" "$D/tunnel-mut.err" > "$RG_W/logs/dce-$m.log"
      missed="$missed $m"
      continue
    fi
    if [ -n "$by" ]; then
      caught=$((caught + 1)); echo "caught $m:$by" >> "$L"
    else
      missed="$missed $m"; echo "NOT CAUGHT $m" >> "$L"
    fi
  done
  ( cd "$D/new" && find . -type f -print0 | sort -z | xargs -0 sha256sum -- ) > "$D/after.sha256" &&
    cmp -s "$D/before.sha256" "$D/after.sha256" || rg_fail "DCE reference changed"
  sha256sum "$D/after.sha256" >> "$RG_W/logs/dcetunnel-build.log"
  # (115 until Vega and Vega M offered the tunnel by themselves: two mutations stopped changing anything, mutate.py)
  if [ "$total" -ge 114 ] && [ "$caught" = "$total" ]; then
    rg_item dcetunnel.mutants PASSED "$caught of $total mutations caught"
  else
    rg_item dcetunnel.mutants FAILED "$caught of $total mutations caught; not caught:${missed:- none}"
  fi
  rg_rm "$T" "$D"
}

# seal_run <header> <exe> [<test>]: the test of the rules of the seal (or <test>) built against a header (a shim of
# linux/types.h), and run
seal_run() {
  local inc=${2%/*}/inc
  mkdir -p "$inc/linux" || return 1
  printf '#include <stdbool.h>\n#include <stddef.h>\n#include <stdint.h>\ntypedef uint8_t u8;\ntypedef uint16_t u16;\ntypedef uint32_t u32;\ntypedef uint64_t u64;\n' > "$inc/linux/types.h"
  gcc -std=gnu11 -O0 -Wall -Wextra -Werror -Wno-unused -include linux/types.h -I"$inc" "-DRULES_H=\"$1\"" \
    -o "$2" "$HERE/${3:-seal_rules_test.c}" && "$2"
}

stage_sealrules() {
  local T=$RG_W/le D=$RG_W/seal L m n made total=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item sealrules FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$D" "$D/mutants"
  L=$RG_W/logs/sealrules.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/seal_rules.py" header "$D/hades_seal_rules.h"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/sealrules-test.log && rg_log "$L" seal_run "$D/hades_seal_rules.h" "$D/test"
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^seal rules: [1-9][0-9]* checks, 0 failed$' "$L"; then
    rg_item sealrules PASSED "$(grep -a -m1 '^header:' "$RG_W/logs/sealrules.log"); $(grep -a -m1 '^seal rules:' "$L")"
  else
    rg_item sealrules FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED|no patch)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant of the header made, and caught by a check of the test (not by its build)
  L=$RG_W/logs/sealrules-mutants.log
  rg_log "$L" $RG_PY "$HERE/seal_rules.py" mutants "$D/hades_seal_rules.h" "$D/mutants"
  made=$(grep -a -c '^mutant ' "$L")
  local -a names=()
  for m in "$D"/mutants/*.h; do
    [ -e "$m" ] && names+=("$(basename "$m" .h)")
  done
  control_batch sealrules "$D/tests" "${names[@]}" || rg_fail "sealrules queue"
  for n in "${names[@]}"; do
    total=$((total + 1))
    if control_failed "$D/tests/$n" "seal rules" && grep -aq '^FAILED line' "$D/tests/$n/log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED line' "$D/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n: $(tail -n 1 "$D/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$(rg_exit "$L")" = 0 ] && [ "$made" -ge 29 ] && [ "$total" = "$made" ] && [ "$caught" = "$total" ]; then
    rg_item sealrules.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item sealrules.mutants FAILED "exit $(rg_exit "$L"); made $made, built $total, caught $caught; not caught:${missed:- none}; $(grep -a '^MUTANT' "$L" | tr '\n' ';')"
  fi
  rg_rm "$T" "$D"
}

# (3.0) the matrices of a YCbCr output
stage_cscmatrix() {
  local T=$RG_W/le-cscmatrix S=$RG_W/src-cscmatrix L tb x n names total=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item cscmatrix FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item cscmatrix FAILED "$tb"; return 1; }
  rg_fresh "$S"
  # (the patterns are for tar, not for the shell)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_color.c' \
    '*/drivers/gpu/drm/amd/display/dc/*.c'
  x=$?
  set +f
  [ $x = 0 ] || { rg_item cscmatrix FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/cscmatrix.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/csc_matrix.py" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/cscmatrix-check.log && rg_log "$L" $RG_PY "$HERE/csc_matrix.py" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^csc matrix: [1-9][0-9]* rules, 0 failed$' "$L"; then
    rg_item cscmatrix PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/cscmatrix.log"); $(grep -a -m1 '^csc matrix:' "$L")"
  else
    rg_item cscmatrix FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made in the patched files, and caught by a rule (status 1 with a FAILED line; 2: not made)
  names=$(mutation_list $RG_PY "$HERE/csc_matrix.py" mutants) || rg_fail "cscmatrix list"
  L=$RG_W/logs/cscmatrix-mutants.log
  : > "$L"
  for n in $names; do
    total=$((total + 1))
    $RG_PY "$HERE/csc_matrix.py" check "$S" "$n" > "$RG_W/tmp/cscmatrix.log" 2>&1
    x=$?
    if [ $x = 1 ] && grep -a -q "^mutant $n made" "$RG_W/tmp/cscmatrix.log" && grep -a -q '^FAILED ' "$RG_W/tmp/cscmatrix.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$RG_W/tmp/cscmatrix.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$RG_W/tmp/cscmatrix.log")" >> "$L"
    fi
  done
  if [ "$total" -ge 12 ] && [ "$caught" = "$total" ]; then
    rg_item cscmatrix.mutants PASSED "$caught of $total mutants caught by a rule: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item cscmatrix.mutants FAILED "caught $caught of $total; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S" "$RG_W/tmp/cscmatrix.log"
}
stage_outputline() {
  local T=$RG_W/le-outputline S=$RG_W/src-outputline L tb x n names total=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item outputline FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item outputline FAILED "$tb"; return 1; }
  rg_fresh "$S"
  # (the patterns are for tar, not for the shell; drm_dvbridge_output.h is made by a patch)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/i915/display/intel_display_debugfs.c' \
    '*/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm_debugfs.c'
  x=$?
  set +f
  [ $x = 0 ] || { rg_item outputline FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/outputline.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/output_line.py" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/outputline-check.log && rg_log "$L" $RG_PY "$HERE/output_line.py" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] && grep -a -q '^output line: [1-9][0-9]* checks, 0 failed$' "$L"; then
    rg_item outputline PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/outputline.log"); $(grep -a -m1 '^output line:' "$L")"
  else
    rg_item outputline FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made, built, and caught by a check (status 1 with a FAILED line, and nothing of a sanitizer)
  names=$(mutation_list $RG_PY "$HERE/output_line.py" mutants) || rg_fail "outputline list"
  L=$RG_W/logs/outputline-mutants.log
  : > "$L"
  for n in $names; do
    total=$((total + 1))
    $RG_PY "$HERE/output_line.py" check "$S" "$n" > "$RG_W/tmp/outputline.log" 2>&1
    x=$?
    if [ $x = 1 ] && [ "$(rg_san "$RG_W/tmp/outputline.log")" = 0 ] && grep -a -q '^FAILED ' "$RG_W/tmp/outputline.log" &&
       ! grep -a -q -E '^FAILED (not built|no verdict)' "$RG_W/tmp/outputline.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$RG_W/tmp/outputline.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$RG_W/tmp/outputline.log")" >> "$L"
    fi
  done
  if [ "$total" -ge 28 ] && [ "$caught" = "$total" ]; then
    rg_item outputline.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item outputline.mutants FAILED "caught $caught of $total; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S" "$RG_W/tmp/outputline.log"
}

# The code of a driver cut out of the source of the recipe with its patches, in a test of the host: <stage> <script> <what
# its last line starts with> <mutants at least> <files of the kernel>...
driver_code() {
  local stage=$1 script=$HERE/$2 word=$3 least=$4 T=$RG_W/le-$1 S=$RG_W/src-$1 L tb x n names total=0 caught=0 missed=
  shift 4
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item "$stage" FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  tb=$(kernel_archive "$T") || { rg_item "$stage" FAILED "$tb"; return 1; }
  rg_fresh "$S"
  # (the patterns are for tar, not for the shell)
  set -f
  tar -xf "$tb" --strip-components=1 -C "$S" --wildcards "$@"
  x=$?
  set +f
  [ $x = 0 ] || { rg_item "$stage" FAILED "unpack $tb"; return 1; }
  L=$RG_W/logs/$stage.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$script" patch "$S"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/$stage-check.log && rg_log "$L" $RG_PY "$script" check "$S"
  if [ "$(rg_exit "$L")" = 0 ] && [ "$(rg_san "$L")" = 0 ] && grep -a -q "^$word: [1-9][0-9]* checks, 0 failed\$" "$L"; then
    rg_item "$stage" PASSED "$(grep -a -m1 '^patches:' "$RG_W/logs/$stage.log"); $(grep -a -m1 "^$word:" "$L")"
  else
    rg_item "$stage" FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant made, built, and caught by a check (status 1 with a FAILED line, and nothing of a sanitizer)
  names=$(mutation_list $RG_PY "$script" mutants) || rg_fail "$stage list"
  L=$RG_W/logs/$stage-mutants.log
  : > "$L"
  for n in $names; do
    total=$((total + 1))
    $RG_PY "$script" check "$S" "$n" > "$RG_W/tmp/$stage.log" 2>&1
    x=$?
    if [ $x = 1 ] && [ "$(rg_san "$RG_W/tmp/$stage.log")" = 0 ] && grep -a -q '^FAILED ' "$RG_W/tmp/$stage.log" &&
       ! grep -a -q -E '^FAILED (not built|no verdict)' "$RG_W/tmp/$stage.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$RG_W/tmp/$stage.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(tail -n 1 "$RG_W/tmp/$stage.log")" >> "$L"
    fi
  done
  if [ "$total" -ge "$least" ] && [ "$caught" = "$total" ]; then
    rg_item "$stage.mutants" PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item "$stage.mutants" FAILED "caught $caught of $total; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S" "$RG_W/tmp/$stage.log"
}

stage_vendorend() {
  # (the headers of drm_dvbridge are made by patches)
  driver_code vendorend amd_vendor_end.py 'vendor end' 16 '*/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm*.c' \
    '*/drivers/gpu/drm/amd/display/modules/info_packet/info_packet.c' '*/drivers/video/hdmi.c' '*/include/linux/hdmi.h'
}

# (3.1) the channel that MediaTek's drivers keep for a join
stage_joinroc() {
  driver_code joinroc join_roc.py 'join roc' 8 '*/drivers/net/wireless/mediatek/mt76/mt7921/main.c' '*/drivers/net/wireless/mediatek/mt76/mt7925/main.c'
}


# (3.0) the rules of the disks of a controller in RAID mode, as those of the seal
stage_raidrules() {
  local T=$RG_W/le D=$RG_W/raid L m n made total=0 caught=0 missed=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item raidrules FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$D" "$D/mutants"
  L=$RG_W/logs/raidrules.log
  rg_log "$L" env RG_TREE="$T" $RG_PY "$HERE/raid_rules.py" header "$D/hades_raid_rules.h"
  [ "$(rg_exit "$L")" = 0 ] && L=$RG_W/logs/raidrules-test.log && rg_log "$L" seal_run "$D/hades_raid_rules.h" "$D/test" raid_rules_test.c
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^raid rules: [1-9][0-9]* checks, 0 failed$' "$L"; then
    rg_item raidrules PASSED "$(grep -a -m1 '^header:' "$RG_W/logs/raidrules.log"); $(grep -a -m1 '^raid rules:' "$L")"
  else
    rg_item raidrules FAILED "exit $(rg_exit "$L"); $(grep -a -E '^(FAILED|PATCH FAILED|no patch)' "$L" | head -n 5 | tr '\n' ';') $(rg_last "$L")"
  fi
  # the other way: every mutant of the header made, and caught by a check of the test (not by its build)
  L=$RG_W/logs/raidrules-mutants.log
  rg_log "$L" $RG_PY "$HERE/raid_rules.py" mutants "$D/hades_raid_rules.h" "$D/mutants"
  made=$(grep -a -c '^mutant ' "$L")
  local -a names=()
  for m in "$D"/mutants/*.h; do
    [ -e "$m" ] && names+=("$(basename "$m" .h)")
  done
  control_batch raidrules "$D/tests" "${names[@]}" || rg_fail "raidrules queue"
  for n in "${names[@]}"; do
    total=$((total + 1))
    if control_failed "$D/tests/$n" "raid rules" && grep -aq '^FAILED line' "$D/tests/$n/log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED line' "$D/tests/$n/log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n: $(tail -n 1 "$D/tests/$n/log")" >> "$L"
    fi
  done
  if [ "$(rg_exit "$L")" = 0 ] && [ "$made" -ge 34 ] && [ "$total" = "$made" ] && [ "$caught" = "$total" ]; then
    rg_item raidrules.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item raidrules.mutants FAILED "exit $(rg_exit "$L"); made $made, built $total, caught $caught; not caught:${missed:- none}; $(grep -a '^MUTANT' "$L" | tr '\n' ';')"
  fi
  rg_rm "$T" "$D"
}

rg_main "dcnhdr10plus intelhdmi displaycodec steammachine converterlayout pconlink eldrefresh hdmiclock pconpolicy pconcommon pconid lspconls dphdr dphdr10plus hdmihdrslot dvunread cscmatrix outputline vendorend joinroc dcetunnel sealrules raidrules" "$@"
