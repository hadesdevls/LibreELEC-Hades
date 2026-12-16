#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# libcec_claim_check.py <folder> <build>: the verdict of the runs of libcec_claim_test on fakecec.c, one per
# scenario: <folder>/<build>-<scenario>.out (its RESULT line), .fake (the adapter's log) and .cec (libCEC's log).
# One line per scenario: "<scenario> PASSED|FAILED <detail>". A scenario passes when libCEC ended on the address the
# kernel holds, every key the TV sent reached the client, no message was refused (EINVAL) and libCEC moved to
# another address exactly when the scenario needs it:
#   clean    nothing else on the bus: recording device 1 for both, no move
#   taken    another device holds 1: 2 for both (libCEC's own poll finds it), no move
#   unclear  the polls of 1 time out: the kernel takes 2; libCEC must judge its poll as the kernel does, no move
#   reclaim  a hot plug after which another device holds 1: the kernel claims 2 again; libCEC moves to it, once
import re
import sys

SCENARIOS = {'clean': 0, 'taken': 0, 'unclear': 0, 'reclaim': 1}


def read(path):
    try:
        with open(path, encoding='utf-8', errors='replace') as f:
            return f.read()
    except OSError:
        return ''


def verdict(folder, build, scenario, moves_wanted):
    base = f'{folder}/{build}-{scenario}'
    out, fake, cec = read(base + '.out'), read(base + '.fake'), read(base + '.cec')
    m = re.search(r'RESULT primary=([0-9A-F]+) keys=(\d+) open=(\d)', out)
    if not m:
        return False, 'no RESULT line: ' + out.strip()[:160]
    primary, keys, opened = int(m.group(1), 16), int(m.group(2)), m.group(3) == '1'
    claimed = re.findall(r'CLAIMED type 1: ([0-9A-F]+) mask', fake)
    sent = len(re.findall(r'KEY up -> ', fake))
    refused = len(re.findall(r'EINVAL', fake))
    moves = len(re.findall(r'the CEC adapter holds logical address [0-9A-F]+, not [0-9A-F]+: libCEC uses', cec))
    kernel = int(claimed[-1], 16) if claimed else -1
    detail = (f'libCEC {primary:X}, kernel {kernel:X}' if kernel >= 0 else f'libCEC {primary:X}, kernel none') + \
        f', keys {keys} of {sent}, refused {refused}, moves {moves}'
    ok = opened and kernel >= 0 and primary == kernel and sent > 0 and keys == sent and refused == 0 and \
        moves == moves_wanted
    return ok, detail


def main():
    if len(sys.argv) != 3:
        print(__doc__ or 'usage: libcec_claim_check.py <folder> <build>')
        return 2
    folder, build = sys.argv[1], sys.argv[2]
    bad = 0
    for scenario, moves_wanted in SCENARIOS.items():
        ok, detail = verdict(folder, build, scenario, moves_wanted)
        bad += not ok
        print(f'{scenario} {"PASSED" if ok else "FAILED"} {detail}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
