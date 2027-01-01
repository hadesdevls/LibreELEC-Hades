#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of hades-trial (projects/Generic/filesystem/usr/lib/libreelec), which the notices of Kodi call in a version
# that may be on trial after an update: what each of them does to the count of the starts whose interface did not come
# up (/storage/.hades-starts), which the init reads. Its paths are moved into a folder, and the busybox of a system runs it.
#
# Usage: trial_script_test.sh <busybox> <hades-trial>
# Exit 0 when every check passes, 1 when one fails, 2 when the test could not run.
set -u
BB=$(readlink -f "${1:-}"); S=$(readlink -f "${2:-}")
[ -x "$BB" ] && [ -f "$S" ] || { echo "usage: $0 <busybox> <hades-trial>"; exit 2; }
work=$(mktemp -d) || exit 2
trap 'rm -rf -- "$work"' EXIT
cd -- "$work" || exit 2
mkdir bb storage run drm
for a in $("$BB" --list); do ln -s "$BB" "bb/$a"; done
rm -f bb/systemctl
printf '#!%s/bb/sh\necho "systemctl $*" >>%s/ran\n' "$work" "$work" >bb/systemctl
printf 'echo "bootnext $*" >>%s/ran\n' "$work" >bootnext
chmod +x bb/systemctl
sed -e "s#^STARTS=.*#STARTS=$work/storage/.hades-starts#" -e "s#^TRIAL=.*#TRIAL=$work/trial#" -e "s#^ABSENT=.*#ABSENT=$work/run/absent#" \
    -e "s#^DRM=.*#DRM=$work/drm#" -e "s#^KMSG=.*#KMSG=$work/kmsg#" -e "s#/bin/sh /usr/lib/libreelec/hades-bootnext#$work/bb/sh $work/bootnext#" "$S" >s.sh
grep -v '^ *#' s.sh | grep -n '/storage/\|/dev/\.\|/usr/lib\|/run/' | grep -v "$work" | sed 's/^/FAIL a path of the computer is left: /' | grep . && exit 1
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1"; echo "     got:  $2"; echo "     want: $3"; fi; }
display() { rm -rf drm/*; for d in "$@"; do mkdir -p "drm/card1-${d%=*}"; echo "${d#*=}" >"drm/card1-${d%=*}/status"; done; }
# <count or ""> <on trial: the version before, or ""> <words...>: "the exit, the count after"
does() {
  rm -rf storage/.hades-starts* trial run/* ran kmsg; : >kmsg
  [ -z "$1" ] || echo "$1" >storage/.hades-starts
  [ -z "$2" ] || echo "$2" >trial
  shift 2; does_more "$@"
}
does_more() {
  env -i PATH="$work/bb" "$work/bb/sh" s.sh "$@" >out 2>&1
  echo "$? $(cat storage/.hades-starts 2>/dev/null)"
}

display HDMI-A-1=connected DP-1=disconnected
check "Kodi stops three times in a version on trial, the first start: worth two" "$(does 1 3.1 failed)" "0 2"
check "said, with the version that comes back" "$(cat out) | $(grep -c . kmsg)" \
  "hades-trial: Kodi keeps stopping in a version on trial: the computer starts again, and 3.1 is on its way back (2 of 3) | 1"
check "the second start: the init has counted it: three" "$(does 2 3.1 failed)" "0 3"
check "and never more than three" "$(does 3 3.1 failed)" "0 3"
check "a version that is not on trial: Kodi goes on being tried" "$(does 1 "" failed)" "1 1"
check "without a count, nothing" "$(does "" 3.1 failed)$(does 0 3.1 failed)$(does new 3.1 failed)$(does 7x 3.1 failed)" "1 1 01 new1 7x"
ln -s "$work/elsewhere" storage/.hades-starts.l; echo 1 >elsewhere
does "" 3.1 restart >/dev/null; mv storage/.hades-starts.l storage/.hades-starts 2>/dev/null || ln -s "$work/elsewhere" storage/.hades-starts
check "nor through a link" "$(does_more failed) $(cat elsewhere)" "1 1 1"
display HDMI-A-1=disconnected DP-1=disconnected
check "no display is connected: the first start of a version on trial is to be made again" "$(does 1 3.1 nodisplay)" "0 new"
check "said once in a start, and counted back once" "$(does_more nodisplay) $(grep -c 'no display' kmsg)" "0 new 1"
check "the others: one less" "$(does 2 3.1 nodisplay) $(does 3 3.1 nodisplay)" "0 1 0 2"
check "a version that is not on trial: back to none" "$(does 1 "" nodisplay)" "0 0"
check "Kodi stops for want of a display: no failure of the version, and Kodi goes on being tried" "$(does 2 3.1 failed)" "1 1"
check "also after the notice of the displays said so" "$(does 2 3.1 nodisplay; does_more failed)" "0 1
1 1"
check "with nothing counted, nothing is written" "$(does "" "" nodisplay)$(does 0 "" nodisplay)$(does new 3.1 nodisplay)" "0 0 00 new"
display HDMI-A-1=connected
check "with a display, the start counts" "$(does 2 3.1 nodisplay)" "0 2"
display
check "a computer whose graphics driver gave no output at all: as without a display" "$(does 1 3.1 nodisplay)" "0 new"
does 2 3.1 restart >/dev/null
check "the restart: into this system for one start, then it goes" "$(cat ran)" "bootnext again
systemctl --no-block reboot"
check "another word: said how it is used" "$(does 1 3.1 other) $(grep -c '^usage' out)" "2 1 1"
echo "hades-trial: $ok checks passed, $bad failed"
[ $bad = 0 ]
