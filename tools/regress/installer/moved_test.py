#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""moved_test.py <installer> <system tree of an image> <work folder> [exfat|move|films...]: the space for films and the move to another
disk of the installer for Linux, on disks that are files, checked with programs of others: sgdisk, e2fsprogs, dosfstools (where it is
there) and the fsck.exfat and mkfs.exfat of exfatprogs, those of the image, run by its own loader.

  exfat  the exFAT that the installer makes, of six sizes from 200 MiB to 1863 GiB, over random bytes: clean for fsck.exfat, and of the
         same shape as the one that mkfs.exfat makes
  move   LibreELEC Hades moved from USB to USB, to a disk inside the PC, from one inside the PC that had grown, and with blocks of 1 KiB,
         to disks with random bytes in them: the partition table, the file systems, every file of the storage; that of the system
         partition only the menus changed, and they start the storage that they came with; that the storage can grow; and the first disk
         byte for byte as it was
  films  the same with a space for films, whole or in pieces, up to its last cluster, to the same room and to a larger one, also where
         the clusters get another size: the films byte for byte
The last line: ALL PASSED, or FAILED: <n>."""
import hashlib
import importlib.util
import os
import random
import shutil
import struct
import subprocess
import sys
import time
import uuid

sys.dont_write_bytecode = True
MIB, GIB = 1 << 20, 1 << 30
PATH = '/usr/sbin:/sbin:' + os.environ.get('PATH', '/usr/bin:/bin')
SYSTEM_AT, SYSTEM = 4 * MIB, 600 * MIB
MENUS = ['EFI/BOOT/grub.cfg', 'EFI/BOOT/hades-systems/menu.cfg', 'syslinux.cfg']
failed = 0


def check(what, ok, more=''):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, '' if ok else more, flush=True)
    failed += not ok
    return ok


def load(path):
    spec = importlib.util.spec_from_file_location('installer', path)
    module = importlib.util.module_from_spec(spec)
    sys.modules['installer'] = module
    spec.loader.exec_module(module)
    return module


def run(*args):
    """Whether it ended well, and what it said."""
    env = dict(os.environ, PATH=PATH, LC_ALL='C')
    r = subprocess.run([str(a) for a in args], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return r.returncode == 0, r.stdout.decode('utf-8', 'replace')[-1500:]


def digest(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for x in iter(lambda: f.read(8 * MIB), b''):
            h.update(x)
    return h.digest()


class Lab:
    def __init__(self, installer, system, work):
        self.i, self.system, self.work = load(installer), system, work
        os.makedirs(work, exist_ok=True)

    def path(self, name):
        return os.path.join(self.work, name)

    def new(self, name, size):
        """A file of zeros of that size."""
        p = self.path(name)
        if os.path.exists(p):
            os.unlink(p)
        with open(p, 'wb') as f:
            f.truncate(size)
        return p

    def exfatprogs(self, name, *args):
        lib = os.path.join(self.system, 'usr/lib')
        return run(os.path.join(lib, 'ld-linux-x86-64.so.2'), '--library-path', lib, os.path.join(self.system, 'usr/sbin', name), *args)

    def clean(self, path):
        ok, said = self.exfatprogs('fsck.exfat', '-n', path)
        return ok and 'clean' in said, said

    def copy(self, source, at, size, target, to):
        """What a file has written in that stretch, into another one."""
        with open(source, 'rb') as s, open(target, 'r+b') as d:
            a, end = at, at + size
            while a < end:
                try:
                    a = os.lseek(s.fileno(), a, os.SEEK_DATA)
                except OSError:
                    break
                hole = min(os.lseek(s.fileno(), a, os.SEEK_HOLE), end)
                while a < hole:
                    x = os.pread(s.fileno(), min(4 * MIB, hole - a), a)
                    os.pwrite(d.fileno(), x, to + a - at)
                    a += len(x)

    def part(self, disk, at, size, name):
        p = self.new(name, size)
        self.copy(disk, at, size, p, 0)
        return p

    def tree(self):
        """Files of every kind: many small ones, a large one with holes, links, folders with many names."""
        top = self.path('tree')
        if os.path.isdir(top):
            return top
        r = random.Random(1)
        for d in ('.kodi/addons', '.config', 'videos'):
            os.makedirs(os.path.join(top, d))
        for i in range(300):
            d = os.path.join(top, f'.kodi/addons/a{i % 23}')
            os.makedirs(d, exist_ok=True)
            with open(os.path.join(d, f'f{i}'), 'wb') as f:
                f.write(r.randbytes(r.choice((0, 5, 4096, 70000, 300000))))
        film = os.path.join(top, 'videos/film.mkv')
        with open(film, 'wb') as f:
            for i in range(60):
                f.write(r.randbytes(MIB))
                f.seek(r.choice((0, 3 * MIB)), 1)
            f.write(b'end')
        os.symlink('/storage/videos', os.path.join(top, 'link'))
        os.link(film, os.path.join(top, 'hard'))
        with open(os.path.join(top, '.hades-starts'), 'w') as f:
            f.write('1')
        return top

    def storage(self, size, block=4096, grown=0):
        p = self.new('storage.ext4', size)
        ok, said = run('mke2fs', '-q', '-F', '-t', 'ext4', '-b', block, '-m', '0', '-L', 'STORAGE', '-d', self.tree(), p)
        assert ok, said
        if grown:
            os.truncate(p, grown)
            ok, said = run('resize2fs', p)
            assert ok, said
            run('e2fsck', '-fy', p)
        return p

    def drive(self, storage, films=None, inside=False):
        """A drive of LibreELEC Hades, and the files of its system partition."""
        i, r = self.i, random.Random(2)
        with open(storage, 'rb') as f:
            fs = str(uuid.UUID(bytes=f.read(2048)[1024 + 0x68:1024 + 0x78]))
        menu, grub = i._menus(fs)
        if inside:
            menu, grub = (i.menu_for(x, True) for x in (menu, grub))
        systems = b'search --no-floppy --fs-uuid --set=hades_storage ' + fs.encode() + b'\nmenuentry "x" {\n}\n'
        files = {'KERNEL': r.randbytes(9 * MIB), 'SYSTEM': r.randbytes(30 * MIB), 'syslinux.cfg': menu, 'ldlinux.sys': b'syslinux' * 9,
                 'EFI': {'BOOT': {'bootx64.efi': b'x' * 5000, 'grub.cfg': grub, 'hades-systems': {'menu.cfg': systems}}}}
        at, room = SYSTEM_AT + SYSTEM, os.path.getsize(storage)
        behind, more = i.up(at + room, MIB), os.path.getsize(films) if films else 0
        size = behind + more + MIB
        p = self.new('from.img', size)
        entries = i.gpt_entry(i.ESP_TYPE if inside else i.DATA_TYPE, uuid.uuid4(), SYSTEM_AT, SYSTEM, 'system', 4)
        entries += i.gpt_entry(i.LINUX_TYPE, uuid.uuid4(), at, room, 'storage')
        if films:
            entries += i.gpt_entry(i.DATA_TYPE, uuid.uuid4(), behind, more, i.FILMS_NAME)
        head, tail, tail_at = i.gpt_whole(size, uuid.uuid4(), entries, b'\xeb\x10' + b'B' * 430)
        with open(p, 'r+b') as f:
            f.write(head)
            f.seek(tail_at)
            f.write(tail)
            for o, data in i._fat_pieces(files, SYSTEM, 32):
                f.seek(SYSTEM_AT + o)
                f.write(data)
        self.copy(storage, 0, room, p, at)
        if films:
            self.copy(films, 0, more, p, behind)
        return p, files

    def reader(self, path):
        fd = os.open(path, os.O_RDONLY)
        return fd, lambda o, n: os.pread(fd, n, o)

    def move(self, source, size, inside=False):
        """The move, to a disk with random bytes at its ends and in between."""
        fd, read = self.reader(source)
        plan = self.i.MovePlan(read, self.i.find_hades(read), size, inside, None)
        to = self.new('to.img', size)
        out = os.open(to, os.O_RDWR)
        for at in (0, 5 * MIB, 700 * MIB, size - MIB):
            os.pwrite(out, os.urandom(MIB), at)
        started = time.time()
        self.i.write_move(plan, out)
        os.close(out)
        os.close(fd)
        print(f'   {plan.summary()}, {time.time() - started:.1f} s')
        return plan, to

    def files_of(self, read, start, size):
        """{name: bytes} of a system partition."""
        def flat(tree, top=''):
            out = {}
            for name, x in tree.items():
                out.update(flat(x, top + name + '/') if isinstance(x, dict) else {top + name: x})
            return out
        files = self.i.SystemFiles(lambda o, n: read(start + o, n), size)
        return files, flat(self.i._tree(files)), flat

    def moved(self, label, plan, to, before):
        i = self.i
        ok, said = run('sgdisk', '-v', to)
        check(f'{label}: the partition table (sgdisk)', ok and 'No problems found' in said, said)
        storage = self.part(to, plan.storage_at, plan.storage_bytes, 'moved.ext4')
        ok, said = run('e2fsck', '-fn', storage)
        check(f'{label}: the storage is whole (e2fsck)', ok, said)
        out = self.path('dump')
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        run('debugfs', '-R', f'rdump / {out}', storage)
        ok, said = run('diff', '-r', '--no-dereference', '-x', 'lost+found', out, self.tree())
        check(f'{label}: its files are the same', ok, said)
        shutil.rmtree(out)
        if plan.grows:
            ok, said = run('resize2fs', storage)
            whole, more = run('e2fsck', '-fn', storage)
            check(f'{label}: it can take the rest of the disk', ok and whole, said + more)
        fd, read = self.reader(to)
        found = i.find_hades(read)
        if check(f'{label}: it is found on it', bool(found) and found[0][0] == plan.start and found[1][0] == plan.storage_at):
            files, now, flat = self.files_of(read, *found[0][:2])
            missing = i.menus_miss(files, plan.ids.storage_fs)
            check(f'{label}: its menus start it', not missing, str(missing))
            was, now = flat(before), {k.lower(): v for k, v in now.items()}
            changed = sorted(k for k, v in was.items() if now.get(k.lower()) != v)
            check(f'{label}: of the system partition only the menus changed', changed == MENUS and len(now) == len(was), str(changed))
            grub, hides = now['efi/boot/grub.cfg'], i.HIDE_OTHERS if plan.in_pc else i.HIDE_INTERNAL
            check(f'{label}: the menus hide the other disks as this place asks, and name the new identifiers', grub.count(hides) >= 2 and
                  i.serial_text(plan.ids.serial).encode() in grub and plan.ids.storage_fs.encode() in now['efi/boot/hades-systems/menu.cfg'])
        if shutil.which('fsck.fat', path=PATH):
            ok, said = run('fsck.fat', '-n', self.part(to, plan.start, plan.system[1], 'moved.fat'))
            check(f'{label}: the system partition is whole (fsck.fat)', ok, said)
        os.close(fd)

    # ---- the space for films
    def films(self, size, full):
        """An exFAT of the installer with files put in it: in one stretch and in pieces, in a folder, one empty, one with a long
        name, and up to its last cluster. Its path, and {name: bytes}."""
        i, r = self.i, random.Random(5)
        p = self.new('films.exfat', size)
        fd = os.open(p, os.O_RDWR)
        pieces, patches = i.exfat_new(SYSTEM_AT + SYSTEM + 2 * GIB, size, 0x55AA1234)
        i.write_pieces(None, fd, pieces, patches)
        shape = i.ExShape(size)
        e = i.ExFat(lambda o, n: os.pread(fd, n, o), size)
        bits, fat, free = bytearray(e.bits), {}, sum(n for _, n in e.used) + 2
        root, sub, files = bytearray(e.dir[:96]), bytearray(), {}

        def take(n, gap=0):
            nonlocal free
            out = []
            for k in range(n):
                out.append(free)
                free += 1 + (gap if k % 3 == 2 else 0)
            return out

        def put(name, data, clusters, contiguous, into):
            for k, c in enumerate(clusters):
                bits[(c - 2) // 8] |= 1 << (c - 2) % 8
                os.pwrite(fd, data[k * shape.cluster:(k + 1) * shape.cluster], shape.at(c))
            if not contiguous:
                fat.update(zip(clusters, clusters[1:] + [0xFFFFFFFF]))
            into.extend(exfat_entry(name, clusters[0] if clusters else 0, len(data), contiguous and bool(clusters), False))
            files[name] = data

        for k, (name, n, gap) in enumerate((
                ('A film.mkv', 40 * MIB + 5, 0), ('una película con un nombre más largo que quince.mp4', 9 * MIB, 2),
                ('empty.txt', 0, 0), ('song.flac', 3 * MIB + 1, 1), ('x' * 200 + '.nfo', 100, 0))):
            put(name, r.randbytes(n), take(i.up(n, shape.cluster) // shape.cluster, gap), not gap, sub if k % 2 else root)
        if full:
            put('last', r.randbytes(2 * shape.cluster), [shape.count, shape.count + 1], True, root)
        folder, = take(1)
        bits[(folder - 2) // 8] |= 1 << (folder - 2) % 8
        fat[folder] = 0xFFFFFFFF
        os.pwrite(fd, bytes(sub), shape.at(folder))
        root.extend(exfat_entry('Folder', folder, shape.cluster, False, True))
        os.pwrite(fd, bytes(root), shape.at(e.root))
        os.pwrite(fd, bytes(bits), shape.at(e.bits_chain[0]))
        for c, x in fat.items():
            os.pwrite(fd, struct.pack('<I', x), shape.fat + 4 * c)
        os.close(fd)
        return p, files

    def films_in(self, disk, at, size):
        """{name: bytes} of the space for films of a disk."""
        fd = os.open(disk, os.O_RDONLY)
        e = self.i.ExFat(lambda o, n: os.pread(fd, n, at + o), size)
        out = {}

        def folder(d):
            o = 0
            while o < len(d) and d[o]:
                if d[o] != 0x85:
                    o += 32
                    continue
                k = d[o + 1]
                b = d[o:o + 32 * (k + 1)]
                first, n = struct.unpack_from('<IQ', b, 52)
                name = b''.join(b[66 + 32 * x:96 + 32 * x] for x in range(k - 1)).decode('utf-16-le')[:b[35]]
                m = self.i.up(n, e.cluster) // e.cluster
                clusters = [] if not n else range(first, first + m) if b[33] & 2 else e.chain(first, m)
                data = b''.join(e.at(c, e.cluster) for c in clusters)[:n]
                if struct.unpack_from('<H', b, 4)[0] & 0x10:
                    folder(data)
                else:
                    out[name] = data
                o += 32 * (k + 1)
        folder(e.dir)
        os.close(fd)
        return out


def exfat_sum(data, skip=()):
    c = 0
    for i, x in enumerate(data):
        if i not in skip:
            c = ((c << 15 | c >> 1) + x) & 0xFFFF
    return c


def exfat_entry(name, first, length, contiguous, folder):
    """The entries of a file or a folder in an exFAT (File, Stream Extension and File Name)."""
    text, k = name.encode('utf-16-le'), (len(name) + 14) // 15
    b = bytearray(32 * (2 + k))
    b[0], b[1] = 0x85, 1 + k
    struct.pack_into('<H', b, 4, 0x10 if folder else 0x20)
    struct.pack_into('<III', b, 8, 0x5D960000, 0x5D960000, 0x5D960000)
    b[32], b[33], b[35] = 0xC0, 3 if contiguous else 1, len(name)
    struct.pack_into('<H', b, 36, exfat_sum(name.upper().encode('utf-16-le')))
    struct.pack_into('<QIIQ', b, 40, length, 0, first, length)
    for i in range(k):
        piece = text[30 * i:30 * i + 30]
        b[64 + 32 * i] = 0xC1
        b[66 + 32 * i:66 + 32 * i + len(piece)] = piece
    struct.pack_into('<H', b, 2, exfat_sum(b, (2, 3)))
    return bytes(b)


def test_exfat(lab):
    i = lab.i
    for size in (200 * MIB, GIB, 31 * GIB + 5 * MIB, 33 * GIB, 500 * GIB, 1863 * GIB + 7 * MIB):
        label = f'an exFAT of {size >> 20} MiB'
        p = lab.new('new.exfat', size)
        fd = os.open(p, os.O_RDWR)
        os.pwrite(fd, os.urandom(MIB), 0)
        pieces, patches = i.exfat_new(9 * GIB, size, 0x1234ABCD)
        written = i.write_pieces(None, fd, pieces, patches)
        check(f'{label}: read back', i.read_pieces(fd, pieces) == written)
        os.close(fd)
        check(f'{label}: clean (fsck.exfat)', *lab.clean(p))
        other = lab.new('other.exfat', size)
        ok, said = lab.exfatprogs('mkfs.exfat', '-L', 'Films', other)
        with open(p, 'rb') as a, open(other, 'rb') as b:
            a, b = a.read(512), b.read(512)
        check(f'{label}: the shape of the one of mkfs.exfat', ok and all(a[x:y] == b[x:y] for x, y in ((72, 100), (104, 106), (108, 112))),
              said + a[72:112].hex() + ' ' + b[72:112].hex())
        os.unlink(p)
        os.unlink(other)


def test_move(lab):
    for label, storage, size, inside, was_inside in (
            ('USB to USB', dict(size=3 * GIB), 9 * GIB, False, False), ('USB to a disk inside', dict(size=3 * GIB), 6 * GIB, True, False),
            ('one that had grown, inside to USB', dict(size=2 * GIB, grown=5 * GIB), 12 * GIB, False, True),
            ('blocks of 1 KiB', dict(size=700 * MIB, block=1024), 3 * GIB, False, False)):
        source, files = lab.drive(lab.storage(**storage), inside=was_inside)
        before = digest(source)
        plan, to = lab.move(source, size, inside)
        lab.moved(label, plan, to, files)
        check(f'{label}: the first drive is as it was', digest(source) == before)


def test_films(lab):
    storage = lab.storage(2 * GIB)
    for label, room, size, full in (('films, a little more room', 1200 * MIB, 5 * GIB, True), ('films, the same room', 1500 * MIB, 0, True),
                                    ('films, clusters of another size', 1100 * MIB, 400 * GIB, False),
                                    ('films, of 200 MiB', 200 * MIB, 40 * GIB, True)):
        films, files = lab.films(room, full)
        check(f'{label}: those of the test are clean', *lab.clean(films))
        source, system = lab.drive(storage, films)
        before = digest(source)
        plan, to = lab.move(source, size or os.path.getsize(source))
        if size < 20 * GIB:
            lab.moved(label, plan, to, system)
        else:
            ok, said = run('sgdisk', '-v', to)
            check(f'{label}: the partition table (sgdisk)', ok and 'No problems found' in said, said)
        fd, read = lab.reader(to)
        third = lab.i.read_gpt(read)[2]
        os.close(fd)
        check(f'{label}: the space for films is clean (fsck.exfat)', *lab.clean(lab.part(to, third[1], third[2], 'moved.exfat')))
        was, now = lab.films_in(source, plan.films[1], plan.films[2]), lab.films_in(to, third[1], third[2])
        check(f'{label}: the films are the same', files == was == now)
        check(f'{label}: the first drive is as it was', digest(source) == before)


if __name__ == '__main__':
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    lab = Lab(*(os.path.abspath(x) for x in sys.argv[1:4]))
    for part in sys.argv[4:] or ('exfat', 'move', 'films'):
        {'exfat': test_exfat, 'move': test_move, 'films': test_films}[part](lab)
    shutil.rmtree(lab.work)
    print('ALL PASSED' if not failed else f'FAILED: {failed}')
    sys.exit(1 if failed else 0)
