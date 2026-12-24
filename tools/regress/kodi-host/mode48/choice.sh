#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (2.0): the choice test of "Try 48 Hz on this display" (mode48_choice.cpp):
#   choice.sh <before.txt> <dir> <kodi tree> [jobs] [first scenario for a negative control]
# before.txt: the choices of the grid by the code before the setting (its build, "before", made once for the stage);
# <dir>: the build of the tree's code ("now"). The choices of the grid with the setting off, from the start and after
# every mode that it makes was made, must be those before it, line for line; then the tree's with the setting on, and
# the question.
BEFORE=$1
D=$2
T=$3
jobs=${4:-1}
[[ $jobs =~ ^[1-9][0-9]{0,3}$ ]] || { echo "ERROR: invalid worker count"; exit 2; }
[ -s "$BEFORE" ] || { echo "ERROR: no reference choices ($BEFORE)"; exit 2; }

choice() {
  local run=$1 f=$D/$1.txt n first rc=0
  case $run in
    off|off-made)
      "$D/t" "$T" "$run" "$f" || rc=$?
      [ "$rc" -le 1 ] || return "$rc"
      [ -s "$f" ] || { echo "ERROR: $run: no choices to compare"; return 2; }
      if cmp -s "$BEFORE" "$f"; then
        echo "$run: $(wc -l < "$BEFORE") choices, each as before the setting: the mode, what was kept as a whole-number" \
          "multiple, VRR, how often the modes, their clocks and each setting were read, and the whole log"
      elif [ "$?" = 1 ]; then
        n=$(diff "$BEFORE" "$f" | grep -c '^<')
        first=$(diff "$BEFORE" "$f" | grep -m 2 -e '^<' -e '^>' | tr '\n' ' ' | cut -c1-400)
        echo "FAIL: $run: $n of $(wc -l < "$BEFORE") choices are not as before the setting: $first"
        return 1
      else
        echo "ERROR: $run: cannot compare choices"
        return 2
      fi
      return "$rc" ;;
    *) "$D/t" "$T" "$run" ;;
  esac
}

# Mutants already run concurrently. Use one worker for those and stop at
# the first failure. Only the unmodified tree uses parallel choices.
# A negative control stops at the first rejection. Start with the scenario
# that exercises its edit. A surviving edit must still face every scenario.
first=${5:-off}
case $first in
  off|off-made|on-none|on-kept|on-kept-60|on-refused|on-refused-60|on-unknown|flow) ;;
  *) echo "ERROR: invalid scenario"; exit 2 ;;
esac
if [ -n "${5:-}" ] && [ "$jobs" != 1 ]; then
  echo "ERROR: negative controls use one worker"
  exit 2
fi
runs=("$first")
for run in off off-made on-none on-kept on-kept-60 on-refused on-refused-60 on-unknown flow; do
  if [ "$run" != "$first" ]; then runs+=("$run"); fi
done
# A zero exit with a missing or empty check must never pass.
report() {
  local run=$1
  cat "$D/$run.log" || return 2
  grep -Exq "PASSED $run: ([1-9][0-9]*) of \\1" "$D/$run.log" || {
    echo "ERROR: $run: missing check count"
    return 2
  }
}
if [ "$jobs" = 1 ]; then
  for run in "${runs[@]}"; do
    rc=0
    choice "$run" > "$D/$run.log" 2>&1 || rc=$?
    if [ "$rc" != 0 ]; then
      cat "$D/$run.log" || exit 2
      if [ "$rc" = 1 ] && [ "$run" != "$first" ] && [ -n "${5:-}" ]; then
        echo "ERROR: control failed outside its expected scenario ($first)"
        exit 2
      fi
      if [ "$rc" = 1 ] && [ -n "${5:-}" ]; then echo "MODE48-REJECT $run"; fi
      exit "$rc"
    fi
    report "$run" || exit 2
  done
else
  pids=()
  fail=0
  for i in "${!runs[@]}"; do
    if (( i >= jobs )); then
      wait "${pids[i-jobs]}" || fail=1
    fi
    run=${runs[i]}
    choice "$run" > "$D/$run.log" 2>&1 &
    pids+=("$!")
  done
  for i in "${!runs[@]}"; do
    if (( i + jobs >= ${#runs[@]} )); then
      wait "${pids[i]}" || fail=1
    fi
    report "${runs[i]}" || fail=1
  done
  [ "$fail" = 0 ] || exit 1
fi
echo "ALL PASSED: the setting off, as before it, also after the modes that it makes were made; on, as its rules" \
  "give, from the choices of Kodi"
