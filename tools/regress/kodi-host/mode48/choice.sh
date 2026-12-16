#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (2.0): the choice test of "Try 48 Hz on this display" (mode48_choice.cpp):
#   choice.sh <before.txt> <dir> <kodi tree>
# before.txt: the choices of the grid by the code before the setting (its build, "before", made once for the stage);
# <dir>: the build of the tree's code ("now"). The choices of the grid with the setting off, from the start and after
# every mode that it makes was made, must be those before it, line for line; then the tree's with the setting on, and
# the question.
BEFORE=$1
D=$2
T=$3
fail=0
if [ ! -s "$BEFORE" ]; then
  echo "FAIL: no choices of the code before the setting ($BEFORE)"
  exit 1
fi
for run in off off-made; do
  "$D/t" "$T" $run "$D/$run.txt" || fail=1
  if [ ! -s "$D/$run.txt" ]; then
    echo "FAIL: $run: no choices to compare"
    fail=1
  elif ! cmp -s "$BEFORE" "$D/$run.txt"; then
    n=$(diff "$BEFORE" "$D/$run.txt" | grep -c '^<')
    first=$(diff "$BEFORE" "$D/$run.txt" | grep -m 2 -e '^<' -e '^>' | tr '\n' ' ' | cut -c1-400)
    echo "FAIL: $run: $n of $(wc -l < "$BEFORE") choices are not as before the setting: $first"
    fail=1
  else
    echo "$run: $(wc -l < "$BEFORE") choices, each as before the setting: the mode, what was kept as a whole-number" \
      "multiple, VRR, how often the modes, their clocks and each setting were read, and the whole log"
  fi
  [ $fail = 0 ] || break # (the first run that fails is enough: the next ones are not run)
done
for run in on-none on-kept on-refused on-unknown flow; do
  [ $fail = 0 ] || break
  "$D/t" "$T" $run || fail=1
done
if [ $fail = 0 ]; then
  echo "ALL PASSED: the setting off, as before it, also after the modes that it makes were made; on, as its rules" \
    "give, from the choices of Kodi"
else
  exit 1
fi
