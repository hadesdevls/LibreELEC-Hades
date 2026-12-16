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
#                its key, what the kernel log says of it), built the same way, failing exactly its number of checks
#                of DCE
# The scripts of the diagnostics are checked in the group boot (notreturned, sleepreport, wake, logfilter, netaccess).
# usage: run-hades-diag.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Writes only under $REGRESS_WORK/hades-diag.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init hades-diag
S=packages/sysutils/hades-diag/src
CF="-std=gnu11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all"

stage_outputcheck() {
  local T=$RG_W/tree O=$RG_W/outputcheck L v m n
  rg_le_tree "$T" $S
  [ -f "$T/$S/output-check-test.c" ] || { rg_item output-check FAILED "no $S/output-check-test.c at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$O"
  L=$RG_W/logs/output-check.build.log
  if ! rg_log "$L" gcc $CF -Wall -Wextra -Werror -I"$T/$S" -o "$O/t" "$T/$S/output-check-test.c" "$T/$S/output-check-analysis.c" -lm; then
    rg_item output-check FAILED "not built: $(rg_last "$L")"; return 1
  fi
  L=$RG_W/logs/output-check.log
  rg_log "$L" "$O/t"
  v=$(rg_pass "$L" '^[0-9]+ checks, 0 failures$')
  rg_item output-check "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $($RG_PY "$HERE/output_check_mutants.py" --list); do
    cp "$T/$S/output-check-analysis.c" "$O/a.c"
    if ! $RG_PY "$HERE/output_check_mutants.py" "$O/a.c" "$m" > "$O/$m.edit.log" 2>&1; then
      rg_item output-check.mut.$m FAILED "not applied: $(tail -n 1 "$O/$m.edit.log")"; continue
    fi
    if ! gcc $CF -w -I"$T/$S" -o "$O/m" "$T/$S/output-check-test.c" "$O/a.c" -lm > "$O/$m.build.log" 2>&1; then
      rg_item output-check.mut.$m FAILED "not built: $(tail -n 1 "$O/$m.build.log")"; continue
    fi
    L=$RG_W/logs/output-check.mut.$m.log
    rg_log "$L" "$O/m"
    n=$($RG_PY "$HERE/output_check_mutants.py" --count "$m")
    v=$(rg_fails "$L" "$n" '^FAIL [^ ]+: dce')
    rg_item output-check.mut.$m "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 -E '^FAIL [^ ]+: dce' "$L" | sed 's/^FAIL [^ ]*: //' | cut -c1-120)"
  done
  rg_rm "$T" "$O"
}

rg_main "outputcheck" "$@"
