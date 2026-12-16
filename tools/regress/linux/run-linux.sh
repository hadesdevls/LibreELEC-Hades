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
#           (pcon_common_test.c) of the route to the HDMI sink, the verdict, the list of converters, the 16 bytes of
#           DVBRIDGE_DV_CONVERTER_ID, the refusals through a converter and the InfoFrame SDP. And the other way: each
#           mutant of MUTANTS_COMMON in pcon_policy.py, caught by a check.
#   lspconls  Dolby Vision through the level-shifter mode of the LSPCON of the board, an MCDP2800, on i915 (linux-9834,
#           9835): the five files of i915 that it changes, unpacked from the archive of the recipe with what every
#           patch of the recipe changes in them (in the order of scripts/unpack, with -F0), and the rules of
#           lspcon_ls_src.py on them: where the driver switches the chip and reads each switch back, what it does when
#           a switch or a detection finds something wrong, and what keeps away from the chip's native AUX while it is
#           in that mode. And the other way: each mutant of lspcon_ls_src.py made in them, caught by a rule.
# usage: run-linux.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Needs REGRESS_SOURCES (linux/linux-default-<version>.tar.gz) for dcnhdr10plus and lspconls; pconpolicy and pconcommon need
# only the recipe and a C compiler. Writes only under $REGRESS_WORK/linux.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init linux
L60=dio/dcn60/dcn60_dio_stream_encoder.c

# packets <source> [<file>]: the patches of the recipe on a source (but their part for <file>), then the functions
packets() {
  RG_TREE=$RG_W/le $RG_PY "$HERE/dcn_packets.py" patch "$@" && $RG_PY "$HERE/dcn_packets.py" sweep "$1"
}

stage_dcnhdr10plus() {
  local T=$RG_W/le S=$RG_W/src M=$RG_W/mutant ver sha name tb L n
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item dcnhdr10plus FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  read -r ver sha name < <($RG_PY "$HERE/dcn_packets.py" recipe "$T/packages/linux/package.mk")
  [ -n "$ver" ] && [ ${#sha} = 64 ] && [ -n "$name" ] || { rg_item dcnhdr10plus FAILED "no version or hash of linux at $REGRESS_LE_REF"; return 1; }
  tb=$(rg_source linux "$name") || { rg_item dcnhdr10plus FAILED "no $name in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { rg_item dcnhdr10plus FAILED "sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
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
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^pcon policy: [0-9]* checks, 0 failed$' "$L"; then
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
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^pcon common: [0-9]* checks, 0 failed$' "$L"; then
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
  if [ "$(rg_exit "$L")" = 0 ] && [ "$made" -ge 27 ] && [ "$total" = "$made" ] && [ "$caught" = "$total" ]; then
    rg_item pconcommon.mutants PASSED "$caught of $total mutants caught by a check: $(grep -a '^caught ' "$L" | cut -d' ' -f2 | tr -d ':' | tr '\n' ' ')"
  else
    rg_item pconcommon.mutants FAILED "exit $(rg_exit "$L"); made $made, built $total, caught $caught; not caught:${missed:- none}; $(grep -a '^MUTANT' "$L" | tr '\n' ';')"
  fi
  rg_rm "$T" "$D"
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
  if [ "$(rg_exit "$L")" = 0 ] && grep -a -q '^lspcon ls source: [0-9]* rules, 0 failed$' "$L"; then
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

rg_main "dcnhdr10plus pconpolicy pconcommon lspconls" "$@"
