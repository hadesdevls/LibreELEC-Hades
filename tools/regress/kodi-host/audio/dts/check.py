#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Require all DTS groups in order, including the exact failure of each negative control."""

import re
import sys
from pathlib import Path

GROUPS = [
    *(f'transport type={t} rate={r} samples={n}' for t in (10, 5, 6)
      for r in (44100, 48000) for n in (512, 1024, 2048) if (t, n) != (10, 2048)),
    *(f'bare count={count} samples={n}' for count in (1, 2, 12) for n in (512, 1024, 2048)),
    'variable HD payload',
    'coalesced HD and EOF',
    'fragment PTS cannot date the next frame',
    'after seek ignore an incomplete extension',
    'partial source cannot be completed by EOF',
    'different tracks, no pause',
    'coalesced output interrupted by control',
    *(f'output IEC={iec} profile={p}' for iec in (0, 1) for p in (20, 60, 50, 61, 62)),
    *(f'all cuts type={t} expanded={e}' for t in (5, 10, 6) for e in (0, 1)),
    *(f'seek all cuts type={t}' for t in (5, 10, 6)),
    'pause, seek and reset before a final bare core',
    'one-byte chunks keep the first and last PTS',
    'core only after prior HD and incomplete tail',
    'coalesced bare EOF following an interruption',
    '44.1/48 change and changing sample counts',
    'HD maximum fitting payload and following frame',
    'unsupported MA period remains rejected',
    *(f'encoded tones rate={r} channels={ch}' for r in (44100, 48000) for ch in (2, 6)),
    'exact 13-byte header split',
    'no HD profile may supply a truncated extension as a core',
    'an unknown profile is safe after two confirmed consecutive cores',
    'pause length agrees with sound length',
    'packed pause can fill the last transport frame',
    'unchanged core header with new payload and EOF',
    'same packet length but different rate and sample count',
    'same header followed by a split packet',
    'an equal sized extension belongs to the pending packet',
    'no output from an incomplete extension after repeated headers',
    'reset discards the held packet and its timestamp',
]


def delta(description, observed, expected):
    return f'{description} got {observed:.6f} expected {expected:.6f}'


# Total checks and the precise error of each failed group, in one-based order.
EXPECTED = {
    'positive': (451834, {}),
    'dts-last-core': (432915, {
        **{i: delta('EOF', n - 1, n) for i, n in enumerate([1] * 3 + [2] * 3 + [12] * 3, 17)},
        31: delta('track count', 0, 1),
        52: delta('lost final core', 0, 1),
        55: delta('pending backlog at EOF', 65, 66),
        **{i: delta('encoded EOF', 11, 12) for i in range(59, 63)},
        65: delta('synced EOF', 1, 2),
        68: delta('core end', 3, 4),
        69: delta('frames', 3, 4),
        70: delta('frames', 3, 4),
        73: delta('reset', 2, 3),
    }),
    'dts-end-decoded': (451715, {31: 'end routing'}),
    'dts-core-count': (451789, {
        **{i: delta('wire bytes', 2048, 4096) for i in (12, 15)},
        **{i: delta('wire bytes', 4096, 8192) for i in (13, 16)},
        66: delta('pause length', 4096, 2048),
    }),
    'dts-old-gap': (451294, {
        66: delta('pause length', 65520, 65536),
        67: delta('gap size', 65532, 65536),
    }),
    'dts-old-output': (449038, {
        i: delta('routing at 44100 mask=4', 0, 5 if i == 40 else 10) for i in range(39, 43)
    }),
    'dts-packet-start': (422700, {
        **{i: delta('1040 failed, first at 1 PTS', 2000, 1000) for i in (47, 48)},
        71: delta('PTS', 40000, 30000),
    }),
    'dts-header-cut': (451698, {
        **{i: delta('1 failed, first at 13 split count', 1, 2) for i in range(43, 49)},
        63: delta('13-byte cut', 0, 1),
    }),
    'dts-next-header': (451821, {71: delta('type', 2, 6)}),
    'dts-hd-duration': (450685, {
        **{i: delta('duration', 512e6 / 44100, 1024e6 / 44100) for i in (2, 6, 12)},
        **{i: delta('duration', 512e6 / 48000, 1024e6 / 48000) for i in (4, 9, 15, 56)},
        **{i: delta('duration', 512e6 / 44100, 2048e6 / 44100) for i in (7, 13)},
        **{i: delta('duration', 512e6 / 48000, 2048e6 / 48000) for i in (10, 16)},
        57: delta('duration', 512e6 / 88200, 1024e6 / 88200),
        66: delta('pause length', 8192, 16384),
    }),
    'dts-backlog-end': (451173, {55: delta('EOF replay', 66, 65)}),
    'dts-input-extent': (451761, {
        26: delta('announced size', 3012, 8320),
        71: delta('PTS', 40000, 30000),
    }),
    'dts-ma-x-profile': (450367, {
        36: delta('routing at 44100 mask=2', 6, 0),
        41: delta('routing at 44100 mask=1', 6, 0),
    }),
}


def verdict(lines, name, count):
    checks, errors = EXPECTED[name]
    if len(GROUPS) != 73 or len(set(GROUPS)) != 73 or len(errors) != count:
        return 'unexpected group or failure count'
    if len(lines) != len(GROUPS) + 2:
        return 'missing or extra output'
    for i, group in enumerate(GROUPS, 1):
        expected = f'FAIL\t{group}\t{errors[i]}' if i in errors else f'PASS\t{group}'
        if lines[i-1] != expected:
            return f'unexpected result for {group}'
    if lines[-2] != f'groups=73 failures={count} assertions={checks}':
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
    print(f'PASSED 73 DTS groups, {count} expected failures')
