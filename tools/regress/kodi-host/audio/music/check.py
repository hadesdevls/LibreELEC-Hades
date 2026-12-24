#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the ordered music reader cases and the exact errors of each negative control."""

import re
import sys
from pathlib import Path

GROUPS = [
    *(f'{fmt} {count} {packing}' for fmt in ('TrueHD', 'DTS', 'DTS-HD', 'E-AC-3')
      for count in (1, 2, 5) for packing in ('separate', 'joined')
      if count > 1 or packing == 'separate'),
    'reader canceled', 'input aborted', 'demuxer aborted', 'demuxer error',
    'stream error', 'retry is not the end', 'no container', 'container end before input end',
    'container with no byte stream', 'end of byte stream', 'unconfirmed input end',
    'empty file', 'truncated extension', 'retry without blocking',
    'other stream and dropped input', 'seek after end', 'track change',
    'seek discards queued bursts', 'refused input', 'split sync frame',
]

# One-based case numbers. A wrong outcome for any other case is a failure.
EXPECTED = {
    'positive': {},
    'music-queued': dict.fromkeys((5, 10, 13, 15, 20), 'payload'),
    'music-last': {
        **dict.fromkeys(range(1, 11), 'payload'),
        **dict.fromkeys(range(11, 16), 'repeat end'),
        **dict.fromkeys(range(16, 21), 'payload'),
        **dict.fromkeys((28, 29, 30), 'end'),
        32: 'empty', 36: 'before seek', 37: 'first track', 40: 'split payload',
    },
    'music-retry': {34: 'unexpected output', 35: 'first read'},
    'music-abort': {21: 'end'},
    'music-container': {28: 'end'},
    'music-io': {25: 'end'},
    'music-seek': {36: 'after seek'},
    'music-resume': {36: 'resume state'},
    'music-rejected': {36: 'failed seek'},
    'music-track': {37: 'next track'},
    'music-refused': {39: 'not accepted'},
}


def verdict(lines, name, count):
    errors = EXPECTED[name]
    if len(GROUPS) != 40 or len(set(GROUPS)) != 40 or len(errors) != count:
        return 'unexpected group or failure count'
    if len(lines) != len(GROUPS) + 2:
        return 'missing or extra output'
    for i, group in enumerate(GROUPS, 1):
        expected = f'FAIL\t{group}\t{errors[i]}' if i in errors else f'PASS\t{group}'
        if lines[i-1] != expected:
            return f'unexpected result for {group}'
    if lines[-2] != f'groups=40 failures={count}':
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
    print(f'PASSED 40 music packet groups, {count} expected failures')
