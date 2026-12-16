#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Hades: the root keys of the update channel, checked before an image carries them (package.mk) and before a
# release is published. A root key is kept off line (on paper) and signs only the policy of the channel
# (hades-policy.json: the keys that sign each release, the lowest release that may be installed, the releases
# revoked); the client of the update channel (hades_update.py) takes a policy only when a root key that the
# system trusts signs it. In <roots>: hades-root-<n>.pub (n from 1 to 4), each one line "ed25519 <the 32 bytes of
# the public key, base64>" (lines that start with # are comments), and hades-root-<n>.proof, the signature
# (Ed25519, base64, one line) of the key over "hades-update-root-proof-1" and a new line: it shows that the key is
# a whole one and that its private half exists and is held. Nothing else is in <roots>.
# Refused: no root key; a key without its proof, or a proof without its key; a key that is malformed or whose
# proof does not hold; the same key twice; a key that is one of the release keys of <keys> (hades-1.pub,
# hades-2.pub: a policy could not tell the two apart); a key of <test keys>.
# With <pinned> (the key lines that the publisher pinned, kept outside the tree), its lines "root ed25519 <key>"
# have to be exactly the root keys, in the order of their numbers: a root key changed in the tree alone stops the
# build.
# Usage: check-roots.sh <roots> <keys> <test keys> [<pinned>]   (OPENSSL: the openssl that checks the proofs)
set -u
R=${1:-}
K=${2:-}
T=${3:-}
PIN=${4:-}
O=${OPENSSL:-openssl}
fail() {
  echo "check-roots: $*" >&2
  exit 1
}
keyline() { # the one line of a .pub that is not a comment
  grep -v -E '^[[:space:]]*(#|$)' "$1"
}
[ -f "$T" ] || fail "no list of test keys ($T)"
[ -d "$K" ] || fail "no release keys ($K)"
[ -d "$R" ] || fail "no root keys ($R): the root key of the update channel of LibreELEC Hades is not in the tree. A build for tests can be made without one: HADES_UPDATE_NO_ROOT=yes"
other=$(ls -A "$R" | grep -v -x -E 'hades-root-[1-4]\.(pub|proof)')
[ -z "$other" ] || fail "in $R, files that are not root keys: $(echo $other)"
W=$(mktemp -d) || fail "no temporary folder"
trap 'rm -rf "$W"' EXIT
printf 'hades-update-root-proof-1\n' >"$W/proof.msg"
release=""
for n in 1 2; do
  [ -f "$K/hades-$n.pub" ] && release="$release$(keyline "$K/hades-$n.pub" | awk '{print $2}')
"
done
seen=""
lines_found=""
count=0
for n in 1 2 3 4; do
  pub=$R/hades-root-$n.pub
  proof=$R/hades-root-$n.proof
  [ -f "$pub" ] || [ -f "$proof" ] || continue
  [ -f "$pub" ] || fail "$proof has no key ($pub)"
  [ -f "$proof" ] || fail "$pub has no proof ($proof)"
  lines=$(keyline "$pub" | grep -c .)
  [ "$lines" = 1 ] || fail "$pub: $lines lines that are not comments (one: ed25519 <key>)"
  read -r kind b64 more <<<"$(keyline "$pub")"
  [ "$kind" = ed25519 ] && [ -z "$more" ] || fail "$pub: not \"ed25519 <key>\""
  [[ $b64 =~ ^[A-Za-z0-9+/]{43}=$ ]] || fail "$pub: the key is not 32 bytes in base64"
  [ "$(printf '%s' "$b64" | base64 -d 2>/dev/null | wc -c)" = 32 ] || fail "$pub: the key is not 32 bytes in base64"
  if grep -v -E '^[[:space:]]*(#|$)' "$T" | grep -q -x -F "ed25519 $b64"; then
    fail "$pub is a TEST key (in $(basename "$T")): its private half is public, so an image never trusts it"
  fi
  if printf '%s' "$release" | grep -q -x -F "$b64"; then
    fail "$pub is a release key of $K too: a root key is another key, kept off line"
  fi
  if printf '%s' "$seen" | grep -q -x -F "$b64"; then
    fail "$pub is the same key as another root key"
  fi
  seen="$seen$b64
"
  lines_found="${lines_found}root $kind $b64
"
  # (the key as OpenSSL reads it: the 12 bytes that say "Ed25519 public key" are 16 characters of base64)
  printf -- '-----BEGIN PUBLIC KEY-----\nMCowBQYDK2VwAyEA%s\n-----END PUBLIC KEY-----\n' "$b64" >"$W/key.pem"
  s=$(keyline "$proof")
  [[ $s =~ ^[A-Za-z0-9+/]{86}==$ ]] || fail "$proof: not one line of 64 bytes in base64"
  printf '%s' "$s" | base64 -d >"$W/proof.sig" 2>/dev/null
  [ "$(wc -c <"$W/proof.sig")" = 64 ] || fail "$proof: not 64 bytes"
  "$O" pkeyutl -verify -rawin -pubin -inkey "$W/key.pem" -in "$W/proof.msg" -sigfile "$W/proof.sig" >/dev/null 2>&1 ||
    fail "$proof does not hold for $pub: the key is not whole, or it is not the one that signed its proof"
  echo "check-roots: hades-root-$n.pub: ed25519 ${b64:0:12}..., its proof holds"
  count=$((count + 1))
done
[ "$count" -gt 0 ] || fail "no root key in $R (hades-root-1.pub and its proof)"
if [ -n "$PIN" ]; then
  [ -f "$PIN" ] || fail "no pinned keys ($PIN)"
  [ "$(printf '%s' "$lines_found")" = "$(grep -E '^root[[:space:]]' "$PIN")" ] ||
    fail "the root keys of the tree are not the pinned ones of $PIN (its lines \"root ed25519 <key>\", in their order): a root key changed in the tree alone is never trusted"
  echo "check-roots: the root keys are the pinned ones"
fi
echo "check-roots: OK ($count)"
