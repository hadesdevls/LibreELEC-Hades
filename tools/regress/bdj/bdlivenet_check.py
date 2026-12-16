#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""bdlivenet_check.py <C side's log> <Java side's log> <hades-bdj-net@.service>: BD-Live's table of the addresses that
are not the Internet is one table in its three places, and the proofs of the service's walls prove each range of it.
  - the rule of bdlive_net.c (bdlivenet_test.c) and of org.videolan.NetAddress (BdliveNetSweep.java) refuse the same
    addresses (in blocks of 256: every range is a /24 or wider);
  - the IPAddressDeny= of the unit (its IPv4 ranges) are those same addresses, and it refuses all of IPv6 (::/0), as
    the C rule does;
  - each range of the unit holds exactly one of the addresses that hades-bdj-netwall sends to (one for each range of
    bdlive_net.c), and each of these is refused by both rules and held by a range of the unit;
  - the address that it must reach (BDLIVE_PROBE_INTERNET) is allowed by both rules and held by no range of the unit.
One line per check, "ok ..." or "FAIL ..." (a failed line of either side is a failed check too); the last line is
"ALL PASSED: n of n" or "FAILED: k of n" (status 1).
"""
import ipaddress
import re
import sys

C_LOG, J_LOG, UNIT = sys.argv[1:4]
checks = fails = 0


def check(ok, text):
    global checks, fails
    checks += 1
    if not ok:
        fails += 1
    print(('ok ' if ok else 'FAIL ') + text)


def lines(path):
    try:
        return open(path, errors='replace').read().splitlines()
    except OSError:
        return []


def ip(s):
    return int(ipaddress.IPv4Address(s))


def runs(log, tag):
    return [tuple(ip(x) for x in l.split()[1].split('-')) for l in log if l.startswith(tag + ' ')]


def merge(intervals):
    out = []
    for a, b in sorted(intervals):
        if out and a <= out[-1][1] + 1:
            out[-1] = (out[-1][0], max(out[-1][1], b))
        else:
            out.append((a, b))
    return out


def text(rs):
    return ', '.join('%s-%s' % (ipaddress.IPv4Address(a), ipaddress.IPv4Address(b)) for a, b in rs) or 'none'


c, j = lines(C_LOG), lines(J_LOG)
for side, log, done in (('C', c, 'C-DONE'), ('Java', j, 'J-DONE')):
    d = [l for l in log if l.startswith(done + ' ')]
    check(bool(d), '%s side finished: %s' % (side, d[-1] if d else (log[-1] if log else 'no output')))
    for l in log:
        if l.startswith('FAIL'):
            check(False, '%s side: %s' % (side, l))

# the unit's IPAddressDeny= (systemd: an empty assignment empties the list)
deny4, deny6, odd = [], [], []
for l in lines(UNIT):
    m = re.match(r'^IPAddressDeny=(.*)$', l.strip())
    if not m:
        continue
    if not m.group(1).strip():
        deny4, deny6 = [], []
        continue
    for v in m.group(1).split():
        try:
            n = ipaddress.ip_network(v, strict=True)
        except ValueError:
            odd.append(v)
            continue
        (deny4 if n.version == 4 else deny6).append(n)
check(not odd, 'every IPAddressDeny= of the unit is an address range%s' % (': not %s' % ' '.join(odd) if odd else ''))
narrow = [str(n) for n in deny4 if n.prefixlen > 24]
check(not narrow, 'no range of the unit is narrower than a block of 256%s' % (': %s' % ' '.join(narrow) if narrow else ''))

cr, jr = runs(c, 'C-BLOCKS'), runs(j, 'J-BLOCKS')
ur = merge((int(n.network_address), int(n.broadcast_address)) for n in deny4)
check(cr == jr, 'bdlive_net.c and NetAddress.java refuse the same addresses: %s' % (
    text(cr) if cr == jr else 'C %s; Java %s' % (text(cr), text(jr))))
check(cr == ur, 'the IPv4 ranges of IPAddressDeny= are the addresses that bdlive_net.c refuses%s' % (
    '' if cr == ur else ': unit %s; C %s' % (text(ur), text(cr))))
v6 = [l.split()[1] for l in c if l.startswith('C-IPV6 ')]
check(any(n.prefixlen == 0 for n in deny6) and v6 == ['refused'],
      'all of IPv6 is refused by the unit (::/0) and by bdlive_net.c (%s; C: %s)' % (
          ' '.join(map(str, deny6)) or 'no IPv6 range', v6[-1] if v6 else 'no line'))

jaddr = {l.split()[1]: l.split()[2] for l in j if l.startswith('J-ADDR ')}
probes = [l.split(None, 4) for l in c if l.startswith('C-PROBE ')]
for n in deny4:
    held = [p[2] for p in probes if ipaddress.IPv4Address(p[2]) in n]
    check(len(held) == 1, 'the range %s of the unit is proved by one address of hades-bdj-netwall: %s' % (
        n, ' '.join(held) or 'none'))
for p in probes:
    a = p[2]
    inside = [str(n) for n in deny4 if ipaddress.IPv4Address(a) in n]
    check(p[3] == 'refused' and jaddr.get(a) == 'refused' and bool(inside),
          'the probe %s of range %s (%s): C %s, Java %s, in the unit\'s %s' % (
              a, p[1], p[4] if len(p) > 4 else '?', p[3], jaddr.get(a, 'no line'), ' '.join(inside) or 'no range'))
inet = [l.split() for l in c if l.startswith('C-INTERNET ')]
if inet:
    a = inet[-1][1]
    inside = [str(n) for n in deny4 if ipaddress.IPv4Address(a) in n]
    check(inet[-1][2] == 'allowed' and jaddr.get(a) == 'allowed' and not inside,
          'the Internet address %s that hades-bdj-netwall must reach: C %s, Java %s, in %s of the unit' % (
              a, inet[-1][2], jaddr.get(a, 'no line'), ' '.join(inside) or 'no range'))
else:
    check(False, 'the C side gave no Internet address')
check(len(probes) == len(deny4) and len(probes) > 0,
      'the probes: %d, one for each of the %d IPv4 ranges of the unit' % (len(probes), len(deny4)))

if fails:
    print('FAILED: %d of %d' % (fails, checks))
    sys.exit(1)
print('ALL PASSED: %d of %d' % (checks, checks))
