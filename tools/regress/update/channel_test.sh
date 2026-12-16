#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of the root keys of the update channel in the image (packages/sysutils/hades-update-channel): the root keys,
# kept off line, sign only the policy of the channel (the release keys, the lowest release that may be installed, the
# releases revoked).
#   - scripts/check-roots.sh takes whole root keys with their proofs (one, two), and refuses none, an empty folder, a
#     key of the list of test keys, a key that is a release key too, the same key twice, a key without its proof or a
#     proof without its key, a proof by another key, a proof over the message of a release key's proof, a file that
#     is not a root key, and, with the publisher's pinned keys, root keys other than the pinned ones (or none pinned);
#   - scripts/check-keys.sh still takes the release keys of the tree with a pinned file that has root lines too;
#   - test-keys.txt holds the test keys a to e (SHA-256 of "LibreELEC Hades update channel: test key <name>"), which
#     the tests of the update channel sign with;
#   - makeinstall_target of package.mk: without a root key the build stops, unless HADES_UPDATE_NO_ROOT=yes (a build
#     for tests: no root key in the image); with root keys, they are checked and installed (not their proofs), also
#     with HADES_UPDATE_NO_ROOT=yes; a test key as a root key stops it; HADES_UPDATE_CHANNEL=no installs nothing, as
#     before.
# Keys are made here with the openssl of the host (3.0 or newer); the private ones never leave the test's folder.
# Usage: channel_test.sh <the package folder of the tree>
# Each check prints "ok: ..." or "FAIL: ..."; the last line is "ALL PASSED" or "FAILED: <n> checks". Exit 0 only when
# every check passes.
set -u
export LC_ALL=C
PKG=${1:-}
[ -f "$PKG/package.mk" ] || { echo "usage: $0 <the package folder of hades-update-channel>"; exit 2; }
W=$(mktemp -d); trap 'rm -rf -- "$W"' EXIT
FAILS=0
check() { if [ "$1" = 0 ]; then echo "ok: $2"; else echo "FAIL: $2${3:+: $3}"; FAILS=$((FAILS + 1)); fi; }

# keys: <name> -> $W/k/<name>.pem and the line "ed25519 <base64>" in $W/k/<name>.pub
mkdir -p "$W/k"
key() { openssl genpkey -algorithm ed25519 -out "$W/k/$1.pem" 2> /dev/null && publine "$1"; }
publine() { echo "ed25519 $(openssl pkey -in "$W/k/$1.pem" -pubout -outform DER | tail -c 32 | base64 -w0)" > "$W/k/$1.pub"; }
test_key() { # the private key of the test key <letter>, from its seed
  python3 -I -c 'import hashlib, sys; open(sys.argv[2], "wb").write(bytes.fromhex("302e020100300506032b657004220420")
    + hashlib.sha256(b"LibreELEC Hades update channel: test key " + sys.argv[1].encode()).digest())' "$1" "$W/k/t$1.der"
  openssl pkey -inform DER -in "$W/k/t$1.der" -out "$W/k/t$1.pem" 2> /dev/null && publine "t$1"
}
proof() { # <key> <message> -> one line of base64
  printf '%s\n' "$2" > "$W/msg"
  openssl pkeyutl -sign -rawin -inkey "$W/k/$1.pem" -in "$W/msg" | base64 -w0
}
for n in r1 r2 x1; do key $n || { echo "no Ed25519 keys from the openssl of the host"; exit 2; }; done
for l in a b c d e; do test_key $l || { echo "no test key $l"; exit 2; }; done

# ---- test-keys.txt
for l in a b c d e; do
  grep -v -E '^[[:space:]]*(#|$)' "$PKG/test-keys.txt" 2> /dev/null | grep -q -x -F "$(cat "$W/k/t$l.pub")"
  check $? "test-keys.txt: the test key $l is in it"
done

# ---- check-roots.sh
R=$PKG/scripts/check-roots.sh
[ -f "$R" ]; check $? 'check-roots.sh is in the package'
roots() { # <folder> <name>=<key>[:<proof key>[:<message>]] ...: a folder of root keys
  local d=$W/$1 a n k p m
  rm -rf -- "$d"; mkdir -p "$d"; shift
  for a in "$@"; do
    n=${a%%=*}; a=${a#*=}; k=${a%%:*}; a=${a#"$k"}; a=${a#:}
    p=${a%%:*}; [ -n "$p" ] || p=$k; m=${a#"$p"}; m=${m#:}; [ -n "$m" ] || m=hades-update-root-proof-1
    [ "$k" = - ] || cp "$W/k/$k.pub" "$d/$n.pub"
    [ "$p" = - ] || proof "$p" "$m" > "$d/$n.proof"
  done
}
runr() { # <roots folder> [<pinned>]: check-roots.sh against the keys of the tree; its output in $W/out
  OPENSSL=openssl bash "$R" "$W/$1" "$PKG/keys" "$PKG/test-keys.txt" ${2:+"$2"} > "$W/out" 2>&1
}
refused() { # <roots folder> <text of its refusal> [<pinned>]
  runr "$1" ${3:-}; local rc=$?
  [ $rc != 0 ] && grep -q -F -- "$2" "$W/out"
}
roots ok1 hades-root-1=r1;               runr ok1; check $? 'check-roots: one root key and its proof' "$(tail -n 2 "$W/out")"
grep -q -x 'check-roots: OK (1)' "$W/out"; check $? 'check-roots: says how many'
roots ok2 hades-root-1=r1 hades-root-2=r2; runr ok2; check $? 'check-roots: two root keys' "$(tail -n 2 "$W/out")"
refused none 'no root keys'; check $? 'check-roots: no folder, refused' "$(cat "$W/out")"
roots empty;                             refused empty 'no root key in'; check $? 'check-roots: an empty folder, refused' "$(cat "$W/out")"
roots test hades-root-1=te;              refused test 'is a TEST key'; check $? 'check-roots: a test key, refused' "$(cat "$W/out")"
grep -v -E '^[[:space:]]*(#|$)' "$PKG/keys/hades-1.pub" > "$W/k/rel.pub"
roots rel hades-root-1=rel:x1;           refused rel 'is a release key'; check $? 'check-roots: a release key as a root key, refused' "$(cat "$W/out")"
roots twice hades-root-1=r1 hades-root-2=r1; refused twice 'the same key'; check $? 'check-roots: the same key twice, refused' "$(cat "$W/out")"
roots noproof hades-root-1=r1:-;         refused noproof 'has no proof'; check $? 'check-roots: a key without its proof, refused' "$(cat "$W/out")"
roots nokey hades-root-1=-:r1;           refused nokey 'has no key'; check $? 'check-roots: a proof without its key, refused' "$(cat "$W/out")"
roots other hades-root-1=r1:r2;          refused other 'does not hold'; check $? 'check-roots: a proof by another key, refused' "$(cat "$W/out")"
roots keymsg hades-root-1=r1:r1:hades-update-key-proof-1; refused keymsg 'does not hold'
check $? "check-roots: a proof over the message of a release key's proof, refused" "$(cat "$W/out")"
roots extra hades-root-1=r1; echo x > "$W/extra/README"; refused extra 'files that are not root keys'
check $? 'check-roots: a file that is not a root key, refused' "$(cat "$W/out")"
roots five hades-root-5=r1;              refused five 'files that are not root keys'; check $? 'check-roots: a fifth root key (hades-root-5), refused' "$(cat "$W/out")"
# pinned: the release key lines, then the root key lines
{ grep -v -E '^[[:space:]]*(#|$)' "$PKG/keys/hades-1.pub"; grep -v -E '^[[:space:]]*(#|$)' "$PKG/keys/hades-2.pub"
  echo "root $(cat "$W/k/r1.pub")"; } > "$W/pinned"
runr ok1 "$W/pinned"; check $? 'check-roots: the pinned root key' "$(cat "$W/out")"
grep -q -x 'check-roots: the root keys are the pinned ones' "$W/out"; check $? 'check-roots: says it compared them'
refused ok2 'not the pinned ones' "$W/pinned"; check $? 'check-roots: a root key more than the pinned ones, refused' "$(cat "$W/out")"
head -n 2 "$W/pinned" > "$W/pinned-noroot"
refused ok1 'not the pinned ones' "$W/pinned-noroot"; check $? 'check-roots: no root key pinned, refused' "$(cat "$W/out")"
# ---- check-keys.sh with that pinned file
OPENSSL=openssl bash "$PKG/scripts/check-keys.sh" "$PKG/keys" "$PKG/test-keys.txt" "$W/pinned" > "$W/out" 2>&1
check $? 'check-keys: the release keys of the tree, with a pinned file that has root lines' "$(cat "$W/out")"

# ---- makeinstall_target of package.mk
mkdir -p "$W/tc/bin"; ln -s "$(command -v openssl)" "$W/tc/bin/openssl"
# (each copy starts without root keys, whether the tree has its own or not: each check puts the ones it needs)
pkgcopy() { rm -rf -- "$W/pkg-$1"; cp -a "$PKG" "$W/pkg-$1"; rm -rf -- "$W/pkg-$1/roots"; }
pkg_install() { # <package copy> <environment>...: makeinstall_target into $W/inst; its output in $W/out
  rm -rf -- "$W/inst"; mkdir -p "$W/inst"
  ( PKG_DIR=$W/pkg-$1; shift
    export BUILDER_NAME=Hades BUILDER_VERSION=2.0 TOOLCHAIN=$W/tc INSTALL=$W/inst
    unset HADES_UPDATE_NO_ROOT HADES_UPDATE_CHANNEL HADES_CHANNEL_PINNED
    for a in "$@"; do export "${a?}"; done
    die() { echo "DIE: $*"; exit 1; }
    . "$PKG_DIR/package.mk"
    makeinstall_target ) > "$W/out" 2>&1
}
U=$W/inst/usr/share/hades/update
pkgcopy plain; rm -rf -- "$W/pkg-plain/roots"
pkg_install plain; rc=$?
[ $rc != 0 ] && grep -q '^DIE: hades-update-channel: the root keys' "$W/out" && [ ! -e "$U/channel.conf" ]
check $? 'package: no root key, the build stops' "$(cat "$W/out")"
pkg_install plain HADES_UPDATE_NO_ROOT=yes; rc=$?
[ $rc = 0 ] && [ -f "$U/keys/hades-1.pub" ] && [ -f "$U/release-serial" ] && [ ! -e "$U/roots" ] &&
  grep -q 'HADES_UPDATE_NO_ROOT=yes: no root key in this image' "$W/out"
check $? 'package: HADES_UPDATE_NO_ROOT=yes, the channel without root keys, and it says so' "$(cat "$W/out")"
pkgcopy roots; roots r hades-root-1=r1; cp -a "$W/r" "$W/pkg-roots/roots"
pkg_install roots; rc=$?
[ $rc = 0 ] && [ "$(ls "$U/roots")" = hades-root-1.pub ] && cmp -s "$U/roots/hades-root-1.pub" "$W/k/r1.pub" &&
  [ "$(stat -c %a "$U/roots/hades-root-1.pub")" = 644 ] && [ "$(cat "$U/release-serial")" = 2000099 ]
check $? 'package: the root key installed (its proof not), 0644' "$(cat "$W/out"; ls -l "$U/roots" 2>&1)"
pkg_install roots HADES_UPDATE_NO_ROOT=yes; rc=$?
[ $rc = 0 ] && [ -f "$U/roots/hades-root-1.pub" ] && grep -q 'check-roots: OK' "$W/out"
check $? 'package: root keys there and HADES_UPDATE_NO_ROOT=yes, still checked and installed' "$(cat "$W/out")"
pkgcopy testroot; roots tr hades-root-1=te; cp -a "$W/tr" "$W/pkg-testroot/roots"
pkg_install testroot; rc=$?
[ $rc != 0 ] && grep -q 'is a TEST key' "$W/out" && grep -q '^DIE: ' "$W/out"
check $? 'package: a test key as the root key, the build stops' "$(cat "$W/out")"
# the root keys of the tree itself, once the root key of LibreELEC Hades is in it
if [ -d "$PKG/roots" ]; then
  pkgcopy tree; cp -a "$PKG/roots" "$W/pkg-tree/roots"
  pkg_install tree; rc=$?
  [ $rc = 0 ] && grep -q '^check-roots: OK' "$W/out" &&
    [ "$(cd "$U/roots" && ls)" = "$(cd "$PKG/roots" && ls -- *.pub)" ] && [ -z "$(cd "$U/roots" && ls -- *.proof 2> /dev/null)" ]
  check $? "package: the tree's own root keys, checked and installed (not their proofs)" "$(cat "$W/out"; ls -l "$U/roots" 2>&1)"
fi
pkg_install plain HADES_UPDATE_CHANNEL=no; rc=$?
[ $rc = 0 ] && [ ! -e "$U" ]; check $? 'package: HADES_UPDATE_CHANNEL=no, no channel (as before)' "$(cat "$W/out")"

[ $FAILS = 0 ] && echo 'ALL PASSED' || echo "FAILED: $FAILS checks"
[ $FAILS = 0 ]
