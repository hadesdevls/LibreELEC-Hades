#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of what the init of the initramfs (packages/sysutils/busybox/scripts/init) adds to an update in 2.0, with the
# busybox of the initramfs:
#   - hades_update_incoming: the system of the update, mounted at /update, keeps the update channel (hades_update.py
#     check-incoming, by the client of the system that runs): only regular files of its channel folder are copied for the
#     check, never a link, at most 64 KiB of each; the client is marked only when it and its Python are there; a refusal
#     stops the update (and says why, on the screen and as the result for Kodi), a warning lets it through and is said;
#     nothing is asked with "any" (as in LibreELEC), but with Secure Boot it is; the copy is removed after;
#   - hades_update_backup: the copy of the settings before the boot partition is written, with the room that
#     hades_update_flash needs next as its reserve; off with "no"; a copy not made never stops the update;
#   - hades_update_used: the approval and the yes to going back are used once (never through a link);
#   - hades_update_gate and hades_sb_proof: what lowers the protection waits for a yes at the computer (hades_confirm):
#     "any", an update approved on the screen and going back to an older release (each asked by its name, with the
#     release); without the yes, not installed, "any" goes back to asking and the approval and the yes are used; a
#     signed update asks nothing; and while the trust of the channel is not settled in this start (HADES_UPDATE_UNSURE),
#     nothing is installed, with or without Secure Boot, and the update waits in the folder;
#   - hades_update_anchor: the policy of the root keys kept in the storage and its copy in the boot partition; where they
#     differ, the client of the system decides, from a folder in memory (what is left in the storage in the place of its
#     files is not used), and only a new copy that it gives is written to the boot partition (writable for that alone),
#     said once it is read back from there; a copy that cannot be read, or a client that fails, leaves the trust not
#     settled; never through a link, not in a Live start; a boot step before check_update;
#   - (3.0) that copy is kept twice by hades-verity, and in the file of before 3.0 for a system of before: read from that
#     file where the two are not there, and written to them; one of the two damaged says nothing against the other; both
#     damaged: no update in that start, and written again, or taken away where there is nothing to keep; the file of
#     before saying something else (a system of before took a newer policy) is looked at first;
#   - hades_update_anchor: a policy kept that is a link to a copy with the bytes of the boot partition's is not taken
#     for it (the client does not read a link): the client is asked, as where they differ; nor are two that cannot be
#     read taken for the same;
#   - hades_sb_missing and the gate: a boot partition with only some of the files of Secure Boot gets no update (nothing
#     asked of the client, the update left in the folder, what is missing said); all three, or none, as before;
#   - hades_update_incoming: a folder for the check that cannot be made stops the update (never a check skipped);
#   - hades_update_folder: an update folder that is a link is refused, and nothing is removed through it, before
#     anything else of check_update (its do_cleanup removes the updates and what they leave there);
#   - hades_update_take: only what the archive brings is taken (KERNEL, SYSTEM and their .md5 of before removed first),
#     and a removal or a move that fails stops the update; the names it brings are kept for do_cleanup
#     (hades_update_taken), none with a line break (it would be read as two names);
#   - do_cleanup (hades_update_leftovers): after an attempt, what the update left in its folder is removed (every update
#     that check_update takes, KERNEL and SYSTEM with their .md5 and .check.md5 files, also by the name of the kernel of
#     an image, the names that the archive brought, the proofs of the channel and their .part files, .tmp, .nocheck and
#     .nocompat), and nothing else of the folder (LibreELEC removed every name that starts with a letter or a digit);
#   - where check_update calls them: after check_is_compatible and before the signing for Secure Boot, and just before
#     the boot partition is written; hades_update_used after the gate and after the proof of Secure Boot.
# The functions are taken from the init (each from "<name>() {" to its first "}" alone) with their absolute paths
# (/update, /sysroot, /tmp, "/flash/) moved under a folder of the test; hades_in_sysroot, StartProgress, StopProgress,
# hades_update_say, hades_update_result, hades_update_fail, hades_sb_installed, hades_sb_on, hades_off, hades_copies_keep,
# hades_sb_say, hades_sb_fail,
# hades_confirm, hades_confirm_flash, mount and sync are stand-ins.
# Usage: init_test.sh <busybox> <init> [<hades-verity>] (an init of before 3.0 needs none)
# Then each of its mutations (a copy of the init with one rule taken out) must fail at least one check: "mutation Mn
# caught". Exit 0 when every check passes and every mutation is caught, 1 otherwise, 2 when the test could not run.
set -u
export LC_ALL=C
BBI=${1:-}; INIT=${2:-}; HV=${3:-}
[ -x "$BBI" ] && [ -f "$INIT" ] || { echo "usage: $0 <busybox> <init> [<hades-verity>]"; exit 2; }
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
mkdir -p "$T/bb"
for a in $("$BBI" --list); do ln -s "$BBI" "$T/bb/$a"; done
[ -z "$HV" ] || ln -s "$HV" "$T/bb/hades-verity"
R=$T/root
CLIENT=/usr/share/kodi/addons/service.libreelec.settings/resources/lib/hades_update.pyc
TARN=LibreELEC-Hades-2.0.1-Generic.x86_64.tar
FNS="hades_update_used hades_update_incoming hades_update_backup hades_update_gate hades_sb_proof hades_update_anchor
     hades_drop_cache hades_md5_of hades_sb_missing hades_update_folder hades_update_take hades_update_taken
     hades_update_leftovers hades_sb_drop do_cleanup hades_flash_open hades_anchor_read hades_anchor_keep
     hades_anchor_keep_old"

# the functions of the init under test ($1) into $2, their absolute paths under $R; 1 when one is missing or a path of the
# computer is left
extract() {
  local fn
  for fn in $FNS; do
    awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$1"
  done | sed -e 's|\${f#/update}|${f#$R/update}|g' -e 's|/update/|$R/update/|g' -e 's|"/update\$|"$R/update$|g' \
             -e 's|/sysroot/|$R/sysroot/|g' -e 's|"/sysroot\$|"$R/sysroot$|g' -e 's|/tmp/|$R/tmp/|g' \
             -e 's|"/flash/|"$R/flash/|g' -e 's|/storage/\.hades-other|$R/storage/.hades-other|g' \
             -e 's|/proc/sys/vm/drop_caches|$R/tmp/drop_caches|g' -e 's| /flash hades-| $R/flash hades-|g' \
             -e 's| /flash/hades-| $R/flash/hades-|g' -e 's|/proc/mounts|$R/mounts-now|g' > "$2"
  for fn in $FNS; do
    grep -q "^$fn() {\$" "$2" || return 1
  done
  ! grep -E '(^|[^R])/((update|sysroot|tmp|flash)[/$"]|flash )' "$2" | grep -v '^ *#' | grep -q .
}

FN=$T/functions.sh
harness() { # the call, run by the busybox sh with nothing but the busybox on PATH
  cat > "$T/run.sh" << EOF
R=$R
HADES_UPDATE_STATE=\$R/storage/.cache/hades-update
HADES_UPDATE_TRUST=\$R/storage/.hades-update
HADES_UPDATE_CLIENT=$CLIENT
UPDATE_ROOT=\$R/storage/.update
UPDATE_FILENAME=\$UPDATE_ROOT/$TARN
UPDATE_TAR=\$UPDATE_ROOT/$TARN
UPDATE_IMG_GZ=
UPDATE_IMG=
HADES_OTHER=no
UPDATE_DIR=\$UPDATE_ROOT
UPDATE_KERNEL=KERNEL
UPDATE_SYSTEM=SYSTEM
HADES_UPDATE_ANCHOR=\$R/flash/hades-update-anchor.json
LIVE=\$(cat \$R/live 2>/dev/null)
HADES_UPDATE_UNSURE=\$(cat \$R/unsure 2>/dev/null)
disk=LABEL=STORAGE
OLD_KERNEL=1000
OLD_SYSTEM=2000
StartProgress() { echo "progress: \$*"; }
StopProgress() { echo "stop: \$*"; }
hades_update_say() { echo "\$1" >> \$R/kmsg; }
hades_update_result() { echo "\$1 \$2 \$3" >> \$R/result; }
hades_update_fail() { echo "\$1 \$2 \$3" >> \$R/result; }
hades_sb_installed() { [ -f \$R/sb ]; }
# (sb: the boot partition is prepared for Secure Boot; sboff: it is off in the firmware; off: every protection off)
hades_sb_on() { [ -f \$R/sb ] && [ ! -f \$R/sboff ]; }
hades_off() { [ -f \$R/off ]; }
hades_copies_keep() { echo "\$1" >> \$R/copies; }
hades_sb_say() { echo "\$1" >> \$R/kmsg; }
hades_sb_fail() { echo "sb-fail: \$1" >> \$R/result; }
hades_confirm() { echo "\$1|\$2" >> \$R/asked; return \$(cat \$R/press); }
hades_confirm_flash() { echo \$R/flash; }
mount() { echo "mount \$*" >> \$R/mounts; }
sync() { :; }
hades_in_sysroot() {
  local out=\$1
  shift
  echo "\$*" >> \$R/calls
  if [ -d "\$UPDATE_ROOT/.tmp/incoming" ]; then
    (cd "\$UPDATE_ROOT/.tmp/incoming" && /usr/bin/find . | /usr/bin/sort) > \$R/seen
    /usr/bin/wc -c < "\$UPDATE_ROOT/.tmp/incoming/usr/share/hades/update/release-serial" > \$R/serial-size 2>/dev/null
  fi
  if [ "\$4" = anchor ]; then
    # (HADES_SB_WORK is the /tmp of the client: what it names there is in that folder)
    local i=\$5 o=\$6
    [ -n "\$HADES_SB_WORK" ] && i=\$HADES_SB_WORK/\${5#\$R/tmp/} o=\$HADES_SB_WORK/\${6#\$R/tmp/}
    echo "\$HADES_SB_WORK" > \$R/work-seen
    cat "\$i" > \$R/seen-in 2>/dev/null
    cat "\$i" >> \$R/seen-all 2>/dev/null
    [ -f \$R/anchor-new ] && cp \$R/anchor-new "\$o"
  fi
  cat \$R/answer >> "\$out"
  return \$(cat \$R/rc)
}
. $FN
$1
echo "returned \$?"
echo "unsure: \$HADES_UPDATE_UNSURE"
EOF
  ( cd "$T" && PATH=$T/bb "$T/bb/sh" "$T/run.sh" ) > "$R/out" 2>&1
}

# the system that runs and the system of the update; $1: what the update brings (full, nochannel, linkclient, nopython)
setup() {
  rm -rf -- "$R"
  mkdir -p "$R/tmp" "$R/storage/.cache/hades-update" "$R/storage/.hades-update" "$R/storage/.update/.tmp" \
           "$R/sysroot/usr/bin" "$R/sysroot${CLIENT%/*}" "$R/update/usr/bin" "$R/update${CLIENT%/*}"
  : > "$R/sysroot/usr/bin/python3"; chmod +x "$R/sysroot/usr/bin/python3"; : > "$R/sysroot$CLIENT"
  : > "$R/update/usr/bin/python3"; chmod +x "$R/update/usr/bin/python3"; : > "$R/update$CLIENT"
  if [ "${1:-full}" != nochannel ]; then
    mkdir -p "$R/update/usr/share/hades/update/keys" "$R/update/usr/share/hades/update/roots"
    echo 'URL=https://example.invalid/hades-manifest.json' > "$R/update/usr/share/hades/update/channel.conf"
    echo 2000199 > "$R/update/usr/share/hades/update/release-serial"
    echo 'ed25519 AAAA' > "$R/update/usr/share/hades/update/keys/hades-1.pub"
    echo 'ed25519 BBBB' > "$R/update/usr/share/hades/update/roots/hades-root-1.pub"
    echo 'secret' > "$R/secret"
    ln -s "$R/secret" "$R/update/usr/share/hades/update/keys/evil.pub"
  fi
  case "${1:-full}" in
    linkclient) rm -f "$R/update$CLIENT"; echo client > "$R/update/real.pyc"; ln -s "$R/update/real.pyc" "$R/update$CLIENT" ;;
    nopython) rm -f "$R/update/usr/bin/python3" ;;
  esac
  mkdir -p "$R/flash"; : > "$R/storage/.update/$TARN"; echo "/dev/x $R/flash vfat ro,noatime 0 0" > "$R/mounts-now"
  echo 0 > "$R/rc"; : > "$R/answer"; echo 0 > "$R/press"
}

FAILS=0
ok() { if [ "$1" = 0 ]; then echo "  ok   $2"; else echo "  FAIL $2"; FAILS=$((FAILS + 1)); fi; }
has() { grep -q -- "$2" "$R/$1" 2> /dev/null; }
# the two copies of the anchor, as hades-verity keeps them, and what they say
twice() { echo "$1" | "$HV" put "$R/flash" hades-update-anchor; }
says() { [ "$("$HV" get "$R/flash" hades-update-anchor 2> /dev/null)" = "$1" ]; }

checks() { # the checks, on the init $1
  FAILS=0
  ok $("$BBI" sh -n "$1" > "$T/syntax.log" 2>&1; echo $?) 'the whole init parses with the shell of the initramfs'
  extract "$1" "$FN" || { echo "  FAIL the functions or their paths ($FN)"; return 1; }
  # --- hades_update_incoming
  setup; echo any > "$R/storage/.cache/hades-update/manual-updates"; harness hades_update_incoming
  ok $([ ! -f "$R/calls" ] && has out 'returned 0'; echo $?) 'incoming: with "any" (as in LibreELEC), nothing is asked'
  setup; echo any > "$R/storage/.cache/hades-update/manual-updates"; : > "$R/sb"; harness hades_update_incoming
  ok $(has calls 'check-incoming'; echo $?) 'incoming: with Secure Boot, asked even with "any"'
  setup; echo any > "$R/storage/.cache/hades-update/manual-updates"; : > "$R/sb"; : > "$R/sboff"; harness hades_update_incoming
  ok $([ ! -f "$R/calls" ] && has out 'returned 0'; echo $?) 'incoming: prepared for Secure Boot, and it is off: with "any", as on any other drive'
  setup; : > "$R/off"; harness hades_update_incoming
  ok $([ ! -f "$R/calls" ] && has out 'returned 0'; echo $?) 'incoming: every protection off: nothing is asked'
  setup; rm -f "$R/sysroot$CLIENT"; harness hades_update_incoming
  ok $([ ! -f "$R/calls" ] && has out 'returned 0' && has kmsg 'not checked'; echo $?) \
    'incoming: a system without its client lets it through, and says so'
  setup; harness hades_update_incoming
  ok $(has calls "check-incoming $R/storage/.update/.tmp/incoming $R/storage/.update LibreELEC-Hades-2.0.1-Generic.x86_64.tar"
       echo $?) 'incoming: asked with the copy, the update folder and the name of the update'
  ok $(has seen '^./usr/share/hades/update/channel.conf$' && has seen '^./usr/share/hades/update/release-serial$' &&
       has seen '^./usr/share/hades/update/keys/hades-1.pub$' && has seen '^./usr/share/hades/update/roots/hades-root-1.pub$'
       echo $?) 'incoming: its channel, release serial, keys and root keys copied'
  ok $(! has seen 'evil.pub'; echo $?) 'incoming: a link in its channel folder is not copied (nor what it points to)'
  ok $(has seen "^.$CLIENT\$"; echo $?) 'incoming: its client marked'
  ok $([ ! -e "$R/storage/.update/.tmp/incoming" ]; echo $?) 'incoming: the copy removed after'
  setup linkclient; harness hades_update_incoming
  ok $(! has seen "hades_update.pyc"; echo $?) 'incoming: a client that is a link is not one'
  setup nopython; harness hades_update_incoming
  ok $(! has seen "hades_update.pyc"; echo $?) 'incoming: a client without its Python is not one'
  setup; head -c 100000 /dev/zero | tr '\0' '7' > "$R/update/usr/share/hades/update/release-serial"; harness hades_update_incoming
  ok $([ "$(cat "$R/serial-size" 2> /dev/null | tr -d ' ')" = 65536 ]; echo $?) 'incoming: at most 64 KiB of a file copied'
  setup; printf 'hades_update: warning: the system of the update has no update channel: it would not be offered updates\nhades_update: installed anyway: approved\n' > "$R/answer"
  harness hades_update_incoming
  ok $(has out 'returned 0' && has out '^Warning: the system of the update has no update channel' &&
       has out 'installed as it was approved' && has kmsg 'warning: the system of the update'; echo $?) \
    'incoming: a warning lets it through, said on the screen and in the kernel log'
  setup; echo 1 > "$R/rc"
  printf 'hades_update: problem: the system of the update has no client of the update channel\nhades_update: not installed: the system of the update has no client of the update channel\n' > "$R/answer"
  harness hades_update_incoming
  ok $(has out 'returned 1' && has out '^the system of the update has no client' && has out 'The update was not installed' &&
       has result '^incompatible 0 The update was not installed: the system of the update has no client'; echo $?) \
    'incoming: a refusal stops the update, says why, and leaves the result for Kodi'
  ok $([ ! -e "$R/storage/.update/.tmp/incoming" ]; echo $?) 'incoming: the copy removed after a refusal too'
  setup; chmod 555 "$R/storage/.update/.tmp"; harness hades_update_incoming; chmod 755 "$R/storage/.update/.tmp"
  ok $(has out 'returned 1' && [ ! -f "$R/calls" ] && has out 'its system could not be checked' &&
       has result '^other 0 The update was not installed: its system could not be checked' &&
       has kmsg 'not installed: the system of the update could not be checked'; echo $?) \
    'incoming: no folder for the check: not installed (the check is never skipped), said, and the result for Kodi'
  # --- hades_update_backup
  setup; echo no > "$R/storage/.cache/hades-update/backup-before-update"; harness hades_update_backup
  ok $([ ! -f "$R/calls" ] && has kmsg 'turned off'; echo $?) 'backup: off with "no"'
  setup; echo 'hades_update: a copy of the settings is kept in /storage/.hades-update/backups/x' > "$R/answer"
  harness hades_update_backup
  ok $(has calls "backup $((1000 + 2000 + 16 * 1024 * 1024))\$"; echo $?) \
    'backup: its reserve is what hades_update_flash needs next (KERNEL and SYSTEM of before, 16 MiB)'
  ok $(has out 'stop: done' && has out 'returned 0' && has kmsg 'a copy of the settings is kept'; echo $?) 'backup: made, said'
  ok $([ "$(cat "$R/copies" 2> /dev/null)" = /storage/.hades-update/backups/x ]; echo $?) 'backup: the sum of the copy is kept'
  setup; echo 2 > "$R/rc"; echo 'hades_update: no copy of the settings: the storage needs 12 MB more free space for it' > "$R/answer"
  harness hades_update_backup
  ok $(has out 'stop: not made' && has out 'needs 12 MB' && has out 'The update continues' && has out 'returned 0'; echo $?) \
    'backup: not made, said, and the update goes on'
  setup; rm -rf "$R/storage/.hades-update"; ln -s "$R/tmp" "$R/storage/.hades-update"; harness hades_update_backup
  ok $([ ! -f "$R/calls" ]; echo $?) 'backup: not made through a link'
  # --- hades_update_used
  setup; echo '{}' > "$R/storage/.cache/hades-update/approved-update.json"; echo '{}' > "$R/storage/.hades-update/rollback.json"
  harness hades_update_used
  ok $([ ! -e "$R/storage/.cache/hades-update/approved-update.json" ] && [ ! -e "$R/storage/.hades-update/rollback.json" ]
       echo $?) 'used: the approval and the yes to going back'
  setup; rm -rf "$R/storage/.hades-update"; mkdir -p "$R/other"; echo '{}' > "$R/other/rollback.json"
  ln -s "$R/other" "$R/storage/.hades-update"; harness hades_update_used
  ok $([ -e "$R/other/rollback.json" ]; echo $?) 'used: never through a link'
  # --- hades_update_gate: what lowers the protection waits for a yes at the computer
  local signed="hades_update: $TARN is release 2.0.1 of the update channel of this system, as its signed manifest says"
  local back="hades_update: $TARN is release 1.3.2 of the update channel of this system, as its signed manifest says; going back to an older release, with the yes of the person at the screen"
  local approved="hades_update: $TARN is the update approved on this system (not signed by its update channel)"
  local S=$R/storage/.cache/hades-update
  setup; echo any > "$S/manual-updates"; harness hades_update_gate
  ok $(has asked '^any|$' && has out 'returned 0' && [ ! -f "$R/calls" ] &&
       has kmsg 'allowed at the computer'; echo $?) 'gate: "any" asks for a yes; with it, installed without a check'
  setup; echo any > "$S/manual-updates"; echo 1 > "$R/press"; harness hades_update_gate
  ok $(has out 'returned 1' && [ ! -e "$S/manual-updates" ] && [ ! -f "$R/calls" ] && [ -f "$R/storage/.update/$TARN" ] &&
       has result '^other 0 The update was not installed: nobody allowed it at the computer'; echo $?) \
    'gate: "any" without a yes: not installed, left in the folder, and updates placed by hand are asked about again'
  setup; echo "$signed" > "$R/answer"; harness hades_update_gate
  ok $(has out 'returned 0' && [ ! -f "$R/asked" ] && has calls 'check-update'; echo $?) 'gate: a signed update, nothing asked'
  setup; echo "$approved" > "$R/answer"; echo '{}' > "$S/approved-update.json"; : > "$R/sb"; : > "$R/sboff"; harness hades_update_gate
  ok $(has asked "^approved|$TARN\$" && has out 'returned 0'; echo $?) \
    'gate: prepared for Secure Boot, and it is off: an approved update is installed with a yes, as on any other drive'
  setup; : > "$R/off"; echo "$approved" > "$R/answer"; echo 1 > "$R/press"; echo "not settled" > "$R/unsure"; harness hades_update_gate
  ok $(has out 'returned 0' && [ ! -f "$R/asked" ] && [ ! -f "$R/calls" ] && [ ! -f "$R/result" ] && has kmsg 'every protection is off'; echo $?) \
    'gate: every protection off: installed as in LibreELEC, nothing asked or checked, and the log says so'
  setup; echo "$approved" > "$R/answer"; echo '{}' > "$S/approved-update.json"; harness hades_update_gate
  ok $(has asked "^approved|$TARN\$" &&
       has out 'returned 0' && [ ! -e "$S/approved-update.json" ]; echo $?) \
    'gate: an update approved on the screen asks for a yes, with its name; with it, installed and the approval used'
  setup; echo "$approved" > "$R/answer"; echo '{}' > "$S/approved-update.json"; echo 1 > "$R/press"; harness hades_update_gate
  ok $(has out 'returned 1' && [ ! -e "$S/approved-update.json" ] && [ -f "$R/storage/.update/$TARN" ] &&
       has result '^other 0 The update was not installed: nobody allowed it at the computer'; echo $?) \
    'gate: approved, without a yes: not installed, left in the folder, the approval used'
  setup; echo "$back" > "$R/answer"; echo '{}' > "$R/storage/.hades-update/rollback.json"; echo 1 > "$R/press"
  harness hades_update_gate
  ok $(has asked "^older|$TARN\$" && has out 'returned 1' &&
       [ ! -e "$R/storage/.hades-update/rollback.json" ]; echo $?) \
    'gate: going back asks for a yes, with the release; without it, not installed and the yes used'
  setup; echo "the copy of the trust of the updates in the boot partition could not be read" > "$R/unsure"
  echo "$signed" > "$R/answer"; harness hades_update_gate
  ok $(has out 'returned 1' && [ ! -f "$R/calls" ] && [ -f "$R/storage/.update/$TARN" ] &&
       has result '^other 0 The update was not installed: the copy of the trust'; echo $?) \
    'gate: the trust not settled in this start: not installed, left in the folder, nothing asked'
  setup; : > "$R/sb"; echo "the trust of the updates is a link that cannot be moved aside" > "$R/unsure"; harness hades_update_gate
  ok $(has out 'returned 1' && has result '^other 0 The update was not installed: the trust'; echo $?) \
    'gate: the same with Secure Boot'
  # (a boot partition with only some of the files of Secure Boot: no update, whatever it is)
  setup; mkdir -p "$R/flash/EFI/BOOT"; : > "$R/flash/HADES-SB.CER"; : > "$R/flash/EFI/BOOT/grubx64.efi"
  echo "$signed" > "$R/answer"; harness hades_update_gate
  ok $(has out 'returned 1' && [ ! -f "$R/calls" ] && [ ! -f "$R/asked" ] && [ -f "$R/storage/.update/$TARN" ] &&
       has result '^other 0 The update was not installed: the boot partition has only some of the files of Secure Boot (EFI/BOOT/mmx64.efi missing)'
       echo $?) 'gate: only some of the files of Secure Boot: not installed, nothing asked, left in the folder, the file missing said'
  setup; mkdir -p "$R/flash/EFI/BOOT"; : > "$R/flash/EFI/BOOT/mmx64.efi"; echo "$signed" > "$R/answer"; harness hades_update_gate
  ok $(has out 'returned 1' && [ ! -f "$R/calls" ] &&
       has result '(HADES-SB.CER, EFI/BOOT/grubx64.efi missing)'; echo $?) 'gate: MokManager alone: the same, both missing said'
  setup; mkdir -p "$R/flash/EFI/BOOT"; : > "$R/flash/HADES-SB.CER"; : > "$R/flash/EFI/BOOT/mmx64.efi"
  : > "$R/flash/EFI/BOOT/grubx64.efi"; : > "$R/sb"; harness hades_update_gate
  ok $(has out 'returned 0' && [ ! -f "$R/calls" ] && [ ! -f "$R/result" ]; echo $?) \
    'gate: all three files of Secure Boot: as before (the proof of Secure Boot decides)'
  # --- hades_sb_proof: going back, with Secure Boot too
  setup; : > "$R/sb"; echo "$back" > "$R/answer"; echo '{}' > "$R/storage/.hades-update/rollback.json"; echo 1 > "$R/press"
  harness hades_sb_proof
  ok $(has asked "^older|$TARN\$" && has out 'returned 1' &&
       [ ! -e "$R/storage/.hades-update/rollback.json" ] && has result '^sb-fail: nobody allowed'; echo $?) \
    'Secure Boot: going back asks for a yes, with the release; without it, not installed and the yes used'
  setup; : > "$R/sb"; echo "$signed" > "$R/answer"; harness hades_sb_proof
  ok $(has out 'returned 0' && [ ! -f "$R/asked" ] && has calls 'check-kept'; echo $?) 'Secure Boot: a newer release, nothing asked'
  # --- hades_update_anchor: the policy kept and its copy in the boot partition
  local P=$R/storage/.hades-update/policy.json A=$R/flash/hades-update-anchor.json
  setup; echo P1 > "$P"; echo P1 > "$A"; twice P1; harness hades_update_anchor
  ok $([ ! -f "$R/calls" ] && [ ! -f "$R/mounts" ]; echo $?) 'anchor: the two the same, nothing asked and nothing written'
  setup; echo P1 > "$P"; echo P1 > "$A"; harness hades_update_anchor
  ok $([ ! -f "$R/calls" ] && says P1 && [ -s "$R/flash/hades-update-anchor.2" ] && has flash/hades-update-anchor.json '^P1$' &&
       has mounts 'remount,rw' && has mounts 'remount,ro' && has out '^unsure: $'; echo $?) \
    'anchor: the file of before 3.0 alone: its two copies written, nothing asked'
  setup; echo P1 > "$P"; echo P1 > "$A"; twice P1; echo x > "$R/flash/hades-update-anchor"; harness hades_update_anchor
  ok $([ ! -f "$R/calls" ] && has out '^unsure: $'; echo $?) 'anchor: one copy damaged: the other says it'
  setup; echo P2 > "$P"; twice P1; echo x > "$R/flash/hades-update-anchor"; echo x > "$R/flash/hades-update-anchor.2"
  echo P2 > "$R/anchor-new"; echo 'hades_update: policy 2 anchored in the boot partition' > "$R/answer"; harness hades_update_anchor
  ok $(has out '^unsure: the copy of the trust of the updates in the boot partition cannot be read' && says P2 &&
       has kmsg 'no update is installed in this start'; echo $?) \
    'anchor: both copies damaged: no update in this start, and written again from what the client says'
  harness hades_update_anchor
  ok $(has out '^unsure: $'; echo $?) 'anchor: ... and the next start is settled'
  setup; twice P1; echo x > "$R/flash/hades-update-anchor"; echo x > "$R/flash/hades-update-anchor.2"
  echo 'hades_update: nothing to anchor: no policy kept' > "$R/answer"; harness hades_update_anchor
  ok $(has out '^unsure: the copy of the trust' && [ -z "$(ls "$R/flash")" ]; echo $?) \
    'anchor: both copies damaged and no policy kept: no update in this start, and they are taken away'
  # (a system of before 3.0, which somebody went back to, took policy 3 since; the policy kept was then taken back)
  setup; echo P1 > "$P"; twice P1; echo P3 > "$A"; echo P3 > "$R/anchor-new"
  echo 'hades_update: policy 3 anchored in the boot partition' > "$R/answer"; harness hades_update_anchor
  ok $([ "$(tr '\n' ' ' < "$R/seen-all" 2> /dev/null)" = "P3 P1 " ] && says P3 && has flash/hades-update-anchor.json '^P3$' && has out '^unsure: $'
       echo $?) 'anchor: the file of before 3.0 says something else: the client looks at it first, and then at the two copies'
  setup; echo P2 > "$P"; echo P1 > "$A"; echo P2 > "$R/anchor-new"
  echo 'hades_update: policy 2 anchored in the boot partition' > "$R/answer"; harness hades_update_anchor
  ok $(has calls "anchor $R/tmp/anchor-in $R/tmp/anchor-out\$" && has work-seen "^$R/tmp/hades-anchor\$" && has seen-in '^P1$'
       echo $?) 'anchor: they differ: the client of the system asked, with what the boot partition holds, in a folder in memory'
  ok $(has flash/hades-update-anchor.json '^P2$' && says P2 && has mounts 'remount,rw' && has mounts 'remount,ro' &&
       has kmsg 'policy 2 anchored'; echo $?) 'anchor: the new copy written to the boot partition, writable for that alone, and said'
  ok $([ ! -e "$R/tmp/hades-anchor" ] && [ ! -e "$R/tmp/hades-anchor.log" ] && [ ! -e "$A.new" ] && has out '^unsure: $'
       echo $?) 'anchor: nothing left behind, nothing unsure'
  setup; echo P0 > "$P"; echo P1 > "$A"
  echo 'hades_update: the policy kept was not taken (policy 0 is older than policy 1): policy 1 put back from the boot partition' > "$R/answer"
  harness hades_update_anchor
  ok $(has flash/hades-update-anchor.json '^P1$' && [ ! -f "$R/mounts" ] && has kmsg 'put back'; echo $?) \
    'anchor: no new copy from the client, the boot partition not written'
  # (a link in the place of the folder: moved aside, the folder made again and the policy put back from the boot
  # partition, nothing written where the link points; where it cannot be moved aside, nothing is asked of the client)
  setup; rm -rf "$R/storage/.hades-update"; ln -s "$R/tmp" "$R/storage/.hades-update"; echo P1 > "$A"
  echo 'hades_update: policy 1 put back from the boot partition' > "$R/answer"; harness hades_update_anchor
  ok $([ -d "$R/storage/.hades-update" ] && [ ! -L "$R/storage/.hades-update" ] &&
       [ "$(ls -d "$R"/storage/.hades-update.link-* 2>/dev/null | wc -l)" = 1 ] && [ -L "$(ls -d "$R"/storage/.hades-update.link-*)" ] &&
       has kmsg 'was a link: moved aside to' && has calls "anchor $R/tmp/anchor-in" && has seen-in '^P1$'
       echo $?) 'anchor: a link in the place of the folder moved aside, and the policy put back from the boot partition'
  ok $([ -z "$(ls -A "$R/tmp")" ]; echo $?) 'anchor: never through a link'
  setup; rm -rf "$R/storage/.hades-update"; ln -s "$R/tmp" "$R/storage/.hades-update"; echo P1 > "$A"; chmod 555 "$R/storage"
  harness hades_update_anchor
  chmod 755 "$R/storage"
  ok $([ ! -f "$R/calls" ] && [ -L "$R/storage/.hades-update" ] && [ -z "$(ls -A "$R/tmp")" ] &&
       has kmsg 'is a link that cannot be moved aside' && has out '^unsure: the trust of the updates is a link'; echo $?) \
    'anchor: a link that cannot be moved aside: nothing asked, nothing written, no update installed in this start'
  # (what a program of the storage leaves in the place of the files of before is not read nor written: a policy kept
  # that goes back, the copy of the boot partition put back, and the copy of the boot partition as it was)
  setup; echo P1 > "$P"; echo P2 > "$A"; mkdir -p "$R/storage/.hades-update/.anchor-in"; echo P1 > "$R/storage/.hades-update/.anchor-out"
  echo 'hades_update: the policy kept was not taken (policy 1 is older than policy 2): policy 2 put back from the boot partition' > "$R/answer"
  harness hades_update_anchor
  ok $(has seen-in '^P2$' && has flash/hades-update-anchor.json '^P2$' && [ ! -f "$R/mounts" ] && has out '^unsure: $'
       echo $?) 'anchor: what is left in the storage in the place of the files of before is not used'
  setup; echo P2 > "$P"; echo P1 > "$A"; chmod 000 "$A"; harness hades_update_anchor; chmod 644 "$A"
  ok $(has out '^unsure: the copy of the trust of the updates in the boot partition cannot be read' && [ ! -s "$R/seen-in" ] &&
       has kmsg 'no update is installed in this start'; echo $?) 'anchor: a copy that cannot be read: not taken for one, no update in this start'
  setup; echo P1 > "$P"; echo P2 > "$A"; echo 1 > "$R/rc"
  echo 'hades_update: the policy could not be anchored: [Errno 28] No space left on device' > "$R/answer"
  harness hades_update_anchor
  ok $(has out '^unsure: the trust of the updates could not be checked' && has kmsg 'No space left on device' &&
       has flash/hades-update-anchor.json '^P2$' && [ ! -f "$R/mounts" ]; echo $?) \
    'anchor: the client fails (the policy not put back): said, no update in this start, the boot partition not written'
  setup; echo P2 > "$P"; echo P1 > "$A"; echo P2 > "$R/anchor-new"; chmod 555 "$R/flash"
  echo 'hades_update: policy 2 anchored in the boot partition' > "$R/answer"; harness hades_update_anchor; chmod 755 "$R/flash"
  ok $(has flash/hades-update-anchor.json '^P1$' && has kmsg 'could not be written to the boot partition' && ! has kmsg 'anchored' &&
       has out '^unsure: $'; echo $?) 'anchor: the boot partition not written: said so, never said anchored'
  setup; echo yes > "$R/live"; echo P2 > "$P"; echo P1 > "$A"; harness hades_update_anchor
  ok $([ ! -f "$R/calls" ]; echo $?) 'anchor: not in a Live start'
  # (a policy kept that is a link to a copy with the bytes of the copy of the boot partition: the client, which reads no
  # link, would trust the keys of the image; so it is not taken for the same, and the client puts the policy back)
  setup; echo P1 > "$R/storage/.hades-update/copy"; ln -s copy "$P"; echo P1 > "$A"
  echo 'hades_update: the policy kept was not taken (the policy kept cannot be read): policy 1 put back from the boot partition' > "$R/answer"
  harness hades_update_anchor
  ok $(has calls "anchor $R/tmp/anchor-in $R/tmp/anchor-out\$" && has seen-in '^P1$' && has kmsg 'put back' &&
       has out '^unsure: $'; echo $?) 'anchor: a policy kept that is a link to a copy of the same bytes: the client of the system asked'
  setup; echo P1 > "$P"; echo P1 > "$A"; chmod 000 "$P" "$A"; harness hades_update_anchor; chmod 644 "$P" "$A"
  ok $(has out '^unsure: the copy of the trust of the updates in the boot partition cannot be read'
       echo $?) 'anchor: two that cannot be read are not taken for the same: no update in this start'
  # --- hades_update_folder: a link in the place of the update folder
  setup; rm -rf "$R/storage/.update"; mkdir -p "$R/other/fotos"; : > "$R/other/$TARN"; : > "$R/other/fotos/a.jpg"
  ln -s "$R/other" "$R/storage/.update"; harness hades_update_folder
  ok $(has out 'returned 1' && [ -f "$R/other/fotos/a.jpg" ] && [ -f "$R/other/$TARN" ] &&
       has result '^other 0 The update was not installed: the update folder (.*) is a link to another folder'; echo $?) \
    'folder: a link in the place of the update folder: refused, nothing removed through it, said'
  setup; harness hades_update_folder
  ok $(has out 'returned 0' && [ ! -f "$R/result" ]; echo $?) 'folder: a folder of its own: as before'
  # --- hades_update_take: only what the archive brings
  local U=$R/storage/.update X=$R/storage/.update/.tmp/LibreELEC-Hades-2.0.1-Generic.x86_64/target
  setup; mkdir -p "$X"; echo new-k > "$X/KERNEL"; echo new-k5 > "$X/KERNEL.md5"; echo new-s > "$X/SYSTEM"
  echo old-k > "$U/KERNEL"; echo old-s > "$U/SYSTEM"; echo old-s5 > "$U/SYSTEM.md5"; harness hades_update_take
  ok $(has out 'returned 0' && has storage/.update/KERNEL '^new-k$' && has storage/.update/KERNEL.md5 '^new-k5$' &&
       has storage/.update/SYSTEM '^new-s$' && [ ! -e "$U/SYSTEM.md5" ]; echo $?) \
    'take: KERNEL and SYSTEM of the archive, and no .md5 of before that it does not bring'
  setup; mkdir -p "$X" "$U/SYSTEM/x"; echo new-k > "$X/KERNEL"; echo new-s > "$X/SYSTEM"; harness hades_update_take
  ok $(has out 'returned 1'; echo $?) 'take: a SYSTEM of before that cannot be removed stops the update'
  setup; mkdir -p "$U/.tmp/LibreELEC-Hades-2.0.1-Generic.x86_64/other"; echo old-k > "$U/KERNEL"; echo old-s > "$U/SYSTEM"
  harness hades_update_take
  ok $(has out 'returned 1' && [ ! -e "$U/KERNEL" ] && [ ! -e "$U/SYSTEM" ]; echo $?) \
    'take: a move that fails stops the update, and no KERNEL or SYSTEM of before is left to be taken for it'
  # --- do_cleanup: what the update left in its folder, and nothing else of it
  local n gone=0
  local LEFT="other.tar x.img.gz y.img KERNEL KERNEL.md5 SYSTEM SYSTEM.md5 KERNEL.check.md5 SYSTEM.check.md5
              @KERNEL_NAME@ @KERNEL_NAME@.md5 @KERNEL_NAME@.check.md5 hades-manifest.json hades-manifest.json.sig
              hades-releases.json hades-releases.json.sig hades-manifest.json.part hades-manifest.json.sig.part
              hades-releases.json.part hades-releases.json.sig.part .nocheck .nocompat"
  setup; mkdir -p "$U/fotos"; : > "$U/fotos/a.jpg"; echo mine > "$U/notes.txt"; : > "$U/$TARN.sha256"
  : > "$U/SYSTEM.old"; : > "$U/.hidden"; : > "$U/.tmp/x"
  for n in $LEFT; do : > "$U/$n"; done
  harness do_cleanup
  for n in $LEFT $TARN .tmp; do [ -e "$U/$n" ] && gone=1; done
  ok $(has out 'returned 0' && [ $gone = 0 ]; echo $?) \
    'cleanup: every update, KERNEL and SYSTEM with their md5 files, the proofs of the channel, .tmp, .nocheck and .nocompat removed'
  ok $([ "$(cd "$U" && ls -A | tr '\n' ' ')" = ".hidden $TARN.sha256 SYSTEM.old fotos notes.txt " ] &&
       [ -f "$U/fotos/a.jpg" ] && has storage/.update/notes.txt '^mine$'; echo $?) \
    'cleanup: nothing else of the update folder removed'
  setup; mkdir -p "$X/more"; echo new-k > "$X/KERNEL"; echo new-s > "$X/SYSTEM"; : > "$X/KERNEL.md5"; : > "$X/SYSTEM.md5"
  : > "$X/extra.bin"; : > "$X/more/f"; : > "$X/$(printf 'odd\nnotes.txt')"; echo mine > "$U/notes.txt"
  harness hades_update_take
  ok $(has out 'returned 0' && [ -f "$U/extra.bin" ] && has storage/.update/.tmp/taken '^extra.bin$' &&
       has storage/.update/.tmp/taken '^more$' && ! has storage/.update/.tmp/taken 'notes.txt'; echo $?) \
    'take: the names that the archive brings kept for the cleanup, and none with a line break'
  harness do_cleanup
  ok $([ ! -e "$U/extra.bin" ] && [ ! -e "$U/more" ] && has storage/.update/notes.txt '^mine$'; echo $?) \
    'cleanup: what the archive brought removed; a name of the folder within a name of it with a line break kept'
  ok $(awk '/^for BOOT_STEP in/ {on = 1} on && /^    hide_from_usb \\$/ {h = NR} on && /^    hades_update_anchor \\$/ {a = NR}
            on && /^    check_update \\$/ {c = NR} END {exit !(h && a && c && h < a && a < c)}' "$1"; echo $?) \
    'anchor: a boot step once the disks are hidden, before check_update'
  # --- where check_update calls them
  local body
  body=$(awk '/^check_update\(\) \{$/ {on = 1} on {print NR": "$0} on && /^}$/ {exit}' "$1")
  local comp inc sb bk all
  comp=$(echo "$body" | grep -m1 'check_is_compatible "\$UPDATE_FILENAME"' | cut -d: -f1)
  inc=$(echo "$body" | grep -m1 '^[0-9]*:   if ! hades_update_incoming; then$' | cut -d: -f1)
  sb=$(echo "$body" | grep -m1 'if ! hades_sb_update; then' | cut -d: -f1)
  bk=$(echo "$body" | grep -m1 '^[0-9]*:   if ! hades_update_backup; then$' | cut -d: -f1)
  all=$(echo "$body" | grep -m1 '# all ok, update' | cut -d: -f1)
  ok $([ -n "$comp" ] && [ -n "$inc" ] && [ -n "$sb" ] && [ "$comp" -lt "$inc" ] && [ "$inc" -lt "$sb" ]; echo $?) \
    'check_update: the system of the update checked after check_is_compatible, before the signing for Secure Boot'
  ok $([ -n "$bk" ] && [ -n "$all" ] && [ "$sb" -lt "$bk" ] && [ "$bk" -lt "$all" ]; echo $?) \
    'check_update: the copy of the settings just before the boot partition is written'
  local fo dc tk
  fo=$(echo "$body" | grep -m1 '^[0-9]*:   if ! hades_update_folder; then$' | cut -d: -f1)
  dc=$(echo "$body" | grep -m1 'do_cleanup' | cut -d: -f1)
  ok $([ -n "$fo" ] && [ -n "$dc" ] && [ "$fo" -lt "$dc" ]; echo $?) \
    'check_update: an update folder that is a link refused before anything is removed from it'
  tk=$(echo "$body" | grep -m1 '^[0-9]*:     if \[ "\${TARRESULT}" -eq "0" \] && ! hades_update_take; then$' | cut -d: -f1)
  ok $([ -n "$tk" ] && ! echo "$body" | grep -q 'mv \$UPDATE_DIR/\.tmp/\*/target/\*'; echo $?) \
    'check_update: KERNEL and SYSTEM taken from the archive only by hades_update_take, whose failure stops the update'
  ok $(awk '/^hades_update_gate\(\) \{$/ {on = 1} on && /^    hades_update_used$/ {f = 1} on && /^}$/ {exit} END {exit !f}' "$1"
       echo $?) 'gate: the approval and the yes used once it lets the update through'
  ok $(awk '/^hades_sb_proof\(\) \{$/ {on = 1} on && /^    hades_update_used$/ {f = 1} on && /^}$/ {exit} END {exit !f}' "$1"
       echo $?) 'Secure Boot: the yes used once the proof holds'
  return $FAILS
}

echo "== the init"
checks "$INIT"; rc=$?
[ $rc = 0 ] && echo "INIT PASSED" || echo "INIT FAILED ($rc checks)"
# mutations: <name>|<sed program on the init>
N=0; CAUGHT=0
while IFS='|' read -r m prog; do
  [ -n "$m" ] || continue
  N=$((N + 1))
  sed -e "$prog" "$INIT" > "$T/init.$m"
  if cmp -s "$T/init.$m" "$INIT"; then echo "mutation $m (its text is no longer in the init) NOT caught"; continue; fi
  if checks "$T/init.$m" > "$T/mut.log" 2>&1; then
    echo "mutation $m ($prog) NOT caught"
  else
    CAUGHT=$((CAUGHT + 1)); echo "mutation $m ($(grep -m1 'FAIL' "$T/mut.log" | sed 's/^ *//')) caught"
  fi
done << 'MUT'
M1|s/\[ -f "\$f" \] .* dd if=/[ -f "$f" ] \&\& dd if=/
M2|/^  hades_update_result incompatible 0 "The update was not installed/{n;s/^  return 1$/  return 0/}
M3|s/^  if ! hades_sb_on .* = any \]; then$/  if false; then/
M4|s/reserve=\$(( OLD_KERNEL + OLD_SYSTEM + 16 \* 1024 \* 1024 ))/reserve=$(( OLD_KERNEL + OLD_SYSTEM ))/
M5|s/^  \[ -L "\$HADES_UPDATE_TRUST" \] || rm -f "\$HADES_UPDATE_TRUST\/rollback.json"$/  :/
M6|s/\/backup-before-update" 2>\/dev\/null)" = no \]/\/backup-before-update" 2>\/dev\/null)" = never ]/
M7|s/^  if ! hades_update_backup; then$/  if false; then/
M8|s/^  if ! hades_update_incoming; then$/  if false; then/
M9|s/bs=65536 count=1/bs=65536 count=4/
M10|s/^  \[ -L "\$HADES_UPDATE_TRUST" \] || rm -f/  rm -f/
M11|s/\[ ! -L "\/update\$HADES_UPDATE_CLIENT" \]/true/
M12|s/^    if hades_confirm any; then$/    if true || hades_confirm any; then/
M13|s/^    rm -f "\$HADES_UPDATE_STATE\/manual-updates"$/    :/
M14|s/^      if ! hades_confirm "\$what" .*; then$/      if false; then/
M15|s/^    elif grep -q '^hades_update: \.\* is the update approved on this system' "\$log"; then$/    elif false; then/
M16|s/^       ! hades_confirm older /       false \&\& ! hades_confirm older /
M17|s/^    if mv "\$HADES_UPDATE_TRUST" "\$q"; then$/    if false; then/
M18|/^    hades_update_anchor \\$/d
M19|s/^  if \[ -f "\$kept" \] \&\& \[ ! -L "\$kept" \] \&\& /  if false \&\& [ ! -L "$kept" ] \&\& /
M20|/^hades_update_anchor() {$/,/^}$/s/^  \[ "\$LIVE" = "yes" \] \&\& return 0$/  :/
M21|/^hades_update_anchor() {$/,/^}$/s/^  if \[ -L "\$HADES_UPDATE_TRUST" \]; then$/  if false; then/
M22|/^hades_update_anchor() {$/,/^}$/s/^    HADES_SB_WORK=\$dir$/    :/
M23|/^hades_anchor_read() {$/,/^}$/s/^    \*) rm -f "\$1"; return 2 ;;$/    *) return 1 ;;/
M24|s/ anchor \/tmp\/anchor-in \/tmp\/anchor-out ||$/ anchor \/tmp\/anchor-in \/tmp\/anchor-out || true ||/
M25|/^hades_anchor_keep() {$/,/^}$/s/^  \[ .* \]$/  true/
M26|/^hades_update_gate() {$/,/^}$/s/^  if \[ -n "\$HADES_UPDATE_UNSURE" \] \&\& ! hades_off; then$/  if false; then/
M27|s/^      HADES_UPDATE_UNSURE="the trust of the updates is a link that cannot be moved aside"$/      :/
M28|s/^  if \[ -f "\$kept" \] \&\& \[ ! -L "\$kept" \] \&\& /  if [ -f "$kept" ] \&\& /
M29|/^hades_anchor_read() {$/,/^}$/s/ \&\& \[ "\$(md5sum <"\$1")" = "\$(md5sum <"\$HADES_UPDATE_ANCHOR")" \] \&\& return 0$/; return 0/
M30|s/^  if \[ -n "\$what" \]; then$/  if false; then/
M31|/^hades_sb_missing() {$/,/^}$/s/^  \[ -n "\$have" \] \&\& echo "\$missing"$/  :/
M32|s/^  if ! mkdir -p "\$dir\/\$ch\/keys" "\$dir\/\$ch\/roots"; then$/  mkdir -p "$dir\/$ch\/keys" "$dir\/$ch\/roots"; if false; then/
M33|s/^  if ! hades_update_folder; then$/  if false; then/
M34|/^hades_update_folder() {$/,/^}$/s/^  \[ -L "\$UPDATE_ROOT" \] || return 0$/  return 0/
M35|/^hades_update_take() {$/,/^}$/s/^  rm -f /  : rm -f /
M36|/^hades_update_take() {$/,/^}$/s/^    mv \(.*\) >\/dev\/null 2>&1$/    { mv \1 >\/dev\/null 2>\&1; true; }/
M37|s/^  hades_update_leftovers$/  rm -rf $UPDATE_ROOT\/.tmp $UPDATE_ROOT\/[0-9a-zA-Z]* $UPDATE_ROOT\/.nocheck $UPDATE_ROOT\/.nocompat/
M38|/^    hades_update_taken \&\&$/d
M39|s/^      \*"\$nl"\*) continue ;;$/      *"$nl"*) ;;/
M40|s/^  if \[ -f "\$UPDATE_ROOT\/.tmp\/taken" \]; then$/  if false; then/
M41|s/ "\$UPDATE_ROOT"\/\*\.img\.gz//
M42|s/ "\$UPDATE_SYSTEM" "@KERNEL_NAME@"; do$/ "$UPDATE_SYSTEM"; do/
M43|s/^    rm -f "\$UPDATE_ROOT\/\$n" "\$UPDATE_ROOT\/\$n\.part" 2>\/dev\/null$/    :/
M44|s/^    for q in \/tmp\/hades-anchor-in.old \/tmp\/hades-anchor-in; do$/    for q in \/tmp\/hades-anchor-in; do/
M45|s/^    hades_flash_open hades-verity drop \/flash hades-update-anchor$/    :/
M46|s/ || hades_anchor_keep \/tmp\/hades-anchor-in$/ || :/
M47|s/^  hades_flash_open hades-verity put \/flash hades-update-anchor .*$/  :/
M48|s/^  \[ -z "\$why" \] || HADES_UPDATE_UNSURE=.*$/  :/
M49|/^hades_update_gate() {$/,/^}$/s/^  if hades_off; then$/  if false; then/
M50|/^hades_update_incoming() {$/,/^}$/s/^  if hades_off; then$/  if false; then/
M51|/^hades_update_gate() {$/,/^}$/s/^  hades_sb_on \&\& return 0$/  hades_sb_installed \&\& return 0/
M52|/^hades_update_incoming() {$/,/^}$/s/^  if ! hades_sb_on /  if ! hades_sb_installed /
M53|/^    hades_copies_keep /d
MUT
echo "$CAUGHT of $N mutations caught"
[ $rc = 0 ] && [ $CAUGHT = $N ] && exit 0
exit 1
