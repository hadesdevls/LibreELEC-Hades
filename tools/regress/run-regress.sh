#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-regress.sh: the host regression of tools/regress, each group once: tools/regress/<group>/run-<group>.sh all,
# several groups side by side, each one in a memory scope of its own, at the lowest priority.
# usage: run-regress.sh [<group>...]       (default: every group of REGRESS_GROUPS below, the longest first)
#        run-regress.sh summary             (the summary of the last run; exit 0 only when it says PASSED)
# Settings (environment), besides those of lib/regress.sh that the groups read:
#   REGRESS_LANES   how many groups run at once (default 3)
#   REGRESS_MEM     the memory scope of each group (default 5G): systemd-run --user --scope with MemoryMax and no
#                   swap. Without a user systemd the groups run without that cap, and the summary says so.
# Output: $REGRESS_WORK/<group>/logs/run.log and verdict.txt for each group; $REGRESS_WORK/summary.txt, one line per
# group (verdict, items, seconds, peak memory of its scope), and "REGRESS-ALL PASSED|FAILED", which is PASSED only
# when every group passed: a verdict PASSED that this run wrote (what an earlier run left of a group's result is taken
# away before it starts) and a runner that ended with status 0. Exit 0 only then. A list of groups that is empty or
# names a group twice is no run.
set -uo pipefail
export LC_ALL=C TZ=UTC
HERE=$(cd "$(dirname "$0")" && pwd)
: "${REGRESS_WORK:?set REGRESS_WORK to a work folder}"
# the groups, the longest first (measured: see README.md)
REGRESS_GROUPS=${REGRESS_GROUPS:-"dvbridge-render dvbridge-meta fel kodi-host ffmpeg boot playerinfo nvkms bdj linux update installer hades-skin hades-web hades-meter python patches harden hades-diag system"}
LANES=${REGRESS_LANES:-3}
MEM=${REGRESS_MEM:-5G}
S=$REGRESS_WORK/summary.txt

summary() {
  local g v=PASSED d line verdict count
  for g in $GROUPS_RUN; do
    d=$REGRESS_WORK/$g/logs
    line=$(cat "$d/lane.txt" 2> /dev/null) || line="$g: no result"
    printf '%s\n' "$line"
    verdict=$(cat "$d/verdict.txt" 2> /dev/null) || verdict=
    count=$(sed -nE 's/^REGRESS-DONE ([1-9][0-9]*) items, \1 passed, 0 failed, 0 not run$/\1/p' <<< "$verdict")
    [[ $count =~ ^[1-9][0-9]*$ ]] &&
      [ "$verdict" = "REGRESS-DONE $count items, $count passed, 0 failed, 0 not run
REGRESS-VERDICT PASSED" ] &&
      [[ $line != *$'\n'* && $line = "$g: REGRESS-VERDICT PASSED; $count items, $count passed, 0 failed, 0 not run; exit 0 after "* ]] &&
      [ "$(cat "$d/lane.rc" 2> /dev/null)" = 0 ] || v=FAILED
  done
  echo "REGRESS-ALL $v ($(echo $GROUPS_RUN | wc -w) groups)"
  [ "$v" = PASSED ]
}
# groups_ok <group>...: a list to run, each group once
groups_ok() {
  local twice g
  for g in "$@"; do
    [[ $g =~ ^[a-zA-Z0-9][a-zA-Z0-9_-]*$ ]] || { echo "invalid group: $g"; return 1; }
  done
  [ $# -gt 0 ] || { echo "no group to run"; return 1; }
  twice=$(printf '%s\n' "$@" | sort | uniq -d | tr '\n' ' ')
  [ -z "$twice" ] || { echo "a group named twice: $twice"; return 1; }
}

if [ "${1:-}" = summary ]; then
  if [ -f "$S.lock" ]; then
    exec 7<"$S.lock" || exit 2
    flock -sn 7 || { echo "run still in progress"; exit 1; }
  fi
  # Rebuild every verdict from completed lanes. A cached PASSED line is never enough.
  GROUPS_RUN=${REGRESS_LAST_GROUPS:-}
  if [ -z "$GROUPS_RUN" ]; then
    if [ -f "$S.groups" ]; then
      GROUPS_RUN=$(cat "$S.groups") || exit 2
    elif [ -f "$S" ]; then
      GROUPS_RUN=$(sed -nE 's/^([a-zA-Z0-9_-]+): .*/\1/p' "$S") || exit 2
    else
      GROUPS_RUN=$REGRESS_GROUPS
    fi
  fi
  set -f
  # shellcheck disable=SC2086
  groups_ok $GROUPS_RUN || exit 2
  rc=0
  out=$(summary) || rc=$?
  if [ -f "$S.groups" ] && [ ! -f "$S" ]; then echo "missing final summary"; exit 1; fi
  if [ -f "$S" ] && ! cmp -s "$S" - <<< "$out"; then echo "summary does not match the lanes"; exit 1; fi
  printf '%s\n' "$out"
  exit "$rc"
fi
[[ $LANES =~ ^[1-9][0-9]{0,3}$ ]] || { echo "invalid REGRESS_LANES: $LANES"; exit 2; }
set -f
GROUPS_RUN=${*:-$REGRESS_GROUPS}
# shellcheck disable=SC2086
groups_ok $GROUPS_RUN || exit 2
set +f
# a group's runner: <folder>/run-<group>.sh (a folder may hold the runners of several groups)
runner() { ls "$HERE"/*/run-"$1".sh 2> /dev/null | head -n 1; }
for g in $GROUPS_RUN; do
  [ -n "$(runner "$g")" ] || { echo "no group $g (no $HERE/*/run-$g.sh)"; exit 2; }
done
mkdir -p "$REGRESS_WORK" || exit 2
exec 7>"$S.lock" || exit 2
flock -n 7 || { echo "another run is using $REGRESS_WORK"; exit 2; }
# what an earlier run left of the result of each group, and its summary: never read as this run's
printf '%s\n' "$GROUPS_RUN" > "$S.groups" || exit 2
rm -f "$S" || exit 2
for g in $GROUPS_RUN; do
  rm -f "$REGRESS_WORK/$g/logs/verdict.txt" "$REGRESS_WORK/$g/logs/lane.txt" "$REGRESS_WORK/$g/logs/lane.rc" \
    "$REGRESS_WORK/$g/logs/memory-peak.txt" || exit 2
done
CAP=1
systemd-run --user --scope -q -p MemoryMax="$MEM" -p MemorySwapMax=0 true 2> /dev/null || CAP=0
[ $CAP = 1 ] || echo "NOTE: no user systemd: the groups run without a memory cap"
echo "run-regress.sh: $(echo $GROUPS_RUN | wc -w) groups, $LANES at once, memory scope $([ $CAP = 1 ] && echo "$MEM each" || echo none), $(date -u +%FT%TZ)"

lane() { # <group>: its runner in its scope; then its line
  local g=$1 t0 rc
  t0=$(date +%s)
  mkdir -p "$REGRESS_WORK/$g/logs"
  if [ $CAP = 1 ]; then
    systemd-run --user --scope -q -p MemoryMax="$MEM" -p MemorySwapMax=0 \
      nice -n 19 bash "$HERE/lib/lane.sh" "$(runner "$g")" "$REGRESS_WORK/$g/logs" < /dev/null
  else
    nice -n 19 bash "$HERE/lib/lane.sh" "$(runner "$g")" "$REGRESS_WORK/$g/logs" < /dev/null
  fi
  rc=$?
  echo $rc > "$REGRESS_WORK/$g/logs/lane.rc"
  echo "$g: $(grep -m1 '^REGRESS-VERDICT' "$REGRESS_WORK/$g/logs/verdict.txt" 2> /dev/null || echo 'no verdict'); $(grep -m1 '^REGRESS-DONE' "$REGRESS_WORK/$g/logs/verdict.txt" 2> /dev/null | cut -c14-); exit $rc after $(( $(date +%s) - t0 )) s; peak memory $(cat "$REGRESS_WORK/$g/logs/memory-peak.txt" 2> /dev/null || echo 'not measured')" \
    > "$REGRESS_WORK/$g/logs/lane.txt"
  cat "$REGRESS_WORK/$g/logs/lane.txt"
}
for g in $GROUPS_RUN; do
  while [ "$(jobs -r | wc -l)" -ge "$LANES" ]; do wait -n; done
  echo "group $g: started $(date -u +%T)"
  lane "$g" &
done
wait
summary | tee "$S"
