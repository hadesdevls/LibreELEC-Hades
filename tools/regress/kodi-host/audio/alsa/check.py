#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check every ALSA group and the first failed assertion in each negative control."""

import re
import sys
from pathlib import Path

FRAMES = (1536, 6144, 3840, 512, 512, 2048, 4096, 2497, 2497, 2497, 4096)
GROUPS = {
    'healthy': 132,
    **{f'cut{i}{order}': 4 * (n - 1) + 1
       for i, n in enumerate(FRAMES) for order in ('le', 'be')},
    'pcm': 43985, 'interrupt': 72,
    'start-iec': 2, 'start-pcm': 2, 'start-intr': 2, 'start-suspend': 2,
    'persistent': 18, 'suspend-or-reset': 64, 'fatal': 24, 'repeated': 6,
    'raced': 5, 'replay': 6, 'short-pause': 90, 'delay-pcm': 9, 'delay-iec': 9,
    'short-xrun': 440, 'final-xrun': 90, 'final-suspend': 104, 'mat-tail': 8,
    'new-format': 55, 'prepare-open': 56, 'prepare-drain': 35,
}


def cuts(indices, error):
    return {f'cut{i}{order}': error for i in indices for order in ('le', 'be')}


FAILURES = {
    'positive': {},
    'alsa-incomplete': {
        **cuts((0, 1, 2, 3, 5, 6), '3 burst'),
        'suspend-or-reset': '11 recovery data', 'repeated': '1 two recoveries',
        'replay': '2 replay interrupted', 'short-xrun': '24 short suffix',
        'mat-tail': '4 MAT recovery',
    },
    'alsa-padding': {
        **cuts((0, 1), '1799 burst'), **cuts((3,), '1015 burst'),
        **cuts((5,), '3023 burst'), **cuts((6,), '755 burst'),
        'suspend-or-reset': '43 recovery data', 'short-xrun': '36 short suffix',
    },
    'alsa-pause-period': {
        **cuts((7, 8, 9), '11 burst'), 'short-pause': '12 short pause length',
        'short-xrun': '308 short suffix', 'new-format': '6 fresh pause period',
    },
    'alsa-pcm-prefix': {'pcm': '8801 PCM samples', 'short-xrun': '4 short suffix'},
    'alsa-start-error': {
        'start-pcm': '1 start data', 'fatal': '13 failed setup',
        'repeated': '1 two recoveries', 'final-suspend': '97 held write',
    },
    'alsa-unbounded': {
        'persistent': '2 bounded', 'fatal': '11 bounded resume', 'final-suspend': '9 resume waits',
    },
    'alsa-discard-resume': {
        'interrupt': '38 unnecessary reset', 'start-suspend': '2 start recovery',
        'suspend-or-reset': '5 recovery path', 'fatal': '10 suspension timeout',
        'raced': '2 resume only once', 'final-suspend': '2 resume limit',
    },
    'alsa-replay-wait': {'replay': '1 previous period'},
    'alsa-invalid-delay': {'delay-pcm': '3 delay error', 'delay-iec': '3 delay error'},
    'alsa-acknowledge': {
        'healthy': '1 regular write', **cuts(range(11), '13 restart'),
        'pcm': '1 PCM samples', 'interrupt': '1 continuity',
        **dict.fromkeys(('start-iec', 'start-pcm', 'start-intr', 'start-suspend'), '1 start data'),
        'suspend-or-reset': '1 immediate recovery', 'repeated': '1 two recoveries',
        'replay': '1 previous period', 'short-xrun': '5 short XRUN',
        'mat-tail': '3 MAT last frame', 'new-format': '5 pause restart',
    },
    'alsa-raced-start': {'final-suspend': '39 final data'},
    'alsa-xrun-positive': {'final-xrun': '2 final recovery'},
    'alsa-new-period': {'short-xrun': '28 short suffix', 'mat-tail': '4 MAT recovery'},
    'alsa-busy': {'final-suspend': '5 resume waits'},
    'alsa-payload-size': {
        **cuts((0, 1), '1791 burst'), **cuts((2,), '15355 burst'),
        **cuts((3,), '1007 burst'), **cuts((5,), '3015 burst'),
        'suspend-or-reset': '35 recovery data', 'short-xrun': '32 short suffix',
        'mat-tail': '4 MAT recovery',
    },
    'alsa-terminal': {
        'suspend-or-reset': '8 resume attempts', 'fatal': '10 suspension timeout',
        'final-suspend': '5 resume waits',
    },
    'alsa-prepare-open': {'prepare-open': '16 prepare diagnostic'},
    'alsa-prepare-drain': {'prepare-drain': '9 prepare diagnostic'},
    'alsa-prepare-origin': {'prepare-open': '16 prepare diagnostic'},
    'alsa-prepare-healthy': {
        'prepare-open': '2 prepare diagnostic', 'prepare-drain': '2 prepare diagnostic',
    },
}


def verdict(lines, name, count):
    errors = FAILURES[name]
    if len(GROUPS) != 45 or len(errors) != count or not errors.keys() <= GROUPS.keys():
        return 'unexpected group or failure count'
    if len(lines) != len(GROUPS) + 2:
        return 'missing or extra output'
    for line, (group, n) in zip(lines, GROUPS.items()):
        expected = f'FAIL {group} {errors[group]}' if group in errors else f'PASS {group} {n}'
        if line != expected:
            return f'unexpected result for {group}'
    if lines[-2] != f'ALSA failures {count}':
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
    print(f'PASSED 45 ALSA groups, {count} expected failures')
