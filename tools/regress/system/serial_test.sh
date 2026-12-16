#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of the serial number that scripts/image gives the boot partition of an image (UUID_SYSTEM, which the boot
# menus name, boot=UUID=XXXX-XXXX, and the init and GRUB look for): the lines of scripts/image that make it, from
# "UUID_SYSTEM=" (a line of its own) to "UUID_STORAGE=", run on their own, with a clock that says what it is told:
#   1  two images made on the same day at 10:05:03 and at 11:05:03 get two serial numbers
#   2  200 images made at the same second: 200 serial numbers, each four and four digits of hex in capitals (as blkid
#      prints the serial number of a FAT), none 0000-0000
#
# Usage: serial_test.sh <scripts/image>
# One line per check, "  ok   ..." or "  FAIL ...", and "SERIAL: <n> checks passed, <f> failed". Exit 0 when every
# check passes, 1 when one fails, 2 when it could not run.
set -u
export LC_ALL=C
IMG=${1:-}
[ -f "$IMG" ] || { echo "usage: $0 <scripts/image>"; exit 2; }
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
# the lines that make it: from the first "UUID_SYSTEM=" that is a line of its own (not one that hands it to mkimage,
# "UUID_SYSTEM=... \") to the line before "UUID_STORAGE="
awk '/^[ \t]*UUID_SYSTEM=/ && !/\\$/ && !on { on = 1 } on && /^[ \t]*UUID_STORAGE=/ { exit } on { print }' "$IMG" > "$T/serial.sh"
[ -s "$T/serial.sh" ] || { echo "no lines that make UUID_SYSTEM in $IMG"; exit 2; }
mkdir -p "$T/bin"
# (the clock: date prints the fields of the time in CLOCK, "%d %m %H %M %S")
cat > "$T/bin/date" <<'D'
#!/bin/bash
read -r d m H M S <<< "$CLOCK"
fmt=${1#+}
fmt=${fmt//%d/$d}; fmt=${fmt//%m/$m}; fmt=${fmt//%H/$H}; fmt=${fmt//%M/$M}; fmt=${fmt//%S/$S}
printf '%s\n' "$fmt"
D
chmod +x "$T/bin/date"
serial() { # <clock>: the serial number that the lines make at that time
  CLOCK=$1 PATH="$T/bin:$PATH" bash -c 'die() { echo "die: $*" >&2; exit 1; }; . "$1"; echo "$UUID_SYSTEM"' bash "$T/serial.sh"
}
PASS=0 FAILS=0
check() { if [ "$2" = 0 ]; then echo "  ok   $1"; PASS=$((PASS + 1)); else echo "  FAIL $1"; FAILS=$((FAILS + 1)); fi; }
a=$(serial '16 12 10 05 03'); b=$(serial '16 12 11 05 03')
[ -n "$a" ] && [ -n "$b" ] && [ "$a" != "$b" ]
st=$?
check "1 two images of a day, at 10:05:03 and at 11:05:03: $a and $b" $st
for i in $(seq 1 200); do serial '16 12 10 05 03'; done > "$T/200"
n=$(sort -u "$T/200" | wc -l); f=$(grep -c -v -E '^[0-9A-F]{4}-[0-9A-F]{4}$' "$T/200"); z=$(grep -c '^0000-0000$' "$T/200")
[ "$(wc -l < "$T/200")" = 200 ] && [ "$n" = 200 ] && [ "$f" = 0 ] && [ "$z" = 0 ]
st=$?
check "2 200 images at the same second: $n serial numbers, $f not as blkid prints one, $z of them 0000-0000" $st
echo "SERIAL: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
