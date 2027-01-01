#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# seal_init_test.sh <busybox> <init> <work folder> <hades-verity> <kernel line> <menus folder>...
#
# (2.0) What the init of the initramfs (packages/sysutils/busybox/scripts/init) decides before the seal from the boot
# partition and the storage, run by the busybox given (the one of the initramfs, which runs the init):
#   line      hades_menu_lines and hades_line_check: whether the kernel line of this start is a line of the boot menus of
#             /flash, and the line of the entry that they start by themselves. <kernel line> is the kernel's own line
#             (its CONFIG_CMDLINE, which comes first), and must be the init's. Each menus folder (syslinux.cfg and
#             EFI_BOOT_grub.cfg: those that scripts/mkimage of the tree writes, and those of older images) is read as it
#             is and with the entry that shows the internal disks as the default (as internal-disks leaves the menus
#             while the system is started by it): every line of them, as the kernel gets it (its own line first, and
#             BOOT_IMAGE= from the loader, at the start or at the end), is in the menus, and only the default's is the
#             default; a line edited at the menu (a word added, the last one taken away, one changed, the line cut short,
#             nothing but the kernel's own line) is in none. The menus of the first folder are read too with ends of
#             line CR LF, keywords in lower case, tabs and runs of spaces, and "default=" without "set".
#   first     hades_first_start: a first start only with the mark of the boot partition (FIRSTRUN.TXT), the one of the
#             storage (.please_resize_me, a file, not a link) and a storage with nothing of Kodi or of the system in it
#             yet; otherwise a mark goes from either side, and the start is no first start; Live, the installer and a
#             start without a storage leave them.
#   writable  hades_writable_partitions: the partitions of the list of the storage ("writable ... part=<PARTUUID>") that
#             are there and alone with their PARTUUID, with a file system that can be checked, and not the EFI system
#             partition, a recovery or a Microsoft reserved one (GPT or MBR), asked for at the computer when they are
#             new, kept on the boot partition once allowed (the decision hades-writable, in two copies), and taken away
#             from it without a question when the list no longer names them; a list that is a link is not read. What a
#             release before 3.0 kept (one plain file) counts without Secure Boot; with it, it is asked for again.
#   films     (3.0) hades_films_partition: the space for films of the disk that the boot partition is on, the one partition
#             with its name there, that no other partition of the computer shares its PARTUUID with: its PARTUUID, which
#             the seal lets be written, and its name for udev; nothing in every other case, nor from another disk.
#   shell     hades_shell_allowed: a console of root before the seal only where starts without the seal were allowed
#             (hades-unsealed, the same way), or after a yes at the computer (shell, or rescue at an error), asked once in a start;
#             none while hades-confirm cannot run.
#   drive     hades_drive_keep: the secret of the drive (linux-9930) made where the start gives the drive one (a drive
#             taken as before, or allowed at the computer; a proven one whose file is gone), never in Live, never
#             through a link in the place of the file or of its folder; a file of the drive's secrets that is there (a
#             map and 16 places, 69632 bytes) left as it is, the kernel writing the place of this PC; a file that the
#             seal cannot keep (the kernel says so) or of another size never given to the seal, the first written over
#             with zeros and taken away (not in Live); a file whose place the kernel cannot use made again once; and the
#             seal's line: drive= with the file, and the lockdown to confidentiality in every sealed start. The kernel's
#             file of the drive is a stand-in (hades_drive_order). hades_drive_first: in the first start (not sealed),
#             whether fs-resize gives the drive a secret in the storage that it makes (/dev/.hades_drive_how: proven,
#             taken as before or allowed at the computer; not a start that cannot be proven, nor one without a list,
#             nor Live), nothing of an earlier start left.
#   reset     hades_hard_reset: the hard reset that the settings ask for (/storage/.cache/reset_hard), made before the
#             seal with an ext4 storage on a partition: the key slot of Secure Boot kept in memory and written over,
#             the file of the drive's secrets written over with zeros, every place, before mke2fs (with the UUID and the
#             label of before; tried twice; where either cannot be written over, nothing is made again, the file of the
#             secrets is left where it is, and it is told), then the key written back, in the new file system or,
#             where mke2fs failed, in the one of before; a storage that cannot be mounted again is an error of the start; the mark goes
#             whatever comes of it, and what failed is told when Kodi starts (HADES_RESET_RESULT). Never in Live nor
#             in the first start, nor with a storage of another file system or not on a partition (the factory-reset of
#             the system has those). Where the reset was made, the internal disks are hidden again after the requests
#             (hades_reset_hide), and the step comes right after hades_first_start. umount, mount, blkid and mke2fs
#             (hades_in_sysroot) are stand-ins.
#   off       (3.0) hades_protection and hades_off: what was chosen of the protection, kept on the boot partition like the
#             rest (the decision hades-protection); with Secure Boot, one that is not signed only raises it, and what
#             lowers it waits for a yes at the computer; damaged in both copies, nothing is lowered and what is new is
#             asked about. With every protection off, the real hades_confirm answers yes to every question that the init
#             has (all that its text names) without running the program of the questions; a clean start alone is still
#             offered by it, and as it comes, each question runs the program.
#   image     the file of the drive's secrets that scripts/mkimage (of the tree of the init) puts in the storage of the
#             image, its lines run in a folder of the case: 69632 bytes, root's only, a map with every place free, and
#             no block of 1024 bytes all zeros (the storage of the image has blocks of 1024 bytes, and populatefs leaves
#             a block of zeros out of the file: a hole, and the seal does not keep a file with one). The same lines with
#             places of zeros, and with a map of the version 2, must fail. Checked once, not for each mutation.
# The functions are taken from the init (each from "<name>() {" to its first "}" alone), with their variables; their
# absolute paths are moved under a folder of the case. hades-verity is the program of the tree, built for this machine
# (its decisions, without a key: those with one are the matter of system_start_test.py). mount, sync, hades_system
# (blkid), hades_confirm, hades_drive_setup (whether Secure Boot is on) and hades_seal_say are stand-ins. Then each
# mutation of the init (below) must fail a check: "mutation Mn caught", or
# "MUTATION Mn ... not caught". The last line: "seal-init: N checks passed, M failed".
set -u
export LC_ALL=C
BB=${1:-} INIT=${2:-} W=${3:-} VERITY=${4:-} KL=${5:-}
[ $# -ge 6 ] && [ -x "$BB" ] && [ -f "$INIT" ] && [ -x "$VERITY" ] && [ -n "$KL" ] ||
  { echo "usage: $0 <busybox> <init> <work folder> <hades-verity> <kernel line> <menus folder>..."; exit 2; }
shift 5
MENUS="$*"
case "$W" in /*/*) ;; *) echo "FAIL 0 the work folder must be an absolute path: $W"; exit 1 ;; esac
for m in $MENUS; do
  [ -f "$m/syslinux.cfg" ] && [ -f "$m/EFI_BOOT_grub.cfg" ] || { echo "FAIL 0 no menus in $m"; exit 1; }
done
PASS=0 FAILS=0 QUIET=0
ok() { PASS=$((PASS + 1)); [ $QUIET = 1 ] || echo "ok   $1"; }
fail() { FAILS=$((FAILS + 1)); [ $QUIET = 1 ] || echo "FAIL $1"; }
check() { if [ "$2" = "$3" ]; then ok "$1: $3"; else fail "$1: \"$3\" (must be \"$2\")"; fi; }

rm -rf -- "$W"
mkdir -p "$W/bin" || exit 1
for a in $("$BB" --list); do ln -s "$BB" "$W/bin/$a"; done
cp "$VERITY" "$W/bin/hades-verity" || exit 1
R=$W/root
FN=$W/functions.sh
FNS="hades_confirm_flash hades_with_efivars hades_decision hades_flash_open hades_decision_keep hades_decision_lines
  hades_decision_drop hades_protection hades_protection_set hades_protection_keep hades_off hades_entry_allowed hades_unsealed_always hades_menu_lines hades_line_check hades_first_start hades_writable_partitions hades_films_partition hades_films_is hades_partuuid hades_disk_of_part hades_shell_allowed hades_drive_wipe hades_drive_keep hades_drive_first hades_sb_slot_state hades_hard_reset hades_reset_hide"

# the functions of the init $1 into $FN, their absolute paths under $R; 1 when one is missing or a path is left
extract() {
  local fn
  {
    grep -E '^(HADES_KERNEL_LINE|HADES_FIRST_MARK|HADES_FIRST_START|HADES_EFIVARS|HADES_UNSEALED_TEXT|HADES_UNSEALED_IS|HADES_UNSEALED_OLD|HADES_PARTS_LIST|HADES_DRIVE_REL|HADES_DRIVE_SIZE|HADES_DRIVE_FILE|HADES_DRIVE_HOW_FILE|HADES_SB_SLOT_DIR|HADES_SB_SLOT|HADES_SB_MAGIC|HADES_RESET_MARK|HADES_RESET_DONE|HADES_RESET_RESULT|HADES_PROTECTION_READ|HADES_PROTECTION_OLD|HADES_FILMS_NAME|HADES_BOOT_SYS|HADES_LEVEL|HADES_NOTICES|HADES_ENTRY|HADES_ASK)=' "$1"
    for fn in $FNS; do
      awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$1"
    done
  } | sed -e 's|/proc/cmdline|$R/proc/cmdline|g' -e 's|/proc/mounts|$R/proc/mounts|g' -e 's|/sys/class/block/|$R/sys/class/block/|g' \
          -e 's|\([ =">]\)/tmp/|\1$R/tmp/|g' -e 's|^HADES_EFIVARS=/|HADES_EFIVARS=$R/|' -e 's|>/dev/kmsg|>>$R/kmsg|g' \
          -e 's|/sysroot/|$R/sysroot/|g' -e 's|\([ ="]\)/flash|\1$R/flash|g' -e 's|\([ ="]\)/storage|\1$R/storage|g' \
          -e 's|>/dev/console|>$R/console|g' -e 's|=/dev/\.hades_drive_how$|=$R/dev/.hades_drive_how|' \
          -e 's|^HADES_BOOT_SYS=/sys$|HADES_BOOT_SYS=$R/sys|' -e 's|>/dev/\.hades_films$|>$R/dev/.hades_films|' > "$FN"
  for fn in $FNS; do
    grep -q "^$fn() {\$" "$FN" || return 1
  done
  ! grep -v '^ *#' "$FN" | sed 's|\$R/[^ "]*||g' | grep -E '(^|[^A-Za-z_])/(proc|sys|sysroot|flash|storage|tmp|dev/console|dev/kmsg|dev/\.hades)([/ "_]|$)' |
    grep -q .
}

setup() {
  rm -rf -- "$R"
  mkdir -p "$R/proc" "$R/flash/EFI/BOOT" "$R/storage" "$R/sysroot/flash" "$R/sysroot/storage/.config" \
    "$R/sysroot/usr/bin" "$R/sysroot/usr/lib/libreelec" "$R/sys/class/block" "$R/dev" "$R/tmp"
}
# one start: the stand-ins, the functions, then $1
start() {
  rm -f "$R/kmsg" "$R/asked" "$R/mounts.log" "$R/system.log" "$R/orders" "$R/dd.log"
  cat > "$R/run.sh" << EOF
R=$R
LIVE=no
HADES_INSTALLER=no
disk=UUID=x
BOOT_STEP=hades_seal_prepare
mount() {
  echo "mount \$*" >> \$R/mounts.log
  [ -e \$R/mount-fails ] && return 1
  return 0
}
sync() { :; }
dd() { echo "\$*" >> \$R/dd.log; $W/bin/dd "\$@"; }
hades_seal_say() { echo "\$1" >> \$R/kmsg; }
hades_system() {
  local d x
  echo "\$*" >> \$R/system.log
  for x; do d=\$x; done
  case "\$*" in
    "blkid -p -o value -s TYPE "*) cat "\$R/dev/\${d##*/}.type" 2>/dev/null ;;
    "blkid -p -o value -s PART_ENTRY_TYPE "*) cat "\$R/dev/\${d##*/}.ptype" 2>/dev/null ;;
  esac
  return \$(cat \$R/system-rc 2>/dev/null || echo 0)
}
hades_protection_say() { echo said >> \$R/orders; }
hades_confirm() {
  echo "\$*" >> \$R/asked
  HADES_CONFIRM_KEEP=\$(cat \$R/confirm-keep 2>/dev/null)
  return \$(cat \$R/confirm-rc 2>/dev/null || echo 1)
}
hades_drive_setup() { HADES_DRIVE_SB=\$(cat \$R/secureboot 2>/dev/null || echo no); }
hades_drive_order() {
  echo "\$1" >> \$R/orders
  case "\$1" in
    "usable "*) cat \$R/answer-usable 2>/dev/null || echo usable ;;
    *)
      if [ -s \$R/answers-make ]; then
        head -n 1 \$R/answers-make
        sed -i 1d \$R/answers-make
      else
        cat \$R/drive-answer 2>/dev/null || echo "made 1a2b3c4d-0002-4000-8000-00000000aa02"
      fi
      ;;
  esac
}
. $FN
$1
EOF
  ( cd "$R" && PATH=$W/bin "$W/bin/sh" "$R/run.sh" ) > "$R/out" 2>&1
}
out() { grep "^$1" "$R/out" | tail -n 1; }
asked() { if [ -f "$R/asked" ]; then tr '\n' '|' < "$R/asked" | sed 's/|$//'; else echo none; fi; }

# the kernel lines of a menu (syslinux or grub), each with its words one space apart; and the default's
lines_of() {
  if [ "$2" = syslinux ]; then
    tr -d '\r' < "$1" | awk 'tolower($1) == "append" { $1 = ""; sub(/^ +/, ""); print }'
  else
    tr -d '\r' < "$1" | awk '$1 == "linux" { $1 = ""; $2 = ""; sub(/^ +/, ""); print }'
  fi
}
default_of() {
  if [ "$2" = syslinux ]; then
    tr -d '\r' < "$1" | awk 'tolower($1) == "default" { d = tolower($2) } tolower($1) == "label" { l = tolower($2) }
      tolower($1) == "append" && l == d { $1 = ""; sub(/^ +/, ""); print; exit }'
  else
    tr -d '\r' < "$1" | awk '/^[ \t]*(set[ \t]+)?default=/ { d = $0; sub(/^[^"]*"/, "", d); sub(/".*/, "", d) }
      /^[ \t]*menuentry[ \t]/ { e = $0; sub(/^[^"]*"/, "", e); sub(/".*/, "", e) }
      $1 == "linux" && e == d { $1 = ""; $2 = ""; sub(/^ +/, ""); print; exit }'
  fi
}
# the menus of a folder in /flash: as they are, or with the entry that shows the internal disks as the default
menus() {
  local t
  cp "$1/syslinux.cfg" "$R/flash/syslinux.cfg"
  cp "$1/EFI_BOOT_grub.cfg" "$R/flash/EFI/BOOT/grub.cfg"
  if [ "$2" = internal ]; then
    sed -i 's/^DEFAULT .*/DEFAULT internal/' "$R/flash/syslinux.cfg"
    t=$(grep -m 1 -i '^menuentry "[^"]*internal' "$R/flash/EFI/BOOT/grub.cfg" | sed 's/^menuentry "\([^"]*\)".*/\1/')
    sed -i "s/^set default=.*/set default=\"$t\"/" "$R/flash/EFI/BOOT/grub.cfg"
  fi
}
# hades_line_check on a kernel line; prints "<in_menus|not_in_menus> <yes|no>"
line() {
  echo "$1" > "$R/proc/cmdline"
  start 'hades_line_check; echo "line=$HADES_LINE default=$HADES_LINE_DEFAULT"'
  out line= | sed 's/^line=\([a-z_]*\) default=\([a-z]*\)$/\1 \2/'
}

line_checks() { # <menus folder> <as-is|internal> <name>
  local f k l d e x n=0
  setup
  menus "$1" "$2"
  for k in syslinux grub; do
    if [ $k = syslinux ]; then f=$R/flash/syslinux.cfg; else f=$R/flash/EFI/BOOT/grub.cfg; fi
    d=$(default_of "$f" $k)
    [ -n "$d" ] || fail "$3 $k: the menu names no default that the test finds"
    lines_of "$f" $k > "$R/lines"
    lines_of "$R/flash/syslinux.cfg" syslinux > "$R/all"
    lines_of "$R/flash/EFI/BOOT/grub.cfg" grub >> "$R/all"
    while IFS= read -r l; do
      n=$((n + 1))
      e=no
      [ "$l" = "$d" ] && e=yes
      # (the default's line may be another entry's as well: then that one is the default's start too)
      if [ $k = syslinux ]; then x="$KL $l BOOT_IMAGE=/KERNEL"; else x="$KL BOOT_IMAGE=/KERNEL $l"; fi
      check "$3 $k line $n" "in_menus $e" "$(line "$x")"
      [ "$l" = "$d" ] || continue
      for x in "$l init=/bin/sh" "$l break=mount_flash" "${l% *}" "${l%% *}" \
               "$(echo "$l" | sed 's/disk=UUID=[^ ]*/disk=UUID=0000/')"; do
        [ "$x" = "$l" ] && continue
        grep -qxF -- "$x" "$R/all" && continue
        check "$3 $k line $n edited ($x)" "not_in_menus no" "$(line "$KL BOOT_IMAGE=/KERNEL $x")"
      done
    done < "$R/lines"
  done
  check "$3: nothing but the kernel's own line" "not_in_menus no" "$(line "$KL")"
}

checks() { # the checks, on the init $1
  local m f n x init=$1
  "$BB" sh -n "$1" > "$W/syntax.log" 2>&1 && ok "the whole init parses with the busybox sh" ||
    fail "the init does not parse: $(head -n 2 "$W/syntax.log")"
  extract "$1" || { fail "the functions, or their paths ($FN)"; return; }
  check "the init's kernel line is the kernel's" "HADES_KERNEL_LINE=\"$KL\"" "$(grep '^HADES_KERNEL_LINE=' "$FN")"

  # line
  for m in $MENUS; do
    line_checks "$m" as-is "${m##*/}"
    line_checks "$m" internal "${m##*/} (internal the default)"
  done
  set -- $MENUS
  setup
  menus "$1" as-is
  for f in "$R/flash/syslinux.cfg" "$R/flash/EFI/BOOT/grub.cfg"; do
    lines_of "$f" $([ "$f" = "$R/flash/syslinux.cfg" ] && echo syslinux || echo grub) >> "$R/lines-loose"
  done
  d=$(default_of "$R/flash/syslinux.cfg" syslinux)
  sed -i -e 's/^DEFAULT /default /' -e 's/^LABEL /label /' -e 's/^\( *\)APPEND /\1append\t/' -e 's/ / \t /g' -e 's/$/\r/' \
    "$R/flash/syslinux.cfg"
  sed -i -e 's/^set default=/default=/' -e 's/^\tlinux /\tlinux\t/' -e 's/ /  /g' "$R/flash/EFI/BOOT/grub.cfg"
  n=0
  while IFS= read -r l; do
    n=$((n + 1))
    x=no
    [ "$l" = "$d" ] && x=yes
    [ "$l" = "$(default_of "$R/flash/EFI/BOOT/grub.cfg" grub)" ] && x=yes
    check "${1##*/} with CR LF, lower case, tabs and spaces: line $n" "in_menus $x" "$(line "$KL BOOT_IMAGE=/KERNEL $l")"
  done < "$R/lines-loose"
  check "the kernel line said in the kernel log" "the kernel line: in menus, the entry that the menus start by themselves: $x" \
    "$(tail -n 1 "$R/kmsg")"

  # first
  first() { # <case> <expected first start> <marks left: flash storage>
    start 'hades_first_start; echo "first=$HADES_FIRST_START"'
    check "first $1" "first=$2 $3" "$(out first=) $([ -e "$R/flash/FIRSTRUN.TXT" ] && echo flash || echo -) $([ -e "$R/storage/.please_resize_me" ] || [ -L "$R/storage/.please_resize_me" ] && echo storage || echo -)"
  }
  marks() { setup; printf 'x\r\n' > "$R/flash/FIRSTRUN.TXT"; : > "$R/storage/.please_resize_me"; }
  marks
  first "1 both marks, a new storage" yes "flash storage"
  check "first 1 the boot partition not written" "" "$(cat "$R/mounts.log" 2>/dev/null)"
  setup; : > "$R/storage/.please_resize_me"
  first "2 the mark of the storage alone (root writes it while sealed)" no "- -"
  check "first 2 said" "a mark of a first start in the storage, and this is no first start (the boot partition does not say so, or the storage is in use): taken away" "$(cat "$R/kmsg")"
  marks; mkdir "$R/storage/.kodi"
  first "3 both marks, the storage in use (.kodi)" no "- -"
  check "first 3 the boot partition writable for that alone" "mount -o remount,rw $R/flash|mount -o remount,ro $R/flash" "$(tr '\n' '|' < "$R/mounts.log" | sed 's/|$//')"
  marks; : > "$R/storage/.config"
  first "4 both marks, the storage in use (.config)" no "- -"
  marks; mkdir "$R/storage/.cache"
  first "5 both marks, the storage in use (.cache)" no "- -"
  marks; rm "$R/storage/.please_resize_me"; : > "$R/storage/elsewhere"; ln -s elsewhere "$R/storage/.please_resize_me"
  first "6 the mark of the storage a link" no "- -"
  setup; printf 'x\r\n' > "$R/flash/FIRSTRUN.TXT"
  first "7 the mark of the boot partition alone" no "- -"
  marks; mkdir "$R/storage/.kodi"; : > "$R/mount-fails"
  first "8 the storage in use, the boot partition cannot be made writable" no "flash -"
  check "first 8 said so" "the mark of a first start on the boot partition, with a storage that is not new: it could not be taken away (this start is no first start all the same)" "$(tail -n 1 "$R/kmsg")"
  marks; mkdir "$R/storage/.kodi"
  start 'LIVE=yes; hades_first_start; echo "first=$HADES_FIRST_START"'
  check "first 9 Live leaves them" "first=no flash" "$(out first=) $([ -e "$R/flash/FIRSTRUN.TXT" ] && [ -e "$R/storage/.please_resize_me" ] && echo flash)"
  start 'HADES_INSTALLER=yes; hades_first_start; echo "first=$HADES_FIRST_START"'
  check "first 10 the installer leaves them" "first=no flash" "$(out first=) $([ -e "$R/flash/FIRSTRUN.TXT" ] && [ -e "$R/storage/.please_resize_me" ] && echo flash)"
  start 'disk=; hades_first_start; echo "first=$HADES_FIRST_START"'
  check "first 11 a start without a storage leaves them" "first=no flash" "$(out first=) $([ -e "$R/flash/FIRSTRUN.TXT" ] && [ -e "$R/storage/.please_resize_me" ] && echo flash)"

  # writable
  part() { # <name> <PARTUUID> <type> <partition type>
    mkdir -p "$R/sys/class/block/$1"
    printf 'MAJOR=259\nPARTN=1\nPARTUUID=%s\n' "$2" > "$R/sys/class/block/$1/uevent"
    printf '%s\n' "$3" > "$R/dev/$1.type"
    printf '%s\n' "$4" > "$R/dev/$1.ptype"
  }
  list() { printf '%s\n' "$@" > "$R/sysroot/storage/.config/hades-internal-partitions.conf"; }
  wr() { start 'echo "writable=$(hades_writable_partitions)"'; out writable= | sed 's/^writable=//'; }
  # what the boot partition keeps, and how many copies of it there are
  held() {
    if [ -e "$R/sysroot/flash/hades-writable" ]; then
      echo "$("$VERITY" get "$R/sysroot/flash" hades-writable 2>&1 | tr '\n' ' ' | sed 's/ $//') $(ls "$R/sysroot/flash" | grep -c '^hades-writable')"
    else echo none; fi
  }
  D1=1a2b3c4d-0000-4000-8000-000000000001 D2=1a2b3c4d-0000-4000-8000-000000000002
  EFI=1a2b3c4d-0000-4000-8000-0000000000e1 MSR=1a2b3c4d-0000-4000-8000-0000000000e2 REC=1a2b3c4d-0000-4000-8000-0000000000e3
  setup
  echo "/dev/sda1 $R/sysroot/flash vfat ro,noatime 0 0" > "$R/proc/mounts"
  part nvme0n1p1 $EFI vfat c12a7328-f81f-11d2-ba4b-00a0c93ec93b
  # (a reserved partition has no file system: this one is given one, so that its type alone keeps it out)
  part nvme0n1p2 $MSR ntfs e3c9e316-0b5c-4db8-817d-f92df00215ae
  part nvme0n1p3 $D1 ntfs ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
  part nvme0n1p4 $REC ntfs DE94BBA4-06D1-4D40-A16A-BFD50179D6AC
  part sda1 d1e2f3a4-01 vfat 0xef
  part sda2 d1e2f3a4-02 vfat 0x27
  part sda3 d1e2f3a4-03 exfat 0x07
  part sdb1 $D2 swap 0657fd6d-a4ab-43c4-84e5-0933c84b4f4f
  list "# hades-internal-partitions 1" "writable nvme0n1p1 part=$EFI" "writable nvme0n1p2 part=$MSR" \
    "writable nvme0n1p3 part=$(echo $D1 | tr 'a-f' 'A-F')" "writable nvme0n1p4 part=$REC" "writable sda1 part=d1e2f3a4-01" \
    "writable sda2 part=d1e2f3a4-02" "writable sdb1 part=$D2" "readonly sda3 part=d1e2f3a4-03" "writable x part=../../x;y" \
    "writable nvme0n1p3 part=$D1"
  echo 0 > "$R/confirm-rc"
  check "writable 1 only the data partition of the list, its PARTUUID in either case, once" "$D1" "$(wr)"
  check "writable 1 asked at the computer, with it" "writable $D1" "$(asked)"
  check "writable 1 kept on the boot partition, in two copies" "$D1 2" "$(held)"
  check "writable 1 the boot partition writable for that alone" \
    "mount -o remount,rw $R/sysroot/flash|mount -o remount,ro $R/sysroot/flash" "$(tr '\n' '|' < "$R/mounts.log" | sed 's/|$//')"
  check "writable 2 asked once: the next start" "$D1 none" "$(wr) $(asked)"
  check "writable 2 nothing written again" "" "$(cat "$R/mounts.log" 2>/dev/null)"
  list "writable nvme0n1p3 part=$D1" "writable sda3 part=d1e2f3a4-03"
  echo 1 > "$R/confirm-rc"
  check "writable 3 a new one not allowed: the one allowed before alone" "$D1" "$(wr)"
  check "writable 3 asked for the new one alone, said" "writable d1e2f3a4-03|partitions made writable in the settings, not allowed at the computer: they stay read-only: d1e2f3a4-03" "$(asked)|$(cat "$R/kmsg")"
  check "writable 3 the boot partition as it was" "$D1 2" "$(held)"
  list "readonly sda3 part=d1e2f3a4-03"
  check "writable 4 one no longer in the list: taken away without a question" " none none" "$(wr) $(asked) $(held)"
  part sdc1 $D1 ntfs ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
  list "writable nvme0n1p3 part=$D1"
  echo 0 > "$R/confirm-rc"
  check "writable 5 a PARTUUID that two partitions carry" " none none" "$(wr) $(asked) $(held)"
  rm -r "$R/sys/class/block/sdc1"
  mv "$R/sysroot/storage/.config/hades-internal-partitions.conf" "$R/sysroot/storage/.config/list"
  ln -s list "$R/sysroot/storage/.config/hades-internal-partitions.conf"
  check "writable 6 a list that is a link is not read" " none none" "$(wr) $(asked) $(held)"
  rm "$R/sysroot/storage/.config/hades-internal-partitions.conf"
  list "writable nvme0n1p3 part=$(echo $D1 | tr 'a-f' 'A-F')"
  check "writable 7 a PARTUUID listed in capitals alone" "$D1 writable $D1 $D1 2" "$(wr) $(asked) $(held)"
  head -c 60 "$R/sysroot/flash/hades-writable" > "$R/part"; cat "$R/part" > "$R/sysroot/flash/hades-writable"
  check "writable 8 one copy damaged: the other says it" "$D1 none" "$(wr) $(asked)"
  cat "$R/part" > "$R/sysroot/flash/hades-writable.2"; cat "$R/part" > "$R/sysroot/flash/hades-writable"
  check "writable 9 both damaged: asked again" "$D1 writable $D1 $D1 2" "$(wr) $(asked) $(held)"
  rm "$R/sysroot/flash/hades-writable.2"; echo "$D1" > "$R/sysroot/flash/hades-writable"; echo 1 > "$R/confirm-rc"
  check "writable 10 what a release before 3.0 kept: as it was" "$D1 none" "$(wr) $(asked)"
  echo yes > "$R/secureboot"
  check "writable 11 the same with Secure Boot: asked" " writable $D1" "$(wr) $(asked | sed 's/|.*//')"
  echo 0 > "$R/confirm-rc"
  check "writable 12 with Secure Boot and no key to sign it with: not in force, said" " writable $D1 yes" \
    "$(wr) $(asked | sed 's/|.*//') $(grep -q 'this computer has no key to sign it with' "$R/kmsg" && echo yes)"
  rm "$R/secureboot"

  # films
  disk() { # <disk> <n> <PARTUUID> [name]: a partition of a disk
    local p=$1$2
    case "$1" in *[0-9]) p=$1p$2 ;; esac
    mkdir -p "$R/sys/block/$1/$p" "$R/sys/class/block/$p"
    echo "$2" > "$R/sys/block/$1/$p/partition"
    printf 'MAJOR=8\nPARTN=%s\nPARTUUID=%s\n%s' "$2" "$3" "${4:+PARTNAME=$4
}" > "$R/sys/class/block/$p/uevent"
  }
  films() { # [boot partition]: what it says, and the name that udev gets
    rm -f "$R/dev/.hades_films"
    start "HADES_FLASH_DEV=$1; echo \"films=\$(hades_films_partition)\""
    echo "$(out films= | sed 's/^films=//') $(cat "$R/dev/.hades_films" 2>/dev/null || echo none)"
  }
  F1=1a2b3c4d-0000-4000-8000-0000000000f1 F2=1a2b3c4d-0000-4000-8000-0000000000f2
  setup
  disk sda 1 d1-1; disk sda 2 d1-2 storage; disk sda 3 "$(echo $F1 | tr 'a-f' 'A-F')" hades-films
  disk nvme0n1 1 d2-1; disk nvme0n1 2 d2-2; disk nvme0n1 3 d2-3 "Basic data partition"
  check "films 1 the one of its disk, its PARTUUID in lower case, its name for udev" "$F1 sda3" "$(films /dev/sda1)"
  check "films 2 a system on another disk: not that one" " none" "$(films /dev/nvme0n1p1)"
  check "films 3 no boot partition of its own (started from the network)" " none" "$(films "")"
  disk nvme0n1 3 $F2 hades-films
  check "films 4 each system its own, also on a disk of the PC" "$F2 nvme0n1p3" "$(films /dev/nvme0n1p1)"
  disk sda 4 $D1 hades-films
  check "films 5 two with that name on the disk: none" " none" "$(films /dev/sda1)"
  rm -r "$R/sys/block/sda/sda4" "$R/sys/class/block/sda4"
  disk nvme0n1 2 $F1
  check "films 6 its PARTUUID on another partition too: none" " none" "$(films /dev/sda1)"
  disk nvme0n1 2 d2-2
  disk sda 3 $F1 hades-films2
  check "films 7 a name that only begins like it" " none" "$(films /dev/sda1)"

  # shell
  sh_ok() { start 'hades_shell_allowed '"${1:-}"'; echo "shell=$?"; hades_shell_allowed; echo "again=$?"'; echo "$(out shell=) $(out again=) $(asked)"; }
  y=$(sed -n 's/^HADES_UNSEALED_TEXT="\(.*\)"$/\1/p' "$FN")
  setup; echo "$y" | "$VERITY" put "$R/flash" hades-unsealed; echo 1 > "$R/confirm-rc"
  check "shell 1 starts without the seal allowed (hades-unsealed on /flash)" "shell=0 again=0 none" "$(sh_ok)"
  setup; echo "/dev/sda1 $R/sysroot/flash vfat ro,noatime 0 0" > "$R/proc/mounts"
  echo "$y" > "$R/sysroot/flash/hades-unsealed"; echo 1 > "$R/confirm-rc"
  check "shell 2 ... or in /sysroot/flash, as a release before 3.0 kept it" "shell=0 again=0 none" "$(sh_ok)"
  echo yes > "$R/secureboot"
  check "shell 2 ... which is not enough with Secure Boot" "shell=1 again=1 none" "$(sh_ok)"
  setup; echo 0 > "$R/confirm-rc"
  check "shell 3 hades-confirm cannot run (no system image yet): no console" "shell=1 again=1 none" "$(sh_ok)"
  setup; : > "$R/sysroot/usr/bin/python3"; chmod 755 "$R/sysroot/usr/bin/python3"; : > "$R/sysroot/usr/lib/libreelec/hades-confirm"
  echo 0 > "$R/confirm-rc"
  check "shell 4 at an error: rescue, asked once" "shell=0 again=0 rescue hades_seal_prepare" "$(sh_ok error)"
  echo 1 > "$R/confirm-rc"
  check "shell 5 break= or debugging: shell, a no, asked once" "shell=1 again=1 shell hades_seal_prepare" "$(sh_ok)"

  # off
  prot() { # what is in force: level, notices, ask, whether every start is without the seal (asked twice, as a start
           # does), whether everything is off
    start 'hades_protection; hades_unsealed_always; hades_unsealed_always; u=$?; hades_off; echo "prot=${HADES_LEVEL:-parts} $HADES_NOTICES $HADES_ASK seal=$u off=$? old=$(echo $HADES_PROTECTION_OLD)"'
    out prot= | sed 's/^prot=//'
  }
  choose() { printf '%s\n' "$@" | "$VERITY" put "$R/flash" hades-protection; }
  setup
  check "off 1 nothing chosen: as it comes" "parts yes no seal=1 off=1 old=" "$(prot)"
  choose 'level none'
  check "off 2 every protection off: the seal too" "none no no seal=0 off=0 old=" "$(prot)"
  check "off 2 ... a console, unasked" "shell=0 again=0 none" "$(sh_ok)"
  head -c 30 "$R/flash/hades-protection" > "$R/part"; cat "$R/part" > "$R/flash/hades-protection"
  check "off 3 one copy damaged: the other says it" "none no no seal=0 off=0 old=" "$(prot)"
  cat "$R/part" > "$R/flash/hades-protection.2"
  check "off 4 both damaged: nothing lowered, and what is new is asked about" "parts yes yes seal=1 off=1 old=" "$(prot)"
  setup; choose 'notices off'
  check "off 5 the notices alone" "parts no no seal=1 off=1 old=" "$(prot)"
  choose 'ask on'
  check "off 6 the question before what is new alone" "parts yes yes seal=1 off=1 old=" "$(prot)"
  setup; echo yes > "$R/secureboot"; echo 'level none' > "$R/flash/hades-protection"
  check "off 7 with Secure Boot, one that is not signed: not in force, kept to be asked about" "parts yes no seal=1 off=1 old=level none" "$(prot)"
  setup; echo yes > "$R/secureboot"; choose 'notices off' 'ask on'
  check "off 8 ... what raises the protection is, what lowers it waits" "parts yes yes seal=1 off=1 old=notices off ask on" "$(prot)"
  # the entry that shows the internal disks, chosen by hand
  entry() { # twice in one start: what each says, and what is in force after; what was asked; what is kept
    start 'hades_entry_allowed; r=$?; hades_entry_allowed; echo "entry=$r $? $HADES_ENTRY"'
    echo "$(out entry=) $(asked) kept=$("$VERITY" get "$R/flash" hades-protection 2>/dev/null | tr '\n' ' ')"
  }
  y='internal   yes'
  setup; echo 0 > "$R/confirm-rc"
  check "entry 1 a yes: this time, and the next one asks again" "entry=0 0 yes $y|$y kept=" "$(entry)"
  echo yes > "$R/confirm-keep"
  check "entry 2 ... with the box ticked: kept, and not asked again" "entry=0 0 no $y kept=entry off " "$(entry)"
  check "entry 2 ... what the settings read is said again" said "$(cat "$R/orders")"
  check "entry 3 the next start: nothing asked, and said so" "entry=0 0 no none kept=entry off " "$(entry)"
  check "entry 3 ... in the kernel log" "not asked: internal; as chosen at the computer (hades-protection)" "$(tail -n 1 "$R/kmsg")"
  setup; echo 1 > "$R/confirm-rc"
  check "entry 4 a no" "entry=1 1 yes $y|$y kept=" "$(entry)"
  setup; choose 'ask on'; echo 0 > "$R/confirm-rc"; echo yes > "$R/confirm-keep"
  check "entry 5 what else was chosen stays" "entry=0 0 no $y kept=ask on entry off " "$(entry)"
  setup; echo 0 > "$R/confirm-rc"; echo yes > "$R/confirm-keep"; : > "$R/mount-fails"
  echo "/dev/sda1 $R/flash vfat ro,noatime 0 0" > "$R/proc/mounts"
  check "entry 6 the boot partition cannot be written: allowed, and asked again" "entry=0 0 yes $y|$y kept=" "$(entry)"
  setup; choose 'level none'
  check "entry 7 every protection off: nothing asked" "entry=0 0 no none kept=level none " "$(entry)"
  setup; echo yes > "$R/secureboot"; choose 'ask on' 'entry off'; echo 0 > "$R/confirm-rc"
  check "entry 8 with Secure Boot, one that is not signed: asked" "entry=0 0 yes $y|$y kept=ask on entry off " "$(entry)"
  # every question that the init has, asked by its own hades_confirm; the program of the questions says no
  for fn in hades_confirm hades_confirm_wrong hades_confirm_count hades_confirm_lang; do
    awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$init"
  done | sed -e 's|=/tmp/|=$R/tmp/|' -e 's|/sysroot/\$m|$R/sysroot/$m|g' -e 's| /sysroot/storage| $R/sysroot/storage|' -e 's| /storage| $R/storage|' > "$W/confirm.sh"
  grep -E '^HADES_CONFIRM_(COUNT|COUNT_OLD|START)=' "$init" >> "$W/confirm.sh"
  # (its language and its screen are the matter of confirm_init_test.sh)
  printf '%s\n' 'screen_lang() { echo en_gb; }' 'screen_can() { false; }' 'hades_screen_ask() { :; }' 'hades_screen_answered() { :; }' >> "$W/confirm.sh"
  kinds=$(grep -v '^ *#' "$init" | grep -o 'hades_confirm [a-z][a-z]*' | sort -u | sed 's/.* //')
  asks() { # each question: how many times the program ran, and what came of it
    local k
    for k in $kinds; do
      start ". $W/confirm.sh; clear() { :; }; hades_confirm_count_old() { :; }; HADES_SYS_UP=yes; hades_confirm $k x; echo \"rc=\$?\""
      # (the log is made by the first program that runs: without one, none ran)
      [ -e "$R/system.log" ] || : > "$R/system.log"
      echo "$(grep -c -- "--what $k " "$R/system.log" || true):$(out rc=)"
    done | sort | uniq -c | sed 's/^ *//' | tr '\n' '|'
  }
  n=$(echo "$kinds" | grep -c .)
  check "off 9 the questions of the init are found" yes "$([ "$n" -ge 18 ] && echo "$kinds" | grep -qx clean && echo yes)"
  setup; echo 1 > "$R/system-rc"
  check "off 10 as it comes, each of the $n is asked" "$n 1:rc=1|" "$(asks)"
  setup; echo 1 > "$R/system-rc"; choose 'level none'
  check "off 11 with every protection off none is, but the offer of a clean start" "$((n - 1)) 0:rc=0|1 1:rc=1|" "$(asks | tr '|' '\n' | sort -t: -k1.1nr | tr '\n' '|' | sed 's/^|*//')"

  # drive
  D=$R/sysroot/storage/.hades-secureboot
  keep() { # <how> [LIVE]: prints the file for the seal's line, the orders, and what is in the folder
    start "HADES_DRIVE_HOW=$1; LIVE=${2:-no}; hades_drive_keep \$R/sysroot/storage; echo \"file=\$HADES_DRIVE_FILE\""
    echo "$(out file=) orders=$(tr '\n' '|' < "$R/orders" 2>/dev/null | sed 's/|$//')"
  }
  zeros() { [ "$(stat -c %s "$1" 2>/dev/null)" = 69632 ] && [ -z "$(tr -d '\000' < "$1")" ] && echo zeros || echo not; }
  file_of() { head -c 69632 /dev/zero | tr '\000' "$2" > "$1"; } # a file of the drive's secrets: 69632 bytes of $2
  setup
  check "drive 1 a drive taken as before, no file: made, the kernel asked to write the secret" \
    "file=$D/drive orders=make $D/drive" "$(keep chosen)"
  check "drive 1 written at once, so that its blocks are one run (the seal keeps a file of a few)" "bs=69632 count=1 conv=fsync" \
    "$(sed -n 's/^.* of=[^ ]*drive.new //p' "$R/dd.log")"
  check "drive 1 a file of 69632 zeros (a map and 16 places), the folder root's only, nothing left beside it" "zeros 700 600 drive" \
    "$(zeros "$D/drive") $(stat -c %a "$D") $(stat -c %a "$D/drive") $(ls -A "$D" | tr '\n' ' ' | sed 's/ $//')"
  check "drive 1 said" "the drive has a new secret in its storage, and its entry in the list of this computer (PARTUUID 1a2b3c4d-0002-4000-8000-00000000aa02)" "$(cat "$R/kmsg")"
  check "drive 2 proven, its file there: the kernel asked whether the seal can keep it, and kept as it is" \
    "file=$D/drive orders=usable $D/drive" "$(keep proven)"
  rm "$D/drive"
  check "drive 3 proven, its file gone (the storage made again): made again" "file=$D/drive orders=make $D/drive" "$(keep proven)"
  file_of "$D/drive" s
  i=$(stat -c %i "$D/drive") x=$(md5sum < "$D/drive")
  check "drive 4 allowed at the computer, a file there: made in it" "file=$D/drive orders=usable $D/drive|make $D/drive" \
    "$(keep confirmed)"
  check "drive 4 the file as it was (the places of the other PCs: the kernel writes this PC's)" "$i yes" \
    "$(stat -c %i "$D/drive") $([ "$(md5sum < "$D/drive")" = "$x" ] && echo yes)"
  check "drive 5 no list (a BIOS start): kept as it is" "file=$D/drive orders=usable $D/drive" "$(keep "")"
  check "drive 6 a start that cannot be proven: kept as it is" "file=$D/drive orders=usable $D/drive" "$(keep asked)"
  rm -r "$D"
  check "drive 7 no list, no file: nothing" "file= orders=" "$(keep "")"
  setup; mkdir -p "$D"; file_of "$R/victim" k; ln -s ../../../victim "$D/drive"
  check "drive 8 a link in the place of the file: replaced by a file, not written through" "file=$D/drive orders=make $D/drive" "$(keep chosen)"
  check "drive 8 what the link named as it was, the file a file" "kkkk file" "$(head -c 4 "$R/victim") $([ -L "$D/drive" ] && echo link || echo file)"
  setup; mkdir -p "$R/elsewhere"; file_of "$R/elsewhere/drive" k; ln -s ../../elsewhere "$D"
  check "drive 9 a link in the place of the folder: nothing made, nothing given to the seal" "file= orders=" "$(keep chosen)"
  check "drive 9 nothing written where it names" "drive kkkk" "$(ls -A "$R/elsewhere") $(head -c 4 "$R/elsewhere/drive")"
  setup
  check "drive 10 Live: nothing made" "file= orders=" "$(keep chosen yes)"
  echo "unusable efi-write" > "$R/drive-answer"
  check "drive 11 the kernel could not write the list: said, the file kept for the seal" "file=$D/drive orders=make $D/drive" "$(keep chosen)"
  check "drive 11 said" "the drive could not be given a secret (unusable efi-write)" "$(cat "$R/kmsg")"
  rm -f "$R/drive-answer"
  # (a file that the seal cannot keep, as root may leave where no file was kept)
  setup; mkdir -p "$D"; file_of "$D/drive" s; ln "$D/drive" "$R/held"; echo "unusable file" > "$R/answer-usable"
  check "drive 18 a file that the seal cannot keep, the drive proven: written over and taken away, a new one made and given to the seal" \
    "file=$D/drive orders=usable $D/drive|make $D/drive" "$(keep proven)"
  check "drive 18 what it held written over with zeros, all of it; the new file another one, of zeros" "zeros zeros yes" \
    "$(zeros "$R/held") $(zeros "$D/drive") $([ "$(stat -c %i "$D/drive")" != "$(stat -c %i "$R/held")" ] && echo yes)"
  check "drive 18 said" 1 "$(grep -c -F "the file of the drive's secrets is not one that the seal can keep (with holes, or in too many runs of sectors): written over with zeros and taken away" "$R/kmsg")"
  setup; mkdir -p "$D"; file_of "$D/drive" s; ln "$D/drive" "$R/held"; echo "unusable file" > "$R/answer-usable"
  check "drive 19 the same with no list (a BIOS start): not given to the seal, written over and taken away" \
    "file= orders=usable $D/drive" "$(keep "")"
  check "drive 19 what it held written over with zeros, the file gone" "zeros none" \
    "$(zeros "$R/held") $([ -e "$D/drive" ] && echo there || echo none)"
  setup; mkdir -p "$D"; file_of "$D/drive" s; ln "$D/drive" "$R/held"; echo "unusable file" > "$R/answer-usable"
  check "drive 20 the same in Live: not given to the seal, left as it is" "file= orders=usable $D/drive" "$(keep chosen yes)"
  check "drive 20 the file as it was" "not there" "$(zeros "$R/held") $([ -e "$D/drive" ] && echo there || echo none)"
  setup; mkdir -p "$D"; file_of "$D/drive" s; chmod 444 "$D/drive"; echo "unusable file" > "$R/answer-usable"
  check "drive 24 a file that the seal cannot keep and that cannot be written over, no list: left where it is, and said so" \
    "file= orders=usable $D/drive there 1 0" \
    "$(keep "") $([ -e "$D/drive" ] && echo there || echo none) $(grep -c -F 'it could not be written over with zeros: left where it is' "$R/kmsg") $(grep -c -F 'written over with zeros and taken away' "$R/kmsg")"
  setup; mkdir -p "$D"; head -c 4096 /dev/zero | tr '\000' s > "$D/drive"
  check "drive 21 a file of another size, no list: not given to the seal, not asked about" "file= orders=" "$(keep "")"
  check "drive 21 the same, the drive proven: a file of the secrets made in its place" "file=$D/drive orders=make $D/drive 69632" \
    "$(keep proven) $(stat -c %s "$D/drive")"
  setup; printf 'unusable file\nmade 1a2b3c4d-0002-4000-8000-00000000aa02\n' > "$R/answers-make"
  check "drive 22 a file whose place the kernel could not use: made again once, then made" \
    "file=$D/drive orders=make $D/drive|make $D/drive" "$(keep chosen)"
  setup; printf 'unusable file\nunusable file\n' > "$R/answers-make"
  check "drive 23 twice: no third time, said" "file=$D/drive orders=make $D/drive|make $D/drive 1" \
    "$(keep chosen) $(grep -c -F 'the drive could not be given a secret (unusable file)' "$R/kmsg")"
  # the line of the seal and its lockdown (hades_seal_prepare)
  x=$(awk '/^hades_seal_prepare\(\) \{$/ {on = 1} on {print} on && /^}$/ {exit}' "$init")
  check "drive 12 the lockdown to confidentiality in every sealed start, never integrity alone" "1 0" \
    "$(echo "$x" | grep -c '^  local f=/sys/kernel/security .* lock=confidentiality ') $(echo "$x" | grep -c 'lock=integrity')"
  check "drive 13 the file in the line of the seal, after it is made" "yes yes" \
    "$(echo "$x" | grep -q '^    HADES_SEAL_LINE=".*${HADES_DRIVE_FILE:+ drive=$HADES_DRIVE_FILE}' && echo yes) $([ "$(echo "$x" | grep -n '^    hades_drive_keep "$base"$' | cut -d: -f1)" -lt "$(echo "$x" | grep -n '^    HADES_SEAL_LINE=' | cut -d: -f1)" ] 2>/dev/null && echo yes)"
  # (3.0: the storage of the drive, also in a clean start, whose storage is in memory)
  check "drive 13 the storage of the drive is what the line and the secret are given" "yes yes yes" \
    "$(echo "$x" | grep -q '^    base=$HADES_STORE$' && echo yes) $(echo "$x" | grep -q '^    HADES_SEAL_LINE=".* storage=$base' && echo yes) $(grep -q '^HADES_STORE=/sysroot/storage$' "$init" && echo yes)"
  # the first start: what goes to fs-resize (hades_drive_first)
  H=$R/dev/.hades_drive_how
  first() { # <how> [LIVE]: what fs-resize is told, after a file of an earlier start
    echo chosen > "$H"
    start "HADES_DRIVE_HOW=$1; LIVE=${2:-no}; hades_drive_first"
    cat "$H" 2>/dev/null || echo none
  }
  setup
  check "drive 14 a first start proven, taken as before, allowed at the computer: fs-resize gives the drive a secret" \
    "proven chosen confirmed" "$(first proven) $(first chosen) $(first confirmed)"
  check "drive 15 a first start that cannot be proven, or without a list: nothing to fs-resize, nothing left of before" \
    "none none" "$(first asked) $(first "")"
  check "drive 16 Live: nothing to fs-resize" none "$(first chosen yes)"
  check "drive 17 hades_seal_prepare tells fs-resize in the first start, after its mark" yes \
    "$(echo "$x" | grep -A1 '^    echo yes >/dev/.hades_first_start$' | tail -n 1 | grep -qx '    hades_drive_first' && echo yes)"

  # reset: the hard reset, before the seal (hades_hard_reset)
  K=$R/storage/.hades-secureboot
  rcase() { # <file system> [a partition: yes|no]: a storage of the case, mounted from /dev/sdc2, with the mark
    setup
    mkdir -p "$R/sys/class/block/sdc2" "$R/storage/.cache"
    [ "${2:-yes}" = yes ] && : > "$R/sys/class/block/sdc2/partition"
    echo "/dev/sdc2 $R/storage $1 rw,noatime 0 0" > "$R/proc/mounts"
    echo "/dev/sdc2: LABEL=\"STORAGE\" UUID=\"0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d\" TYPE=\"$1\"" > "$R/blkid"
    : > "$R/storage/.cache/reset_hard"
    rm -f "$R/events"
  }
  key_slot() { # a key slot of Secure Boot with a key, 4096 bytes; its sum in $KEY_SUM
    mkdir -p "$K"
    { echo "hades-secureboot-slot 1"; echo "-----BEGIN PRIVATE KEY-----"; head -c 4044 /dev/zero | tr '\000' K; } > "$K/key"
    KEY_SUM=$(md5sum < "$K/key")
  }
  reset() { # <LIVE> <first start>: one start; what came of it in $R/out, the events in $R/events
    rm -f "$R/kmsg"
    cat > "$R/run.sh" << EOF
R=$R
LIVE=$1
umount() {
  echo "umount \$*" >> \$R/events
  [ -e \$R/umount-fails ] && return 1
  mv \$R/storage \$R/oldfs && mkdir \$R/storage
}
mount() {
  echo "mount \$*" >> \$R/events
  [ -e \$R/mount-fails ] && return 1
  rmdir \$R/storage
  if [ -d \$R/newfs ]; then mv \$R/newfs \$R/storage; else mv \$R/oldfs \$R/storage; fi
}
blkid() { cat \$R/blkid 2>/dev/null; }
hades_in_sysroot() {
  local out=\$1 f=\$R/oldfs/.hades-secureboot
  shift
  echo "mke2fs \$*" >> \$R/events
  if [ -s \$R/mke2fs-fails ]; then
    sed -i 1d \$R/mke2fs-fails
    echo "mke2fs: the device is busy" >> \$out
    return 1
  fi
  # (what is left of the key slot and of the file of the secrets in the blocks that the new file system does not use)
  { if [ ! -f \$f/key ]; then echo key-none; elif [ -z "\$(tr -d '\\000' < \$f/key)" ]; then echo key-zeros; else echo key-not; fi
    if [ -e \$f/drive ]; then echo drive-there; else echo drive-gone; fi; } | tr '\n' ' ' > \$R/at-mke2fs
  rm -rf \$R/newfs
  mkdir \$R/newfs
}
error() { echo "error \$1" >> \$R/events; return 1; }
sync() { :; }
hades_seal_say() { echo "\$1" >> \$R/kmsg; }
hades_sb_say() { echo "\$1" >> \$R/kmsg; }
. $FN
HADES_FIRST_START=$2
hades_hard_reset
echo "done=\$HADES_RESET_DONE result=\$HADES_RESET_RESULT"
EOF
    ( cd "$R" && PATH=$W/bin "$W/bin/sh" "$R/run.sh" ) > "$R/out" 2>&1
  }
  events() { if [ -f "$R/events" ]; then awk '{ print $1 }' "$R/events" | tr '\n' '|' | sed 's/|$//'; else echo none; fi; }
  mark() { [ -e "$R/storage/.cache/reset_hard" ] && echo mark || echo no-mark; }
  said() { grep -c -F "$1" "$R/kmsg" 2>/dev/null || echo 0; }

  rcase ext4; key_slot; mkdir -p "$K"; file_of "$K/drive" s; ln "$K/drive" "$R/held"; reset no no
  check "reset 1 an ext4 storage on a partition: unmounted, made again, mounted" "umount|mke2fs|mount" "$(events)"
  check "reset 1 mke2fs with the UUID and the label of before, on that partition" \
    "mke2fs /usr/sbin/mke2fs -F -q -t ext4 -m 0 -L STORAGE -U 0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d /dev/sdc2" "$(grep '^mke2fs ' "$R/events")"
  check "reset 1 before mke2fs: the key slot written over, the file of the secrets gone, all of it written over first" \
    "key-zeros drive-gone zeros" "$(cat "$R/at-mke2fs")$(zeros "$R/held")"
  check "reset 1 the new storage: the key slot of before, root's only; no file of the secrets, no mark, no copy in memory" \
    "yes 700 600 none no-mark none" \
    "$([ "$(md5sum < "$K/key" 2>/dev/null)" = "$KEY_SUM" ] && echo yes) $(stat -c %a "$K" "$K/key" 2>/dev/null | tr '\n' ' ')$([ -e "$K/drive" ] && echo there || echo none) $(mark) $(ls -A "$R/tmp" | tr '\n' ' ')none"
  check "reset 1 made, nothing to tell Kodi; said" "done=yes result= 1 1" \
    "$(out done=) $(said "the hard reset is made: a new file system in /dev/sdc2") $(said "the key slot is kept across the hard reset")"
  rcase ext4; reset no no
  check "reset 2 no key slot, no file of the secrets: made, no key slot made" "umount|mke2fs|mount done=yes result= none" \
    "$(events) $(out done=) $([ -e "$K/key" ] && echo there || echo none)"
  rcase ext4; key_slot; printf '1\n1\n' > "$R/mke2fs-fails"; reset no no
  check "reset 3 mke2fs fails twice: the storage of before mounted again, the key back in its slot, the mark gone" \
    "umount|mke2fs|mke2fs|mount yes no-mark" "$(events) $([ "$(md5sum < "$K/key" 2>/dev/null)" = "$KEY_SUM" ] && echo yes) $(mark)"
  check "reset 3 told when Kodi starts" "done= result=reset: failed (mke2fs failed: mke2fs: the device is busy)" "$(out done=)"
  rcase ext4; key_slot; echo 1 > "$R/mke2fs-fails"; reset no no
  check "reset 4 mke2fs fails once: made the second time" "umount|mke2fs|mke2fs|mount done=yes result= yes" \
    "$(events) $(out done=) $([ "$(md5sum < "$K/key" 2>/dev/null)" = "$KEY_SUM" ] && echo yes)"
  rcase vfat; reset no no
  y="$(events) $(mark) $(out done=)"
  rcase ext4 no; reset no no
  check "reset 5 a storage of another file system, 6 not on a partition: left to the factory-reset of the system" \
    "none mark done= result= none mark done= result=" "$y $(events) $(mark) $(out done=)"
  rcase ext4; reset yes no
  y="$(events) $(mark)"
  rcase ext4; reset no yes
  check "reset 7 Live, and the first start: nothing, the mark left" "none mark none mark" "$y $(events) $(mark)"
  rcase ext4; rm "$R/storage/.cache/reset_hard"; reset no no
  check "reset 8 no mark: nothing" "none done= result=" "$(events) $(out done=)"
  rcase ext4; key_slot; : > "$R/blkid"; reset no no
  check "reset 9 the UUID cannot be read: nothing made, the key slot as it was, the mark gone, told" \
    "none yes no-mark done= result=reset: failed (the UUID of its file system could not be read)" \
    "$(events) $([ "$(md5sum < "$K/key")" = "$KEY_SUM" ] && echo yes) $(mark) $(out done=)"
  rcase ext4; key_slot; : > "$R/umount-fails"; reset no no
  check "reset 10 the storage cannot be unmounted: the key slot written back, told" \
    "umount yes done= result=reset: failed (the storage could not be unmounted)" \
    "$(events) $([ "$(md5sum < "$K/key")" = "$KEY_SUM" ] && echo yes) $(out done=)"
  rcase ext4; : > "$R/mount-fails"; reset no no
  check "reset 11 the storage cannot be mounted again: an error of the start" "umount|mke2fs|mount|error" "$(events)"
  check "reset 12 the step right after hades_first_start" yes \
    "$(grep -A1 '^    hades_first_start \\$' "$init" | tail -n 1 | grep -qx '    hades_hard_reset \\' && echo yes)"
  check "reset 12 hades_seal_prepare: the disks hidden after the requests, what failed told after them" "yes yes" \
    "$(echo "$x" | grep -A2 '^    hades_requests$' | tail -n 1 | grep -qx '    \[ "$HADES_RESET_DONE" = yes \] && hades_reset_hide' && echo yes) $(echo "$x" | grep -qx '  \[ -n "$HADES_RESET_RESULT" \] && hades_request_result "$HADES_RESET_RESULT"' && echo yes)"
  setup; : > "$R/sysroot/usr/lib/libreelec/internal-disks"
  start "hades_reset_hide"
  check "reset 13 the internal disks hidden again by internal-disks, said" "/usr/lib/libreelec/internal-disks off 1" \
    "$(cat "$R/system.log") $(said "the hard reset: the internal disks are hidden")"
  # (what is secret that cannot be written over: nothing made again, nothing freed, told; a file that cannot be written
  # stands in for a write that fails)
  rcase ext4; key_slot; chmod 444 "$K/key"; reset no no
  check "reset 14 the key slot cannot be written over: nothing made again, the key as it was, the mark gone, told" \
    "none yes no-mark done= result=reset: failed (the key slot of Secure Boot could not be written over)" \
    "$(events) $([ "$(md5sum < "$K/key")" = "$KEY_SUM" ] && echo yes) $(mark) $(out done=)"
  rcase ext4; key_slot; mkdir -p "$K"; file_of "$K/drive" s; chmod 444 "$K/drive"; reset no no
  check "reset 15 the file of the drive's secrets cannot be written over: nothing made again, the file left, the key back, told" \
    "none there yes done= result=reset: failed (the file of the drive's secrets could not be written over)" \
    "$(events) $([ -f "$K/drive" ] && echo there || echo none) $([ "$(md5sum < "$K/key")" = "$KEY_SUM" ] && echo yes) $(out done=)"
}

checks "$INIT"

# ---- the file of the drive's secrets in the image (scripts/mkimage)
MK=${INIT%/packages/sysutils/busybox/scripts/init}/scripts/mkimage
placeholder() { # <the lines of mkimage that make it>: what the file is, from its lines run in $W/mk
  local f=$W/mk/part2.fs/.hades-secureboot/drive i z=0
  rm -rf "$W/mk"
  mkdir -p "$W/mk/part2.fs/.hades-secureboot"
  ( IMG_TMP=$W/mk; die() { echo "died: $*"; exit 1; }; eval "$1" ) > "$W/mk/out" 2>&1
  [ -f "$f" ] || { echo "none: $(tail -n 1 "$W/mk/out")"; return; }
  for i in $(seq 0 $(( ($(stat -c %s "$f") + 1023) / 1024 - 1 ))); do
    [ "$(dd if="$f" bs=1024 skip=$i count=1 2>/dev/null | tr -d '\000' | wc -c)" -gt 0 ] || z=$((z + 1))
  done
  echo "$(stat -c '%s %a' "$f") $(od -An -v -tx1 -N9 "$f" | tr -d ' \n')" \
    "$([ -z "$(od -An -v -tx1 -j9 -N71 "$f" | tr -d ' 0\n')" ] && echo free || echo taken) zero-blocks=$z"
}
blk=$(sed -n "/^# Hades: the file of the drive's secrets (linux-9930), empty/,/die \"mkimage: the file of the drive's secrets is not 69632 bytes\"$/p" "$MK")
good="69632 600 48616465734d617001 free zero-blocks=0"
check "image 1 mkimage: the file of the drive's secrets, root's only, a map with every place free, no block of zeros" \
  "$good" "$(placeholder "$blk")"
bad=$(printf '%s\n' "$blk" | sed "s/ | tr '.0' '.n'//")
check "image 2 the same lines with places of zeros: blocks of zeros found" \
  "69632 600 48616465734d617001 free zero-blocks=67" "$(placeholder "$bad")"
bad=$(printf '%s\n' "$blk" | sed 's/HadesMap.001/HadesMap\\002/')
check "image 3 the same lines with a map of the version 2: not the map of the kernel" \
  "69632 600 48616465734d617002 free zero-blocks=0" "$(placeholder "$bad")"
TOTAL_PASS=$PASS TOTAL_FAILS=$FAILS
QUIET=1
while IFS='|' read -r m prog; do
  [ -n "$m" ] || continue
  sed -e "$prog" "$INIT" > "$W/init.$m"
  if cmp -s "$W/init.$m" "$INIT"; then echo "MUTATION $m (its text is no longer in the init) not caught"; TOTAL_FAILS=$((TOTAL_FAILS + 1)); continue; fi
  PASS=0 FAILS=0
  checks "$W/init.$m" > "$W/mut.log" 2>&1
  if [ $FAILS -gt 0 ]; then
    echo "mutation $m caught ($FAILS checks)"
  else
    echo "MUTATION $m ($prog) not caught"; TOTAL_FAILS=$((TOTAL_FAILS + 1))
  fi
done << 'MUT'
M1|s/^    if (index(s " ", b " ") == 1) s = substr(s, length(b) + 2)$/    if (0) s = s/
M2|s/if (w\[i\] !~ \/^BOOT_IMAGE=\/) out = /if (1) out = /
M3|s/^  \[ -n "\$menus" \] \&\& echo "\$menus" | grep -qxF -- /  [ -n "$menus" ] \&\& echo "$menus" | grep -qF -- /
M4|s/^  \[ -n "\$def" \] \&\& echo "\$def" | grep -qxF -- "\$HADES_LINE_WORDS" \&\& HADES_LINE_DEFAULT=yes$/  HADES_LINE_DEFAULT=yes/
M5|s|^  for f in /flash/syslinux.cfg /flash/EFI/BOOT/syslinux.cfg; do$|  for f in ; do|
M6|s|^  for f in /flash/EFI/BOOT/grub.cfg /flash/grub.cfg; do$|  for f in ; do|
M7|s/{ sub(\/\\r\$\/, ""); k = tolower(\$1) }/{ k = tolower($1) }/
M8|s/^      \/^\[ \\t\]\*(set\[ \\t\]+)?default=\/ { d = /      \/^[ \\t]*set[ \\t]+default=\/ { d = /
M9|s/^  if \[ -f "\$HADES_FIRST_MARK" \] \&\& \[ -f "\$s" \] \&\& \[ ! -L "\$s" \] \&\&$/  if [ -f "$s" ] \&\& [ ! -L "$s" ] \&\&/
M10|s/^     \[ ! -e \/storage\/.kodi \] \&\& \[ ! -e \/storage\/.config \] \&\& \[ ! -e \/storage\/.cache \]; then$/     true; then/
M11|s/^     \[ ! -e \/storage\/.kodi \] \&\& \[ ! -e \/storage\/.config \] \&\& \[ ! -e \/storage\/.cache \]; then$/     [ ! -e \/storage\/.kodi ] \&\& [ ! -e \/storage\/.config ]; then/
M12|s/^  if \[ -f "\$HADES_FIRST_MARK" \] \&\& \[ -f "\$s" \] \&\& \[ ! -L "\$s" \] \&\&$/  if [ -f "$HADES_FIRST_MARK" ] \&\& [ -f "$s" ] \&\&/
M13|s/^    rm -f "\$s" 2>\/dev\/null$/    :/
M14|s/^      rm -f "\$HADES_FIRST_MARK"$/      :/
M15|s/^  \[ "\$LIVE" = yes \] \&\& return 0$/  :/
M16|s/^      c12a7328-f81f-11d2-ba4b-00a0c93ec93b | /      ffffffff | /
M17|s/ | e3c9e316-0b5c-4db8-817d-f92df00215ae | / | ffffffff | /
M18|s/^      c12a7328-f81f-11d2-ba4b-00a0c93ec93b | de94bba4-06d1-4d40-a16a-bfd50179d6ac | /      c12a7328-f81f-11d2-ba4b-00a0c93ec93b | ffffffff | /
M19|s/ | 0xef | 0x27) continue ;;$/ | 0x27) continue ;;/
M20|s/ | 0xef | 0x27) continue ;;$/ | 0xef) continue ;;/
M21|s/^    \[ \$n = 1 \] || continue$/    [ $n -ge 1 ] || continue/
M22|s/^      ntfs | ntfs3 | exfat | vfat | ext2 | ext3 | ext4) ;;$/      *) ;;/
M23|s/^  if \[ -n "\$new" \] \&\& ! hades_confirm writable /  if false \&\& ! hades_confirm writable /
M24|s/^    kept=""$/    kept=$ok/
M25|s/^  if \[ "\$(echo \$kept)" != "\$(echo \$before)" \]; then$/  if false; then/
M26|s/^  if \[ -f "\$HADES_PARTS_LIST" \] \&\& \[ ! -L "\$HADES_PARTS_LIST" \]; then$/  if [ -f "$HADES_PARTS_LIST" ]; then/
M27|s/^    echo "\$before" | grep -qxF "\$u" || new="\$new \$u"$/    :/
M28|s/u = tolower(substr(\$i, 6))/u = substr($i, 6)/
M33|s/if (!(u in seen)) { seen\[u\] = 1; print u }/print u/
M29|s/^  \[ -x \/sysroot\/usr\/bin\/python3 \] \&\& \[ -f \/sysroot\/usr\/lib\/libreelec\/hades-confirm \] || return 1$/  :/
M30|s/^    no) return 1 ;;$/    no) ;;/
M31|s/^    hades_confirm rescue "\$BOOT_STEP"$/    hades_confirm shell "$BOOT_STEP"/
M32|s/^HADES_KERNEL_LINE=".*"$/HADES_KERNEL_LINE="root=\/dev\/ram0 rdinit=\/init"/
M34|s/^    proven) \[ -n "\$ok" \] \&\& \[ -z "\$HADES_CRYPT_MOVED" \] || make=yes ;;$/    proven) ;;/
M35|s/^  \[ -L "\${f%\/\*}" \] \&\& return 0$/  :/
M36|s/^  \[ "\$LIVE" = yes \] \&\& make=""$/  :/
M37|s/ lock=confidentiality writable="" / lock=integrity writable="" /
M38|s/\${HADES_DRIVE_FILE:+ drive=\$HADES_DRIVE_FILE}//
M39|s/^    chosen | confirmed) make=yes ;;$/    confirmed) make=yes ;;/
M40|s/^    proven | chosen | confirmed) echo "\$HADES_DRIVE_HOW" >"\$HADES_DRIVE_HOW_FILE" ;;$/    *) echo "$HADES_DRIVE_HOW" >"$HADES_DRIVE_HOW_FILE" ;;/
M41|s/^  rm -f "\$HADES_DRIVE_HOW_FILE"$/  :/
M42|/^hades_drive_first() {$/,/^}$/s/^  \[ "\$LIVE" = yes \] \&\& return 0$/  :/
M43|s/^    hades_drive_first$/    :/
M44|s/^    if \[ "\$(hades_drive_order "usable \$f")" = "unusable file" \]; then$/    if false; then/
M45|s/^  dd if=\/dev\/zero of="\$1" bs=4096 count=17 conv=notrunc,fsync 2>\/dev\/null || return 1$/  :/
M46|s/^  dd if=\/dev\/zero of="\$1" bs=4096 count=17 conv=notrunc,fsync 2>\/dev\/null || return 1$/  dd if=\/dev\/zero of="$1" bs=4096 count=1 conv=notrunc,fsync 2>\/dev\/null || return 1/
M47|s/^      if \[ "\$LIVE" != yes \]; then$/      if true; then/
M48|s/^    \[ "\$a" = "unusable file" \] \&\& \[ \$try = 1 \] || break$/    break/
M49|s/of="\$f.new" bs=69632 count=1 conv=fsync/of="$f.new" bs=4096 count=1 conv=fsync/
M50|s/^  \[ -n "\$ok" \] \&\& \[ -f "\$f" \] \&\& \[ ! -L "\$f" \] \&\& HADES_DRIVE_FILE=\$f$/  [ -f "$f" ] \&\& [ ! -L "$f" ] \&\& HADES_DRIVE_FILE=$f/
M51|/^hades_hard_reset() {$/,/^}$/s/^  \[ "\$LIVE" = yes \] \&\& return 0$/  :/
M52|/^hades_hard_reset() {$/,/^}$/s/^  \[ "\$HADES_FIRST_START" = yes \] \&\& return 0$/  :/
M53|s/^  \[ "\$type" = ext4 \] \&\& { \[ -e /  { [ -e /
M54|s/^  \[ "\$type" = ext4 \] \&\& { \[ -e "\/sys\/class\/block\/\${part#\/dev\/}\/partition" \] || \[ "\$part" = \$HADES_CRYPT_DEV \]; } || return 0$/  [ "$type" = ext4 ] || return 0/
M55|s/^      dd if=\/dev\/zero of="\$HADES_SB_SLOT" bs=4096 count=1 conv=notrunc,fsync 2>\/dev\/null ||$/      true ||/
M56|s/^      hades_drive_wipe "\$f" || why=/      true || why=/
M57|s/^    for try in 1 2; do$/    for try in 1; do/
M58|/^hades_hard_reset() {$/,/^}$/s/^        why=""$/        :/
M59|s/^    if ( umask 077 \&\& mkdir -p "\$HADES_SB_SLOT_DIR" \&\& cp "\$key" "\$HADES_SB_SLOT.new" ) \&\& sync \&\&$/    if false \&\&/
M60|/^hades_hard_reset() {$/,/^}$/s/^    rm -f "\$key"$/    :/
M61|/^hades_hard_reset() {$/,/^}$/s/^  rm -f "\$m"$/  :/
M62|s/^    hades_hard_reset \\$/    true \\/
M63|s/^    \[ "\$HADES_RESET_DONE" = yes \] \&\& hades_reset_hide$/    :/
M64|s/^  \[ -n "\$HADES_RESET_RESULT" \] \&\& hades_request_result "\$HADES_RESET_RESULT"$/  :/
M65|/^hades_hard_reset() {$/,/^}$/s/^        why="the key slot of Secure Boot could not be written over"$/        :/
M66|s/^      hades_drive_wipe "\$f" || why="the file of the drive's secrets could not be written over"$/      hades_drive_wipe "$f" || :/
M67|s/^  dd if=\/dev\/zero of="\$1" bs=4096 count=17 conv=notrunc,fsync 2>\/dev\/null || return 1$/  dd if=\/dev\/zero of="$1" bs=4096 count=17 conv=notrunc,fsync 2>\/dev\/null/
M68|s/^    \[ -n "\$why" \] || umount \/storage || why=/    umount \/storage || why=/
M69|s/^        if hades_drive_wipe "\$f"; then$/        if hades_drive_wipe "$f" || true; then/
M70|s/^    4) \[ "\$HADES_DRIVE_SB" != yes \] || return 0 ;;$/    4) ;;/
M71|s/^    elif ! echo \$kept | tr ' ' '\\n' | hades_decision_keep hades-writable; then$/    elif echo $kept | tr ' ' '\\n' | hades_decision_keep hades-writable; then :; elif false; then/
M72|s/^    \[ \$rc != 4 \] || \[ "\$HADES_DRIVE_SB" != yes \] || rc=3$/    :/
M73|s/^  \[ "\$HADES_LEVEL" = none \]$/  false/
M74|s/^  if hades_off \&\& \[ "\$1" != clean \]; then$/  if false; then/
M75|/^hades_protection() {$/,/^}$/s/^  \[ \$rc != 4 \] || \[ "\$HADES_DRIVE_SB" != yes \] || rc=3$/  :/
M76|s/^      hades_protection_set "\$(echo "\$t" | grep -x 'ask on')"$/      hades_protection_set "$t"/
M85|s/^  if echo "\$1" | grep -qx 'entry off'; then HADES_ENTRY=no; fi$/  :/
M86|s/^  \[ "\$HADES_CONFIRM_KEEP" = yes \] || return 0$/  :/
M87|s/^    \[ "\$HADES_ENTRY" != no \] || t="\${t:+\$t$/    [ "$HADES_ENTRY" = no ] || t="${t:+$t/
M88|s/^    HADES_LEVEL=none HADES_NOTICES=no HADES_ENTRY=no$/    HADES_LEVEL=none HADES_NOTICES=no/
M89|/^hades_entry_allowed() {$/,/^}$/s/^    HADES_ENTRY=yes$/    :/
M77|/^hades_protection() {$/,/^}$/s/^      HADES_ASK=yes$/      :/
M78|s/^  if hades_off \&\& \[ "\$1" != clean \]; then$/  if hades_off; then/
M79|/^hades_unsealed_always() {$/,/^}$/s/^      HADES_UNSEALED_IS=yes$/      :/
M80|/^hades_films_partition() {$/,/^}$/s/^  for p in "\$HADES_BOOT_SYS\/block\/\$d"\/\*; do$/  for p in "$HADES_BOOT_SYS"\/block\/*\/*; do/
M81|/^hades_films_partition() {$/,/^}$/s/^  \[ \$n = 1 \] || return 0$/  [ $n -gt 0 ] || return 0/
M82|s/^  \[ "\$(sed -n 's\/^PARTNAME=\/\/p' \(.*\))" = "\$HADES_FILMS_NAME" \]$/  sed -n 's\/^PARTNAME=\/\/p' \1 | grep -q "$HADES_FILMS_NAME"/
M83|s/^  echo "\$films" 2>\/dev\/null >\/dev\/.hades_films$/  :/
M84|s/of="\$f.new" bs=69632 count=1 /of="$f.new" bs=4096 count=17 /
MUT
echo "seal-init: $TOTAL_PASS checks passed, $TOTAL_FAILS failed"
[ $TOTAL_FAILS = 0 ]
