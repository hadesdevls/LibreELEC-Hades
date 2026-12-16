#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""key_copies_test.py <hades-key-copies> <work folder>: the old copies of the key of Secure Boot written over with zeros
where no file reads them (usr/lib/libreelec/hades-key-copies, 2.0), on ext4 file systems made here by mke2fs from
folders (blocks of 1024 and of 4096 bytes; debugfs of e2fsprogs says where the files are, finds free blocks and makes an
unwritten extent, as fallocate does), each read and written as a file, as the program reads and writes the partition:
  - an old slot with another key in free blocks, its first line at the end of one block and the rest in the next: all of
    its 4096 bytes are written over;
  - the end of an old key without the first line of its slot (base64 lines and the last line of the PEM) in a free
    block, and the body of one alone: written over;
  - an old slot in blocks that a file holds unwritten (an unwritten extent): written over, and the file reads as before;
  - the same slot in a file that wrote it, a PEM private key in a file, the slot itself, other text in a free block:
    not changed; the pieces that look like a key in files are counted; the file system is whole after (e2fsck -fn);
  - FIEMAP, with a stand-in for the kernel that lays out struct fiemap and its extents as linux/fiemap.h does: the
    unwritten extents of a file below the end, also beyond the first request (more extents than one request holds),
    the end at the last extent; the walk of the storage opens only its regular files, follows no symbolic link, and
    asks the kernel of each regular file once.
Each of the mutations of the program (MUTANTS) must fail a check. The last line: ALL PASSED, or N FAILED."""
import base64
import importlib.util
import io
import os
import random
import re
import shutil
import struct
import subprocess
import sys
from contextlib import redirect_stdout
from importlib.machinery import SourceFileLoader

PROGRAM, WORK = sys.argv[1], sys.argv[2]
SOURCE = open(PROGRAM, encoding='utf-8').read()
sys.dont_write_bytecode = True
MAGIC = b'hades-secureboot-slot 1\n'
FIEMAP_HEAD = struct.Struct('=QQIIII')
FIEMAP_EXT = struct.Struct('=QQQQQIIII')


def load(source, name):
    path = os.path.join(WORK, f'{name}.py')
    with open(path, 'w', encoding='utf-8') as f:
        f.write(source)
    loader = SourceFileLoader(name, path)
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def pem(seed):
    """a PEM private key of the size of an RSA 2048 one (random base64: nothing here is a key)"""
    rnd = random.Random(seed)
    body = base64.b64encode(bytes(rnd.getrandbits(8) for _ in range(1217))).decode()
    lines = [body[i:i + 64] for i in range(0, len(body), 64)]
    return ('-----BEGIN PRIVATE KEY-----\n' + '\n'.join(lines) + '\n-----END PRIVATE KEY-----\n').encode()


def slot(key):
    """a slot with a key, as the installer for Windows writes it: the first line, the PEM, line ends to 4096 bytes"""
    s = MAGIC + key
    return s + b'\n' * (4096 - len(s))


def debugfs(img, cmd, write=False):
    r = subprocess.run(['debugfs'] + (['-w'] if write else []) + ['-R', cmd, img], capture_output=True, text=True)
    return r.stdout


def blocks_of(img, path):
    return [int(b) for b in debugfs(img, f'blocks {path}').split()]


def free_blocks(img, count, goal):
    out = debugfs(img, f'ffb {count} {goal}')
    m = re.search(r'Free blocks found: ([\d ]+)', out)
    return [int(b) for b in m.group(1).split()] if m else []


def uninit_extents(img, path):
    """(first block, blocks) of each unwritten extent of path, as debugfs shows them"""
    got = []
    for line in debugfs(img, f'ex {path}').splitlines():
        m = re.search(r'\d+ -\s+\d+\s+(\d+) -\s+(\d+)\s+(\d+) Uninit', line)
        if m:
            got.append((int(m.group(1)), int(m.group(3))))
    return got


class Disk:
    """an ext4 of the storage made by mke2fs, with old copies of a key put where the checks say"""

    def __init__(self, bsz):
        self.bsz = bsz
        self.dir = os.path.join(WORK, f'disk-{bsz}')
        shutil.rmtree(self.dir, ignore_errors=True)
        src = os.path.join(self.dir, 'src')
        os.makedirs(os.path.join(src, '.hades-secureboot'))
        self.key, self.old = pem(1), pem(2)
        self.slot = slot(self.key)
        with open(os.path.join(src, '.hades-secureboot', 'key'), 'wb') as f:
            f.write(self.slot)
        # (a copy of an old slot that a file wrote, a PEM key of the user, a file to hold blocks unwritten)
        self.copy = slot(self.old)
        with open(os.path.join(src, 'copy-of-a-slot'), 'wb') as f:
            f.write(self.copy)
        with open(os.path.join(src, 'id.pem'), 'wb') as f:
            f.write(pem(3))
        open(os.path.join(src, 'prealloc'), 'wb').close()
        self.img = os.path.join(self.dir, 'storage.img')
        subprocess.run(['mke2fs', '-q', '-t', 'ext4', '-b', str(bsz), '-d', src, '-F', self.img,
                        '16M' if bsz == 1024 else '64M'], check=True, capture_output=True)
        debugfs(self.img, 'fallocate /prealloc 0 %d' % (4096 // bsz * 2 - 1), write=True)
        self.own = blocks_of(self.img, '/.hades-secureboot/key')
        self.unwritten = uninit_extents(self.img, '/prealloc')
        # (free blocks in a row, half way into the file system: for the old slot split over blocks, from the last 1024
        # bytes of a block on (blocks of 4096), or over 4 blocks (blocks of 1024); then the end of an old key alone
        # (the second piece of its slot), the body of one alone, and other text, each in a block of its own)
        n = 2 if bsz == 4096 else 4
        free = free_blocks(self.img, 64, 4000)
        rows = [free[i:i + n + 3] for i in range(len(free) - n - 2) if free[i + n + 2] - free[i] == n + 2]
        self.row = bool(rows)
        free = rows[0] if rows else free
        self.split = free[0] * bsz + (bsz - 1024)
        self.tail, self.body, self.text = (free[n] * bsz, free[n + 1] * bsz, free[n + 2] * bsz)
        old = slot(self.old)
        self.body_bytes = self.old[300:300 + 1024]
        self.text_bytes = (b'the notes of a person, with spaces, which is no key at all. ' * 20)[:1024]
        first, count = self.unwritten[0]
        self.prealloc = first * bsz
        with open(self.img, 'r+b') as f:
            for off, data in ((self.split, old), (self.tail, old[1024:2048]), (self.body, self.body_bytes),
                              (self.text, self.text_bytes), (self.prealloc, old)):
                f.seek(off)
                f.write(data)
        self.spans = [(b * bsz, (b + n) * bsz) for b, n in self.unwritten]
        self.copy_at = [b * bsz for b in blocks_of(self.img, '/copy-of-a-slot')]
        self.pem_at = [b * bsz for b in blocks_of(self.img, '/id.pem')]
        self.before = open(self.img, 'rb').read()


def at(data, off, n):
    return data[off:off + n]


def checks(mod, say):
    for bsz in (1024, 4096):
        d = Disk(bsz)
        fd = os.open(d.img, os.O_RDWR)
        try:
            fs = mod.Ext4(fd)
            own = set(d.own)
            found, kept = mod.wipe(fd, fs, own, d.spans, min(os.fstat(fd).st_size, mod.LOOK))
        finally:
            os.close(fd)
        after = open(d.img, 'rb').read()
        z = b'\0' * 4096
        say(at(after, d.split, 4096) == z, f'{bsz}: an old slot with another key split over two free blocks: all of it '
                                           f'written over')
        say(at(after, d.tail, 1024) == z[:1024], f'{bsz}: the end of an old key alone in a free block: written over')
        say(at(after, d.body, 1024) == z[:1024], f'{bsz}: the body of an old key alone in a free block: written over')
        say(at(after, d.prealloc, 4096) == z, f'{bsz}: an old slot in blocks that a file holds unwritten: written over')
        say(at(after, d.text, 1024) == d.text_bytes, f'{bsz}: other text in a free block: not changed')
        own_bytes = b''.join(at(after, b * bsz, bsz) for b in d.own)[:4096]
        say(own_bytes == d.slot, f'{bsz}: the slot itself: not changed')
        copy = b''.join(at(after, o, bsz) for o in d.copy_at)[:4096]
        say(copy == d.copy, f'{bsz}: a copy of an old slot that a file wrote: not changed')
        say(b''.join(at(after, o, bsz) for o in d.pem_at) == b''.join(at(d.before, o, bsz) for o in d.pem_at),
            f'{bsz}: a PEM private key in a file: not changed')
        changed = sum(1 for i in range(0, len(after), 1024) if after[i:i + 1024] != d.before[i:i + 1024])
        say(d.row, f'{bsz}: debugfs found free blocks in a row for the old copies')
        say((found, changed) == (10, 10), f'{bsz}: the pieces written over: {found}, the pieces changed: {changed} (must '
                                          f'be 10 and 10: 4 of the split slot, the end, the body, 4 in the unwritten '
                                          f'blocks; nothing else)')
        say(kept == 6, f'{bsz}: the pieces that look like a key in files, counted: {kept} (must be 6: the 4 of the copy '
                       f'of a slot, the 2 of the PEM key with its first and last line; none of the slot itself)')
        r = subprocess.run(['e2fsck', '-fn', d.img], capture_output=True, text=True)
        say(r.returncode == 0, f'{bsz}: the file system is whole after (e2fsck -fn: {r.returncode})')
        r = debugfs(d.img, 'cat /prealloc')
        say(r == '', f'{bsz}: the file that holds the unwritten blocks reads as before (nothing)')
    fiemap_checks(mod, say)


class Kernel:
    """FS_IOC_FIEMAP of a stand-in kernel: the extents of each file by its path (logical, physical, length, flags)"""

    def __init__(self, extents):
        self.extents, self.asked = extents, []

    def __call__(self, fd, req, buf, mutate=True):
        assert req == 0xC020660B and mutate
        path = os.readlink(f'/proc/self/fd/{fd}')
        start, length, flags, _, count, _ = FIEMAP_HEAD.unpack_from(buf, 0)
        assert flags & 1 and length == (1 << 64) - 1 and len(buf) == FIEMAP_HEAD.size + count * FIEMAP_EXT.size
        self.asked.append(os.path.basename(path))
        ext = [e for e in self.extents.get(os.path.basename(path), []) if e[0] + e[2] > start][:count]
        whole = self.extents.get(os.path.basename(path), [])
        for k, (logical, physical, n, fl) in enumerate(ext):
            if (logical, physical, n, fl) == whole[-1]:
                fl |= 0x1
            FIEMAP_EXT.pack_into(buf, FIEMAP_HEAD.size + k * FIEMAP_EXT.size, logical, physical, n, 0, 0, fl, 0, 0, 0)
        FIEMAP_HEAD.pack_into(buf, 0, start, length, flags, len(ext), count, 0)
        return 0


def fiemap_checks(mod, say):
    top = os.path.join(WORK, 'walk')
    shutil.rmtree(top, ignore_errors=True)
    os.makedirs(os.path.join(top, 'sub'))
    outside = os.path.join(WORK, 'walk-outside')
    shutil.rmtree(outside, ignore_errors=True)
    os.makedirs(os.path.join(outside, 'deeper'))
    for p in ('many', 'sub/one', os.path.join(outside, 'target'), os.path.join(outside, 'deeper', 'f')):
        open(p if os.path.isabs(p) else os.path.join(top, p), 'wb').close()
    os.symlink(os.path.join(outside, 'target'), os.path.join(top, 'link-to-a-file'))
    os.symlink(outside, os.path.join(top, 'link-to-a-folder'))
    os.mkfifo(os.path.join(top, 'fifo'))
    # (600 extents, every third unwritten, some beyond the end)
    many = [(i * 4096, (1000 + i * 2) * 4096, 4096, 0x800 if i % 3 == 0 else 0) for i in range(600)]
    end = 1000 * 4096 + 1000 * 4096
    want = sorted((p, p + n) for _, p, n, f in many if f & 0x800 and p < end)
    k = Kernel({'many': many, 'one': [(0, 5 * 4096, 8192, 0x800)], 'target': [(0, 9 * 4096, 4096, 0x800)],
                'f': [(0, 11 * 4096, 4096, 0x800)]})
    got = sorted(mod.unwritten_spans(top, end, ioctl=k))
    say(got == sorted(want + [(5 * 4096, 7 * 4096)]),
        f'the unwritten extents of every regular file below the end, also beyond the first request: {len(got)} '
        f'(must be {len(want) + 1})')
    say(sorted(set(k.asked)) == ['many', 'one'],
        f'the walk asks only the regular files of the storage, follows no symbolic link: {sorted(set(k.asked))}')
    say(k.asked.count('many') == 3 and k.asked.count('one') == 1,
        f'each file asked until its last extent, and no more: {k.asked.count("many")} requests for 600 extents, '
        f'{k.asked.count("one")} for one')
    one = os.open(os.path.join(top, 'sub', 'one'), os.O_RDONLY)
    try:
        k2 = Kernel({'one': [(0, 5 * 4096, 8192, 0), (8192, 7 * 4096, 4096, 0x800 | 0x8)]})
        say(mod.unwritten_of(one, 1 << 40, ioctl=k2) == [(7 * 4096, 8 * 4096)],
            'an extent written is not taken; one unwritten is, whatever other flags it has')
    finally:
        os.close(one)


failed = 0


def say(ok, what):
    global failed
    print(f'{"ok" if ok else "FAIL"}: {what}', flush=True)
    failed += 0 if ok else 1


MUTANTS = {
    'K1 only the first piece of an old slot': ('                until = max(until, off + SLOT_SIZE)\n',
                                               '                until = max(until, off + PIECE)\n'),
    'K2 the body of a key not recognised': ('    return len(body) >= 64 and BASE64.issuperset(body)\n',
                                            '    return False\n'),
    'K3 the last line of a key not recognised': ('    if piece.startswith(MAGIC) or PEM_LINE in piece:\n',
                                                 '    if piece.startswith(MAGIC):\n'),
    'K4 unwritten extents not written over': (
        '            if not fs.used(block) or any(a <= off and off + PIECE <= b for a, b in unwritten):\n',
        '            if not fs.used(block):\n'),
    'K5 blocks in use written over': (
        '            if not fs.used(block) or any(a <= off and off + PIECE <= b for a, b in unwritten):\n',
        '            if True:\n'),
    'K6 the blocks of the slot written over': ('            if block in own:\n                continue\n',
                                               '            if False:\n                continue\n'),
    'K7 every extent taken as unwritten': ('            if flags & FIEMAP_EXTENT_UNWRITTEN and physical < end:\n',
                                           '            if physical < end:\n'),
    'K8 one request of FIEMAP only': ('        start = logical + length\n', '        return spans\n'),
    'K9 symbolic links followed in the walk': (
        '                st = os.lstat(path)\n                if not stat.S_ISREG(st.st_mode) or st.st_dev != dev:\n'
        '                    continue\n                fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | ',
        '                st = os.stat(path)\n                if not stat.S_ISREG(st.st_mode) or st.st_dev != dev:\n'
        '                    continue\n                fd = os.open(path, os.O_RDONLY | '),
    'K10 other text in free blocks written over': ('    if not (in_slot or keyish(p)) or not p.strip(b\'\\0\'):\n',
                                                   '    if not p.strip(b\'\\0\'):\n'),
}

os.makedirs(WORK, exist_ok=True)
if not (shutil.which('mke2fs') and shutil.which('debugfs') and shutil.which('e2fsck')):
    print('FAIL: no mke2fs, debugfs or e2fsck (e2fsprogs) on this computer')
    print('1 FAILED')
    sys.exit(1)
checks(load(SOURCE, 'key_copies'), say)
for name, (old, new) in MUTANTS.items():
    if SOURCE.count(old) != 1:
        say(False, f'mutation {name}: its text is {SOURCE.count(old)} times in the program (must be once)')
        continue
    caught = []
    try:
        with redirect_stdout(io.StringIO()):
            checks(load(SOURCE.replace(old, new), 'mutant_' + name.split()[0]),
                   lambda ok, what: caught.append(what) if not ok else None)
    except Exception as e:  # a mutant that breaks the program is caught as well
        caught.append(f'{type(e).__name__}: {e}')
    say(bool(caught), f'mutation {name} caught: {caught[0] if caught else "by no check"}')
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
