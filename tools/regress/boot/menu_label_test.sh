#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# menu_label_test.sh <busybox> <internal-disks> <menus of today> <menus older-look> <menus older-text> <work folder>
#                    <kernel-line.sh>
#
# (2.0, D5) What the entry of the boot menus that shows the internal disks says of itself: "internal-disks label"
# (packages/sysutils/busybox/scripts/internal-disks) with the busybox of the image, on a boot partition of files in the
# work folder. A copy of the script is run with its paths put there (each one checked to be put: never /flash, /proc,
# /run, /sys or /storage of this computer), a stand-in for mount that remounts the boot partition in a mounts file of
# its own, and a stand-in for internal-partitions that says whether the list gives a partition write access.
#   1  setting off, write access given: the menus say read-only and are not written; with no seal file (the init,
#      before securityfs is mounted), not sealed, and nothing on the standard error
#   2  setting on, no write access: read-only
#   3  setting on and write access: writable, in the two lines of syslinux.cfg and the class of grub.cfg, and nothing
#      else of the menus changes; status, wait and option still read and change them
#   4  write access taken away again: read-only, the menus as they were, byte for byte
#   5  "on" and "off" take what the entry says with them
#   6  a theme without the picture that says writable: grub.cfg keeps the class that says read-only, and says why
#   7  no theme on the boot partition: the class changes
#   8  sealed: nothing written, "next-start"
#   9  the menus of 1.0 RC6 to RC8 and of 1.0 RC4: there and back; a menu without those lines is left as it is. And
#      (3.0) the names that the entries of the BIOS menu had before are those of today after a start, and nothing else of
#      that menu changes
#  10  the boot partition cannot be made writable: the menus as they were; an unknown menu: nothing written
#  11  (2.0) an option whose word is in a line more than once (log_buf_len=, put there by hand beside the one that
#      scripts/mkimage writes), which a change of one word cannot make off: "option initcall_debug off" refused with
#      exit status 20, not sealed and sealed, saying the line and the word to take out, the menus as they were and,
#      sealed, no request left (one that the next start would try and fail at every start); the same through
#      kernel-line.sh of hades-diag (a copy of it with its paths put in the case, run with the busybox of the image),
#      which says so and that every start fails until the word goes, never that the diagnostics are off. And the other
#      way, sealed: one word with another value is asked for ("requested"), and so is the switch of the diagnostics
#      turned on, which kernel-line.sh says is asked for the next start, and says nothing more when it is asked for
#      already
#  12  (3.0) option dma, the memory protection of the entry that shows the internal disks: off in the menus of today; on,
#      its two words, those of "Run", at the end of the kernel line of that entry alone, in both menus; off again, the
#      menus of before byte for byte; with what the entry says changed, the same; one word of the two, put there by hand:
#      neither on nor off, and off takes it out; sealed, asked for and not written
#  13  (3.0) option amdgpu.dvbridge_dce, whose default is the card's: "default" in the menus of today and in those of 1.0
#      RC4, which have no word for it; on, =1 on the three entries that start the system for use; off, =n there, also
#      where the menus had no word; default again, the menus of today byte for byte. A choice of off is kept in the
#      storage and nothing else is, and goes with on and with default, also where the menus say it already. "default" is
#      not a value of the other options, which stay off without a choice. Sealed, asked for and not written, also
#      "default"; and a folder that is a link is not written through
# Then each mutation of the script (MUTATIONS below), and of kernel-line.sh (KMUTATIONS), must fail a check: "mutation
# Mn caught", or "MUTATION Mn not caught". Last line: "menu-label: N checks passed, M failed".
set -u
BB=$1 SRC=$2 TODAY=$3 OLOOK=$4 OTEXT=$5 W=$6 KSRC=${7:-}
PASS=0 FAILS=0
QUIET=0
ok() { PASS=$((PASS + 1)); [ $QUIET = 1 ] || echo "ok   $1"; }
fail() { FAILS=$((FAILS + 1)); [ $QUIET = 1 ] || echo "FAIL $1"; }
check() { if [ "$2" = "$3" ]; then ok "$1: $3"; else fail "$1: \"$3\" (must be \"$2\")"; fi; }
yes_if() { if eval "$2"; then ok "$1"; else fail "$1"; fi; }

RO_GRUB='menuentry "Run (internal disks read-only)" --class hades-internal {'
RW_GRUB='menuentry "Run (internal disks read-only)" --class hades-internal-write {'
RO_HELP='           The same, and their files open read-only.'
RW_HELP='           As always, and the partitions you allowed can be written to.'
RO_SAY='SAY internal:  like run, and shows the internal disks, mounted read-only'
RW_SAY='SAY internal:  like run; the partitions chosen in the settings are writable'

case "$W" in /*/*) ;; *) echo "FAIL 0 the work folder must be an absolute path: $W"; exit 1 ;; esac
rm -rf -- "$W"
mkdir -p "$W/bin" || exit 1
# (the applets of the busybox of the image, and mount in its place)
for a in $("$BB" --list); do ln -s "$BB" "$W/bin/$a"; done
rm -f "$W/bin/mount"
cat > "$W/bin/mount" <<EOF
#!$W/bin/sh
# (a stand-in: remounts the boot partition of the case \$TC in its mounts file, and fails where \$TC/mount-fails is)
echo "\$*" >> "\$TC/mount.log"
[ -e "\$TC/mount-fails" ] && exit 1
case "\$*" in
  "-o remount,rw \$TC/flash") sed -i "s| \$TC/flash vfat ro,| \$TC/flash vfat rw,|" "\$TC/mounts" ;;
  "-o remount,ro \$TC/flash") sed -i "s| \$TC/flash vfat rw,| \$TC/flash vfat ro,|" "\$TC/mounts" ;;
  *) exit 1 ;;
esac
EOF
chmod 755 "$W/bin/mount"

# the script under test, with its paths in the case $TC (set when it runs) and the mutation $1, if any
SED_PATHS='
s|^PATH=/usr/bin:/usr/sbin$|PATH=@BIN@|
s|^FLASH=/flash$|FLASH=$TC/flash|
s|^MOUNTS=/proc/mounts$|MOUNTS=$TC/mounts|
s|^CMDLINE=/proc/cmdline$|CMDLINE=$TC/cmdline|
s|^LOCK=/run/hades-flash.lock$|LOCK=$TC/run/hades-flash.lock|
s|^WORK=/run/internal-disks.\$\$$|WORK=$TC/run/internal-disks.$$|
s|^SEAL=/sys/kernel/security/hades/seal$|SEAL=$TC/seal|
s|^REQUESTS=/storage/.hades-requests$|REQUESTS=$TC/requests|
s|^PARTITIONS=/usr/lib/libreelec/internal-partitions$|PARTITIONS=$TC/partitions|
s|^CHOSEN=/storage/.cache/hades-boot-options$|CHOSEN=$TC/chosen|
'
make_script() { # <out> [<mutation sed>]
  sed -e "$(echo "$SED_PATHS" | sed "s|@BIN@|$W/bin|")" ${2:+-e "$2"} "$SRC" > "$1"
}
make_script "$W/internal-disks"
n=$(grep -c -E '^(PATH=|FLASH=|MOUNTS=|CMDLINE=|LOCK=|WORK=|SEAL=|REQUESTS=|PARTITIONS=|CHOSEN=)' "$W/internal-disks")
m=$(grep -c -E "^(PATH=$W/bin|FLASH=\\\$TC/|MOUNTS=\\\$TC/|CMDLINE=\\\$TC/|LOCK=\\\$TC/|WORK=\\\$TC/|SEAL=\\\$TC/|REQUESTS=\\\$TC/|PARTITIONS=\\\$TC/|CHOSEN=\\\$TC/)" "$W/internal-disks")
if [ "$n" != 10 ] || [ "$m" != 10 ]; then
  echo "FAIL 0 the paths of the script are not where they were ($m of 10 put, $n lines): nothing is run"
  echo "menu-label: 0 checks passed, 1 failed"
  exit 1
fi
# kernel-line.sh of hades-diag, with its paths in the case $TC and internal-disks the script under test (IDS, through a
# stand-in that runs it with the busybox of the image), and the mutation $2, if any
SED_KLINE='
s|^PATH=/usr/bin:/usr/sbin$|PATH=@BIN@|
s|^FLASH=/flash$|FLASH=$TC/flash|
s|^ID=/usr/lib/libreelec/internal-disks$|ID=@ID@|
s|^KMSG=/dev/kmsg$|KMSG=$TC/kmsg|
'
printf '#!%s/bin/sh\nexec %s/bin/sh "$IDS" "$@"\n' "$W" "$W" > "$W/id-run"
chmod 755 "$W/id-run"
make_kline() { # <out> [<mutation sed>]
  sed -e "$(echo "$SED_KLINE" | sed -e "s|@BIN@|$W/bin|" -e "s|@ID@|$W/id-run|")" ${2:+-e "$2"} "$KSRC" > "$1"
}
if [ ! -f "$KSRC" ]; then
  echo "FAIL 0 no kernel-line.sh given: nothing is run"
  echo "menu-label: 0 checks passed, 1 failed"
  exit 1
fi
make_kline "$W/kernel-line.sh"
n=$(grep -c -E '^(PATH=|FLASH=|ID=|KMSG=)' "$W/kernel-line.sh")
m=$(grep -c -E "^(PATH=$W/bin|FLASH=\\\$TC/|ID=$W/id-run|KMSG=\\\$TC/)" "$W/kernel-line.sh")
if [ "$n" != 4 ] || [ "$m" != 4 ]; then
  echo "FAIL 0 the paths of kernel-line.sh are not where they were ($m of 4 put, $n lines): nothing is run"
  echo "menu-label: 0 checks passed, 1 failed"
  exit 1
fi

# case <name> <menus folder> <theme: both|missing|none>: a boot partition of its own, read-only, not sealed, the
# list without write access
case_new() {
  TC=$X/c-$1
  export TC
  rm -rf -- "$TC"
  mkdir -p "$TC/flash/EFI/BOOT" "$TC/run"
  [ -f "$2/syslinux.cfg" ] && cp "$2/syslinux.cfg" "$TC/flash/syslinux.cfg"
  [ -f "$2/EFI_BOOT_grub.cfg" ] && cp "$2/EFI_BOOT_grub.cfg" "$TC/flash/EFI/BOOT/grub.cfg"
  case "$3" in
    both|missing)
      for s in 1920x1080 1024x768; do
        mkdir -p "$TC/flash/EFI/BOOT/hades/$s/icons"
        echo picture > "$TC/flash/EFI/BOOT/hades/$s/icons/hades-internal.png"
        { [ "$3" = both ] || [ $s = 1920x1080 ]; } && echo picture > "$TC/flash/EFI/BOOT/hades/$s/icons/hades-internal-write.png"
      done
      ;;
  esac
  echo "/dev/sda1 $TC/flash vfat ro,relatime 0 0" > "$TC/mounts"
  echo "boot=UUID=0A1B-2C3D disk=UUID=0a1b2c3d portable quiet" > "$TC/cmdline"
  echo unsealed > "$TC/seal"
  echo no > "$TC/writable"
  printf '#!%s/bin/sh\n[ "$1" = writable ] && cat "%s/writable"\n' "$W" "$TC" > "$TC/partitions"
  chmod 755 "$TC/partitions"
  : > "$TC/mount.log"
}
idisks() { "$W/bin/sh" "$SCRIPT" "$@" 2> "$TC/err"; }
kline() { IDS=$SCRIPT "$W/bin/sh" "$KLINE" 2> "$TC/kerr"; }
G() { echo "$TC/flash/EFI/BOOT/grub.cfg"; }
S() { echo "$TC/flash/syslinux.cfg"; }
lines() { grep -c -x -F -e "$2" "$1" 2> /dev/null; }
# the menus of the case with each line that says writable in its read-only form
as_read_only() {
  sed -e "s|^$RW_GRUB\$|$RO_GRUB|" "$(G)" > "$TC/g.ro"
  awk -v c="$RW_HELP" -v d="$RO_HELP" -v e="$RW_SAY" -v f="$RO_SAY" \
    '{ if ($0 == c) print d; else if ($0 == e) print f; else print }' "$(S)" > "$TC/s.ro"
}
same_files() { cmp -s "$1" "$2"; }

run_cases() {
  # 1: off, write access given
  case_new t1 "$TODAY" both
  echo yes > "$TC/writable"
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  check "1 off with write access: what the menus say" "read-only" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  yes_if "1 the menus not written" 'same_files "$TC/g0" "$(G)" && same_files "$TC/s0" "$(S)" && [ ! -s "$TC/mount.log" ]'
  rm -f "$TC/seal"
  check "1 no seal file: what the menus say" "read-only" "$(idisks label status)"
  check "1 no seal file: the standard error" "" "$(cat "$TC/err")"

  # 2: on, no write access
  case_new t2 "$TODAY" both
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  check "2 on: the setting" "on" "$(idisks on)"
  check "2 on without write access: what the menus say" "read-only" "$(idisks label status)"
  cp "$(G)" "$X/g.on"; cp "$(S)" "$X/s.on"

  # 3: on and write access
  case_new t3 "$TODAY" both
  idisks on > /dev/null
  echo yes > "$TC/writable"
  check "3 on with write access: label" "writable changed" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  check "3 grub.cfg: the class that says writable, once" "1 0" "$(lines "$(G)" "$RW_GRUB") $(lines "$(G)" "$RO_GRUB")"
  check "3 syslinux.cfg: the two lines that say writable" "2 0" \
    "$(grep -c -x -F -e "$RW_HELP" -e "$RW_SAY" "$(S)") $(grep -c -x -F -e "$RO_HELP" -e "$RO_SAY" "$(S)")"
  as_read_only
  yes_if "3 nothing else of the menus changed" 'same_files "$TC/g.ro" "$X/g.on" && same_files "$TC/s.ro" "$X/s.on"'
  check "3 label status" "writable" "$(idisks label status)"
  check "3 status still reads the menus" "on" "$(idisks status)"
  check "3 label again: nothing to do" "writable" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  check "3 the boot partition read-only again" "ro" "$(awk '{ print substr($4, 1, 2) }' "$TC/mounts")"
  check "3 wait 3 on those menus" "3" "$(idisks wait 3)"
  check "3 option on those menus" "on" "$(idisks option i915.hdmi_hdr_gmp on)"
  check "3 still writable after them" "writable" "$(idisks label status)"

  # 4: write access taken away
  case_new t4 "$TODAY" both
  idisks on > /dev/null
  echo yes > "$TC/writable"; idisks label > /dev/null
  echo no > "$TC/writable"
  check "4 write access taken away: label" "read-only changed" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  yes_if "4 the menus as they were with the setting on, byte for byte" 'same_files "$(G)" "$X/g.on" && same_files "$(S)" "$X/s.on"'

  # 5: on and off
  case_new t5 "$TODAY" both
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  echo yes > "$TC/writable"
  check "5 on with write access" "on" "$(idisks on)"
  check "5 on: what the menus say" "writable" "$(idisks label status)"
  check "5 off" "off" "$(idisks off)"
  check "5 off: what the menus say" "read-only" "$(idisks label status)"
  yes_if "5 the menus as they were before on, byte for byte" 'same_files "$TC/g0" "$(G)" && same_files "$TC/s0" "$(S)"'

  # 6: a theme without the picture
  case_new t6 "$TODAY" missing
  idisks on > /dev/null
  echo yes > "$TC/writable"
  check "6 a picture missing: label" "mixed changed" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  check "6 grub.cfg keeps the class that says read-only" "0 1" "$(lines "$(G)" "$RW_GRUB") $(lines "$(G)" "$RO_GRUB")"
  check "6 syslinux.cfg says writable" "writable" "$(grep -c -x -F -e "$RW_HELP" -e "$RW_SAY" "$(S)" | sed 's/^2$/writable/')"
  yes_if "6 and says why" 'grep -q "has no picture for the one that says writable" "$TC/err"'
  check "6 label again: nothing more to do" "mixed" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"

  # 7: no theme
  case_new t7 "$TODAY" none
  idisks on > /dev/null
  echo yes > "$TC/writable"
  check "7 no theme: label" "writable changed" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"

  # 8: sealed
  case_new t8 "$TODAY" both
  idisks on > /dev/null
  echo yes > "$TC/writable"
  echo sealed > "$TC/seal"
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"; : > "$TC/mount.log"
  check "8 sealed: label" "writable next-start" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  yes_if "8 sealed: nothing written, the boot partition not remounted" 'same_files "$TC/g0" "$(G)" && same_files "$TC/s0" "$(S)" && [ ! -s "$TC/mount.log" ]'

  # 9: menus of before
  case_new t9a "$OLOOK" both
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  idisks on > /dev/null
  cp "$(G)" "$TC/g1"; cp "$(S)" "$TC/s1"
  echo yes > "$TC/writable"
  check "9 1.0 RC6 to RC8: label" "writable changed" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  echo no > "$TC/writable"
  check "9 1.0 RC6 to RC8: back" "read-only changed" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  yes_if "9 1.0 RC6 to RC8: as they were, byte for byte" 'same_files "$TC/g1" "$(G)" && same_files "$TC/s1" "$(S)"'
  # (a start with nothing chosen: what the init runs)
  case_new t9d "$OLOOK" both
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  check "9 the names of before 3.0: label" "read-only changed" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  names() { awk '/^  MENU LABEL /, /^  ENDTEXT/' "$1"; }
  check "9 the names of before 3.0: those of today" "$(names "$TODAY/syslinux.cfg")" "$(names "$(S)")"
  yes_if "9 the names of before 3.0: nothing else changed" \
    'awk "/^  MENU LABEL /, /^  ENDTEXT/ { next } 1" "$TC/s0" > "$TC/a" && awk "/^  MENU LABEL /, /^  ENDTEXT/ { next } 1" "$(S)" | cmp -s - "$TC/a" && [ -s "$TC/a" ] && same_files "$TC/g0" "$(G)"'
  check "9 the names of before 3.0: once" "read-only" "$(idisks label | tr '\n' ' ' | sed 's/ $//')"
  case_new t9b "$OTEXT" none
  idisks on > /dev/null
  cp "$(G)" "$TC/g1"
  echo yes > "$TC/writable"
  check "9 1.0 RC4: grub.cfg has none of the lines" "0" "$(grep -c -x -F -e "$RO_GRUB" -e "$RW_GRUB" "$(G)")"
  idisks label > "$TC/out"; rc=$?
  check "9 1.0 RC4: label" "0 $NINE_B" "$rc $(tr '\n' ' ' < "$TC/out" | sed 's/ $//')"
  yes_if "9 1.0 RC4: grub.cfg left as it is" 'same_files "$TC/g1" "$(G)"'
  # (the grub.cfg of 1.0 RC4, which has none of the lines, beside a syslinux.cfg of today, which has them)
  case_new t9c "$OTEXT" none
  cp "$TODAY/syslinux.cfg" "$(S)"
  idisks on > /dev/null
  cp "$(G)" "$TC/g1"
  echo yes > "$TC/writable"
  idisks label > "$TC/out"; rc=$?
  check "9 grub.cfg of 1.0 RC4, syslinux.cfg of today: label" "0 writable changed" "$rc $(tr '\n' ' ' < "$TC/out" | sed 's/ $//')"
  yes_if "9 grub.cfg of 1.0 RC4 left as it is" 'same_files "$TC/g1" "$(G)"'

  # 10: the boot partition cannot be made writable; an unknown menu
  case_new t10 "$TODAY" both
  idisks on > /dev/null
  echo yes > "$TC/writable"
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  : > "$TC/mount-fails"
  idisks label > /dev/null; rc=$?
  check "10 not writable: exit status" "20" "$rc"
  yes_if "10 not writable: the menus as they were" 'same_files "$TC/g0" "$(G)" && same_files "$TC/s0" "$(S)"'
  rm -f "$TC/mount-fails"
  echo "set something=else" >> "$(G)"
  cp "$(G)" "$TC/g0"
  idisks label > /dev/null; rc=$?
  check "10 an unknown menu: exit status" "11" "$rc"
  yes_if "10 an unknown menu: nothing written" 'same_files "$TC/g0" "$(G)" && same_files "$TC/s0" "$(S)"'

  # 11: a word twice in a line (log_buf_len=, added by hand), which a change of one word cannot make off
  case_new t11 "$TODAY" both
  sed -i 's/ log_buf_len=0M/ log_buf_len=0M log_buf_len=4M/' "$(S)" "$(G)"
  local n say
  n=$(grep -n -m1 'log_buf_len=4M' "$(S)" | cut -d: -f1)
  say="syslinux.cfg could not be made: its line $n has log_buf_len= 2 times (log_buf_len=0M log_buf_len=4M), and a change writes it once; take log_buf_len=4M out of that line"
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  check "11 a word twice: the option" "other" "$(idisks option initcall_debug)"
  idisks option initcall_debug off > /dev/null; rc=$?
  check "11 a word twice, not sealed: exit status" "20" "$rc"
  check "11 not sealed: the line and the word to take out" "1" "$(grep -c -F "$say" "$TC/err")"
  : > "$TC/kmsg"
  kline; rc=$?
  check "11 not sealed: kernel-line.sh, its exit status" "20" "$rc"
  check "11 not sealed: kernel-line.sh names the line, and says that every start fails until it has the word once" "1" \
    "$(grep -F "$say" "$TC/kmsg" | grep -c -F 'every start tries again, and fails until that line has the word once')"
  echo sealed > "$TC/seal"
  idisks option initcall_debug off > /dev/null; rc=$?
  check "11 a word twice, sealed: exit status, and no request left" "20 none" "$rc $([ -e "$TC/requests/menu" ] && echo request || echo none)"
  check "11 sealed: the line and the word to take out" "1" "$(grep -c -F "$say" "$TC/err")"
  : > "$TC/kmsg"
  kline; rc=$?
  check "11 sealed: kernel-line.sh, its exit status, and no request left" "20 none" "$rc $([ -e "$TC/requests/menu" ] && echo request || echo none)"
  check "11 sealed: kernel-line.sh names the line, and never says that the diagnostics are off" "1 0" \
    "$(grep -c -F "$say" "$TC/kmsg") $(grep -c 'the diagnostics are' "$TC/kmsg")"
  yes_if "11 the menus as they were, the boot partition not remounted" 'same_files "$TC/g0" "$(G)" && same_files "$TC/s0" "$(S)" && [ ! -s "$TC/mount.log" ]'
  # (the other way, sealed: one word with another value can be made off, and is asked for)
  cp "$TODAY/syslinux.cfg" "$(S)"; cp "$TODAY/EFI_BOOT_grub.cfg" "$(G)"
  sed -i 's/ log_buf_len=0M/ log_buf_len=4M/' "$(S)" "$(G)"
  check "11 one word with another value, sealed: asked for" "off requested" "$(idisks option initcall_debug off | tr '\n' ' ' | sed 's/ $//')"
  check "11 one word with another value: the request" "option initcall_debug off" "$(cat "$TC/requests/menu" 2> /dev/null)"
  rm -rf -- "$TC/requests"
  # (the switch of the diagnostics turned on, sealed, with the menus of today: asked for the next start, said so once)
  cp "$TODAY/syslinux.cfg" "$(S)"; cp "$TODAY/EFI_BOOT_grub.cfg" "$(G)"
  : > "$TC/flash/DIAG-ON.TXT"
  : > "$TC/kmsg"
  kline; rc=$?
  check "11 the switch on, sealed: kernel-line.sh, its exit status and the request" "0 option initcall_debug on" "$rc $(cat "$TC/requests/menu" 2> /dev/null)"
  check "11 the switch on, sealed: kernel-line.sh says it is asked for the next start" "1" \
    "$(grep -c -F 'the diagnostics are on: initcall_debug=1 log_buf_len=1M is asked for the next start' "$TC/kmsg")"
  : > "$TC/kmsg"
  kline; rc=$?
  check "11 asked for already: kernel-line.sh says nothing more" "0 0" "$rc $(grep -c '' "$TC/kmsg")"
  yes_if "11 sealed: the menus of today not written" 'cmp -s "$TODAY/syslinux.cfg" "$(S)" && cmp -s "$TODAY/EFI_BOOT_grub.cfg" "$(G)" && [ ! -s "$TC/mount.log" ]'

  # 12: the memory protection of the entry that shows the internal disks
  local words=" iommu.passthrough=0 intel_iommu=on,igfx_off" f
  case_new t12 "$TODAY" both
  check "12 today" "off" "$(idisks option dma)"
  idisks option dma on > /dev/null; rc=$?
  check "12 on: exit status, and what it says then" "0 on" "$rc $(idisks option dma)"
  yes_if "12 Run has those words" 'grep -A9 "^LABEL run" "$(S)" | grep -m1 APPEND | grep -q -F -e "$words"'
  for f in S G; do
    [ $f = S ] && cp "$TODAY/syslinux.cfg" "$TC/was" || cp "$TODAY/EFI_BOOT_grub.cfg" "$TC/was"
    diff "$TC/was" "$($f)" > "$TC/diff"
    check "12 on, $f: one line changed, that of the entry that shows the internal disks, and only by the words at its end" "1 1 yes" \
      "$(grep -c '^<' "$TC/diff") $(grep -c '^>' "$TC/diff") $([ "$(sed -n 's/^< //p' "$TC/diff")$words" = "$(sed -n 's/^> //p' "$TC/diff")" ] && ! grep -q 'hades.otherdisks=hide' "$TC/diff" && echo yes)"
  done
  idisks option dma off > /dev/null
  yes_if "12 off again: the menus of today" 'cmp -s "$TODAY/syslinux.cfg" "$(S)" && cmp -s "$TODAY/EFI_BOOT_grub.cfg" "$(G)"'
  sed -i "s/^$RO_HELP\$/$RW_HELP/" "$(S)"; sed -i "s/^$RO_GRUB\$/$RW_GRUB/" "$(G)"
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  idisks option dma on > /dev/null
  check "12 some partitions writable: on" "on" "$(idisks option dma)"
  idisks option dma off > /dev/null
  yes_if "12 ... and off: as it was" 'cmp -s "$TC/s0" "$(S)" && cmp -s "$TC/g0" "$(G)"'
  cp "$TODAY/syslinux.cfg" "$(S)"; cp "$TODAY/EFI_BOOT_grub.cfg" "$(G)"
  sed -i '/^menuentry "Run (internal/,/^}/s/^\(\tlinux .*\)$/\1 intel_iommu=on,igfx_off/' "$(G)"
  check "12 one word of the two in one menu" "other" "$(idisks option dma | head -n 1)"
  idisks option dma off > /dev/null
  yes_if "12 ... and off: neither" 'cmp -s "$TODAY/EFI_BOOT_grub.cfg" "$(G)"'
  : > "$TC/mount.log"
  echo sealed > "$TC/seal"
  check "12 sealed: asked for" "on requested" "$(idisks option dma on | tr '\n' ' ' | sed 's/ $//')"
  check "12 sealed: the request" "option dma on" "$(cat "$TC/requests/menu" 2> /dev/null)"
  yes_if "12 sealed: the menus not written" 'cmp -s "$TODAY/syslinux.cfg" "$(S)" && cmp -s "$TODAY/EFI_BOOT_grub.cfg" "$(G)" && [ ! -s "$TC/mount.log" ]'

  # 13: the Dolby Vision tunnel of the older Radeon cards: on, off, or what the card has by itself
  local dce=amdgpu.dvbridge_dce v kept
  # the words of it in both menus, each with how many times it is there; what the storage keeps of it
  dce_words() { cat "$(S)" "$(G)" | grep -o ' amdgpu\.dvbridge_dce=[^ ]*' | sort | uniq -c | tr -s ' \n' ' ' | sed 's/^ //; s/ $//'; }
  dce_kept() { [ -d "$TC/chosen" ] && ( cd "$TC/chosen" && for v in .[!.]* *; do [ -f "$v" ] && echo "$v $(cat "$v")"; done ); }
  case_new t13 "$TODAY" both
  cp "$(G)" "$TC/g0"; cp "$(S)" "$TC/s0"
  check "13 today" "default" "$(idisks option $dce)"
  check "13 the others without a choice" "off off" "$(idisks option i915.hdmi_hdr_gmp) $(idisks option i915.pcon_hd_audio)"
  idisks option $dce on > /dev/null; rc=$?
  check "13 on: exit status, what it says then, the words and what is kept" "0 on 6 amdgpu.dvbridge_dce=1 " "$rc $(idisks option $dce) $(dce_words) $(dce_kept)"
  idisks option $dce off > /dev/null; rc=$?
  check "13 off: exit status, what it says then, the words and what is kept" "0 off 6 amdgpu.dvbridge_dce=n $dce off" "$rc $(idisks option $dce) $(dce_words) $(dce_kept)"
  sed 's/ amdgpu\.dvbridge_dce=n/ amdgpu.dvbridge_dce=0/' "$(G)" > "$TC/g1"; sed 's/ amdgpu\.dvbridge_dce=n/ amdgpu.dvbridge_dce=0/' "$(S)" > "$TC/s1"
  yes_if "13 off: nothing else of the menus changed" 'same_files "$TC/g0" "$TC/g1" && same_files "$TC/s0" "$TC/s1"'
  # (the menus written anew by a program that installs Hades: the choice is still there to be put back)
  cp "$TC/g0" "$(G)"; cp "$TC/s0" "$(S)"
  check "13 menus written anew: what they say, and what is kept" "default $dce off" "$(idisks option $dce) $(dce_kept)"
  check "13 ... and off again" "off" "$(idisks option $dce off)"
  rm -rf -- "$TC/chosen"
  idisks option $dce off > /dev/null
  check "13 off where the menus say it already: kept" "$dce off" "$(dce_kept)"
  idisks option $dce default > /dev/null; rc=$?
  check "13 default: exit status, and what is kept" "0 " "$rc $(dce_kept)"
  yes_if "13 default: the menus of today" 'same_files "$TC/g0" "$(G)" && same_files "$TC/s0" "$(S)"'
  idisks option $dce off > /dev/null
  idisks option $dce on > /dev/null
  check "13 on after off: nothing kept" "on " "$(idisks option $dce) $(dce_kept)"
  idisks option i915.hdmi_hdr_gmp default > /dev/null; rc=$?
  check "13 the others have no default to go back to: exit status" "1" "$rc"
  idisks option i915.hdmi_hdr_gmp on > /dev/null; idisks option i915.hdmi_hdr_gmp off > /dev/null
  check "13 the others: off is not kept" "off " "$(idisks option i915.hdmi_hdr_gmp) $(dce_kept)"
  sed -i '0,/ amdgpu\.dvbridge_dce=1/s// amdgpu.dvbridge_dce=n/' "$(S)"
  check "13 off in one entry and on in the others" "mixed" "$(idisks option $dce)"
  sed -i 's/ amdgpu\.dvbridge_dce=./ amdgpu.dvbridge_dce=n/' "$(S)" "$(G)"
  sed -i '0,/ amdgpu\.dvbridge_dce=n/s// amdgpu.dvbridge_dce=0/' "$(S)"
  check "13 off in the others and no choice in one entry" "mixed" "$(idisks option $dce)"
  sed -i 's/ amdgpu\.dvbridge_dce=./ amdgpu.dvbridge_dce=2/' "$(S)" "$(G)"
  check "13 a value that is none of its own" "other" "$(idisks option $dce)"
  # (menus without the word)
  case_new t13b "$OTEXT" none
  if [ "$(dce_words)" = "" ]; then
    check "13 1.0 RC4: no word is no choice" "default" "$(idisks option $dce)"
    idisks option $dce off > /dev/null
    check "13 1.0 RC4: off" "off yes" "$(idisks option $dce) $(dce_words | grep -q '^[1-6] amdgpu.dvbridge_dce=n$' && echo yes)"
  else
    fail "13 the menus of 1.0 RC4 have the word: $(dce_words)"
  fi
  # (sealed; and a folder that is a link)
  case_new t13c "$TODAY" both
  echo sealed > "$TC/seal"
  check "13 sealed, off: asked for" "off requested" "$(idisks option $dce off | tr '\n' ' ' | sed 's/ $//')"
  check "13 sealed, off: the request" "option $dce off" "$(cat "$TC/requests/menu" 2> /dev/null)"
  check "13 sealed, what it says while it waits" "off requested" "$(idisks option $dce | tr '\n' ' ' | sed 's/ $//')"
  echo unsealed > "$TC/seal"
  idisks option $dce on > /dev/null; : > "$TC/mount.log"
  echo sealed > "$TC/seal"
  rm -rf -- "$TC/requests"
  check "13 sealed, default: asked for" "default requested" "$(idisks option $dce default | tr '\n' ' ' | sed 's/ $//')"
  check "13 sealed, default: the request" "option $dce default" "$(cat "$TC/requests/menu" 2> /dev/null)"
  yes_if "13 sealed: the boot partition not remounted" '[ ! -s "$TC/mount.log" ]'
  idisks option i915.hdmi_hdr_gmp default > /dev/null; rc=$?
  check "13 sealed, the others have no default to go back to: exit status" "1" "$rc"
  case_new t13d "$TODAY" both
  mkdir "$TC/elsewhere"; ln -s "$TC/elsewhere" "$TC/chosen"
  check "13 the folder of what is kept is a link: off all the same" "off" "$(idisks option $dce off)"
  check "13 ... and nothing written through it" "0" "$(ls -A "$TC/elsewhere" | wc -l)"
}

# (what label says of the menus of 1.0 RC4: grub.cfg has none of the lines; syslinux.cfg may)
if grep -q -x -F -e "  MENU LABEL Run (internal disks read-only)" -e "$RO_SAY" "$OTEXT/syslinux.cfg" 2> /dev/null; then
  NINE_B="writable changed"
else
  NINE_B=none
fi
SCRIPT=$W/internal-disks
KLINE=$W/kernel-line.sh
X=$W
run_cases
echo "menu-label: $PASS checks passed, $FAILS failed"
RESULT_FAILS=$FAILS RESULT_PASS=$PASS

# Each mutation takes one rule out; the cases above must fail on it
MUTATIONS='
M1~s/^  if \[ "\$1" = on \] && \[ "\$("\$PARTITIONS" writable/  if [ "$("$PARTITIONS" writable/~what the entry says leaves the setting out
M2~s/2>\/dev\/null)" = yes \]; then$/2>\/dev\/null)" != never ]; then/~what the entry says leaves the list out
M3~s/^\$LABEL_SAY_RO\$t\$said$/(none)/~the line of the text menu is not changed
M4~s/^  \[ -d "\$THEME" \] || return 0$/  return 0/~the pictures of the theme are not looked at
M5~s/^  if \[ \$# -eq 1 \] && \[ "\$1" = label \]; then$/  if false; then/~sealed, label writes
M6~s/^      \[ \$rc = 0 \] && ( label_change ) >\/dev\/null 2>&1$/      :/~on and off leave what the entry says
M7~s/^    \[ "\$t" = none \] && continue$/    :/~a menu without those lines is written
M8~s/^  read -r s 2>\/dev\/null <"\$SEAL"$/  read -r s <"$SEAL" 2>\/dev\/null/~a missing seal file is said on the standard error
M9~s/^      option_possible "\$2" "\$3" || exit 20$/      :/~sealed, an option that the menus cannot be given is asked for
M10~s/^  t=\$(option_twice "\$1" "\$2" "\$(file_of "\$1")")$/  t=""/~the line and the word to take out are not said
M11~s/^    dma) echo shows ;;$/    dma) echo use ;;/~the memory protection is changed on every entry
M12~s/^    dma) echo "iommu.passthrough 0 -" ;;$/    dma) echo "iommu.passthrough 0 1" ;;/~off leaves a word
M13~s/^    dma) echo "intel_iommu on,igfx_off -" ;;$/    dma) ;;/~Intel is left without it
M15~s/^    amdgpu.dvbridge_dce) echo 0 ;;$/    amdgpu.dvbridge_dce) ;;/~no choice is off, as with the others
M16~s/^    amdgpu.dvbridge_dce) echo "\$1 1 n" ;;$/    amdgpu.dvbridge_dce) echo "$1 1 0" ;;/~off by hand is what the menus always said
M17~s/^    else if (words == 0 \&\& set == "0" \&\& vdef != "").*$//~off is not written where the menus had no word
M18~s/^  { echo off > .*$/  :/~a choice of off is not kept in the storage
M19~s/^    \[ -L "\$CHOSEN" \] || rm -f "\$CHOSEN\/\$1".*$/    :/~a choice of off outlives on and default
M20~s/^  \[ -n "\$(option_default "\$1")" \] || return 0$/  [ "$1" != default ] || return 0/~a choice of off is kept for every option
M21~s/^  mkdir -p "\$CHOSEN" 2>\/dev\/null \&\& \[ ! -L "\$CHOSEN" \] || return 0$/  mkdir -p "$CHOSEN"/~what is kept is written through a link
M22~s/^      default) \[ -n "\$(option_default "\$2")" \] \&\& line=.*$//~sealed, no choice cannot be asked for
M23~s/^  else if (unset == lines) print "default"$//~the menus do not say that nobody chose
M24~s/^  else if (on == 0 \&\& !unset) print "off"$/  else if (on == 0) print "off"/~off in some entries is off
M14~s/^\$l Live\$t.*$/(none)/~an entry keeps the name of before 3.0
'
KMUTATIONS='
K1~s/^if \[ \$st -eq 0 \] && echo "\$out" | grep -qx requested; then$/if false; then/~kernel-line.sh says that a change asked for is made
K2~s/^    \*" times ("\*"), and a change writes it once; take "\*) again=.*$/    *) again="the next start tries again" ;;/~kernel-line.sh says that the next start may do what no start can
K3~s/^case "\$(echo "\$now" | head -n 1)" in$/case "$now" in/~kernel-line.sh asks again what is asked for already
'
# mutate <M or K> <its line>: the cases with that rule out, in a folder of its own; what came of it in $W/said.<id>
mutate() {
  local id expr what
  IFS='~' read -r id expr what << EOF
$2
EOF
  X=$W/x-$id
  mkdir -p "$X"
  if [ "$1" = M ]; then
    SCRIPT=$W/internal-disks.$id; make_script "$SCRIPT" "$expr"
    cmp -s "$W/internal-disks" "$SCRIPT" && what="it changes nothing in the script ($what)" X=""
  else
    KLINE=$W/kernel-line.sh.$id; make_kline "$KLINE" "$expr"
    cmp -s "$W/kernel-line.sh" "$KLINE" && what="it changes nothing in kernel-line.sh ($what)" X=""
  fi
  if [ -z "$X" ]; then echo "MUTATION $id not caught: $what" > "$W/said.$id"; return; fi
  PASS=0 FAILS=0 QUIET=1
  run_cases > /dev/null 2>&1
  if [ "$FAILS" -gt 0 ]; then echo "mutation $id caught: $FAILS checks fail ($what)"
  else echo "MUTATION $id not caught: every check passes ($what)"; fi > "$W/said.$id"
}
while IFS= read -r l; do
  [ -n "$l" ] || continue
  while [ "$(jobs -r | wc -l)" -ge "${REGRESS_JOBS:-4}" ]; do sleep 0.2; done
  case "$l" in M*) mutate M "$l" & ;; *) mutate K "$l" & ;; esac
done << EOF
$MUTATIONS
$KMUTATIONS
EOF
wait
for l in $(echo "$MUTATIONS$KMUTATIONS" | sed -n 's/^\([MK][0-9]*\)~.*/\1/p'); do
  cat "$W/said.$l" 2> /dev/null || echo "MUTATION $l not caught: nothing came of it"
done
[ "$RESULT_FAILS" = 0 ]
