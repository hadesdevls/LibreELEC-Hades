#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of turning the computer on over the network (3.0): wake-on-lan of packages/network/ethtool/scripts, which
# udev runs for each wired adapter (udev.d/99-wakeup-eth.rules) and the LibreELEC settings add-on when a choice changes.
# Without a choice every adapter must end as the rule before it left it (wakeup enabled, "ethtool -s ethN wol g"). The
# script runs with the busybox of a system, its paths moved into a folder (the choice, /sys/class/net) and a stand-in for
# ethtool that keeps the flags of each adapter in a file and prints them as ethtool 7.2 does (common.c, dump_wol(),
# netlink/permaddr.c). Also: the rule and the recipe name the same file.
#
# Usage: wake_on_lan_test.sh <busybox> <wake-on-lan> <99-wakeup-eth.rules> <package.mk of ethtool>
# Then each of its mutations (a copy of a file with one rule taken out) must fail at least one check: "mutation Mn
# caught". Exit 0 when every check passes and every mutation is caught, 1 otherwise, 2 when the test could not run.
set -u
BBI=${1:-}; WOL=${2:-}; RULES=${3:-}; MK=${4:-}
[ -x "$BBI" ] && [ -f "$WOL" ] && [ -f "$RULES" ] && [ -f "$MK" ] ||
  { echo "usage: $0 <busybox> <wake-on-lan> <99-wakeup-eth.rules> <package.mk>"; exit 2; }
T=$(mktemp -d) && [ -n "$T" ] && [ -d "$T" ] || exit 2
trap 'rm -rf -- "${T:?}"' EXIT
mkdir -p "$T/bb"
for a in $($BBI --list); do ln -s "$BBI" "$T/bb/$a"; done
# eth<n>: the files of <computer>/nic: <n>.can and <n>.is (the flags), <n>.made (the address it was made with, or none),
# <n>.stuck (it takes no change)
cat > "$T/ethtool" <<TOOL
#!$T/bb/sh
export PATH=$T/bb
N=\$(cat $T/computer)/nic
echo "\$*" >> \$N/calls
case "\$1" in
  -P) if [ -f \$N/\$2.made ]; then echo "Permanent address: \$(cat \$N/\$2.made)"; else echo "Permanent address: not set"; fi ;;
  -s) [ "\$3" = wol ] || exit 1
      if [ ! -f \$N/\$2.can ] || [ -f \$N/\$2.stuck ]; then
        echo "netlink error: Operation not supported" >&2; exit 75; fi
      echo \$4 > \$N/\$2.is ;;
  *)  echo "Settings for \$1:"; echo "	Supported ports: [ TP	 MII ]"
      if [ -f \$N/\$1.can ]; then echo "	Supports Wake-on: \$(cat \$N/\$1.can)"; echo "	Wake-on: \$(cat \$N/\$1.is)"; fi
      echo "	Link detected: yes" ;;
esac
TOOL
chmod +x "$T/ethtool"

ok=0; bad=0
check() { # <what> <got> <expected>
  if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok:   $1"
  else bad=$((bad + 1)); echo "FAIL $1: got [$2], expected [$3]"; fi
}

A0=00:11:22:33:44:55; A1=00:11:22:AA:BB:CC
# another computer, in a folder of its own ($C), after a start: eth0 (made with an address), eth1 (its letters in
# capitals), eth2 (no Wake-on-LAN), eth3 (a USB adapter without an address of its own), eth4 (only on a change of the link)
computer() {
  C=$(mktemp -d "$T/computer.XXXXXX") || exit 2
  echo "$C" > "$T/computer"
  mkdir -p "$C/nic" "$C/net/wlan0" "$C/net/lo"
  local n
  for n in 0 1 2 3 4; do
    mkdir -p "$C/card$n/power" "$C/net/eth$n"
    ln -s "$C/card$n" "$C/net/eth$n/device"
    echo disabled > "$C/card$n/power/wakeup"
    echo "00:11:22:33:44:5$((5 + n))" > "$C/net/eth$n/address"
    [ $n = 2 ] && continue
    echo pumbg > "$C/nic/eth$n.can"; echo d > "$C/nic/eth$n.is"
  done
  echo $A0 > "$C/nic/eth0.made"; echo $A1 > "$C/nic/eth1.made"; echo p > "$C/nic/eth4.can"
}
run() {
  env -i PATH="$T/bb" HADES_WOL_CHOICE="$C/cache/hades-wake-on-lan" HADES_SYS_NET="$C/net" HADES_ETHTOOL="$T/ethtool" \
    "$T/bb/sh" "$WOL" "$@" > "$C/out" 2>&1
  echo $? > "$C/status"
}
start() { local n; for n in 0 1 2 3 4; do run device eth$n; done; }
state() { # of each adapter: the flags and power/wakeup
  local n
  for n in 0 1 2 3 4; do printf '%s/%s ' "$(cat "$C/nic/eth$n.is" 2>/dev/null || echo -)" "$(cat "$C/card$n/power/wakeup")"; done
}
E=enabled; D=disabled

suite() {
  computer; start
  check "1 no choice: every adapter as before, g and enabled" "$(state)" "g/$E g/$E -/$E g/$E g/$E "
  check "2 no choice: ethtool -s ethN wol g for each one, nothing written" \
    "$(grep -c -x -- '-s eth[0-4] wol g' "$C/nic/calls")|$(ls "$C/cache" 2>/dev/null)" "5|"
  computer; start; echo d > "$C/nic/eth1.is"
  run list
  check "3 the list: those with a magic packet, the address in use, what they say now" "$(cat "$C/status")|$(tr '\n' ';' < "$C/out")" \
    "0|eth0 00:11:22:33:44:55 on;eth1 00:11:22:33:44:56 off;eth3 00:11:22:33:44:58 on;"
  # one of them off, kept for the next start by the address it was made with, though the names change places
  computer; start
  run set eth1 off
  check "4 off: set now, the others not touched, one line in the choice" \
    "$(cat "$C/status")|$(state)|$(cat "$C/cache/hades-wake-on-lan")|$(ls "$C/cache")" \
    "0|g/$E d/$D -/$E g/$E g/$E |off 00:11:22:aa:bb:cc|hades-wake-on-lan"
  local keep; keep=$(cat "$C/cache/hades-wake-on-lan")
  computer; echo $A1 > "$C/nic/eth0.made"; echo $A0 > "$C/nic/eth1.made"
  mkdir -p "$C/cache"; echo "$keep" > "$C/cache/hades-wake-on-lan"; start
  check "5 the next start, eth0 and eth1 changed places: the same adapter is off" "$(state)" "d/$D g/$E -/$E g/$E g/$E "
  # the choice as a person could write it
  computer; mkdir -p "$C/cache"; printf 'OFF 00:11:22:33:44:55\r\noff 00:11:22:33:44:5\n' > "$C/cache/hades-wake-on-lan"; start
  check "6 a choice with capitals and a line end of Windows; part of an address is none" "$(state)" "d/$D g/$E -/$E g/$E g/$E "
  printf 'off 00:11:22:33:44:555\n' > "$C/cache/hades-wake-on-lan"; run device eth0
  check "7 a line that only begins as that of the adapter: on" "$(cat "$C/nic/eth0.is")" g
  run set eth1 off; run set eth0 off; run set eth0 off
  check "8 the choice of the others stays, no line twice" "$(sort "$C/cache/hades-wake-on-lan" | tr '\n' ';')" \
    "off 00:11:22:33:44:55;off 00:11:22:33:44:555;off 00:11:22:aa:bb:cc;"
  run set eth0 on
  check "9 on again: its line goes away, set now" "$(cat "$C/status")|$(state)|$(tr '\n' ';' < "$C/cache/hades-wake-on-lan")" \
    "0|g/$E d/$D -/$E g/$E g/$E |off 00:11:22:33:44:555;off 00:11:22:aa:bb:cc;"
  computer; start; run set eth3 off
  check "10 an adapter without an address of its own: by the name of its device" "$(cat "$C/status")|$(cat "$C/cache/hades-wake-on-lan")" "0|off card3"
  run set eth3 on
  check "11 the last one on again: no file" "$(cat "$C/status")|$(ls "$C/cache")|$(state)" "0||g/$E g/$E -/$E g/$E g/$E "
  # what can go wrong
  computer; start; : > "$C/nic/eth0.stuck"; run set eth0 off
  check "12 the adapter takes no change: kept, said, status 4" \
    "$(cat "$C/status")|$(cat "$C/cache/hades-wake-on-lan")|$(grep -c 'the adapter says on$' "$C/out")" "4|off $A0|1"
  computer; start; : > "$C/cache"; run set eth0 off
  check "13 the choice cannot be kept: status 3, the adapter as it was" "$(cat "$C/status")|$(state)" "3|g/$E g/$E -/$E g/$E g/$E "
  local a
  computer; start; run set eth0 maybe; a=$(cat "$C/status"); run set eth9 off; a="$a $(cat "$C/status")"; run; a="$a $(cat "$C/status")"
  run device eth9
  check "14 what is not asked for: status 2, nothing kept; an adapter that is gone when udev runs: nothing" "$a $(cat "$C/status")|$(ls "$C/cache" 2>/dev/null)" "2 2 2 0|"
  # the rule, the recipe
  local inst; inst=$(sed -n 's#^  chmod 0755 \${INSTALL}\(/usr/lib/hades-ethtool/wake-on-lan\)$#\1#p' "$MK")
  check "15 the rule runs what the recipe installs, for add and change of eth*, and nothing else" \
    "$(grep -v '^#' "$RULES" | grep . | tr '\n' ';')|$(grep -c '^  cp \${PKG_DIR}/scripts/wake-on-lan \${INSTALL}/usr/lib/hades-ethtool$' "$MK")" \
    "ACTION!=\"add|change\", GOTO=\"end\";SUBSYSTEM!=\"net\", GOTO=\"end\";ENV{INTERFACE}!=\"eth*\", GOTO=\"end\";RUN+=\"$inst device \$env{INTERFACE}\";LABEL=\"end\";|1"
  check "16 ethtool by its whole path, where its recipe puts it" "$(grep -c '^ETHTOOL="\${HADES_ETHTOOL:-/usr/sbin/ethtool}"$' "$WOL")" 1
}

suite
echo "wake-on-lan: $ok checks passed, $bad failed"
total=$bad

mutate() { # <name> <file variable: WOL RULES MK> <sed expression>
  local name=$1 var=$2 expr=$3 keep f b
  keep=${!var}; f=$T/mut-$name; cp "$keep" "$f"
  sed -i "$expr" "$f"
  if cmp -s "$f" "$keep"; then echo "MUTATION $name NOT APPLIED"; total=$((total + 1)); return; fi
  printf -v "$var" '%s' "$f"; ok=0; bad=0
  suite > "$T/mut.log" 2>&1
  b=$bad; printf -v "$var" '%s' "$keep"
  if [ $b -gt 0 ]; then echo "mutation $name caught ($b checks failed: $(grep '^FAIL' "$T/mut.log" | cut -c6-60 | tr '\n' ';'))"; else echo "MUTATION $name SURVIVED"; total=$((total + 1)); fi
  JUDGED=$((JUDGED + 1))
}
JUDGED=0
mutate M1 WOL 's/echo off; else echo on; fi$/echo on; else echo off; fi/'
mutate M2 WOL 's/^  made=.*/  made=/'
mutate M3 WOL 's/ | grep -q -i -x -F / | grep -q -i -F /'
mutate M4 WOL 's/^    { others "\$id"; /    { /'
mutate M5 WOL 's/^    \[ "\$state" = "\$3" \] || exit 4$/    :/'
mutate M6 WOL 's/^      exit 3$/      :/; s/ || exit 3$//'
mutate M7 WOL 's/^  \[ -e "\$NET\/\$1\/device\/power\/wakeup" \] \&\& .*/  :/'
mutate M8 WOL 's/^    { others "\$id"; \[ "\$3" = off \]/    { others "$id"; [ "$3" = never ]/'
mutate M9 WOL 's/case "\$can" in \*g\*)/case "$can" in *)/'
mutate M10 RULES 's/ device \$env{INTERFACE}/ set $env{INTERFACE} on/'
[ $JUDGED = 10 ] || { echo "FAIL only $JUDGED of 10 mutations were judged"; total=$((total + 1)); }
[ $total = 0 ] && { echo "WAKE-ON-LAN TEST PASSED"; exit 0; }
echo "WAKE-ON-LAN TEST FAILED"; exit 1
