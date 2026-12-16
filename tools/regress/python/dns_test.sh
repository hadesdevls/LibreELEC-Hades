#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# dns_test.sh <python> <work folder> <ipv6 off|on|only> <python without the patch, or -> [quick]: run inside
# "unshare -rnm" (a network and a mount namespace of its own, as an unprivileged user): a dummy link with 10.77.0.2/24,
# IPv6 turned off on it as ConnMan turns it off (disable_ipv6), or on with 2001:db8:77::2/64, or a network of IPv6
# alone (2001:db8:77::2/64 and no IPv4 address but the loopback's, so no route to 10.77.0.2); /etc/resolv.conf naming
# 127.0.0.1 alone, /etc/hosts as LibreELEC writes it, "hosts: files dns", glibc's own address order (no gai.conf),
# each bound over the host's file in this mount namespace only; dns_servers.py with the host's Python, and dns_test.py
# with <python>. Its exit status is dns_test.py's.
set -u
PY=$1 W=$2 V6=$3 PLAIN=$4 MODE=${5:-}
H=$(cd "$(dirname "$0")" && pwd)
ip link set lo up && ip link add d0 type dummy && ip link set d0 up ||
  { echo "FAIL: the network of the namespace"; exit 1; }
ADDR4=-
if [ "$V6" != only ]; then
  ip addr add 10.77.0.2/24 dev d0 || { echo "FAIL: no IPv4 address"; exit 1; }
  ADDR4=10.77.0.2
fi
if [ "$V6" = off ]; then
  echo 1 > /proc/sys/net/ipv6/conf/d0/disable_ipv6 || { echo "FAIL: IPv6 not turned off"; exit 1; }
  ADDR6=-
else
  ip -6 addr add 2001:db8:77::2/64 dev d0 nodad || { echo "FAIL: no IPv6 address"; exit 1; }
  ADDR6=2001:db8:77::2
fi
printf 'nameserver 127.0.0.1\n' > "$W/resolv.conf"
printf '127.0.0.1 localhost\n::1 localhost ip6-localhost ip6-loopback\n' > "$W/hosts"
printf 'hosts: files dns\n' > "$W/nsswitch.conf"
for f in resolv.conf hosts nsswitch.conf; do
  mount --bind "$W/$f" "/etc/$f" || { echo "FAIL: /etc/$f not bound"; exit 1; }
done
if [ -e /etc/gai.conf ]; then mount --bind /dev/null /etc/gai.conf || { echo "FAIL: /etc/gai.conf"; exit 1; }; fi
ip -brief addr
: > "$W/queries.log"
rm -f "$W/ready"
python3 -I -B "$H/dns_servers.py" "$W/ready" "$W/queries.log" "$ADDR4" "$ADDR6" &
SRV=$!
for _ in $(seq 100); do [ -f "$W/ready" ] && break; sleep 0.1; done
[ -f "$W/ready" ] || { echo "FAIL: the DNS server did not start"; kill $SRV; exit 1; }
"$PY" -I -B "$H/dns_test.py" "$V6" "$W/queries.log" "$PLAIN" $MODE
RC=$?
kill $SRV
exit $RC
