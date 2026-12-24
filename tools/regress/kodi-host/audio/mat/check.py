#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Require the complete MAT test sequence and the precise failures of each negative control."""

import re
import sys
from pathlib import Path

BITS = (0, 1, 2, 8, 9, 10)
SIZES = (1, 23, 24, 25, 48, 49)
GROUPS = [
    *(f'EOF {r} units={n}' for r in (48000, 96000, 192000, 44100, 88200, 176400) for n in SIZES),
    'joined 24', 'joined 49', 'joined 621',
    'groups after priority event',
    'incomplete final unit',
    'last large unit split',
    'three periods before next input',
    'bounded fill and drain',
    *(f'new major bits={b}' for b in BITS),
    'unstamped after internal reset',
    'new minor waits for major',
    'explicit flush',
    'pause and unconfirmed end',
    'RAW remains in complete groups of 24',
    'retry after reading without loss',
    'clear pending bursts on reset',
    'time window and skipped bytes',
    *(f'seamless branch bits={b}' for b in BITS),
    *(f'five-period boundary bits={b}' for b in BITS),
    'six bursts and a continuation',
    'end with pending complete bursts',
    'end interrupted by priority event',
    'old partial prefix at end',
    'unstamped next track',
    *(f'lossless {r} channels={c}' for r in (44100, 48000, 88200, 96000, 176400, 192000)
      for c in (2, 6)),
]


def missing(label, n):
    return f'{label} got {n - 1} expected {n}'


# Check counts and one-based indices of the expected failures.
EXPECTED = {
    'positive': (12015, {}),
    'mat-first-sync': (11989, {
        **dict.fromkeys(range(45, 51), missing('first burst', 1)),
        51: missing('first without time', 1),
        **dict.fromkeys(range(65, 71), missing('padding limit', 1)),
    }),
    'mat-time-window': (11453, {
        39: 'joined time got 18442240474082181120.000000 expected 840000.000000',
        58: 'anchor got -1.000000 expected 0.670000',
    }),
    'mat-queue-limit': (12001, {56: 'must retry'}),
    'mat-old-time': (12015, {51: 'old clock'}),
    'mat-drain': (11603, {
        43: 'full periods got 1 expected 3',
        44: 'ready got 1 expected 4',
        **dict.fromkeys(range(65, 71), 'before end got 1 expected 5'),
        71: 'ready got 1 expected 6',
    }),
    'mat-split-tail': (11320, {
        42: missing('final split', 2),
        71: missing('continuation', 7),
    }),
    'mat-max-padding': (11892, {
        **dict.fromkeys(range(65, 71), 'before end got 0 expected 5'),
        71: 'ready got 0 expected 6',
    }),
    'mat-buffered-units': (11240, {
        37: 'joined units',
        38: 'joined frames got 1 expected 3',
        39: 'joined frames got 5 expected 26',
        40: 'retry order',
        41: 'partial 1',
        42: missing('final split', 2),
        54: 'resume',
        72: 'EOF with backlog got 5 expected 26',
        73: 'old tail',
        74: 'both tracks',
    }),
    'mat-stale-prefix': (12012, {74: 'partial bytes'}),
    'mat-pending-end': (12012, {73: 'pending tail'}),
    'mat-end-dispatch': (3696, {
        **{i: missing('EOF', (n + 23) // 24) for i, n in enumerate(SIZES * 6, 1)},
        **{i: missing('joined frames', n) for i, n in enumerate((1, 3, 26), 37)},
        40: 'retry order',
        41: 'partial 1',
        42: missing('final split', 2),
        43: missing('with end', 4),
        44: missing('finish', 1025),
        **dict.fromkeys(range(59, 65), missing('branch', 1)),
        **dict.fromkeys(range(65, 71), missing('padding limit', 6)),
        71: missing('continuation', 7),
        72: missing('EOF with backlog', 26),
        73: 'end',
        74: missing('first', 1),
        75: 'second got 0 expected 2',
        **dict.fromkeys(range(76, 88), missing('lossless finish', 3)),
    }),
}


def verdict(lines, name, count):
    checks, errors = EXPECTED[name]
    if len(GROUPS) != 87 or len(set(GROUPS)) != 87 or len(errors) != count:
        return 'unexpected group or failure count'
    if len(lines) != len(GROUPS) + 2:
        return 'missing or extra output'
    for i, group in enumerate(GROUPS, 1):
        expected = f'FAIL\t{group}\t{errors[i]}' if i in errors else f'PASS\t{group}'
        if lines[i-1] != expected:
            return f'unexpected result for {group}'
    if lines[-2] != f'groups=87 failures={count} checks={checks}':
        return 'incomplete coverage'
    if not re.fullmatch(rf'== exit {int(bool(errors))} after [0-9]+ s', lines[-1]):
        return 'wrong final exit status'
    return ''


if __name__ == '__main__':
    try:
        _, log, name, count = sys.argv
        reason = verdict(Path(log).read_text(encoding='utf-8').splitlines(), name, int(count))
    except (OSError, UnicodeError, KeyError, ValueError):
        reason = 'invalid log or request'
    if reason:
        print('FAILED', reason)
        sys.exit(1)
    print(f'PASSED 87 MAT groups, {count} expected failures')
