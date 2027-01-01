#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# sb_roll_test.sh <busybox> <init> <hades-sb-sign> <EFI program> <work folder>
#
# (2.0) The kernel of before that an update leaves behind, with Secure Boot, in the init of the initramfs
# (packages/sysutils/busybox/scripts/init), run by the busybox given (the one of the initramfs, which runs the init), with
# the hades-sb-sign given (packages/sysutils/hades-secureboot/scripts) run by the Python of the host on an EFI program
# signed here with a key and a certificate made here:
#   update    hades_update_flash: with Secure Boot, the copy of KERNEL of before kept in the storage has no signature and
#             the Authenticode hash of KERNEL (hades_roll_strip); a strip that leaves the signature, or none at all, and
#             the update is not applied; the journal names the copy, the new files and the release of before; without
#             Secure Boot the copy is KERNEL as it is. A KERNEL that does not read back after it was renamed: the kernel
#             of before goes back signed again only with a yes at the computer (hades_confirm older, with the release),
#             into the memory; without the yes the new kernel, signed for the computer, is written again and stays; without
#             Secure Boot it goes back as before, with no question. A system in use that cannot be let go: nothing is
#             written, and it starts again as it was.
#   recover   hades_update_recover, a start that finds the journal: cut short after the new kernel was renamed, the kernel
#             of before goes back only with the yes, signed again, and the computer restarts into it; without the yes the
#             new system stays (HADES_ROLL_KEPT); cut short while SYSTEM was written, only SYSTEM goes back, with no
#             question and no restart; the journal of an update by an init of before 2.0 (a signed copy: its signature is
#             taken away in the memory first); a copy that is not the one that the journal names, a slot without a key,
#             or a signer that signs another file: nothing signed, the new system stays; without Secure Boot, as before,
#             and the restart into the kernel that went back. Whose programs ask and sign (hades_roll_system): the new
#             system where its kernel can check it, else the one of before, from its copy in the storage, else the new one
#             after a yes given to the initramfs alone (hades_ask_here); without that yes nothing of it runs.
#   restore   hades_update_restore in an update, with a journal that names no new files: nothing kept without them.
#   clear     hades_flash_clear, before the seal: hades-flash-clear only with Secure Boot, on the one FAT mounted
#             read-only at /sysroot/flash, once for the files of the boot partition as they are (kept on it only once
#             done), again when KERNEL changed; and where hades_seal_chores calls it.
# The functions are taken from the init (each from "<name>() {", which may say its arguments after a #, to its first "}"
# alone), with their variables; their
# absolute paths are moved under a folder of the case. mount, umount, mountpoint, mv (to cut a KERNEL short after it is
# renamed), sync, hades_system and hades_in_sysroot (which run hades-sb-sign, or a stand-in of hades-flash-clear, on the
# host), hades_system_check and hades_system_umount (the kernel's dm-verity: the matter of system_start_test.py),
# hades_ask_here, hades_confirm, hades_flash_rw, do_reboot and the lines of the screen and the kernel log are stand-ins. Then each
# mutation of the init (below) must fail a check: "mutation Mn caught", or "MUTATION Mn ... not caught". The last line:
# "sb-roll: N checks passed, M failed".
set -u
export LC_ALL=C
BB=${1:-} INIT=${2:-} SIGNER=${3:-} PE=${4:-} W=${5:-}
[ $# = 5 ] && [ -x "$BB" ] && [ -f "$INIT" ] && [ -f "$SIGNER" ] && [ -f "$PE" ] ||
  { echo "usage: $0 <busybox> <init> <hades-sb-sign> <EFI program> <work folder>"; exit 2; }
case "$W" in /*/*) ;; *) echo "FAIL 0 the work folder must be an absolute path: $W"; exit 1 ;; esac
for t in /usr/bin/python3 /usr/bin/openssl /usr/bin/env; do
  [ -x $t ] || { echo "FAIL 0 no $t on this computer"; exit 1; }
done
PASS=0 FAILS=0 QUIET=0
ok() { PASS=$((PASS + 1)); [ $QUIET = 1 ] || echo "ok   $1"; }
fail() { FAILS=$((FAILS + 1)); [ $QUIET = 1 ] || echo "FAIL $1"; }
check() { if [ "$2" = "$3" ]; then ok "$1: $3"; else fail "$1: \"$3\" (must be \"$2\")"; fi; }
yes_() { if eval "$2"; then ok "$1"; else fail "$1"; fi; }

rm -rf -- "$W"
mkdir -p "$W/bin" "$W/keys" || exit 1
for a in $("$BB" --list); do ln -s "$BB" "$W/bin/$a"; done
R=$W/root
FN=$W/functions.sh
FNS="hades_md5_of hades_flash_write hades_flash_replace hades_sb_kernel hades_roll_journal hades_update_done hades_roll_strip hades_roll_system hades_roll_sign
hades_roll_forward hades_update_restore hades_update_flash hades_update_recover hades_flash_clear"

sbs() { /usr/bin/python3 -I "$SIGNER" "$@"; }
# the key and certificate of the test, the key slot as the storage keeps it, the EFI programs and the systems
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$W/keys/key.pem" -out "$W/keys/cert.pem" -subj /CN=sb-roll-test \
  -days 3650 > /dev/null 2>&1 &&
  openssl x509 -in "$W/keys/cert.pem" -outform DER -out "$W/keys/cert.der" &&
  { printf 'hades-secureboot-slot 1\n'; cat "$W/keys/key.pem"; } > "$W/keys/slot" || { echo "FAIL 0 the test key"; exit 1; }
cp "$PE" "$W/old.efi"
{ cat "$PE"; head -c 4096 /dev/urandom; } > "$W/new.efi"
{ cat "$PE"; head -c 8192 /dev/urandom; } > "$W/other.efi"
for f in old new; do
  sbs sign --key "$W/keys/slot" --cert "$W/keys/cert.der" --in "$W/$f.efi" --out "$W/$f.signed" > /dev/null ||
    { echo "FAIL 0 the signer of the test ($SIGNER) does not sign $W/$f.efi"; exit 1; }
  head -c 1048576 /dev/urandom > "$W/sys-$f"
done
H_OLD=$(sbs hash --in "$W/old.efi")
H_NEW=$(sbs hash --in "$W/new.efi")
cat > "$W/fake-clear" << EOF
import sys
open('$R/clear-calls', 'a').write(' '.join(sys.argv[1:]) + '\n')
rc = int(open('$R/clear-rc').read())
print('free clusters of the boot partition cleared: FAT16, 2 free of 9' if rc == 0 else
      'free clusters of the boot partition not cleared: the volume is marked dirty (FAT[1])')
sys.exit(rc)
EOF

# the functions of the init $1 into $FN, their absolute paths under $R; 1 when one is missing or a path is left
extract() {
  local fn
  {
    grep -E '^(HADES_FLASH_JOURNAL|HADES_FLASH_OLD|HADES_ROLL_DIR|HADES_ROLL_RECOVER|HADES_ROLL_YES|HADES_ROLL_KERNEL|HADES_FLASH_CLEAR_MARK)=' "$1"
    for fn in $FNS; do
      awk -v f="$fn" '$0 == f "() {" || index($0, f "() { # ") == 1 {on = 1} on {print} on && /^}$/ {exit}' "$1"
    done
  } | sed -e 's|\$2 == "/sysroot/flash"|$2 == "@SYSFLASH@"|g' -e 's|/proc/mounts|$R/proc/mounts|g' \
          -e 's|/dev/kmsg|$R/kmsg|g' -e 's|\([ ="]\)/sysroot|\1$R/sysroot|g' -e 's|\([ ="]\)/flash|\1$R/flash|g' \
          -e 's|\([ ="]\)/storage|\1$R/storage|g' -e 's|\([ ="]\)/tmp/|\1$R/tmp/|g' -e 's|@SYSFLASH@|/sysroot/flash|g' > "$FN"
  for fn in $FNS; do
    grep -q -e "^$fn() {\$" -e "^$fn() { # " "$FN" || return 1
  done
  ! grep -v '^ *#' "$FN" | grep -v '\$2 == "/sysroot/flash"' | sed 's|\$R/[^ "]*||g' |
    grep -E '(^|[^A-Za-z_0-9])/(proc|sys|sysroot|flash|storage|tmp|dev/kmsg)([/ "]|$)' | grep -q .
}

# a case: $1 sb or nosb. The system of before runs (its SYSTEM is mounted at /sysroot), and an update is in the storage,
# with the kernel that hades_sb_update signed for the computer
setup() {
  rm -rf -- "$R"
  mkdir -p "$R/flash/EFI/BOOT" "$R/storage/.update/.tmp/hades-sb" "$R/storage/.hades-secureboot" "$R/sysroot/usr/bin" \
    "$R/sysroot/usr/lib/hades-secureboot" "$R/sysroot/usr/lib/libreelec" "$R/sysroot/etc" "$R/sysroot/flash" "$R/tmp" \
    "$R/proc"
  : > "$R/sysroot/usr/bin/python3"; : > "$R/sysroot/usr/lib/hades-secureboot/hades-sb-sign"
  chmod 755 "$R/sysroot/usr/bin/python3" "$R/sysroot/usr/lib/hades-secureboot/hades-sb-sign"
  : > "$R/sysroot/usr/lib/libreelec/hades-confirm"
  printf 'NAME="LibreELEC"\nPRETTY_NAME="LibreELEC Hades 2.0"\nBUILD_ID="aaaa"\n' > "$R/sysroot/etc/os-release"
  cp "$W/sys-old" "$R/flash/SYSTEM"
  if [ "$1" = sb ]; then
    cp "$W/old.signed" "$R/flash/KERNEL"
    cp "$W/keys/cert.der" "$R/flash/HADES-SB.CER"
    : > "$R/flash/EFI/BOOT/mmx64.efi"; : > "$R/flash/EFI/BOOT/grubx64.efi"; : > "$R/sb"
    cp "$W/new.signed" "$R/storage/.update/.tmp/hades-sb/KERNEL.signed"
    echo "$R/storage/.update/.tmp/hades-sb" > "$R/sbdir"
  else
    cp "$W/old.efi" "$R/flash/KERNEL"
    : > "$R/sbdir"
  fi
  cp "$W/new.efi" "$R/storage/.update/KERNEL"; cp "$W/sys-new" "$R/storage/.update/SYSTEM"
  cp "$W/keys/slot" "$R/storage/.hades-secureboot/key"
  echo key > "$R/slot-state"; echo 1 > "$R/press"; echo 0 > "$R/clear-rc"; : > "$R/sysroot.mounted"
  : > "$R/calls"; : > "$R/kmsg"; : > "$R/result"; : > "$R/asked"; : > "$R/signer"
}

# the state that a start finds after a cut: $1 sb or nosb, $2 the KERNEL on the boot partition (old or new), $3 its SYSTEM
# (old, new or part), $4 the journal (2, or 1 for an init of before 2.0)
cut_state() {
  local k_old k_new copy
  setup "$1"
  rm -f "$R/sysroot.mounted"
  mkdir -p "$R/storage/.update/.tmp/old"
  if [ "$1" = sb ]; then
    if [ "$4" = 1 ]; then cp "$W/old.signed" "$R/storage/.update/.tmp/old/KERNEL"
    else sbs strip --in "$W/old.signed" --out "$R/storage/.update/.tmp/old/KERNEL" > /dev/null; fi
    k_old=$W/old.signed k_new=$W/new.signed
  else
    cp "$W/old.efi" "$R/storage/.update/.tmp/old/KERNEL"
    k_old=$W/old.efi k_new=$W/new.efi
  fi
  cp "$W/sys-old" "$R/storage/.update/.tmp/old/SYSTEM"
  copy=$(md5sum < "$R/storage/.update/.tmp/old/KERNEL" | cut -c1-32)
  case "$2" in old) cp "$k_old" "$R/flash/KERNEL" ;; new) cp "$k_new" "$R/flash/KERNEL" ;; esac
  case "$3" in old) cp "$W/sys-old" "$R/flash/SYSTEM" ;; new) cp "$W/sys-new" "$R/flash/SYSTEM" ;;
    part) head -c 300000 "$W/sys-new" > "$R/flash/SYSTEM" ;; esac
  {
    echo "hades-update-journal $4"
    echo "KERNEL $(md5sum < "$k_old" | cut -c1-32)"
    echo "SYSTEM $(md5sum < "$W/sys-old" | cut -c1-32)"
    if [ "$4" = 2 ]; then
      echo "KERNEL-COPY $copy"
      echo "NEW-KERNEL $(md5sum < "$k_new" | cut -c1-32)"
      echo "NEW-SYSTEM $(md5sum < "$W/sys-new" | cut -c1-32)"
      echo "RELEASE LibreELEC Hades 2.0"
    fi
  } > "$R/flash/.hades-update-journal"
  : > "$R/sbdir"
}

# the call $1, run by the busybox sh with nothing but the busybox on PATH; what it printed in $R/out
harness() {
  cat > "$W/run.sh" << EOF
R=$R
BB=$BB
W=$W
SIGNER=$SIGNER
UPDATE_ROOT=\$R/storage/.update
UPDATE_DIR=\$UPDATE_ROOT
UPDATE_KERNEL=KERNEL
UPDATE_SYSTEM=SYSTEM
IMAGE_KERNEL=KERNEL
IMAGE_SYSTEM=SYSTEM
HADES_SB_SLOT=\$R/storage/.hades-secureboot/key
HADES_SB_DIR=\$(cat \$R/sbdir)
disk=LABEL=STORAGE
NEW_KERNEL=4096 FLASH_FREE=104857600 OLD_SYSTEM=0 NEW_SYSTEM=0
HADES_ROLL_KEPT=""
StartProgress() { :; }
StopProgress() { :; }
sync() { :; }
hades_drop_cache() { :; }
hades_update_say() { echo "say: \$1" >> \$R/kmsg; }
hades_update_tell() { echo "tell: \$1" >> \$R/kmsg; }
hades_update_fail() { echo "fail \$1: \$3" >> \$R/result; }
hades_update_result() { echo "result \$1: \$3" >> \$R/result; }
hades_sb_say() { echo "sb: \$1" >> \$R/kmsg; }
hades_sb_installed() { [ -f \$R/sb ]; }
hades_sb_slot_state() { cat \$R/slot-state; }
HADES_SB_KEY_WHY=""
hades_sb_key() { HADES_SB_KEY=\$HADES_SB_SLOT; [ "\$(hades_sb_slot_state)" = key ]; }
hades_tpm_end() { echo "tpm-end \$*" >> \$R/calls; }
hades_confirm() { echo "\$1|\$2" >> \$R/asked; return \$(cat \$R/press); }
hades_ask_here() { echo "here|\$2" >> \$R/asked; return \$(cat \$R/press-here 2>/dev/null || echo 1); }
hades_unsealed_always() { [ -f \$R/unsealed ]; }
HADES_DRIVE_SB=no
[ -f \$R/sb ] && HADES_DRIVE_SB=yes
HADES_SYSTEM_WHY="it is not of the same build as the kernel"
hades_system_check() {
  echo "check \$1" >> \$R/calls
  grep -qxF "\$1" \$R/unchecked 2>/dev/null && return 12
  : > \$R/sysroot.mounted
}
hades_system_umount() { [ -f \$R/held ] && return 1; umount \$R/sysroot; }
do_reboot() { echo reboot >> \$R/calls; }
hades_flash_rw() { echo "flash-rw" >> \$R/calls; sh -c "\$1"; }
mount() {
  echo "mount \$*" >> \$R/calls
  [ "\$*" = "-o ro,loop \$R/flash/SYSTEM \$R/sysroot" ] && : > \$R/sysroot.mounted
  return 0
}
umount() { echo "umount \$*" >> \$R/calls; [ "\$1" = "\$R/sysroot" ] && rm -f \$R/sysroot.mounted; return 0; }
mountpoint() { [ "\$2" = "\$R/sysroot" ] && [ -f \$R/sysroot.mounted ]; }
mv() {
  local a to=""
  for a in "\$@"; do to=\$a; done
  if [ -f \$R/cut-mv ] && [ "\$to" = "\$R/flash/KERNEL" ]; then
    rm -f \$R/cut-mv
    \$BB mv "\$@" || return 1
    printf 'X' | \$BB dd of="\$to" bs=1 seek=200 conv=notrunc 2>/dev/null
    return 0
  fi
  \$BB mv "\$@"
}
argof() { local k=\$1; shift; while [ \$# -gt 1 ]; do [ "\$1" = "\$k" ] && { echo "\$2"; return; }; shift; done; }
hades_system() {
  local n=\$# a prev="" sub=""
  for a in "\$@"; do
    case "\$a" in
      /usr/lib/hades-secureboot/hades-sb-sign) a=\$SIGNER ;;
      /usr/lib/libreelec/hades-flash-clear) a=\$W/fake-clear ;;
      sign | strip | verify | check | hash) [ -z "\$sub" ] && sub=\$a ;;
    esac
    [ "\$prev" = --in ] && [ "\$sub" = sign ] && [ -f \$R/sign-other ] && a=\$W/other.efi
    set -- "\$@" "\$a"
    prev=\$a
  done
  shift \$n
  [ -n "\$sub" ] && echo "\$sub \$(argof --in "\$@") \$(argof --out "\$@")" >> \$R/signer
  if [ "\$sub" = strip ] && [ -f \$R/strip-keeps ]; then
    cp "\$(argof --in "\$@")" "\$(argof --out "\$@")"
    return
  fi
  /usr/bin/env -i PATH=/usr/bin:/bin "\$@"
}
hades_in_sysroot() { local out=\$1; shift; echo "in-sysroot \$*" >> \$R/calls; hades_system "\$@" >> "\$out" 2>&1; }
. $FN
$1
echo "returned \$? kept=\$HADES_ROLL_KEPT kernel=\$HADES_ROLL_KERNEL"
EOF
  ( cd "$W" && PATH=$W/bin "$W/bin/sh" "$W/run.sh" ) > "$R/out" 2>&1
}

md5() { md5sum < "$1" 2> /dev/null | cut -c1-32; }
sigs() { sbs check --in "$1" 2> /dev/null | sed -n 's/^.*, \([0-9]*\) signature(s)$/\1/p'; }
hash_() { sbs hash --in "$1" 2> /dev/null; }
verified() { sbs verify --cert "$W/keys/cert.der" --in "$1" > /dev/null 2>&1 && echo yes || echo no; }
ret() { sed -n 's/^returned \([0-9]*\) .*/\1/p' "$R/out"; }
outv() { sed -n "s/^returned .* $1=\([a-z]*\).*/\1/p" "$R/out"; }
signed_in_storage() { # the files of the storage that hold a signature (the folder of hades_sb_update aside)
  local f n=0
  for f in $(find "$R/storage" -type f ! -path "*/.tmp/hades-sb/*" ! -path "*/.hades-secureboot/*"); do
    [ "$(sigs "$f")" = 0 ] || [ -z "$(sigs "$f")" ] || n=$((n + 1))
  done
  echo $n
}

checks() { # the checks, on the init $1
  local J
  ok_syntax=$("$BB" sh -n "$1" > /dev/null 2>&1 && echo yes || echo no)
  check "the whole init parses with the shell of the initramfs" yes "$ok_syntax"
  extract "$1" || { fail "the functions of the init or their paths ($FN)"; return; }

  # --- update
  # (the journal as the boot partition holds it while the files are written: kept by a stand-in of dd)
  J=$R/journal-seen
  setup sb
  harness 'dd() { [ -f $R/flash/.hades-update-journal ] && $BB cat $R/flash/.hades-update-journal > $R/journal-seen; $BB dd "$@"; }
hades_update_flash'
  check "update 1 with Secure Boot: written" "0" "$(ret)"
  check "update 1: the copy of KERNEL in the storage has no signature" 0 "$(sigs "$R/storage/.update/.tmp/old/KERNEL")"
  check "update 1: the copy has the Authenticode hash of KERNEL of before" "$H_OLD" "$(hash_ "$R/storage/.update/.tmp/old/KERNEL")"
  check "update 1: no other file of the storage holds a signature" 0 "$(signed_in_storage)"
  check "update 1: the journal names the copy, the new files and the release" \
    "hades-update-journal 2|KERNEL $(md5 "$W/old.signed")|SYSTEM $(md5 "$W/sys-old")|KERNEL-COPY $(md5 "$R/storage/.update/.tmp/old/KERNEL")|NEW-KERNEL $(md5 "$W/new.signed")|NEW-SYSTEM $(md5 "$W/sys-new")|RELEASE LibreELEC Hades 2.0" \
    "$(tr '\n' '|' < "$J" | sed 's/|$//')"
  check "update 1: KERNEL and SYSTEM are the new ones, the journal is gone" "$(md5 "$W/new.signed") $(md5 "$W/sys-new") none" \
    "$(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $([ -e "$R/flash/.hades-update-journal" ] && echo there || echo none)"
  check "update 1: nothing asked at the computer" "" "$(cat "$R/asked")"

  setup nosb
  harness 'dd() { [ -f $R/flash/.hades-update-journal ] && $BB cat $R/flash/.hades-update-journal > $R/journal-seen; $BB dd "$@"; }
hades_update_flash'
  check "update 2 without Secure Boot: written, the copy is KERNEL as it was, nothing of hades-sb-sign run" \
    "0 $(md5 "$W/old.efi") 0" "$(ret) $(md5 "$R/storage/.update/.tmp/old/KERNEL") $(grep -c . "$R/signer")"
  check "update 2: the journal" \
    "hades-update-journal 2|KERNEL $(md5 "$W/old.efi")|SYSTEM $(md5 "$W/sys-old")|KERNEL-COPY $(md5 "$W/old.efi")|NEW-KERNEL $(md5 "$W/new.efi")|NEW-SYSTEM $(md5 "$W/sys-new")|RELEASE LibreELEC Hades 2.0" \
    "$(tr '\n' '|' < "$J" | sed 's/|$//')"
  check "update 2: KERNEL and SYSTEM are the new ones" "$(md5 "$W/new.efi") $(md5 "$W/sys-new")" \
    "$(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM")"

  setup sb; : > "$R/strip-keeps"
  harness hades_update_flash
  check "update 3 a strip that leaves the signature: not applied, nothing changed, no copy left" \
    "1 $(md5 "$W/old.signed") $(md5 "$W/sys-old") none none" \
    "$(ret) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $([ -e "$R/flash/.hades-update-journal" ] && echo there || echo none) $([ -e "$R/storage/.update/.tmp/old" ] && echo there || echo none)"
  check "update 3: said" yes "$(grep -q '^sb: the copy of the kernel of before could not be made without its signature' "$R/kmsg" && echo yes || echo no)"

  setup sb; : > "$R/cut-mv"; echo 0 > "$R/press"
  harness hades_update_flash
  check "update 4 KERNEL wrong after its rename, a yes: the system of before back (returned 2)" 2 "$(ret)"
  check "update 4: asked, with the release of before" "older|LibreELEC Hades 2.0" "$(cat "$R/asked")"
  check "update 4: KERNEL is the kernel of before, signed for the computer again, SYSTEM of before" \
    "$H_OLD yes $(md5 "$W/sys-old")" "$(hash_ "$R/flash/KERNEL") $(verified "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM")"
  check "update 4: signed in the memory, and nothing of it left there or in the storage" \
    "$R/tmp/hades-roll/KERNEL none 0" \
    "$(awk '$1 == "sign" { print $3 }' "$R/signer") $([ -e "$R/tmp/hades-roll" ] && echo there || echo none) $(signed_in_storage)"

  setup sb; : > "$R/cut-mv"; echo 1 > "$R/press"
  harness hades_update_flash
  check "update 5 KERNEL wrong after its rename, no yes: the new system stays (returned 0)" 0 "$(ret)"
  check "update 5: KERNEL is the new one signed for the computer, written again; SYSTEM the new one; no journal" \
    "$(md5 "$W/new.signed") $(md5 "$W/sys-new") none" \
    "$(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $([ -e "$R/flash/.hades-update-journal" ] && echo there || echo none)"
  check "update 5: asked once, nothing signed" "older|LibreELEC Hades 2.0|" "$(tr '\n' '|' < "$R/asked")$(awk '$1 == "sign"' "$R/signer")"

  setup nosb; : > "$R/cut-mv"; echo 0 > "$R/press"
  harness hades_update_flash
  check "update 6 without Secure Boot, KERNEL wrong after its rename: back as before, with no question" \
    "2 $(md5 "$W/old.efi") $(md5 "$W/sys-old") " \
    "$(ret) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $(cat "$R/asked")"

  setup sb; : > "$R/held"
  harness hades_update_flash
  check "update 7 the system in use cannot be let go: nothing written, no journal, and it starts again (returned 2)" \
    "2 $(md5 "$W/old.signed") $(md5 "$W/sys-old") none 1" \
    "$(ret) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $([ -e "$R/flash/.hades-update-journal" ] && echo there || echo none) $(grep -c 'could not be let go' "$R/result")"

  # --- recover
  cut_state sb new new 2; echo 1 > "$R/press"
  harness hades_update_recover
  check "recover 1 cut after the rename, no yes: the new system stays (HADES_ROLL_KEPT), no restart" \
    "0 yes $(md5 "$W/new.signed") $(md5 "$W/sys-new") none 0" \
    "$(ret) $(outv kept) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $([ -e "$R/flash/.hades-update-journal" ] && echo there || echo none) $(grep -c '^reboot' "$R/calls")"
  check "recover 1: asked, with the release of before; nothing signed" "older|LibreELEC Hades 2.0|" \
    "$(tr '\n' '|' < "$R/asked")$(awk '$1 == "sign"' "$R/signer")"
  check "recover 1: the result for the settings" yes \
    "$(grep -q '^result cut-short: .*not allowed at the computer: the new system stays$' "$R/result" && echo yes || echo no)"
  check "recover 1: the copy of the kernel of before in the storage has no signature: it does not start with Secure Boot" \
    "0 no" "$(sigs "$R/storage/.update/.tmp/old/KERNEL") $(verified "$R/storage/.update/.tmp/old/KERNEL")"

  cut_state sb new new 2; echo 0 > "$R/press"
  harness hades_update_recover
  check "recover 2 cut after the rename, a yes: the kernel of before, signed again, and SYSTEM of before; a restart" \
    "0 $H_OLD yes $(md5 "$W/sys-old") none 1" \
    "$(ret) $(hash_ "$R/flash/KERNEL") $(verified "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $([ -e "$R/flash/.hades-update-journal" ] && echo there || echo none) $(grep -c '^reboot' "$R/calls")"
  check "recover 2: signed in the memory and removed; the system on the boot partition mounted for it and unmounted" \
    "$R/tmp/hades-roll/KERNEL none none" \
    "$(awk '$1 == "sign" { print $3 }' "$R/signer") $([ -e "$R/tmp/hades-roll" ] && echo there || echo none) $([ -e "$R/sysroot.mounted" ] && echo mounted || echo none)"
  check "recover 2: the result for the settings" yes \
    "$(grep -q '^result cut-short: .*the system of before is back in place$' "$R/result" && echo yes || echo no)"

  cut_state sb old part 2; echo 0 > "$R/press"
  harness hades_update_recover
  check "recover 3 cut while SYSTEM was written: SYSTEM of before, KERNEL left, no question, no restart" \
    "0 $(md5 "$W/old.signed") $(md5 "$W/sys-old") 0 " \
    "$(ret) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $(grep -c '^reboot' "$R/calls") $(cat "$R/asked")"

  cut_state sb new new 1; echo 0 > "$R/press"
  harness hades_update_recover
  check "recover 4 the journal of an init of before 2.0, a yes: its signed copy stripped in the memory, signed again" \
    "0 $H_OLD yes $(md5 "$W/sys-old") 1" \
    "$(ret) $(hash_ "$R/flash/KERNEL") $(verified "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $(grep -c '^reboot' "$R/calls")"
  check "recover 4: what was stripped and signed is in the memory" "$R/tmp/hades-roll/KERNEL.in $R/tmp/hades-roll/KERNEL" \
    "$(awk '$1 == "strip" { print $3 }' "$R/signer") $(awk '$1 == "sign" { print $3 }' "$R/signer")"
  check "recover 4: asked, the release of before not named by that journal" "older|LibreELEC Hades" "$(cat "$R/asked")"

  cut_state sb new new 1; echo 1 > "$R/press"
  harness hades_update_recover
  check "recover 5 the journal of an init of before 2.0, no yes: the new system stays" \
    "0 yes $(md5 "$W/new.signed") $(md5 "$W/sys-new") none 0" \
    "$(ret) $(outv kept) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $([ -e "$R/flash/.hades-update-journal" ] && echo there || echo none) $(grep -c '^reboot' "$R/calls")"

  cut_state sb new new 2; echo 0 > "$R/press"; printf 'X' | dd of="$R/storage/.update/.tmp/old/KERNEL" bs=1 seek=300 conv=notrunc 2> /dev/null
  harness hades_update_recover
  check "recover 6 a copy that is not the one of the journal: not asked, nothing signed, the new system stays" \
    "0 yes $(md5 "$W/new.signed") " "$(ret) $(outv kept) $(md5 "$R/flash/KERNEL") $(cat "$R/asked")$(awk '$1 == "sign"' "$R/signer")"

  cut_state sb new new 2; echo 0 > "$R/press"; echo empty > "$R/slot-state"
  harness hades_update_recover
  check "recover 7 no key in the slot: not asked, the new system stays" "0 yes $(md5 "$W/new.signed") " \
    "$(ret) $(outv kept) $(md5 "$R/flash/KERNEL") $(cat "$R/asked")"

  cut_state sb new new 2; echo 0 > "$R/press"; : > "$R/sign-other"
  harness hades_update_recover
  check "recover 8 a signer that signs another file: not written, the new system stays" "0 yes $(md5 "$W/new.signed")" \
    "$(ret) $(outv kept) $(md5 "$R/flash/KERNEL")"

  cut_state sb new part 2; echo 1 > "$R/press"
  harness hades_update_recover
  check "recover 9 KERNEL new and SYSTEM not whole, no yes: the boot partition's SYSTEM is not the update's, nothing asked; SYSTEM written again from the update" \
    "0 yes $(md5 "$W/new.signed") $(md5 "$W/sys-new") " \
    "$(ret) $(outv kept) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $(cat "$R/asked")"

  cut_state nosb new new 2; echo 1 > "$R/press"
  harness hades_update_recover
  check "recover 10 without Secure Boot: back as before with no question, and a restart into its kernel" \
    "0 $(md5 "$W/old.efi") $(md5 "$W/sys-old") 1 " \
    "$(ret) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $(grep -c '^reboot' "$R/calls") $(cat "$R/asked")"

  cut_state sb new new 2; echo 0 > "$R/press"; echo "$R/flash/SYSTEM" > "$R/unchecked"
  harness hades_update_recover
  check "recover 11 a new system that its kernel cannot check: the one of before asks and signs, and goes back" \
    "$H_OLD yes $(md5 "$W/sys-old") older|LibreELEC Hades 2.0 1" \
    "$(hash_ "$R/flash/KERNEL") $(verified "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $(cat "$R/asked") $(grep -c '^reboot' "$R/calls")"

  cut_state sb new new 2; echo 0 > "$R/press"
  printf '%s\n' "$R/flash/SYSTEM" "$R/storage/.update/.tmp/old/SYSTEM" > "$R/unchecked"
  harness hades_update_recover
  check "recover 12 neither can be checked, nobody answers the initramfs: nothing of them runs, the new system stays" \
    "0 yes $(md5 "$W/new.signed") $(md5 "$W/sys-new") here|once 0 none" \
    "$(ret) $(outv kept) $(md5 "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $(cat "$R/asked") $(grep -c 'ro,loop' "$R/calls") $([ -e "$R/sysroot.mounted" ] && echo mounted || echo none)"

  cut_state sb new new 2; echo 0 > "$R/press"; echo 0 > "$R/press-here"
  printf '%s\n' "$R/flash/SYSTEM" "$R/storage/.update/.tmp/old/SYSTEM" > "$R/unchecked"
  harness hades_update_recover
  check "recover 13 the same with a yes, then the question of before: it goes back" "$H_OLD yes here|once;older|LibreELEC Hades 2.0; none" \
    "$(hash_ "$R/flash/KERNEL") $(verified "$R/flash/KERNEL") $(tr '\n' ';' < "$R/asked") $([ -e "$R/sysroot.mounted" ] && echo mounted || echo none)"

  cut_state sb new new 2; echo 0 > "$R/press"; : > "$R/unsealed"
  printf '%s\n' "$R/flash/SYSTEM" "$R/storage/.update/.tmp/old/SYSTEM" > "$R/unchecked"
  harness hades_update_recover
  check "recover 14 the same with the starts without the seal chosen: the question of before alone" "$H_OLD yes older|LibreELEC Hades 2.0;" \
    "$(hash_ "$R/flash/KERNEL") $(verified "$R/flash/KERNEL") $(tr '\n' ';' < "$R/asked")"

  cut_state sb new part 2; echo 0 > "$R/press"; rm "$R/storage/.update/SYSTEM"
  harness hades_update_recover
  check "recover 15 SYSTEM not whole, and the update no longer there to write it again: the one of before asks and signs, and goes back" \
    "$H_OLD yes $(md5 "$W/sys-old") older|LibreELEC Hades 2.0" \
    "$(hash_ "$R/flash/KERNEL") $(verified "$R/flash/KERNEL") $(md5 "$R/flash/SYSTEM") $(cat "$R/asked")"

  # --- restore in an update, with a journal that names no new files
  cut_state sb new new 1; echo 1 > "$R/press"; : > "$R/sysroot.mounted"
  harness hades_update_restore
  check "restore 1 in an update, no yes, a journal without the new files: nothing kept (1), the journal stays" \
    "1 there" "$(ret) $([ -e "$R/flash/.hades-update-journal" ] && echo there || echo none)"

  # --- clear
  clear_setup() {
    setup sb
    mkdir -p "$R/sysroot/flash/EFI/BOOT"
    for f in KERNEL SYSTEM HADES-SB.CER EFI/BOOT/bootx64.efi EFI/BOOT/grubx64.efi EFI/BOOT/mmx64.efi; do
      echo "$f" > "$R/sysroot/flash/$f"
    done
    : > "$R/sysroot/usr/lib/libreelec/hades-flash-clear"
    printf 'rootfs / rootfs rw 0 0\n/dev/sda1 /sysroot/flash vfat ro,noatime,fmask=0022 0 0\n' > "$R/proc/mounts"
    : > "$R/clear-calls"
  }
  clear_setup
  harness hades_flash_clear
  check "clear 1 Secure Boot, one FAT read-only: run on its device, said, kept" \
    "/dev/sda1|hades-flash-clear: free clusters of the boot partition cleared: FAT16, 2 free of 9|yes" \
    "$(cat "$R/clear-calls")|$(cat "$R/kmsg")|$(grep -q '^1 [0-9a-f]\{32\}$' "$R/sysroot/flash/hades-flash-clear" && echo yes)"
  harness hades_flash_clear
  check "clear 2 the same files: not run again" 1 "$(grep -c . "$R/clear-calls")"
  echo "KERNEL of another update" > "$R/sysroot/flash/KERNEL"
  harness hades_flash_clear
  check "clear 3 another KERNEL: run again" 2 "$(grep -c . "$R/clear-calls")"
  clear_setup
  printf '/dev/sda1 /sysroot/flash vfat rw,noatime 0 0\n' > "$R/proc/mounts"
  harness hades_flash_clear
  check "clear 4 mounted writable: not run, said, not kept" "0|hades-flash-clear: not done: the boot partition is not one FAT mounted read-only|none" \
    "$(grep -c . "$R/clear-calls")|$(cat "$R/kmsg")|$([ -e "$R/sysroot/flash/hades-flash-clear" ] && echo there || echo none)"
  clear_setup
  printf '/dev/sda1 /sysroot/flash vfat ro 0 0\n/dev/sda1 /sysroot/flash vfat ro 0 0\n' > "$R/proc/mounts"
  harness hades_flash_clear
  check "clear 5 mounted twice: not run" 0 "$(grep -c . "$R/clear-calls")"
  clear_setup
  printf '/dev/sda1 /sysroot/flash ext4 ro 0 0\n' > "$R/proc/mounts"
  harness hades_flash_clear
  check "clear 6 not a FAT: not run" 0 "$(grep -c . "$R/clear-calls")"
  clear_setup; rm -f "$R/sysroot/flash/HADES-SB.CER"
  harness hades_flash_clear
  check "clear 7 without Secure Boot: nothing, not even a line" "0|" "$(grep -c . "$R/clear-calls")|$(cat "$R/kmsg")"
  clear_setup; echo 1 > "$R/clear-rc"
  harness hades_flash_clear
  check "clear 8 not done by the program: said, not kept (tried again at the next start)" \
    "hades-flash-clear: free clusters of the boot partition not cleared: the volume is marked dirty (FAT[1])|none" \
    "$(cat "$R/kmsg")|$([ -e "$R/sysroot/flash/hades-flash-clear" ] && echo there || echo none)"
  harness hades_flash_clear
  check "clear 8: tried again" 2 "$(grep -c . "$R/clear-calls")"
  check "clear 9 hades_seal_chores calls it last, before the seal" "hades_flash_clear" \
    "$(awk '$0 == "hades_seal_chores() {" {on = 1} on && /^}$/ {exit} on && /^  [a-z_]+$/ {l = $1} END {print l}' "$1")"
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
M1|s|^    copy_k=\$(hades_roll_strip "\$k" "\$HADES_FLASH_OLD/KERNEL")$|    copy_k=$old_k; cp "$k" "$HADES_FLASH_OLD/KERNEL"|
M2|s/^    if \[ -n "\$h" \] \&\& \[ "\$h" = "\$c" \]; then$/    if true; then/
M3|s/^    if \[ "\$HADES_ROLL_YES" = yes \] || hades_confirm older "\$2"; then$/    if true; then/
M4|s/^    if \[ "\$HADES_ROLL_YES" = yes \] || hades_confirm older "\$2"; then$/    if hades_confirm older ""; then/
M5|s/^        \[ -n "\$h1" \] \&\& \[ "\$h1" = "\$h2" \] \&\& rc=0$/        rc=0/
M6|s|^HADES_ROLL_DIR=/tmp/hades-roll$|HADES_ROLL_DIR=/storage/.update/.tmp/hades-roll|
M7|s/^  if \[ "\$(hades_md5_of "\$HADES_FLASH_OLD\/KERNEL")" != "\$1" \]; then$/  if false; then/
M8|/the system of before starts again, from its own kernel"$/{n;s/^    do_reboot$/    :/}
M9|s/^    \[ "\$HADES_ROLL_RECOVER" = yes \] || return 1$/    :/
M10|s/^    if \[ "\$(hades_md5_of "\$k")" != "\$1" \]; then$/    if false; then/
M11|s/^  if hades_sb_installed \&\& \[ "\$(hades_md5_of "\$k")" != "\$old_k" \]; then$/  if [ "$(hades_md5_of "$k")" != "$old_k" ]; then/
M12|s/^  if \[ "\$n" != 1 \] || \[ -z "\$dev" \]; then$/  if false; then/
M13|s/^  \[ "\$(cat \$f\/\$HADES_FLASH_CLEAR_MARK 2>\/dev\/null)" = "1 \$id" \] \&\& return 0$/  :/
M14|s/^  id=\$( { for x in \$IMAGE_KERNEL \$IMAGE_SYSTEM /  id=$( { for x in $IMAGE_SYSTEM /
M15|s/^  \[ -f \$f\/HADES-SB.CER \] \&\& \[ -f \$f\/EFI\/BOOT\/mmx64.efi \] \&\& /  [ -f $f\/EFI\/BOOT\/mmx64.efi ] \&\& /
M16|/^  # (after the two above, which may have made the boot partition writable for a moment: see hades_flash_clear)$/{n;d}
M17|s/^  if \[ \$rc = 0 \] \&\& ! hades_flash_rw /  if ! hades_flash_rw /
M18|s/^      HADES_ROLL_KEPT=yes$/      :/
M19|s/^      if ! grep -q "^\$in: Authenticode sha256 \[0-9a-f\]\*, 0 signature(s)\\\$" \$d\/check; then$/      if false; then/
M20|s/^  \[ -n "\$HADES_SB_DIR" \] \&\& write_k=\$(hades_md5_of "\$HADES_SB_DIR\/KERNEL.signed")$/  :/
M21|s/^    if ! hades_ask_here "An update was cut short\. .*$/    if ! true "An update/
M22|/^hades_roll_system() {$/,/^}$/s/^       hades_system_check "\$HADES_FLASH_OLD\/SYSTEM" \/sysroot; then$/       false; then/
M23|/^hades_roll_system() {$/,/^}$/s/^  if \[ "\$HADES_DRIVE_SB" = yes \] \&\& ! hades_unsealed_always; then$/  if [ "$HADES_DRIVE_SB" = yes ]; then/
M24|s/^  if ! hades_system_umount; then$/  if ! { hades_system_umount || true; }; then/
M25|/^hades_roll_system() {$/,/^}$/s/^  if \[ -z "\$good" \] \&\& .*$/  if false; then/
M26|s/^HADES_ROLL_YES=""$/HADES_ROLL_YES=yes/
MUT
echo "sb-roll: $TOTAL_PASS checks passed, $TOTAL_FAILS failed"
[ $TOTAL_FAILS = 0 ]
