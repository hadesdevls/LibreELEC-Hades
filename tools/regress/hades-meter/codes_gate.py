#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""That none of the codes of the i1Display meters is in what LibreELEC Hades publishes.

They are not written here: they are read each time from the archive of ArgyllCMS of the recipe, as it was downloaded (the
first argument). What is found is never shown: only the file and the line.

    codes_gate.py <original archive> [--tree REPO COMMIT] [--commits REPO RANGE...] [--ours PATH...] [--others PATH...]

    --tree REPO COMMIT     every file of a commit, and their names
    --commits REPO RANGE   every object that the commits of a range bring (as git rev-list takes it): each file as it was in
                           each of them, so what a later one took away is seen too, and the messages and the tags
    --ours PATH...         files or folders of Hades: patches, documents, logs, the texts of a release
    --others PATH...       files or folders with the work of others: the image once opened (unsquashfs), the sources

Any of them more than once. In what is ours half a code is enough. In the work of others, which has every number there can
be, both halves have to be near each other. Archives and compressed files are opened, and those that are in them. It looks
for them as they are written (hexadecimal, decimal, byte by byte) and as a program has them, in both orders of their bytes.

It ends with 0 if there is none, 1 if there is any, and 2 if it could not look at everything.
"""
import bz2
import collections
import concurrent.futures
import gzip
import importlib.util
import io
import lzma
import multiprocessing
import os
import re
import subprocess
import sys
import tarfile
import zipfile
import zlib

RECIPE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../packages/graphics/argyll/without_codes.py')
CODES = 11
NEAR = 256  # bytes between the halves of a code
DEEP = 6  # archives in archives
WINDOW, OVERLAP = 16 << 20, 4096
WHOLE = 64 << 20  # up to here something that is compressed is looked at as it is too
HEX, DIGITS = b'0123456789abcdef', b'0123456789'
BROKEN = (OSError, EOFError, ValueError, zlib.error, lzma.LZMAError, zipfile.BadZipFile, tarfile.TarError, NotImplementedError,
          RuntimeError)
try:
    from compression import zstd
    BROKEN += (zstd.ZstdError,)
except ImportError:  # (before Python 3.14: then what is in a .zst is not looked at, and it is said)
    zstd = None

Work = collections.namedtuple('Work', 'kind name more at size', defaults=((), 0, None))


def codes_of(archive):
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location('without_codes', RECIPE)
    recipe = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(recipe)
    with open(archive, 'rb') as f:
        data = f.read()
    if recipe.sha256(data) != recipe.ORIGINAL:
        raise recipe.Unexpected('that is not the archive of the recipe')
    tar = recipe.opened(data)
    at, size = recipe.member(tar, recipe.DRIVER)
    out = [row[2:] for row in recipe.rows(tar[at:at + size])]
    if len(out) != CODES:
        raise recipe.Unexpected('they are not the %d codes that there were' % CODES)
    return out


class Codes:
    """What they look like, however they are written"""

    def __init__(self, codes):
        self.codes = codes
        self.halves = {}
        for word in {w for code in codes for w in code}:
            back = int.from_bytes(word.to_bytes(4, 'little'), 'big')
            texts = [(b'%x' % word, HEX), (b'%x' % back, HEX), (b'%d' % word, DIGITS)]
            if word >> 31:
                texts.append((b'%d' % ((1 << 32) - word), DIGITS))  # (as a number with a sign)
            self.halves[word] = texts, [word.to_bytes(4, 'little'), word.to_bytes(4, 'big')]
        both = [pair for a, b in codes for pair in ((a, b), (b, a))]
        self.wide = sorted({b'%d' % (x << 32 | y) for x, y in both})
        # one after the other, with nothing between: {how the first half is there: what may be before or after it}
        self.runs = {}
        for a, b in codes:
            for order in ('big', 'little'):
                self.runs.setdefault(a.to_bytes(4, order).hex().encode(), set()).add(b.to_bytes(4, order).hex().encode())

    @staticmethod
    def alone(low, text, letters):
        """where a number is, when it is not a part of a longer one"""
        at = low.find(text)
        while at >= 0:
            before, end = at, at + len(text)
            while before and low[before - 1] == 0x30:
                before -= 1
            if (before == 0 or low[before - 1] not in letters) and (end == len(low) or low[end] not in letters):
                yield at
            at = low.find(text, at + 1)

    def look(self, data, ours):
        """where the first one is, or -1"""
        low = data.lower()
        for word in self.halves if ours else ():
            for text, letters in self.halves[word][0]:
                for at in self.alone(low, text, letters):
                    return at
        for a, b in self.codes:
            for at in self.places(data, low, a):
                near = slice(max(0, at - NEAR), at + NEAR)
                if next(self.places(data[near], low[near], b), None) is not None:
                    return at
        for text in self.wide:
            for at in self.alone(low, text, DIGITS):
                return at
        # byte by byte ("0x12, 0x34"), or with nothing between its halves
        flat = low.translate(None, b' \t\r\n,;:.{}()[]"\'+_|<>&/*\\-').replace(b'0x', b'').replace(b'x', b'')
        for one, others in self.runs.items():
            at = flat.find(one)
            while at >= 0:
                before, after = flat[max(0, at - 8):at], flat[at + 8:at + 16]
                if before in others or after in others:
                    run = one + after if after in others else before + one
                    where = re.search(rb'[^0-9a-z]*(?:0?x)?'.join(run[i:i + 2] for i in range(0, 16, 2)), low)
                    return where.start() if where else 0
                at = flat.find(one, at + 1)
        return -1

    def places(self, data, low, word):
        texts, raws = self.halves[word]
        for text, letters in texts:
            yield from self.alone(low, text, letters)
        for raw in raws:
            at = data.find(raw)
            while at >= 0:
                yield at
                at = data.find(raw, at + 1)


class Gate:
    def __init__(self, codes):
        self.codes = codes
        self.looked = self.bytes = 0
        self.found, self.closed, self.notes = [], [], []

    def one(self, name, f, ours, size=None, deep=0):
        """something that is read from its beginning to its end; its name too, which is not said if it is what has one"""
        if self.codes.look(name.encode('utf-8', 'surrogateescape'), ours) >= 0:
            while name and self.codes.look(name.encode('utf-8', 'surrogateescape'), ours) >= 0:
                name = os.path.dirname(name)
            name += '/(the name of something in it)'
            self.found.append(name)
        head = f.read(512)
        opens = self.opens(head) if deep < DEEP else None
        if opens and size is not None and size <= WHOLE:
            data = head + f.read()
            self.read(name, io.BytesIO(data), ours)
            f = io.BytesIO(data)
        elif opens is zipfile.ZipFile:
            f = io.BytesIO(head + f.read())
        else:
            f = io.BufferedReader(After(head, f), 1 << 20)
        if not opens:
            return self.read(name, f, ours)
        try:
            self.open(name, f, opens, ours, deep + 1)
        except BROKEN as e:
            # (sources have broken archives for their own tests: those were looked at as they are)
            (self.notes if deep and size is not None and size <= WHOLE else self.closed).append('%s (%s)' % (name, type(e).__name__))

    def read(self, name, f, ours):
        self.looked += 1
        window, lines, binary = f.read(WINDOW), 0, False
        while window:
            binary = binary or b'\0' in window[:1 << 16]
            at = self.codes.look(window, ours)
            if at >= 0:
                self.found.append('%s:%s' % (name, 'binary' if binary else lines + window.count(b'\n', 0, at) + 1))
                return
            more = f.read(WINDOW)
            self.bytes += len(window) if not more else len(window) - OVERLAP
            lines += window.count(b'\n', 0, len(window) - OVERLAP) if more else 0
            window = window[-OVERLAP:] + more if more else b''

    @staticmethod
    def opens(head):
        if head[:4] in (b'PK\3\4', b'PK\5\6'):
            return zipfile.ZipFile
        if head[257:262] == b'ustar':
            return tarfile.open
        if head[:8] == b'!<arch>\n':
            return Archive
        if head[:3] == b'\x1f\x8b\x08':
            return Gzip
        if head[:3] == b'BZh' and head[4:10] == b'1AY&SY':
            return bz2.BZ2File
        if head[:6] == b'\xfd7zXZ\0':
            return lzma.LZMAFile
        if head[:4] == b'\x28\xb5\x2f\xfd':
            return Zstd
        return None

    def open(self, name, f, opens, ours, deep):
        if opens is zipfile.ZipFile:
            with zipfile.ZipFile(f) as z:
                for m in z.infolist():
                    if not m.is_dir():
                        with z.open(m) as inside:
                            self.one('%s!%s' % (name, m.filename), inside, ours, m.file_size, deep)
        elif opens is tarfile.open:
            with tarfile.open(fileobj=f, mode='r|') as t:
                for m in map(stored, t):
                    called = '%s!%s' % (name, m.name)
                    if m.isfile():
                        self.one(called, t.extractfile(m), ours, m.size, deep)
                    else:
                        self.read(called, io.BytesIO(m.linkname.encode('utf-8', 'surrogateescape')), ours)
        elif opens is Archive:
            for called, data in Archive(f):
                self.one('%s!%s' % (name, called), io.BytesIO(data), ours, len(data), deep)
        else:
            self.one(name, opens(f), ours, None, deep)

    # ------------------------------------------------------------------------------------------------- what is given

    @staticmethod
    def git(repo, *args):
        return subprocess.run(['git', '-C', repo, *args], check=True, stdout=subprocess.PIPE).stdout

    def objects(self, repo, names):
        """each object of {id: what to call it}"""
        batch = subprocess.Popen(['git', '-C', repo, 'cat-file', '--batch'], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        for name, called in names.items():
            batch.stdin.write(name + b'\n')
            batch.stdin.flush()
            head = batch.stdout.readline().split()
            if len(head) != 3:
                raise OSError('git has not ' + name.decode())
            data = batch.stdout.read(int(head[2]))
            batch.stdout.read(1)
            if head[1] == b'blob':
                self.one(called, io.BytesIO(data), True, len(data))
            elif head[1] != b'tree':  # (the names of its files come with them)
                self.one('%s %s' % (head[1].decode(), name[:12].decode()), io.BytesIO(data), True, len(data))
        batch.stdin.close()
        if batch.wait():
            raise OSError('git cat-file')

    def tree(self, repo, commit):
        names = collections.defaultdict(list)
        for line in self.git(repo, 'ls-tree', '-r', '-z', commit).split(b'\0'):
            head, _, path = line.partition(b'\t')
            if b' blob ' in head:
                names[head.split()[2]].append(path.decode('utf-8', 'surrogateescape'))
        if not names:
            raise OSError('nothing in it')
        self.objects(repo, {name: ', '.join(paths) for name, paths in names.items()})

    def commits(self, repo, *what):
        names = {}
        for line in self.git(repo, 'rev-list', '--objects', *what, '--').splitlines():
            name, _, path = line.partition(b' ')
            names[name] = path.decode('utf-8', 'surrogateescape')
        if not names:
            raise OSError('no commits in it')
        self.objects(repo, names)

    def path(self, name, at, size, ours, where=None):
        """a file, or a part of the file where it is"""
        with open(where or name, 'rb') as f:
            f.seek(at)
            self.one(name, f if size is None else Part(f, size), ours, os.path.getsize(name) if size is None else size)


class After(io.RawIOBase):
    """what was read already, and the rest"""

    def __init__(self, head, rest):
        self.head, self.rest = head, rest

    def readable(self):
        return True

    def readinto(self, out):
        data = self.head[:len(out)] or self.rest.read(len(out))
        self.head = self.head[len(out):]
        out[:len(data)] = data
        return len(data)


class Part:
    """a file that is in another, as it is"""

    def __init__(self, f, size):
        self.f, self.left = f, size

    def read(self, size=-1):
        data = self.f.read(self.left if size < 0 else min(size, self.left))
        self.left -= len(data)
        return data


def stored(m):
    """a file of a tar, with what is stored of it and not its holes (exfatprogs has a disk of 2 TB in 13 KB for its tests)"""
    if m.issparse():
        m.size, m.sparse = sum(size for _, size in m.sparse), None
    return m


def Archive(f):
    """a library, or a package of Debian"""
    f.read(8)
    while head := f.read(60):
        size = int(head[48:58])
        yield head[:16].decode('latin-1').strip(), f.read(size)
        f.read(size % 2)


def Gzip(f):
    return gzip.GzipFile(fileobj=f)


def Zstd(f):
    if zstd is None:
        raise OSError('this Python has no zstd')
    return zstd.ZstdFile(f)


def look(codes, work):
    gate = Gate(codes)
    try:
        if work.kind == 'tree':
            gate.tree(work.name, *work.more)
        elif work.kind == 'commits':
            gate.commits(work.name, *work.more)
        else:
            gate.path(work.name, work.at, work.size, work.kind == 'ours', *work.more)
    except Exception as e:  # (whatever it is, what was not looked at is said, and it is not a yes)
        gate.closed.append('%s (%s)' % (work.name, type(e).__name__))
    return gate.looked, gate.bytes, gate.found, gate.closed, gate.notes


def files_of(kind, path):
    """every file of a folder; an archive of archives, as those of the sources of a release, in the parts that it has"""
    def cannot(e):
        raise e
    names = [path]
    if os.path.isdir(path):
        names = [os.path.join(folder, name) for folder, _, names in os.walk(path, onerror=cannot) for name in names]
        names = [name for name in names if os.path.isfile(name) and not os.path.islink(name)]
    for name in names:
        with open(name, 'rb') as f:
            head = f.read(512)
        if head[257:262] == b'ustar' and os.path.getsize(name) > WHOLE:
            with tarfile.open(name, 'r:') as t:
                yield from (Work(kind, '%s!%s' % (name, m.name), (name,), m.offset_data, m.size) for m in map(stored, t) if m.isfile())
        else:
            yield Work(kind, name)


def main(args):
    options = []
    for a in args[1:]:
        if a in ('--tree', '--commits', '--ours', '--others'):
            options.append([a[2:]])
        elif options:
            options[-1].append(a)
        else:
            sys.exit(__doc__)
    if not options or args[0].startswith('-') or any(
            len(o) != 3 if o[0] == 'tree' else len(o) < (3 if o[0] == 'commits' else 2) for o in options):
        sys.exit(__doc__)
    work = []
    try:
        codes = Codes(codes_of(args[0]))
        for kind, *rest in options:
            if kind in ('tree', 'commits'):
                work.append(Work(kind, rest[0], tuple(rest[1:])))
                continue
            for path in rest:
                here = list(files_of(kind, path))
                if not here:
                    raise OSError('there is nothing in ' + path)
                work += here
    except Exception as e:
        print('codes_gate.py: %s' % e, file=sys.stderr)
        sys.exit(2)

    looked = size = 0
    found, closed, notes = [], [], []
    work.sort(key=lambda w: w.size or 0, reverse=True)
    jobs = min(int(os.environ.get('CODES_GATE_JOBS') or os.cpu_count() or 1), len(work))
    with concurrent.futures.ProcessPoolExecutor(jobs, multiprocessing.get_context('fork')) as pool:
        for a, b, *lists in pool.map(look, [codes] * len(work), work, chunksize=1 + len(work) // (jobs * 64)):
            looked, size = looked + a, size + b
            for all_of_them, these in zip((found, closed, notes), lists):
                all_of_them += these
    for what, names in (('FOUND', found), ('NOT LOOKED AT', closed), ('note: it does not open, looked at as it is:', notes)):
        for name in names:
            print(what, name.encode('utf-8', 'backslashreplace').decode())
    print('codes of the meters: %s in %d files and messages (%.2f GB)%s' % (
        'FOUND in %d places' % len(found) if found else 'none', looked, size / 1e9,
        ', and %d that could not be looked at' % len(closed) if closed else ''))
    sys.exit(1 if found else 2 if closed else 0)


if __name__ == '__main__':
    main(sys.argv[1:])
