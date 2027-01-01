#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Check the individual assertions of cacheturns_test.cpp, in order.
# A # stands for one measurement. The FAILED summary is never an assertion.
import re
import sys
from pathlib import Path

JUMP = '# MiB and # moves where they are free, # and # where each is a request'
MOVE = '# KiB at 10 MB/s, # at 200, # not known'
HALF = 'jump: with free moves the reader waits for less than half as much (' + JUMP + ')'
WORTH = 'jump: and each move is worth it (' + JUMP + ')'
SLOW = 'a move of the source: a slow one goes at once where the reader waits (' + MOVE + ')'
MISSES = 'a jump of a reader that takes ahead: each new place misses once (# in 48 visits)'
TWO = 'subtitles far on each time: by turns between two zones at first'
THREE = 'subtitles far on each time: a third zone within a few of them'
FOUR = 'subtitles far on each time: with four zones the video and the sound keep theirs (# misses in 60 visits)'
AHEAD = ('a jump of a reader that takes ahead: by turns before it', MISSES, MISSES, TWO, THREE, FOUR)
READER_RATE = 'the rates of the readers, measured: # MiB/s together (1.875000 expected)'
AHEAD_RATE = 'by turns the rates of a reader that takes ahead are what it uses: # MiB/s together (1.600000 expected; it took # MiB)'
HOLDS = 'by turns a zone filled as far as it can keeps what its reader comes back to, 16 MiB behind where its reads stopped (# handshakes)'
BEFORE = 'a reader that takes ahead and goes back each time to where it went to before: no turns'
TOO_FAR = 'eight quick returns 1.5 MiB before where the reader left each zone: no turns'
BACK = 'a reader that asks for 2 MiB at once, back 3 MiB before where its reads stopped: no turns'
TAKES = (
    'a reader that takes all that its zone holds, up to 16 MiB at once, and comes back past where it went to: no turns at the fifth quick return, the turns at the sixth',
    'a reader that asks for 2 MiB at once, back 1.5 MiB before where its reads stopped: no turns at the fifth return, the turns at the sixth',
    'rates: the turns (a reader that takes ahead)', AHEAD_RATE,
    'hold: the turns (a reader that takes ahead)', HOLDS,
    'seconds: the turns (a reader that takes ahead)',
    'by turns the zones hold for a reader that took all they hold what lies past where it went to (# MiB, 16 expected)',
)
BEHIND = 'runs: the reader behind goes on into the zone ahead without the cache thread (# handshakes, 2 MiB into it)'
STOPS = 'runs: the zone behind stops at the start of the zone ahead, its last chunk past it at most (nothing fetched twice; it ends # past it)'
KEPT = 'runs: kept while the leader has 3 s of room (27 MiB apart), and a return 0.5 MiB behind the place is read there'
START = 'runs: the zone ahead keeps its start for the place behind before the zone behind reaches it (from # past it, the leader 10 MiB into it)'
LINKED = 'runs: linked, the zone ahead keeps the data after the zone behind while the leader has 3 s of room (26 MiB apart, from # past the zone behind)'
NO_HOLD = (BEHIND, STOPS, KEPT, START, LINKED, HOLDS)
WAITING = 'plan: the zone the reader waits in counts as empty'
SEEK = 'reads: after a seek of the reader, from the chunk size'
LONGER = 'reads: a move does not make them longer'
HALVE = 'reads: back to half at each slow one, down to the chunk size'
LATENCY = 'reads: not where each takes 50 ms'
WAIT = 'cache-turns-no-wait-past-its-zone'

EXPECTED = {
    'reference': (),
    'cache-turns-before': (
        'jump: by turns before it', 'jump: by turns before it', HALF, WORTH, *AHEAD, SLOW,
        'the turns at the sixth quick return',
        'a line of the log says the turns began',
        'six quick returns after it begin the turns',
        'six quick returns 1.9 MiB past and 0.9 MiB before where the reader left: the turns',
        'three places: the turns, in the four zones of the memory shared out',
        'by turns the reader changes zone without the cache thread (# handshakes)',
        "by turns the zone read is the reader's",
        'by turns a place no zone holds is asked of the cache thread',
        'two places: the turns',
        'by turns the source moves to the end of the zone under half of its time',
        'until measured the zones share the rate of the stream (#)', READER_RATE,
        'a place at the end of the file: the turns',
        'by turns the zone that holds the file to its end gives its reader the end of the file',
        'the turns (places 12 MiB apart)',
        'a place 12 MiB ahead that the zone read also holds goes to its own zone',
        'the turns (before staying)', 'the turns (before the source fails)',
        'two zones by turns (A left first)', 'two zones by turns (B left first)',
        'runs: the turns, a zone for each place (12 MiB apart)', BEHIND, STOPS,
        'runs: the zone ahead keeps its start for the place behind, further back than its own 8 MiB (its reader 12 MiB past it)',
        KEPT, 'runs: the turns, a zone for each place (12 MiB apart, filled ahead)', START, LINKED,
        'runs: the turns (places 30 MiB apart)',
        'runs: too far apart, the zone ahead keeps nothing for the place behind and fills ahead of its reader (# MiB ahead)',
        'runs: the turns (places 64 MiB apart)',
        'runs: a place 1 MiB past the data of its zone waits there while the cache thread fills it (# handshakes, # waits)',
        'runs: 3 MiB past it is a new place, asked of the cache thread', *TAKES),
    'cache-turns-at-the-third-return': (
        'no turns after five quick returns', 'a return after reading 5 MiB ends the count of quick returns',
        READER_RATE, *TAKES[:5], *TAKES[6:]),
    'cache-turns-returns-anywhere': (
        'eight quick returns 2.5 MiB past where the reader left each zone: no turns', TOO_FAR, BEFORE, BACK, TAKES[1]),
    'cache-turns-short-not-taken': (
        'plan: the zone filled, safe, leaves the source to a short one',
        'plan: the time of a zone is at the rate of its own reader', WAITING),
    'cache-turns-short-taken-unsafe': (
        'plan: a zone filled that is not yet safe keeps the source while another is short',
        'plan: the reader waits in another zone: the zone filled keeps the source until it is safe',
        'jump: the reader got what it asked for in each place', 'jump: the reader got what it asked for in each place',
        MISSES, MISSES, TWO, FOUR, SLOW),
    'cache-turns-back-not-first': (
        'plan: the reader waits in the zone written just before: the source goes back to it at once',),
    'cache-turns-free-move-not-taken': (
        'plan: a free move: the source goes to the zone the reader waits in once the one filled got enough', HALF, SLOW),
    'cache-turns-free-move-each-chunk': (WORTH, SLOW),
    'cache-turns-worth-whatever-the-network': (SLOW,),
    'cache-turns-subtitles-end-the-count': (THREE, FOUR),
    'cache-turns-free-move-nobody-waits': ('plan: a free move: only for a reader that waits', SLOW),
    'reads-never-grow': ('reads: they grow while they go on in one place',
                         "reads: after a move of the cache's own, from four chunks", SEEK, LONGER, HALVE),
    'reads-long-at-a-seek': (SEEK, LONGER, LATENCY),
    'reads-long-of-a-slow-network': (LATENCY, HALVE),
    'reads-long-without-room': ('reads: the chunk size where a long one has no room',),
    'cache-turns-never-waits': ('plan: no zone filled while every zone holds over half of its time',),
    'cache-turns-tie-not-the-reader': ("plan: on a tie the reader's zone first",),
    'cache-turns-waiting-not-empty': (WAITING,),
    'cache-turns-fills-the-end': ('plan: neither a full zone nor one at the end of the file is filled',),
    'cache-turns-rates-not-measured': (READER_RATE, AHEAD_RATE),
    'cache-turns-never-end': ('the turns end once the reader reads one place for 24 MiB',),
    'cache-turns-victim-written-longest-ago': (
        FOUR, 'by turns a miss takes the zone the reader left longest ago (B left first)',
        'the zone the reader left last keeps its place (B left first)'),
    'cache-turns-victim-visited-last': (HALF, WORTH, MISSES, MISSES, FOUR),
    'cache-turns-empty-zone-placed': (
        'three places: a zone that holds no data takes no place (# empty; the zone filled holds a place each time)',),
    'cache-turns-reader-never-goes-on': (STOPS,),
    WAIT: ('a seek just past the data of its zone waited in the zone, not for the cache thread',),
    'cache-turns-run-behind-not-kept': (START,),
    'cache-turns-no-hold': NO_HOLD,
    'cache-turns-hold-only-when-safe': (LINKED,),
    'cache-turns-hold-at-the-cursor': (KEPT, HOLDS),
    'cache-lead-never': AHEAD + TAKES,
    'cache-lead-back-to-the-entry': (BEFORE,),
    'cache-lead-unbounded': (TOO_FAR, BACK, TAKES[1]),
    'cache-lead-reads-counted': TAKES,
    'cache-lead-went-from-the-cursor': (AHEAD_RATE,),
    'cache-lead-at-the-cursor': TAKES,
    'cache-lead-held-from-the-cursor': (HOLDS,),
    'cache-hold-not-kept': (
        'hold: at 4 MiB, 16 MiB kept behind the reader (room #)',
        'hold: the writes stop where they would take the data held', 'hold: let go, 8 MiB behind again',
        'hold: a hold the zone no longer holds keeps nothing', 'hold: a hold ahead of the reader keeps nothing more',
        *NO_HOLD),
    'cache-hold-kept-after-a-reset': ('hold: a Reset() to a position not held lets it go',),
}


def matches(line, pattern):
    return re.fullmatch(re.escape(pattern).replace(r'\#', r'\d+(?:\.\d+)?'), line)


def verify(log, name, count):
    expected = EXPECTED.get(name)
    if expected is None or count != str(len(expected)):
        raise ValueError('unexpected name or failure count in the inventory')
    raw = Path(log).read_text()
    lines = raw.splitlines()
    # Only this mutant ends in Driver::Seek() at the first five-second wait.
    total = 38 if name == WAIT else 141
    summary = f'FAILED: {count} of {total}' if expected else f'ALL PASSED: {total} of {total}'
    if (len(lines) < 2 or not raw.endswith('\n') or lines[-2] != summary or
            not re.fullmatch(r'== exit %d after \d+ s' % bool(expected), lines[-1])):
        raise ValueError('missing or incorrect summary or exit')
    failed = [s[6:] for s in lines[:-2] if s.startswith('FAIL: ')]
    other = [s for s in lines[:-2] if not s.startswith('FAIL: ')]
    reports = ['a jump: ' + JUMP]
    if name != WAIT:
        reports.append('a move: ' + MOVE)
    if len(other) != len(reports) or not all(matches(s, p) for s, p in zip(other, reports)):
        raise ValueError('missing measurements or unexpected output')
    if len(failed) != len(expected):
        raise ValueError(f'{len(failed)} failed assertions, expected {count}')
    for index, (line, pattern) in enumerate(zip(failed, expected), 1):
        if not matches(line, pattern):
            raise ValueError(f'unexpected assertion {index}: {line[:140]}')
    return summary


if __name__ == '__main__':
    try:
        print(verify(*sys.argv[1:]))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
