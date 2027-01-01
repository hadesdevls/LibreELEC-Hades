#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the full set of packet tests, including the exact failures of a changed tree."""

import re
import sys
from pathlib import Path

TESTS = (
    'AudioPacketQueue.LookingAheadNeitherConsumesNorReordersPackets',
    'AudioPacketQueue.ControlsDiscardsAndOtherStreamsBreakAdjacency',
    'AudioPackets.AFragmentDoesNotDateTheNextUnit',
    'AudioPackets.ASeekDiscardsPartialAudioAndKeepsTheFirstCompleteUnit',
    'AudioPackets.EachUnitRetainsItsTimeAcrossAnAdjacentSplitHeader',
    'AudioPackets.PausingIsNotTheEndOfInput',
    'AudioPackets.ANewPacketCannotOverwritePendingOutput',
    'AudioPackets.CoalescedPacketsKeepEveryBurstAndDateOnlyTheFirst',
    'AudioPackets.PriorityControlsKeepTheLastBurstAheadOfTheBarrier',
    'AudioPacketQueue.ClosingHonorsResumeOrCancelsBlockedOutput',
    'AudioPackets.ShortFramesKeepLateDependentsAcrossAPause',
    'AudioPackets.ASeekSeparatesShortFramesFromTheNextBurst',
    'AudioPackets.ACompleteBurstNeedsNeitherLookaheadNorEndOfInput',
    'AudioPackets.AnExplicitEndDiscardsATrailingShortUnit',
    'AudioPackets.AShortUnitCannotExtendAcrossADiscontinuity',
    'AudioPackets.ThePlayerBreaksShortUnitsOnlyForSkippedPackets',
    'AudioPackets.RetryingATailAfterDrainingKeepsOneCopy',
    'AudioPackets.RawLayoutFollowsTheChannelCountAfterAReset',
    'AudioPackets.AShortSetCannotCrossSources',
    'AudioPackets.ASourceChangeDrainsTheLastIndependentBeforeRetrying',
    'AudioPacketQueue.ResumeFinishesTheOldFrameBeforeTheChange',
)
EXPECTED = {
    'audio-change-first': (TESTS[20],),
    'positive': (),
    'eac3-cross-group': (TESTS[1],),
    'eac3-lose-header-time': (TESTS[4],),
    'eac3-overwrite': (TESTS[6],),
    'eac3-no-end': (TESTS[5], TESTS[6], TESTS[8]),
    'audio-drain-interrupted': (TESTS[8],),
    'audio-drain-repeated': (TESTS[8],),
    'audio-close-no-cancel': (TESTS[9],),
    'audio-close-no-resume': (TESTS[9],),
    'audio-close-outside-drain': (TESTS[9], TESTS[10]),
    'audio-close-no-wake': (TESTS[9],),
    'eac3-lose-fragment': (TESTS[2], TESTS[3], TESTS[4], TESTS[13]),
    'eac3-ignore-late-dependent': (TESTS[10], TESTS[13], TESTS[15], TESTS[16]),
    'eac3-delay-full-burst': (
        TESTS[7], TESTS[10], TESTS[11], TESTS[12], TESTS[13], TESTS[14], TESTS[15], TESTS[16],
        TESTS[18],
    ),
    'eac3-keep-short-on-seek': (TESTS[11], TESTS[13], TESTS[14], TESTS[15]),
    'eac3-keep-short-at-end': (TESTS[13],),
    'eac3-keep-short-on-format': (TESTS[12],),
    'eac3-cross-source': (TESTS[14], TESTS[18], TESTS[19]),
    'eac3-rejoin-gap': (TESTS[14], TESTS[16]),
    'eac3-extend-split-gap': (TESTS[13],),
    'eac3-no-source-drain': (TESTS[19],),
    'eac3-lose-source-hint': (TESTS[19],),
    'eac3-allow-player-gap': (TESTS[15],),
    'eac3-stale-layout': (TESTS[17],),
}


def verdict(log, name, count):
    bad = EXPECTED[name]
    if len(bad) != count:
        return 'failure count disagrees with the mutation'
    lines = log.read_text(encoding='utf-8').splitlines()
    if not lines or not re.fullmatch(rf'== exit {int(bool(bad))} after [0-9]+ s', lines[-1]):
        return 'missing or wrong final exit status'
    if sum(line.startswith('== exit ') for line in lines) != 1:
        return 'multiple runs in one log'
    starts = [line.split()[3] for line in lines if line.startswith('[ RUN      ] ')]
    complete = re.findall(r'^\[ +(OK|FAILED) +\] (\w+\.\w+) \(\d+ ms\)$', '\n'.join(lines), re.M)
    passed = f'[  PASSED  ] {len(TESTS) - count} tests.'
    if sorted(starts) != sorted(TESTS) or sorted(n for _, n in complete) != sorted(TESTS):
        return 'unexpected, duplicate or missing test'
    if lines.count(passed) != 1 or sorted(n for status, n in complete if status == 'FAILED') != sorted(bad):
        return 'unexpected test result'
    listed = sorted(line[13:] for line in lines if re.fullmatch(r'\[  FAILED  \] \w+\.\w+', line))
    if listed != sorted(bad):
        return 'wrong list of failed tests'
    return ''


if __name__ == '__main__':
    try:
        reason = verdict(Path(sys.argv[1]), sys.argv[2], int(sys.argv[3]))
    except (OSError, UnicodeError, IndexError, KeyError, ValueError):
        reason = 'invalid log or request'
    if reason:
        print('FAILED', reason)
        sys.exit(1)
    print(f'PASSED {len(TESTS)} packet tests, {sys.argv[3]} expected failures')
