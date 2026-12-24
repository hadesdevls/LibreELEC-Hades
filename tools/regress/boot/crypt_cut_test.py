#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""crypt_cut_test.py <tree> <build folder> <folder of uml_kernels.sh> <work folder> [<case>[:<cuts>]...]

(3.0) The power cut while a storage that has data is encrypted, while the encryption is taken off, and while what opens it is
changed: in the same lab as crypt_start_test.py, with the init, the kernel and the programs of an image. One start is made
with all that the kernel writes to its two disks recorded, in order and with its flushes (lab_record.c). Then, for each cut,
the two disks as the power would leave them there: every write that was flushed before; of the others since the last flush
of that disk, all, or only some of them, whichever (a drive keeps no order between them), and one in eight of those torn; and
the last one whole, or torn (a drive writes by sectors of 512: some of them are there, whichever). The next start, with that
person at the computer, must end what was begun or have it as before, and every file is compared. One in four of those starts
is cut too, and so on. The cases:
  encrypt   a storage with data, encrypted, on a computer whose TPM keeps the recovery key until its end: after it, nothing of
            that is in the boot partition, nor in its free space
  decrypt   the way back
  keys      a new recovery key, and a PIN in the place of opening by itself: one of the two opens it, always, and no key is
            left that nothing names
  mutants   the same with hades-crypt changed so that a cut can lose something: the cuts have to find it
Where to cut is one of these, with the same chance: the headers and the boot partition, which are few writes; just before a
flush, where the most is still to be flushed; anywhere; and each of the places where something is written over what it is
made of, which a block that is half written would lose (Log.places; the last piece of the way back, twice as often). It says
how many cuts fell in each of those. The last line: ALL PASSED, or N FAILED."""
import bisect
import collections
import hashlib
import json
import os
import random
import re
import shutil
import struct
import sys
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from crypt_start_test import EMPTY_KEY, EMPTY_PIN, OPEN, YES, Home, World, opened  # noqa: E402

JOBS = int(os.environ.get('REGRESS_JOBS', '3'))
CUTS = {'encrypt': 300, 'decrypt': 300, 'keys': 200}
HEAD = struct.Struct('<IIQQ')
FLASH, DISK = 0, 1
MIB = 1 << 20


class Log:
    """What was written in one start: [(what, file, at, size, where its bytes are)]"""

    def __init__(self, path):
        self.path, self.ops, self.writes, self.flushes = path, [], [], []
        size, at = os.path.getsize(path), 0
        with open(path, 'rb') as f:
            while at + HEAD.size <= size:
                f.seek(at)
                what, file, where, n = HEAD.unpack(f.read(HEAD.size))
                at += HEAD.size
                if chr(what) == 'W' and at + n > size:
                    break
                if chr(what) != 'S':
                    self.writes.append(len(self.ops))
                elif self.ops and self.ops[-1][0] != 'S':
                    self.flushes.append(len(self.ops) - 1)
                self.ops.append((chr(what), file, where, n, at))
                at += n if chr(what) == 'W' else 0
        # (the ones that matter most: the boot partition, and the headers)
        # (flushes: the last write before each flush, where the most is still to be flushed)
        # (but for the zeros over its free space, after a cut, which are many and take the place of nothing)
        with open(path, 'rb') as f:
            self.few = [i for i in self.writes for what, file, where, n, at in [self.ops[i]] if (file == FLASH or where < 5 * MIB) and not (
                file == FLASH and what == 'W' and n >= 1 << 16 and not any(os.pread(f.fileno(), 4096, at)))]
        self.places = {}

    def find_places(self, size, way):
        """{place: its writes}, of the disk (of that size), where what is there is written over what it is made of. Read in what
        was recorded, not in the program:
          list         the list of the first writes in its places, between the state that has it and the next one
          over itself  a piece that cryptsetup converts where it is: its header says where each one comes from and goes to
          its copy     what is written to the boot partition right before that: the copy of that piece, whole, and the header
          first block  the end of the way back: the last writes of the first block and of its copy"""
        out = {'list': [], 'over itself': [], 'first block': []}
        self.pieces = pieces = {}
        last, listed, heads, now = size // 4096 * 4096 - 4096, False, {}, None
        with open(self.path, 'rb') as f:
            for i, (what, file, at, n, where) in enumerate(self.ops):
                if what == 'S':
                    now = piece([h for (of, _), h in heads.items() if of == (DISK if way == 'encrypt' else FLASH)])
                    continue
                head = os.pread(f.fileno(), min(n, 1 << 17), where) if what == 'W' and n < 5 * MIB else b''
                if file == FLASH and re.search(rb'^(do (en|de)crypt|grow yes)$', head, re.M):
                    listed = re.search(rb'^list [0-9a-f]{64}$', head, re.M) is not None
                if head[:6] == b'LUKS\xba\xbe':
                    heads.setdefault((file, at), bytearray(1 << 17))
                for (of, start), h in heads.items():
                    if of == file and start <= at < start + len(h):
                        k = min(n, len(h) - (at - start))
                        h[at - start:at - start + k] = head[:k] if what == 'W' else bytes(k)
                if file != DISK:
                    continue
                if listed:
                    out['list'].append(i)
                elif now and (now[0] <= at < now[0] + now[2] or way == 'decrypt' and at >= last):
                    pieces[now] = pieces.get(now, 0) + 1
                    if now[0] < now[1] + now[2] and now[1] < now[0] + now[2]:
                        out['over itself'].append(i)
                elif way == 'decrypt' and out['over itself'] and n <= 4096 and (at < 4096 or at >= last) and len(out['first block']) < 3:
                    out['first block'].append(i)
        if out['over itself']:
            first = out['over itself'][0]
            before = max((i for i in self.writes if i < first and self.ops[i][1] == DISK), default=-1)
            out['its copy'] = [i for i in self.writes if before < i < first]
        self.places = {k: v for k, v in out.items() if v}

    def place(self, i):
        return next((k for k, v in self.places.items() if v[0] <= i <= v[-1] and i in v), '')

    def left(self, r, last, how):
        """the writes that are on the disks after a cut at that one: how: all (since the flush), some, torn"""
        kept, open_ = [], {FLASH: [], DISK: []}
        for op in self.ops[:last]:
            if op[0] == 'S':
                kept += open_[op[1]]
                open_[op[1]] = []
            else:
                open_[op[1]].append(op)
        flushed = len(kept)
        for op in open_[FLASH] + open_[DISK]:
            if how != 'some' or r.random() < 0.5:
                kept += tear(r, op) if how == 'some' and r.random() < 0.125 else [op]
        if how == 'torn':
            kept += tear(r, self.ops[last])
        return kept, flushed

    def put(self, kept, paths):
        fds = [os.open(p, os.O_RDWR) for p in paths]
        with open(self.path, 'rb') as f:
            # (in the order in which they were written, whichever got there)
            for what, file, at, n, where in sorted(kept, key=lambda op: op[4]):
                done = 0
                while done < n:
                    k = min(n - done, MIB)
                    if what == 'Z':
                        zeros(fds[file], at + done, k)
                        done += k
                    else:
                        done += os.pwrite(fds[file], os.pread(f.fileno(), k, where + done), at + done)
        for fd in fds:
            os.close(fd)


def tear(r, op):
    """that write with only some of its sectors: its beginning, or whichever"""
    what, file, at, n, where = op
    if n <= 512:
        return []
    if r.random() < 0.5:
        return [(what, file, at, r.randrange(1, n // 512) * 512, where)]
    return [(what, file, at + k, 512, where + k if what == 'W' else where) for k in range(0, n, 512) if r.random() < 0.5]


def piece(heads):
    """what the newest of those headers of LUKS2 says is being converted: (where it goes to, where it comes from, how much), of
    the disk; or None"""
    best = None
    for h in heads:
        for at in 0, 64 << 10:
            if h[at:at + 6] in (b'LUKS\xba\xbe', b'SKUL\xba\xbe'):
                try:
                    j = json.loads(bytes(h[at + 4096:at + (64 << 10)]).split(b'\0')[0])
                except ValueError:
                    continue
                seq = struct.unpack('>Q', h[at + 16:at + 24])[0]
                if best is None or seq > best[0]:
                    best = seq, j
    if not best:
        return None
    segments = list(best[1]['segments'].values())
    by = {f: s for s in segments for f in s.get('flags', [])}
    hot, was, end, moved = (by.get(f) for f in ('in-reencryption', 'backup-previous', 'backup-final', 'backup-moved-segment'))
    if not hot or not was or not end:
        return None
    to, size = int(hot['offset']), int(hot['size'])
    of = to - int(end['offset'])
    return to, int(moved['offset']) + of if moved and of < int(moved['size']) else int(was['offset']) + of, size


def zeros(fd, at, n):
    """(where the file has a hole there is nothing to write)"""
    try:
        if os.lseek(fd, at, os.SEEK_DATA) >= at + n:
            return
    except OSError:
        return
    os.pwrite(fd, bytes(n), at)


class Group:
    """what Home asks of a group"""

    def __init__(self, w, name):
        self.w, self.name, self.n = w, name, 0

    def release(self, release):
        return release

    def pc(self, release, **kw):
        from uml_pc import Pc
        self.n += 1
        return Pc(self.w.lab, f'{self.name}-{self.n}', release, **kw)


def get(path, n):
    with open(path, 'rb') as f:
        return f.read(n)


def another(home, name):
    """the same computer, with a copy of its disks"""
    h = object.__new__(Home)
    h.__dict__ = dict(home.__dict__, pc=home.pc.copy(name))
    return h


def said_last(h):
    """what the boot partition says of the storage: the last of the two copies that is whole, as hades-verity takes it (each is
    written after the other, and a cut between them leaves the first of them one behind)"""
    best = (0, b'')
    for n in 'hades-crypt', 'hades-crypt.2':
        text = h.pc.read(n) or b''
        head, _, end = text.rpartition(b'end ')
        if head and end.strip() == hashlib.sha256(head).hexdigest().encode():
            best = max(best, (int(re.search(rb'^count (\d+)$', head, re.M)[1]), text))
    return best[1]


def header(path):
    """the JSON of the LUKS2 header: the one of its two copies that was written last, of those that are whole (as cryptsetup, by
    its checksum: a cut can leave one of them half written)"""
    best = None
    with open(path, 'rb') as f:
        for at in 0, 64 << 10:
            f.seek(at)
            h = f.read(64 << 10)
            if h[:6] in (b'LUKS\xba\xbe', b'SKUL\xba\xbe'):
                size, seq = struct.unpack('>2Q', h[8:24])
                if hashlib.sha256(h[:448] + bytes(64) + h[512:size]).digest() != h[448:480]:
                    continue
                if best is None or seq > best[0]:
                    best = seq, json.loads(h[4096:].split(b'\0')[0])
    return best[1] if best else None


class Case:
    def __init__(self, w, name):
        self.w, self.name = w, name
        self.g, self.key, self.new = Group(w, name), w.key + 'E', w.other + 'E'
        self.pin, self.fell = '8352907146E', collections.Counter()
        # (with the check of the disks at each start, as in an image: a cut leaves a FAT to mend)
        h = self.h = Home(self.g, tpm='' if name == 'decrypt' else 'first', fsck=True)
        h.pc.mem = 1024
        if name == 'encrypt':
            h.ask('encrypt', w.key, door='ask')
            self.types = ((EMPTY_KEY, self.key), (YES, 'B'))
        else:
            h.ask('encrypt', w.key, door='tpm' if name == 'keys' else 'ask')
            got = h.start((EMPTY_KEY, self.key), then=w.request('decrypt') if name == 'decrypt' else w.request('recovery', w.other))
            if got != 'A' or not h.whole():
                raise RuntimeError(f'it does not begin: {got} {h.pc.log[-800:]}')
            self.types = ((EMPTY_KEY, self.key), (YES, 'E')) if name == 'decrypt' else ((EMPTY_KEY, [self.new, self.key]), (YES, 'B'))
        self.path = w.lab.path(name + '.log')
        self.logs = [self.record(h, self.path)]
        if name == 'keys':
            # (the second one: from opening by itself to a PIN, with the new recovery key)
            self.types2 = ((EMPTY_PIN, self.pin), (EMPTY_KEY, [self.new, self.key]), (YES, 'B'))
            h2 = self.h2 = self.after
            self.types = ((EMPTY_KEY, [self.new, self.key]), (YES, 'B'))
            self.logs.append(self.record(h2, self.path + '2'))

    def record(self, home, path):
        """one start of a copy of that computer, whole, recorded"""
        h = another(home, f'{self.name}-recorded-{os.path.basename(path)}')
        more = {}
        types = self.types
        if self.name == 'keys':
            if path.endswith('2'):
                types = self.types2
            else:
                more['then'] = self.w.request('door', door='pin')
        got = h.start(*types, record=path, **more)
        if got != 'A' or not h.whole():
            raise RuntimeError(f'the start that is recorded: {got} {h.state()} {h.results()} {h.pc.log[-800:]}')
        self.after = h
        log = Log(path)
        if not log.flushes:
            raise RuntimeError('no flush was recorded: a cut would say nothing (uml_kernels.sh)')
        if self.name != 'keys':
            log.find_places(os.path.getsize(h.pc.disk), self.name)
        print(f'     {self.name}: {len(log.writes)} writes in that start ({len(log.few)} of them to headers and the boot partition), '
              f'{len(log.flushes)} flushes, {" ".join(h.results())}; '
              + ', '.join(f'{len(v)} writes in "{k}"' for k, v in log.places.items()), flush=True)
        if self.name != 'keys':
            # (where each piece goes, and where it comes from: none is written over itself, but for the last one of the way back)
            print(f'     {self.name}: ' + ', '.join(f'{b >> 20} MiB from {a >> 20} to {c >> 20}' for c, a, b in log.pieces), flush=True)
            if set(log.places) != {'encrypt': {'list'}, 'decrypt': {'list', 'its copy', 'over itself', 'first block'}}[self.name] or len(log.pieces) < 8:
                raise RuntimeError(f'the start that is recorded is not as this test knows it: {list(log.places)}, {len(log.pieces)} pieces')
        return log

    def wrong(self, h, got):
        """what is not as it must be after a start, or None"""
        if got != 'A':
            return f'the start: {got[:300]}'
        if not h.whole():
            return f'the storage: {h.said("DATA") == self.w.sums} fsck {h.said("FSCK")} size {h.said("SIZE")}'
        state, files = h.state()[:2], h.said('FLASH').split()
        kept = said_last(h)
        if re.search(rb'^(do|step|list|slot|at|sweep|then-\S+) ', kept, re.M):
            return f'it is not at its end: {kept!r}'
        plain = state == ('none', '/dev/ubdb')
        if self.name in ('encrypt', 'decrypt'):
            if not plain and state != opened('recovery')[:2]:
                return f'opened: {state}'
            if set(files) - ({'hades-crypt', 'hades-crypt.2', 'hades-crypt.header'} if not plain else set()):
                return f'left in the boot partition: {files}'
            if self.name == 'encrypt' and self.w.m.recovery_bytes(self.w.key).hex().encode() in get(h.pc.flash, -1):
                return 'what the TPM kept of the recovery key is still in the boot partition'
            return None
        if state[1] != OPEN:
            return f'opened: {state}'
        j = header(h.pc.disk)
        named = [s for t in j['tokens'].values() for s in t['keyslots']]
        if sorted(named) != sorted(j['keyslots']) or len(set(named)) != len(named):
            return f'keys {sorted(j["keyslots"])}, and names for {sorted(named)}'
        if h.pc.read('hades-crypt.header') != get(h.pc.disk, 4 * MIB):
            return 'the copy of the header is another one'
        kinds = sorted(t['type'] for t in j['tokens'].values())
        if kinds not in (['hades-recovery', 'hades-tpm'], ['hades-pin', 'hades-recovery']):
            return f'keys of {kinds}'
        return None

    def cut(self, seed):
        """one cut, and the starts after it: (what is wrong or None, what it was, how it ended)"""
        r = random.Random(f'{self.name} {seed}')
        which = seed % len(self.logs)
        log, home = self.logs[which], (self.h, getattr(self, 'h2', None))[which]
        types = self.types2 if which else self.types
        h, words = another(home, f'{self.name}-cut-{seed}'), []
        path = h.pc.dir + '.log'
        paths = {path}
        try:
            for turn in range(4):
                over = log.places.get('over itself')
                last = r.choice(r.choice((log.few, log.flushes, log.writes, *log.places.values(), *([over] if over else []))) or log.writes)
                fell = log.place(last)
                self.fell[fell] += 1
                how = r.choice(('all', 'some', 'some', 'torn'))
                kept, flushed = log.left(r, last, how)
                words.append(f'write {bisect.bisect(log.writes, last)} of {len(log.writes)} ({how}, {len(kept) - flushed} not flushed{fell and ', ' + fell})')
                log.put(kept, (h.pc.flash, h.pc.disk))
                again = turn < 3 and r.random() < 0.25
                before = another(h, f'{self.name}-cut-{seed}-{turn}') if again else None
                if os.path.exists(path):
                    os.unlink(path)
                got = h.start(*types, record=path if again else None)
                bad = self.wrong(h, got)
                if bad or not again:
                    if before:
                        before.pc.gone()
                    return bad, ', then '.join(words), h.said('CRYPT') + ' ' + ' '.join(h.results()), h.pc.log
                h.pc.gone()
                h, log = before, Log(path)
                if self.name != 'keys':
                    log.find_places(os.path.getsize(h.pc.disk), self.name)
                path = h.pc.dir + '.log'
                paths.add(path)
                if not log.writes:
                    return None, ', then '.join(words), 'nothing more was written', ''
            return None, ', then '.join(words), '', ''
        finally:
            h.pc.gone()
            for path in paths:
                if os.path.exists(path):
                    os.unlink(path)

    def end(self):
        for log in self.logs:
            os.unlink(log.path)
        shutil.rmtree(self.h.pc.dir, ignore_errors=True)


MUTANTS = (
    ('K1', 'encrypt', 'what is written is not on the disk before the state says so', '                done += os.pwrite(fd, data[done:], at + done)\n        os.fsync(fd)\n',
     '                done += os.pwrite(fd, data[done:], at + done)\n'),
    ('K2', 'encrypt', 'the list is not put again, whole, after a cut', "        if want:\n            with open(LIST, 'rb')",
     "        if want and not is_luks(self.dev):\n            with open(LIST, 'rb')"),
    ('K3', 'keys', 'a key slot that no token names yet is not noted', "        self.state.save(slot=slot, copy='old')\n", "        self.state.save(copy='old')\n"),
    ('K5', 'decrypt', 'a key is asked for where the way back has deleted them', " and not back_already(s):", ':'),
    ('K6', 'decrypt', 'blocks of the last piece that were half written', "'--resilience', 'journal', '--hotzone-size', MOVED, ", ''),
    ('K7', 'keys', 'the name of a key that is gone stays', '        Luks(self.dev).sweep()\n', ''),
)


def mutants(w):
    """how many of them the cuts do not find, in at most 120 cuts of each"""
    missed = 0
    for ident, name, what, a, b in MUTANTS:
        if w.text.count(a) != 1:
            print(f'FAIL {ident}: it does not apply ({w.text.count(a)} times): {what}', flush=True)
            missed += 1
            continue
        found, seen = None, 0
        # (without a cut it does all of it right: the recorded start fails here if not)
        case = Case(w.with_program(ident, w.text.replace(a, b)), name)
        with ThreadPoolExecutor(JOBS) as pool:
            while not found and seen < 120:
                for wrong, _, _, _ in pool.map(case.cut, range(seen, seen + JOBS)):
                    found = found or wrong
                seen += JOBS
        case.end()
        print(f'{"ok  " if found else "FAIL"} {ident}: {what}: ' + (f'found within {seen} cuts: {found[:200]}' if found else f'not found in {seen} cuts'), flush=True)
        missed += not found
    return missed


def main(w, cases):
    bad = good = 0
    for name in cases or [*CUTS, 'mutants']:
        if name == 'mutants':
            missed = mutants(w)
            bad, good = bad + missed, good + len(MUTANTS) - missed
            continue
        name, _, count = name.partition(':')
        first, _, last = count.partition('-')
        seeds = range(int(first), int(last)) if last else range(int(first or CUTS[name]))
        case, ends = Case(w, name), {}
        with ThreadPoolExecutor(JOBS) as pool:
            for seed, (wrong, words, end, log) in zip(seeds, pool.map(case.cut, seeds)):
                if wrong:
                    bad += 1
                    print(f'FAIL {name} {seed}: {words}: {wrong}', flush=True)
                    with open(os.path.join(w.lab.work, f'FAIL-{name}-{seed}.log'), 'w', encoding='utf-8') as f:
                        f.write(log)
                else:
                    good += 1
                    ends[end] = ends.get(end, 0) + 1
                    if good % 50 == 0:
                        print(f'     {name}: {seed + 1} cuts', flush=True)
        print(f'     {name}: {len(seeds)} cuts, ' + '; '.join(f'{n} ended "{e.strip()}"' for e, n in sorted(ends.items())), flush=True)
        print(f'     {name}: the cuts, with those of the starts that went on: {sum(case.fell.values())}'
              + ''.join(f'; {n} in "{k}"' for k, n in case.fell.items() if k), flush=True)
        case.end()
    print(f'{bad} FAILED of {bad + good}' if bad else f'ALL PASSED: {good}')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main(World(*sys.argv[1:5]), sys.argv[5:])
