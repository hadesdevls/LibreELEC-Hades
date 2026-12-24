#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-hades-diag.sh: the diagnostics of a start (packages/sysutils/hades-diag) on the build host:
#   outputcheck  the check of the output for Dolby Vision (hades-output-check): its analysis (src/output-check-analysis.c)
#                with its host test (src/output-check-test.c: the test pictures, the judgement of the CRCs of modelled
#                pipes and CRCs, the function of each component, the form of the report, the input path of AMD's DCE),
#                built with the address and undefined behaviour sanitizers and -Werror, every check passed; and each
#                mutant of output_check_mutants.py (the choice of the input path of DCE, the report that holds it,
#                its key and how often it is tried, what the kernel log says of it, the displays that take Dolby
#                Vision), built the same way, failing exactly its number of checks
#                of DCE
# The scripts of the diagnostics are checked in the group boot (notreturned, codecs, sleepreport, wake, logfilter,
# netaccess).
# usage: run-hades-diag.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Writes only under $REGRESS_WORK/hades-diag.
# REGRESS_DIAG_JOBS: independent negative tests in flight (1 to 8, default 1, capped by REGRESS_JOBS).
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init hades-diag
S=packages/sysutils/hades-diag/src
CF="-std=gnu11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all"

stage_outputcheck() {
  local T=$RG_W/tree O=$RG_W/outputcheck L v
  rg_le_tree "$T" $S
  [ -f "$T/$S/output-check-test.c" ] || { rg_item output-check FAILED "no $S/output-check-test.c at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$O"
  L=$RG_W/logs/output-check.build.log
  # Only the analysis source changes. Keep the test object local to this run.
  if ! rg_log "$O/test.log" gcc $CF -Wall -Wextra -Werror -I"$T/$S" -c "$T/$S/output-check-test.c" -o "$O/test.o"; then
    rg_item output-check FAILED "test not built: $(rg_last "$O/test.log")"; return 1
  fi
  if ! rg_log "$L" gcc $CF -Wall -Wextra -Werror -I"$T/$S" -o "$O/t" "$O/test.o" "$T/$S/output-check-analysis.c" -lm; then
    rg_item output-check FAILED "not built: $(rg_last "$L")"; return 1
  fi
  L=$RG_W/logs/output-check.log
  rg_log "$L" "$O/t"
  v=$(rg_pass "$L" '^[0-9]+ checks, 0 failures$')
  rg_item output-check "$(rg_say "$v")" "$(rg_rest "$v")"
  local names jobs=${REGRESS_DIAG_JOBS:-1} m pid failures=0
  local -a mutants=() active=()
  [[ $jobs =~ ^[1-8]$ && $RG_JOBS =~ ^[1-9][0-9]*$ ]] || rg_fail "invalid job count"
  if (( jobs > RG_JOBS )); then jobs=$RG_JOBS; fi
  names=$($RG_PY "$HERE/output_check_mutants.py" --list) &&
    [[ $names =~ ^[a-z0-9-]+(\ [a-z0-9-]+)*$ ]] || rg_fail "invalid output check list"
  read -r -a mutants <<< "$names"
  [ "$(printf '%s\n' "${mutants[@]}" | sort -u | wc -l)" = "${#mutants[@]}" ] ||
    rg_fail "duplicate output check"
  for m in "${mutants[@]}"; do
    if (( ${#active[@]} == jobs )); then
      wait "${active[0]}" || failures=1
      active=("${active[@]:1}")
    fi
    output_mutant "$m" "$T/$S" "$O/$m" >"$O/$m.item" 2>&1 &
    active+=("$!")
  done
  for pid in "${active[@]}"; do wait "$pid" || failures=1; done
  for m in "${mutants[@]}"; do
    cat "$O/$m.item" || failures=1
    [[ $(<"$O/$m.item") = "REGRESS-ITEM $RG_GROUP/output-check.mut.$m: PASSED | "* ]] || failures=1
  done
  [ "$failures" = 0 ] || rg_fail "output check worker failed"
  rg_rm "$T" "$O"
}

# Never share editable sources or the test executable between workers.
output_mutant() {
  local m=$1 src=$2 dir=$3 n v L=$RG_W/logs/output-check.mut.$1.log
  mkdir "$dir" && cp "$src/output-check-analysis.c" "$dir/a.c" || return 1
  if ! $RG_PY "$HERE/output_check_mutants.py" "$dir/a.c" "$m" >"$dir/edit.log" 2>&1; then
    rg_item "output-check.mut.$m" FAILED "not applied: $(tail -n 1 "$dir/edit.log")"
    return 1
  fi
  if ! gcc $CF -w -I"$src" -o "$dir/m" "$O/test.o" "$dir/a.c" -lm >"$dir/build.log" 2>&1; then
    rg_item "output-check.mut.$m" FAILED "not built: $(tail -n 1 "$dir/build.log")"
    return 1
  fi
  rg_log "$L" "$dir/m"
  n=$($RG_PY "$HERE/output_check_mutants.py" --count "$m") &&
    [[ $n =~ ^[1-9][0-9]*$ ]] || return 1
  v=$(rg_fails "$L" "$n" '^FAIL' '^FAIL [^ ]+: (dce|edid)')
  rg_item "output-check.mut.$m" "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^FAIL [^ ]+: (dce|edid)' "$L" | sed 's/^FAIL [^ ]*: //' | cut -c1-120)"
  [ "$(rg_say "$v")" = PASSED ]
}

rg_main "outputcheck" "$@"
