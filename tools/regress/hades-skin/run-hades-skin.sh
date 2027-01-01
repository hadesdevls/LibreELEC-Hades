#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# run-hades-skin.sh: the skin of Hades as an add-on for Kodi as it is published (tools/hades-skin), made from the skin of
# the image, with no Kodi running.
#   tool         the pieces of the tool, each on something small (tool_test.py)
#   made         the add-on: the same twice, byte for byte, and what is in it: its languages, letters, licences and
#                pictures, and nothing that runs (made_test.py)
#   kodi         every condition, label, order, window, control, tag, text, letter, colour and picture that it asks for is in
#                the source of the Kodi of the recipe, as published (tools/hades-skin/check.py)
#   faults       and an add-on with something wrong, one thing at a time, does not pass it
# and each, but kodi, with the mutants of mutants.py, which must fail.
# usage: run-hades-skin.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
#   REGRESS_SKIN_KODI   more commits of Kodi to read, for kodi (default none: the one of the recipe)
# Writes only under $REGRESS_WORK/hades-skin.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init hades-skin
. "$RG_LIB/each.sh"
T=$RG_W/tree # the paths of the LibreELEC tree that make it

prepare() {
  rg_le_tree "$T" tools/hades-skin packages/mediacenter/kodi-theme-Hades packages/mediacenter/kodi/brand packages/mediacenter/kodi/package.mk || return 1
  BASE=$(sed -n 's/^PKG_VERSION="\([0-9a-f]\{40\}\)".*/\1/p' "$T/packages/mediacenter/kodi/package.mk")
  [ -n "$BASE" ] || { echo "the recipe of Kodi says no commit"; return 1; }
  KODI=$(rg_kodi) || return 1
  # (what is made reads the files of the tree under test, and asks git for those of the Kodi that it comes from)
  GIT_DIR=$(git -C "$REGRESS_KODI_GIT" rev-parse --absolute-git-dir) && export GIT_DIR
}

# one <test> <tree> <work>
one() {
  mkdir -p "$3"
  case $1 in
    tool) $RG_PY "$HERE/tool_test.py" "$2/tools/hades-skin" all ;;
    # shellcheck disable=SC2086
    kodi) $RG_PY "$HERE/made_test.py" "$2/tools/hades-skin" "$KODI" "$BASE" "$3" kodi "$BASE" ${REGRESS_SKIN_KODI:-} ;;
    *) $RG_PY "$HERE/made_test.py" "$2/tools/hades-skin" "$KODI" "$BASE" "$3" "$1" ;;
  esac
}

check() {
  local t=$1 L=$RG_W/logs/$1.log m O=$RG_W/$1
  if ! prepare > "$L.build" 2>&1; then
    rg_item "$t" FAILED "no source: $(tail -n 1 "$L.build" | cut -c1-200)"
    return 1
  fi
  rg_log "$L" one "$t" "$T" "$O"
  # shellcheck disable=SC2046
  rg_item "$t" $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  rg_rm "$O"
  rg_each_start
  for m in $($RG_PY "$HERE/mutants.py" list "$t"); do
    rg_each_slot
    (
      L=$RG_W/logs/$t-$m.log
      rg_fresh "$O-mutant.$m"
      cp -r "$T" "$O-mutant.$m/tree"
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$O-mutant.$m/tree" > "$L.build" 2>&1; then
        rg_item "$t.$m" FAILED "the mutant cannot be made: $(tail -n 1 "$L.build" | cut -c1-200)"
        exit 0
      fi
      rg_log "$L" one "$t" "$O-mutant.$m/tree" "$O-mutant.$m/out"
      # shellcheck disable=SC2046
      rg_item "$t.$m" $(rg_fails "$L" - '^FAIL:' "$($RG_PY "$HERE/mutants.py" own "$m")")
      rg_rm "$O-mutant.$m"
    ) > "$RG_EACH_OUT" 2>&1 &
  done
  rg_each_end
}

stage_tool() { check tool; }
stage_made() { check made; }
stage_kodi() { check kodi; }
stage_faults() { check faults; }

rg_main "tool made kodi faults" "$@"
