#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
# This file is part of LibreELEC Hades.

'''Reads how the RAID of an AMD motherboard (RAIDXpert2) describes itself on its disks. It only reads.

LibreELEC Hades cannot use such a RAID: AMD does not publish how the firmware writes down which disks it has, in what
order, with what block size and from what sector on. This program copies what a disk keeps of that into a text file that
you can read whole before you give it to anybody.

  sudo python3 hades-raid-info.py                        the RAID controllers and the disks that this system sees
  sudo python3 hades-raid-info.py /dev/sdX [/dev/sdY]    reads those disks and writes hades-raid-info.txt here
  python3 hades-raid-info.py image.bin                   the same from a file with the whole contents of a disk

What it reads of a disk, and nothing else: its first 2048 sectors (1 MiB), the 8192 (4 MiB) from 8 to 12 MiB after its
start, and its last 131072 (64 MiB). AMD does not say where the description is: these are the places to look at.
What it writes down:
  - the model and the size of the disk, never its serial number;
  - whether it starts with a partition table, and for what size of disk that table was made: no names, no identifiers;
  - which stretches of those three areas are empty, and which are not;
  - the bytes of up to 64 sectors near the end, and of up to 64 around 10 MiB, that look like the description of a RAID
    (many zeros, few text). Every text of 4 letters or more in them is covered with "..", after the first 8 bytes: names,
    serial numbers and paths do not come out. Files, photos and the like look nothing like that, and are only counted.
What it never does: write to a disk, mount one, load or change a driver, or send anything. Disks are opened to be read
only. The text file is new (it does not replace one that is there) and only you can read it.
'''

import errno
import fcntl
import glob
import os
import stat
import struct
import sys

SECTOR = 512
HEAD, TAIL = 2048, 131072   # the sectors that are read at the start and at the end
MIDDLE = 16384, 24576       # the first sector that is read around 10 MiB, and the one after the last
SHOWN = 64                  # the sectors whose bytes are written down, at most, at the end and around 10 MiB
BLKGETSIZE64 = 0x80081272
OUT = 'hades-raid-info.txt'

# The RAID descriptions with a public form (libblkid of util-linux knows them): (name, bytes, [(sectors from the end, byte)])
KNOWN = (
    ('DDF (a standard form)', b'\xde\x11\xde\x11', [(1, 0), (257, 0)]),
    ('DDF (a standard form)', b'\x11\xde\x11\xde', [(1, 0), (257, 0)]),
    ('Intel', b'Intel Raid ISM Cfg Sig. ', [(2, 0)]),
    ('NVIDIA', b'NVIDIA', [(2, 0)]),
    ('Promise', b'Promise Technology, Inc.', [(n, 0) for n in (63, 255, 256, 16, 399, 591, 675, 735, 911, 974, 991, 951, 3087)]),
    ('LSI', b'$XIDE$', [(1, 0)]),
    ('JMicron', b'JM', [(1, 0)]),
    ('Linux md', b'\xfc\x4e\x2b\xa9', [(n, 0) for n in (16, 24)]),
)


def controllers(sys_root='/sys'):
    '''[(PCI address, vendor:device, class, driver or None)] of the RAID controllers of this PC.'''
    out = []
    for d in sorted(glob.glob(os.path.join(sys_root, 'bus/pci/devices/*'))):
        def get(name):
            try:
                with open(os.path.join(d, name)) as f:
                    return f.read().strip()
            except OSError:
                return ''
        if get('class').startswith('0x0104'):
            driver = os.path.join(d, 'driver')
            out.append((os.path.basename(d), f'{get("vendor")[2:]}:{get("device")[2:]}', get('class')[2:],
                        os.path.basename(os.path.realpath(driver)) if os.path.exists(driver) else None))
    return out


def disks(sys_root='/sys'):
    '''[(name, model, bytes)] of the disks that this system sees.'''
    out = []
    for d in sorted(glob.glob(os.path.join(sys_root, 'block/*'))):
        name = os.path.basename(d)
        if name.startswith(('loop', 'ram', 'zram', 'dm-', 'md', 'sr', 'fd')):
            continue
        try:
            with open(os.path.join(d, 'size')) as f:
                size = int(f.read()) * SECTOR
        except (OSError, ValueError):
            continue
        out.append((name, model_of(name, sys_root), size))
    return [x for x in out if x[2]]


def model_of(name, sys_root='/sys'):
    try:
        with open(os.path.join(sys_root, 'block', name, 'device/model'), errors='replace') as f:
            return ' '.join(f.read().split())[:40]
    except OSError:
        return ''


def human(n):
    return f'{n / 1e12:.2f} TB' if n >= 1e12 else f'{n / 1e9:.1f} GB' if n >= 1e9 else f'{n / 1e6:.1f} MB'


def kind(s):
    '''What a sector is: "empty" (one byte repeated), "description" (many zeros and little text, as a table of numbers has),
    or "data".'''
    if s.count(s[:1]) == len(s):
        return 'empty'
    if s.count(0) * 10 >= len(s) * 4:
        return 'description'
    return 'data'


def covered(s):
    '''The bytes of a sector as text, 32 to a line, with every text of 4 letters or more after its first 8 bytes covered:
    letters one after another, or with a zero between them as Windows writes them.'''
    hidden = [False] * len(s)

    def letter(b):
        return 32 <= b < 127 or b >= 0xC0

    for step in (1, 2):
        for start in range(step):
            i = start
            while i < len(s):
                j = i
                while j < len(s) and letter(s[j]) and (step == 1 or (j + 1 < len(s) and s[j + 1] == 0)):
                    j += step
                if (j - i) // step >= 4:
                    hidden[i:min(j, len(s))] = [True] * (min(j, len(s)) - i)
                i = j + step if j == i else j
    lines = []
    for at in range(0, len(s), 32):
        row = s[at:at + 32]
        if at and not any(row):
            continue  # (a line of zeros is left out)
        lines.append(f'      {at:03x}  ' + ' '.join('..' if hidden[at + k] and at + k >= 8 else f'{b:02x}' for k, b in enumerate(row)))
    return lines


def table(head, sectors):
    '''What the start of the disk says of a partition table: no name and no identifier of it.'''
    if len(head) < 2 * SECTOR or head[510:512] != b'\x55\xaa':
        return ['no partition table at the start']
    if head[SECTOR:SECTOR + 8] != b'EFI PART':
        return ['an old partition table (MBR) at the start, or the start of a file system']
    mine, other, first, last = struct.unpack_from('<QQQQ', head, SECTOR + 24)
    count, size = struct.unpack_from('<II', head, SECTOR + 80)
    used = 0
    if 128 <= size <= 1024 and count <= 1024:
        entries = head[2 * SECTOR:2 * SECTOR + count * size]
        used = sum(any(entries[i:i + 16]) for i in range(0, len(entries), size))
    said = [f'a GPT partition table at the start: {used} in use, made for a disk of {other + 1} sectors ({human((other + 1) * SECTOR)}); '
            f'usable from {first} to {last}']
    if other + 1 != sectors:
        said.append(f'(this disk has {sectors}: the table is of something larger or smaller than this disk, as a RAID is)')
    return said


def runs(data, first):
    '''[(first sector, last sector, kind)] of the sectors of data, the ones of one kind together.'''
    out = []
    for i in range(0, len(data) // SECTOR):
        k = kind(data[i * SECTOR:(i + 1) * SECTOR])
        if out and out[-1][2] == k:
            out[-1][1] = first + i
        else:
            out.append([first + i, first + i, k])
    return out


def described(data, first, order, name):
    '''The bytes of the sectors of data that look like a description, SHOWN of them at most, taken in this order.'''
    shown = [i for i in order if kind(data[i * SECTOR:(i + 1) * SECTOR]) == 'description'][:SHOWN]
    lines = []
    for i in shown:
        lines.append(f'    {name(i)} (sector {first + i}):')
        lines += covered(data[i * SECTOR:(i + 1) * SECTOR])
    return len(shown), lines


def look(read, sectors, name):
    '''The lines that say what a disk of so many sectors, read through read(first byte, bytes), has.'''
    lines = [f'== {name}: {sectors} sectors ({human(sectors * SECTOR)})']
    n = min(HEAD, sectors)
    head = read(0, n * SECTOR)
    lines += ['  ' + x for x in table(head, sectors)]
    m = min(TAIL, sectors - n)
    start = sectors - m
    tail = read(start * SECTOR, m * SECTOR)
    # (on a disk that is so small that the end begins before 12 MiB, what is left between the two)
    place = min(MIDDLE[0], start)
    middle = read(place * SECTOR, (min(MIDDLE[1], start) - place) * SECTOR) if place < start else b''
    if len(head) != n * SECTOR or len(tail) != m * SECTOR or len(middle) != max(min(MIDDLE[1], start) - place, 0) * SECTOR:
        raise OSError(errno.EIO, 'the disk gave less than it is long')
    for what, mark, places in KNOWN:
        for back, at in places:
            o = (m - back) * SECTOR + at
            if 0 <= o and tail[o:o + len(mark)] == mark:
                lines.append(f'  the description of a RAID of a known form: {what}, {back} sectors from the end')
    for title, data, first in (('start', head, 0), ('part around 10 MiB', middle, place), ('end', tail, start)):
        found = runs(data, first)
        lines.append(f'  the {title} of the disk, by stretches of sectors' + (' (counted from the end)' if title == 'end' else '') + ':')
        # (a disk full of files has thousands: the ones nearest to the end of the disk, or to its start, say what is wanted)
        few = found[-40:] if title == 'end' else found[:40]
        if len(few) < len(found):
            lines.append(f'    ({len(found) - len(few)} more stretches, not listed)')
        for a, b, k in few:
            lines.append(f'    {sectors - a:>7} to {sectors - b:>7}  {k}' if title == 'end' else f'    {a:>7} to {b:>7}  {k}')
    count, bytes_of = described(tail, start, range(m - 1, -1, -1), lambda i: f'{m - i} sectors from the end')
    lines += [f'  the {count} sectors nearest to the end that look like a description, without their texts:'] + bytes_of
    ten = 10 * 1048576 // SECTOR
    count, bytes_of = described(middle, place, sorted(range(len(middle) // SECTOR), key=lambda i: abs(place + i - ten)),
                                lambda i: f'{(place + i) * SECTOR / 1048576:.3f} MiB from the start')
    lines += [f'  the {count} sectors nearest to 10 MiB that look like a description, without their texts:'] + bytes_of
    return lines


def size_of(fd):
    '''The bytes of what is open at fd: a disk (never a partition), or a file.'''
    st = os.fstat(fd)
    if stat.S_ISREG(st.st_mode):
        return st.st_size
    if not stat.S_ISBLK(st.st_mode):
        raise OSError(errno.EINVAL, 'it is neither a disk nor a file')
    if os.path.exists(f'/sys/dev/block/{os.major(st.st_rdev)}:{os.minor(st.st_rdev)}/partition'):
        raise OSError(errno.EINVAL, 'it is a partition: name the whole disk (/dev/sda, not /dev/sda1)')
    return struct.unpack('<Q', fcntl.ioctl(fd, BLKGETSIZE64, b'\0' * 8))[0]


def show_pc(sys_root='/sys'):
    lines = ['RAID controllers of this PC:']
    found = controllers(sys_root)
    for address, ids, cls, driver in found:
        lines.append(f'  {address}  {ids}  class {cls}  ' + (f'driver {driver}' if driver else 'no driver: Linux does not see the disks on it'))
        lines += ['    ' + x for x in hades(address, sys_root)]
    if not found:
        lines.append('  none that says so')
    return lines, any(d is None or any(x.startswith('left alone') for x in hades(a, sys_root)) for a, _, _, d in found)


def hades(address, sys_root='/sys'):
    '''What LibreELEC Hades says of the disks of a controller in RAID mode: which it shows and which it leaves alone.'''
    try:
        with open(os.path.join(sys_root, 'bus/pci/devices', address, 'hades_raid_disks'), errors='replace') as f:
            rows = [x.split(None, 4) for x in f.read().splitlines()]
    except OSError:
        return []
    return [('shown' if x[1] == 'shown' else 'left alone') + f' ({x[2]}): {x[4] if len(x) > 4 else "no model"}, {human(int(x[3]))}'
            for x in rows if len(x) > 3 and x[3].isdigit()]


def main(argv):
    if any(a in ('-h', '--help') for a in argv):
        print(__doc__)
        return 0
    if any(a.startswith('-') for a in argv):
        print('It takes only the names of disks. Nothing was read. (--help says what it does.)')
        return 2
    lines, unseen = show_pc()
    if not argv:
        print('\n'.join(lines))
        print('Disks that this system sees:')
        for name, model, size in disks():
            print(f'  /dev/{name}  {model or "(no model)"}  {human(size)}')
        if unseen:
            print('The disks of a controller without a driver, and those that LibreELEC Hades leaves alone, are not in that list,\n'
                  'and this program does not touch the controller.\n'
                  'A disk of that RAID can be read in a USB adapter, one at a time, with the PC off when you take it out:\n'
                  'do not mount it, repair it or format it, whatever the system offers, and put it back where it was.')
        print('Name the disks of the RAID to read them: sudo python3 hades-raid-info.py /dev/sdX /dev/sdY')
        return 0
    for path in argv:
        try:
            # (to be read, and not followed anywhere else while it is open; O_NONBLOCK: a name that is a pipe is refused, not waited for)
            fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC | os.O_NONBLOCK)
        except OSError as e:
            print(f'{path} cannot be read: {e.strerror}' + (' (run it with sudo)' if e.errno == errno.EACCES else ''))
            return 1
        try:
            sectors = size_of(fd) // SECTOR
            if sectors < HEAD:
                raise OSError(errno.EINVAL, 'it is too small to be a disk')

            def read(at, n):
                out = b''
                while len(out) < n:
                    piece = os.pread(fd, min(n - len(out), 1 << 20), at + len(out))
                    if not piece:
                        break
                    out += piece
                return out

            real = os.path.basename(os.path.realpath(path))
            block = os.path.exists(f'/sys/block/{real}')
            lines += [''] + look(read, sectors, f'{"disk" if block else "file"} {argv.index(path) + 1}' + (f', {model_of(real) or "no model"}' if block else ''))
        except OSError as e:
            print(f'{path}: {e.strerror}. Nothing was written.')
            return 1
        finally:
            os.close(fd)
    text = '\n'.join(lines) + '\n'
    try:
        fd = os.open(OUT, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW | os.O_CLOEXEC, 0o600)
    except FileExistsError:
        print(f'{OUT} is here already: move it or delete it first. Nothing was written.')
        return 1
    with os.fdopen(fd, 'w', encoding='utf-8') as f:
        f.write(text)
        owner = os.environ.get('SUDO_UID', '')
        if owner.isdigit() and os.geteuid() == 0:
            os.fchown(f.fileno(), int(owner), -1)
    print(f'Written: {OUT} ({text.count(chr(10))} lines). It has not been sent anywhere. Read it before you give it to anybody.')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
