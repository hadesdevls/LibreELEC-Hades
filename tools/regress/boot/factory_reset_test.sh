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
# drive first. Then the whole script, from a copy with its paths put in a folder of the case (each one checked to be
# put), "-b" of the target as "-n" (no block device here), and stand-ins for logger, blkid, umount, mke2fs, tune2fs,
# sync and reboot: what could not be done goes to the journal (logger), to Kodi (a line "reset: failed (...)" in
# /storage/.hades-requests/result) and never "done!" in its place: a soft reset of what is there (a folder of the three
# that is not there is no error, nor a line in the journal), one that cannot remove all of it; a hard reset of an ext4 storage, which the init
# makes before the seal (nothing here writes the partition: no umount, mke2fs nor tune2fs, as under the seal it could
# not), and one of another storage, whose files are removed, and one that cannot remove all of them. What could not be
# removed is what is left: the find of busybox says it, but its status stays 0. And what the screen says meanwhile. Then each mutation of the script (below) must fail a
# check: "mutation Rn caught", or "MUTATION Rn ... not caught". The last line: "factory-reset: N checks passed, M
# failed".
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

# the whole script, a copy of $1 at $W/whole/factory-reset
copy() {
  local c=$W/whole
  rm -rf -- "$c"
  mkdir -p "$c/lib" "$c/run" "$c/proc" "$c/storage"
  printf '%s\n' 'hidecursor() { :; }' 'StartProgress() { echo "start $2" >> $C/progress; echo "$1" >> $C/screen; }' \
    'StopProgress() { echo "stop $1" >> $C/progress; }' 'screen_lang() { echo es_es; }' 'screen_on() { :; }' \
    'screen_new() { echo "$*" >> $C/screen; }' 'screen_line() { echo "$*" >> $C/screen; }' > "$c/lib/functions"
  : > "$c/lib/hades-bootnext"
  {
    echo 'C=$C'
    echo 'logger() { if [ $# -gt 4 ]; then echo "logger $5" >> $C/journal; else echo "logger: $(tr "\n" " ")" >> $C/journal; fi; }'
    echo 'blkid() { cat $C/type; }'
    echo 'umount() { echo umount >> $C/events; }'
    echo 'mke2fs() { echo mke2fs >> $C/events; return 1; }'
    echo 'tune2fs() { echo tune2fs >> $C/events; return 1; }'
    echo 'sync() { :; }'
    echo 'reboot() { echo reboot >> $C/events; }'
    sed -e 's|/usr/lib/libreelec/|$C/lib/|g' -e 's|\([ =">]\)/storage|\1$C/storage|g' -e 's|\([ ="]\)/run/|\1$C/run/|g' \
        -e 's|\([ =]\)/proc/|\1$C/proc/|g' -e 's|/bin/sh |sh |g' -e 's|-b "${target}"|-n "${target}"|' "$1"
  } > "$c/factory-reset"
  ! grep -v '^ *#' "$c/factory-reset" | sed 's|\$C/[^ "]*||g' |
    grep -E '(^|[^A-Za-z_])/(proc|sys|run|storage|flash|usr/lib|bin/sh)([/ "]|$)' | grep -q .
}
# one start of the copy: the storage of the case, mounted from /dev/sdc2, its file system $1; then the mark $2
whole() {
  local c=$W/whole
  rm -rf -- "$c/storage" "$c/progress" "$c/screen" "$c/journal" "$c/events" "$c/run/"*
  mkdir -p "$c/storage/.cache" "$c/storage/.config/x" "$c/storage/.kodi/addons"
  echo a > "$c/storage/.config/x/a"; echo b > "$c/storage/.kodi/addons/b"; echo d > "$c/storage/data"
  echo "boot=UUID=0A1B-2C3D disk=UUID=0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d quiet" > "$c/proc/cmdline"
  echo "/dev/sdc2 $c/storage $1 rw,noatime 0 0" > "$c/proc/mounts"
  echo "$1" > "$c/type"
  : > "$c/storage/.cache/$2"
}
run_whole() { ( cd "$W/whole" && C=$W/whole PATH=$W/bin "$BB" sh "$W/whole/factory-reset" ) > "$W/whole/out" 2>&1; }
said() { # what it showed, what went to the journal and to Kodi, what wrote the partition
  local c=$W/whole
  echo "$(grep '^stop ' "$c/progress" 2>/dev/null | tr '\n' '|')journal=$(cat "$c/journal" 2>/dev/null | grep -c .)" \
    "kodi=$(cat "$c/storage/.hades-requests/result" 2>/dev/null)" \
    "partition=$(cat "$c/events" 2>/dev/null | grep -c -v reboot)"
}
shown() { tr '\n' ',' < "$W/whole/screen"; } # (the numbers of its texts: LibreELEC-settings)
left() { (cd "$W/whole/storage" && find . -mindepth 1 ! -path './.hades-requests*' | sort | tr '\n' ' '); }

whole_checks() {
  local c=$W/whole x
  if ! copy "$1"; then
    check "whole 0 the copy has none of the paths of this computer" yes no
    return
  fi
  whole ext4 reset_soft; run_whole
  check "whole 1 a soft reset: the settings removed, the rest kept; done" \
    "stop done!|journal=0 kodi= partition=0 ./.cache ./.config ./.kodi ./data " "$(said) $(left)"
  check "whole 1 on the screen: what goes on, and what the count is for" \
    "ring es_es,title 34730,line 34731,spinner,ring es_es,title 34730,line 34729,countdown," "$(shown)"
  whole ext4 reset_soft; rm -r "$c/storage/.kodi"; run_whole
  check "whole 2 a soft reset without Kodi's folder: no error" "stop done!|journal=0 kodi= partition=0" "$(said)"
  whole ext4 reset_soft; rm -r "$c/storage/.kodi"
  mkdir "$c/storage/.config/kept"; echo k > "$c/storage/.config/kept/k"; chmod 555 "$c/storage/.config/kept"
  run_whole; chmod 755 "$c/storage/.config/kept"
  check "whole 3 a soft reset that cannot remove all: failed, in the journal and for Kodi, never done" \
    "stop FAILED (the journal says why)|journal=2 kodi=reset: failed (not all of the settings could be removed) partition=0" "$(said)"
  check "whole 3 on the screen: that not everything went, and that stays with the count" \
    "ring es_es,title 34730,line 34731,spinner,ring es_es,title 34730,line 34778,countdown," "$(shown)"
  check "whole 3 the journal: what could not be removed, not Kodi's folder that is not there" "kept/k 0" \
    "$(grep -o 'kept/k' "$c/journal" | head -n 1) $(grep -c 'No such file' "$c/journal")"
  whole ext4 reset_hard; run_whole
  check "whole 4 a hard reset of an ext4 storage: the init makes it, nothing here writes the partition; failed, said" \
    "stop FAILED (the journal says why)|journal=1 kodi=reset: failed (the hard reset of an ext4 storage is made by the init when the system starts, and it did not make it) partition=0 ./.cache ./.config ./.config/x ./.config/x/a ./.kodi ./.kodi/addons ./.kodi/addons/b ./data " \
    "$(said) $(left)"
  whole nfs reset_hard; run_whole
  check "whole 5 a hard reset of another storage: all of it removed; done" "stop done!|journal=0 kodi= partition=0 " "$(said) $(left)"
  whole nfs reset_hard; chmod 555 "$c/storage/.kodi/addons"; run_whole; chmod 755 "$c/storage/.kodi/addons"
  check "whole 6 a hard reset of another storage that cannot remove all: failed, in the journal and for Kodi, never done" \
    "stop FAILED (the journal says why)|journal=2 kodi=reset: failed (not all of the storage could be removed) partition=0 ./.kodi ./.kodi/addons ./.kodi/addons/b " \
    "$(said) $(left)"
}
whole_checks "$S"
TOTAL_PASS=$PASS TOTAL_FAILS=$FAILS
QUIET=1
while IFS='|' read -r m prog; do
  [ -n "$m" ] || continue
  sed -e "$prog" "$S" > "$W/factory-reset.$m"
  if cmp -s "$W/factory-reset.$m" "$S"; then echo "MUTATION $m (its text is no longer in the script) not caught"; TOTAL_FAILS=$((TOTAL_FAILS + 1)); continue; fi
  PASS=0 FAILS=0
  whole_checks "$W/factory-reset.$m" > "$W/mut.log" 2>&1
  if [ $FAILS -gt 0 ]; then
    echo "mutation $m caught ($FAILS checks)"
  else
    echo "MUTATION $m ($prog) not caught"; TOTAL_FAILS=$((TOTAL_FAILS + 1))
  fi
done << 'MUT'
R1|s/StopProgress "FAILED (the journal says why)"/StopProgress "done!"/
R2|s/^      failed "not all of the settings could be removed"$/      :/
R3|s/^      failed "the hard reset of an ext4 storage is made by the init when the system starts, and it did not make it"$/      umount \/storage\/; mke2fs -t ext4 -m 0 "${target}" \&>\/dev\/null/
R4|s/^  logger -t factory-reset -p user.err "\$1"$/  :/
R5|s/^  ( umask 077 \&\& mkdir -p \/storage\/.hades-requests \&\& echo "reset: failed (\$1)" >>\/storage\/.hades-requests\/result )$/  :/
R6|s/^      \[ -d "\$d" \] \&\& set -- "\$@" "\$d"$/      set -- "$@" "$d"/
R7|s/^  \[ -z "\$(find "\$@" -mindepth 1 2>\/dev\/null | head -n 1)" \]$/  :/
R8|s/^      failed "not all of the storage could be removed"$/      :/
R9|s/^    \[ -n "\$FAILED" \] || show_reset_screen 34730 34729$/    :/
R10|s/^    \[ -n "\$FAILED" \] || show_reset_screen 34730 34729$/    show_reset_screen 34730 34729/
MUT
PASS=$TOTAL_PASS FAILS=$TOTAL_FAILS
echo "factory-reset: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
