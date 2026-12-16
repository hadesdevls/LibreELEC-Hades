#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The verdict of a run of a tools/regress runner, read line by line from its log.

usage: regress_verdict.py <log> [<stage> ...]
       regress_verdict.py --selftest

Every line that starts with "REGRESS-ITEM" must read "REGRESS-ITEM <group>/<name>: PASSED|FAILED|NOT-RUN | <detail>";
a line that starts so and does not is counted as failed (malformed), and so is a name given twice. Every stage named
on the command line must have a "REGRESS-STAGE <stage> START" line and a later "REGRESS-STAGE <stage> END" line; a
stage that did not start, or started and did not end, is a failed item. When stages are named, the log must also be
what a run of them writes: the stages one after the other in the order named, each started once and ended before the
next starts, each with at least one item of its own, no item outside them, no stage that was not named, and all items
of one group. Prints "REGRESS-DONE n items, p passed, f failed, r not run" and "REGRESS-VERDICT PASSED" only when
n > 0, f = 0 and r = 0 (else "REGRESS-VERDICT FAILED"), and exits 0 only then.
"""
import re
import sys

ITEM = re.compile(r'^REGRESS-ITEM ([A-Za-z0-9._+-]+/[A-Za-z0-9._+/-]+): (PASSED|FAILED|NOT-RUN) \| (.*)$')
STAGE = re.compile(r'^REGRESS-STAGE (\S+) (START|END)$')


def verdict(lines, stages):
    counts = {'PASSED': 0, 'FAILED': 0, 'NOT-RUN': 0}
    seen = set()
    notes = []
    groups = set()
    started, ended, items = {}, {}, {}
    cur = None  # the stage that started and has not ended

    def fail(note):
        counts['FAILED'] += 1
        notes.append(note)

    if len(set(stages)) != len(stages):
        fail('a stage named twice: %s' % ' '.join(stages))
    for i, line in enumerate(lines, 1):
        line = line.rstrip('\n')
        if line.startswith('REGRESS-ITEM'):
            m = ITEM.match(line)
            if not m:
                fail('line %d: malformed item: %s' % (i, line[:120]))
                continue
            name, state = m.group(1), m.group(2)
            if name in seen:
                fail('line %d: item %s given twice' % (i, name))
                continue
            seen.add(name)
            groups.add(name.split('/')[0])
            if stages:
                if cur is None:
                    fail('line %d: item %s outside the stages' % (i, name))
                    continue
                items[cur] += 1
            counts[state] += 1
            if state != 'PASSED':
                notes.append('line %d: %s %s: %s' % (i, name, state, m.group(3)[:160]))
            continue
        m = STAGE.match(line)
        if not m or not stages:
            continue
        s, what = m.group(1), m.group(2)
        if s not in stages:
            fail('line %d: stage %s, which is not one of the run' % (i, s))
        elif what == 'START':
            if s in started:
                fail('line %d: stage %s starts again' % (i, s))
            started.setdefault(s, i)
            items.setdefault(s, 0)
            cur = s
        elif cur != s:
            fail('line %d: stage %s ends where it is not the one that started' % (i, s))
        else:
            ended[s] = i
            cur = None
    for s in stages:
        if s not in started:
            fail('stage %s did not run' % s)
        elif s not in ended:
            fail('stage %s did not end' % s)
        elif items[s] == 0:
            fail('stage %s ended with no item' % s)
    order = sorted(started, key=started.get)
    if order != [s for s in stages if s in started]:
        fail('the stages ran in the order %s, not %s' % (' '.join(order), ' '.join(stages)))
    if len(groups) > 1:
        fail('items of more than one group: %s' % ' '.join(sorted(groups)))
    n = sum(counts.values())
    ok = n > 0 and counts['FAILED'] == 0 and counts['NOT-RUN'] == 0
    out = notes[:60] + ['REGRESS-DONE %d items, %d passed, %d failed, %d not run'
                        % (n, counts['PASSED'], counts['FAILED'], counts['NOT-RUN']),
                        'REGRESS-VERDICT %s' % ('PASSED' if ok else 'FAILED')]
    return ok, out


def _stage(s, *items):
    return ['REGRESS-STAGE %s START' % s] + ['REGRESS-ITEM g/%s: PASSED | ok' % x for x in items] + ['REGRESS-STAGE %s END' % s]


CASES = [
        ('all passed', ['REGRESS-STAGE a START', 'REGRESS-ITEM g/x: PASSED | ok', 'REGRESS-STAGE a END'], ['a'], True),
        ('a failed', ['REGRESS-ITEM g/x: PASSED | ok', 'REGRESS-ITEM g/y: FAILED | no'], [], False),
        ('a not run', ['REGRESS-ITEM g/x: NOT-RUN | no input'], [], False),
        ('malformed', ['REGRESS-ITEM g/x: PASSED | ok', 'REGRESS-ITEM g/y: OK | ok'], [], False),
        ('no detail', ['REGRESS-ITEM g/x: PASSED'], [], False),
        ('no group', ['REGRESS-ITEM x: PASSED | ok'], [], False),
        ('twice', ['REGRESS-ITEM g/x: PASSED | ok', 'REGRESS-ITEM g/x: PASSED | ok'], [], False),
        ('stage not ended', ['REGRESS-STAGE a START', 'REGRESS-ITEM g/x: PASSED | ok'], ['a'], False),
        ('stage not run', ['REGRESS-ITEM g/x: PASSED | ok'], ['a'], False),
        ('stage ended before it started', ['REGRESS-STAGE a END', 'REGRESS-STAGE a START', 'REGRESS-ITEM g/x: PASSED | ok'], ['a'], False),
        ('empty', [], [], False),
        ('other lines only', ['FAIL: something', 'REGRESS-DONE 3 items'], [], False),
        ('two stages, each with items', _stage('a', 'x') + ['stage a: 1 s'] + _stage('b', 'y', 'z'), ['a', 'b'], True),
        ('a stage with no item', _stage('a', 'x') + _stage('b'), ['a', 'b'], False),
        ('a stage started again after it ended', _stage('a', 'x') + ['REGRESS-STAGE a START'], ['a'], False),
        ('a stage started again, ended again', _stage('a', 'x') + _stage('a', 'y'), ['a'], False),
        ('an item outside the stages', _stage('a', 'x') + ['REGRESS-ITEM g/y: PASSED | ok'], ['a'], False),
        ('an item before the stages', ['REGRESS-ITEM g/y: PASSED | ok'] + _stage('a', 'x'), ['a'], False),
        ('the stages in another order', _stage('b', 'y') + _stage('a', 'x'), ['a', 'b'], False),
        ('a stage that is not one of the run', _stage('a', 'x') + _stage('c', 'y'), ['a'], False),
        ('a stage that starts before the last ended', ['REGRESS-STAGE a START', 'REGRESS-ITEM g/x: PASSED | ok']
         + _stage('b', 'y') + ['REGRESS-STAGE a END'], ['a', 'b'], False),
        ('items of two groups', _stage('a', 'x') + ['REGRESS-STAGE b START', 'REGRESS-ITEM h/y: PASSED | ok',
                                                    'REGRESS-STAGE b END'], ['a', 'b'], False),
        ('a stage named twice', _stage('a', 'x'), ['a', 'a'], False),
]


def selftest():
    wrong = 0
    for name, lines, stages, want in CASES:
        ok, _ = verdict(lines, stages)
        if ok != want:
            wrong += 1
            print('selftest case %r: verdict %s, %s expected' % (name, ok, want))
    print('regress_verdict selftest: %d cases, %d wrong' % (len(CASES), wrong))
    return wrong == 0


def main():
    if len(sys.argv) >= 2 and sys.argv[1] == '--selftest':
        sys.exit(0 if selftest() else 1)
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    try:
        lines = open(sys.argv[1], encoding='utf-8', errors='replace').readlines()
    except OSError as e:
        lines = []
        print('cannot read %s: %s' % (sys.argv[1], e))
    ok, out = verdict(lines, sys.argv[2:])
    print('\n'.join(out))
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
