#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What packages/tools/installer/scripts/hades-beside does to a disk that has another system, on disks that are files made
here, and to the boot menu of a PC that is a folder. Every write is seen: outside the free space only the two copies of
the partition table change, and in them only the two entries of LibreELEC Hades; the disk is then taken as a power cut
would leave it at each write, whole, half or in pieces, and has to end well from there. No disk of this PC is opened.

usage: beside_test.py <hades-beside> <LibreELEC-Hades-Installer.py> <work folder>
"""
import binascii
import contextlib
import errno
import hashlib
import importlib.machinery
import importlib.util
import io
import json
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import traceback
import uuid

sys.dont_write_bytecode = True
PROGRAM, LIBRARY, WORK = (os.path.abspath(p) for p in sys.argv[1:4])
MIB, GB = 1 << 20, 10 ** 9
ESP, LINUX = 'c12a7328-f81f-11d2-ba4b-00a0c93ec93b', '0fc63daf-8483-4772-8e79-3d69d8477de4'
G = '8be4df61-93ca-11d2-aa0d-00e098032b8c'
failed = 0


def say(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += 0 if ok else 1


def load(program):
    """The program at that path, with the installer for Linux next to it."""
    folder = tempfile.mkdtemp(prefix='hades-beside-')
    shutil.copy(program, os.path.join(folder, 'hades-beside'))
    os.symlink(LIBRARY, os.path.join(folder, 'hades-installer-linux.py'))
    loader = importlib.machinery.SourceFileLoader('hades_beside', os.path.join(folder, 'hades-beside'))
    m = importlib.util.module_from_spec(importlib.util.spec_from_loader('hades_beside', loader))
    loader.exec_module(m)
    shutil.rmtree(folder)
    return m


# ------------------------------------------------------------------------------------------------ disks that are files

def fat16(size, files):
    """The start of a FAT16 of size bytes with those files ({'EFI/BOOT/grub.cfg': bytes})."""
    spc = next(n for n in (8, 16, 32, 64) if size // 512 // n < 65000)
    fat_sectors = (size // 512 // spc + 2) * 2 // 512 + 1
    boot = bytearray(512)
    boot[:3], boot[3:11] = b'\xeb\x3c\x90', b'mkfs.fat'
    struct.pack_into('<HBHBHHBHHHII', boot, 11, 512, spc, 4, 2, 512, 0, 0xF8, fat_sectors, 63, 255, 0, size // 512)
    boot[510:512] = b'\x55\xaa'
    table, data = [0xFFF8, 0xFFFF], bytearray()
    cluster = spc * 512

    def store(b):
        if not b:
            return 0
        first, n = len(table), -(-len(b) // cluster)
        table.extend([first + i + 1 for i in range(n - 1)] + [0xFFFF])
        data.extend(b.ljust(n * cluster, b'\0'))
        return first

    def within(tree, parent):
        """The first cluster of a folder (it starts with itself and the one that it is in), and what goes there."""
        first = store(bytes(64 + 64 * len(tree)))
        dots = b''.join(name.ljust(11) + b'\x10' + bytes(14) + struct.pack('<HI', c, 0) for name, c in ((b'.', first), (b'..', parent)))
        body = dots + folder(tree, first)
        data[(first - 2) * cluster:(first - 2) * cluster + len(body)] = body
        return first

    def folder(tree, here=0):
        out = b''
        for name, what in tree.items():
            base, _, ext = name.upper().partition('.')
            short = ((base if len(base) < 9 else base[:6] + '~1').ljust(8) + ext[:3].ljust(3)).encode()
            sub = isinstance(what, dict)
            at = within(what, here) if sub else store(what)
            if len(base) > 8 or len(ext) > 3:
                # (a long name, 13 letters in each entry before it, the last ones first)
                total = 0
                for c in short:
                    total = ((total & 1) << 7) + (total >> 1) + c & 0xFF
                n = -(-len(name) // 13)
                w = (name + ('\0' if len(name) % 13 else '')).ljust(13 * n, '\uffff').encode('utf-16-le')
                for i in range(n, 0, -1):
                    x = w[26 * (i - 1):26 * i]
                    out += bytes([i | (0x40 if i == n else 0)]) + x[:10] + b'\x0f\0' + bytes([total]) + x[10:22] + b'\0\0' + x[22:26]
            out += short + bytes([0x10 if sub else 0x20]) + bytes(14) + \
                struct.pack('<HI', at, 0 if sub else len(what))
        return out
    tree = {}
    for path, b in files.items():
        at = tree
        *up, name = path.split('/')
        for p in up:
            at = at.setdefault(p, {})
        at[name] = b
    root = folder(tree).ljust(512 * 32, b'\0')
    fat = struct.pack(f'<{len(table)}H', *table).ljust(fat_sectors * 512, b'\0')
    return bytes(boot).ljust(4 * 512, b'\0') + fat + fat + root + bytes(data)


class Other:
    """A partition of another system: a kind, a place in MiB, a name, attributes, and what it holds at its start."""

    def __init__(self, number, kind, first, size, name='', attributes=0, data=None, guid=None):
        self.number, self.kind, self.first, self.size, self.name, self.attributes = number, kind, first, size, name, attributes
        self.guid = guid or str(uuid.uuid5(uuid.UUID(int=number), name))
        self.data = random.Random(number).randbytes(9000) if data is None else data


def usual():
    """Ubuntu in a disk with a hole in the numbers, a name with accents, attributes that nobody knows, and free space."""
    return [Other(1, ESP, 1, 100, 'Sistema de arranque é', 1, fat16(100 * MIB, {'EFI/ubuntu/shimx64.efi': b'MZ' * 900, 'EFI/BOOT/BOOTX64.EFI': b'MZ'})),
            Other(2, LINUX, 200, 700, 'raíz', 0x1004 << 48, bytes(0x438) + b'\x53\xef' + bytes(200)),
            Other(7, LINUX, 101, 90, 'datos', 0xA5 << 48)]


GUID = '11111111-2222-3333-4444-555555555555'


def make(path, size, parts, sector=512, count=128, entry=128, first=None, end=None):
    """A disk of size bytes with a GPT of those partitions. end: the bytes that the table says that the disk has."""
    sectors = (end or size) // sector
    entries = bytearray(count * entry)
    for p in parts:
        raw = uuid.UUID(p.kind).bytes_le + uuid.UUID(p.guid).bytes_le + struct.pack(
            '<QQQ', p.first * MIB // sector, (p.first + p.size) * MIB // sector - 1, p.attributes) + p.name.encode('utf-16-le').ljust(72, b'\0')
        entries[(p.number - 1) * entry:(p.number - 1) * entry + 128] = raw
    blocks = -(-len(entries) // sector)
    usable = first or 2 + blocks

    def header(here, there, table):
        # (92 bytes, and a header that is longer than they are, as some tools write it, keeps what it says there)
        h = bytearray(struct.pack('<8sIIIIQQQQ16sQIII', b'EFI PART', 0x10000, 92, 0, 0, here, there, usable, sectors - 2 - blocks,
                                  uuid.UUID(GUID).bytes_le, table, count, entry, binascii.crc32(entries)))
        struct.pack_into('<I', h, 16, binascii.crc32(h))
        return bytes(h)
    with open(path, 'wb') as f:
        f.truncate(size)
        mbr = bytearray(random.Random(5).randbytes(440) + bytes(72))
        mbr[446:462] = struct.pack('<B3sB3sII', 0, b'\0\2\0', 0xEE, b'\xff' * 3, 1, min(sectors - 1, 0xFFFFFFFF))
        mbr[510:512] = b'\x55\xaa'
        for at, b in ((0, bytes(mbr)), (sector, header(1, sectors - 1, 2)), (2 * sector, entries),
                      ((sectors - 1 - blocks) * sector, entries), ((sectors - 1) * sector, header(sectors - 1, 1, sectors - 1 - blocks)),
                      *((p.first * MIB, p.data) for p in parts)):
            f.seek(at)
            f.write(b)
    return path


def data(path):
    """{offset: 4096 bytes} of all of a file that is not zeros."""
    out = {}
    with open(path, 'rb') as f:
        size, at = os.fstat(f.fileno()).st_size, 0
        while at < size:
            try:
                at = os.lseek(f.fileno(), at, os.SEEK_DATA)
            except OSError:
                break
            end = os.lseek(f.fileno(), at, os.SEEK_HOLE)
            at -= at % 4096
            while at < end:
                b = os.pread(f.fileno(), 4096, at)
                if any(b):
                    out[at] = b
                at += 4096
    return out


def patch(path, at, b):
    with open(path, 'r+b') as f:
        f.seek(at)
        f.write(b)


class Pc:
    """A disk of a file, a firmware of a folder and the notes on the medium; and every write to the disk."""

    def __init__(self, m, name, size=20 * GB, parts=None, sector=512, **how):
        self.m, self.sector, self.size = m, sector, size
        self.folder = os.path.join(WORK, name)
        shutil.rmtree(self.folder, ignore_errors=True)
        os.makedirs(self.folder)
        self.path = make(os.path.join(self.folder, 'disk'), size, usual() if parts is None else parts, sector, **how)
        self.vars = os.path.join(self.folder, 'firmware', 'efivars')
        os.makedirs(self.vars)
        self.notes = m.Notes(os.path.join(self.folder, 'notes'))
        m.FILE_SECTOR = sector
        m.H.EFIVARS = self.vars
        self.disk = m.H.Disk('sdz')
        self.disk.path, self.disk.size, self.disk.model, self.disk.serial, self.disk.seq = self.path, size, 'Test disk', 'SERIAL9', '7'
        self.writes = []

    def var(self, name, b, guid=G, attributes=7):
        with open(os.path.join(self.vars, f'{name}-{guid}'), 'wb') as f:
            f.write(struct.pack('<I', attributes) + b)

    def firmware(self):
        """A PC with Ubuntu, a network start and a disk that is not there, in an order of its own."""
        def option(text, nodes, extra=b''):
            return struct.pack('<IH', 1, len(nodes)) + text.encode('utf-16-le') + b'\0\0' + nodes + extra
        guid = usual()[0].guid
        hd = struct.pack('<BBHIQQ', 4, 1, 42, 1, 2048, 204800) + uuid.UUID(guid).bytes_le + b'\2\2'
        file = '\\EFI\\ubuntu\\shimx64.efi'.encode('utf-16-le') + b'\0\0'
        self.var('Boot0000', option('ubuntu', hd + struct.pack('<BBH', 4, 4, 4 + len(file)) + file + b'\x7f\xff\4\0', b'RC'))
        self.var('Boot0003', option('Network', b'\3\x0b\x25\0' + bytes(33) + b'\x7f\xff\4\0'))
        self.var('Boot0001', b'\1\0\0\0\xff\xff')
        self.var('BootOrder', struct.pack('<3H', 3, 0, 0x80))
        self.var('BootCurrent', struct.pack('<H', 3))
        return self

    def nvram(self):
        return {n: open(os.path.join(self.vars, n), 'rb').read() for n in sorted(os.listdir(self.vars))}

    def state(self):
        return self.m.state_of(self.disk, self.notes)

    def look(self):
        s = self.state()
        assert s[0] == 'free', s
        return s[1]

    def begin(self, mb=12000):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.m.begin(self.disk, '7', self.m.plan_id(self.look(), mb), mb, self.notes)
        return out.getvalue()

    def pair(self):
        with open(self.path, 'rb') as f:
            return self.m.Table(lambda at, n: os.pread(f.fileno(), n, at), self.size, self.sector).ours()

    def fill(self, key=None, menu_uuid=None, files=None):
        """What the installer puts in the two partitions: a system partition, and a storage with its key slot."""
        a, b = self.pair()
        ext4 = os.path.join(self.folder, 'storage')
        top = os.path.join(self.folder, 'tree/.hades-secureboot')
        os.makedirs(top, exist_ok=True)
        slot = (b'hades-secureboot-slot 1\n' + (key or b'')).ljust(4096, b'\n')
        with open(top + '/key', 'wb') as f:
            f.write(slot)
        with open(top + '/drive', 'wb') as f:
            f.write(b'HadesMap\1' + bytes(71) + b'\n' * 69552)
        with open(ext4, 'wb') as f:
            f.truncate(32 * MIB)
        u = str(uuid.uuid4())
        subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext4', '-m', '0', '-U', u, '-d', self.folder + '/tree', ext4], check=True)
        menu = f'# hades-features: storage-anywhere\nlinux /KERNEL boot=UUID=1 disk=UUID={menu_uuid or u}\n'.encode()
        what = {'KERNEL': b'MZ kernel', 'SYSTEM': b'hsqs' * 999, 'EFI/BOOT/grub.cfg': menu, **(files or {})}
        patch(self.path, a.first * self.sector, fat16((a.last - a.first + 1) * self.sector, what))
        for at, piece in data(ext4).items():
            patch(self.path, b.first * self.sector + at, piece)
        return slot

    def finish(self):
        return self.m.finish(self.disk, '7', self.notes, 'F8')

    def remove(self):
        return self.m.remove(self.disk, '7', self.notes)

    @contextlib.contextmanager
    def seen(self):
        """The writes of the program to the disk meanwhile: [[(offset, bytes)] of each one between two fsync], and in
        self.then the files of the notes and of the firmware as they were at each."""
        H, fsync, groups = self.m.H, os.fsync, [[]]
        self.then = []
        write, there = H._pwrite_all, os.stat(self.path)

        def pwrite(fd, b, at):
            if len(self.then) < len(groups):
                self.then.append(self.kept())
            groups[-1].append((at, bytes(b)))
            write(fd, b, at)

        def sync(fd):
            if os.path.samestat(os.fstat(fd), there) and groups[-1]:
                groups.append([])
        H._pwrite_all, os.fsync = pwrite, sync
        try:
            yield groups
        finally:
            H._pwrite_all, os.fsync = write, fsync

    def kept(self):
        return [(d, {n: open(os.path.join(d, n), 'rb').read() for n in os.listdir(d)}) for d in (self.notes.folder, self.vars)]

    def drop(self):
        shutil.rmtree(self.folder, ignore_errors=True)


def refused(m, call, words=''):
    try:
        call()
    except m.Refused as e:
        return words in str(e)
    return False


def without(d, spans):
    """data() without what is in the spans (from, to)."""
    return {at: b for at, b in d.items() if not any(a <= at < z for a, z in spans)}


def tables(size, sector=512):
    return [(0, MIB), (size - MIB, size)]


# ------------------------------------------------------------------------------------------------------- the checks

class Found(Exception):
    """A check that failed, in a mutation: the first one is enough."""


def everything(program, quiet=False):
    """All the checks on the program at that path: the names of those that failed."""
    m = load(program)
    bad = []

    def ok(good, what):
        if not good:
            bad.append(what)
            if quiet:
                raise Found(what)
        if not quiet:
            say(good, what)

    # what is on a disk, and what is said of it
    def state(name, change=None, **how):
        pc = Pc(m, 'state', **how)
        if change:
            change(pc)
        before = data(pc.path)
        s = pc.state()
        same = data(pc.path) == before
        pc.drop()
        return s[0], s[2], same
    def another(pc):
        with open(pc.path, 'rb') as f:
            h = bytearray(os.pread(f.fileno(), 512, pc.size - 512))
        h[56:72], h[16:20] = bytes(range(16)), bytes(4)
        struct.pack_into('<I', h, 16, binascii.crc32(h[:92]))
        patch(pc.path, pc.size - 512, bytes(h))
    fat = Other(1, ESP, 1, 100, 'EFI', 0, fat16(100 * MIB, {'EFI/Microsoft/BOOT/BOOTMGFW.EFI': b'MZ', 'EFI/ubuntu/GRUB.EFI': b'MZ'}))
    hades = Other(1, ESP, 4, 1024, 'System', 4, fat16(1024 * MIB, {
        'KERNEL': b'MZ', 'SYSTEM': b'hsqs', 'EFI/BOOT/grub.cfg': b'# hades-features: storage-anywhere\n'}))
    root = Other(2, LINUX, 200, 700, 'root')
    cases = (
        ('free space beside another system', 'free', 'free space. How much', {}, None),
        ('sectors of 4096 bytes', 'free', 'How much', {'sector': 4096}, None),
        ('entries of 256 bytes', 'free', 'How much', {'entry': 256}, None),
        ('a disk of the old kind (MBR)', 'no', '(MBR)', {}, lambda pc: patch(pc.path, 450, b'\x83')),
        ('no partition table', 'no', 'no partition table', {}, lambda pc: patch(pc.path, 510, b'\0\0')),
        ('a hybrid MBR', 'no', 'hybrid', {}, lambda pc: patch(pc.path, 466, b'\x07')),
        ('the Windows partition that is reserved', 'no', 'Windows is on this disk',
         {'parts': [Other(1, 'e3c9e316-0b5c-4db8-817d-f92df00215ae', 1, 16)]}, None),
        ('the boot loader of Windows next to another one', 'no', 'Windows is on this disk', {'parts': [fat, root]}, None),
        ('BitLocker', 'no', 'Windows is on this disk', {'parts': [Other(1, LINUX, 1, 100, 'x', 0, b'\xeb\x58\x90-FVE-FS-')]}, None),
        ('a part of a RAID of Linux', 'no', 'part of a RAID',
         {'parts': [Other(1, LINUX, 1, 100, 'x', 0, bytes(4096) + b'\xfc\x4e\x2b\xa9')]}, None),
        ('a part of a RAID of the motherboard, whose table ends before the disk', 'no', 'RAID of the motherboard',
         {'end': 20 * GB - 64 * MIB}, None),
        ('an entry that changed in the copy at the start alone', 'damaged', 'not both whole', {}, lambda pc: patch(pc.path, 1024 + 40, b'\x55')),
        ('an entry that changed in the copy at the end alone', 'damaged', 'not both whole', {}, lambda pc: patch(pc.path, 20 * GB - 33 * 512 + 40, b'\x55')),
        ('no copy at the end', 'damaged', 'not both whole', {}, lambda pc: patch(pc.path, 20 * GB - 512, bytes(512))),
        ('a copy at the end that is whole, and of another disk', 'damaged', 'not both whole', {}, another),
        ('partitions that overlap', 'damaged', 'not both whole', {'parts': [Other(1, LINUX, 1, 100), Other(2, LINUX, 90, 100)]}, None),
        ('a table without two numbers left', 'no', 'no room for two', {'parts': [Other(127, LINUX, 1, 100)]}, None),
        ('no free space', 'full', 'never shrinks', {'parts': [Other(1, LINUX, 1, 15000)]}, None),
        ('LibreELEC Hades from another installer', 'no', 'already', {'parts': [hades, Other(2, LINUX, 1028, 500)]}, None),
        ('a disk with nothing on it', 'empty', 'nothing on this disk to go beside', {'parts': []}, None),
    )
    for what, want, words, how, change in cases:
        try:
            got, text, same = state(what, change, **how)
        except Exception as e:  # noqa: BLE001 (a disk that the program cannot take is a failure of its own)
            got, text, same = type(e).__name__, str(e), True
        ok(got == want and words in text and same, f'{what}: {want}' + ('' if got == want else f', not {got} ({text[:80]})'))
        if want in ('no', 'full', 'damaged'):
            ok('runs from a USB drive on this PC' in text, f'{what}: it says how to have LibreELEC Hades all the same')
    for what, change, words in (('read only', {'readonly': True}, 'only be read'), ('in use', {'mounts': [('/x', '/dev/sdz1')]}, 'in use'),
                                ('with something built on it', {'holders': ['md0']}, 'something larger'),
                                ('a member of a RAID', {'members': [('/dev/sdz', 'isw_raid_member')]}, 'something larger')):
        pc = Pc(m, 'state')
        vars(pc.disk).update(change)
        s = pc.state()
        ok(s[0] == 'no' and words in s[2], f'a disk that is {what} is left as it is')
        pc.drop()

    # what is offered and told
    # which disks are shown: all but the medium and what is no disk; one that is in use, with the reason
    def disk(name, mounts=(), system=(), size=20 * GB):
        d = m.H.Disk(name)
        d.size, d.mounts, d.system = size, list(mounts), list(system)
        return d
    there = [disk('sda', [('/flash', '/dev/sda1')], ['/flash (vfat)']), disk('sdb', [('/tmp/x', '/dev/sdb2')], ['/tmp/x (ext4)']),
             disk('sdc', system=['swap /dev/sdc3']), disk('sdd', [('/storage', '/dev/sdd2')], ['/storage (ext4)']), disk('sde'),
             disk('sdf', size=0), disk('mmcblk0boot0')]
    m.H.list_disks, real = (lambda: there), m.H.list_disks
    ok([d.name for d in m.disks()] == ['sdb', 'sdc', 'sde'], 'the medium and what is no disk are not shown, and a disk that is in use is')
    ok(all(refused(m, lambda d=d: m.usable(m.disk_of(d)), 'is in use now') for d in ('/dev/sdb', '/dev/sdc')) and
       refused(m, lambda: m.disk_of('/dev/sda'), 'this installer runs from'), 'and it says that it is in use')
    # what is said of a disk before it is erased whole (the lines that the installers for Windows and for Linux show)
    films, bare = there[1], there[4]
    films.model, films.serial, films.transport = 'Portable\x1b[2J SSD', 'S 1|2\n3', 'usb'
    for i in range(8):
        p = m.H.Part(f'sdb{i + 1}', i + 1, (1 + i) * MIB, 2 * GB, '')
        p.label, p.fstype = 'Films' if i == 0 else '', 'ext4'
        films.partitions.append(p)
    said = io.StringIO()
    with contextlib.redirect_stdout(said):
        rc = [m.main(['card', '/dev/sdb']), m.main(['serials'])]
    lines = said.getvalue().split('\n')
    ok(rc == [0, 0] and lines[:6] == ['Portable [2J SSD (/dev/sdb)', 'USB', '20.0 GB', 'Serial number: S 1|2 3', '', 'Everything on it is erased:'],
       f'the card of a disk: model, connection, size and serial number, and that it is erased ({lines[:6]})')
    ok(lines[6:11] == ['Partition 1: 2.0 GB, Films', *(f'Partition {i}: 2.0 GB, ext4' for i in (2, 3, 4)), 'and 4 partitions more'],
       'and its partitions, the first ones where there are many')
    ok(lines[11:] == ['/dev/sdb|S_1_2_3|Portable_[2J SSD|20000000000', '/dev/sdc|||20000000000', '/dev/sde|||20000000000', ''],
       f'the serial numbers for a menu, in one word each, and none where the disk says none; with what tells the disk ({lines[11:]})')
    ok(m.card(bare).split('\n')[3:] == ['Serial number: not reported by this drive', '', 'Everything on it is erased.'],
       'a disk that says no serial number, and one without partitions')
    m.H.list_disks = real

    def busy(path, flags, *more):
        raise OSError(errno.EBUSY, os.strerror(errno.EBUSY), path)
    m.os.open, real = busy, os.open
    try:
        with m.opened('/dev/sdb', '7', True):
            said = 'opened'
    except (m.Refused, OSError) as e:
        said = str(e)
    m.os.open = real
    ok(said == m.IN_USE, f'a disk that the kernel says is busy: the same words ({said})')
    ok([(mb, first) for mb, _, first in m.sizes(180 * GB)] == [(16000, False), (32000, True), (64000, False), (128000, False), (180000, False)] and
       [(mb, first) for mb, _, first in m.sizes(20 * GB)] == [(16000, False), (20000, True)], '32 GB is offered first where it fits, else all of it')
    pc = Pc(m, 'texts').firmware()
    text = m.confirm_text(pc.look(), 12000)
    ok('Test disk, 20 GB, serial SERIAL9' in text and 'Stays as it is: Ubuntu (3 partitions). It keeps starting by default.' in text and
       'Added: 2 partitions for LibreELEC Hades, 12 GB, in free space' in text, 'before writing it says the disk, what stays and what is added')
    ok(all(len(line) <= 69 for t in (text, m.MAKE_ROOM.format(need='9.7 GB'), m.DONE.format(key='x ' * 90), m.DAMAGED, m.REMOVE)
           for line in m.paragraphs(t).split('\n')), 'the texts fit the window of the installer')
    pc.drop()
    deck = Pc(m, 'texts', parts=[Other(i + 1, LINUX, 1 + 100 * i, 100, n) for i, n in enumerate(('efi-A', 'rootfs-A', 'var-A', 'home'))])
    ok('SteamOS (4 partitions)' in m.confirm_text(deck.look(), 12000) and 'USB drive' in m.confirm_text(deck.look(), 12000),
       'on a disk of SteamOS it says that a USB drive is the better way')
    deck.drop()

    screens(m, ok, refused)

    # the whole way there and back, with the writes of each step
    for what, how in (('512', {}), ('4096', {'sector': 4096}), ('entries of 256 bytes', {'entry': 256, 'count': 140})):
        pc = Pc(m, 'way', **how).firmware()
        first, nvram = data(pc.path), pc.nvram()
        gap = pc.look().table.gap()
        room = (gap[0] * pc.sector, (gap[0] + gap[1]) * pc.sector)
        with open(pc.path, 'rb') as f:
            head = f.read(2 * pc.sector)
        out = pc.begin()
        a, b = pc.pair()
        ok([a.number, b.number] == [8, 9] and a.first * pc.sector % MIB == 0 and room[0] <= a.first * pc.sector and
           (b.last + 1) * pc.sector <= room[1] and (a.last - a.first + 1) * pc.sector == 1024 * MIB, f'{what}: the two partitions are in the '
           'free space, on whole MiB, with numbers after the highest')
        ok('SYSTEM=' + pc.path in out and f'SYSTEM_AT={a.first * pc.sector // 512} {2048 * 1024}\n' in out, f'{what}: it says which they are')
        s = pc.state()
        ok(s[0] == 'unfinished' and [(e.number, e.raw) for e in s[1].others] ==
           [(e.number, e.raw) for e in s[1].table.parts if e.number < 8] and len(s[1].others) == 3, f'{what}: it is known as not finished')
        ok(without(data(pc.path), [room] + tables(pc.size)) == without(first, [room] + tables(pc.size)) and open(pc.path, 'rb').read(pc.sector)
           == head[:pc.sector], f'{what}: nothing of the other system changed, nor the first sector')
        ok(refused(m, pc.finish, 'does not read back') and pc.state()[0] == 'unfinished', f'{what}: without its content it does not get its names')
        pc.fill(menu_uuid=str(uuid.uuid4()))
        ok(refused(m, pc.finish, 'does not read back'), f'{what}: nor with the menu of another drive')
        pc.fill()
        text = pc.finish()
        now = pc.nvram()
        order = struct.unpack('<4H', now[f'BootOrder-{G}'][4:])
        entry = m.H.boot_entry(2, now.get(f'Boot0002-{G}', bytes(4))[4:])
        ok('Done. To start LibreELEC Hades' in text and 'key F8' in text and pc.state()[0] == 'installed', f'{what}: it is installed')
        ok(order == (3, 0, 0x80, 2) and entry and entry.active and entry.description == 'LibreELEC Hades' and
           entry.partitions == [(8, a.guid)] and entry.file == '\\EFI\\BOOT\\BOOTX64.EFI', f'{what}: its entry is the last of the boot order')
        ok({k: v for k, v in now.items() if not k.startswith(('BootOrder', 'Boot0002'))} ==
           {k: v for k, v in nvram.items() if not k.startswith('BootOrder')}, f'{what}: the other entries are as they were')
        ok(m.has_entry(pc.state()[1]) and 'Done.' in m.entry(pc.disk, '7') and pc.nvram() == now, f'{what}: an entry that is there is not made again')
        ok(refused(m, lambda: m.begin(pc.disk, '7', 'x', 12000, pc.notes)), f'{what}: it is not put there twice')
        ok(not pc.remove() and pc.nvram() == nvram, f'{what}: removed, the boot menu of the PC is as it was')
        ok(without(data(pc.path), [room]) == without(first, [room]) and pc.state()[0] == 'free', f'{what}: and so is the disk, with its partition table')
        pc.drop()

    # the disk that was confirmed
    pc = Pc(m, 'confirmed')
    plan = m.plan_id(pc.look(), 12000)
    ok(refused(m, lambda: m.begin(pc.disk, '7', plan, 13000, pc.notes), 'not as they were'), 'another size than the one confirmed is refused')
    make(pc.path, pc.size, usual()[:2])
    before = data(pc.path)
    ok(refused(m, lambda: m.begin(pc.disk, '7', plan, 12000, pc.notes), 'not as they were') and data(pc.path) == before,
       'a disk whose partitions changed after the confirmation is refused, and not written')
    pc.drop()

    # the medium cannot keep the notes
    pc = Pc(m, 'full')
    before = data(pc.path)
    with open(pc.notes.folder, 'w'):
        pass
    with pc.seen() as groups:
        ok(refused(m, pc.begin, 'could not be saved') and groups == [[]] and data(pc.path) == before,
           'where the table cannot be saved on the medium, nothing is written to the disk')
    pc.drop()

    # the firmware does not take it
    for what, name, how in (('no room for the entry', 'Boot0002', 'full'), ('no room for the order', 'BootOrder', 'full'),
                            ('the order is not kept', 'BootOrder', 'other'), ('the entry is not kept', 'Boot0002', 'other')):
        pc = Pc(m, 'nvram').firmware()
        nvram = pc.nvram()
        pc.begin()
        pc.fill()
        Vars, writes = m.H.EfiVars, []

        class Bad(Vars):
            def set(self, n, guid, attributes, b):
                if n == name and not writes:
                    writes.append(n)
                    if how == 'full':
                        raise OSError(28, 'No space left on device')
                    b = b[:2]
                super().set(n, guid, attributes, b)
        m.H.EfiVars = Bad
        text = pc.finish()
        m.H.EfiVars = Vars
        ok(writes and 'did not take an entry' in text and 'Many PCs show the disk' in text and pc.nvram() == nvram and pc.state()[0] == 'installed',
           f'{what}: the boot menu is as it was, LibreELEC Hades stays and it is said')
        ok('Done.' in m.entry(pc.disk, '7') and len(pc.nvram()) == len(nvram) + 1, f'{what}: the entry can be made later')
        pc.drop()
    pc = Pc(m, 'nvram')
    pc.begin()
    pc.fill()
    ok('no boot order' in pc.finish() and pc.nvram() == {}, 'a PC without a boot order does not get one with LibreELEC Hades first')
    ok(pc.remove() == '' and pc.state()[0] == 'free', 'and it is removed there too')
    pc.drop()

    # with Secure Boot: the key of this PC, its secret, and what goes when it is removed
    key = m.H.SbKey.from_pem(subprocess.run(['openssl', 'genpkey', '-algorithm', 'RSA', '-pkeyopt', 'rsa_keygen_bits:2048'],
                                            capture_output=True, check=True).stdout.decode())
    cert = m.H.sb_cert_make(key, m.time.gmtime(1790000000))
    pc = Pc(m, 'secure').firmware()
    pc.begin()
    slot = pc.fill(key.pem().encode(), files={'HADES-SB.CER': cert})
    H = m.H
    other = H.drives_with(b'', 0, 'aaaaaaaa-0000-4000-8000-000000000001', bytes(32), 64)[1]
    pc.var(H.DRIVES_NAME, other, H.HADES_GUID)
    pc.finish()
    listed = pc.nvram()[f'{H.DRIVES_NAME}-{H.HADES_GUID}'][4:]
    b = pc.pair()[1]
    ok(H.drives_count(listed) == 2 and H.drives_find(listed, 2, b.guid) == 1, 'with Secure Boot, the PC lists the storage as one that it starts')
    flash = os.path.join(pc.folder, 'flash')
    os.makedirs(flash + '/EFI/BOOT')
    u = re.search(rb'disk=UUID=(\S+)', data_of(pc, 0))[1].decode()
    open(flash + '/EFI/BOOT/grub.cfg', 'w').write(f'linux /KERNEL disk=UUID={u}\n')
    open(flash + '/HADES-SB.CER', 'wb').write(cert)
    storage = os.path.join(pc.folder, 'storage')
    m.neighbours = lambda flash: ['/dev/null', storage]
    dest = os.path.join(pc.folder, 'key')
    m.secure(flash, dest)
    ok(open(dest, 'rb').read() == slot and os.stat(dest).st_mode & 0o777 == 0o600, 'the key of this PC goes from the medium to the new storage, for root only')
    # (a key that only the TPM of this PC opens, in the storage of the medium: as hades-tpm.c leaves it, what is encrypted at random)
    whole = open(storage, 'rb').read()
    ids = hashlib.sha256(key.spki()).digest()
    for what, one, good in (('is the one of the certificate: it goes to the new storage as it is', ids, True), ('is not: nothing is installed', bytes(32), False)):
        record = H.SLOT_KEPT + bytes((2, 188, 0, 1, 0, 34, 0, 11)) + b'\x91' * 32 + one
        kept = (b'hades-secureboot-slot 1\n' + record + b'\xa7' * (700 - len(record))).ljust(4096, b'\n')
        assert whole.count(slot) == 1
        open(storage, 'wb').write(whole.replace(slot, kept))
        os.unlink(dest)
        done = not refused(m, lambda: m.secure(flash, dest))
        ok(done == good and (not good or open(dest, 'rb').read() == kept), 'a key that the TPM of this PC keeps, which ' + what)
        if not good:
            open(dest, 'wb').close()
    open(storage, 'wb').write(whole)
    open(flash + '/HADES-SB.CER', 'wb').write(H.sb_cert_make(H.SbKey.from_pem(subprocess.run(
        ['openssl', 'genpkey', '-algorithm', 'RSA', '-pkeyopt', 'rsa_keygen_bits:2048'], capture_output=True).stdout.decode()), m.time.gmtime(1790000000)))
    ok(refused(m, lambda: m.secure(flash), 'nothing was written'), 'a medium whose key is not the one of its certificate installs nothing')
    open(flash + '/HADES-SB.CER', 'wb').write(cert)
    open(flash + '/EFI/BOOT/grub.cfg', 'w').write(f'linux /KERNEL disk=UUID={uuid.uuid4()}\n')
    ok(refused(m, lambda: m.secure(flash)), 'nor one whose storage is not the one that its menu names')
    pc.remove()
    ok(pc.nvram()[f'{H.DRIVES_NAME}-{H.HADES_GUID}'][4:] == other, 'removed, the PC lists the other drives alone')
    ok(not any(b'PRIVATE KEY' in piece or key.pem().encode()[100:160] in piece for piece in data(pc.path).values()), 'and the key is not on the disk any more')
    pc.drop()

    # one whose storage a person encrypted (3.0): LibreELEC Hades as any other; what opens it goes with it
    pc = Pc(m, 'locked').firmware()
    pc.begin()
    copy = random.Random(3).randbytes(70000)
    # (after the first MiB of its partition, which goes anyway)
    pc.fill(key.pem().encode(), files={'HADES-SB.CER': cert, 'FILL': b'f' * (2 * MIB), 'hades-crypt.header': copy})
    b, u = pc.pair()[1], re.search(rb'disk=UUID=(\S+)', data_of(pc, 0))[1].decode()
    plain, locked = open(os.path.join(pc.folder, 'storage'), 'rb').read(), bytes(H._locked(u))
    patch(pc.path, b.first * pc.sector, locked)
    pc.finish()
    ok(pc.state()[0] == 'installed', 'one whose storage is encrypted is a LibreELEC Hades')
    before = list(pc.disk.partitions)
    for e, kind in zip(pc.pair(), ('vfat', 'crypto_LUKS')):
        p = m.H.Part(f'sdz{e.number}', e.number, e.first * pc.sector, (e.last - e.first + 1) * pc.sector, '')
        p.label, p.fstype = '', kind
        pc.disk.partitions.append(p)
    told = m.contents(pc.disk)
    patch(pc.path, b.first * pc.sector + 168, str(uuid.uuid4()).encode())
    other = m.contents(pc.disk)
    patch(pc.path, b.first * pc.sector, locked)
    pc.disk.partitions[:] = before
    ok(told[0] == other[0] == ['LibreELEC Hades'] and other[1] == told[1] + 1,
       f'and the list says so, and knows what its storage is; an encrypted volume of somebody else beside it, it does not ({told}, {other})')
    flash = os.path.join(pc.folder, 'flash')
    os.makedirs(flash + '/EFI/BOOT')
    open(flash + '/EFI/BOOT/grub.cfg', 'w').write(f'linux /KERNEL disk=UUID={u}\n')
    open(flash + '/HADES-SB.CER', 'wb').write(cert)
    closed, open_ = os.path.join(pc.folder, 'closed'), os.path.join(pc.folder, 'open')
    open(closed, 'wb').write(locked + bytes(MIB))
    open(open_, 'wb').write(plain)
    m.neighbours = lambda flash: [closed]
    ok(refused(m, lambda: m.secure(flash), 'its storage is encrypted'), 'a medium whose storage is encrypted, and closed, says that its key is in it')
    try:
        m.secure(flash)
    except m.Refused as e:
        ok(e.say == (34846,), 'on a screen of the installer too')
    m.neighbours = lambda flash: [closed, open_]
    ok(not refused(m, lambda: m.secure(flash)), 'and it is read where it is open in this start')
    ok(pc.remove() == '' and pc.state()[0] == 'free', 'and it is removed')
    left = list(data(pc.path).values())
    ok(not any(piece[k:k + 64] in x for piece in (locked[4096:], copy) for k in range(0, len(piece) - 64, 4096) if any(piece[k:k + 64]) for x in left),
       'with its header, and the copy of it on the other partition')
    pc.drop()

    # what is not surely LibreELEC Hades is not removed
    pc = Pc(m, 'remove').firmware()
    pc.begin()
    pc.fill()
    pc.finish()
    a, b = pc.pair()
    for what, at, piece in (('the system partition was formatted', a.first * 512, bytes(512)),
                            ('the storage was formatted', b.first * 512 + 1024 + 0x68, uuid.uuid4().bytes)):
        with open(pc.path, 'rb') as f:
            f.seek(at)
            old = f.read(len(piece))
        patch(pc.path, at, piece)
        before, nvram = data(pc.path), pc.nvram()
        ok(refused(m, pc.remove, 'not surely') and data(pc.path) == before and pc.nvram() == nvram and pc.state()[0] == 'no',
           f'{what}: nothing is removed')
        patch(pc.path, at, old)
    ok(pc.state()[0] == 'installed', 'as it was, it is known again')
    pc.drop()
    stranger = [Other(1, ESP, 1, 1024, 'LibreELEC Hades'), Other(2, LINUX, 1025, 5000, 'LibreELEC Hades storage')]
    pc = Pc(m, 'remove', parts=stranger)
    ok(pc.state()[0] == 'free' and pc.pair() is None and refused(m, pc.remove), 'partitions that only have the names are of somebody else')
    pc.drop()

    # a power cut at each write, of each step
    pc = Pc(m, 'cut', size=12 * GB, parts=[Other(p.number, p.kind, p.first, p.size, p.name, p.attributes, p.data) for p in usual()]).firmware()
    origin, nvram = data(pc.path), pc.nvram()
    gap = pc.look().table.gap()
    room = (gap[0] * 512, (gap[0] + gap[1]) * 512)
    others = [(e.number, e.raw) for e in pc.look().others]
    count, wrong = 0, []

    def cuts(step):
        """The disk at each cut of a step, given to end(): each write done, none of it, or some of its sectors."""
        nonlocal count
        start = data(pc.path)
        with pc.seen() as groups:
            step()
        places = [at for group in groups for at, _ in group if at < MIB or at > pc.size - MIB]
        if places[:3] != [pc.size - 33 * 512, pc.size - 512, 512]:
            wrong.append(f'the copy at the end of the disk is not written before the one at the start ({places[:3]})')
        after, last, done = data(pc.path), pc.kept(), []

        def put_back(folders):
            for d, files in folders:
                for n in os.listdir(d):
                    os.remove(os.path.join(d, n))
                for n, b in files.items():
                    with open(os.path.join(d, n), 'wb') as f:
                        f.write(b)
        for group, then in zip(groups, pc.then):
            sectors = [(at + i, b[i:i + 512]) for at, b in group for i in range(0, len(b), 512)]
            if len(sectors) > 4000:     # (a stretch of zeros in the free space)
                sectors = sectors[:3] + sectors[-3:]
            some = [[], sectors[:len(sectors) // 2], sectors[len(sectors) // 2:], sectors[::2], sectors[1:], sectors[:1]]
            for kept in some if sectors else []:
                restore(pc.path, start)
                for at, b in done + kept:
                    patch(pc.path, at, b)
                put_back(then)
                count += 1
                why = end()
                if why:
                    wrong.append(why)
            done += group
        restore(pc.path, after)
        put_back(last)

    def whole(at_end):
        """Whether one copy of the table is whole and has the partitions of the other system."""
        with open(pc.path, 'rb') as f:
            t = m.Table.__new__(m.Table)
            t.size, t.sector = pc.size, 512

            def read(at, n):
                return os.pread(f.fileno(), n, at)
            h = t._header(read, pc.size // 512 - 1 if at_end else 1)
            if not h:
                return False
            t.count, t.entry = struct.unpack_from('<II', h, 80)
            b = read(struct.unpack_from('<Q', h, 72)[0] * 512, t.count * t.entry)
            return binascii.crc32(b) == struct.unpack_from('<I', h, 88)[0] and [(e.number, e.raw) for e in t._parts(b)][:3] == \
                sorted(others)

    def end():
        """What is wrong with the disk of a cut: it has a whole table, and ends as it was before LibreELEC Hades."""
        if not whole(False) and not whole(True):
            return 'no whole table'
        state = pc.state()[0]
        if state == 'cut':
            m.repair(pc.disk, '7', pc.notes)
            state = pc.state()[0]
        if state in ('unfinished', 'installed'):
            pc.remove()
            state = pc.state()[0]
        if state != 'free':
            return f'it ends as {state}'
        if without(data(pc.path), [room]) != without(origin, [room]):
            return 'the disk is not as it was'
        if pc.nvram() != nvram:
            return 'the boot menu of the PC is not as it was'
        return None
    cuts(pc.begin)
    pc.fill()
    cuts(pc.finish)
    cuts(pc.remove)
    ok(count > 60 and not wrong, f'the power goes at each write, {count} ways: a table is always whole, and the disk ends as it was' +
       (f' ({len(wrong)}: {wrong[0]})' if wrong else ''))
    pc.drop()

    # the copy
    folder = os.path.join(WORK, 'copy')
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder + '/to/EFI/BOOT')
    body = random.Random(1).randbytes(9 * MIB)
    for n in ('KERNEL', 'SYSTEM'):
        open(f'{folder}/{n}', 'wb').write(body)
    open(folder + '/SYSTEM.md5', 'w').write(m.hashlib.md5(body).hexdigest() + '  target/SYSTEM\n')
    with contextlib.redirect_stdout(io.StringIO()) as out:
        for n in ('KERNEL', 'SYSTEM'):
            m.copy(f'{folder}/{n}', f'{folder}/to/{n}', folder + '/sums')
    open(folder + '/to/EFI/BOOT/grub.cfg', 'w').write('x')
    m.add_sums(folder + '/to', folder + '/sums')
    ok(out.getvalue().split()[-1] == '100' and not refused(m, lambda: m.verify(folder + '/to', folder + '/sums')), 'what is copied reads back')
    for what, change, back in (
            ('a byte that changed', lambda: patch(folder + '/to/SYSTEM', 5 * MIB, b'\0\0\0'), lambda: patch(folder + '/to/SYSTEM', 5 * MIB, body[5 * MIB:5 * MIB + 3])),
            ('a file that is missing', lambda: os.rename(folder + '/to/EFI/BOOT/grub.cfg', folder + '/g'), lambda: os.rename(folder + '/g', folder + '/to/EFI/BOOT/grub.cfg')),
            ('a file that nobody wrote', lambda: open(folder + '/to/more', 'w').close(), lambda: os.remove(folder + '/to/more'))):
        change()
        ok(refused(m, lambda: m.verify(folder + '/to', folder + '/sums')), f'{what} is seen')
        back()
    patch(folder + '/SYSTEM', 77, b'\0\0\0\0')
    with contextlib.redirect_stdout(io.StringIO()):
        ok(refused(m, lambda: m.copy(folder + '/SYSTEM', folder + '/to/SYSTEM2', folder + '/sums'), 'damaged'), 'a medium with a damaged system is said')
    shutil.rmtree(folder)
    return bad


def ntfs(size, names, blocks=False):
    """An NTFS of which only the first folder is there: its names in the record of the folder, or in blocks of the index."""
    def entry(name, flags=0):
        key = bytes(0x40) + bytes([len(name), 3]) + name.encode('utf-16-le') if not flags else b''
        n = (16 + len(key) + 7) // 8 * 8
        return (struct.pack('<QHHHH', 5, n, len(key), flags, 0) + key).ljust(n, b'\0')

    def fixed(d, at, count):
        d = bytearray(d)
        for i in range(1, count):
            d[at + 2 * i:at + 2 * i + 2] = d[i * 512 - 2:i * 512]
            d[i * 512 - 2:i * 512] = b'\x07\x00'
        d[at:at + 2] = b'\x07\x00'
        return bytes(d)
    boot = bytearray(b'\xeb\x52\x90NTFS    ' + bytes(501))
    struct.pack_into('<HB', boot, 11, 512, 8)
    struct.pack_into('<QQQ', boot, 40, size // 512 - 1, 4, 2)
    struct.pack_into('<bxxxb', boot, 64, -10, 1)
    boot[510:] = b'\x55\xaa'
    inside = b''.join(map(entry, names if not blocks else ())) + entry('', 2)
    value = struct.pack('<IIIB3x', 0x30, 1, 4096, 1) + struct.pack('<IIIB3x', 16, 16 + len(inside), 16 + len(inside), blocks) + inside
    attributes = struct.pack('<IIBBHHHIHH', 0x90, (0x20 + len(value) + 7) // 8 * 8, 0, 4, 0x18, 0, 0, len(value), 0x20, 0) + '$I30'.encode('utf-16-le') + value
    attributes = attributes.ljust((len(attributes) + 7) // 8 * 8, b'\0')
    index = b''
    if blocks:
        # (two runs, the second one before the first: 2 blocks at 40, 1 at 30)
        runs = bytes([0x11, 2, 40, 0x11, 1, 0xf6, 0])
        attributes += struct.pack('<IIBBHHHQQHHIQQQ', 0xA0, 0x50, 1, 4, 0x40, 0, 0, 0, 2, 0x48, 0, 0, 3 * 4096, 3 * 4096, 3 * 4096) + \
            '$I30'.encode('utf-16-le') + runs.ljust(8, b'\0')
        for i, part in enumerate((names[0::3], names[1::3], names[2::3])):
            e = b''.join(map(entry, part)) + entry('', 2)
            block = struct.pack('<4sHHQQ', b'INDX', 40, 9, 0, i) + struct.pack('<IIIB3x', 40, 40 + len(e), 4072, 0) + bytes(18 + 6) + e
            index += fixed(block.ljust(4096, b'\0'), 40, 9)
    record = struct.pack('<4sHHQHHHHIIQHHI', b'FILE', 48, 3, 0, 5, 1, 56, 3, 56 + len(attributes) + 8, 1024, 0, 9, 0, 5) + bytes(8) + attributes + b'\xff' * 4
    out = bytearray(48 * 4096)
    out[0:512] = boot
    out[4 * 4096 + 5 * 1024:4 * 4096 + 6 * 1024] = fixed(record.ljust(1024, b'\0'), 48, 3)
    out[40 * 4096:42 * 4096], out[30 * 4096:31 * 4096] = index[:8192].ljust(8192, b'\0'), index[8192:].ljust(4096, b'\0')
    return bytes(out)


def screens(m, ok, refused):
    """what the screens of the installer show of a disk (facts), and what they say of what is not done (say)"""
    ext4, luks, bitlocker = bytes(0x438) + b'\x53\xef' + bytes(200), b'LUKS\xba\xbe\0\2' + bytes(500), b'\xeb\x58\x90-FVE-FS-' + bytes(500)
    WINDOWS, MSR, RECOVERY = ('ebd0a0a2-b9e5-4433-87c0-68b6b72699c7', 'e3c9e316-0b5c-4db8-817d-f92df00215ae', 'de94bba4-06d1-4d40-a16a-bfd50179d6ac')
    folders = ['$MFT', 'pagefile.sys', 'Users', 'Program Files', 'Windows', 'ProgramData', 'hiberfil.sys', 'PerfLogs']
    windows = [Other(1, ESP, 1, 100, 'EFI system partition', 0, fat16(100 * MIB, {'EFI/Microsoft/Boot/bootmgfw.efi': b'MZ', 'EFI/Boot/bootx64.efi': b'MZ'})),
               Other(2, MSR, 101, 16, 'Microsoft reserved'), Other(3, WINDOWS, 117, 9000, 'Basic data partition', 0, ntfs(9000 * MIB, folders))]

    def disk(parts, fstype=(), **how):
        pc = Pc(m, 'screens', parts=parts, **how)
        for o in parts:
            p = m.H.Part(f'sdz{o.number}', o.number, o.first * MIB, o.size * MIB, '')
            p.label, p.fstype = '', dict(fstype).get(o.number, '')
            pc.disk.partitions.append(p)
        return pc

    def seen(parts, **how):
        pc = disk(parts, **how)
        got = m.contents(pc.disk)
        pc.drop()
        return got

    ok(seen(windows) == (['Windows'], 0), 'a disk with Windows: it is named once, and all of it is known')
    ok(seen(windows[1:]) == (['Windows'], 0) and seen([Other(1, WINDOWS, 1, 9000, '', 0, ntfs(9000 * MIB, folders, True))]) == (['Windows'], 0),
       'Windows without its boot partition, by the folders of its file system, in the record of the folder or in blocks')
    ok(seen([Other(1, WINDOWS, 1, 9000, '', 0, ntfs(9000 * MIB, ['Films', 'Music', 'Windows']))]) == ([], 0), 'an NTFS of films is not Windows')
    ok(seen([Other(1, WINDOWS, 1, 500, '', 0, ntfs(500 * MIB, ['Boot', 'bootmgr']))]) == (['Windows'], 0) and
       seen([Other(1, RECOVERY, 1, 500, '', 0, ntfs(500 * MIB, ['Recovery']))]) == (['Windows'], 0), 'the partitions that Windows starts from, and that it repairs itself with')
    ok(seen(windows[:2] + [Other(3, WINDOWS, 117, 9000, '', 0, bitlocker)]) == (['Windows'], 1), 'Windows with BitLocker: Windows, and it is not known what some of it holds')
    for what, body in (('BitLocker', bitlocker), ('LUKS', luks), ('something that nobody here reads', None)):
        ok(seen([Other(1, WINDOWS, 1, 9000, '', 0, body)]) == ([], 2), f'only {what}: it is not known what the disk holds, never that it is empty')
    ok(seen([Other(1, LINUX, 1, 9000, '', 0, ext4), Other(2, LINUX, 9001, 90, '', 0, luks)], fstype={2: 'crypto_LUKS'}) == ([], 1), 'a file system and an encrypted one: some of it')
    ok(seen(usual()) == (['Ubuntu'], 1) and seen(usual()[:2]) == (['Ubuntu'], 0), 'Ubuntu, by its boot loader')
    odd = [Other(1, ESP, 1, 100, '', 0, fat16(100 * MIB, {'EFI/mynewos/x.efi': b'MZ', 'EFI/Boot/bootx64.efi': b'MZ', 'EFI/HP/x': b'MZ'}))]
    ok(seen(odd)[1] == 0 and [n.lower() for n in seen(odd)[0]] == ['mynewos'], f'a system that has no name here: the name of its folder, and no folder of the maker of the PC ({seen(odd)})')
    ok(seen([Other(1, ESP, 1, 100, '', 0, fat16(100 * MIB, {'KERNEL': b'x', 'SYSTEM': b'x'}))]) == (['LibreELEC'], 0), 'LibreELEC')
    ok(seen([]) == ([], 0), 'a table without partitions: nothing')
    # disks without a table
    pc = disk([])
    for what, body, want in (('zeros', b'', 0), ('a file system over all of it', ext4, 2), ('something that nobody knows', random.Random(3).randbytes(5000), 2), ('BitLocker over all of it', bitlocker, 2),
                             ('one byte that is not zero', bytes(900000) + b'\1', 2)):
        with open(pc.path, 'r+b') as f:
            f.truncate(0)
            f.truncate(pc.size)
            f.write(body)
        ok(m.contents(pc.disk) == ([], want), f'no partitions, but {what}: {"nothing" if not want else "it is not known"}')
    # (only where it is certain is there nothing on it: the list of the installer opens on such a disk)
    def fat32():
        b = bytearray(b'\xeb\x58\x90mkfs.fat' + bytes(501))
        struct.pack_into('<HBHB', b, 11, 512, 8, 32, 2)
        b[510:] = b'\x55\xaa'
        return bytes(b)
    sectors = pc.size // 512
    gpt = os.path.join(pc.folder, 'gpt')
    make(gpt, pc.size, usual())
    with open(gpt, 'rb') as f:
        tail = os.pread(f.fileno(), 33 * 512, (sectors - 33) * 512)
        front = os.pread(f.fileno(), 34 * 512, 0)
    os.remove(gpt)
    empty_mbr = bytes(510) + b'\x55\xaa'
    for what, body, want in (('a FAT over all of it, whose first sector ends as a table does', {0: fat32()}, 2),
                             ('an exFAT over all of it', {0: b'\xeb\x76\x90EXFAT   ' + bytes(499) + b'\x55\xaa'}, 2),
                             ('a table of the old kind without partitions', {0: empty_mbr}, 0),
                             ('the start was cleared, and a file system is where the first partition began', {MIB: ntfs(500 * MIB, ['Films'])}, 1),
                             ('the start was cleared, and the copy of the table is at the end', {(sectors - 33) * 512: tail}, 1),
                             ('a new table of the old kind, and the copy of the one of before is at the end', {0: empty_mbr, (sectors - 33) * 512: tail}, 1),
                             ('the mark of a RAID at the end', {pc.size - 4096: b'Intel Raid ISM Cfg Sig. 1.3.00'}, 1),
                             ('a table that does not have the sum that it says', {0: front[:1024] + bytes(32 * 512)}, 2)):
        with open(pc.path, 'r+b') as f:
            f.truncate(0)
            f.truncate(pc.size)
            for at, b in body.items():
                f.seek(at)
                f.write(b)
        got = m.contents(pc.disk)
        ok(got == ([], want), f'no partitions, but {what}: {"nothing" if not want else "it is not known"} ({got})')
    with open(pc.path, 'r+b') as f:
        f.truncate(0)
        f.truncate(pc.size)
    pc.disk.members.append((pc.disk.path, 'isw_raid_member'))
    ok(m.contents(pc.disk) == ([], 2), 'zeros, on a disk that is a member of a RAID: it is not known')
    pc.disk.members.clear()
    pc.disk.path = os.path.join(WORK, 'not-there')
    ok(m.contents(pc.disk) == ([], 2), 'a disk that cannot be read: it is not known')
    pc.drop()

    # all of it, for every disk
    out = os.path.join(WORK, 'facts.json')
    b, c, d, e, f = disk(usual()), *(m.H.Disk(n) for n in ('sdc', 'sdd', 'sde', 'sdf'))
    for x, (name, how) in zip((c, d, e, f), (('c', {'mounts': [('/flash', '/dev/sdc1')]}), ('d', {'holders': ['md0']}), ('e', {'readonly': True}), ('f', {'sector': 4096}))):
        x.path, x.size, x.model, x.serial = f'/dev/not-there-{name}', 8 * GB, 'x', ''
        for k, v in how.items():
            setattr(x, k, v)
    b.disk.transport, b.disk.path, real = 'usb', b.path, m.H.list_disks
    m.H.list_disks = lambda: [b.disk, c, d, e, f]
    m.facts(out, b.notes)
    got = json.load(open(out, encoding='utf-8'))
    ok([x['refused'] for x in got] == [None, [35028], [35029], [35030], [35031, 4096]], f'why a disk is not offered ({[x["refused"] for x in got]})')
    with open(out + '.kinds', encoding='utf-8') as text:
        lines = text.read().split('\n')
    ok(lines == [f'{b.path}|system|Ubuntu', '/dev/not-there-c|medium|it is not known what it holds', *(f'/dev/not-there-{n}|data|it is not known what it holds' for n in 'def'), ''],
       f'the kind of each disk, for the order of a list, and one that cannot be read is not said to be empty ({lines})')
    x = got[0]
    ok((x['model'], x['serial'], x['size'], x['link'], x['systems'], x['state']) == ('Test disk', 'SERIAL9', 20 * GB, 'usb', ['Ubuntu'], 'free') and
       x['parts'] == [[1, 100 * MIB, ''], [2, 700 * MIB, ''], [7, 90 * MIB, '']], f'what the disk is and has ({x})')
    kinds = [k for k, _ in x['map']]
    ok(kinds == ['kept', 'kept', 'free', 'kept', 'gap'] and 0 <= x['map'][4][1] - x['free'] < 2 * MIB and sum(n for _, n in x['map']) <= 20 * GB and x['beside'] == ['Ubuntu'], f'the disk as a bar ({x["map"]}, {x["free"]})')
    m.facts(out)
    ok('state' not in json.load(open(out, encoding='utf-8'))[0], 'and without what is for "beside another system", where it is not asked')
    b.begin()
    m.facts(out, b.notes)
    x = json.load(open(out, encoding='utf-8'))[0]
    ok(x['state'] == 'unfinished' and [k for k, _ in x['map']].count('ours') == 2, f'the partitions of an installation that was begun ({x["map"]})')
    b.drop()

    # the kind of a disk, of all that contents() may say
    def kind(**x):
        return m.kinds([{'path': '/dev/x', 'dark': 0, 'systems': [], 'parts': [], 'refused': None, **x}])[0][1:]
    some, all_of_it, part = 'it is not known what some of it holds', 'it is not known what it holds', [[1, GB, 'x']]
    for x, want in (({}, ('empty', '')), ({'refused': (35031, 4096)}, ('no', '')), ({'parts': part}, ('data', '')), ({'dark': 1}, ('data', some)), ({'dark': 2}, ('data', all_of_it)),
                    ({'parts': part, 'dark': 2}, ('data', all_of_it)), ({'parts': part, 'systems': ['Windows', 'Ubuntu'], 'dark': 1}, ('system', 'Windows, Ubuntu')),
                    ({'systems': ['a|b\\n'], 'parts': part}, ('system', 'a b n')), ({'parts': part, 'systems': ['LibreELEC Hades'], 'refused': (35028,)}, ('medium', ''))):
        ok(kind(**x) == want, f'its kind in the list: {want[0]}{" (" + want[1] + ")" if want[1] else ""} of {x} ({kind(**x)})')

    # what a screen says of what is not done, and of how it ended
    said = os.path.join(WORK, 'said')

    def says(call):
        with contextlib.suppress(OSError):
            os.remove(said)
        os.environ['HADES_SAID'] = said
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                call()
        except m.Refused as x:
            m.say(*x.say)
        finally:
            del os.environ['HADES_SAID']
        return open(said, encoding='utf-8').read() if os.path.exists(said) else None
    pc = disk(windows)
    m.H.list_disks = lambda: [pc.disk]
    ok(says(lambda: m.main(['look', pc.path])) == '35137\n', 'why not beside Windows')
    pc = disk(usual(), size=2 * GB)
    ok(says(lambda: m.main(['look', pc.path])) == f'35138\t{m.gb(m.LEAST)}\n', 'how much room is missing')
    pc = disk([])
    ok(says(lambda: m.main(['look', pc.path])) == '35139\n', 'nothing to go beside')
    ok(says(lambda: m.main(['make-room'])) == f'35147\t{m.gb(m.LEAST)}\n', 'how much room to make')
    ok(says(lambda: m.disk_of('/dev/sdq')) == '35064\n', 'a disk that is not there any more')
    m.H.list_disks = real
    pc = disk(usual()).firmware()
    pc.begin()
    pc.fill()
    got = says(pc.finish)
    ok(got == '35101\tF8\n', f'how to start it ({got!r})')
    pc.drop()


def data_of(pc, i):
    """The first MiB of a partition of LibreELEC Hades."""
    with open(pc.path, 'rb') as f:
        f.seek(pc.pair()[i].first * pc.sector)
        return f.read(MIB)


def restore(path, content):
    size = os.path.getsize(path)
    with open(path, 'r+b') as f:
        f.truncate(0)
        f.truncate(size)
        for at, b in content.items():
            f.seek(at)
            f.write(b)


MUTATIONS = (
    ('the copy at the start of the disk is written first', 'for i, h in ((1, self.tail), (0, self.head)):\n            h = bytearray(h)',
     'for i, h in ((0, self.head), (1, self.tail)):\n            h = bytearray(h)'),
    ('the two copies are written at once', "        H._pwrite_all(fd, b, at)\n        os.fsync(fd)\n    flush(fd)", '        H._pwrite_all(fd, b, at)\n    os.fsync(fd)\n    flush(fd)'),
    ('a gap in the numbers is filled', "    top = max(e.number for e in t.parts)\n    first = str", "    top = min(e.number for e in t.parts) + 1\n    first = str"),
    ('the table of a RAID of the motherboard is taken', 'if self.alternate != size // sector - 1:', 'if False:'),
    ('the copies are not compared', 'if any(self.head[a:b] != self.tail[a:b] for', 'if False and any(self.head[a:b] != self.tail[a:b] for'),
    ('Windows is not looked for', "or 'microsoft' in folders", ''),
    ('the entry is put first', "want = order + struct.pack('<H', number)", "want = struct.pack('<H', number) + order"),
    ('an entry that was not kept is left', "                if not mine:\n                    with contextlib.suppress(OSError):\n                        efi.delete(name", "                if False:\n                    with contextlib.suppress(OSError):\n                        efi.delete(name"),
    ('what was confirmed is not looked at again', 'or plan_id(look, mb) != wanted', ''),
    ('the card of a disk leaves its partitions out', "for line in lines + parts)", "for line in lines)"),
    ('the serial numbers for the menu are printed as they come', "re.sub(r'[^0-9A-Za-z.:-]', '_', d.serial or '')", "(d.serial or '')"),
    ('the notes are not kept', '    notes.keep(table, what, table.regions(), new)\n', ''),
    ('any partition with the names is removed', 'and b.guid == second_guid(a.guid)', ''),
    ('what the partitions hold is not looked at', "if not pair or pair[0].name != UNFINISHED and not holds_hades(read, pair, sector):", 'if not pair:'),
    ('the key of the PC is left on the disk', '        forget_key(fd, read, pair, sector)\n', ''),
    ('an encrypted storage is none', '    return H.luks_uuid(start)\n', '    return None\n'),
    ('the copy of its header is left', 'H.forget_keys(fd, e.first * sector, size, copies)', 'H.forget_keys(fd, e.first * sector, size)'),
    ('the drive stays in the list of the PC', '        if i >= 0:\n            rest', '        if False:\n            rest'),
    ('a disk that is in use is not shown', 'if d.size and not any(', 'if d.size and not d.system and not any('),
    ('any key that the TPM keeps is taken', 'ok = kept == hashlib.sha256(spki).digest() if kept else', 'ok = True if kept else'),
    ('BitLocker is taken for something known', "LOCKED = {'an encrypted volume (LUKS)', 'BitLocker', 'LVM', 'RAID'}", "LOCKED = {'an encrypted volume (LUKS)', 'LVM', 'RAID'}"),
    ('a disk that nobody reads is said to be empty', 'return [], unknown_of(d, read, size, sector)', 'return [], 0'),
    ('a file system over all of a disk is taken for a table without partitions', "or start[:1] == b'\\xe9' or start[:1] + start[2:3] == b'\\xeb\\x90'", ''),
    ('what is where the first partition began is not looked at', 'start, end = read(0, 2 * MIB), read(max(0, size - MIB), MIB)\n    if len(start) < min(2 * MIB, size)',
     'start, end = read(0, MIB), read(max(0, size - MIB), MIB)\n    if len(start) < min(MIB, size)'),
    ('what is at the end of a disk is not looked at', 'return 1 if any(start) or any(end) else 0', 'return 1 if any(start) else 0'),
    ('the copy of the table is not looked at', "return 1 if end[-sector:][:8] == b'EFI PART' and entries_of_table(read, end[-sector:], sector) != {} else 0", 'return 0'),
    ('the sum of a table without partitions is not looked at', "and binascii.crc32(raw) == struct.unpack_from('<I', head, 88)[0]", ''),
    ('a member of a RAID is taken for an empty disk', '    if any(p == d.path for p, _ in d.members):\n        return 2\n    sector = sector or 512\n', '    sector = sector or 512\n'),
    ('a disk of which it is not known what it holds is of the kind of the empty ones', "elif x['dark'] or x['parts']:", "elif x['parts']:"),
    ('a disk with partitions is of the kind of the empty ones', "elif x['dark'] or x['parts']:", "elif x['dark']:"),
    ('a disk with a system is of the kind of those with data', "            kind, what = 'system', ', '.join(x['systems'])\n", "            kind, what = 'data', ', '.join(x['systems'])\n"),
    ('a disk that cannot be read is said to be empty', 'return names, 2 if not names else 1', 'return names, 0'),
    ('the folders of an NTFS are not looked at', "{'windows', 'program files'} <= (n := ntfs_root(part)) or 'bootmgr' in n", 'False'),
    ('the medium is offered', '    if any(point in MEDIUM for point, _ in d.mounts):\n        return (35028,)\n', ''),
    ('the model is not said again', "re.sub(r'[^ -{}~]', '_', d.model or '')", "''"),
    ('what was written is not compared', '        if sha256(os.path.join(folder, n)) != s:', '        if False:'),
)


def main():
    os.makedirs(WORK, exist_ok=True)
    everything(PROGRAM)
    source = open(PROGRAM, encoding='utf-8').read()
    jobs = []
    for i, (what, a, b) in enumerate(MUTATIONS, 1):
        if source.count(a) != 1:
            say(False, f'mutation B{i} does not apply ({source.count(a)} times): {what}')
            continue
        p = os.path.join(WORK, f'mutation-B{i}')
        open(p, 'w', encoding='utf-8').write(source.replace(a, b))
        jobs.append((i, what, subprocess.Popen([sys.executable, '-IB', os.path.abspath(__file__), p, LIBRARY, p + '.work', 'mutant'],
                                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)))
        if len(jobs) >= int(os.environ.get('REGRESS_JOBS', '5')):
            caught(*jobs.pop(0))
    for j in jobs:
        caught(*j)
    shutil.rmtree(WORK, ignore_errors=True)
    print('ALL PASSED' if not failed else f'{failed} FAILED')
    sys.exit(1 if failed else 0)


def caught(i, what, job):
    out = job.communicate()[0].strip().split('\n')
    bad = out[-1].startswith('BAD ')
    say(bad, f'mutation B{i} ' + (f'caught: {what} -> {out[-1][4:100]}' if bad else f'NOT CAUGHT: {what} ({out[-1][:80]})'))


if __name__ == '__main__':
    if sys.argv[4:] == ['mutant']:
        os.makedirs(WORK, exist_ok=True)
        try:
            wrong_ones = everything(PROGRAM, quiet=True)
        except Found as e:
            wrong_ones = [str(e)]
        except Exception as e:  # noqa: BLE001
            # a program that stops where it should not is caught too; a fault of this test is not
            if not any(f.filename.endswith('/hades-beside') for f in traceback.extract_tb(e.__traceback__)):
                raise
            wrong_ones = [f'{type(e).__name__}: {e}']
        shutil.rmtree(WORK, ignore_errors=True)
        print('BAD ' + wrong_ones[0].replace('\n', ' ') if wrong_ones else 'GOOD')
        sys.exit(0)
    main()
