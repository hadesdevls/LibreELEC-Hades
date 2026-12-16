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
#   - where check_update calls them: after check_is_compatible and before the signing for Secure Boot, and just before
#     the boot partition is written; hades_update_used after the gate and after the proof of Secure Boot.
# The functions are taken from the init (each from "<name>() {" to its first "}" alone) with their absolute paths
# (/update, /sysroot, /tmp) moved under a folder of the test; hades_in_sysroot, StartProgress, StopProgress,
# hades_update_say, hades_update_result and hades_sb_installed are stand-ins.
# Usage: init_test.sh <busybox> <init>
# Then each of its mutations (a copy of the init with one rule taken out) must fail at least one check: "mutation Mn
# caught". Exit 0 when every check passes and every mutation is caught, 1 otherwise, 2 when the test could not run.
set -u
export LC_ALL=C
BBI=${1:-}; INIT=${2:-}
[ -x "$BBI" ] && [ -f "$INIT" ] || { echo "usage: $0 <busybox> <init>"; exit 2; }
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
mkdir -p "$T/bb"
for a in $("$BBI" --list); do ln -s "$BBI" "$T/bb/$a"; done
R=$T/root
CLIENT=/usr/share/kodi/addons/service.libreelec.settings/resources/lib/hades_update.pyc

# the functions of the init under test ($1) into $2, their absolute paths under $R; 1 when one is missing or a path of the
# computer is left
extract() {
  local fn
  for fn in hades_update_used hades_update_incoming hades_update_backup; do
    awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$1"
  done | sed -e 's|\${f#/update}|${f#$R/update}|g' -e 's|/update/|$R/update/|g' -e 's|"/update\$|"$R/update$|g' \
             -e 's|/sysroot/|$R/sysroot/|g' -e 's|"/sysroot\$|"$R/sysroot$|g' -e 's|/tmp/|$R/tmp/|g' > "$2"
  grep -q '^hades_update_used() {$' "$2" && grep -q '^hades_update_incoming() {$' "$2" &&
    grep -q '^hades_update_backup() {$' "$2" || return 1
  ! grep -E '(^|[^R])/(update|sysroot|tmp)[/$"]' "$2" | grep -v '^ *#' | grep -q .
}

FN=$T/functions.sh
harness() { # the call, run by the busybox sh with nothing but the busybox on PATH
  cat > "$T/run.sh" << EOF
R=$R
HADES_UPDATE_STATE=\$R/storage/.cache/hades-update
HADES_UPDATE_TRUST=\$R/storage/.hades-update
HADES_UPDATE_CLIENT=$CLIENT
UPDATE_ROOT=\$R/storage/.update
UPDATE_FILENAME=\$UPDATE_ROOT/LibreELEC-Hades-2.0.1-Generic.x86_64.tar
OLD_KERNEL=1000
OLD_SYSTEM=2000
StartProgress() { echo "progress: \$*"; }
StopProgress() { echo "stop: \$*"; }
hades_update_say() { echo "\$1" >> \$R/kmsg; }
hades_update_result() { echo "\$1 \$2 \$3" >> \$R/result; }
hades_sb_installed() { [ -f \$R/sb ]; }
hades_in_sysroot() {
  local out=\$1
  shift
  echo "\$*" >> \$R/calls
  if [ -d "\$UPDATE_ROOT/.tmp/incoming" ]; then
    (cd "\$UPDATE_ROOT/.tmp/incoming" && /usr/bin/find . | /usr/bin/sort) > \$R/seen
    /usr/bin/wc -c < "\$UPDATE_ROOT/.tmp/incoming/usr/share/hades/update/release-serial" > \$R/serial-size 2>/dev/null
  fi
  cat \$R/answer >> "\$out"
  return \$(cat \$R/rc)
}
. $FN
$1
echo "returned \$?"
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
  echo 0 > "$R/rc"; : > "$R/answer"
}

FAILS=0
ok() { if [ "$1" = 0 ]; then echo "  ok   $2"; else echo "  FAIL $2"; FAILS=$((FAILS + 1)); fi; }
has() { grep -q -- "$2" "$R/$1" 2> /dev/null; }

checks() { # the checks, on the init $1
  FAILS=0
  ok $("$BBI" sh -n "$1" > "$T/syntax.log" 2>&1; echo $?) 'the whole init parses with the shell of the initramfs'
  extract "$1" "$FN" || { echo "  FAIL the functions or their paths ($FN)"; return 1; }
  # --- hades_update_incoming
  setup; echo any > "$R/storage/.cache/hades-update/manual-updates"; harness hades_update_incoming
  ok $([ ! -f "$R/calls" ] && has out 'returned 0'; echo $?) 'incoming: with "any" (as in LibreELEC), nothing is asked'
  setup; echo any > "$R/storage/.cache/hades-update/manual-updates"; : > "$R/sb"; harness hades_update_incoming
  ok $(has calls 'check-incoming'; echo $?) 'incoming: with Secure Boot, asked even with "any"'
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
  # --- hades_update_backup
  setup; echo no > "$R/storage/.cache/hades-update/backup-before-update"; harness hades_update_backup
  ok $([ ! -f "$R/calls" ] && has kmsg 'turned off'; echo $?) 'backup: off with "no"'
  setup; echo 'hades_update: a copy of the settings is kept in /storage/.hades-update/backups/x' > "$R/answer"
  harness hades_update_backup
  ok $(has calls "backup $((1000 + 2000 + 16 * 1024 * 1024))\$"; echo $?) \
    'backup: its reserve is what hades_update_flash needs next (KERNEL and SYSTEM of before, 16 MiB)'
  ok $(has out 'stop: done' && has out 'returned 0' && has kmsg 'a copy of the settings is kept'; echo $?) 'backup: made, said'
  setup; echo 2 > "$R/rc"; echo 'hades_update: no copy of the settings: the storage needs 12 MB more free space for it' > "$R/answer"
  harness hades_update_backup
  ok $(has out 'stop: not made' && has out 'needs 12 MB' && has out 'The update goes on' && has out 'returned 0'; echo $?) \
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
  # --- where check_update calls them
  local body
  body=$(awk '/^check_update\(\) \{$/ {on = 1} on {print NR": "$0} on && /^}$/ {exit}' "$1")
  local comp inc sb bk all
  comp=$(echo "$body" | grep -m1 'check_is_compatible "\$UPDATE_FILENAME"' | cut -d: -f1)
  inc=$(echo "$body" | grep -m1 '^[0-9]*:   if ! hades_update_incoming; then$' | cut -d: -f1)
  sb=$(echo "$body" | grep -m1 'if ! hades_sb_update; then' | cut -d: -f1)
  bk=$(echo "$body" | grep -m1 '^[0-9]*:   hades_update_backup$' | cut -d: -f1)
  all=$(echo "$body" | grep -m1 '# all ok, update' | cut -d: -f1)
  ok $([ -n "$comp" ] && [ -n "$inc" ] && [ -n "$sb" ] && [ "$comp" -lt "$inc" ] && [ "$inc" -lt "$sb" ]; echo $?) \
    'check_update: the system of the update checked after check_is_compatible, before the signing for Secure Boot'
  ok $([ -n "$bk" ] && [ -n "$all" ] && [ "$sb" -lt "$bk" ] && [ "$bk" -lt "$all" ]; echo $?) \
    'check_update: the copy of the settings just before the boot partition is written'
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
M3|s/^  if ! hades_sb_installed .* = any \]; then$/  if false; then/
M4|s/reserve=\$(( OLD_KERNEL + OLD_SYSTEM + 16 \* 1024 \* 1024 ))/reserve=$(( OLD_KERNEL + OLD_SYSTEM ))/
M5|s/^  \[ -L "\$HADES_UPDATE_TRUST" \] || rm -f "\$HADES_UPDATE_TRUST\/rollback.json"$/  :/
M6|s/\/backup-before-update" 2>\/dev\/null)" = no \]/\/backup-before-update" 2>\/dev\/null)" = never ]/
M7|/^  hades_update_backup$/d
M8|s/^  if ! hades_update_incoming; then$/  if false; then/
M9|s/bs=65536 count=1/bs=65536 count=4/
M10|s/^  \[ -L "\$HADES_UPDATE_TRUST" \] || rm -f/  rm -f/
M11|s/\[ ! -L "\/update\$HADES_UPDATE_CLIENT" \]/true/
MUT
echo "$CAUGHT of $N mutations caught"
[ $rc = 0 ] && [ $CAUGHT = $N ] && exit 0
exit 1
