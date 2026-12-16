#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""flash_clear_test.py <hades-flash-clear> <toolchain folder> <work folder>: the free clusters of the boot partition
written over with zeros (usr/lib/libreelec/hades-flash-clear, 2.0), on FAT file systems made here with the mkfs.fat
(dosfstools) and the mtools of the toolchain of the build folder, over a file of random bytes (what an old file system
left), each read and written as a file, as the program reads and writes the partition:
  - a FAT12, a FAT16 with clusters of 16 KiB (as the boot partition of the image), a FAT16 that mformat makes as
    scripts/mkimage does, and a FAT32 whose root directory has several clusters: a kernel and GRUB replaced as an update
    replaces them (written next to the old one, which is deleted, and renamed), a file split around a deleted one, a
    deleted folder with files, a deleted file of zeros, folders and files that stay; after the program, every cluster that
    every copy of the FAT says is free reads as zeros, and every other byte of the file is what it was (the boot sector,
    FSInfo, the FATs, the directories, the files, what lies after the file system); fsck.fat -n finds nothing before and
    after; the files read back as they were written; a second run writes nothing; the program counts the free clusters
    as this test reads them (on its own, from the boot sector and the FAT);
  - nothing at all is written, and the reason is said, when: the copies of the FAT differ, the state byte of the boot
    sector or FAT[1] says dirty or a disk error, the boot sector has no 55 AA, it says more sectors than the partition,
    a chain reaches a free cluster, loops, leaves the volume, or is shared by two files, a file is longer than its chain,
    a directory (or a cluster of the root of a FAT32) is marked free, or the partition is mounted writable;
  - free_clusters itself: a cluster that any copy of the FAT says is used, bad or reserved is not free (the union of the
    copies).
The program runs in a Python of its own for each case (a runner that gives it the list of mounts of the case), with a
limit of time and of memory. Each of the mutations of the program (MUTANTS) must fail a check. The last line: ALL
PASSED, or N FAILED."""
import importlib.util
import os
import random
import shutil
import struct
import subprocess
import sys
from importlib.machinery import SourceFileLoader

PROGRAM, TOOLS, WORK = sys.argv[1], sys.argv[2], sys.argv[3]
SOURCE = open(PROGRAM, encoding='utf-8').read()
sys.dont_write_bytecode = True
MKFS = os.path.join(TOOLS, 'sbin', 'mkfs.fat')
FSCK = os.path.join(TOOLS, 'sbin', 'fsck.fat')
MT = {n: os.path.join(TOOLS, 'bin', n) for n in ('mformat', 'mcopy', 'mmd', 'mdel', 'mdeltree', 'mren')}
ENV = {'PATH': '/usr/bin:/bin', 'LC_ALL': 'C', 'HOME': WORK, 'MTOOLS_SKIP_CHECK': '1',
       'MTOOLSRC': os.path.join(WORK, 'mtoolsrc')}
RUNNER = os.path.join(WORK, 'runner.py')
RUNNER_SOURCE = '''import importlib.util, resource, sys
from importlib.machinery import SourceFileLoader
sys.dont_write_bytecode = True
resource.setrlimit(resource.RLIMIT_AS, (1 << 30, 1 << 30))
loader = SourceFileLoader('hades_flash_clear', sys.argv[1])
spec = importlib.util.spec_from_loader('hades_flash_clear', loader)
mod = importlib.util.module_from_spec(spec)
loader.exec_module(mod)
mod.MOUNTS = sys.argv[2]
sys.exit(mod.main(['hades-flash-clear', sys.argv[3]]))
'''
MiB = 1024 * 1024
EOC = {12: 0xFFF, 16: 0xFFFF, 32: 0x0FFFFFFF}
BAD = {12: 0xFF7, 16: 0xFFF7, 32: 0x0FFFFFF7}
RESERVED = {12: 0xFF0, 16: 0xFFF0, 32: 0x0FFFFFF0}
CLEAN = {16: (0x8000, 0x4000), 32: (0x08000000, 0x04000000)}


class Caught(Exception):
    pass


def load(source, name):
    path = os.path.join(WORK, f'{name}.py')
    with open(path, 'w', encoding='utf-8') as f:
        f.write(source)
    loader = SourceFileLoader(name, path)
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod, path


def u16(b, o):
    return struct.unpack_from('<H', b, o)[0]


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


class Geo:
    '''The geometry and the FAT of an image, read here on their own (not with the program under test).'''

    def __init__(self, b):
        self.bps, self.spc, self.rsvd, self.nfats, self.rootent, t16, _, f16 = struct.unpack_from('<HBHBHHBH', b, 11)
        t32, f32 = struct.unpack_from('<II', b, 32)
        self.total, self.fatsz = t16 or t32, f16 or f32
        self.clus = self.bps * self.spc
        root_secs = -(-self.rootent * 32 // self.bps)
        self.root_start = (self.rsvd + self.nfats * self.fatsz) * self.bps
        self.data = self.root_start + root_secs * self.bps
        self.count = (self.total - self.data // self.bps) // self.spc
        self.type = 12 if self.count < 4085 else 16 if self.count < 65525 else 32
        self.last = self.count + 1
        self.root_clus = u32(b, 44) if self.type == 32 else 0

    def fat(self, i):
        return (self.rsvd + i * self.fatsz) * self.bps

    def get(self, b, i, c):
        o = self.fat(i)
        if self.type == 32:
            return u32(b, o + 4 * c) & 0x0FFFFFFF
        if self.type == 16:
            return u16(b, o + 2 * c)
        v = u16(b, o + c + c // 2)
        return v >> 4 if c & 1 else v & 0xFFF

    def put(self, b, i, c, v):
        o = self.fat(i)
        if self.type == 32:
            struct.pack_into('<I', b, o + 4 * c, (u32(b, o + 4 * c) & 0xF0000000) | v)
        elif self.type == 16:
            struct.pack_into('<H', b, o + 2 * c, v)
        else:
            w = u16(b, o + c + c // 2)
            w = (w & 0x000F) | (v << 4) if c & 1 else (w & 0xF000) | v
            struct.pack_into('<H', b, o + c + c // 2, w)

    def put_all(self, b, c, v):
        for i in range(self.nfats):
            self.put(b, i, c, v)

    def where(self, c):
        o = self.data + (c - 2) * self.clus
        return o, o + self.clus

    def free(self, b):
        return {c for c in range(2, self.last + 1) if all(self.get(b, i, c) == 0 for i in range(self.nfats))}

    def chain(self, b, c):
        out = []
        while 2 <= c <= self.last and c not in out:
            out.append(c)
            c = self.get(b, 0, c)
        return out

    def entries(self, b, first=None):
        '''{8.3 name: (offset of the entry, attributes, first cluster, size)} of the root (first None) or a folder.'''
        if first is None and self.type != 32:
            spans = [(self.root_start, self.data)]
        else:
            spans = [self.where(c) for c in self.chain(b, self.root_clus if first is None else first)]
        out = {}
        for a, z in spans:
            for o in range(a, z, 32):
                if b[o] == 0:
                    return out
                attr = b[o + 11]
                if b[o] == 0xE5 or attr & 0x3F == 0x0F:
                    continue
                name = bytes(b[o:o + 11]).decode('ascii', 'replace')
                fc = u16(b, o + 26) | ((u16(b, o + 20) << 16) if self.type == 32 else 0)
                out[name] = (o, attr, fc, u32(b, o + 28))
        return out

    def lookup(self, b, path):
        first = None
        for part in path.split('/'):
            base, _, ext = part.partition('.')
            e = self.entries(b, first)[f'{base:<8}{ext:<3}']
            first = e[2]
        return e


def data(seed, n):
    return random.Random(seed).randbytes(n)


def tool(*args):
    r = subprocess.run(list(args), env=ENV, capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f'{os.path.basename(args[0])} {" ".join(args[1:])}: {r.stderr.strip() or r.stdout.strip()}')
    return r.stdout


class Image:
    '''An image of a FAT made over random bytes, filled as the boot partition is through updates.'''

    def __init__(self, name, fmt, file_mib, fs_kib):
        self.name, self.img = name, os.path.join(WORK, f'{name}.img')
        with open(self.img, 'wb') as f:
            f.write(data(name, int(file_mib * MiB)))
        if fmt == 'mformat':
            # (as scripts/mkimage formats the boot partition of the image)
            tool(MT['mformat'], '-i', self.img, '-v', 'LIBREELEC', '-N', '1234ABCD', '::')
        else:
            tool(MKFS, *fmt, '-S', '512', '-i', '1234ABCD', '--invariant', '-n', 'HADESTEST', self.img, str(fs_kib))
        b = open(self.img, 'rb').read(512)
        self.geo = Geo(b)
        size = self.geo.total * self.geo.bps
        self.files = {}
        clus = self.geo.clus
        put = self.put
        tool(MT['mmd'], '-i', self.img, '::/EFI', '::/EFI/BOOT', '::/OLD', '::/OLD/SUB', '::/KEEP')
        put('EFI/BOOT/GRUBX64.EFI', 3 * clus + 100)
        put('EFI/BOOT/MMX64.EFI', 2 * clus + 7)
        put('SYSTEM', size // 4)
        put('KERNEL', size // 12)
        # an update: the new kernel next to the old one, the old one deleted, the new one renamed; GRUB the same
        put('KERNEL.NEW', size // 12 + 3 * clus)
        self.delete('KERNEL')
        self.rename('KERNEL.NEW', 'KERNEL')
        put('EFI/BOOT/GRUBX64.NEW', 3 * clus + 900)
        self.delete('EFI/BOOT/GRUBX64.EFI')
        self.rename('EFI/BOOT/GRUBX64.NEW', 'GRUBX64.EFI', folder='EFI/BOOT/')
        # a file split around a deleted one
        put('F1.BIN', 2 * clus)
        put('F2.BIN', 5 * clus)
        put('F3.BIN', clus + 1)
        self.delete('F2.BIN')
        put('F4.BIN', 9 * clus - 5)
        # a file of zeros and a folder with files, deleted at the end (mtools takes the first free clusters)
        put('ZERO.BIN', 4 * clus, zero=True)
        for i in range(6):
            put(f'OLD/SUB/S{i}.BIN', clus * (i + 1) - 3)
        put('OLD/O.BIN', 2 * clus)
        # files that stay in a folder (two of the same size), one more in the root, and enough small files in the root
        # for the root of a FAT32 to take several clusters
        put('KEEP/A.BIN', 3 * clus - 1)
        put('KEEP/B.BIN', 3 * clus - 1)
        put('SIZED.BIN', 2 * clus + 10)
        for i in range(70):
            put(f'NOTE{i:03d}.TXT', 100 + i)
        self.delete('ZERO.BIN')
        for p in [p for p in self.files if p.startswith('OLD/')]:
            del self.files[p]
        tool(MT['mdeltree'], '-i', self.img, '::/OLD')
        self.base = open(self.img, 'rb').read()

    def put(self, path, n, zero=False):
        content = bytes(n) if zero else data(f'{self.name}/{path}', n)
        src = os.path.join(WORK, 'put.bin')
        with open(src, 'wb') as f:
            f.write(content)
        tool(MT['mcopy'], '-i', self.img, src, f'::/{path}')
        self.files[path] = content

    def delete(self, path):
        tool(MT['mdel'], '-i', self.img, f'::/{path}')
        del self.files[path]

    def rename(self, path, new, folder=''):
        tool(MT['mren'], '-i', self.img, f'::/{path}', new)
        self.files[folder + new] = self.files.pop(path)

    def read_back(self):
        '''the files whose content in the image is not what was written'''
        bad = []
        out = os.path.join(WORK, 'got.bin')
        for path, content in self.files.items():
            if os.path.exists(out):
                os.unlink(out)
            try:
                tool(MT['mcopy'], '-i', self.img, f'::/{path}', out)
                ok = open(out, 'rb').read() == content
            except RuntimeError:
                ok = False
            if not ok:
                bad.append(path)
        return bad


def fsck(img):
    r = subprocess.run([FSCK, '-n', img], env=ENV, capture_output=True, text=True)
    return r.returncode, (r.stdout + r.stderr).strip().splitlines()[-1:]


def run(program, img, writable=False):
    '''the program on img, in a Python of its own: (exit status, last line)'''
    mounts = os.path.join(WORK, 'mounts')
    with open(mounts, 'w') as f:
        f.write('/dev/root / ext4 rw,relatime 0 0\nproc /proc proc rw 0 0\n')
        f.write(f'{img} /flash vfat {"rw" if writable else "ro"},noatime,fmask=0022 0 0\n')
    try:
        r = subprocess.run([sys.executable, '-I', RUNNER, program, mounts, img], env=ENV, capture_output=True,
                           text=True, timeout=30)
    except subprocess.TimeoutExpired:
        return None, 'it did not end in 30 s'
    lines = (r.stdout + r.stderr).strip().splitlines()
    return r.returncode, lines[-1] if lines else ''


def write(img, b):
    with open(img, 'wb') as f:
        f.write(b)


def normal_checks(program, im, say):
    g, base = im.geo, im.base
    write(im.img, base)
    free = g.free(base)
    zero = bytes(g.clus)
    dirty = [c for c in free if base.__getitem__(slice(*g.where(c))) != zero]
    say(len(dirty) > 0 and len(dirty) < len(free),
        f'{im.name}: FAT{g.type}, clusters of {g.clus} bytes, {g.count} clusters: {len(free)} free, {len(dirty)} of them '
        f'not zero before')
    rc, line = fsck(im.img)
    say(rc == 0, f'{im.name}: fsck.fat -n before: {rc} {line}')
    rc, line = run(program, im.img)
    say(rc == 0 and 'boot partition cleared: ' in line, f'{im.name}: the program: {rc}, "{line}"')
    say(f' {len(free)} free of {g.count} ' in line, f'{im.name}: it counts {len(free)} free clusters of {g.count}')
    after = open(im.img, 'rb').read()
    want = bytearray(base)
    for c in free:
        a, z = g.where(c)
        want[a:z] = zero
    say(len(after) == len(base), f'{im.name}: the image keeps its size')
    if after != want:
        diff = [i for i in range(0, min(len(after), len(want)), 512) if after[i:i + 512] != want[i:i + 512]]
        free_nz = [c for c in free if after[slice(*g.where(c))] != zero]
        say(False, f'{im.name}: every free cluster zero and every other byte as before: {len(diff)} sectors differ '
                   f'(first at {diff[0] if diff else "?"}), {len(free_nz)} free clusters not zero')
    else:
        say(True, f'{im.name}: every free cluster zero and every other byte as before (the boot sector, the FATs, '
                  f'the directories, the files, the {len(base) - g.total * g.bps} bytes after the file system)')
    rc, line = fsck(im.img)
    say(rc == 0, f'{im.name}: fsck.fat -n after: {rc} {line}')
    bad = im.read_back()
    say(not bad, f'{im.name}: the {len(im.files)} files read back as written{": not " + ", ".join(bad) if bad else ""}')
    rc, line = run(program, im.img)
    say(rc == 0 and ', 0 were not zero (0.0 MiB written)' in line and open(im.img, 'rb').read() == after,
        f'{im.name}: a second run writes nothing: "{line}"')


def refusals(im):
    '''(what, the change to the image, the reason that the program has to give, writable)'''
    g = im.geo
    b0 = im.base
    k = g.chain(b0, g.lookup(b0, 'KERNEL')[2])
    a = g.lookup(b0, 'KEEP/A.BIN')
    free = sorted(g.free(b0))

    def fats_differ(b):
        g.put(b, 1, free[len(free) // 2], EOC[g.type])

    def state(b):
        b[0x41 if g.type == 32 else 0x25] |= 0x01

    def fat1(bit):
        def f(b):
            for i in range(g.nfats):
                g.put(b, i, 1, g.get(b, i, 1) & ~bit)
        return f

    def no_sig(b):
        b[510:512] = b'\0\0'

    def too_big(b):
        struct.pack_into('<H', b, 19, 0)
        struct.pack_into('<I', b, 32, len(b) // g.bps + 64)

    def broken(b):
        g.put_all(b, k[1], 0)

    def loop(b):
        g.put_all(b, k[-1], k[0])

    def out_of_range(b):
        g.put_all(b, k[-1], g.last + 1)

    def shared(b):
        o = g.lookup(b, 'KEEP/B.BIN')[0]
        struct.pack_into('<H', b, o + 26, a[2] & 0xFFFF)
        struct.pack_into('<H', b, o + 20, a[2] >> 16 if g.type == 32 else 0)

    def longer(b):
        o = g.lookup(b, 'SIZED.BIN')[0]
        struct.pack_into('<I', b, o + 28, u32(b, o + 28) + g.clus)

    def folder_free(b):
        g.put_all(b, g.lookup(b, 'KEEP')[2], 0)

    def root_free(b):
        g.put_all(b, g.chain(b, g.root_clus)[1], 0)

    out = [('a folder marked free', folder_free, 'KEEP: its chain reaches the free cluster', False)]
    if g.type == 32:
        assert len(g.chain(b0, g.root_clus)) > 1, 'the root of the FAT32 has one cluster'
        out.append(('a cluster of the root marked free', root_free, 'the root directory: its chain reaches the free', False))
    out += [('the copies of the FAT differ', fats_differ, 'the copies of the FAT differ', False),
            ('the state byte says dirty', state, 'the state byte of its boot sector', False),
            ('no 55 AA', no_sig, 'does not end in 55 AA', False),
            ('more sectors than the partition', too_big, 'the boot sector says', False),
            ('a chain that reaches a free cluster', broken, 'its chain reaches the free cluster', False),
            ('a chain that loops', loop, 'its chain loops', False),
            ('a chain that leaves the volume', out_of_range, f'points to {g.last + 1:#x}', False),
            ('two files that share their clusters', shared, 'share cluster', False),
            ('a file longer than its chain', longer, 'clusters for', False),
            ('mounted writable', lambda b: None, 'is mounted writable', True)]
    if g.type in CLEAN:
        out += [('FAT[1] says dirty', fat1(CLEAN[g.type][0]), 'marked dirty (FAT[1])', False),
                ('FAT[1] says a disk error', fat1(CLEAN[g.type][1]), 'disk error (FAT[1])', False)]
    return out


def refusal_checks(program, im, say):
    for what, change, reason, writable in refusals(im):
        b = bytearray(im.base)
        change(b)
        b = bytes(b)
        write(im.img, b)
        rc, line = run(program, im.img, writable)
        same = open(im.img, 'rb').read() == b
        say(rc == 1 and reason in line and same,
            f'{im.name}: {what}: nothing written{"" if same else " (BUT THE IMAGE CHANGED)"}: {rc}, "{line}"')
    write(im.img, im.base)


def union_checks(mod, im, say):
    g, b = im.geo, im.base
    vol = mod.Volume(b[:4096], len(b))
    fa = b[g.fat(0):g.fat(1)]
    fb = bytearray(fa)
    free = sorted(g.free(b))
    x, y, z = free[0], free[len(free) // 2], free[-1]
    sub = Geo(b)
    sub.rsvd, sub.nfats = 0, 1
    for c, v in ((x, EOC[g.type]), (y, BAD[g.type]), (z, RESERVED[g.type])):
        sub.put(fb, 0, c, v)
    want = set(free) - {x, y, z}
    got = mod.free_clusters(vol, [fa, bytes(fb)]), mod.free_clusters(vol, [bytes(fb), fa])
    say(got[0] == want and got[1] == want,
        f'{im.name}: free_clusters: a cluster that one copy of the FAT says is used, bad or reserved is not free, '
        f'whichever copy says it')


def checks(program, mod, images, say):
    for im in images:
        normal_checks(program, im, say)
        refusal_checks(program, im, say)
        union_checks(mod, im, say)


failed = 0


def say(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += 0 if ok else 1


MUTANTS = {
    'F1 the mounts not read': [('    want = os.stat(path)\n    try:\n',
                                '    return False\n    want = os.stat(path)\n    try:\n')],
    'F2 the copies of the FAT not compared': [('    if any(f != fats[0] for f in fats[1:]):\n', '    if False:\n')],
    'F3 only the first copy of the FAT read for the free clusters': [
        ('if all(t[c] == 0 for t in tables)}\n', 'if tables[0][c] == 0}\n')],
    'F4 the state byte not read': [('        if state & DIRTY_STATE:\n', '        if False:\n')],
    'F5 the clean bit of FAT[1] not read': [('        if not t[1] & clean:\n', '        if False:\n')],
    'F6 the error bit of FAT[1] not read': [('        if not t[1] & noerr:\n', '        if False:\n')],
    'F7 no 55 AA taken': [("        if len(bs) < 512 or bs[510:512] != b'\\x55\\xaa':\n", '        if len(bs) < 512:\n')],
    'F8 the size of the partition not compared': [('        if self.total * self.bps > size:\n', '        if False:\n')],
    'F9 the clusters not bounded by the count of the volume': [
        ('        n = self.last + 1\n        if self.type == 32:\n',
         '        n = len(fat) // 4 if self.type == 32 else len(fat) // 2 if self.type == 16 else len(fat) * 2 // 3\n'
         '        if self.type == 32:\n'),
        ('    return {c for c in range(2, vol.last + 1) if all(',
         '    return {c for c in range(2, len(tables[0])) if all('),
        ("        if not 2 <= c <= self.last:\n            raise NotSwept(f'cluster {c} is not one of the volume",
         "        if False:\n            raise NotSwept(f'cluster {c} is not one of the volume"),
        ('                if off < vol.first_data * vol.bps or last_end > vol.total * vol.bps:\n',
         '                if False:\n')],
    'F10 the clusters of the folders not kept': [
        ("        if v == 0:\n            raise NotSwept(f'{what}: its chain reaches the free cluster {c}')\n",
         '        if v == 0:\n            return out\n'),
        ('    clear = free_clusters(vol, fats) - set(used)\n', '    clear = free_clusters(vol, fats)\n')],
    'F11 a file longer than its chain taken': [
        ('                if len(fc) != (size + vol.clus - 1) // vol.clus:\n', '                if False:\n')],
    'F12 shared clusters taken': [('            if c in used:\n', '            if False:\n')],
    'F13 loops not seen': [('        if c in seen:\n', '        if False:\n')],
    'F14 the cluster after the free one written': [('                    dirty.append(c + i)\n',
                                                     '                    dirty.append(c + i + 1)\n')],
}

os.makedirs(WORK, exist_ok=True)
missing = [p for p in [MKFS, FSCK] + list(MT.values()) if not os.access(p, os.X_OK)]
if missing:
    print(f'FAIL: not in the toolchain: {", ".join(missing)}')
    print('1 FAILED')
    sys.exit(1)
with open(RUNNER, 'w') as f:
    f.write(RUNNER_SOURCE)
open(ENV['MTOOLSRC'], 'w').close()
images = [Image('fat12', ['-F', '12', '-s', '4'], 4.5, 4096),
          Image('fat16', ['-F', '16', '-s', '32'], 73, 72 * 1024),
          Image('fat16-mformat', 'mformat', 24, 0),
          Image('fat32', ['-F', '32', '-s', '1'], 41, 40 * 1024)]
mod, path = load(SOURCE, 'hades_flash_clear')
checks(path, mod, images, say)
for name, changes in MUTANTS.items():
    src = SOURCE
    bad = [old for old, new in changes if src.count(old) != 1]
    if bad:
        say(False, f'mutation {name}: its text is not once in the program: {bad[0][:60]!r}')
        continue
    for old, new in changes:
        src = src.replace(old, new)
    caught = []

    def first(ok, what):
        if not ok:
            caught.append(what)
            raise Caught()
    try:
        mmod, mpath = load(src, 'mutant_' + name.split()[0])
        checks(mpath, mmod, images, first)
    except Caught:
        pass
    except Exception as e:  # a mutant that breaks the program is caught as well
        caught.append(f'{type(e).__name__}: {e}')
    say(bool(caught), f'mutation {name} caught: {caught[0] if caught else "by no check"}')
for im in images:
    os.unlink(im.img)
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
