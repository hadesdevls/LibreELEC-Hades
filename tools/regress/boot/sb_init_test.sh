#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of what the init of the initramfs (packages/sysutils/busybox/scripts/init) does with the Secure Boot key of
# the computer, with the busybox of the initramfs, in a user and mount namespace of its own (unshare), where the file
# systems in memory and the bind mounts of the init are real:
#   - hades_sb_update: the kernel and GRUB of an update are signed with the key of this computer in a file system in
#     memory of their own (tmpfs, /tmp/hades-sb), as large as what goes in it, never in the storage: right after it,
#     the storage is as it was, file for file; signed and checked there by the signer of the system that runs
#     (hades_in_sysroot, whose /tmp that file system is, with the storage of the start), whose signatures check; the
#     bind mounts are gone after; hades_sb_drop takes the file system away; one MB of memory less than it needs: the
#     update is not applied, it says so, nothing is mounted or written; a signature that cannot be made: the same, and
#     the file system gone; while Secure Boot is off, both go on with a kernel that is not signed, which is said;
#     do_cleanup takes it away before it cleans up the temporary update folder;
#   - hades_sb_renew: the request of the settings (sbkey) read once, never through a link, and only as one of its forms
#     ("renew", "retry", "tpm" or "plain" with four digits, "cancel", "keep", "forget" with four digits and a key); nothing in a start without the seal, in Live or in one
#     that restarts into another system, nothing without a request when no renewal is under way, or when one was left (phase kept) and its record is in the storage
#     (run where it is not, as after a hard reset, to make it again); run where the boot partition
#     has no state but the storage has a record of a renewal (a file, never through a link); nothing without the EFI
#     variables; the boot partition and the EFI variables writable only while hades-sb-renew runs, and made read-only
#     again; what it prints shown, logged and given to the settings; "restart" starts the computer again, with its line;
#     what the TPM gave passed on to it, with what the firmware measured in its /sys, only where the TPM keeps the key or is
#     asked to;
#     hades_seal_prepare calls it right after the requests (whether the starts go without the seal then read, and the
#     internal disks hidden after a hard reset), and its restart says that line; what was decided at the computer, signed
#     with the key of before, read before it and signed again after it where the certificate of the boot partition is
#     another one (hades_decisions_read and hades_decisions_again: system_start_test.py has what they do);
#   - the key kept by the TPM of the computer (hades_sb_key, hades_tpm_end; hades-tpm is a stand-in here: tpm_test.py has it):
#     a key on the drive never makes the init ask a TPM; one that the TPM keeps is asked for once in a start, its copy in
#     the memory is only root's, signs an update and what was allowed, is written over before it goes, and goes with the end
#     of the init, a console of root, and a system that this start did not check, before anything of it runs; a TPM that does
#     not give it stops nothing: the update waits, and why is said; an update to a release that does not know of it takes the
#     key back to its slot, after its kernel is written, and a kernel that cannot be put in place leaves the slot as it was.
# The functions are taken from the init (each from "<name>() {" to its first "}" alone) with their absolute paths moved
# under a folder of the test; chroot is a stand-in that runs the command with the paths of the root it is given (the
# Python and openssl of the host), and the signer is <hades-sb-sign>. A key, its certificate, and PE files are made here.
# Usage: sb_init_test.sh <busybox of the initramfs> <init> <hades-sb-sign> <work folder>
# Then each of its mutations (a copy of the init with one rule changed) must fail a check: "mutation In caught". The last
# line: "sb-init: N checks passed, 0 failed". Exit 0 when every check passes and every mutation is caught, 1 otherwise,
# 2 when the test could not run.
set -u
export LC_ALL=C
BBI=${1:-}; INIT=${2:-}; SIGN=${3:-}; W=${4:-}
[ -x "$BBI" ] && [ -f "$INIT" ] && [ -f "$SIGN" ] && [ -n "$W" ] ||
  { echo "usage: $0 <busybox of the initramfs> <init> <hades-sb-sign> <work folder>"; exit 2; }
if [ "${SB_INIT_NS:-}" != 1 ]; then
  SB_INIT_NS=1 exec unshare --user --map-root-user --mount --propagation private bash "$0" "$@"
fi
INIT=$(readlink -f "$INIT"); SIGN=$(readlink -f "$SIGN")
rm -rf -- "$W"
mkdir -p "$W/bb" "$W/fx" || exit 2
W=$(readlink -f "$W")
for a in $("$BBI" --list); do ln -s "$BBI" "$W/bb/$a"; done
R=$W/root
FNS="hades_sb_drop hades_sb_installed hades_sb_slot_state hades_in_sysroot hades_sb_fail hades_sb_unsigned hades_sb_update hades_request_file
  hades_sb_renew hades_sb_plain hades_sb_key hades_sb_key_drop hades_tpm_gate hades_tpm_end hades_sb_key_out hades_sb_key_go hades_sb_kernel
  hades_decision_keep hades_system_keep debug_shell"
MAGIC="hades-secureboot-slot 1"
K_SIZE=$((8 * 1048576 + 3)); G_SIZE=$((1048576 + 5))
NEED=$(( (2 * K_SIZE + 2 * G_SIZE + 4 * 1048576 + 1048575) / 1048576 ))
LIMIT=$(( NEED + 7 * K_SIZE / 1048576 + 64 ))

# ---- what the tests sign with: a key, its certificate, another key, a kernel and a GRUB as PE files
fixtures() {
  local f=$W/fx
  openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out $f/key.pem 2>/dev/null &&
    openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out $f/other.pem 2>/dev/null &&
    openssl req -x509 -new -key $f/key.pem -subj "/CN=sb-init test" -days 2 -outform DER -out $f/cert.der 2>/dev/null &&
    python3 -I - "$f" $K_SIZE $G_SIZE << 'EOF'
import hashlib, struct, sys
def pe(size, seed):
    data = bytearray(size)
    data[0:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x80)
    data[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<HH", data, 0x84, 0x8664, 1)
    struct.pack_into("<H", data, 0x94, 240)
    struct.pack_into("<H", data, 0x98, 0x20B)
    struct.pack_into("<I", data, 0x98 + 60, 0x200)
    struct.pack_into("<I", data, 0x98 + 108, 16)
    struct.pack_into("<II", data, 0x98 + 240 + 16, size - 0x200, 0x200)
    rnd = hashlib.sha256(seed).digest() * 2048
    for i in range(0x200, size, len(rnd)):
        data[i:i + len(rnd)] = rnd[:min(len(rnd), size - i)]
    return bytes(data)
open(sys.argv[1] + "/kernel.efi", "wb").write(pe(int(sys.argv[2]), b"kernel"))
open(sys.argv[1] + "/grub.efi", "wb").write(pe(int(sys.argv[3]), b"grub"))
EOF
  # the chroot of the init: the command with each absolute path under the root it is given (its env -i, its NAME=VALUE)
  cat > "$W/chroot.py" << 'EOF'
import os, subprocess, sys
# (the paths of the initramfs are under the folder of the test, R: an argument that is one of them is first taken back
# to the path that the init gives, then put under the root, as chroot does)
top, root, args = sys.argv[1], sys.argv[2], sys.argv[3:]
if args[:2] != ["/usr/bin/env", "-i"]:
    sys.exit("chroot stand-in: not env -i")
args, env = args[2:], {"PATH": "/usr/bin:/bin"}
while args and "=" in args[0] and not args[0].startswith("/"):
    k, v = args.pop(0).split("=", 1)
    if k != "PATH":
        env[k] = root + v if v.startswith("/") else v
args = [a[len(top):] if a.startswith(top + "/") else a for a in args]
sys.exit(subprocess.call([root + a if a.startswith("/") else a for a in args], env=env))
EOF
}

slot_of() { # the slot with the key $1
  { echo "$MAGIC"; cat "$1"; } > "$2"
  head -c $((4096 - $(stat -c %s "$2"))) /dev/zero | tr '\000' '\n' >> "$2"
}

tpm_slot_of() { # the slot with a key that the TPM keeps (what it holds after the line is hades-tpm's)
  printf '%s\nhades-tpm-key 1\n' "$MAGIC" > "$1"
  head -c $((4096 - $(stat -c %s "$1"))) /dev/zero >> "$1"
}
tpm_setup() { # the computer of setup, its key kept by the TPM: hades-tpm says $1 (open) and $2 (close)
  setup key $LIMIT
  cp "$R/storage/.hades-secureboot/key" "$R/tpmkey"
  tpm_slot_of "$R/storage/.hades-secureboot/key"
  printf '%s\n' "$1" > "$R/tpmopen"; printf '%s\n' "$2" > "$R/tpmclose"
  : > "$R/update/usr/bin/hades-tpm"; chmod +x "$R/update/usr/bin/hades-tpm"
}
# hades-tpm: gives the key of $R/tpmkey where it says that it is given, and only while the gate is open
cat > "$W/bb/hades-tpm" << EOF
#!$W/bb/sh
echo "\$*" >> $R/tpmcalls
[ "\$1" != close ] || { cat $R/tpmclose; echo closed > $R/tpmpcr; exit 0; }
[ ! -e $R/tpmpcr ] || { echo "first not given closed: closed in this start"; exit 1; }
cat $R/tpmopen
grep -q ' given\$' $R/tpmopen || exit 1
cat $R/tpmkey > "\$3"
EOF
chmod +x "$W/bb/hades-tpm"

# the computer: a system that runs (sysroot) with the signer, a boot partition with Secure Boot, the storage with the
# key slot and an update of a kernel, and the system of the update; $1: the key of the slot, $2: MemAvailable in MB
setup() {
  # (what a run before left mounted, a mutation above all, is taken away first: each case starts from nothing)
  for m in $(mounts_under | awk '{ print $1 }' | sort -r); do umount "$m"; done
  rm -rf -- "$R"
  mkdir -p "$R/tmp" "$R/dev" "$R/proc" "$R/storage/.hades-secureboot" "$R/storage/.update/.tmp/upd/target" \
           "$R/storage/.hades-requests" "$R/flash/EFI/BOOT" "$R/sysroot/tmp" "$R/sysroot/dev" "$R/sysroot/proc" \
           "$R/sys/kernel/security/hades" "$R/sysroot$(dirname "$R")" "$R/sysroot/storage/.hades-secureboot" \
           "$R/sysroot/storage" "$R/sysroot/flash" "$R/sysroot/usr/bin" "$R/sysroot/usr/lib/hades-secureboot" \
           "$R/update/usr/bin" "$R/update/usr/lib/hades-secureboot" "$R/update/usr/share/grub" \
           "$R/update/usr/share/hades-secureboot"
  : > "$R/sys/kernel/security/lockdown"; echo waiting > "$R/sys/kernel/security/hades/tpm"
  # (the path of the slot under the root of the system, or of the init, comes with the folder of the test before it here)
  mkdir -p "$R$(dirname "$R")"; ln -s "$R/sysroot" "$R/sysroot$R"; ln -s "$R" "$R$R"
  ln -s /usr/bin/python3 "$R/sysroot/usr/bin/python3"; ln -s /usr/bin/python3 "$R/update/usr/bin/python3"
  install -m 0755 "$SIGN" "$R/sysroot/usr/lib/hades-secureboot/hades-sb-sign"
  install -m 0755 "$SIGN" "$R/update/usr/lib/hades-secureboot/hades-sb-sign"
  cp "$W/fx/cert.der" "$R/flash/HADES-SB.CER"
  : > "$R/flash/EFI/BOOT/mmx64.efi"; : > "$R/flash/EFI/BOOT/grubx64.efi"
  slot_of "$W/fx/${1:-key}.pem" "$R/storage/.hades-secureboot/key"
  cp "$W/fx/kernel.efi" "$R/storage/.update/.tmp/upd/target/KERNEL"
  cp "$W/fx/grub.efi" "$R/update/usr/share/grub/bootx64.efi"
  : > "$R/update/usr/share/hades-secureboot/shimx64.efi"; : > "$R/update/usr/share/hades-secureboot/mmx64.efi"
  echo "MemAvailable: $(( ${2:-$LIMIT} * 1024 )) kB" > "$R/meminfo"
  : > "$R/result"; : > "$R/kmsg"; : > "$R/calls"; : > "$R/mounts"; : > "$R/mountfail"; : > "$R/answer"; echo 0 > "$R/rc"
}

# the functions of the init $1 into $2, their absolute paths under $R; 1 when one is missing or a path is left
extract() {
  local fn
  for fn in $FNS; do
    awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$1"
  done | sed -e 's|/sysroot/|$R/sysroot/|g' -e 's|/sysroot\$|$R/sysroot$|g' -e 's|chroot /sysroot |chroot $R/sysroot |' \
             -e 's|--bind /\$m |--bind $R/$m |' -e 's|\([ "]\)/flash/|\1$R/flash/|g' -e 's|/update/|$R/update/|g' \
             -e 's|"/update\$|"$R/update$|g' -e 's|/tmp/hades-sb|$R/tmp/hades-sb|g' -e 's|/proc/meminfo|$R/meminfo|g' \
             -e 's|/dev/\.hades|$R/dev/.hades|g' -e 's|/sys/kernel/security|$R/sys/kernel/security|g' -e 's# /flash\([ ;]\|$\)# $R/flash\1#g' -e 's|/tmp/hades-verity|$R/tmp/hades-verity|g' > "$2"
  for fn in $FNS; do
    grep -q "^$fn() {\$" "$2" || { echo "  (no function $fn in the init)"; return 1; }
  done
  ! grep -E '(^|[ "=(])/(update|sysroot|flash|tmp/hades-sb|proc/meminfo|dev/.hades[-_a-z]*|sys/kernel)([/$" ]|$)' "$2" | grep -v '^ *#' | grep -q .
}

# a call of the functions, run by the busybox sh with nothing but the busybox on PATH; $1: what is run, $2: "renew" for
# the stand-ins of hades_sb_renew (hades_system and mount)
harness() {
  cat > "$W/run.sh" << EOF
R=$R
HADES_SB_SLOT_DIR=\$R/storage/.hades-secureboot
HADES_SB_SLOT=\$HADES_SB_SLOT_DIR/key
HADES_SB_MAGIC="$MAGIC"
HADES_SB_DIR=""
HADES_SB_KEY=""
HADES_SB_KEY_WHY=""
HADES_SB_KEY_DIR=\$R/dev/.hades-key
IMAGE_KERNEL=KERNEL
IMAGE_SYSTEM=SYSTEM
HADES_SYSTEM_KEEP=\$(cat \$R/keep 2>/dev/null)
HADES_SYSTEM_IS=\$(cat \$R/is 2>/dev/null)
hades_system_say() { echo "system: \$1" >> \$R/kmsg; }
hades_seal_say() { echo "seal: \$1" >> \$R/kmsg; }
hades_confirm_flash() { echo \$R/flash; }
hades_flash_open() { "\$@"; }
# (what the key was at the moment of a signature, and what was signed)
hades-verity() {
  local a k=""
  for a in "\$@"; do case "\$a" in */key) k=\$a ;; esac; done
  echo "\$1 \${k##*\$R} \$(md5sum < "\${k:-/dev/null}" | awk '{ print substr(\$1, 1, 8) }') \$([ "\$1" != put ] || cat)" >> \$R/signed
}
hades_md5_of() { md5sum "\$1" 2>/dev/null | awk '{ print \$1 }'; }
hades_flash_write() { cp "\$1" "\$2"; }
hades_flash_replace() { echo "kernel in place: slot \$(hades_sb_slot_state)" >> \$R/order; [ ! -f \$R/noreplace ] && mv "\$1" "\$2"; }
hades_shell_allowed() { [ -f \$R/shell ]; }
showcursor() { :; }
setsid() { echo "a console: tpm \$(cat \$R/sys/kernel/security/hades/tpm), the copy \$(ls \$R/dev/.hades-key 2>/dev/null | tr '\n' ' ')" >> \$R/order; }
UPDATE_ROOT=\$R/storage/.update
UPDATE_DIR=\$UPDATE_ROOT/.tmp/upd/target
UPDATE_KERNEL=KERNEL
HADES_REQ=\$R/storage/.hades-requests
hades_drive_setup() { HADES_DRIVE_SB=yes; [ ! -f \$R/sboff ] || HADES_DRIVE_SB=no; }
hades_unsealed_always() { [ -f \$R/unsealed ]; }
hades_decisions_read() { echo "read \$(md5sum < \$R/sysroot/flash/HADES-SB.CER)" >> \$R/decisions; }
hades_decisions_again() { echo "again \$(md5sum < \$R/sysroot/flash/HADES-SB.CER)" >> \$R/decisions; }
HADES_SEAL_SKIP=\$(cat \$R/skip 2>/dev/null)
HADES_BOOT_CHOSEN=\$(cat \$R/chosen 2>/dev/null)
LIVE=\$(cat \$R/live 2>/dev/null)
HADES_SYS_UP=\$(cat \$R/sysup 2>/dev/null)
HADES_REQ_RESTART=""
StartProgress() { echo "progress: \$*"; }
StopProgress() { echo "stop: \$*"; }
hades_sb_say() { echo "\$1" >> \$R/kmsg; }
hades_update_result() { echo "\$1 \$2 \$3" >> \$R/result; }
hades_request_result() { echo "\$1" >> \$R/result; }
sync() { :; }
chroot() { /usr/bin/python3 -I $W/chroot.py \$R "\$@"; }
EOF
  if [ "${2:-}" = renew ]; then
    cat >> "$W/run.sh" << EOF
hades_system() {
  echo "\$*" >> \$R/calls
  [ ! -f \$R/new.cer ] || cp \$R/new.cer \$R/sysroot/flash/HADES-SB.CER
  cat \$R/answer
  return \$(cat \$R/rc)
}
mount() { echo "\$*" >> \$R/mounts; ! grep -qxF -- "\$*" \$R/mountfail; }
EOF
  fi
  cat >> "$W/run.sh" << EOF
. $W/functions.sh
$1
echo "HADES_SB_DIR=[\$HADES_SB_DIR] HADES_SB_WORK=[\$HADES_SB_WORK] HADES_REQ_RESTART=[\$HADES_REQ_RESTART] HADES_RESTART_SAY=[\${HADES_RESTART_SAY:-}]"
EOF
  ( cd "$W" && PATH=$W/bb "$W/bb/sh" "$W/run.sh" ) > "$R/out" 2>&1
}

N=0; FAILS=0
ok() { # (a failure shows the end of what the call printed; the first one of a mutation is enough)
  N=$((N + 1))
  if [ "$1" = 0 ]; then echo "  ok   $2"
  else echo "  FAIL $2"; FAILS=$((FAILS + 1)); { tail -n 4 "$R/out"; mounts_under; } 2> /dev/null | sed 's/^/         | /'
    [ -z "${MUTANT:-}" ] || exit 1; fi
}
has() { grep -q -- "$2" "$R/$1" 2> /dev/null; }
# (mountinfo: the mount point, its options, then after "-" the type, the source and the options of the file system)
MOUNTS_AWK='index($5, r) == 1 { for (i = 7; i <= NF; i++) if ($i == "-") { print $5, $(i + 1), $6, $(i + 3); break } }'
mounts_under() { awk -v r="$R/" "$MOUNTS_AWK" /proc/self/mountinfo; }
storage_list() { (cd "$R/storage" && find . -print0 | sort -z | xargs -0 -r ls -ld --time-style=+ | awk '{ print $1, $5, $NF }'); }

checks() { # the checks, on the init $1
  local before m v
  N=0; FAILS=0
  ok $("$BBI" sh -n "$1" > "$W/syntax.log" 2>&1; echo $?) 'the whole init parses with the shell of the initramfs'
  # (where one is missing, as in an init of before, the checks still run with those there are)
  extract "$1" "$W/functions.sh"; ok $? "the functions, with their paths moved ($W/functions.sh)"

  # ---- hades_sb_update: enough memory, to the MB
  setup key $LIMIT
  before=$(storage_list)
  harness 'hades_sb_update; echo "returned $?"; bash=/bin/bash; $bash '"$W"'/snap.sh'
  ok $(has out '^returned 0$'; echo $?) "update: signed with exactly the memory it needs ($LIMIT MB)"
  ok $([ "$before" = "$(cat "$W/snap.storage")" ]; echo $?) 'update: right after it, the storage is as it was, file for file'
  m=$(cat "$W/snap.mounts")
  ok $(case "$m" in "$R/tmp/hades-sb tmpfs "*nosuid*nodev*noexec*" "*size=$((NEED * 1024))k*mode=700*) [ "$(echo "$m" | wc -l)" = 1 ] ;; *) false ;; esac
       echo $?) "update: in a file system in memory of its own (tmpfs, $NEED MB, nosuid, nodev, noexec, 0700), and nothing else is mounted (no bind left)"
  ok $([ "$(cat "$W/snap.verify")" = "0 0" ]; echo $?) 'update: the kernel and GRUB signed there, and their signatures check'
  ok $(has out "^HADES_SB_DIR=\[$R/tmp/hades-sb\] HADES_SB_WORK=\[$R/tmp/hades-sb\]"; echo $?) 'update: HADES_SB_DIR says where they are'
  harness 'HADES_SB_WORK=$R/tmp/hades-sb; HADES_SB_DIR=$HADES_SB_WORK; hades_sb_drop'
  ok $([ -z "$(mounts_under)" ] && [ ! -e "$R/tmp/hades-sb" ] && has out '^HADES_SB_DIR=\[\] HADES_SB_WORK=\[\]'; echo $?) \
     'drop: the file system in memory unmounted and gone, and nothing says where it was'

  # ---- one MB less
  setup key $((LIMIT - 1))
  before=$(storage_list)
  harness 'hades_sb_update; echo "returned $?"'
  ok $(has out '^returned 1$' && has result "not enough memory to sign the update ($LIMIT MB needed, $((LIMIT - 1)) MB free)" &&
       has out 'The update was not applied: LibreELEC Hades starts as before.'; echo $?) \
     "too little memory: not applied, said on the screen and to the settings, with what it needs ($LIMIT MB)"
  ok $([ -z "$(mounts_under)" ] && [ ! -e "$R/tmp/hades-sb" ] && [ "$before" = "$(storage_list)" ] &&
       has out '^HADES_SB_DIR=\[\]'; echo $?) 'too little memory: nothing mounted, nothing written'

  # ---- a key in the slot that is not the one of the certificate: nothing signed
  setup other $LIMIT
  before=$(storage_list)
  harness 'hades_sb_update; echo "returned $?"'
  ok $(has out '^returned 1$' && has result 'could not be signed with the key of this computer'; echo $?) \
     'a signature that cannot be made: not applied, and said'
  ok $([ -z "$(mounts_under)" ] && [ ! -e "$R/tmp/hades-sb" ] && [ "$before" = "$(storage_list)" ] &&
       has out '^HADES_SB_DIR=\[\] HADES_SB_WORK=\[\]'; echo $?) 'a signature that cannot be made: the file system gone, nothing written'

  # ---- the same two while Secure Boot is off: nothing asks for a signature
  setup key $((LIMIT - 1)); : > "$R/sboff"
  harness 'hades_sb_update; echo "returned $?"'
  ok $(has out '^returned 0$' && has out "It is not signed for Secure Boot (there is not enough memory to sign the update ($LIMIT MB needed" &&
       has kmsg 'it starts while Secure Boot stays off' && [ ! -s "$R/result" ] && has out '^HADES_SB_DIR=\[\] HADES_SB_WORK=\[\]' &&
       [ -z "$(mounts_under)" ]; echo $?) 'Secure Boot off, too little memory: goes on unsigned, and that is said'
  setup other $LIMIT; : > "$R/sboff"
  harness 'hades_sb_update; echo "returned $?"'
  ok $(has out '^returned 0$' && has kmsg 'could not be signed with the key of this computer' && [ ! -s "$R/result" ] &&
       has out '^HADES_SB_DIR=\[\] HADES_SB_WORK=\[\]' && [ -z "$(mounts_under)" ] && [ ! -e "$R/tmp/hades-sb" ]; echo $?) \
     'Secure Boot off, a signature that cannot be made: goes on unsigned, the file system gone'

  # ---- do_cleanup and hades_seal_prepare (where they call them)
  v=$(awk '/^do_cleanup\(\) \{$/ {in_cleanup = 1}
           /^hades_update_leftovers\(\) \{$/ {in_leftovers = 1}
           in_cleanup && /^  hades_sb_drop$/ {drops++; d = NR}
           in_cleanup && /^  hades_update_leftovers$/ {calls++; t = NR}
           in_leftovers && /^  rm -rf "\$UPDATE_ROOT\/\.tmp"( |$)/ {removes++}
           /^}$/ {in_cleanup = in_leftovers = 0}
           END {print (drops == 1 && calls == 1 && d < t && removes == 1) ? 0 : 1}' "$1")
  ok "$v" 'do_cleanup drops the signing mount before hades_update_leftovers removes the temporary update folder'
  v=$(awk '/^hades_seal_prepare\(\) \{$/ {on = 1} on && /^    hades_requests$/ {q = NR} on && /^    hades_sb_renew$/ {s = NR}
           on && /^    \[ -n "\$HADES_BOOT_CHOSEN" \] \|\| \{ hades_protection; hades_protection_renew; hades_unsealed_always; hades_unsealed_renew; \}$/ {u = NR}
           on && /^    \[ "\$HADES_RESET_DONE" = yes \] && hades_reset_hide$/ {r = NR}
           on && /\$\{HADES_RESTART_SAY:-/ {n++} on && /^}$/ {exit}
           END {print (q && u == q + 1 && r == q + 2 && s == q + 3 && n == 2) ? 0 : 1}' "$1")
  ok "$v" 'hades_seal_prepare: hades_sb_renew after the requests, the choice of the starts without the seal and the internal disks hidden after a hard reset; its restart says its line (screen and log)'

  # ---- hades_sb_renew
  local prog="/usr/bin/python3 -I /usr/lib/hades-secureboot/hades-sb-renew run"
  renew_setup() { # $1: the request, or "" for none; then what the files say
    setup key $LIMIT
    : > "$R/sysroot/usr/lib/hades-secureboot/hades-sb-renew"; chmod +x "$R/sysroot/usr/lib/hades-secureboot/hades-sb-renew"
    [ -n "$1" ] && printf '%s\n' "$1" > "$R/storage/.hades-requests/sbkey"
    echo "efivars storage" > "$R/sysup"
    return 0
  }
  local rw="-o remount,rw $R/sysroot/flash
-o remount,rw $R/sysroot/sys/firmware/efi/efivars
-o remount,ro $R/sysroot/sys/firmware/efi/efivars
-o remount,ro $R/sysroot/flash"
  renew_setup "renew 1234"; echo one > "$R/sysroot/flash/HADES-SB.CER"
  printf 'say: At the next start a blue screen asks.\nlog: MokNew: 928 bytes\nresult: sbkey renew: asked\nrestart\n' > "$R/answer"
  harness hades_sb_renew renew
  ok $([ "$(cat "$R/calls")" = "$prog --request renew 1234" ] && [ ! -e "$R/storage/.hades-requests/sbkey" ]; echo $?) \
     'renew: hades-sb-renew run with the request, which is used once'
  ok $([ "$(cat "$R/mounts")" = "$rw" ]; echo $?) 'renew: the boot partition and the EFI variables writable only while it runs'
  ok $(has out '^At the next start a blue screen asks\.$' && has kmsg '^MokNew: 928 bytes$' && has result '^sbkey renew: asked$' &&
       ! has out '^say: ' && ! has out '^restart$'; echo $?) 'renew: what it prints shown, logged and given to the settings'
  ok $(has out '^progress: countdown Restart in 30s' &&
       has out 'HADES_REQ_RESTART=\[yes\] HADES_RESTART_SAY=\[LibreELEC Hades starts again: the firmware asks what is said above.\]'; echo $?) \
     'renew: restart: the computer starts again, with its line'
  ok $([ "$(cut -d' ' -f1 "$R/decisions")" = read ]; echo $?) 'renew: the same certificate: what was decided is not signed again'
  renew_setup "renew 1234"; echo another > "$R/new.cer"; echo one > "$R/sysroot/flash/HADES-SB.CER"
  harness hades_sb_renew renew
  ok $([ "$(cat "$R/decisions")" = "read $(echo one | md5sum)
again $(echo another | md5sum)" ]; echo $?) 'renew: another certificate: what was decided read before it, and signed again after it'
  renew_setup "retry 0042"; harness hades_sb_renew renew
  ok $([ "$(cat "$R/calls")" = "$prog --request retry 0042" ] && has out 'HADES_REQ_RESTART=\[\]'; echo $?) \
     'retry with four digits: passed on; no restart where it does not print one'
  renew_setup "forget 0042 0123456789abcdef"; harness hades_sb_renew renew
  ok $([ "$(cat "$R/calls")" = "$prog --request forget 0042 0123456789abcdef" ]; echo $?) \
     'forget with four digits and the key: passed on'
  for v in "renew 12a4" "renew 12345" "retry" "cancel now" "forget 0042" "forget 42 0123456789abcdef"; do
    renew_setup "$v"; harness hades_sb_renew renew
    ok $([ ! -s "$R/calls" ] && [ ! -s "$R/mounts" ] && has result '^sbkey: not a request (taken as nothing)$' &&
         [ ! -e "$R/storage/.hades-requests/sbkey" ]; echo $?) "\"$v\": not a request, used, nothing run"
  done
  for v in cancel keep; do
    renew_setup "$v"; harness hades_sb_renew renew
    ok $([ "$(cat "$R/calls")" = "$prog --request $v" ]; echo $?) "$v: passed on"
  done
  renew_setup ""; echo "renew 1234" > "$R/elsewhere"; ln -s "$R/elsewhere" "$R/storage/.hades-requests/sbkey"
  harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && has result '^sbkey: not a request' && [ ! -L "$R/storage/.hades-requests/sbkey" ] &&
       [ -f "$R/elsewhere" ]; echo $?) 'a request that is a link: not followed, removed, nothing run'
  renew_setup "renew 1234"; echo "the entry Installer" > "$R/skip"; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && [ -e "$R/storage/.hades-requests/sbkey" ]; echo $?) 'a start without the seal: nothing (the request waits)'
  renew_setup "renew 1234"; : > "$R/unsealed"; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && [ -e "$R/storage/.hades-requests/sbkey" ]; echo $?) 'every start without the seal: nothing'
  renew_setup "renew 1234"; echo yes > "$R/live"; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ]; echo $?) 'Live: nothing'
  renew_setup "renew 1234"; echo 0001 > "$R/chosen"; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && [ ! -s "$R/mounts" ] && [ -e "$R/storage/.hades-requests/sbkey" ]; echo $?) \
     'a start that restarts into another system: nothing (the request waits)'
  renew_setup ""; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && [ ! -s "$R/mounts" ]; echo $?) 'no request, no renewal under way: nothing'
  local rec="$R/sysroot/storage/.hades-secureboot/renew"
  renew_setup ""; printf 'hades-sb-renew 1\nphase kept\ncode 1234\n' > "$R/sysroot/flash/hades-sb-renew"
  mkdir -p "${rec%/*}"; echo x > "$rec"; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && [ ! -s "$R/mounts" ]; echo $?) 'no request, a renewal left (kept), its record in the storage: nothing'
  renew_setup ""; printf 'hades-sb-renew 1\nphase kept\ncode 1234\n' > "$R/sysroot/flash/hades-sb-renew"; harness hades_sb_renew renew
  ok $([ "$(cat "$R/calls")" = "$prog" ]; echo $?) \
     'no request, a renewal left (kept), no record (a hard reset): hades-sb-renew run, with no request, to make it again'
  renew_setup ""; printf 'hades-sb-renew 1\nphase new\ncode 1234\n' > "$R/sysroot/flash/hades-sb-renew"; harness hades_sb_renew renew
  ok $([ "$(cat "$R/calls")" = "$prog" ]; echo $?) 'no request, a renewal under way: hades-sb-renew run, with no request'
  renew_setup ""; mkdir -p "${rec%/*}"; echo x > "$rec"; harness hades_sb_renew renew
  ok $([ "$(cat "$R/calls")" = "$prog" ]; echo $?) \
     'no request, no state, a record of a renewal in the storage: hades-sb-renew run, with no request'
  renew_setup ""; mkdir -p "${rec%/*}"; echo x > "$R/elsewhere"; ln -s "$R/elsewhere" "$rec"; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && [ ! -s "$R/mounts" ]; echo $?) 'no request, a link in the place of the record: nothing'
  renew_setup "renew 1234"; echo "storage" > "$R/sysup"; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && [ ! -s "$R/mounts" ] && has result 'sbkey: not done (the EFI variables cannot be read)'; echo $?) \
     'without the EFI variables: nothing, and said'
  renew_setup "renew 1234"; echo "-o remount,rw $R/sysroot/sys/firmware/efi/efivars" > "$R/mountfail"; harness hades_sb_renew renew
  ok $([ ! -s "$R/calls" ] && [ "$(cat "$R/mounts")" = "-o remount,rw $R/sysroot/flash
-o remount,rw $R/sysroot/sys/firmware/efi/efivars
-o remount,ro $R/sysroot/flash" ] && has result 'cannot be written'; echo $?) \
     'the EFI variables not writable: nothing run, the boot partition read-only again, said'
  renew_setup "renew 1234"; echo 1 > "$R/rc"; printf 'result: sbkey failed: x\nTraceback: y\n' > "$R/answer"
  harness hades_sb_renew renew
  ok $(has kmsg '^hades-sb-renew: status 1, Traceback: y$' && [ "$(cat "$R/mounts")" = "$rw" ]; echo $?) \
     'a failure of hades-sb-renew: logged with its last line; read-only again'

  # ---- the key kept by the TPM
  local gate=$R/sys/kernel/security/hades/tpm slot=$R/storage/.hades-secureboot/key kd=$R/dev/.hades-key key no plain="first given"
  key=$(slot_of "$W/fx/key.pem" "$W/slot"; md5sum < "$W/slot" | cut -c1-8)
  no="first not given start: this start is not of the kind of when the key was kept"
  setup key $LIMIT
  harness 'hades_sb_key; echo "returned $? [$HADES_SB_KEY] [$HADES_SB_KEY_WHY]"; echo secret | hades_decision_keep hades-x; hades_tpm_end'
  ok $(has out "^returned 0 \[$slot\] \[\]$" && [ ! -e "$R/tpmcalls" ] && [ "$(cat "$R/signed")" = "put /storage/.hades-secureboot/key $key secret" ] &&
       [ "$(cat "$R/dev/.hades_key")" = drive ] && [ "$(cat "$gate")" = close ]; echo $?) \
     'tpm: a key on the drive signs as before, no TPM is asked anything, and the settings are told that it is on the drive'
  tpm_setup "$plain" given
  harness 'echo "state $(hades_sb_slot_state)"; hades_sb_key; echo "returned $? [$HADES_SB_KEY] $(stat -c %a:%a $HADES_SB_KEY_DIR 2>/dev/null)"; ls -ld $HADES_SB_KEY_DIR
    echo secret | hades_decision_keep hades-x; hades_tpm_gate open; exec 9< $HADES_SB_KEY_DIR/key; hades_tpm_end; echo "after: $(tr -d "\\000" <&9 | md5sum)"'
  ok $(has out '^state tpm$' && has out "^returned 0 \[$kd/key\]" && has out '^drwx------ ' &&
       [ "$(cat "$R/signed")" = "put /dev/.hades-key/key $key secret" ]; echo $?) 'tpm: the key that the TPM gives signs what was allowed, from a copy that is only root'"'"'s'
  ok $([ "$(cat "$R/tpmcalls")" = "open $slot $kd/key
close $slot" ]; echo $?) 'tpm: asked for once in a start, however often it signs'
  ok $(has out "^after: $(md5sum < /dev/null)$" && [ ! -e "$kd" ] && [ "$(cat "$gate")" = close ] && [ "$(cat "$R/dev/.hades_key")" = "tpm given" ]; echo $?) \
     'tpm: the end of the init: the copy written over and gone, the TPM closed, and the settings told'
  harness 'hades_tpm_end; hades_sb_key; echo "returned $? [$HADES_SB_KEY_WHY]"'
  ok $([ "$(grep -c close "$R/tpmcalls")" = 1 ] && [ "$(cat "$R/dev/.hades_key")" = "tpm given" ] && has out '^returned 1 \[its TPM does not give the key: closed in this start'; echo $?) \
     'tpm: closed once, and closed for the rest of the start'
  tpm_setup "$no" "not given start: this start is not of the kind of when the key was kept"
  harness 'hades_sb_key; echo "returned $? [$HADES_SB_KEY_WHY]"; echo secret | hades_decision_keep hades-x; echo "kept $?"; hades_tpm_end'
  ok $(has out '^returned 1 \[its TPM does not give the key: this start is not of the kind of when the key was kept\. A new key is made in System > Seal\]$' &&
       has out '^kept 1$' && [ ! -e "$R/signed" ] && has kmsg '^seal: hades-x on the boot partition: this computer has no key to sign it with (its TPM does not give' &&
       [ "$(cat "$R/dev/.hades_key")" = "tpm not given start: this start is not of the kind of when the key was kept" ]; echo $?) \
     'tpm: not given: nothing is signed, and why is said, here and to the settings'
  harness 'hades_sb_update; echo "returned $?"'
  ok $(has out '^returned 1$' && has result 'its TPM does not give the key' && [ -z "$(mounts_under)" ]; echo $?) 'tpm: not given: the update waits, and why is said'
  tpm_setup "$no" "not given"; : > "$R/sboff"
  harness 'hades_sb_update; echo "returned $?"'
  ok $(has out '^returned 0$' && has out 'It is not signed for Secure Boot (its TPM does not give the key'; echo $?) 'tpm: not given, Secure Boot off: the update goes on unsigned, and that is said'
  tpm_setup "$no
second not given start: x" "not given"
  { printf '%s\nhades-tpm-key 1\n' "$MAGIC"; head -c 200 /dev/zero; cat "$W/fx/key.pem"; } > "$slot"
  head -c $((4096 - $(stat -c %s "$slot"))) /dev/zero >> "$slot"
  harness 'hades_sb_key; echo "returned $? [$HADES_SB_KEY]"'
  ok $(has out "^returned 0 \[$slot\]$"; echo $?) 'tpm: not given, with another key in the clear next to it (a renewal under way): that one signs'

  # an update, signed with it
  tpm_setup "$plain" given
  before=$(storage_list)
  harness 'hades_sb_update; echo "returned $? [$HADES_SB_KEY_OUT]"; bash=/bin/bash; $bash '"$W"'/snap.sh; hades_sb_kernel; echo "kernel $?"; hades_sb_drop'
  ok $(has out '^returned 0 \[\]$' && [ "$(cat "$W/snap.verify")" = "0 0" ] && has out '^kernel 0$' && [ "$(cat "$R/order")" = "kernel in place: slot tpm" ] &&
       [ "$before" = "$(storage_list)" ] && ! has out '^returned 0 \[yes'; echo $?) 'tpm: an update signed with the key that the TPM gives; the slot stays as it is'
  tpm_setup "$plain" given; rm "$R/update/usr/bin/hades-tpm"
  harness 'hades_sb_update; hades_sb_kernel; echo "kernel $? $(hades_sb_slot_state)"; hades_sb_drop; hades_tpm_end'
  ok $(has out '^kernel 0 key$' && [ "$(cat "$R/order")" = "kernel in place: slot key" ] && [ "$(md5sum < "$slot" | cut -c1-8)" = "$key" ] &&
       [ "$(cat "$R/dev/.hades_key")" = drive ] && has kmsg 'is on the drive again'; echo $?) \
     'tpm: an update to a release that does not know of it: the key is in its slot again, in the clear, before its kernel is in place'
  tpm_setup "$plain" given; rm "$R/update/usr/bin/hades-tpm"; : > "$R/noreplace"
  before=$(md5sum < "$slot")
  harness 'hades_sb_update; hades_sb_kernel; echo "kernel $?"; hades_sb_drop'
  ok $(has out '^kernel 1$' && [ "$(md5sum < "$slot")" = "$before" ]; echo $?) 'tpm: and where its kernel cannot be put in place, the slot is as it was'

  # what runs of a system that this start did not check, and a console
  for v in once always unsealed:x unchecked:x; do
    tpm_setup "$plain" given; echo "$v" > "$R/is"
    harness 'hades_sb_key; hades_system_keep; hades_sb_key; echo "returned $?"'
    ok $(has out '^returned 1$' && [ "$(cat "$gate")" = close ] && [ "$(cat "$R/dev/.hades_key")" = "tpm system" ] && [ ! -e "$kd/key" ]; echo $?) \
       "tpm: a system that this start did not check ($v): closed before anything of it runs"
  done
  for v in "" build owner; do
    tpm_setup "$plain" given; echo "$v" > "$R/is"
    harness 'hades_system_keep; hades_sb_key; echo "returned $?"'
    ok $(has out '^returned 0$' && [ "$(cat "$gate")" = waiting ]; echo $?) "tpm: a system that was checked (${v:-as always}): the key is there for it"
  done
  tpm_setup "$plain" given; echo always > "$R/is"; echo yes > "$R/keep"
  harness 'mount() { :; }; hades_system_keep'
  ok $([ "$(cut -d' ' -f1-3 "$R/signed")" = "seal /dev/.hades-key/key $key" ] && [ "$(cat "$R/dev/.hades_key")" = "tpm system" ] && [ "$(cat "$gate")" = close ]; echo $?) \
     'tpm: a system allowed for always: signed with the key first, and closed then'
  tpm_setup "$plain" given; : > "$R/shell"
  harness 'BOOT_STEP=x; hades_sb_key; debug_shell'
  ok $([ "$(cat "$R/order")" = "a console: tpm close, the copy " ]; echo $?) 'tpm: closed, and the copy gone, before a console of root'
  v=$(awk '/^hades_seal_prepare\(\) \{$/ {on = 1} on && /^  hades_tpm_end$/ {e = NR} on && /^  hades_system_down$/ {d = NR} on && /^}$/ {exit}
           END {print (e && d == e + 1) ? 0 : 1}' "$1")
  ok "$v" 'tpm: hades_seal_prepare closes it at its end, in every kind of start'

  # hades_sb_renew with it
  local sec="--bind $R/sys/kernel/security $R/sysroot$R/sys/kernel/security"
  renew_setup "renew 1234"; harness hades_sb_renew renew
  ok $(! has mounts '^--bind' && [ ! -e "$R/tpmcalls" ] && [ "$(cat "$gate")" = waiting ]; echo $?) 'renew: a key on the drive that stays there: no TPM is asked anything'
  for v in "tpm 1234" "plain 0042"; do
    renew_setup "$v"; cp "$slot" "$R/sysroot/storage/.hades-secureboot/key"
    harness hades_sb_renew renew
    ok $([ "$(cat "$R/calls")" = "$prog --request $v" ] && [ ! -e "$R/tpmcalls" ]; echo $?) "\"$v\", a key on the drive: passed on, with no key of the TPM"
  done
  ok $(! has mounts '^--bind' && [ "$(cat "$gate")" = waiting ]; echo $?) '"plain" with a key on the drive: the TPM is not asked'
  renew_setup "tpm 1234"; cp "$slot" "$R/sysroot/storage/.hades-secureboot/key"; harness hades_sb_renew renew
  ok $(has mounts "^$sec$" && [ "$(cat "$gate")" = open ]; echo $?) '"tpm": the TPM is looked for, and what the firmware measured is in its /sys'
  tpm_setup "$plain" given; cp "$slot" "$R/sysroot/storage/.hades-secureboot/key"
  : > "$R/sysroot/usr/lib/hades-secureboot/hades-sb-renew"; chmod +x "$R/sysroot/usr/lib/hades-secureboot/hades-sb-renew"
  echo "plain 1234" > "$R/storage/.hades-requests/sbkey"; echo efivars > "$R/sysup"
  harness hades_sb_renew renew
  ok $([ "$(cat "$R/calls")" = "$prog --request plain 1234 --open $kd/key --said $kd/said" ] && [ ! -e "$kd" ] && has mounts "^$sec$"; echo $?) \
     'renew: a key that the TPM keeps: what it gave is passed on, and its copy is gone after'
  tpm_setup "$no" "not given"; cp "$slot" "$R/sysroot/storage/.hades-secureboot/key"
  : > "$R/sysroot/usr/lib/hades-secureboot/hades-sb-renew"; chmod +x "$R/sysroot/usr/lib/hades-secureboot/hades-sb-renew"
  printf 'hades-sb-renew 1\nphase new\ncode 1234\n' > "$R/sysroot/flash/hades-sb-renew"; echo efivars > "$R/sysup"
  harness hades_sb_renew renew
  ok $([ "$(cat "$R/calls")" = "$prog --said $kd/said" ]; echo $?) 'renew: a key that the TPM does not give: only why is passed on'
  for v in "tpm 12a4" "tpm" "plain 12345"; do
    renew_setup "$v"; harness hades_sb_renew renew
    ok $([ ! -s "$R/calls" ] && has result '^sbkey: not a request (taken as nothing)$'; echo $?) "\"$v\": not a request"
  done
  return $FAILS
}

# the look at a moment of the run (called from the busybox sh): the storage, what is mounted, and the signatures
cat > "$W/snap.sh" << EOF
R=$R
PATH=/usr/bin:/bin
(cd "\$R/storage" && find . -print0 | sort -z | xargs -0 -r ls -ld --time-style=+ | awk '{ print \$1, \$5, \$NF }') > $W/snap.storage
awk -v r="\$R/" '$MOUNTS_AWK' /proc/self/mountinfo > $W/snap.mounts
a=1; b=1
python3 -I "$SIGN" verify --cert "\$R/flash/HADES-SB.CER" --in "\$R/tmp/hades-sb/KERNEL.signed" > /dev/null 2>&1 && a=0
python3 -I "$SIGN" verify --cert "\$R/flash/HADES-SB.CER" --in "\$R/tmp/hades-sb/grubx64.efi.signed" > /dev/null 2>&1 && b=0
echo "\$a \$b" > $W/snap.verify
EOF

fixtures || { echo "the fixtures could not be made"; exit 2; }
echo "== the init (the file system for the signatures: $NEED MB; the memory it needs: $LIMIT MB)"
checks "$INIT"; rc=$?
VERDICT="sb-init: $((N - FAILS)) checks passed, $FAILS failed"
echo "$VERDICT"
# mutations: <name>|<sed program on the init>
M=0; CAUGHT=0
while IFS='|' read -r m prog; do
  [ -n "$m" ] || continue
  M=$((M + 1))
  sed -e "$prog" "$INIT" > "$W/init.$m"
  if cmp -s "$W/init.$m" "$INIT"; then echo "MUTATION $m (its text is no longer in the init) NOT caught"; continue; fi
  if ( MUTANT=yes; checks "$W/init.$m" ) > "$W/mut.log" 2>&1; then
    echo "MUTATION $m ($prog) NOT caught"
  else
    CAUGHT=$((CAUGHT + 1)); echo "mutation $m caught ($(grep -m1 'FAIL' "$W/mut.log" | sed 's/^ *//'))"
  fi
done << 'MUT'
I1|s#^  local dir=/tmp/hades-sb #  local dir="$UPDATE_ROOT/.tmp/hades-sb" #
I2|s#^  if \[ -z "\$avail" \] || \[ "\$avail" -lt \$(( need + 7 \* k / 1048576 + 64 )) \]; then$#  if false; then#
I3|s#need=\$(( (2 \* k + 2 \* g + 4 \* 1048576 + 1048575) / 1048576 ))#need=$(( (k + 2 * g + 4 * 1048576 + 1048575) / 1048576 ))#
I4|/^  if \[ \$rc != 0 \] || \[ ! -s "\$dir\/KERNEL.signed" \]/,/^  fi$/{/^    hades_sb_drop$/d}
I5|s#^  if \[ -n "\$HADES_SB_WORK" \]; then$#  if false; then#
I6|/^do_cleanup() {$/,/^}$/{/^  hades_sb_drop$/d}
I6a|/^do_cleanup() {$/,/^}$/{/^  hades_update_leftovers$/d}
I6b|/^do_cleanup() {$/,/^}$/{s/^  hades_sb_drop$/  hades_update_leftovers/;t;s/^  hades_update_leftovers$/  hades_sb_drop/;}
I7|s#^    umount "\$HADES_SB_WORK" 2>/dev/null$#    :#
I8|s#hades_request_file "\$d/sbkey" && req=#req=#
I9|s#^  \[ -z "\$HADES_SEAL_SKIP" \] && ! hades_unsealed_always && \[ "\$LIVE" != yes \] || return 0$#  :#
I10|/^  \[ -z "\$req" \] && grep -qx 'phase kept'/d
I11|/^  mount -o remount,ro \/sysroot\/sys\/firmware\/efi\/efivars$/d
I12|/^hades_sb_renew() {$/,/^}$/s#^    HADES_REQ_RESTART=yes$#    :#
I13|s#"renew "\[0-9]\[0-9]\[0-9]\[0-9] | #"renew "* | #
I14|/^hades_seal_prepare() {$/,/^}$/{/^    hades_sb_renew$/d}
I15|s#^    \*" efivars "\*) ;;$#    *) ;;#
I16|/^hades_sb_renew() {$/,/^}$/{/^    mount -o remount,ro \/sysroot\/flash$/d}
I17|/^hades_sb_renew() {$/,/^}$/{/^  mount -o remount,ro \/sysroot\/flash$/d}
I18|s#^  \[ -n "\$req" \] || \[ -f "\$st" \] || { \[ -f "\$rec" \] && \[ ! -L "\$rec" \]; } || return 0$#  [ -n "$req" ] || [ -f "$st" ] || return 0#
I19|s#^  \[ -n "\$req" \] || \[ -f "\$st" \] || { \[ -f "\$rec" \] && \[ ! -L "\$rec" \]; } || return 0$#  [ -n "$req" ] || [ -f "$st" ] || [ -f "$rec" ] || return 0#
I20|s#'phase kept' "\$st" 2>/dev/null && \[ -f "\$rec" \] && \[ ! -L "\$rec" \] && return 0$#'phase kept' "$st" 2>/dev/null \&\& return 0#
I21|/^hades_sb_renew() {$/,/^}$/{/^  \[ -z "\$HADES_BOOT_CHOSEN" \] || return 0$/d}
I22|/^hades_sb_renew() {$/,/^}$/s#^  hades_decisions_read$#  :#
I23|s#= "\$cer" \] || hades_decisions_again$#= "$cer" ] || :#
I24|s#= "\$cer" \] || hades_decisions_again$#= "" ] || hades_decisions_again#
I25|s#^      "forget "\[0-9]\[0-9]\[0-9]\[0-9]" "\[0-9a-f]\*) ;;$#      "forget "*) ;;#
I26|/^      "forget "\[0-9]/d
I27|/^hades_sb_unsigned() {$/,/^}$/s#^  if \[ "\$HADES_DRIVE_SB" = yes \]; then$#  if false; then#
I28|/^hades_sb_unsigned() {$/,/^}$/s#^  if \[ "\$HADES_DRIVE_SB" = yes \]; then$#  if true; then#
T1|/^hades_sb_key() {$/,/^}$/s#^  if \[ ! -d \$d \]; then$#  if rm -rf $d; then#
T2|/^hades_sb_key() {$/,/^}$/s#umask 077 \&\& ##
T3|/^hades_sb_key_drop() {$/,/^}$/{/dd if=/d}
T4|/^hades_sb_key_drop() {$/,/^}$/{/^  rm -rf/d}
T5|/^hades_tpm_end() {$/,/^}$/{/^  hades_tpm_gate close$/d}
T6|/^hades_tpm_end() {$/,/^}$/{/^  hades_sb_key_drop$/d}
T7|/^hades_system_keep() {$/,/^}$/s#^      \*) hades_tpm_end system ;;$#      *) ;;#
T8|/^hades_system_keep() {$/,/^}$/s#^      "" | build | owner) ;;$#      build) ;;#
T9|/^hades_system_keep() {$/,/^}$/{/^  hades_tpm_end system$/d}
T10|/^debug_shell() {$/,/^}$/{/^  hades_tpm_end$/d}
T11|/^hades_seal_prepare() {$/,/^}$/{/^  hades_tpm_end$/d}
T12|/^hades_sb_update() {$/,/^}$/{/HADES_SB_KEY_OUT=yes$/d}
T13|/^hades_sb_kernel() {$/,/^}$/s#{ \[ "\$HADES_SB_KEY_OUT" != yes \] || hades_sb_key_out; } \&\&##
T14|/^hades_sb_key_out() {$/,/^}$/s#cp "\$HADES_SB_SLOT" "\$HADES_SB_WORK/slot" \&\& ##
T15|/^hades_sb_key() {$/,/^}$/{/^  hades_sb_plain "\$s" \&\& return 0$/d}
T16|/^hades_sb_renew() {$/,/^}$/s#^  if \[ "\${req%% \*}" = tpm \] || #  if #
T17|/^hades_sb_renew() {$/,/^}$/{/^  hades_sb_key_drop$/d}
T18|/^hades_sb_renew() {$/,/^}$/s#^      "tpm "\[0-9\]\[0-9\]\[0-9\]\[0-9\] | "plain "#      "tpm"* | "plain "#
T19|/^hades_sb_renew() {$/,/^}$/{/^    mount --bind \$sec/d}
T20|/^hades_sb_slot_state() {$/,/^}$/s#echo tpm; elif#echo key; elif#
MUT
echo "$CAUGHT of $M mutations caught"
echo "$VERDICT"
[ $rc = 0 ] && [ $CAUGHT = $M ] && exit 0
exit 1
