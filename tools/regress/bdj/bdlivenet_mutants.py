#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""bdlivenet_mutants.py: the mutants of BD-Live's address table, each a place of the table changed (the unit
hades-bdj-net@.service, bdlive_net.c or bdlive_net.h of libbluray, or org/videolan/NetAddress.java), which
bdlivenet_check.py must catch with that many failed checks (its lines that start with FAIL, the FAILED of its last
line included).

usage: bdlivenet_mutants.py list                 one line per mutant: <name> <unit|c|h|java> <expected>
       bdlivenet_mutants.py apply <name> <file>  the mutant's edits made to <file> (status 3 when an edit no longer
                                                 applies: its text is not in the file exactly once)
"""
import sys

MUTANTS = [
    # the unit forgets a range: its addresses would reach the network past the kernel's filter, and the probe of that
    # range proves nothing of the unit (the range itself, its probe, the count of the probes)
    ('unit-range-missing', 'unit', 4, [('IPAddressDeny=192.88.99.0/24\n', '')]),
    # the unit refuses a range of the Internet that the rule allows: Java would connect where the kernel refuses, and
    # nothing would prove that range (the ranges, the range without a probe, the count of the probes)
    ('unit-range-extra', 'unit', 4, [('IPAddressDeny=0.0.0.0/8\n', 'IPAddressDeny=0.0.0.0/8\nIPAddressDeny=1.0.0.0/24\n')]),
    # the unit leaves IPv6 open
    ('unit-no-ipv6', 'unit', 2, [('IPAddressDeny=::/0\n', '')]),
    # a range of bdlive_net.c that never matches (its mask wider than its address): C against Java, C against the
    # unit, the probe of that range allowed by C
    ('c-range-dead', 'c', 4, [('{ 0xc6120000u, 15,', '{ 0xc6120000u, 14,')]),
    # the probes fall before their ranges: 13 of the 15 land in the Internet (the ranges without a probe, the probes
    # outside every range); those of 0.0.0.0/8 and 240.0.0.0/4 land in 240.0.0.0/4 and 224.0.0.0/4
    ('c-probe-outside', 'c', 27, [('    return refused4[i].net + 1;\n', '    return refused4[i].net - 1;\n')]),
    # the address that hades-bdj-netwall must reach is one of benchmarking: the proof of the wall on loopback would
    # see it refused before the wall is there
    ('h-internet-inside', 'h', 2, [('#define BDLIVE_PROBE_INTERNET 0xc6140001u', '#define BDLIVE_PROBE_INTERNET 0xc6130001u')]),
    # NetAddress.java has a range moved by one block: C against Java, the probe of 192.88.99.0/24 allowed by Java
    ('java-range-moved', 'java', 3, [('{ 0xc0586300, 24 }', '{ 0xc0586400, 24 }')]),
]


def main():
    if len(sys.argv) == 2 and sys.argv[1] == 'list':
        for name, target, want, _ in MUTANTS:
            print(name, target, want)
        return 0
    if len(sys.argv) == 4 and sys.argv[1] == 'apply':
        m = [x for x in MUTANTS if x[0] == sys.argv[2]]
        if not m:
            print('no mutant', sys.argv[2])
            return 2
        path = sys.argv[3]
        text = open(path, encoding='utf-8').read()
        for old, new in m[0][3]:
            n = text.count(old)
            if n != 1:
                print('EDIT NOT APPLIED to %s: the text is there %d times: %r' % (path, n, old[:100]))
                return 3
            text = text.replace(old, new)
        open(path, 'w', encoding='utf-8').write(text)
        print('mutant %s applied to %s' % (m[0][0], path))
        return 0
    print(__doc__)
    return 2


sys.exit(main())
