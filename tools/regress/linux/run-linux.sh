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
# usage: run-linux.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Needs REGRESS_SOURCES (linux/linux-default-<version>.tar.gz). Writes only under $REGRESS_WORK/linux.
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
  local T=$RG_W/le S=$RG_W/src M=$RG_W/mutant ver sha tb L n
  rg_le_tree "$T" packages/linux projects/Generic/patches/linux || { rg_item dcnhdr10plus FAILED "no recipe at $REGRESS_LE_REF"; return 1; }
  read -r ver sha < <($RG_PY "$HERE/dcn_packets.py" recipe "$T/packages/linux/package.mk")
  [ -n "$ver" ] && [ ${#sha} = 64 ] || { rg_item dcnhdr10plus FAILED "no version or hash of linux at $REGRESS_LE_REF"; return 1; }
  tb=$(rg_source linux "linux-default-$ver.tar.gz") || { rg_item dcnhdr10plus FAILED "no linux-default-$ver.tar.gz in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { rg_item dcnhdr10plus FAILED "sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
  rg_fresh "$S" "$M"
  tar -xzf "$tb" --strip-components=1 -C "$S" --wildcards '*/drivers/gpu/drm/amd/display/dc/dio/*' \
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

rg_main "dcnhdr10plus" "$@"
