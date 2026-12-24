"""analyze.py <run folder> [verbose]: what was shown and heard, of the files that hostmain.cpp wrote.
The first probe is the film's number; the others are the places the window may be at. The pictures of a
commentary have the numbers of those of the film that they go with, and those of the disc "several" at
other rates 256 more than their own place in it."""
import collections, sys
import numpy as np
d = sys.argv[1]
def num(v):
    n = 0
    for x in v:
        if 60 < x < 180:
            return None  # neither black nor white: no squares there
        n = n << 1 | (x >= 128)
    return n
rows = []
for l in open(d + '/frames.txt'):
    p = l.split('|')
    t, h = p[0].split()
    rows.append((int(t), h, [num([int(x) for x in q.split()]) for q in p[1:]]))
film = [(t, h, q) for t, h, q in rows if q and q[0] is not None and 0 <= q[0] < 1438]
print('presented %d, with a picture of the film %d (%d different)' % (len(rows), len(film), len({q[0] for _, _, q in film})))
FIRST = 240
RATES = {'as the film': lambda n: n, '29.97 a second': lambda n: 256 + (n - FIRST) * 1.25,
         '25 a second': lambda n: 256 + (n - FIRST) * 25 * 1001 / 24000}
off = collections.defaultdict(collections.Counter); where = collections.defaultdict(list); none = []
for t, h, q in film:
    n = q[0]
    # a place that has the window has squares whose number is one of the commentary's, near the film's
    hit = min(((abs(v - of(n)), i, name, v - of(n)) for i, v in enumerate(q[1:]) if v is not None and v >= FIRST
               for name, of in RATES.items()), default=(99,))
    if hit[0] < 8:
        off[hit[2]][round(hit[3])] += 1; where[hit[1], hit[2]].append(n)
    else:
        none.append(n)
for name in off:
    print('window, %s: number of the commentary less the one of the film\'s time:' % name, dict(sorted(off[name].items())))
def runs(a):
    out = []
    for x in sorted(set(a)):
        if out and x - out[-1][1] <= 1:
            out[-1][1] = x
        else:
            out.append([x, x])
    return ' '.join('%d-%d' % (a, b) for a, b in out)
for i in sorted(where):
    print('  place %d, %s: film pictures %s' % (*i, runs(where[i])))
print('  none:', runs(none))
try:
    head = [l.split() for l in open(d + '/audio.txt')]
    op = [x for x in head if x[0] == 'open']
    print('sound:', ' / '.join(' '.join(x[2:]) for x in op))
    # the film's stretch: the longest one that is not the two channels of the interface
    parts, at = [], 0
    for x in head:
        if x[0] == 'open':
            parts.append([x, at, at])
        else:
            if len(x) < 3:
                continue
            at += int(x[2]) * int(parts[-1][0][4]) * (4 if parts[-1][0][6] == 'float' else 2)
            parts[-1][2] = at
    best, start, end = max(parts, key=lambda q: (q[0][6] == 'raw' or int(q[0][4]) > 2, q[2] - q[1]))
    ch = int(best[4])
    if best[6] == 'float':
        a = np.fromfile(d + '/audio.f32', '<f4', (end - start) // 4 // ch * ch, offset=start).reshape(-1, ch)
        rate = int(best[2])
        x = a[:, 0].astype(np.float64)
        n = np.arange(len(x))
        def env(f, w=48):
            z = x * np.exp(-2j * np.pi * f / rate * n)
            c = np.concatenate([[0], np.cumsum(z)])
            e = np.abs(c[w:] - c[:-w]) * 2 / w
            return e  # of samples [i, i+w)
        def onsets(e, level):
            on = e > level
            i = np.flatnonzero(on[1:] & ~on[:-1]) + 1
            keep = []
            for k in i:
                if not keep or k - keep[-1] > rate // 4:
                    keep.append(k)
            return np.array(keep)
        # 1 ms windows hold one cycle of 1 kHz and three of 3 kHz: the two do not leak into each other
        f, c = onsets(env(1000), 0.08), onsets(env(3000), 0.08)
        print('bursts: film %d, commentary %d; peak %.3f' % (len(f), len(c), np.abs(a).max()))
        diff = [(k - f[np.argmin(np.abs(f - k))]) / rate * 1000 for k in c] if len(f) else []
        near = [v for v in diff if abs(v) < 300]
        if near:
            print('commentary less film: %d pairs, %.2f to %.2f ms, mean %.2f; without a pair %d' % (len(near), min(near), max(near), np.mean(near), len(diff) - len(near)))
        # how loud each tone is in its burst of each second: what the levels of the mix do
        tones = {f: env(f) for f in (1000, 2000, 3000)}
        if len(f):
            print('levels of the left channel from its first burst, dB (film, commentary 1 at 3 kHz, commentary 2 at 2 kHz):')
            line = []
            for k in range(int((len(x) - f[0]) / rate)):
                z = slice(f[0] + k * rate + 480, f[0] + k * rate + 1920)
                v = [np.median(e[z]) for e in tones.values()]
                line.append('/'.join('-' if y < 0.012 else '%.1f' % (20 * np.log10(y)) for y in (v[0], v[2], v[1])))
            print('  ' + ' '.join(line))
except (OSError, IndexError) as e:
    print('sound:', e)
if len(sys.argv) > 2:
    for t, h, q in film[:: int(sys.argv[2])]:
        print(t, h, q)
