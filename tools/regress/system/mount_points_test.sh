#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The patches udevil-9002 and udevil-9003: drives with the same label that are found at the same moment, each with a place of its own.
#   mount_points_test.sh <source of udevil with its patches> <empty work folder> <build folder of LibreELEC> <system tree> <udevil.conf>
# Compiles udevil with the compiler of the build and runs it with the libraries of the system tree, in a user and mount namespace of
# its own, on file systems in memory: twelve at once, five times, and one after another, as before. Ends with an error when a
# check fails. Without the lock, check 1 fails. Without resolving the parent alias, check 5 fails.
set -e
[ $# = 5 ] && [ -f "$1/src/udevil.c" ] && [ -d "$3/toolchain" ] && mkdir -p "$2" || { sed -n '5,9p' "$0"; exit 2; }
src=$(cd "$1/src" && pwd) out=$(cd "$2" && pwd) tc=$3/toolchain sys=$4
gcc=$(echo "$tc"/bin/*-libreelec-linux-gnu-gcc) root=$(echo "$tc"/*-libreelec-linux-gnu/sysroot)
printf '#define %s\n' 'ENABLE_NLS 0' 'GETTEXT_PACKAGE "udevil"' 'UDEVIL_VERSION "test"' 'MOUNTPROG "/usr/bin/mount"' \
  'UMOUNTPROG "/usr/bin/umount"' 'LOSETUPPROG "/usr/sbin/losetup"' 'SETFACLPROG "/usr/bin/setfacl"' >"$out/config.h"
"$gcc" --sysroot="$root" -O1 -g -w -D_FILE_OFFSET_BITS=64 -D_LARGEFILE64_SOURCE -DHAVE_CONFIG_H '-DSYSCONFDIR="/etc"' '-DPACKAGE_LOCALE_DIR="/"' -I"$out" -I"$src" \
  -I"$root/usr/include/glib-2.0" -I"$root/usr/lib/glib-2.0/include" "$src"/{udevil,device-info,canonicalize}.c -lglib-2.0 -ludev -o "$out/udevil"
mkdir -p "$out/etc/udevil"
cp /etc/passwd /etc/group "$out/etc/"
[ ! -f /etc/ld.so.cache ] || cp /etc/ld.so.cache "$out/etc/"
sed -e 's/^allowed_types = /&tmpfs, /' -e 's@^allowed_media_dirs = @&/media/alias, @' "$5" >"$out/etc/udevil/udevil.conf"
cat >"$out/inside.sh" <<'X'
out=$1 sys=$2 n=0
udevil() { "$sys/usr/lib/ld-linux-x86-64.so.2" --library-path "$sys/usr/lib" "$out/udevil" "$@"; }
places() { grep -c ' /media/' /proc/mounts; sed -n 's/^[^ ]* \(\/media\/[^ ]*\) .*/\1/p' /proc/mounts | sort -u | wc -l; }
mount --bind "$out/etc" /etc
while [ $n -lt 5 ]; do
  mount -t tmpfs none /media
  i=0
  while [ $i -lt 12 ]; do udevil mount -t tmpfs tmpfs >"$out/at-once.$n.$i" 2>&1 & i=$((i + 1)); done
  wait
  echo "at once: $(places | xargs)"
  umount -R -l /media
  n=$((n + 1))
done
mount -t tmpfs none /media
mkdir /media/tmpfs /media/tmpfs-3
udevil mount -t tmpfs tmpfs; udevil mount -t tmpfs tmpfs; udevil mount -t tmpfs tmpfs /media/named; udevil mount -t tmpfs tmpfs; udevil mount -t tmpfs tmpfs
udevil mount -t tmpfs tmpfs /media/named
echo "left: $(ls /media | xargs)"
udevil umount /media/tmpfs-2
udevil mount -t tmpfs tmpfs
# As on the image, the first configured directory is a symlink to
# the directory named by the kernel. Use serial mounts so the test
# is independent of the simultaneous claims in the first check.
(
  mkdir /media/real && ln -s /media/real /media/alias || exit 1
  udevil mount -t tmpfs tmpfs && udevil mount -t tmpfs tmpfs || exit 1
  sed -n 's/^[^ ]* \(\/media\/real\/[^ ]*\) .*/\1/p' /proc/mounts | sort > "$out/actual"
) > "$out/alias.log" 2>&1
X
unshare -rm bash "$out/inside.sh" "$out" "$sys" >"$out/said" 2>&1 || true
good=0 bad=0
check() { if [ "$2" = "$3" ]; then echo "  ok   $1"; good=$((good + 1)); else echo "  FAIL $1: $2, not $3"; bad=$((bad + 1)); fi; }
check '1 twelve at once: twelve places' "$(grep '^at once: ' "$out/said" | sort -u)" 'at once: 12 12'
check '2 one after another: the first place that is free, in the order of before' "$(grep -c . "$out/said"): $(sed -n 's/^Mounted tmpfs at //p' "$out/said" | xargs)" \
  '14: /media/tmpfs /media/tmpfs-2 /media/named /media/tmpfs-3 /media/tmpfs-4 /media/tmpfs-2'
check '3 a place that is named, and in use, refused' "$(grep -c "^udevil: denied 21: mount path '/media/named' is already mounted" "$out/said")" 1
check '4 nothing else was made' "$(sed -n 's/^left: //p' "$out/said")" 'named tmpfs tmpfs-2 tmpfs-3 tmpfs-4'
check '5 the media directory is an alias: two separate places' "$(cat "$out/actual")" "$(printf '%s\n' /media/real/tmpfs /media/real/tmpfs-2)"
[ $bad = 0 ] || cat "$out/said" "$out/alias.log"
echo "MOUNT-POINTS: $good checks passed, $bad failed"
[ $bad = 0 ]
