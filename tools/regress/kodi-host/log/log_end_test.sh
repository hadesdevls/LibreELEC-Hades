#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of how the log of a Kodi that crashed or was killed ends (kodi.sh, kodi.service and kodi-log-finish of
# packages/mediacenter/kodi): with the last lines that it said, also in the crash report. The busybox of a system runs
# kodi.sh, with its paths in a folder, and stuck_kodi.cpp is Kodi on a disk that stops.
#
# Usage: log_end_test.sh <busybox> <packages/mediacenter/kodi> <Kodi tree> [before]
# "before": kodi.sh and kodi.service without kodi-log-finish, where 8 checks fail. Exit 0 when every check passes, 1
# when one fails, 2 when the test could not run.
set -u
BBI=$(realpath "${1:-}") P=$(realpath "${2:-}") K=$(realpath "${3:-}") HERE=$(cd "$(dirname "$0")" && pwd)
[ -x "$BBI" ] && [ -f "$P/scripts/kodi.sh" ] && [ -d "$K/xbmc" ] || { echo "usage: $0 <busybox> <kodi package> <Kodi tree> [before]"; exit 2; }
T=$(mktemp -d) || exit 2
trap 'rm -rf -- "$T"' EXIT
mkdir -p "$T"/{bb,lib,storage/.kodi/temp,storage/.cache/cores,run/libreelec}
for a in $("$BBI" --list); do ln -s "$BBI" "$T/bb/$a"; done
for f in "kodi.bin $HERE/stuck_kodi.cpp" "kodi-log-finish $P/hades/kodi-log-finish.cpp"; do
  g++ -std=c++20 -O1 -Wall -Wextra -Werror -pthread -I "$K/xbmc" "${f#* }" "$K/xbmc/platform/linux/LogQueue.cpp" -o "$T/lib/${f%% *}" || exit 2
done
sed -e 's#^\. /etc/profile$##' -e "s#/usr/lib/kodi/#$T/lib/#g" -e "s#/storage/#$T/storage/#g" -e "s#/run/libreelec#$T/run/libreelec#" \
    -e "s#/usr/lib/hades-diag/#$T/none/#" -e "s#\. /etc/os-release#NAME=test VERSION=1#" \
    -e 's#@KODI_MAX_RESTARTS@#5#; s#@KODI_MAX_SECONDS@#900#' "$P/scripts/kodi.sh" > "$T/kodi.sh"
sed -n "s#/usr/lib/kodi/#$T/lib/#; s#/storage/#$T/storage/#; s#^ExecStopPost=-\(.*kodi-log-finish .*\)#\1#p" "$P/system.d/kodi.service" > "$T/stop.sh"
[ "${4:-}" != before ] || { sed -i '/kodi-log-finish/d' "$T/kodi.sh"; : > "$T/stop.sh"; }
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1"; echo "     got:  $2"; echo "     want: $3"; fi; }
L=$T/storage/.kodi/temp/kodi.log
kodi() { rm -f "$T"/storage/.kodi/temp/*; env -i HOME="$T/storage" PATH="$T/bb" STUCK_END=$1 "$T/bb/sh" "$T/kodi.sh" > "$T/out" 2>&1; echo $?; }
lines() { grep -a -c '^.*line [0-9]*$' "$1" 2> /dev/null; }
last() { grep -a 'line [0-9]*$' "$1" | tail -n 1; }

check "Kodi crashes: kodi.sh says so" "$(kodi crash)" 139
check "  its log ends with the last line that it said" "$(lines "$L") $(last "$L")" "100 line 99"
check "  and so does the crash report" "$(lines "$T/storage/.kodi/temp/kodi_crash.log") $(last "$T/storage/.kodi/temp/kodi_crash.log")" "100 line 99"
check "Kodi stops itself" "$(kodi abort)" 134
check "  its log ends with the last line that it said" "$(lines "$L") $(last "$L")" "100 line 99"
check "  and so does the crash report" "$(lines "$T/storage/.kodi/temp/kodi_crash.log") $(last "$T/storage/.kodi/temp/kodi_crash.log")" "100 line 99"
check "Kodi is killed" "$(kodi kill)" 137
check "  its log ends with the last line that it said" "$(lines "$L") $(last "$L")" "100 line 99"
check "Kodi ends well" "$(kodi well)" 0
check "  its log has all, once" "$(lines "$L") $(last "$L")" "100 line 99"
# systemd kills all of the unit, kodi.sh too, and runs ExecStopPost
rm -f "$T"/storage/.kodi/temp/*
HOME=$T/storage STUCK_END=kill "$T/lib/kodi.bin"
env -i PATH="$T/bb" "$T/bb/sh" "$T/stop.sh"
check "Kodi and kodi.sh are killed: kodi.service finishes the log" "$(lines "$L") $(last "$L")" "100 line 99"
check "  before kodi-safe-mode can move it" \
  "$(grep -a '^ExecStopPost=' "$P/system.d/kodi.service" | grep -n 'kodi-log-finish\|kodi-safe-mode' | sed 's/:.*kodi-/ /; s/ \/storage.*//' | tr '\n' ' ')$(wc -l < "$T/stop.sh")" "1 log-finish 2 safe-mode 1"
check "nothing is left in memory" "$(ls "$(HOME=$T/storage STUCK_END=name "$T/lib/kodi.bin")" 2> /dev/null)" ""
rm -f "$(HOME=$T/storage STUCK_END=name "$T/lib/kodi.bin")"
echo "$ok ok, $bad failed"
[ $bad = 0 ] && echo "LOG END PASSED"
[ $bad = 0 ]
