#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# fs_resize_test.sh <busybox> <fs-resize> <work folder>
#
# (2.0) What the first start of a new installation does with the secret of the drive (linux-9930) when it makes the
# storage again (packages/sysutils/busybox/scripts/fs-resize), run by the busybox given (the one of the image): a copy of
# the script with its paths put in a folder of the case (each one checked to be put: never the /storage, /flash, /sys,
# /run or /proc of this computer), and stand-ins for mount, umount, parted, mke2fs, e2fsck, blkid, sync, reboot and the
# kernel's file of the drive (drive_order). The storage before mke2fs is a folder, the one after it another.
#   1  a file of the drive's secrets there (the installer for Windows made it: a map and 16 places), the drive proven:
#      all of it written over with zeros before mke2fs, and a new one in the new file system, a file of 69632 zeros
#      that the kernel is asked to write the secret in, after mke2fs and e2fsck, in a folder of root's only; said in
#      fs-resize.log; the file in one write, as the seal takes one of few runs of blocks
#   2  no secret there, the drive taken as before: a new one; 3 allowed at the computer: a new one
#   4  a start that cannot be proven, and 5 one without a list (no /dev/.hades_drive_how): the secret there written over,
#      no new one
#   6  a link in the place of the secret, and 7 in the place of its folder: nothing written through either (busybox's
#      stat -t does not follow a link: the size of a link is never 69632, so the test of 6 holds without the script's
#      own -L, which is kept as what it says)
#   8  the kernel could not write the list: said in fs-resize.log and in the kernel log
#   9  the key slot of Secure Boot there too: carried across as before, and the drive gets its new secret beside it
#   10 a storage already used (Kodi's folder in it): nothing made again, the secret as it was
# (3.0) And with what was answered in the installer (/storage/.hades-setup/answers), which hades-first-setup, from the
# folder of fs-resize, carries across:
#   11 answers there: the same file in the new file system, its folder and it root's only, the old one written over with
#      zeros before mke2fs, nothing left in RAM; said in the kernel log
#   12 an empty one: written over, and no file, no mount and no word in the new storage: it is as before 3.0
#   13 a link in the place of the file, and 14 in the place of its folder: neither read nor written through
#   15 a file of another size, and 16 of another first line: written over, not carried
#   17 a new file system that cannot be mounted: said, nothing left in RAM
#   18 a storage already used: the answers as they were
#   19 the power cut at each command from mke2fs on (a copy leaves half of its file): the answers whole, or a file that the
#      settings add-on does not take, and never another one beside it, which nobody would remove
# (3.0.1) And with the boot menus of a new installation: HDR over HDMI on Intel HD and UHD 6xx is turned on there, once:
#   20 a new storage: asked of internal-disks once, with the boot partition read-only again, before the restart, and said
#      in the kernel log; where the partition of the storage is not known too; 21 a storage already used: not asked
# Then each mutation of the scripts (below) must fail a check: "mutation Fn caught", or "MUTATION Fn ... not caught".
# The last line: "fs-resize: N checks passed, M failed".
set -u
export LC_ALL=C
BB=${1:-} SRC=${2:-} W=${3:-}
SETUP=$(dirname "$SRC")/hades-first-setup
[ -x "$BB" ] && [ -f "$SRC" ] && [ -f "$SETUP" ] && [ -n "$W" ] || { echo "usage: $0 <busybox> <fs-resize> <work folder>"; exit 2; }
case "$W" in /tmp/* | /home/*) ;; *) echo "FAIL 0 work folder not under /tmp or /home: $W"; exit 1 ;; esac
PASS=0 FAILS=0 QUIET=0
check() {
  if [ "$2" = "$3" ]; then PASS=$((PASS + 1)); [ $QUIET = 1 ] || echo "ok   $1: \"$3\""
  else FAILS=$((FAILS + 1)); [ $QUIET = 1 ] || echo "FAIL $1: \"$3\" (must be \"$2\")"; fi
}
rm -rf -- "$W"
mkdir -p "$W/bin" || exit 1
for a in $("$BB" --list); do ln -s "$BB" "$W/bin/$a"; done

# the copy of the script $1 in $2, its paths in $TC (set when it runs) and the stand-ins first; 1 when a path is left
copy() {
  {
    cat << 'EOF'
mount() {
  case "$1" in
    -t)
      echo "mount $*" >> $TC/events
      [ ! -e $TC/no-mount ] || return 1
      rm -rf "$4"; ln -s $TC/newfs "$4" ;;
    -o) echo "${2#remount,}" > $TC/flash-is ;;
  esac
  return 0
}
umount() {
  echo "umount $*" >> $TC/events
  case "$1" in
    /dev/*) mv $TC/storage $TC/oldfs ;;
    *) rm -f "$1" ;;
  esac
}
parted() { echo "parted" >> $TC/events; }
mke2fs() {
  local f=$TC/oldfs/.hades-secureboot/drive g=$TC/oldfs/.hades-setup/answers
  echo "mke2fs" >> $TC/events
  if [ -L "$g" ]; then echo link; elif [ ! -f "$g" ]; then echo none
  elif [ -z "$(head -c 4096 "$g" | tr -d '\000')" ]; then echo zeros; else echo answers; fi > $TC/setup-at-mke2fs
  # (what of the secret is left in the blocks that the new file system does not use)
  if [ -L "$f" ]; then echo link; elif [ ! -f "$f" ]; then echo none
  elif [ -z "$(tr -d '\000' < "$f")" ]; then echo zeros; else echo secret; fi > $TC/at-mke2fs
  rm -rf $TC/newfs; mkdir $TC/newfs
}
e2fsck() { echo "e2fsck" >> $TC/events; ls -l $TC/run/hades-setup-answers 2>/dev/null | cut -c1-10 > $TC/kept-mode; }
blkid() { case "$*" in *LABEL*) echo STORAGE ;; *UUID*) echo 0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d ;; esac; }
# the power goes at the command number $TC/cut of those that come after mke2fs
cut_here() {
  [ -s $TC/cut ] && [ -e $TC/newfs ] || return 1
  echo x >> $TC/steps
  [ "$(wc -l < $TC/steps)" -eq "$(cat $TC/cut)" ]
}
gone() { kill -9 $$; exit 1; }
sync() { ! cut_here || gone; }
cp() { ! cut_here || { head -c 2048 "$1" > "$2"; gone; }; command cp "$@"; }
mkdir() { ! cut_here || gone; command mkdir "$@"; }
mv() { ! cut_here || gone; command mv "$@"; }
rm() { ! cut_here || gone; command rm "$@"; }
dd() { ! cut_here || gone; echo "$*" >> $TC/dd.log; command dd "$@"; }
md5sum() { ! cut_here || gone; command md5sum "$@"; }
reboot() { exit 0; }
date() { echo 2026-12-15T00:00:00+00:00; }
drive_order_stand_in() {
  echo "order $1" >> $TC/events
  cat $TC/drive-answer 2>/dev/null || echo "made 1a2b3c4d-0002-4000-8000-00000000aa02"
}
EOF
    sed -e 's|/storage|$TC/storage|g' -e 's|/flash|$TC/flash|g' -e 's|/proc/|$TC/proc/|g' -e 's|/sys/|$TC/sys/|g' \
      -e 's|/run/|$TC/run/|g' -e 's|/dev/kmsg|$TC/kmsg|g' -e 's|/dev/\.hades|$TC/dev/.hades|g' \
      -e 's|/usr/lib/libreelec/|$TC/lib/|g' -e 's|\$(drive_order |$(drive_order_stand_in |g' "$1"
  } > "$2"
  ! grep -v '^ *#' "$2" | sed 's|\$TC/[^ "]*||g' | grep -E '(^|[^A-Za-z_])/(storage|flash|proc|sys|run|usr)([/ "]|$)|/dev/kmsg|/dev/\.hades' |
    grep -q .
}

# a new case: the storage of a first start (/dev/sdc2, the 2nd partition of sdc) with what $2 says the drive got
case_new() { # <name> <how>
  TC=$W/$1
  rm -rf -- "$TC"  # (nothing of the run before this one, of which the mutations are the later ones)
  mkdir -p "$TC/storage" "$TC/flash" "$TC/proc" "$TC/sys/devices/sdc/sdc2" "$TC/sys/class/block" "$TC/sys/kernel/security/hades" \
    "$TC/run" "$TC/dev" "$TC/lib"
  : > "$TC/storage/.please_resize_me"
  : > "$TC/flash/FIRSTRUN.TXT"
  echo 2 > "$TC/sys/devices/sdc/sdc2/partition"
  ln -s ../../devices/sdc/sdc2 "$TC/sys/class/block/sdc2"
  : > "$TC/sys/kernel/security/hades/drive"
  echo "/dev/sdc2 $TC/storage ext4 rw,noatime 0 0" > "$TC/proc/mounts"
  printf '%s\n' 'hidecursor() { :; }' 'screen_new() { :; }' 'screen_line() { :; }' 'screen_on() { :; }' 'StartProgress() { [ "$1" = spinner ] && [ -n "${3:-}" ] && eval "$3"; return 0; }' > "$TC/lib/functions"
  : > "$TC/lib/hades-bootnext"
  printf '%s\n' 'echo "$* $(cat $TC/flash-is)" >> $TC/menus' 'echo on' > "$TC/lib/internal-disks"
  cp "$W/first-setup" "$TC/lib/hades-first-setup"
  [ -n "$2" ] && echo "$2" > "$TC/dev/.hades_drive_how"
  : > "$TC/events"
}
secret() { # a secret of the drive in the storage of the case
  mkdir -p "$TC/storage/.hades-secureboot"
  head -c 69632 /dev/zero | tr '\000' s > "$TC/storage/.hades-secureboot/drive"
}
answers() { # answers of the installer in the storage of the case, with <text> after the first line, of <bytes>
  mkdir -p "$TC/storage/.hades-setup"
  { printf 'hades-setup-slot 1\n%s' "$1"; head -c 4096 /dev/zero | tr '\000' '\n'; } | head -c "${2:-4096}" > "$TC/storage/.hades-setup/answers"
}
setup_now() { # what is in the new storage, what was in the old one when mke2fs ran, what is left in RAM, the kernel log
  local f=$TC/newfs/.hades-setup/answers
  echo "$([ -e "${f%/*}" ] && echo new || echo none) $(cat "$TC/setup-at-mke2fs" 2>/dev/null) $(ls "$TC/run" | grep -c setup-answers) $(sed -n 's/^hades-first-setup: the answers of the installer //p' "$TC/kmsg" 2>/dev/null)"
}
run() {
  ( cd "$TC" && umask 022 && TC=$TC PATH=$W/bin "$W/bin/sh" "$S" ) > "$TC/out" 2>&1
}
# the events, one word each, in their order
events() { awk '{ print ($1 == "order" || $1 == "mount" && $2 == "-t") ? $1 " " $2 : $1 }' "$TC/events" | tr '\n' '|' | sed 's/|$//'; }
says() { grep -c -F "$1" "$TC/flash/fs-resize.log" 2>/dev/null || echo 0; }
new_file() { [ -f "$TC/newfs/.hades-secureboot/drive" ] && echo there || echo none; }

checks() { # <fs-resize> <hades-first-setup>
  S=$W/fs-resize
  if ! copy "$1" "$S" || ! copy "$2" "$W/first-setup"; then
    check "0 the copy has none of the paths of this computer" yes no
    return
  fi
  local x

  case_new c1 proven; secret; run
  check "1 the file written over with zeros before mke2fs, every place of it" zeros "$(cat "$TC/at-mke2fs")"
  check "1 a new one, after mke2fs and e2fsck: a file of 69632 zeros, root's only" \
    "umount|parted|mke2fs|e2fsck|mount -t|order make|umount" "$(events)"
  check "1 the kernel asked about the file in the new file system" "order make $TC/run/hades-drive-mnt/.hades-secureboot/drive" \
    "$(grep '^order ' "$TC/events")"
  x=$TC/newfs/.hades-secureboot
  check "1 the file the kernel was asked to write in: 69632 zeros, its folder and it root's only" "69632 zeros 700 600" \
    "$(stat -c %s "$x/drive" 2>/dev/null) $([ -z "$(tr -d '\000' < "$x/drive" 2>/dev/null)" ] && echo zeros) $(stat -c '%a' "$x" "$x/drive" 2>/dev/null | tr '\n' ' ' | sed 's/ $//')"
  check "1 written at once, so that its blocks are one run" "bs=69632 count=1 conv=fsync" \
    "$(sed -n 's/^.* of=[^ ]*hades-drive-mnt[^ ]* //p' "$TC/dd.log")"
  check "1 said, the file system left unmounted" "1 1 0" \
    "$(says "the secret of the drive is written over with zeros") $(says "the drive has a new secret in the new file system, and its entry in the list of this computer (PARTUUID 1a2b3c4d-0002-4000-8000-00000000aa02)") $([ -L "$TC/run/hades-drive-mnt" ] && echo 1 || echo 0)"

  case_new c2 chosen; run
  x="$(cat "$TC/at-mke2fs") $(grep -c '^order make ' "$TC/events") $(new_file)"
  case_new c3 confirmed; secret; run
  check "2 taken as before, no secret there; 3 allowed at the computer, a secret there: a new one" \
    "none 1 there zeros 1 there" "$x $(cat "$TC/at-mke2fs") $(grep -c '^order make ' "$TC/events") $(new_file)"

  case_new c4 asked; secret; run
  x="$(cat "$TC/at-mke2fs") $(grep -c '^order ' "$TC/events") $(new_file)"
  case_new c5 ""; secret; run
  check "4 a start that cannot be proven, 5 no list: the secret written over, no new one" \
    "zeros 0 none zeros 0 none" "$x $(cat "$TC/at-mke2fs") $(grep -c '^order ' "$TC/events") $(new_file)"

  case_new c6 proven; mkdir -p "$TC/storage/.hades-secureboot"; head -c 4096 /dev/zero | tr '\000' k > "$TC/victim"
  ln -s ../../victim "$TC/storage/.hades-secureboot/drive"; run
  check "6 a link in the place of the secret: not written through" "link kkkk" "$(cat "$TC/at-mke2fs") $(head -c 4 "$TC/victim")"
  case_new c7 proven; mkdir -p "$TC/elsewhere"; head -c 69632 /dev/zero | tr '\000' k > "$TC/elsewhere/drive"
  ln -s ../elsewhere "$TC/storage/.hades-secureboot"; run
  check "7 a link in the place of its folder: not written through" "kkkk" "$(head -c 4 "$TC/elsewhere/drive")"

  case_new c8 chosen; echo "unusable efi-write" > "$TC/drive-answer"; run
  check "8 the kernel could not write the list: said in fs-resize.log and in the kernel log" "1 1" \
    "$(says "the drive could not be given a secret in the new file system (unusable efi-write)") $(grep -c -F "hades-drive: the drive could not be given a secret in the new storage (unusable efi-write)" "$TC/kmsg" 2>/dev/null || echo 0)"

  case_new c9 proven; secret
  { echo "hades-secureboot-slot 1"; head -c 4072 /dev/zero | tr '\000' K; } > "$TC/storage/.hades-secureboot/key"
  x=$(md5sum < "$TC/storage/.hades-secureboot/key"); run
  check "9 the key slot carried across as before, the secret made beside it" "yes 1 there" \
    "$([ "$(md5sum < "$TC/newfs/.hades-secureboot/key" 2>/dev/null)" = "$x" ] && echo yes) $(grep -c '^order make ' "$TC/events") $(new_file)"

  case_new c10 proven; secret; mkdir -p "$TC/storage/.kodi"; run
  check "10 a storage already used: nothing made again, the secret as it was" "0 ssss" \
    "$(grep -c -E '^(mke2fs|order)' "$TC/events") $(head -c 4 "$TC/storage/.hades-secureboot/drive")"

  local a='language=es_es
wifi-name=Casa
wifi-key=not a real one
'
  case_new c11 ""; answers "$a"; x=$(md5sum < "$TC/storage/.hades-setup/answers"); run
  check "11 the answers in the new storage, the old ones written over before mke2fs, none in RAM, said" \
    "new zeros 0 are in the new storage" "$(setup_now)"
  check "11 the same file, nothing beside it, its folder and it root's only; the new file system left unmounted" "yes answers 700 600 0" \
    "$([ "$(md5sum < "$TC/newfs/.hades-setup/answers" 2>/dev/null)" = "$x" ] && echo yes) $(ls -A "$TC/newfs/.hades-setup" 2>/dev/null) $(stat -c '%a' "$TC/newfs/.hades-setup" "$TC/newfs/.hades-setup/answers" 2>/dev/null | tr '\n' ' ' | sed 's/ $//') $([ -L "$TC/run/hades-setup-mnt" ] && echo 1 || echo 0)"
  check "11 in its order" "umount|parted|mke2fs|e2fsck|mount -t|umount" "$(events)"
  check "11 the copy in RAM was root's only" "-rw-------" "$(cat "$TC/kept-mode" 2>/dev/null)"
  case_new c12 ""; answers ""; run
  check "12 nothing answered: written over, the new storage as before 3.0, not mounted, no word" "none zeros 0  umount|parted|mke2fs|e2fsck" \
    "$(setup_now) $(events)"
  case_new c13 ""; mkdir -p "$TC/storage/.hades-setup"; answers "$a"; mv "$TC/storage/.hades-setup/answers" "$TC/victim"
  ln -s ../../victim "$TC/storage/.hades-setup/answers"; run
  check "13 a link in the place of the file: neither read nor written through" "none link 0  hades" "$(setup_now) $(head -c 5 "$TC/victim")"
  case_new c14 ""; answers "$a"; mv "$TC/storage/.hades-setup" "$TC/elsewhere"; ln -s ../elsewhere "$TC/storage/.hades-setup"; run
  check "14 a link in the place of its folder: neither read nor written through" "none 0 hades" \
    "$(setup_now | cut -d' ' -f1,3) $(head -c 5 "$TC/elsewhere/answers")"
  case_new c15 ""; answers "$a" 4095; run
  x=$(setup_now)
  case_new c16 ""; answers "$a"; sed -i '1s/1$/2/' "$TC/storage/.hades-setup/answers"; run
  check "15 of another size, 16 of another first line: written over, not carried" "none zeros 0  none zeros 0 " "$x $(setup_now)"
  case_new c17 ""; answers "$a"; : > "$TC/no-mount"; run
  check "17 the new storage cannot be mounted: said, nothing left in RAM" "none zeros 0 could not be put in the new storage" "$(setup_now)"
  case_new c18 ""; answers "$a"; x=$(md5sum < "$TC/storage/.hades-setup/answers"); mkdir -p "$TC/storage/.kodi"; run
  check "18 a storage already used: the answers as they were" yes "$([ "$(md5sum < "$TC/storage/.hades-setup/answers")" = "$x" ] && echo yes)"

  local n=0 bad="" half=no f
  while [ $n -lt 60 ]; do
    n=$((n + 1))
    case_new c19 ""; answers "$a"; x=$(md5sum < "$TC/storage/.hades-setup/answers"); echo $n > "$TC/cut"; run
    f=$TC/newfs/.hades-setup
    [ -z "$(ls -A "$f" 2>/dev/null | grep -v '^answers$')" ] || bad="$bad $n:beside"
    if [ -e "$f/answers" ]; then
      if [ "$(stat -c %s "$f/answers")" != 4096 ]; then half=yes
      elif [ "$(md5sum < "$f/answers")" != "$x" ]; then bad="$bad $n:another"; fi
    fi
    [ "$(wc -l < "$TC/steps")" -ge $n ] || break
  done
  check "19 the power cut at each command: the answers whole or not taken, nothing beside them; one in the copy; whole with no cut" \
    "none yes yes yes" "${bad:-none} $half $([ $n -gt 6 ] && [ $n -lt 60 ] && echo yes) $([ "$(md5sum < "$f/answers" 2>/dev/null)" = "$x" ] && echo yes)"

  case_new c20 proven; run
  x="$(cat "$TC/menus" 2>/dev/null) $(grep -c '^hades: HDR over HDMI on Intel .*: on $' "$TC/kmsg")"
  case_new c20b proven; rm "$TC/sys/class/block/sdc2"; run
  check "20 a new installation: HDR on Intel turned on once, the boot partition read-only; the partition not known too" \
    "option i915.hdmi_hdr_gmp on ro 1 option i915.hdmi_hdr_gmp on ro" "$x $(cat "$TC/menus" 2>/dev/null)"
  case_new c21 proven; mkdir "$TC/storage/.kodi"; run
  check "21 a storage already used: as it was" none "$(cat "$TC/menus" 2>/dev/null || echo none)"
}

checks "$SRC" "$SETUP"
TOTAL_PASS=$PASS TOTAL_FAILS=$FAILS
QUIET=1
# (the same scripts once more, as the mutations are run: nothing fails by itself there)
PASS=0 FAILS=0
checks "$SRC" "$SETUP" > "$W/mut.log" 2>&1
[ $FAILS = 0 ] || { echo "MUTATION none: $FAILS checks fail without one"; TOTAL_FAILS=$((TOTAL_FAILS + 1)); }
while IFS='|' read -r m prog; do
  [ -n "$m" ] || continue
  # (a mutation S is of hades-first-setup, the others are of fs-resize)
  a=$SRC b=$SETUP
  case $m in S*) b=$W/first-setup.$m; sed -e "$prog" "$SETUP" > "$b"; same=$SETUP mut=$b ;;
    *) a=$W/fs-resize.$m; sed -e "$prog" "$SRC" > "$a"; same=$SRC mut=$a ;; esac
  if cmp -s "$mut" "$same"; then echo "MUTATION $m (its text is no longer in the script) not caught"; TOTAL_FAILS=$((TOTAL_FAILS + 1)); continue; fi
  PASS=0 FAILS=0
  checks "$a" "$b" > "$W/mut.log" 2>&1
  if [ $FAILS -gt 0 ]; then
    echo "mutation $m caught ($FAILS checks)"
  else
    echo "MUTATION $m ($prog) not caught"; TOTAL_FAILS=$((TOTAL_FAILS + 1))
  fi
done << 'MUT'
F1|s/^      dd if=\/dev\/zero of=\$DRIVE_SLOT bs=4096 count=17 conv=notrunc,fsync 2>\/dev\/null$/      :/
F2|s/^    if \[ -f \$DRIVE_SLOT \] \&\& \[ ! -L \$DRIVE_SLOT \] \&\& \[ ! -L \/storage\/.hades-secureboot \] \&\&$/    if [ -f $DRIVE_SLOT ] \&\& [ ! -L $DRIVE_SLOT ] \&\&/
F3|s/^      proven | chosen | confirmed)$/      *)/
F4|s/^            DRIVE_SAID=\$(drive_order "make \$DRIVE_NEW")$/            :/
F5|s/^          if ( umask 077 \&\& mkdir -p \$DRIVE_MNT/          if ( mkdir -p $DRIVE_MNT/
F6|s/^      proven | chosen | confirmed)$/      proven | confirmed)/
F7|s/^  DRIVE_HOW=\$(cat \/dev\/.hades_drive_how 2>\/dev\/null)$/  DRIVE_HOW=proven/
F8|s/^      dd if=\/dev\/zero of=\$DRIVE_SLOT bs=4096 count=17 conv=notrunc,fsync 2>\/dev\/null$/      dd if=\/dev\/zero of=$DRIVE_SLOT bs=4096 count=1 conv=notrunc,fsync 2>\/dev\/null/
F9|s/^               dd if=\/dev\/zero of=\$DRIVE_NEW bs=69632 count=1 conv=fsync 2>\/dev\/null ) \&\& sync; then$/               dd if=\/dev\/zero of=$DRIVE_NEW bs=4096 count=1 conv=fsync 2>\/dev\/null ) \&\& sync; then/
F10|/hades-first-setup take$/d
F11|/hades-first-setup put \$PART$/d
F12|s/of=\$DRIVE_NEW bs=69632 count=1 /of=$DRIVE_NEW bs=4096 count=17 /
F13|/^  new_installation$/d
F14|s/^  mount -o remount,ro \/flash$/  new_installation; &/
F15|s/^  LOG=\/flash\/fs-resize.log$/&; new_installation/
S1|s/^      wipe \$SLOT$/      :/
S2|s/ \&\& \[ ! -L \$SLOT \]//
S3|s/ \&\& \[ ! -L \/storage\/.hades-setup \]//
S4|s/^      if answers \$SLOT \&\& \[ -n .*; then$/      if answers $SLOT; then/
S5|s/^      if answers \$SLOT \&\& /      if /
S6|s/^        ( umask 077 \&\& cp \$SLOT \$KEPT )/        ( umask 022 \&\& cp $SLOT $KEPT )/
S7|s/^      if ( umask 077 \&\& mkdir/      if ( mkdir/
S8|s/^    rm -f \$KEPT$/    :/
S9|s/cp \$KEPT \$new )/cp $KEPT $new.new \&\& mv $new.new $new )/
MUT
echo "fs-resize: $TOTAL_PASS checks passed, $TOTAL_FAILS failed"
[ $TOTAL_FAILS = 0 ]
