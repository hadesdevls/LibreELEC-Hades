"""same.py <run A> <run B> [<run B2>...]: whether two runs showed the same pictures and played the same sound, byte
for byte, and what else each did: threads, files of the disc opened. Exit 1 where something differs.

B2 and those after it are more runs of the same as B: what those differ in among themselves is no difference of A
(the interface fades by the clock of the wall, over whatever picture there is by then), nor is what is within a second
of it."""
import collections, json, sys
import numpy as np
A, B, *MORE = sys.argv[1:]
bad = 0
def pictures(d):
    of = collections.defaultdict(set)
    for l in open(d + '/frames.txt'):
        p = l.split('|')
        if len(p) < 2:
            continue
        v = [int(x) for x in p[1].split()]
        if any(60 < x < 180 for x in v):
            continue
        n = 0
        for x in v:
            n = n << 1 | (x >= 128)
        of[n].add(p[0].split()[1])
    return of
a, *others = map(pictures, [A, B, *MORE])
both = [n for n in a if any(n in b for b in others) and 0 < n < 1438]
same = [n for n in both if any(a[n] & b[n] for b in others if n in b)]
own = [n for n in both if len(s := [b[n] for b in others if n in b]) > 1 and not set.intersection(*s)]
print('pictures of the film in both: %d, the same bytes: %d, different: %s%s' % (
    len(both), len(same), sorted(set(both) - set(same))[:12],
    '; where the runs of %s differ among themselves: %s' % (B.split('/')[-1], sorted(own)[:40]) if MORE else ''))
bad |= len(both) < 100 or any(all(abs(n - o) > 24 for o in own) for n in set(both) - set(same))
def sound(d):
    parts, at = [], 0
    for l in open(d + '/audio.txt'):
        x = l.split()
        if x[0] == 'open':
            parts.append([x, at, at]); size = int(x[4]) * (4 if x[6] == 'float' else 2)
        elif len(x) == 3:
            at += int(x[2]) * size; parts[-1][2] = at
    x, s, e = max(parts, key=lambda q: (q[0][6] == 'raw' or int(q[0][4]) > 2, q[2] - q[1]))
    size = int(x[4]) * (4 if x[6] == 'float' else 2)
    raw = np.fromfile(d + '/audio.f32', 'u1', (e - s) // size * size, offset=s).reshape(-1, size)
    return ' '.join(x[2:7]), raw
fa, sa = sound(A); fb, sb = sound(B)
def begin(form, raw):
    # the noise that Kodi plays in the silence before the film is made anew each time: not of the film
    if form.endswith('float'):
        return np.flatnonzero((np.abs(raw.reshape(-1).view('<f4').reshape(len(raw), -1)) > 0.001).any(1))
    return np.flatnonzero(raw.any(1))
ia, ib = begin(fa, sa), begin(fb, sb)
print('sound:', fa, '/', fb)
if fa != fb or not len(ia) or not len(ib):
    bad = 1
else:
    # from the first sample of the film in each. Kodi may leave out or repeat a piece as it brings the sound in sync
    # at the start, which goes by how busy the PC is: what follows is looked for near its place, byte for byte
    x, y = sa[ia[0]:], sb[ib[0]:]
    size = x.shape[1]
    i = j = equal = 0
    moved, lost = [], None
    while lost is None:
        n = min(len(x) - i, len(y) - j)
        d = np.flatnonzero((x[i:i + n] != y[j:j + n]).any(1))
        k = int(d[0]) if len(d) else n
        equal += k; i += k; j += k
        if not len(d) or n - k < 2400:
            break
        for off in range(0, 24000, 480):
            first = max(0, j + off - 9600)
            piece, near = x[i + off:i + off + 480].tobytes(), y[first:j + off + 9600].tobytes()
            q = near.find(piece)
            while q >= 0 and q % size:
                q = near.find(piece, q + 1)
            if q >= 0 and len(piece) == 480 * size:
                moved.append('%+.0f ms at %.2f s' % ((first + q // size - j) / 48 - off / 48, i / 48000))
                i += off; j = first + q // size
                break
        else:
            lost = i / 48000
    print('sound: from the first sample of the film, %.2f s the same bytes%s%s' % (
        equal / 48000, '; moved to be in sync: ' + ', '.join(moved) if moved else '',
        '' if lost is None else '; NOT the same from %.2f s' % lost))
    bad |= lost is not None or equal < 48000 or len(moved) > 3
def notes(d):
    marks, opened = {}, None
    for l in open(d + '/notes.txt'):
        p = l.split(' ', 3)
        if p[1] == 'mark':
            marks[p[2]] = json.loads(p[3])
        elif p[1] == 'opened':
            opened = json.loads(l.split(' ', 2)[2])
    return marks, opened
(ma, oa), (mb, ob) = notes(A), notes(B)
for m in ma:
    if m in mb:
        ta, tb = ({k: v[0] for k, v in x[m]['tasks'].items()} for x in (ma, mb))
        # (jobs, connections of the driver and the workers that Mesa has for its cache on the disk come and go)
        ta, tb = ({k: v for k, v in t.items() if k not in ('JobWorker', 'TCPServer') and ':disk$' not in k} for t in (ta, tb))
        print('threads at %s: %d and %d; %s' % (m, sum(ta.values()), sum(tb.values()), 'the same names' if ta == tb else 'the names not as often: %s' % (set(ta.items()) ^ set(tb.items()))))
        # (one that a library makes has the name of the thread that was the first to need it)
        bad |= sum(ta.values()) != sum(tb.values()) or set(ta) != set(tb)
print('files of the disc opened:', 'the same, %s' % oa if oa == ob else '%s and %s' % (oa, ob))
bad |= oa != ob
print('SAME' if not bad else 'NOT THE SAME')
sys.exit(bad)
