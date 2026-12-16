#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# seal_init_test.sh <busybox> <init> <work folder> <kernel line> <menus folder>...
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
#             new, kept on the boot partition once allowed, and taken away from it without a question when the list no
#             longer names them; a list that is a link is not read.
#   shell     hades_shell_allowed: a console of root before the seal only where starts without the seal were allowed
#             (hades-unsealed), or after a yes at the computer (shell, or rescue at an error), asked once in a start;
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
# The functions are taken from the init (each from "<name>() {" to its first "}" alone), with their variables; their
# absolute paths are moved under a folder of the case. mount, sync, hades_system (blkid), hades_confirm, hades_flash_rw
# and hades_seal_say are stand-ins. Then each mutation of the init (below) must fail a check: "mutation Mn caught", or
# "MUTATION Mn ... not caught". The last line: "seal-init: N checks passed, M failed".
set -u
export LC_ALL=C
BB=${1:-} INIT=${2:-} W=${3:-} KL=${4:-}
[ $# -ge 5 ] && [ -x "$BB" ] && [ -f "$INIT" ] && [ -n "$KL" ] ||
  { echo "usage: $0 <busybox> <init> <work folder> <kernel line> <menus folder>..."; exit 2; }
shift 4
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
R=$W/root
FN=$W/functions.sh
FNS="hades_menu_lines hades_line_check hades_first_start hades_writable_partitions hades_shell_allowed hades_drive_wipe hades_drive_keep hades_drive_first"

# the functions of the init $1 into $FN, their absolute paths under $R; 1 when one is missing or a path is left
extract() {
  local fn
  {
    grep -E '^(HADES_KERNEL_LINE|HADES_FIRST_MARK|HADES_FIRST_START|HADES_WRITABLE|HADES_PARTS_LIST|HADES_DRIVE_REL|HADES_DRIVE_SIZE|HADES_DRIVE_FILE|HADES_DRIVE_HOW_FILE)=' "$1"
    for fn in $FNS; do
      awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$1"
    done
  } | sed -e 's|/proc/cmdline|$R/proc/cmdline|g' -e 's|/sys/class/block/|$R/sys/class/block/|g' \
          -e 's|/sysroot/|$R/sysroot/|g' -e 's|\([ ="]\)/flash|\1$R/flash|g' -e 's|\([ ="]\)/storage|\1$R/storage|g' \
          -e 's|>/dev/console|>$R/console|g' -e 's|=/dev/\.hades_drive_how$|=$R/dev/.hades_drive_how|' > "$FN"
  for fn in $FNS; do
    grep -q "^$fn() {\$" "$FN" || return 1
  done
  ! grep -v '^ *#' "$FN" | sed 's|\$R/[^ "]*||g' | grep -E '(^|[^A-Za-z_])/(proc|sys|sysroot|flash|storage|dev/console|dev/\.hades)([/ "_]|$)' |
    grep -q .
}

setup() {
  rm -rf -- "$R"
  mkdir -p "$R/proc" "$R/flash/EFI/BOOT" "$R/storage" "$R/sysroot/flash" "$R/sysroot/storage/.config" \
    "$R/sysroot/usr/bin" "$R/sysroot/usr/lib/libreelec" "$R/sys/class/block" "$R/dev"
}
# one start: the stand-ins, the functions, then $1
start() {
  rm -f "$R/kmsg" "$R/asked" "$R/mounts.log" "$R/system.log" "$R/flash-rw.log" "$R/orders"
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
hades_seal_say() { echo "\$1" >> \$R/kmsg; }
hades_system() {
  local d x
  echo "\$*" >> \$R/system.log
  for x; do d=\$x; done
  case "\$*" in
    "blkid -p -o value -s TYPE "*) cat "\$R/dev/\${d##*/}.type" 2>/dev/null ;;
    "blkid -p -o value -s PART_ENTRY_TYPE "*) cat "\$R/dev/\${d##*/}.ptype" 2>/dev/null ;;
  esac
  return 0
}
hades_confirm() {
  echo "\$*" >> \$R/asked
  return \$(cat \$R/confirm-rc 2>/dev/null || echo 1)
}
hades_flash_rw() {
  echo "\$1" >> \$R/flash-rw.log
  eval "\$1"
}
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
  held() { if [ -f "$R/sysroot/flash/hades-writable" ]; then tr '\n' ' ' < "$R/sysroot/flash/hades-writable" | sed 's/ $//'; else echo none; fi; }
  D1=1a2b3c4d-0000-4000-8000-000000000001 D2=1a2b3c4d-0000-4000-8000-000000000002
  EFI=1a2b3c4d-0000-4000-8000-0000000000e1 MSR=1a2b3c4d-0000-4000-8000-0000000000e2 REC=1a2b3c4d-0000-4000-8000-0000000000e3
  setup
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
  check "writable 1 kept on the boot partition" "$D1" "$(held)"
  check "writable 2 asked once: the next start" "$D1 none" "$(wr) $(asked)"
  check "writable 2 nothing written again" "" "$(cat "$R/flash-rw.log" 2>/dev/null)"
  list "writable nvme0n1p3 part=$D1" "writable sda3 part=d1e2f3a4-03"
  echo 1 > "$R/confirm-rc"
  check "writable 3 a new one not allowed: the one allowed before alone" "$D1" "$(wr)"
  check "writable 3 asked for the new one alone, said" "writable d1e2f3a4-03|partitions made writable in the settings, not allowed at the computer: they stay read-only: d1e2f3a4-03" "$(asked)|$(cat "$R/kmsg")"
  check "writable 3 the boot partition as it was" "$D1" "$(held)"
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
  check "writable 7 a PARTUUID listed in capitals alone" "$D1 writable $D1 $D1" "$(wr) $(asked) $(held)"

  # shell
  sh_ok() { start 'hades_shell_allowed '"${1:-}"'; echo "shell=$?"; hades_shell_allowed; echo "again=$?"'; echo "$(out shell=) $(out again=) $(asked)"; }
  setup; : > "$R/flash/hades-unsealed"; echo 1 > "$R/confirm-rc"
  check "shell 1 starts without the seal allowed (hades-unsealed on /flash)" "shell=0 again=0 none" "$(sh_ok)"
  setup; : > "$R/sysroot/flash/hades-unsealed"; echo 1 > "$R/confirm-rc"
  check "shell 2 ... or in /sysroot/flash" "shell=0 again=0 none" "$(sh_ok)"
  setup; echo 0 > "$R/confirm-rc"
  check "shell 3 hades-confirm cannot run (no system image yet): no console" "shell=1 again=1 none" "$(sh_ok)"
  setup; : > "$R/sysroot/usr/bin/python3"; chmod 755 "$R/sysroot/usr/bin/python3"; : > "$R/sysroot/usr/lib/libreelec/hades-confirm"
  echo 0 > "$R/confirm-rc"
  check "shell 4 at an error: rescue, asked once" "shell=0 again=0 rescue hades_seal_prepare" "$(sh_ok error)"
  echo 1 > "$R/confirm-rc"
  check "shell 5 break= or debugging: shell, a no, asked once" "shell=1 again=1 shell hades_seal_prepare" "$(sh_ok)"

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
    "$(echo "$x" | grep -q '^    HADES_SEAL_LINE=".*${HADES_DRIVE_FILE:+ drive=$HADES_DRIVE_FILE}' && echo yes) $([ "$(echo "$x" | grep -n '^    hades_drive_keep "$storage"$' | cut -d: -f1)" -lt "$(echo "$x" | grep -n '^    HADES_SEAL_LINE=' | cut -d: -f1)" ] 2>/dev/null && echo yes)"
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
}

checks "$INIT"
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
M34|s/^    proven) \[ -n "\$ok" \] || make=yes ;;$/    proven) ;;/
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
M45|s/^  dd if=\/dev\/zero of="\$1" bs=4096 count=17 conv=notrunc,fsync 2>\/dev\/null$/  :/
M46|s/^  dd if=\/dev\/zero of="\$1" bs=4096 count=17 conv=notrunc,fsync 2>\/dev\/null$/  dd if=\/dev\/zero of="$1" bs=4096 count=1 conv=notrunc,fsync 2>\/dev\/null/
M47|s/^      if \[ "\$LIVE" != yes \]; then$/      if true; then/
M48|s/^    \[ "\$a" = "unusable file" \] \&\& \[ \$try = 1 \] || break$/    break/
M49|s/of="\$f.new" bs=4096 count=17 conv=fsync/of="$f.new" bs=4096 count=1 conv=fsync/
M50|s/^  \[ -n "\$ok" \] \&\& \[ -f "\$f" \] \&\& \[ ! -L "\$f" \] \&\& HADES_DRIVE_FILE=\$f$/  [ -f "$f" ] \&\& [ ! -L "$f" ] \&\& HADES_DRIVE_FILE=$f/
MUT
echo "seal-init: $TOTAL_PASS checks passed, $TOTAL_FAILS failed"
[ $TOTAL_FAILS = 0 ]
