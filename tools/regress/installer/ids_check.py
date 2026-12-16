#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
'''ids_check.py [--ids] <image, unpacked> <drive>...: drives that an installer wrote from an image, read up to the
size of the image (their first start not yet come), against it. Written apart from the installers, which it checks.

Each drive has identifiers of its own and nothing else differs:
  - its GPT: both copies with their checksums right, the backup at the end of the image with the same entries, the same
    partitions as the image (types and places), and a GUID of its own for the disk and for each partition; the
    protective MBR as the image has it;
  - its boot partition (the first, a FAT): a serial number of its own in its boot sector, and that one wherever the
    image names its own in the partition (boot=UUID=, and the lines of GRUB that look for it);
  - its storage (the second, ext4): a UUID of its own in each superblock of the image (where the image has its UUID),
    with its checksum right, and that one wherever the image names its own in the boot partition (disk=UUID=);
  - no other byte differs from the image.
With --ids, only the identifiers (for drives written with more changes, such as the diagnostics). With more than one
drive, none has an identifier of another. Prints PASS: and FAIL: lines, then ALL PASSED or FAILED: <n>.'''

import binascii
import struct
import sys
import uuid

SECTOR, CHUNK = 512, 4 * 1024 * 1024
FAILS = []


def check(ok, what):
    print(('PASS: ' if ok else 'FAIL: ') + what, flush=True)
    if not ok:
        FAILS.append(what)


def opened(path):
    return open(path, 'rb')


def size_of(path):
    with opened(path) as f:
        return f.seek(0, 2)


def read_at(path, at, n):
    with opened(path) as f:
        f.seek(at)
        return f.read(n)


def crc32c(data):
    crc = 0xFFFFFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ (0x82F63B78 if crc & 1 else 0)
    return crc


def gpt(path, size):
    '''{disk, entries, parts: [(type, guid, first lba, last lba)], ranges: [(offset, length)], ok} of both copies.'''
    head = read_at(path, 0, 34 * SECTOR)
    h = head[SECTOR:2 * SECTOR]
    out = {'ok': False, 'ranges': [], 'mbr': head[:SECTOR]}
    if h[:8] != b'EFI PART':
        return out
    hsize, = struct.unpack_from('<I', h, 12)
    entries_lba, count, esize = struct.unpack_from('<QII', h, 72)
    alt, = struct.unpack_from('<Q', h, 32)
    entries = read_at(path, entries_lba * SECTOR, count * esize)
    b = read_at(path, alt * SECTOR, SECTOR)
    b_entries_lba, = struct.unpack_from('<Q', b, 72)
    b_entries = read_at(path, b_entries_lba * SECTOR, count * esize)

    def header_ok(x):
        return x[:8] == b'EFI PART' and binascii.crc32(x[:16] + bytes(4) + x[20:hsize]) == struct.unpack_from('<I', x, 16)[0]

    out['ok'] = (header_ok(h) and header_ok(b) and (alt + 1) * SECTOR == size and entries == b_entries and
                 binascii.crc32(entries) == struct.unpack_from('<I', h, 88)[0] == struct.unpack_from('<I', b, 88)[0] and
                 h[56:72] == b[56:72])
    out['disk'] = str(uuid.UUID(bytes_le=bytes(h[56:72])))
    out['parts'] = [(str(uuid.UUID(bytes_le=bytes(entries[i * esize:i * esize + 16]))),
                     str(uuid.UUID(bytes_le=bytes(entries[i * esize + 16:i * esize + 32]))),
                     *struct.unpack_from('<QQ', entries, i * esize + 32))
                    for i in range(count) if entries[i * esize:i * esize + 16] != bytes(16)]
    out['ranges'] = [(SECTOR, SECTOR), (entries_lba * SECTOR, count * esize), (b_entries_lba * SECTOR, count * esize),
                     (alt * SECTOR, SECTOR)]
    return out


def places(path, start, length, texts):
    '''{text: [offsets]} of each text in the bytes start..start+length of path.'''
    found = {t: set() for t in texts}
    keep = b''
    with opened(path) as f:
        f.seek(start)
        done = start
        while done < start + length:
            piece = f.read(min(CHUNK, start + length - done))
            if not piece:
                break
            buf, at = keep + piece, done - len(keep)
            for t in texts:
                i = buf.find(t)
                while i >= 0:
                    found[t].add(at + i)
                    i = buf.find(t, i + 1)
            keep = buf[-80:]
            done += len(piece)
    return {t: sorted(v) for t, v in found.items()}


def supers(path, start, length, fs):
    '''The offsets of the superblocks of the file system fs (16 bytes) in the partition start..start+length: every
    block of 1 KiB with the magic of ext4 and that UUID.'''
    out = []
    with opened(path) as f:
        f.seek(start)
        done = 0
        while done < length:
            piece = f.read(min(CHUNK, length - done))
            if not piece:
                break
            for i in range(0, len(piece) - 1023, 1024):
                if piece[i + 0x38:i + 0x3A] == b'\x53\xef' and piece[i + 0x68:i + 0x78] == fs:
                    out.append(start + done + i)
            done += len(piece)
    return out


def main(argv):
    only_ids = argv[:1] == ['--ids']
    if only_ids:
        argv = argv[1:]
    image, drives = argv[0], argv[1:]
    size = size_of(image)
    g = gpt(image, size)
    check(g['ok'] and len(g['parts']) >= 2, f'the image: {size} bytes, its GPT whole ({len(g.get("parts", []))} partitions)')
    if FAILS:
        return 1
    (_, _, s0, s1), (_, _, t0, t1) = g['parts'][:2]
    system, storage = (s0 * SECTOR, (s1 - s0 + 1) * SECTOR), (t0 * SECTOR, (t1 - t0 + 1) * SECTOR)
    boot = read_at(image, system[0], SECTOR)
    serial_at = 39 if struct.unpack_from('<H', boot, 22)[0] else 67
    serial = struct.unpack_from('<I', boot, serial_at)[0]
    serial_text = f'{serial >> 16:04X}-{serial & 0xFFFF:04X}'.encode()
    sb = read_at(image, storage[0] + 1024, 1024)
    fs = sb[0x68:0x78]
    fs_text = str(uuid.UUID(bytes=fs)).encode()
    named = places(image, system[0], system[1], [serial_text, fs_text])
    where_supers = supers(image, storage[0], storage[1], fs)
    print(f'the image: disk {g["disk"]}, boot partition {serial_text.decode()} named in {len(named[serial_text])} places, '
          f'storage {fs_text.decode()} named in {len(named[fs_text])} places and {len(where_supers)} superblocks')
    seen = {g['disk']: 'the image', serial_text.decode(): 'the image', fs_text.decode(): 'the image'}
    seen.update({p[1]: 'the image' for p in g['parts']})
    for k, drive in enumerate(drives):
        name = drive.rsplit('/', 1)[-1]
        d = gpt(drive, size)
        dboot = read_at(drive, system[0], SECTOR)
        dserial = struct.unpack_from('<I', dboot, serial_at)[0]
        dtext = f'{dserial >> 16:04X}-{dserial & 0xFFFF:04X}'.encode()
        dsb = read_at(drive, storage[0] + 1024, 1024)
        dfs_text = str(uuid.UUID(bytes=dsb[0x68:0x78])).encode()
        ids = [d.get('disk')] + [p[1] for p in d.get('parts', [])] + [dtext.decode(), dfs_text.decode()]
        print(f'{name}: disk {ids[0]}, partitions {", ".join(ids[1:-2])}, boot partition {ids[-2]}, storage {ids[-1]}')
        check(d['ok'] and d['mbr'] == g['mbr'] and [(p[0], p[2], p[3]) for p in d['parts']] ==
              [(p[0], p[2], p[3]) for p in g['parts']],
              f'{name}: both copies of its GPT whole, their checksums right, the partitions of the image, and its '
              'protective MBR the image\'s')
        check(all(i not in seen for i in ids) and len(set(ids)) == len(ids),
              f'{name}: its disk, partitions, boot partition and storage have identifiers of their own (not the '
              f'image\'s{", nor those of another drive" if k else ""})')
        for i in ids:
            seen[i] = name
        if only_ids:
            continue
        dnamed = {t: [read_at(drive, at, len(t)) for at in named[t]] for t in named}
        check(all(x == dtext for x in dnamed[serial_text]) and all(x == dfs_text for x in dnamed[fs_text]),
              f'{name}: the {len(named[serial_text])} places where the image names its boot partition name the drive\'s, '
              f'and the {len(named[fs_text])} that name its storage, the drive\'s')
        good = []
        for at in where_supers:
            x = read_at(drive, at, 1024)
            good.append(x[0x68:0x78] == dsb[0x68:0x78] and crc32c(x[:0x3FC]) == struct.unpack_from('<I', x, 0x3FC)[0])
        check(good and all(good), f'{name}: each of the {len(where_supers)} superblocks of the storage has its UUID, its '
                                  'checksum right')
        allowed = d['ranges'] + [(system[0] + serial_at, 4)] + [(at, len(serial_text)) for at in named[serial_text]] + \
            [(at, len(fs_text)) for at in named[fs_text]] + [(at + 0x68, 16) for at in where_supers] + \
            [(at + 0x3FC, 4) for at in where_supers]
        other, n = 0, 0
        with opened(image) as a, opened(drive) as b:
            done = 0
            while done < size:
                pa, pb = a.read(min(CHUNK, size - done)), b.read(min(CHUNK, size - done))
                if pa != pb:
                    for i in range(0, len(pa), 4096):
                        if pa[i:i + 4096] == pb[i:i + 4096]:
                            continue
                        for k in range(i, min(i + 4096, len(pa))):
                            if k >= len(pb) or pa[k] != pb[k]:
                                n += 1
                                if not any(at <= done + k < at + length for at, length in allowed):
                                    other += 1
                done += len(pa)
        check(n > 0 and other == 0, f'{name}: {n} bytes differ from the image, all in the places of the identifiers '
                                    f'({other} elsewhere)')
    print('ALL PASSED' if not FAILS else f'FAILED: {len(FAILS)}')
    return 0 if not FAILS else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
