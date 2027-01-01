#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""joins_test.py <libbluray tree> <libudfread tree> <work folder>: where one clip of a film goes on in the next one, on
discs made here: one transport stream (video, two sounds, subtitles and their clock; each unit with its number in it),
with the sound multiplexed 0.7 s after the video and the subtitles a second ahead of it, cut in two files at a picture. With
connection condition 6 nothing of it may be missing at the cut; with any other, with a play item that does not go
on where the one before ends, after a still and after a seek, a unit from before IN or after OUT is left out as ever.
And the same with each change of MUTANTS, which it must catch with so many failed checks."""
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bdlib import HERE, JOBS, Library

CHECKS = 66
B, F = 'bluray.c', 'decoders/m2ts_filter.c'
MUTANTS = [
    ('in-before', B, 12, '''        m2ts_filter_go_on(st->m2ts_filter, filter);
''', ''),
    ('out-before', B, 4, '''                return -1;
            }
        }
    }
    return (int64_t)clip->out_time << 1;''', '''                break;
            }
        }
    }
    return (int64_t)clip->out_time << 1;'''),
    ('any-condition', B, 12, '''.connection_condition == 6 &&''', '''.connection_condition > 0 &&'''),
    ('any-clock', B, 10, '''    return (a > b ? a - b : b - a) <= ONE_STREAM_STEP;''', '''    return 1;'''),
    ('exact-clock', B, 6, '''    return (a > b ? a - b : b - a) <= ONE_STREAM_STEP;''', '''    return a == b;'''),
    ('still-goes-on', B, 3, '''clip->still_mode == BLURAY_STILL_NONE && ''', ''),
    ('end-not-asked', B, 2, '''                _is_near(clip->out_time, atc->stc_seq[id - atc->offset_stc_id].presentation_end_time)) {''',
     '''                1) {'''),
    ('video-only', F, 12, '''        if (_pid_in_list(p->wipe_pid, *pid)) {
            M2TS_TRACE("Pid 0x%04x goes on''', '''        if (*pid < 0x1100) {
            M2TS_TRACE("Pid 0x%04x goes on'''),
]

START = 600 * 90000         # the first picture, 90 kHz
FRAME, GOP = 3600, 25      # 25 pictures a second, one of random access in each
SECONDS, CUT = 10, 4       # of the film, and of the first file
SOUND = 2880               # 32 ms
VIDEO, AUDIO, STEREO, PG, PCR = 0x1011, 0x1100, 0x1101, 0x1200, 0x1001
NAMES = {VIDEO: 'video', AUDIO: 'sound', STEREO: 'second sound', PG: 'subtitles'}


def be(n, v):
    return v.to_bytes(n, 'big')


def pes(pts, body, video=False):
    stamp = bytes([0x21 | (pts >> 29) & 0xe]) + be(2, (pts >> 14) & 0xfffe | 1) + be(2, (pts << 1) & 0xfffe | 1)
    return (b'\0\0\1\xe0' + be(2, 0) if video else b'\0\0\1\xbd' + be(2, len(body) + 8)) + b'\x84\x80\x05' + stamp + body


# the units: when each is multiplexed, its PID, its time, how many packets, and the time from one of them to the next
def units():
    out = []
    for n in range(SECONDS * 25):
        out.append((n * FRAME, VIDEO, n * FRAME, 24 if n % GOP == 0 else 6, 50))
    for n in range(SECONDS * 90000 // SOUND):
        # 0.7 s after the video of its time, in three packets that the cut comes between; the second one 0.3 s
        out.append((n * SOUND + 63000, AUDIO, n * SOUND, 3, SOUND // 3))
        out.append((n * SOUND + 27000, STEREO, n * SOUND, 1, 0))
    for n in range(1, SECONDS * 2 - 2):
        out.append((max(0, n * 45000 + 9000 - 90000), PG, n * 45000 + 9000, 2, 50))
    return out


def packets():
    """the stream: for each packet, its bytes, the unit it is of and when it is multiplexed"""
    out, counter = [], {}

    def packet(pid, control, first, body, unit, at):
        counter[pid] = (counter.get(pid, -1) + (control & 0x10 > 0)) & 15
        out.append((be(4, len(out) & 0x3fffffff) + b'\x47' + be(2, pid | (0x4000 if first else 0)) +
                    bytes([control | counter[pid]]) + body, unit, at))

    pieces, numbers = [], {}
    for at, pid, time, count, step in units():
        number = numbers[pid] = numbers.get(pid, -1) + 1
        room = count * 184 - len(pes(START + time, b'', pid == VIDEO))
        body = pes(START + time, (be(4, number) * (room // 4 + 1))[:room], pid == VIDEO)
        pieces += [(at + n * step, pid, number, n, time, body[n * 184:(n + 1) * 184]) for n in range(count)]
    clock = -1
    for at, pid, number, n, time, body in sorted(pieces):
        if at // 9000 > clock:
            clock = at // 9000
            packet(PCR, 0x20, False, bytes([183, 0x10]) + be(6, (START + clock * 9000 - 45000) << 15 | 0x7e00) +
                   b'\xff' * 176, None, at)
        packet(pid, 0x10, n == 0, body, (pid, number, n, time), at)
    return out


def stream_entry(pid, coding, attribute, lang=b''):
    return bytes([9, 1]) + be(2, pid) + bytes(6) + (bytes([5, coding, attribute]) + (lang or bytes(3)))[:6].ljust(6, b'\0')


# items: the clip, IN, OUT (seconds of the film), the connection condition, a still of a second
def playlist(items):
    out = b''
    for clip, begin, end, condition, still in items:
        stn = bytes(2) + bytes([1, 2, 1, 0, 0, 0, 0, 0]) + bytes(4) + stream_entry(VIDEO, 0x1b, 0x61) + \
            stream_entry(AUDIO, 0x81, 0x61, b'eng') + stream_entry(STEREO, 0x81, 0x31, b'eng') + \
            bytes([9, 1]) + be(2, PG) + bytes(6) + bytes([5, 0x90]) + b'eng' + b'\0'
        item = b'%05dM2TS' % clip + be(2, condition) + b'\0' + be(4, START // 2 + round(begin * 45000)) + \
            be(4, START // 2 + round(end * 45000)) + bytes(8) + b'\0' + bytes([still]) + be(2, still) + be(2, len(stn)) + stn
        out += be(2, len(item)) + item
    body = bytes(2) + be(2, len(items)) + be(2, 0) + out
    info = b'\0' + b'\1' + bytes(2) + bytes(8) + bytes(2)
    head = 40 + 4 + len(info)
    lists = be(4, len(body)) + body
    return b'MPLS0200' + be(4, head) + be(4, head + len(lists)) + be(4, 0) + bytes(20) + be(4, len(info)) + info + lists + \
        be(4, 2) + be(2, 0)


# entries: (time, 90 kHz, and packet) of each picture of random access; begin and end: seconds of the film
def clipinfo(count, begin, end, entries):
    clip = bytes(2) + bytes([1, 1]) + be(4, 0) + be(4, 6000000) + be(4, count) + bytes(128) + be(2, 0)
    clip = be(4, len(clip)) + clip
    sequence = b'\0' + b'\1' + be(4, 0) + bytes([1, 0]) + be(2, PCR) + be(4, 0) + \
        be(4, START // 2 + round(begin * 45000)) + be(4, START // 2 + round(end * 45000))
    sequence = be(4, len(sequence)) + sequence
    streams = b''.join(be(2, pid) + (bytes([21, coding, attribute]) + rest).ljust(22, b'\0') for pid, coding, attribute, rest in
                       ((VIDEO, 0x1b, 0x61, b'\x30'), (AUDIO, 0x81, 0x61, b'eng'), (STEREO, 0x81, 0x31, b'eng')))
    streams += be(2, PG) + (bytes([21, 0x90]) + b'eng').ljust(22, b'\0')
    program = b'\0' + b'\1' + be(4, 0) + be(2, 0x100) + bytes([4, 0]) + streams
    program = be(4, len(program)) + program
    coarse = fine = b''
    for n, (time, packet) in enumerate(entries):
        at = (START + time) // 2
        coarse += be(8, n << 46 | (at >> 18 & 0x3fff) << 32 | packet)
        fine += be(4, 1 << 28 | (at >> 8 & 0x7ff) << 17 | packet & 0x1ffff)
    table = be(4, 4 + len(coarse)) + coarse + fine
    cpi = be(2, 1) + b'\0\1' + be(12, VIDEO << 80 | 1 << 66 | len(entries) << 50 | len(entries) << 32 | 14) + table
    cpi = be(4, len(cpi)) + cpi
    a = 40 + len(clip)
    b = a + len(sequence)
    c = b + len(program)
    return b'HDMV0200' + be(4, a) + be(4, b) + be(4, c) + be(4, c + len(cpi)) + be(4, 0) + bytes(12) + clip + sequence + \
        program + cpi + be(4, 0)


# the play items of each playlist. 0 is the film; what is not said is the connection condition 6
def playlists():
    return {
        'goes on': [(0, 0, CUT, 1, 0), (1, CUT, SECONDS, 6, 0)],
        # OUT as the time of the last picture, not of its end
        'goes on, a picture before': [(0, 0, CUT - 0.04, 1, 0), (1, CUT, SECONDS, 6, 0)],
        'condition 5': [(0, 0, CUT, 1, 0), (1, CUT, SECONDS, 5, 0)],
        'condition 1': [(0, 0, CUT, 1, 0), (1, CUT, SECONDS, 1, 0)],
        # the clips of the film in another order, said to be one stream
        'another order': [(1, CUT, SECONDS, 1, 0), (0, 0, CUT, 6, 0)],
        'from a time after': [(0, 0, CUT, 1, 0), (1, CUT + 1, SECONDS, 6, 0)],
        'after a still': [(0, 0, CUT, 1, 1), (1, CUT, SECONDS, 6, 0)],
        # the first one says that it goes on after OUT
        'cut before its end': [(2, 0, CUT, 1, 0), (1, CUT, SECONDS, 6, 0)],
    }


def disc(root, stream):
    root = root / 'BDMV'
    for name in ('PLAYLIST', 'CLIPINF', 'STREAM'):
        (root / name).mkdir(parents=True)
    index = (be(4, 0x40000000) + be(2, 0x4000) + bytes(6)) * 2 + be(2, 0)
    (root / 'index.bdmv').write_bytes(b'INDX0200' + be(4, 78) + be(4, 0) + bytes(24) + be(4, 34) + bytes(34) +
                                      be(4, len(index)) + index)
    (root / 'MovieObject.bdmv').write_bytes(b'MOBJ0200' + be(4, 0) + bytes(28) + be(4, 6) + bytes(6))
    for n, items in enumerate(playlists().values()):
        (root / 'PLAYLIST' / ('%05d.mpls' % n)).write_bytes(playlist(items))
    # the cut: the first packet of the picture of random access at CUT, at the start of a unit of the disc as the files begin
    # (the packets before it in its unit go to the first file, filled up with nothing)
    cut = next(n for n, (_, unit, _) in enumerate(stream) if unit == (VIDEO, CUT * 25, 0, CUT * 90000))
    null = b'\0' * 4 + b'\x47\x1f\xff\x10' + b'\xff' * 184
    for n, (part, begin, end, says) in enumerate(((stream[:cut], 0, CUT, CUT), (stream[cut:], CUT, SECONDS, SECONDS),
                                                  (stream[:cut], 0, CUT, CUT + 2))):
        data = b''.join(p for p, _, _ in part)
        data += null * (-len(part) % 32)
        entries = [(unit[3], at) for at, (_, unit, _) in enumerate(part)
                   if unit and unit[0] == VIDEO and unit[1] % GOP == 0 and unit[2] == 0]
        (root / 'STREAM' / ('%05d.m2ts' % n)).write_bytes(data)
        (root / 'CLIPINF' / ('%05d.clpi' % n)).write_bytes(clipinfo(len(data) // 192, begin, says, entries))
    return cut


def read(program, root, number, how, ticks, out):
    r = subprocess.run([program, root, str(number), how, str(ticks), out], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       timeout=60)
    if r.returncode or not r.stdout.startswith(b'JOINS READ'):
        return None
    data = out.read_bytes()
    out.unlink()
    got = {pid: [] for pid in NAMES}
    for at in range(0, len(data), 192):
        pid = (data[at + 5] & 0x1f) << 8 | data[at + 6]
        if pid in got:
            got[pid].append(data[at:at + 192])
    return got


def run(program, root, stream, cut, work):
    """each failed check, and how many there were"""
    fails, checks = [], 0
    whole = {pid: [p for p, unit, _ in stream if unit and unit[0] == pid] for pid in NAMES}

    # what the filter leaves of a play item: what begins in it, from IN on and not after OUT
    def left(part, begin, end):
        out = {pid: [] for pid in NAMES}
        passing = {pid: False for pid in NAMES}
        for p, unit, _ in part:
            if not unit:
                continue
            pid, _, n, time = unit
            if n == 0:
                late = time >= end * 90000 if pid == PG else time > end * 90000
                passing[pid] = not late and (passing[pid] or time >= begin * 90000)
            if passing[pid]:
                out[pid].append(p)
        return out

    files = {0: stream[:cut], 1: stream[cut:], 2: stream[:cut]}
    for number, (name, items) in enumerate(playlists().items()):
        one = name.startswith('goes on')
        apart = [left(files[clip], begin, end) for clip, begin, end, _, _ in items]
        expected = whole if one else {pid: apart[0][pid] + apart[1][pid] for pid in NAMES}
        if one:
            # the last play item ends at its OUT
            expected = {pid: [p for p, unit, _ in stream if unit and unit[0] == pid and unit[3] <= SECONDS * 90000]
                        for pid in NAMES}
        if name == 'cut before its end':
            # what is before IN is of the first file there too; the first one is cut at OUT
            going = {pid: [p for p, unit, _ in files[1] if unit and unit[0] == pid] for pid in NAMES}
            expected = {pid: apart[0][pid] + (apart[1][pid] if pid == PG else going[pid]) for pid in NAMES}
        for how in ('read', 'ext'):
            if how == 'ext' and items[0][4]:
                continue
            got = read(program, root, number, how, 0, work / ('%d-%s.out' % (number, how)))
            for pid, what in NAMES.items():
                checks += 1
                if got is None or got[pid] != expected[pid]:
                    fails.append('FAIL %s, %s: %s: %s of %d packets' %
                                 (name, how, what, 'none' if got is None else len(got[pid]), len(expected[pid])))
    # a seek to the second play item: as if there were nothing before it
    for how in ('read', 'ext'):
        checks += 1
        got = read(program, root, 0, how, CUT * 90000, work / ('seek-%s.out' % how))
        apart = left(files[1], CUT, SECONDS)
        if got is None or any(got[pid] != apart[pid] for pid in NAMES):
            fails.append('FAIL a seek to the join, %s' % how)
    # the checks have something to see: the cut is in the middle of the sound and of its unit, with subtitles before it
    checks += 4
    lead = [unit for _, unit, _ in stream[cut:] if unit and unit[0] == AUDIO and unit[3] < CUT * 90000]
    ahead = [unit for _, unit, _ in stream[:cut] if unit and unit[0] == PG and unit[3] >= CUT * 90000]
    fails += ['FAIL the disc: %s' % what for ok, what in (
        (len(lead) in range(63, 69), 'the sound before the cut in the second file'),
        (lead and lead[0][2] != 0, 'a unit in both files'),
        (len(ahead) == 4, 'subtitles ahead'),
        (cut % 32 != 0, 'a first file that ends in a unit of the disc')) if not ok]
    return fails, checks


def main():
    tree, udf, work = map(Path, sys.argv[1:4])
    library = Library('JOINS', tree, udf, work)
    test = library.test(HERE / 'joins_test.c')
    stream = packets()
    root = work / 'disc'
    cut = disc(root, stream)

    def judge(name, changed=None):
        program = library.link(name, test, changed)
        folder = work / (name + '.d')
        folder.mkdir()
        out = run(program, root, stream, cut, folder)
        program.unlink()
        return out

    fails, checks = judge('after')
    if fails or checks != CHECKS:
        print('\n'.join(fails))
        sys.exit('FAILED: joins, %d of %d checks failed' % (len(fails), checks))
    print('PASSED: joins, %d checks' % checks)

    def mutant(m):
        name, file, want, old, new = m
        changed = library.change(name, file, old, new)
        if not changed:
            return name, want, -1, 'the change does not apply'
        fails, _ = judge(name, (file, changed))
        return name, want, len(fails), fails[0] if fails else 'nothing failed'

    wrong = 0
    with ThreadPoolExecutor(JOBS) as pool:
        for name, want, got, what in pool.map(mutant, MUTANTS):
            good = got == want and got > 0
            wrong += not good
            print('%s %s: %d of %d; %s' % ('CAUGHT' if good else 'WRONG ', name, got, want, what))
    if wrong:
        sys.exit('FAILED: %d changes not caught as they should be' % wrong)
    print('ALL PASSED: joins and %d negative controls' % len(MUTANTS))


main()
