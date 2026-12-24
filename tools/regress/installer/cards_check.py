#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
'''cards_check.py <installer for Linux> <PcLook.cs>: the two installers say the same of a graphics card. What each one knows of
them is a table of its own (CARDS; Card.Of), and both are gone through here with every device number of every maker: the
same family, and the same answer to whether it sends Dolby Vision, HDR and HDR10+ over HDMI. Of PcLook.cs it reads the
conditions of Card.Of, in their order; a line of it that is written in another way is a failure, not a pass.
Prints PASS: and FAIL: lines, then ALL PASSED or FAILED: <n>.'''

import importlib.util
import re
import sys

NAMES = {'Nvidia': 'nvidia', 'Nvidia580': 'nvidia580', 'NvidiaOlder': 'nvidiaold', 'AmdDce': 'amddce', 'Amd': 'amd', 'Intel': 'intel',
         'Intel9': 'intel9', 'IntelOlder': 'intelold', 'Virtual': 'virtual', 'Unknown': 'unknown'}
WHEN = re.compile(r'In\(device,([^()]*)\)|device >= (0x[0-9A-F]+)')


def rules(source):
    '''{vendor: [(ranges or None for every other device, family)]} of Card.Of.'''
    body = re.sub(r'//[^\n]*', '', source.split('public static Family Of(', 1)[1].split('public static bool', 1)[0])
    out = {}
    for vendors, text in re.findall(r'((?:case 0x[0-9A-F]+:\s*)+)(.*?)(?=case 0x|\}\s*return)', body, re.S):
        mine = []
        for statement in filter(None, (s.strip() for s in text.split(';'))):
            m = re.fullmatch(r'if \((.*)\)\s*return Family\.(\w+)', statement, re.S)
            parts = [(m.group(1), m.group(2))] if m else []
            if not m:
                rest = re.fullmatch(r'return (.*)', statement, re.S).group(1)
                while '?' in rest:
                    when, rest = (x.strip() for x in rest.split('?', 1))
                    family, rest = (x.strip() for x in rest.split(':', 1))
                    parts.append((when, family.split('.')[1]))
                parts.append((None, rest.split('.')[1]))
            for when, family in parts:
                ranges = None
                if when is not None:
                    w = WHEN.fullmatch(when.strip())
                    numbers = [int(x, 16) for x in (w.group(1) or f'{w.group(2)}, 0xFFFF').split(',')]
                    ranges = list(zip(numbers[::2], numbers[1::2]))
                mine.append((ranges, NAMES[family]))
        for v in re.findall(r'0x[0-9A-F]+', vendors):
            out[int(v, 16)] = mine
    return out


def main(linux, windows):
    spec = importlib.util.spec_from_file_location('inst', linux)
    inst = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(inst)
    with open(windows, encoding='utf-8') as f:
        source = f.read()
    theirs, failed = rules(source), 0

    def check(what, wrong):
        nonlocal failed
        failed += bool(wrong)
        print(f'FAIL: {what}: {wrong[:5]}' if wrong else f'PASS: {what}')

    vendors = sorted(set(theirs) | {v for v, _, _ in inst.CARDS})
    check('the makers', [hex(v) for v in vendors if v not in theirs or all(v != x for x, _, _ in inst.CARDS)])
    for v in vendors:
        if v not in theirs:
            continue
        wrong = []
        for d in range(0x10000):
            want = next(f for ranges, f in theirs[v] if ranges is None or any(a <= d <= b for a, b in ranges))
            if inst.card_of(v, d) != want:
                wrong.append(f'{v:04x}:{d:04x} {inst.card_of(v, d)}, and for Windows {want}')
        check(f'each card of {v:04x}', wrong)
    for name, mine in (('Dolby', inst.SENDS_DOLBY), ('Hdr', inst.SENDS_HDR), ('Hdr10Plus', inst.SENDS_HDR10PLUS)):
        line = re.search(r'public static bool ' + name + r'\(Family f\) \{ return ([^;]*);', source).group(1)
        want = {NAMES[x.strip()] for x in re.sub(r'f == Family\.', '', line).split('||')}
        check(f'the ones that send {name}', sorted(want ^ set(mine)))
    print(f'FAILED: {failed}' if failed else 'ALL PASSED')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.dont_write_bytecode = True
    sys.exit(main(*sys.argv[1:]))
