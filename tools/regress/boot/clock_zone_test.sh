#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of zone_hint() of clock-measure (packages/sysutils/busybox/scripts): the time zone left at UTC on a computer
# whose clock keeps local time, as Windows keeps it, said in /run/hades/clock-zone for the LibreELEC settings add-on.
# The rule: the time zone has an offset of 0 in January and in July, and the clock is off the time from the internet by
# a whole number of quarter hours, not 0, within 30 s, and by 14 h at most. clock-measure runs with the busybox of a
# system, its paths (the storage, /etc/adjtime, the clock of the computer, the flags of the time synchronised, /run)
# moved into a folder, time zones given as POSIX TZ strings (no zoneinfo needed), and a fake sync: the sync of busybox
# without an argument would flush every file system of the machine that runs the test.
#
# Usage: clock_zone_test.sh <busybox> <clock-measure>
# Then each of its mutations (a copy of clock-measure with one rule taken out) must fail at least one check: "mutation
# Mn caught". Exit 0 when every check passes and every mutation is caught, 1 otherwise, 2 when the test could not run.
set -u
BBI=${1:-}; CM=${2:-}
[ -x "$BBI" ] && [ -f "$CM" ] || { echo "usage: $0 <busybox> <clock-measure>"; exit 2; }
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
mkdir -p "$T/bb"
for a in $($BBI --list); do ln -s "$BBI" "$T/bb/$a"; done
rm -f "$T/bb/sync"
cat > "$T/bb/sync" <<EOF
#!$T/bb/sh
echo "sync \$*" >> "$T/syncs"
EOF
chmod +x "$T/bb/sync"

moved() {
  sed -e "s#^CACHE=/storage/.cache#CACHE=$T/cache#" -e "s#/etc/adjtime#$T/adjtime#g" \
      -e "s#^RTC=.*#RTC=$T/rtc#" -e "s#^CHANGED=.*#CHANGED=$T/run/clock-changed#" \
      -e "s#^ZONE_HINT=.*#ZONE_HINT=$T/run/hades/clock-zone#" \
      -e "s#^SYNCED_CONNMAN=.*#SYNCED_CONNMAN=$T/synced#" -e "s#^SYNCED_TIMESYNCD=.*#SYNCED_TIMESYNCD=$T/none#" "$1" > "$2"
}

UTC=UTC0
# Madrid (+1, +2 in summer), London (0 in January, +1 in July), and a zone at 0 in July and +1 in January
MADRID='CET-1CEST,M3.5.0,M10.5.0/3'
LONDON='GMT0BST,M3.5.0/1,M10.5.0'
SOUTH='AAA0BBB-1,M10.1.0,M3.5.0'
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1"; echo "     got:  $2"; echo "     want: $3"; fi; }
now() { date +%s; }
# a start of clock-measure: <TZ> <difference of the clock in seconds> [unsynced]; then what /run/hades/clock-zone
# holds (its first line), or "none"
cm() {
  rm -rf "$T/cache" "$T/run" "$T/out"; mkdir -p "$T/cache" "$T/run"
  printf '0.0 0 0\n0\nLOCAL\n' > "$T/adjtime"
  if [ "${3:-}" = unsynced ]; then rm -f "$T/synced"; else : > "$T/synced"; fi
  echo $(($(now) + $2)) > "$T/rtc"
  env -i PATH="$T/bb" TZ="$1" "$T/bb/sh" "$T/cm.sh" > "$T/out" 2>&1
  hint
}
hint() { if [ -f "$T/run/hades/clock-zone" ]; then sed -n 1p "$T/run/hades/clock-zone"; else echo none; fi; }
# the first line, within the second or two that the test takes between writing the clock and reading it
near() { case "$1" in none) echo none ;; *[!0-9-]*|'') echo "$1" ;; *) echo $(( ($1 - $2) * ($1 - $2) <= 4 )) ;; esac; }

suite() {
  moved "$CM" "$T/cm.sh"
  check "1 UTC, the clock 1 h ahead (Windows in UTC+1): said, with the difference" "$(near "$(cm $UTC 3600)" 3600)" 1
  check "1 and said in the journal" "$(grep -c 'the time zone is UTC all the year' "$T/out")" 1
  check "2 UTC, the clock 7 min ahead (drift, not an offset of a time zone): not said" "$(cm $UTC 420)" none
  check "3 UTC, the clock right: not said" "$(cm $UTC 0)" none
  check "4 Madrid, the clock 1 h ahead (its own local time): not said" "$(cm "$MADRID" 3600)" none
  check "5 UTC, the clock 5 h behind (UTC-5): said" "$(near "$(cm $UTC -18000)" -18000)" 1
  check "6 UTC, the clock 5 h 30 min ahead (UTC+5:30): said" "$(near "$(cm $UTC 19800)" 19800)" 1
  check "7 UTC, 1 h and 20 s ahead: within 30 s of a quarter hour, said" "$(near "$(cm $UTC 3620)" 3620)" 1
  check "8 UTC, 1 h and 45 s ahead: not within 30 s of a quarter hour, not said" "$(cm $UTC 3645)" none
  check "9 UTC, 15 h ahead: beyond any time zone, not said" "$(cm $UTC 54000)" none
  check "10 London (0 in January, +1 in July), 1 h ahead: a zone set, not said" "$(cm "$LONDON" 3600)" none
  check "11 a zone at 0 in July and +1 in January, 1 h ahead: a zone set, not said" "$(cm "$SOUTH" 3600)" none
  check "12 UTC, 1 h ahead, the time not from the internet: not measured, not said" "$(cm $UTC 3600 unsynced)" none
  # 13: one start says it, the next with the clock right takes it away (the file of /run is kept between the two here)
  moved "$CM" "$T/cm.sh"
  rm -rf "$T/cache" "$T/run"; mkdir -p "$T/cache" "$T/run/hades"; echo 3600 > "$T/run/hades/clock-zone"
  printf '0.0 0 0\n0\nLOCAL\n' > "$T/adjtime"; : > "$T/synced"; echo "$(now)" > "$T/rtc"
  env -i PATH="$T/bb" TZ=$UTC "$T/bb/sh" "$T/cm.sh" > "$T/out" 2>&1
  check "13 said before, the clock right now: taken away" "$(hint)" none
  check "14 the clock found right was kept, with the fake sync of the test (not the global one)" "$( [ -s "$T/syncs" ] && echo faked)" faked
}

suite
echo "clock-zone: $ok checks passed, $bad failed"
total=$bad

mutate() { # <name> <sed expression>
  local name=$1 expr=$2 keep=$CM f b
  f=$T/mut-$name; cp "$CM" "$f"
  sed -i "$expr" "$f"
  if cmp -s "$f" "$CM"; then echo "MUTATION $name NOT APPLIED"; total=$((total + 1)); return; fi
  CM=$f; ok=0; bad=0
  suite > "$T/mut.log" 2>&1
  b=$bad; CM=$keep
  if [ $b -gt 0 ]; then echo "mutation $name caught ($b checks failed: $(grep '^FAIL' "$T/mut.log" | cut -c6- | tr '\n' ';'))"; else echo "MUTATION $name SURVIVED"; total=$((total + 1)); fi
  JUDGED=$((JUDGED + 1))
}
JUDGED=0
mutate M1 's/  \[ \$k -ne 0 \] && \[ \${r#-} -le \$ZONE_MARGIN \] || return 0/  [ ${r#-} -le $ZONE_MARGIN ] || return 0/'
mutate M2 's/  \[ \$k -ne 0 \] && \[ \${r#-} -le \$ZONE_MARGIN \] || return 0/  [ $k -ne 0 ] || return 0/'
mutate M3 's/  \[ "\$a" -le \$ZONE_LIMIT \] || return 0/  true/'
mutate M4 's/  \[ "\$(seconds "\$jan")" = 0 \] && \[ "\$(seconds "\$jul")" = 0 \] || return 0/  [ "$(seconds "$jan")" = 0 ] || return 0/'
mutate M5 's/  \[ "\$(seconds "\$jan")" = 0 \] && \[ "\$(seconds "\$jul")" = 0 \] || return 0/  [ "$(seconds "$jul")" = 0 ] || return 0/'
mutate M6 's/^zone_hint$/true/'
[ $JUDGED = 6 ] || { echo "FAIL only $JUDGED of 6 mutations were judged"; total=$((total + 1)); }
[ $total = 0 ] && { echo "CLOCK-ZONE TEST PASSED"; exit 0; }
echo "CLOCK-ZONE TEST FAILED"; exit 1
