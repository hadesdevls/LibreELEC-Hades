#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): what looks for the disk of /storage finds it too when the storage is encrypted, which is mounted from a mapping
# (/dev/mapper/hades-storage) and not from its partition: the disks that the settings may keep away (internal-disk-choice:
# never the one of the storage) and the record of the drive in the diagnostics (watch-dv.sh). The same with a storage that is
# not encrypted, and with another mapping that holds nothing of the system. kodi-failed-notice is in failed_notice_test.sh.
# Usage: crypt_places_test.sh <busybox> <internal-disk-choice> <watch-dv.sh>
# Exit 0 when every check passes, 1 when one fails, 2 when it could not run.
set -u
BB=${1:-}; C=${2:-}; W=${3:-}
[ -x "$BB" ] && [ -f "$C" ] && [ -f "$W" ] || { echo "usage: $0 <busybox> <internal-disk-choice> <watch-dv.sh>"; exit 2; }
T=$(mktemp -d) || exit 2
trap 'rm -rf -- "$T"' EXIT
bad=0
check() { if [ "$2" = "$3" ]; then echo "ok:   $1"; else bad=$((bad + 1)); echo "FAIL: $1"; echo "      got  $2"; echo "      want $3"; fi; }
mkdir -p "$T/bb" "$T/run" "$T/dev" "$T/sys/bus/pci/drivers/nvme" "$T/sys/block" "$T/sys/class/block" "$T/sys/devices"
for a in $("$BB" --list); do ln -s "$(realpath "$BB")" "$T/bb/$a"; done
# two NVMe drives: the boot partition on the first, the storage on the second; the mapping of the storage (dm-0)
for n in 0 1; do
  d=$T/sys/devices/pci/0000:0$n:00.0; mkdir -p "$d/nvme/nvme$n/nvme${n}n1/nvme${n}n1p2"
  echo "Drive $n" > "$d/nvme/nvme$n/model"; echo "S$n" > "$d/nvme/nvme$n/serial"; echo 2048000 > "$d/nvme/nvme$n/nvme${n}n1/size"
  ln -s "$d" "$T/sys/bus/pci/drivers/nvme/0000:0$n:00.0"; ln -s "$d/nvme/nvme$n/nvme${n}n1" "$T/sys/block/nvme${n}n1"
  ln -s "$d/nvme/nvme$n/nvme${n}n1" "$T/sys/class/block/nvme${n}n1"; ln -s "$d/nvme/nvme$n/nvme${n}n1/nvme${n}n1p2" "$T/sys/class/block/nvme${n}n1p2"
  echo "1 2 3 4 5 6 7 8 9 10 11" > "$d/nvme/nvme$n/nvme${n}n1/stat"
done
mapping() { rm -rf "$T/sys/devices/dm-0" "$T/sys/class/block/dm-0"; [ -z "$1" ] || { mkdir -p "$T/sys/devices/dm-0/slaves"; ln -s "$T/sys/class/block/$1" "$T/sys/devices/dm-0/slaves/$1"; ln -s "$T/sys/devices/dm-0" "$T/sys/class/block/dm-0"; }; }
mounts() { printf '/dev/nvme0n1p1 /flash vfat ro 0 0\n%s /storage ext4 rw 0 0\n' "$1" > "$T/mounts"; }
: > "$T/cmdline"
sed -e "s#^SYS=/sys\$#SYS=$T/sys#" -e "s#^MOUNTS=.*#MOUNTS=$T/mounts#" -e "s#^CMDLINE=.*#CMDLINE=$T/cmdline#" -e "s#^MARK=/dev/#MARK=$T/dev/#" \
    -e "s#^STATE=/dev/#STATE=$T/dev/#" -e "s#^RUNDIR=.*#RUNDIR=$T/run#" -e "s#^LIST=.*#LIST=$T/list#" "$C" > "$T/choice"
own() { env -i PATH="$T/bb" "$T/bb/sh" "$T/choice" list 2>&1 | sed -n 's/^here .* own=\([a-z]*\) .* serial=\(S[01]\) .*/\2 \1/p' | tr '\n' ' '; }
# the record of the drive: its first line says of which one, and the program ends there
sed -e "s#/proc/mounts#$T/mounts#g" -e "s#/sys/#$T/sys/#g" -e "s#/run/hades-io.log#$T/io.log#" -e "s#readlink -f \"\$dev\"#echo \"$T/dm\"#" "$W" |
  sed -n '1,/^echo "# uptime/p' > "$T/watch"; echo ')' >> "$T/watch"
watched() { rm -f "$T/io.log"; if [ "$1" = dm ]; then echo "$T/dm-0"; else echo "$T/$1"; fi > "$T/name"; sed "s#echo \"$T/dm\"#cat $T/name#" "$T/watch" > "$T/w"; env -i PATH="$T/bb" "$T/bb/sh" "$T/w" 2>&1; sed -n 's/.*(device \(.*\))$/\1/p' "$T/io.log" 2>/dev/null; }

mapping ""; mounts /dev/nvme1n1p2
check "a storage that is not encrypted: both drives are of the system" "$(own)" "S0 yes S1 yes "
check "... and the record is of its drive" "$(watched nvme1n1p2)" nvme1n1
mapping nvme1n1p2; mounts /dev/mapper/hades-storage
check "an encrypted one: the drive that holds it is of the system" "$(own)" "S0 yes S1 yes "
check "... and the record is of that drive" "$(watched dm)" nvme1n1
mounts none
check "a mapping that nothing of the system is mounted from" "$(own)" "S0 yes S1 no "
echo "crypt places: $bad failed"
[ $bad = 0 ]
