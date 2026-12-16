#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# target_generator_test.sh <busybox> <libreelec-target-generator> <work folder>
# (2.0) The target that the systemd generator of LibreELEC (packages/sysutils/busybox/scripts/libreelec-target-generator)
# makes the default, from the files of the storage, with the busybox of the image: a copy of it with its paths put in
# the work folder (each one checked to be put: never the /proc, /dev or /storage of this computer).
#   1  nothing asked for: no target
#   2  a backup in /storage/.restore: the restore
#   3  a file there that is not a backup: no target (a generator that takes any file there starts the restore at
#      every start; the restore finds no backup, removes nothing and restarts: a loop)
#   4  a backup and another file: the restore
#   5  a folder with the name of a backup: no target
#   6  the first start (as the init decided it: /dev/.hades_first_start) and a backup: the first start comes first
#   7  textmode on the kernel line: textmode
#   8  the mark of the storage alone (.please_resize_me, which root writes while the system is sealed): no target
#      (a start without the seal is never taken from the storage alone; a generator that takes it fails here)
# Each check prints "ok   ..." or "FAIL ..."; the last line is "target-generator: N checks passed, M failed".
set -u
BB=$1 SRC=$2 W=$3
PASS=0 FAILS=0

check() { # <name> <expected> <got>
  if [ "$2" = "$3" ]; then
    PASS=$((PASS + 1)); echo "ok   $1: $3"
  else
    FAILS=$((FAILS + 1)); echo "FAIL $1: \"$3\" (must be \"$2\")"
  fi
}

[ -x "$BB" ] && [ -f "$SRC" ] || { echo "usage: $0 <busybox> <generator> <work folder>"; exit 2; }
case "$W" in /tmp/* | /home/*) ;; *) echo "work folder not under /tmp or /home: $W"; exit 2 ;; esac
rm -rf -- "$W"
mkdir -p "$W"

# the copy, with its paths in $TC (set when it runs)
sed -e 's|/proc/cmdline|$TC/cmdline|g' -e 's|/dev/kmsg|$TC/kmsg|g' -e 's|/dev/\.hades|$TC/dev/.hades|g' \
  -e 's|/storage/|$TC/storage/|g' "$SRC" > "$W/gen"
n=$(grep -c -E '/proc/|/dev/kmsg|[^C]/dev/\.hades|[^C]/storage/' "$W/gen")
check "0 the copy has none of the paths of this computer" 0 "$n"

case_new() { # <name> <kernel line>
  TC=$W/$1
  mkdir -p "$TC/storage/.restore" "$TC/early" "$TC/dev"
  echo "$2" > "$TC/cmdline"
  : > "$TC/kmsg"
}
target() {
  TC=$TC "$BB" sh "$W/gen" "$TC/normal" "$TC/early" "$TC/late" > /dev/null 2>&1
  if [ -L "$TC/early/default.target" ]; then basename "$(readlink "$TC/early/default.target")"; else echo none; fi
}

case_new t1 "boot=UUID=0A1B-2C3D quiet"
check "1 nothing asked for" none "$(target)"

case_new t2 "boot=UUID=0A1B-2C3D quiet"
echo backup > "$TC/storage/.restore/20261210.tar.zst"
check "2 a backup" backup-restore.target "$(target)"

case_new t3 "boot=UUID=0A1B-2C3D quiet"
echo notes > "$TC/storage/.restore/notes.txt"
check "3 a file that is not a backup" none "$(target)"

case_new t4 "boot=UUID=0A1B-2C3D quiet"
echo notes > "$TC/storage/.restore/a-notes.txt"
echo backup > "$TC/storage/.restore/b-backup.tar"
check "4 a backup and another file" backup-restore.target "$(target)"

case_new t5 "boot=UUID=0A1B-2C3D quiet"
mkdir -p "$TC/storage/.restore/folder.tar"
check "5 a folder with the name of a backup" none "$(target)"

case_new t6 "boot=UUID=0A1B-2C3D quiet"
echo backup > "$TC/storage/.restore/20261210.tar"
: > "$TC/storage/.please_resize_me"
echo yes > "$TC/dev/.hades_first_start"
check "6 the first start and a backup" fs-resize.target "$(target)"

case_new t7 "boot=UUID=0A1B-2C3D quiet textmode"
check "7 textmode" textmode.target "$(target)"

case_new t8 "boot=UUID=0A1B-2C3D quiet"
: > "$TC/storage/.please_resize_me"
check "8 the mark of the storage alone" none "$(target)"

echo "target-generator: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
