#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of kodi-failed-notice (packages/mediacenter/kodi/scripts), as kodi.service runs it: "start" before Kodi,
# "note" next to it, "stop" after it with systemd's SERVICE_RESULT, EXIT_CODE and EXIT_STATUS. Its paths (/dev/tty1, /run, /proc/uptime,
# /etc/os-release, /flash) are moved into a folder, and the busybox of a system runs it.
#
# Usage: failed_notice_test.sh <busybox> <kodi-failed-notice> <functions>
# (functions: packages/sysutils/busybox/scripts)
# With a script that does nothing, 16 checks fail; with one that does not look for the drive, 8; with one that takes the mapping of an
# encrypted storage for its drive, 1. Exit 0 when every check passes, 1 when one fails, 2 when the test
# could not run.
set -u
BBI=${1:-}; S=${2:-}; F=${3:-}
[ -x "$BBI" ] && [ -f "$S" ] && [ -f "$F" ] || { echo "usage: $0 <busybox> <kodi-failed-notice> <functions>"; exit 2; }
# Work inside the fixture so replacing /run/ cannot rewrite a path inserted for /sys/ or /dev/tty1.
[[ $BBI = /* ]] || BBI=$PWD/$BBI
[[ $S = /* ]] || S=$PWD/$S
[[ $F = /* ]] || F=$PWD/$F
work=$(mktemp -d) || exit 2
[[ $work = /* ]] || work=$PWD/$work
trap 'rm -rf -- "$work"' EXIT
cd -- "$work" || exit 2
T=.
mkdir -p "$T/bb" "$T/run" "$T/flash" "$T/etc"
for a in $("$BBI" --list); do ln -s "$BBI" "$T/bb/$a"; done
printf 'PRETTY_NAME="LibreELEC (Hades 1.0): devel-test"\n' > "$T/etc/os-release"
sed -e "s#^TTY=/dev/tty1#TTY=$T/tty1#" -e "s#/run/#$T/run/#g" -e "s#/proc/uptime#$T/uptime#" \
    -e "s#/etc/os-release#$T/etc/os-release#" -e "s#^FLASH=/flash\$#FLASH=$T/flash#" \
    -e "s#/usr/lib/libreelec/functions#$T/functions.sh#" -e "s#/usr/lib/hades-diag/#$T/none/#" \
    -e "s#^TRIAL=.*#TRIAL=$T/hades-trial#" -e "s#/proc/self/mountinfo#$T/mountinfo#" -e "s#/sys/dev/block#$T/sys#" "$S" > "$T/s.sh"
sed -e "s#/dev/\.#$T/.#g" -e "s#/storage/#$T/storage/#g" -e "s#/usr/share/hades-picture#$T/kit#" "$F" > "$T/functions.sh"
# what the console writes in each language that has it all (make-kit.py); Czech is one that its font cannot write
mkdir -p "$T/kit/console"; echo "https://example.org/help" > "$T/kit/help.address"
for l in en_gb es_mx; do for n in 34755 34756 34757 34758 34759 34760 34761 34762 34807 34808 34809 35208 35209 35210; do echo "$n $l says $n"; done > "$T/kit/console/$l"; done
rm -f "$T/bb/systemctl"
printf '#!%s/bb/sh\necho "systemctl $*" >> %s/systemctl.log\n' "$PWD" "$PWD" > "$T/bb/systemctl"; chmod +x "$T/bb/systemctl"
# the drive of the system: a USB drive (8:1 the boot partition, 8:2 the storage), with the system image on the first
drive() { # image file of the root, state of the disk
  rm -rf "$T/dev" "$T/sys"; mkdir -p "$T/dev/sda/sda1" "$T/dev/sda/sda2" "$T/dev/sda/device" "$T/dev/loop0/loop" "$T/sys"
  printf ' SanDisk 3.2Gen1 \n' > "$T/dev/sda/device/model"; echo "$2" > "$T/dev/sda/device/state"
  echo "$1" > "$T/dev/loop0/loop/backing_file"
  ln -s ../dev/sda/sda1 "$T/sys/8:1"; ln -s ../dev/sda/sda2 "$T/sys/8:2"; ln -s ../dev/loop0 "$T/sys/7:0"
}
mounts() { # number of /flash, number of /storage
  printf '20 1 7:0 / / ro,relatime shared:1 - squashfs /dev/loop0 ro\n21 20 0:5 / /dev rw - devtmpfs devtmpfs rw\n' > "$T/mountinfo"
  printf '30 20 %s / /flash ro,noatime shared:2 - vfat /dev/sda1 ro\n31 20 %s / /storage rw,noatime shared:3 - ext4 /dev/sda2 rw\n' "$1" "$2" >> "$T/mountinfo"
}
drive /flash/SYSTEM running; mounts 8:1 8:2
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1"; echo "     got:  $2"; echo "     want: $3"; fi; }
at() { echo "$1.42 9.00" > "$T/uptime"; }
# somebody chose the language $1 in Kodi's settings
language() {
  mkdir -p "$T/storage/.kodi/userdata"
  printf '<settings version="2">\n    <setting id="locale.language">resource.language.%s</setting>\n</settings>\n' "$1" \
    > "$T/storage/.kodi/userdata/guisettings.xml"
}
run() { env -i PATH="$PWD/bb" "$@" "$T/bb/sh" "$T/s.sh" "${ARG}" >> "$T/out" 2>&1; }
start() { at "$1"; ARG=start run; ARG=note run; }
stop() { at "$1"; ARG=stop run SERVICE_RESULT="$2" EXIT_CODE=exited EXIT_STATUS="$3"; }
shown() { [ -s "$T/tty1" ] && echo yes || echo no; }

start 10; stop 14 exit-code 255
start 16; stop 20 exit-code 255
check "two quick failures: no notice yet" "$(shown)" no
start 22; stop 26 exit-code 255
check "the third quick failure in a row: the notice is on the console" "$(shown)" yes
# the lines of the notice, one after another
text() { sed 's/\x1b\[[?0-9]*[A-Za-z]//g' "$T/tty1" 2>/dev/null | sed -n 's/^    //p' | tr '\n' '|'; }
says() { printf "$1 says %s|" 34757 34758 34759 34760 $2; echo "https://example.org/help|Kodi ($3): /storage/.kodi/temp/kodi.log|LibreELEC (Hades 1.0): devel-test|"; }
check "in English where no language was chosen, with the address of the help, the count and the version" "$(text)" "$(says en_gb "" 3)"
check "no middle dot and no long dash in the notice" "$(grep -c "·\|—\|–" "$T/tty1")" 0
check "the journal says what happened" "$(grep -c "the notice is on the console" "$T/out")/$(grep -c "3 time(s) in a row" "$T/out")" "1/1"
: > "$T/tty1"; : > "$T/flash/DIAG-ON.TXT"
start 28; stop 31 signal 11
check "a fourth one, a crash: shown again, with the diagnostics on" "$(text)" "$(says en_gb "34761 34762" 4)"
: > "$T/tty1"
start 33; stop 600 success 0
start 610; stop 612 exit-code 1
start 614; stop 616 exit-code 1
check "a clean exit starts the count again: two failures after it show nothing" "$(shown)" no
start 620; stop 700 exit-code 1
start 702; stop 704 exit-code 1
start 706; stop 708 exit-code 1
check "a Kodi that ran for a minute or more starts the count again too" "$(shown)" no
start 710; stop 712 exit-code 1
check "and the third quick one after it shows the notice" "$(grep -c "^    Kodi (3): " "$T/tty1")" 1
: > "$T/tty1"; rm -rf "$T/run/"*
ARG=stop; at 800; run SERVICE_RESULT=exit-code EXIT_CODE=exited EXIT_STATUS=1
ARG=stop; at 801; run SERVICE_RESULT=exit-code EXIT_CODE=exited EXIT_STATUS=1
ARG=stop; at 802; run SERVICE_RESULT=exit-code EXIT_CODE=exited EXIT_STATUS=1
check "a stop without a start that the script saw counts nothing" "$(shown)" no
check "with the drive there, Kodi is left to systemd" "$(ls "$T/systemctl.log" 2>/dev/null)" ""

# the drive that the system runs from goes away
gone() { echo "$(text)/$(cat "$T/systemctl.log" 2>/dev/null)/$(cat "$T/run/kodi-failed-notice.shown" 2>/dev/null)"; }
fresh() { rm -rf "$T/run/"* "$T/systemctl.log"; : > "$T/tty1"; }
left() { echo "$1 says 34807|$2$1 says 34808|$1 says 34809|/systemctl --no-block stop kodi.service/text"; }
yes=$(left en_gb "SanDisk 3.2Gen1|")
fresh; start 1000; rm "$T/sys/8:1" "$T/sys/8:2" "$T/sys/7:0"; stop 5000 signal 6
check "the drive is gone, after a long session: said at once, by its name, and Kodi is not started again" "$(gone)" "$yes"
fresh; drive /flash/SYSTEM running; start 1000; rm "$T/sys/8:1" "$T/sys/8:2"; stop 1003 success 0
check "also when Kodi ended cleanly" "$(gone)" "$yes"
fresh; drive /flash/SYSTEM running; start 1000; echo offline > "$T/dev/sda/device/state"; stop 1100 signal 11
check "and when the kernel gave the drive up and its device is still there" "$(gone)" "$yes"
# an encrypted storage is mounted from its mapping (254:0), which stays when the drive goes
mapped() { mkdir -p "$T/dev/dm-0/slaves/sda2"; echo 8:2 > "$T/dev/dm-0/slaves/sda2/dev"; ln -s ../dev/dm-0 "$T/sys/254:0"; }
fresh; drive /dev/SYSTEM running; mapped; mounts 8:1 254:0; start 1000; rm "$T/sys/8:1" "$T/sys/8:2"; stop 1100 signal 7
check "the drive of an encrypted storage, the system in memory: said, by its name" "$(gone)" "$yes"
fresh; drive /dev/SYSTEM running; mapped; mounts 8:1 254:0; start 1000; stop 1100 signal 7
check "and not while it is there" "$(gone)" "//"
fresh; drive /dev/SYSTEM running; mounts 8:1 0:40; start 1000; rm "$T/sys/8:1"; stop 1003 success 0
check "the system in memory and nothing of it on the drive: taking the drive out is no failure" "$(gone)" "//"
fresh; drive /flash/SYSTEM running; mounts 0:41 0:42; start 1000; stop 1100 success 0
check "a system of the network has no drive to miss" "$(gone)" "//"
fresh; drive /flash/SYSTEM running; mounts 8:1 0:42; start 1000; rm "$T/sys/8:1"; stop 1100 signal 7
check "a storage in memory, the system on the drive that left: said" "$(gone)" "$yes"
fresh; drive /flash/SYSTEM running; mounts 8:1 8:2; rm "$T/dev/sda/device/model"; start 1000; rm "$T/sys/8:2"; stop 1100 signal 7
check "a drive without a name: said without it" "$(gone)" "$(left en_gb "")"
fresh; drive /flash/SYSTEM running; language es_mx; at 1000; ARG=start run; rm "$T/sys/8:1" "$T/sys/8:2"; stop 1001 signal 7
check "gone before the note was there: said all the same, in English" "$(gone)" "LibreELEC Hades cannot continue: its drive stopped responding|SanDisk 3.2Gen1|Check how it is connected. For a USB drive, another USB port may help.|Then restart the PC with Ctrl+Alt+Del or with its power button.|/systemctl --no-block stop kodi.service/text"
rm -r "$T/storage"
fresh; drive /flash/SYSTEM running; language es_mx; start 1000; rm -r "$T/sys/8:1" "$T/sys/8:2" "$T/storage"; mv "$T/kit" "$T/kit.gone"; stop 1100 signal 7
check "in the language that was chosen, and nothing is read from the drive that left" "$(gone)" "$(left es_mx "SanDisk 3.2Gen1|")"
mv "$T/kit.gone" "$T/kit"
fresh; drive /flash/SYSTEM running; rm -f "$T/flash/"*; language es_mx; start 2000; stop 2002 exit-code 1; start 2004; stop 2006 exit-code 1; start 2008; stop 2010 exit-code 1
check "that it does not start, in the language that was chosen" "$(text)" "$(says es_mx "" 3)"
fresh; language cs_cz; start 2020; stop 2022 exit-code 1; start 2024; stop 2026 exit-code 1; start 2028; stop 2030 exit-code 1
check "and in English for a language that the console cannot write" "$(text)" "$(says en_gb "" 3)"
check "no middle dot and no long dash in it" "$(grep -c "·\|—\|–" "$T/tty1")" 0

# a version on trial after an update (3.1): the third stop, and what hades-trial says of it
third() { fresh; rm -f "$T/flash/"*; start 3000; stop 3002 exit-code 1; start 3004; stop 3006 exit-code 1; start 3008; stop 3010 exit-code 1; }
printf 'echo "asked $*" >> %s/asked\necho "3.1 is on its way back"\nexit 0\n' "$T" > "$T/hades-trial"
third
check "on trial: the notice says that the version before comes back" "$(text)" "en_gb says 34757|en_gb says 35209|en_gb says 35208|en_gb says 35210|https://example.org/help|Kodi (3): /storage/.kodi/temp/kodi.log|LibreELEC (Hades 1.0): devel-test|"
check "on trial: Kodi is not tried again, and the restart is asked for once" "$(cat "$T/systemctl.log")/$(cat "$T/asked")" "systemctl --no-block stop kodi.service
systemctl --no-block start hades-trial-restart.service/asked failed"
check "on trial: the journal has what was done" "$(grep -c "^kodi-failed-notice: 3.1 is on its way back" "$T/out")" 1
start 3012; stop 3014 exit-code 1
check "on trial: asked once, however many stops follow" "$(cat "$T/asked")" "asked failed"
printf 'exit 1\n' > "$T/hades-trial"
third
check "not on trial, or without a display: the notice of always, and Kodi goes on being tried" "$(text)/$(cat "$T/systemctl.log" 2>/dev/null)" "$(says en_gb "" 3)/"
echo "failed-notice: $ok checks passed, $bad failed"
[ $bad = 0 ]
