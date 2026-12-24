#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of VERSION.TXT, the file of the boot partition by which the installers say which version a drive has, in an
# update in place (projects/Generic/filesystem/usr/share/bootloader/update.sh, version_update). update.sh runs whole, as the
# init of an update runs it: through the busybox of an initramfs, with the global sync and mount as shell functions. The
# boot partition is a folder without menus; the system of the update is a folder with the files that say its release, and
# the file that it is mounted from. What the file says is read by the installer for Linux (version_told).
#
# Usage: version_file_test.sh <busybox> <update.sh> <LibreELEC-Hades-Installer.py>
# Exit 0 when every check passes, 1 when one fails, 2 when the test could not run.
set -u
export LC_ALL=C
BBI=${1:-}; UPD=${2:-}; INST=${3:-}
[ -x "$BBI" ] && [ -f "$UPD" ] && [ -f "$INST" ] || { echo "usage: $0 <busybox> <update.sh> <installer for Linux>"; exit 2; }
T=$(mktemp -d)
trap 'chmod -R u+w "$T" 2>/dev/null; rm -rf -- "$T"' EXIT
mkdir -p "$T/bb"
for a in $("$BBI" --list); do ln -s "$BBI" "$T/bb/$a"; done
cat > "$T/shim.sh" <<EOF
sync() { if [ \$# -eq 0 ]; then return 0; fi; $BBI sync "\$@"; }
mount() { echo "mount \$*" >> "\$HT/mount.log"; case "\$*" in *rw*) [ -z "\$HT_LOCKED" ] ;; esac; }
EOF
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1"; echo "     got:  $2"; echo "     want: $3"; fi; }
CASE=""
system() { head -c 20000 /dev/zero | tr '\0' "$1" > "$2"; }  # a SYSTEM made of one letter
setup() { # name, serial, version of the release of the update, its SYSTEM (a letter)
  CASE=$T/c/$1; mkdir -p "$CASE/boot" "$CASE/sys/etc" "$CASE/sys/usr/share/hades/update" "$CASE/work"
  [ -n "$2" ] && echo "$2" > "$CASE/sys/usr/share/hades/update/release-serial"
  printf 'NAME="LibreELEC"\nVERSION="devel-20261222000000-abcdef0"\n%s\n' "${3:+BUILDER_VERSION=\"$3\"}" > "$CASE/sys/etc/os-release"
  system "$4" "$CASE/from"; system "$4" "$CASE/boot/SYSTEM"
  printf '/dev/sda1 %s vfat ro,relatime 0 0\n%s %s squashfs ro 0 0\n' "$CASE/boot" "$CASE/from" "$CASE/sys" > "$CASE/mounts"
  : > "$CASE/cmdline"; : > "$CASE/mount.log"
}
update() {
  sed -e "s#^CMDLINE=/proc/cmdline#CMDLINE=$CASE/cmdline#" -e "s#^MOUNTS=/proc/mounts#MOUNTS=$CASE/mounts#" \
      -e "s#^KMSG=/dev/kmsg#KMSG=$CASE/kmsg#" -e "s#^WORK=/tmp/hades-update-menu#WORK=$CASE/work/u#" -e "1a . $T/shim.sh" \
      -e 's/ >\$KMSG / >>$KMSG /' "$UPD" > "$CASE/update.sh"
  timeout 120 env -i PATH="$T/bb" HT="$CASE" HT_LOCKED="${LOCKED:-}" BOOT_ROOT="$CASE/boot" SYSTEM_ROOT="$CASE/sys" \
    "$T/bb/sh" "$CASE/update.sh" > "$CASE/update.out" 2>&1
  echo "exit $?" >> "$CASE/update.out"
}
told() { # what the installers say of the SYSTEM that is there
  python3 -I -B - "$INST" "$CASE/boot" <<'PY'
import importlib.util, os, sys
spec = importlib.util.spec_from_file_location('i', sys.argv[1])
i = importlib.util.module_from_spec(spec)
spec.loader.exec_module(i)
def read(name):
    p = os.path.join(sys.argv[2], name)
    return open(p, 'rb').read() if os.path.exists(p) else None
v = i.version_told(read('VERSION.TXT'), read('SYSTEM')[:4096])
print('not known' if v is None else f'{v[0]} ({v[1]})')
PY
}
head_of() { head -c 4096 "$1" | md5sum | cut -d' ' -f1; }
lines() { wc -l < "$CASE/boot/VERSION.TXT" 2>/dev/null || echo none; }

setup made 3000099 3.0 a; update
check "a drive made before 3.0: the file is made, and it says 3.0" "$(told) $(lines)" "3.0 (3000099) 2"
check "it is written with the boot partition writable, and read-only after it" "$(grep -c rw "$CASE/mount.log") $(tail -n 1 "$CASE/mount.log" | cut -d, -f2)" "1 ro $CASE/boot"
check "its lines end as Windows ends them, and it is all that is on the partition" "$(grep -c $'\r$' "$CASE/boot/VERSION.TXT") $(ls "$CASE/boot" | tr '\n' ' ')" "2 SYSTEM VERSION.TXT "
: > "$CASE/mount.log"; before=$(stat -c %i "$CASE/boot/VERSION.TXT"); update
check "the same update again writes nothing" "$(stat -c %i "$CASE/boot/VERSION.TXT") $(cat "$CASE/mount.log")" "$before "

setup next 3010099 3.1 b
system a "$T/old"
printf 'LibreELEC Hades: ...\r\n%s 3000099 3.0\r\n' "$(head_of "$T/old")" > "$CASE/boot/VERSION.TXT"
check "before its line is written, the new SYSTEM is of no version" "$(told)" "not known"
update
check "an update: it says 3.1" "$(told)" "3.1 (3010099)"
cp "$T/old" "$CASE/boot/SYSTEM"
check "and with the SYSTEM of before put back, it says 3.0" "$(told)" "3.0 (3000099)"
system c "$CASE/from"; cp "$CASE/from" "$CASE/boot/SYSTEM"; echo 3010199 > "$CASE/sys/usr/share/hades/update/release-serial"
sed -i 's/3\.1/3.1.1/' "$CASE/sys/etc/os-release"; update
cp "$T/old" "$CASE/boot/SYSTEM"
check "another update that is put back: 3.0 still has its line" "$(told) $(lines)" "3.0 (3000099) 4"
for k in d e f; do system $k "$CASE/from"; cp "$CASE/from" "$CASE/boot/SYSTEM"; update; done
check "it does not grow: four versions at the most" "$(told) $(lines)" "3.1.1 (3010199) 5"

setup other 3000099 3.0 a; system b "$CASE/boot/SYSTEM"; update
check "a SYSTEM that is not that of the update: nothing is written" "$(told) $(ls "$CASE/boot")" "not known SYSTEM"
setup unmounted 3000099 3.0 a; : > "$CASE/mounts"; update
check "nor where the system of the update cannot be read" "$(told) $(ls "$CASE/boot")" "not known SYSTEM"
setup own "" "" a; update
check "a build without a version of LibreELEC Hades: no file" "$(ls "$CASE/boot")" "SYSTEM"
setup odd 3000099 '3.0 $(reboot)' a; update
check "a version that is not one: no file" "$(ls "$CASE/boot")" "SYSTEM"
setup locked 3000099 3.0 a; LOCKED=1 update
check "a boot partition that cannot be made writable: it stays as it is, and the update ends well" "$(ls "$CASE/boot") $(tail -n 1 "$CASE/update.out")" "SYSTEM exit 0"
setup junk 3000099 3.0 a; head -c 3000 /dev/urandom > "$CASE/boot/VERSION.TXT"; update
check "a damaged file is made again" "$(told) $(lines)" "3.0 (3000099) 2"

echo "version-file: $ok checks passed, $bad failed"
[ $bad = 0 ]
