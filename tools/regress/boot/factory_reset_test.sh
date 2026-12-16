#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# factory_reset_test.sh <busybox> <factory-reset> <work folder>
#
# (2.0) Which partition a reset of LibreELEC Hades makes anew (packages/mediacenter/LibreELEC-settings/scripts/
# factory-reset, get_target), run by the busybox given (the one of the image). With disk=UUID= or disk=LABEL=: the
# partition mounted at /storage, the one that the start chose (busybox init, hades_storage_choose: of those that carry
# the identifier, the one on the disk of the boot partition), also where blkid gives first another partition that carries
# it (a second drive written with dd: a hard reset would make its file system anew, and leave this one as it was). With
# disk=<device>: that device; with no disk=: none, and nothing is reset. The functions are taken from the script (each
# from "<name>() {" to its first "}" alone); /proc is a folder of the test, and blkid a stand-in that gives the other
# drive first. The last line: "factory-reset: N checks passed, M failed".
set -u
export LC_ALL=C
BB=${1:-} S=${2:-} W=${3:-}
[ -x "$BB" ] && [ -f "$S" ] && [ -n "$W" ] || { echo "usage: $0 <busybox> <factory-reset> <work folder>"; exit 2; }
case "$W" in /*/*) ;; *) echo "FAIL 0 the work folder must be an absolute path: $W"; exit 1 ;; esac
PASS=0 FAILS=0
check() {
  if [ "$2" = "$3" ]; then PASS=$((PASS + 1)); echo "ok   $1: \"$3\""
  else FAILS=$((FAILS + 1)); echo "FAIL $1: \"$3\" (must be \"$2\")"; fi
}
rm -rf -- "$W"
mkdir -p "$W/bin" "$W/proc" || exit 1
for a in $("$BB" --list); do ln -s "$BB" "$W/bin/$a"; done
for fn in mounted_storage get_target; do
  awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$S"
done | sed -e "s|/proc/|$W/proc/|g" > "$W/functions.sh"
if ! grep -q '^get_target() {$' "$W/functions.sh"; then
  echo "FAIL 0 no get_target in $S"
  echo "factory-reset: 0 checks passed, 1 failed"
  exit 1
fi
# target <kernel line>: what get_target gives, with the storage of this start mounted from /dev/sdc2, and blkid giving
# /dev/sdb2 (another drive) first for any identifier
target() {
  echo "$1" > "$W/proc/cmdline"
  printf '%s\n' 'devtmpfs /dev devtmpfs rw 0 0' '/dev/sdc1 /flash vfat ro,noatime 0 0' \
    '/dev/sdc2 /storage ext4 rw,noatime 0 0' > "$W/proc/mounts"
  PATH=$W/bin "$BB" sh -c '
    blkid() { case "$1" in -U | -L) echo /dev/sdb2 ;; esac; }
    label="" target="" uuid=""
    . "$1"
    get_target
    echo "$target"' sh "$W/functions.sh"
}
check "disk=UUID=: the storage mounted, not the first partition that blkid gives for the UUID" /dev/sdc2 \
  "$(target 'boot=UUID=0A1B-2C3D disk=UUID=0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d portable quiet')"
check "disk=LABEL=: the storage mounted, not the first partition that blkid gives for the label" /dev/sdc2 \
  "$(target 'boot=LABEL=LIBREELEC disk=LABEL=STORAGE quiet')"
check "disk=<device>: that device" /dev/sda2 "$(target 'boot=/dev/sda1 disk=/dev/sda2 quiet')"
check "no disk=: none" "" "$(target 'boot=UUID=0A1B-2C3D quiet')"
echo "factory-reset: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
