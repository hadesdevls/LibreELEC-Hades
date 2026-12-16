#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of the firewall of the image: packages/network/iptables/scripts/iptables_helper, run INSIDE the system tree
# of an image (its busybox, its iptables-nft and its rules in /etc/iptables) in a user, network and mount namespace of
# its own, without privilege (the rules go into that namespace's own netfilter, which nothing else uses). Each case
# starts from no rules at all, as a start of the system does, and reads what each family has afterwards
# (iptables -S and ip6tables -S) and the exit status of the helper:
#   home, public, none     the rules of the mode, both families, exit 0; none: no filter, exit 0
#   custom v4 only         rules.v4 for IPv4; IPv6, which has no file, the rules of a home network, exit 0
#   custom v6 refused      rules.v4 for IPv4; IPv6, whose file iptables-restore refuses, the rules of a home network,
#                          and exit 1 (the service shows that it failed)
#   custom both refused    after the mode none: both families the rules of a home network, exit 1
#   nothing loads          the rules of a home network not there either: both families drop what comes in but the
#                          answers to their own traffic, exit 1
# And the unit: iptables.service is ordered before connman.service.
#
# Usage: firewall_test.sh <system tree of an image> <iptables_helper> <iptables.service>
# One line per check, "  ok   ..." or "  FAIL ...", and "FIREWALL: <n> checks passed, <f> failed". Exit 0 when every
# check passes, 1 when one fails, 2 when it could not run.
set -u
export LC_ALL=C
SYS=${1:-}; HELPER=${2:-}; UNIT=${3:-}
[ -x "$SYS/usr/sbin/xtables-nft-multi" ] && [ -f "$SYS/etc/iptables/home.v4" ] && [ -f "$HELPER" ] && [ -f "$UNIT" ] ||
  { echo "usage: $0 <system tree> <iptables_helper> <iptables.service>"; exit 2; }
for d in dev proc storage run tmp; do [ -d "$SYS/$d" ] || { echo "the tree has no /$d"; exit 2; }; done
W=$(mktemp -d); trap 'rm -rf -- "$W"' EXIT
mkdir -p "$W/st/test" "$W/st/out" "$W/root"
cp "$HELPER" "$W/st/test/iptables_helper"
# (the same helper, its rules of a home network in a place where there are none)
sed 's|^HOME_RULES=.*|HOME_RULES="/storage/nohome.v"|' "$HELPER" > "$W/st/test/iptables_helper_nohome"
cat > "$W/st/custom-good.v4" <<'R'
*filter
:INPUT DROP [0:0]
:FORWARD DROP [0:0]
:OUTPUT ACCEPT [0:0]
:custom-v4 - [0:0]
-A INPUT -i lo -j ACCEPT
-A INPUT -j custom-v4
COMMIT
R
printf '*filter\n:INPUT DROP [0:0]\n-A INPUT -j no-such-chain\nCOMMIT\n' > "$W/st/custom-bad.v4"
printf '*filter\n:INPUT DROP [0:0]\n-A INPUT -p no-such-protocol -j ACCEPT\nCOMMIT\n' > "$W/st/custom-bad.v6"
cat > "$W/st/run.sh" <<'R'
#!/bin/sh
# Inside the image: each case from no rules at all
O=/storage/out
reset() { nft flush ruleset; }
run() { # <case> <helper> <RULES> [<rules.v4> [<rules.v6>]]
  reset
  rm -rf /storage/.config/iptables; mkdir -p /storage/.config/iptables
  [ -n "${4:-}" ] && cp "/storage/$4" /storage/.config/iptables/rules.v4
  [ -n "${5:-}" ] && cp "/storage/$5" /storage/.config/iptables/rules.v6
  [ "$1" = custom-both-refused ] && { RULES=none sh /storage/test/$2 enable > /dev/null 2>&1; }
  RULES=$3 sh /storage/test/$2 enable > $O/$1.err 2>&1
  echo $? > $O/$1.rc
  iptables -S > $O/$1.v4 2>&1
  ip6tables -S > $O/$1.v6 2>&1
}
run home iptables_helper home
run public iptables_helper public
run none iptables_helper none
run custom-v4-only iptables_helper custom custom-good.v4
run custom-v6-refused iptables_helper custom custom-good.v4 custom-bad.v6
run custom-both-refused iptables_helper custom custom-bad.v4 custom-bad.v6
run nothing-loads iptables_helper_nohome custom custom-bad.v4 custom-bad.v6
echo done > $O/done
R
timeout 120 unshare --user --map-root-user --net --mount bash -c '
  set -e
  SYS=$1; W=$2
  mount --rbind "$SYS" "$W/root"
  mount --rbind /dev "$W/root/dev"
  mount --rbind /proc "$W/root/proc"
  mount --bind "$W/st" "$W/root/storage"
  mount -t tmpfs tmpfs "$W/root/run"
  mount -t tmpfs tmpfs "$W/root/tmp"
  mount -o remount,bind,ro "$W/root"
  exec chroot "$W/root" /bin/sh /storage/run.sh
' bash "$SYS" "$W" > "$W/inside.log" 2>&1
[ -f "$W/st/out/done" ] || { echo "the run inside the image did not end:"; tail -n 5 "$W/inside.log"; exit 2; }

O=$W/st/out PASS=0 FAILS=0
check() { if [ "$2" = 0 ]; then echo "  ok   $1"; PASS=$((PASS + 1)); else echo "  FAIL $1"; FAILS=$((FAILS + 1)); fi; }
rc() { cat "$O/$1.rc"; }
# <case> <4|6>: what the family has, in a word: home (the rules of a home network), public, custom (rules.v4 of the
# test), minimal (the filter that needs no file), open (no filter), or other
kind() {
  local f=$O/$1.v$2
  if grep -q -- '^-P INPUT ACCEPT$' "$f" && ! grep -q -- '^-A ' "$f"; then echo open
  elif grep -q -- '^-N custom-v4$' "$f"; then echo custom
  elif grep -q -- '^-N private-subnets$' "$f" && grep -q -- '^-P INPUT DROP$' "$f"; then echo home
  elif grep -q -- '^-N DOCKER-USER$' "$f" && grep -q -- '^-P INPUT DROP$' "$f"; then echo public
  elif grep -q -- '^-P INPUT DROP$' "$f" && [ "$(grep -c -- '^-A INPUT' "$f")" = 2 ] && grep -q -- '^-A INPUT -i lo -j ACCEPT$' "$f"; then echo minimal
  else echo other; fi
}
case_is() { # <case> <exit> <IPv4> <IPv6> <what it is>
  local got="exit $(rc "$1"), IPv4 $(kind "$1" 4), IPv6 $(kind "$1" 6)" want="exit $2, IPv4 $3, IPv6 $4"
  [ "$got" = "$want" ]; check "$1: $5 ($got)" $?
}
echo "iptables_helper: $HELPER"
case_is home 0 home home "the rules of a home network"
case_is public 0 public public "the rules of a public network"
case_is none 0 open open "no filter, as chosen"
case_is custom-v4-only 0 custom home "rules.v4 only: IPv6 gets the rules of a home network"
case_is custom-v6-refused 1 custom home "rules.v6 refused: IPv6 gets the rules of a home network, and the service fails"
case_is custom-both-refused 1 home home "after none, both files refused: the rules of a home network, and the service fails"
case_is nothing-loads 1 minimal minimal "nothing loads: a filter that needs no file, and the service fails"
grep -q 'IPv6 gets the rules of a home network' "$O/custom-v4-only.err" && grep -q 'could not be loaded' "$O/custom-v6-refused.err"
check "the journal says why a family got other rules" $?
sed -n '/^\[Unit\]/,/^\[/p' "$UNIT" | grep -q '^Before=.*connman\.service'
check "iptables.service is ordered before connman.service" $?
echo "FIREWALL: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
