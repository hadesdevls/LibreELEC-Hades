#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# netcache_check.py <t> [--old <t of the code before>] [--only a,b] [--jobs n] [--out dir]: runs the scenarios of
# netcache_test.cpp (Kodi's file cache read over a network with latency, in real time; issue #51), a few at a time,
# and judges them.
# - Every scenario: every byte read is the file's, nothing failed, it ended in time, the source was read where it
#   was left (no gap).
# - One reader (one-*): the turns never begin, the cache settled before each seek of the user, and the seeks and reads
#   of the source are those of Kodi's double cache (GOLDEN: one place, the user's seeks, the probes of a demuxer; the
#   cache read as before is the reference; where the first seek comes at the opening, with the read that races it
#   on either side, as with the code before: OPENING_RACE). The quick ones (one-*-quick: the next seek at once,
#   wherever the cache thread is) depend on its timing: their numbers of LIMITS are those of the cache as before.
# - Several places (many-*): the numbers of LIMITS (time to play 25 s, plus an initial 8 s and a seek for
#   many-smb-4reg-1024, the waits, the requests or reads of the
#   source and what it sent), each at most what the cache as before gave, and where it did worse by far, well under it.
# - The *-ff ones read as FFmpeg's demuxer of an MP4 reads over a network protocol: its buffer is made twice the
#   largest gap between the tracks, up to 16 MiB (ff_configure_buffers_for_index()), so it takes all that the cache
#   holds ahead, up to that, uses a little and comes back behind where its reads stopped. The others read through
#   a buffer of 64 KiB, as Kodi's other demuxers do.
# With --old, the same scenarios against the code before, at the same time, side by side: the seeks and reads of the
# source of each scenario of one reader must be the same (of a quick one: the same seeks and requests, each where it
# was before and as much read, up to two chunks either way), and the numbers are printed for both.
# Prints FAIL lines and "NETCACHE PASSED: n of n" last.
import os
import subprocess
import sys
import threading

# The seeks and reads of the source with one reader: (where it was asked from, a new HTTP request, reads, bytes) for
# each seek of the source. Kodi's double cache as it was (the code before the turns) gives these; also with two
# places read together in one zone (many-http-inter-256 and its -ff: the turns never begin).
GOLDEN = {
    'one-http-linear': [(0, 1, 749, 98127443)],
    'one-smb-linear': [(0, 1, 749, 98127443)],
    'one-http-plain': [(0, 1, 749, 98127443)],
    'one-http-seeks-64': [
        (0, 1, 1, 131072), (195843217, 1, 2, 204800), (131072, 0, 493, 64618496), (97922643, 1, 470, 61603840),
        (64749568, 0, 270, 35389440), (159526483, 0, 279, 36521534), (101185476, 1, 470, 61603840),
        (16320874, 1, 470, 61603840),
    ],
    'one-smb-seeks-64': [
        (0, 1, 1, 131072), (195843217, 0, 2, 204800), (131072, 0, 493, 64618496), (97922643, 0, 470, 61603840),
        (64749568, 0, 270, 35389440), (159526483, 0, 279, 36521534), (101185476, 0, 470, 61603840),
        (16320874, 0, 470, 61603840),
    ],
    'one-http-seeks-256': [
        (0, 1, 1, 131072), (195843217, 1, 2, 204800), (131072, 0, 1495, 195916945), (39167964, 1, 1197, 156880053),
        (16320874, 1, 1046, 137101312),
    ],
    'one-http-pingpong': [
        (0, 1, 496, 65011712), (130766605, 1, 256, 33554432), (9996435, 1, 256, 33554432), (164321037, 0, 0, 0),
        (43550867, 0, 0, 0), (164321037, 0, 0, 0), (43550867, 0, 0, 0), (164321037, 0, 0, 0),
        (43550867, 0, 214, 28049408),
    ],
    'one-http-mkvopen': [
        (0, 1, 3, 393216), (192902289, 1, 24, 3145728), (393216, 0, 253, 33161216), (33554432, 0, 0, 0),
        (33554432, 0, 290, 38010880),
    ],
    'one-http-tsseek': [
        (0, 1, 546, 71565312), (187659409, 1, 64, 8388608), (71565312, 0, 0, 0), (71565312, 0, 0, 0),
        (71565312, 0, 0, 0), (71565312, 0, 0, 0), (98127443, 1, 494, 64749568),
    ],
    'many-http-inter-256': [(0, 1, 1496, 196048017)],
    'one-http-linear-ff': [(0, 1, 749, 98127443)],
    'one-smb-linear-ff': [(0, 1, 749, 98127443)],
    'one-http-seeks-64-ff': [
        (0, 1, 1, 131072), (195843217, 1, 2, 204800), (131072, 0, 515, 67502080), (97922643, 1, 516, 67633152),
        (67633152, 0, 299, 39190528), (165555795, 0, 233, 30492222), (106823680, 0, 473, 61997056),
        (16320874, 1, 516, 67633152),
    ],
    'one-http-pingpong-ff': [
        (0, 1, 516, 67633152), (130766605, 1, 256, 33554432), (9996435, 1, 256, 33554432), (164321037, 0, 0, 0),
        (43550867, 0, 0, 0), (164321037, 0, 0, 0), (43550867, 0, 0, 0), (164321037, 0, 0, 0),
        (43550867, 0, 260, 34078720),
    ],
    'many-http-inter-256-ff': [(0, 1, 1496, 196048017)],
}

# The scenarios whose first seek of the source comes at the opening (a header at the end, the probes of a Matroska):
# it comes just as the cache thread ends a read, and falls before or after its next one from run to run, with the
# code before too (mkvopen: 3 runs in 12 of the code before with a read less, 1 in 12 of the code now; seeks-64:
# one more). Such a run is the GOLDEN one with that read moved: one more or one less before the seek, and the
# source back where that read ended, with one less or one more there; every other seek and read the same.
OPENING_RACE = {'one-http-seeks-64', 'one-smb-seeks-64', 'one-http-seeks-256', 'one-http-seeks-64-ff',
                'one-http-mkvopen'}
CHUNK = 131072


def same_reads(name, got, want):
    """The seeks and reads of the source of a run, those of `want` (see OPENING_RACE)"""
    if got == want:
        return True
    if name not in OPENING_RACE or len(got) != len(want) or len(want) < 3 or got[3:] != want[3:] or got[1] != want[1]:
        return False
    d = got[0][2] - want[0][2]
    back = want[0][0] + want[0][3]
    return (abs(d) == 1 and want[2][0] == back and got[0] == (want[0][0], want[0][1], want[0][2] + d,
                                                             want[0][3] + d * CHUNK)
            and got[2] == (back + d * CHUNK, want[2][1], want[2][2] - d, want[2][3] - d * CHUNK))


# The most each may take (wall: seconds to play 25 s from the opening, and to settle where it ends settled; start:
# seconds before playback; stalls; requests: HTTP requests or SMB reads; link: bytes the source sent; thrown: bytes it
# sent that were never read, on a request left; seeks: seeks of the source). The cache as before gave (wall, start,
# stalls, requests, link, thrown): inter-256 27.03, 0.839, 0, 1, 196.0 MB, 0 (it ends settled, and its wall with it);
# lag5-256 26.89, 1.872, 0, 15, 240.7 MB, 1.0 MB; lag5-64 26.89, 1.872, 0, 17, 248.5 MB, 2.1 MB; 3reg-256 39.49, 8.205,
# 1, 524, 455.1 MB, 170.0 MB; smb-3reg-256 45.90, 7.301, 3, 1492, 195.4 MB; 3reg-64 33.26, 8.236, 0, 560, 415.5 MB,
# 181.7 MB; 3reg-2048 41.23, 8.226, 1, 668, 515.2 MB, 216.4 MB; regions-256 29.23, 4.211, 0, 88, 238.1 MB, 29.2 MB;
# smb-regions-256 39.86, 5.910, 2, 1294, 169.4 MB.
# With FFmpeg's buffer (-ff): inter-256 25.86, 0.835, 0, 1, 196.0 MB, 0; lag5-256 26.87, 1.843, 0, 15, 238.1 MB,
# 1.0 MB; 3reg-256 27.17, 2.137, 0, 15, 292.5 MB, 1.0 MB; smb-3reg-256 40.29, 6.163, 2, 1309, 171.4 MB; 3reg-64
# 27.22, 2.158, 0, 245, 335.7 MB, 78.1 MB. The turns that follow such a reader as one that uses all it takes
# (cache-lead-never) leave 3reg-256 and smb-3reg-256 as they were: on SMB they never begin, over HTTP they end
# after a few seconds. many-smb-3reg-256-ff starts up to two reads of SMB later than before (6.227 s where it was
# 6.163 s): the turns begin there before playback, and the source reads two chunks at a place each time where it
# read one, so at the first frame a place may hold a read that it does not need yet. many-http-3reg-64-ff: with
# 16 MiB a zone its three places do not fit in runs, and what the source sends depends on when each turn ends
# (241 and 289 MB in two runs, with 3 and 5 requests and 2 and 4 MB thrown): what it sends at most what the cache
# before gave, its requests and what it throws well under.
# one-http-pingpong-quick (and its -ff): 3 requests, and a fourth where a chunk of the source crosses the wrap of the
# ring of its zone at 128 MiB just as the reader seeks: CFileCache::Process() writes the part before the wrap, takes
# the seek and drops the rest, and the source goes back for it later (Kodi's own write loop, the same before and now).
MB = 1e6
# jumps-*: the four jumps together (seekwait), with the player's own rule and its queues of 4 s. Kodi before (the
# cache and the rule of 2.0) gave start 2.0, 14.4 s and 8772 reads of SMB (four); 2.3, 22.1, 9416 (four-ff); 0.9, 6.4,
# 6261 and two stops (blocks); 0.8, 2.5, 5318 (usual); 3.4, 16.7 (slow); 3.4, 16.3 (edge). Now 1.5, 9.2, 1964; 1.7,
# 9.4, 2123; 0.5, 1.2, 1015; 0.3, 0.25, 912; 3.1, 16.2; 3.2, 14.2. A source that is not three times as fast as the
# film (slow, edge) has a full queue waited for each time (early).
LIMITS = {
    'jumps-smb-four': {'start': 2.9, 'seekwait': 12.5, 'stalls': 0, 'requests': 5000},
    'jumps-smb-four-ff': {'start': 2.9, 'seekwait': 14, 'stalls': 0, 'requests': 5000},
    'jumps-smb-blocks': {'start': 0.84, 'seekwait': 3, 'stalls': 0, 'requests': 3000},
    'jumps-smb-usual': {'start': 0.75, 'seekwait': 1.6, 'stalls': 0, 'requests': 2000},
    'jumps-smb-slow': {'start': 3.9, 'seekwait': 18.5, 'stalls': 0, 'requests': 1200},
    'jumps-smb-edge': {'start': 3.9, 'seekwait': 17.5, 'requests': 1400},
    # (3.0.1) three jumps close together; 3.0: 14.5 s and four stops of 15 s in all; now 5.3, 12.9 and none
    'jumps-smb-words-ff': {'start': 7, 'seekwait': 15.5, 'stalls': 0, 'requests': 3000},
    # 8 s of playback, a seek and another 25 s. Four positions have to stay supplied.
    'many-smb-4reg-1024': {'wall': 40, 'start': 3, 'stalls': 0, 'seekwait': 3.5,
                           'requests': 5100, 'link': 670 * MB},
    'one-http-pingpong-quick': {'requests': 4, 'seeks': 8, 'link': 133.3 * MB + 2 * 131072},
    'one-http-mkvopen-quick': {'requests': 4, 'seeks': 6, 'link': 73.8 * MB + 2 * 131072},
    'one-http-tsseek-quick': {'requests': 3, 'seeks': 6, 'link': 146.6 * MB + 2 * 131072},
    'one-http-pingpong-quick-ff': {'requests': 4, 'seeks': 8, 'link': 140.65 * MB + 2 * 131072},
    'many-http-inter-256': {'wall': 27.15, 'start': 0.9, 'stalls': 0, 'requests': 1, 'link': 196.1 * MB},
    'many-http-lag5-256': {'wall': 26.95, 'start': 1.9, 'stalls': 0, 'requests': 5, 'link': 215 * MB,
                           'thrown': 1.1 * MB},
    'many-http-lag5-64': {'wall': 26.95, 'start': 1.9, 'stalls': 0, 'requests': 6, 'link': 200 * MB,
                          'thrown': 2.1 * MB},
    'many-http-3reg-256': {'wall': 31, 'start': 5, 'stalls': 0, 'requests': 40, 'link': 230 * MB, 'thrown': 25 * MB},
    'many-smb-3reg-256': {'wall': 35, 'start': 7.4, 'stalls': 0, 'requests': 1150, 'link': 150 * MB},
    'many-http-3reg-64': {'wall': 30, 'start': 5, 'stalls': 0, 'requests': 100, 'link': 380 * MB, 'thrown': 80 * MB},
    'many-http-3reg-2048': {'wall': 31, 'start': 5, 'stalls': 0, 'requests': 40, 'link': 250 * MB, 'thrown': 25 * MB},
    'many-http-regions-256': {'wall': 28, 'start': 3, 'stalls': 0, 'requests': 40, 'link': 215 * MB,
                              'thrown': 18 * MB},
    'many-smb-regions-256': {'wall': 31, 'start': 4.5, 'stalls': 0, 'requests': 1050, 'link': 140 * MB},
    'many-http-inter-256-ff': {'wall': 26.0, 'start': 0.9, 'stalls': 0, 'requests': 1, 'link': 196.1 * MB},
    'many-http-lag5-256-ff': {'wall': 26.95, 'start': 1.9, 'stalls': 0, 'requests': 5, 'link': 215 * MB,
                              'thrown': 1.1 * MB},
    'many-http-3reg-256-ff': {'wall': 27.25, 'start': 2.2, 'stalls': 0, 'requests': 5, 'link': 215 * MB,
                              'thrown': 1.1 * MB},
    'many-smb-3reg-256-ff': {'wall': 33, 'start': 6.3, 'stalls': 0, 'requests': 1100, 'link': 145 * MB},
    'many-http-3reg-64-ff': {'wall': 27.3, 'start': 2.2, 'stalls': 0, 'requests': 10, 'link': 330 * MB,
                             'thrown': 10 * MB},
}


def parse(text):
    r = {'segments': [], 'log': [], 'data': None, 'gaps': 0, 'error': ''}
    for line in text.splitlines():
        if line.startswith('RESULT '):
            for kv in line[7:].split():
                k, v = kv.split('=', 1)
                r[k] = float(v)
        elif line.startswith('SEGMENT '):
            seg = dict(kv.split('=', 1) for kv in line[8:].split())
            r['segments'].append((int(seg['from']), int(seg['request']), int(seg['reads']), int(seg['bytes'])))
        elif line.startswith('LOG '):
            r['log'].append(line[4:].split(' ', 1)[1] if ' ' in line[4:] else '')
        elif line.startswith('DATA '):
            r['data'] = line[5:].strip()
        elif line.startswith('GAP '):
            r['gaps'] += 1
        elif line.startswith('ERROR '):
            r['error'] = line[6:]
    return r


def run(binary, name, out, label):
    env = dict(os.environ)
    env.setdefault('ASAN_OPTIONS', 'detect_leaks=0:quarantine_size_mb=16')
    env.setdefault('UBSAN_OPTIONS', 'print_stacktrace=1')
    try:
        p = subprocess.run([binary, name], capture_output=True, text=True, timeout=400, env=env)
        text, code = p.stdout + p.stderr, p.returncode
    except subprocess.TimeoutExpired as e:
        text, code = (e.stdout or b'').decode(errors='replace') if isinstance(e.stdout, bytes) else (e.stdout or ''), -9
    if out:
        with open(os.path.join(out, '%s.%s.out' % (name, label)), 'w') as f:
            f.write(text)
    r = parse(text)
    r['exit'] = code
    return r


def main():
    args = sys.argv[1:]
    new = args.pop(0)
    old = only = out = None
    jobs = 6
    while args:
        a = args.pop(0)
        if a == '--old':
            old = args.pop(0)
        elif a == '--only':
            only = args.pop(0).split(',')
        elif a == '--jobs':
            jobs = int(args.pop(0))
        elif a == '--out':
            out = args.pop(0)
            os.makedirs(out, exist_ok=True)
        else:
            sys.exit('unknown network cache option: ' + a)
    if jobs < 1:
        sys.exit('invalid worker count')
    listing = subprocess.run([new, 'list'], capture_output=True, text=True, timeout=30)
    names = listing.stdout.split()
    expected = set(GOLDEN) | set(LIMITS)
    if listing.returncode or not names or len(names) != len(set(names)) or set(names) != expected:
        sys.exit('invalid scenario list (exit %d, missing %s, extra %s)' %
                 (listing.returncode, sorted(expected - set(names)), sorted(set(names) - expected)))
    if only is not None:
        if not only or len(only) != len(set(only)) or not set(only) <= expected:
            sys.exit('invalid selection of network cache scenarios')
        names = [n for n in names if n in only]
    results = {}
    lock = threading.Semaphore(jobs)

    def one(name):
        with lock:
            got = {}
            ts = [threading.Thread(target=lambda b, k: got.__setitem__(k, run(b, name, out, k)), args=(b, k))
                  for b, k in ((new, 'new'), (old, 'old')) if b]
            for t in ts:
                t.start()
            for t in ts:
                t.join()
            results[name] = got

    threads = [threading.Thread(target=one, args=(n,)) for n in names]
    for t in threads:
        t.start()
    for t in threads:
        t.join()

    checks = fails = 0

    def need(ok, what):
        nonlocal checks, fails
        checks += 1
        if not ok:
            fails += 1
            print('FAIL: ' + what)

    for name in names:
        r = results[name]['new']
        o = results[name]['old'] if old else None
        need(r['data'] == 'ok' and r['exit'] == 0 and r.get('timeout', 1) == 0 and r['gaps'] == 0,
             '%s: read whole and right, in time (data %s, exit %s, timeout %s, gaps %d%s)' %
             (name, r['data'], r['exit'], r.get('timeout'), r['gaps'], ', ' + r['error'] if r['error'] else ''))
        turns = [l for l in r['log'] if 'filled by turns' in l]
        # The status snapshot precedes Close(). The last in-flight seek can finish after it.
        need(0 <= r.get('fillseeks', -1) <= r.get('sourceseeks', -1) <= r.get('seeks', -1),
             '%s: refill seeks are part of the source total' % name)
        if name in GOLDEN:
            need(r.get('fillseeks') == 0 and r.get('sourceseeks') == r.get('seeks'),
                 '%s: all seeks after settling came from the reader' % name)
        if name.startswith('jumps-'):
            jumps = 3 if name == 'jumps-smb-words-ff' else 4
            need(r.get('seekwaits') == jumps, '%s: the video went on after each of the %d jumps' % (name, jumps))
            early = r.get('early', -1)
            if name in ('jumps-smb-slow', 'jumps-smb-edge'):
                need(early == 0, '%s: a full queue was waited for each time (%d times not)' % (name, early))
            elif name in ('jumps-smb-blocks', 'jumps-smb-usual'):
                need(early > 0, '%s: the video went on before its queue was full' % name)
        if name == 'many-smb-4reg-1024':
            need(r.get('seekwaits') == 1 and any('to 4 places of the file' in l for l in turns),
                 '%s: one playback seek and all four places active' % name)
            need(any('4 zones, 201326592 bytes ahead' in l for l in r['log']),
                 '%s: four zones with 192 MiB ahead each' % name)
        if name in ('many-smb-3reg-256', 'many-http-3reg-256', 'many-smb-4reg-1024'):
            need(0 < r.get('fillseeks', 0) < r.get('sourceseeks', 0),
                 '%s: both reader and refill seeks counted' % name)
        if name.startswith('one-'):
            need(not turns, '%s: one reader, the turns never begin (%s)' % (name, turns[:1]))
            need(r.get('settled') == 1, '%s: the cache settled before each seek of the user' % name)
        if name in GOLDEN:
            need(same_reads(name, r['segments'], GOLDEN[name]), '%s: the seeks and reads of the source are those '
                 'of Kodi\'s double cache (%d segments, %d expected)' % (name, len(r['segments']), len(GOLDEN[name])))
            if r['segments'] != GOLDEN[name] and same_reads(name, r['segments'], GOLDEN[name]):
                print('  %s: the opening race, a read %s before the first seek' %
                      (name, 'more' if r['segments'][0][2] > GOLDEN[name][0][2] else 'less'))
        for key, most in LIMITS.get(name, {}).items():
            need(r.get(key, 1e18) <= most, '%s: %s %.3f, at most %s' % (name, key, r.get(key, -1), most))
        if o is not None:
            need(o['data'] == 'ok' and o['exit'] == 0 and o.get('timeout', 1) == 0 and o['gaps'] == 0,
                 '%s: reference run failed' % name)
            if name.endswith('-quick'):
                near = len(r['segments']) == len(o['segments']) and all(
                    a[1] == b[1] and abs(a[0] - b[0]) <= 2 * 131072 and abs(a[3] - b[3]) <= 2 * 131072
                    for a, b in zip(o['segments'], r['segments']))
                need(near, '%s: the seeks and requests of the source, the same as before, each where it was and as '
                     'much read up to two chunks (%d and %d segments)' % (name, len(r['segments']),
                                                                          len(o['segments'])))
                if r['segments'] != o['segments']:
                    print('  %s: before %s' % (name, o['segments']))
                    print('  %s: now    %s' % (name, r['segments']))
            elif name.startswith('one-'):
                # (each with the read of OPENING_RACE on its own side)
                need(same_reads(name, r['segments'], o['segments']) or
                     (name in GOLDEN and same_reads(name, r['segments'], GOLDEN[name]) and
                      same_reads(name, o['segments'], GOLDEN[name])), '%s: the seeks and reads of the source, the '
                     'same as before (%d and %d segments)' % (name, len(r['segments']), len(o['segments'])))
                if r['segments'] != o['segments']:
                    for i, (a, b) in enumerate(zip(o['segments'], r['segments'])):
                        if a != b:
                            print('  first difference at segment %d: before %s, now %s' % (i, a, b))
                            break
            keys = ('wall', 'start', 'played', 'stalls', 'stalled', 'seekwait', 'requests', 'link', 'thrown', 'bytes',
                    'seeks')
            print('COMPARE %s before: %s' % (name, ' '.join('%s=%g' % (k, o.get(k, -1)) for k in keys)))
            print('COMPARE %s now:    %s' % (name, ' '.join('%s=%g' % (k, r.get(k, -1)) for k in keys)))
            print('COMPARE %s turns: %s' % (name, len(turns)))
        print('RESULT %s %s' % (name, ' '.join('%s=%g' % (k, r.get(k, -1)) for k in
                                               ('wall', 'start', 'played', 'stalls', 'stalled', 'seekwait',
                                                'requests', 'link', 'thrown', 'bytes', 'seeks'))))
    if fails:
        print('NETCACHE FAILED: %d of %d' % (fails, checks))
        return 1
    print('NETCACHE PASSED: %d of %d' % (checks, checks))
    return 0


if __name__ == '__main__':
    sys.exit(main())
