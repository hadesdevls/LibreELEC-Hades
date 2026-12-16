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
#   pconid  the capabilities of the DPCD in the identity of a converter (linux-9887) on i915 and amdgpu: the three files
#           of the drivers that give them, unpacked from the archive of the recipe with what every patch of the recipe
#           changes in them (in the order of scripts/unpack, with -F0), and the rules of pcon_id_src.py on them: where
#           each driver gives the bytes that its detect read before the identity is packed, and where amdgpu keeps them,
#           cleared first. And the other way: each mutant of pcon_id_src.py made in them, caught by a rule.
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
#   dcetunnel  Dolby Vision on AMD DCE 11.2 and 12 (the byte tunnel of linux-9969, 9970, 9888, 9889, 9280 and 9281): the
#           display core of the source, with what every patch of the recipe changes in drivers/gpu/drm/amd and
#           include/linux/hdmi.h (in the order of scripts/unpack and with -F0), built on the host over a fake register
#           file (dce/t_main.c, dce/build.sh): without the tunnel, the same register writes, in the same order and from
#           the same functions, as the same source without linux-9281 (found by its content); with it, the registers of
#           the tunnel through each input path of amdgpu.dvbridge_dce_input, the way out, the InfoFrames, the read back,
#           the CRC and the checks of amdgpu_dm. And the other way: each mutation of dce/mutate.py, on a copy of the
#           source, caught by the ordinary scenarios or by the checks of the tunnel.
#   sealrules  the seal of the disk of the system (hades_seal_rules.h, made by linux-9820 and read by 9820 to 9829 and
#           9836 to 9839): the header, which only the patches make, from every part of them for it in the order of
#           scripts/unpack and with -F0, built on the host with a test (seal_rules_test.c) of what may still reach a sealed
#           disk or a disk of the PC (SCSI, ATA, NVMe and MMC commands, usbfs, control transfers and drivers of its USB
#           device), the EFI variables that may be written, the changes on the boot partition, the path of the key's slot,
#           the lockdown that the seal needs, the disks of the PC, the openings and bios of a block device, the partition
#           that the firmware started from and the partitions of the system, where firmware may come from, and what would
#           give a device that is not sealed new firmware (NVMe, SCSI, ATA);
#           what is let through is checked as well as what is kept out. And the other way: one mutant for each check
#           marked "seal-check:" in the header (seal_rules.py), built in place of it, and the test must fail on every one.
# usage: run-linux.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Needs REGRESS_SOURCES (linux/linux-default-<version>.tar.gz) for dcnhdr10plus, pconid, lspconls, dphdr and dcetunnel; pconpolicy,
# pconcommon and sealrules need only the recipe and a C compiler. Writes only under $REGRESS_WORK/linux.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init linux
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
  echo "$tb"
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
  for m in "$D"/mutants/*.h; do
    [ -e "$m" ] || continue
    n=$(basename "$m" .h)
    total=$((total + 1))
    if ! pcon_run "$m" "$D/mutants/$n" > "$D/mutants/$n.log" 2>&1 && grep -a -q '^FAILED line' "$D/mutants/$n.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED line' "$D/mutants/$n.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n: $(tail -n 1 "$D/mutants/$n.log")" >> "$L"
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
  for m in "$D"/mutants/*.h; do
    [ -e "$m" ] || continue
    n=$(basename "$m" .h)
    total=$((total + 1))
    if ! pcon_run "$m" "$D/mutants/$n" $C > "$D/mutants/$n.log" 2>&1 && grep -a -q '^FAILED line' "$D/mutants/$n.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED line' "$D/mutants/$n.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n: $(tail -n 1 "$D/mutants/$n.log")" >> "$L"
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
    '*/drivers/gpu/drm/amd/display/dc/link/protocols/link_dp_capability.c'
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
  for n in $($RG_PY "$HERE/pcon_id_src.py" mutants); do
    total=$((total + 1))
    $RG_PY "$HERE/pcon_id_src.py" check "$S" "$n" > "$RG_W/tmp/pconid-$n.log" 2>&1
    x=$?
    [ $x != 2 ] && made=$((made + 1))
    if [ $x = 1 ] && grep -a -q '^FAILED ' "$RG_W/tmp/pconid-$n.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$RG_W/tmp/pconid-$n.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(grep -a -m1 '^MUTANT' "$RG_W/tmp/pconid-$n.log") $(tail -n 1 "$RG_W/tmp/pconid-$n.log")" >> "$L"
    fi
  done
  if [ "$total" -ge 13 ] && [ "$made" = "$total" ] && [ "$caught" = "$total" ]; then
    rg_item pconid.mutants PASSED "$caught of $total mutants caught by a rule: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item pconid.mutants FAILED "made $made of $total, caught $caught; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S"
}

stage_lspconls() {
  local T=$RG_W/le-ls S=$RG_W/src-ls L ver sha name tb f n x total=0 made=0 caught=0 missed=
  local files="intel_audio intel_ddi intel_dp intel_hdmi intel_lspcon" globs=
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item lspconls FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  read -r ver sha name < <($RG_PY "$HERE/dcn_packets.py" recipe "$T/packages/linux/package.mk")
  [ -n "$ver" ] && [ ${#sha} = 64 ] && [ -n "$name" ] || { rg_item lspconls FAILED "no version or hash of linux at $REGRESS_LE_REF"; return 1; }
  tb=$(rg_source linux "$name") || { rg_item lspconls FAILED "no $name in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { rg_item lspconls FAILED "sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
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
  for n in $($RG_PY "$HERE/lspcon_ls_src.py" mutants); do
    total=$((total + 1))
    $RG_PY "$HERE/lspcon_ls_src.py" check "$S" "$n" > "$RG_W/tmp/lspconls-$n.log" 2>&1
    x=$?
    [ $x != 2 ] && made=$((made + 1))
    if [ $x = 1 ] && grep -a -q '^FAILED ' "$RG_W/tmp/lspconls-$n.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$RG_W/tmp/lspconls-$n.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(grep -a -m1 '^MUTANT' "$RG_W/tmp/lspconls-$n.log") $(tail -n 1 "$RG_W/tmp/lspconls-$n.log")" >> "$L"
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
  for n in $($RG_PY "$HERE/dp_hdr_src.py" mutants); do
    total=$((total + 1))
    $RG_PY "$HERE/dp_hdr_src.py" check "$S" "$n" > "$RG_W/tmp/dphdr-$n.log" 2>&1
    x=$?
    [ $x != 2 ] && made=$((made + 1))
    if [ $x = 1 ] && grep -a -q '^FAILED ' "$RG_W/tmp/dphdr-$n.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED ' "$RG_W/tmp/dphdr-$n.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n (exit $x): $(grep -a -m1 '^MUTANT' "$RG_W/tmp/dphdr-$n.log") $(tail -n 1 "$RG_W/tmp/dphdr-$n.log")" >> "$L"
    fi
  done
  if [ "$total" -ge 57 ] && [ "$made" = "$total" ] && [ "$caught" = "$total" ]; then
    rg_item dphdr.mutants PASSED "$caught of $total mutants caught by a rule: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item dphdr.mutants FAILED "made $made of $total, caught $caught; not caught:${missed:- none}; $(grep -a '^NOT CAUGHT' "$L" | head -n 3 | tr '\n' ';')"
  fi
  rg_rm "$T" "$S"
}

stage_dcetunnel() {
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
  for m in $($RG_PY "$X/mutate.py" --list); do
    total=$((total + 1))
    rg_rm "$D/mut" "$D/out-mut"
    cp -a "$D/new" "$D/mut"
    if ! $RG_PY "$X/mutate.py" "$D/mut" "$m" > /dev/null 2>> "$L"; then
      echo "NOT APPLIED $m" >> "$L"; missed="$missed $m"; continue
    fi
    if ! bash "$X/build.sh" "$D/mut" "$D/out-mut" new "$D/shim" > "$D/build-mut.txt" 2>&1; then
      echo "NOT BUILT $m: $(tail -n 1 "$D/build-mut.txt")" >> "$L"; missed="$missed $m"; continue
    fi
    by=""
    ASAN_OPTIONS=detect_leaks=0 "$D/out-mut/t" normal "$D/out-mut/normal.log" > /dev/null 2>&1 || by="$by normal-run"
    cmp -s "$D/out-base/normal.log" "$D/out-mut/normal.log" || by="$by normal-writes"
    ASAN_OPTIONS=detect_leaks=0 "$D/out-mut/t" tunnel > "$D/tunnel-mut.txt" 2>&1 ||
      by="$by tunnel($(grep -a -c '^FAIL' "$D/tunnel-mut.txt") failures)"
    if [ -n "$by" ]; then
      caught=$((caught + 1)); echo "caught $m:$by" >> "$L"
    else
      missed="$missed $m"; echo "NOT CAUGHT $m" >> "$L"
    fi
  done
  if [ "$total" -ge 99 ] && [ "$caught" = "$total" ]; then
    rg_item dcetunnel.mutants PASSED "$caught of $total mutations caught"
  else
    rg_item dcetunnel.mutants FAILED "$caught of $total mutations caught; not caught:${missed:- none}"
  fi
  rg_rm "$T" "$D"
}

# seal_run <header> <exe>: the test of the rules of the seal built against a header (a shim of linux/types.h), and run
seal_run() {
  local inc=$RG_W/seal/inc
  mkdir -p "$inc/linux" || return 1
  printf '#include <stdbool.h>\n#include <stddef.h>\n#include <stdint.h>\ntypedef uint8_t u8;\ntypedef uint16_t u16;\ntypedef uint32_t u32;\ntypedef uint64_t u64;\n' > "$inc/linux/types.h"
  gcc -std=gnu11 -O0 -Wall -Wextra -Werror -Wno-unused-parameter -include linux/types.h -I"$inc" "-DRULES_H=\"$1\"" \
    -o "$2" "$HERE/seal_rules_test.c" && "$2"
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
  for m in "$D"/mutants/*.h; do
    [ -e "$m" ] || continue
    n=$(basename "$m" .h)
    total=$((total + 1))
    if ! seal_run "$m" "$D/mutants/$n" > "$D/mutants/$n.log" 2>&1 && grep -a -q '^FAILED line' "$D/mutants/$n.log"; then
      caught=$((caught + 1))
      echo "caught $n: $(grep -a -m1 '^FAILED line' "$D/mutants/$n.log")" >> "$L"
    else
      missed="$missed $n"
      echo "NOT CAUGHT $n: $(tail -n 1 "$D/mutants/$n.log")" >> "$L"
    fi
  done
  if [ "$(rg_exit "$L")" = 0 ] && [ "$made" -ge 29 ] && [ "$total" = "$made" ] && [ "$caught" = "$total" ]; then
    rg_item sealrules.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item sealrules.mutants FAILED "exit $(rg_exit "$L"); made $made, built $total, caught $caught; not caught:${missed:- none}; $(grep -a '^MUTANT' "$L" | tr '\n' ';')"
  fi
  rg_rm "$T" "$D"
}

rg_main "dcnhdr10plus pconpolicy pconcommon pconid lspconls dphdr dcetunnel sealrules" "$@"
