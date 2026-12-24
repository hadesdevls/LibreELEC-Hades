#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What tools/hades-raid-info/hades-raid-info.py reads of a disk and what it writes down of it, on files made here: disks
with a RAID description made up for the test between things that must not come out (names, a serial number, a document, the
file names of a Windows file system). Every read and every open of the program is seen: it opens to read only, and reads
nothing but the three areas that it says. No disk of this PC is opened.

usage: raid_info_test.py <hades-raid-info.py> <work folder>
"""
import importlib.util
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import traceback
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
PROGRAM, WORK = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
S = 512
SECTORS = 160000
SECRETS = ('S6PNNX0T123456', 'Family photos', 'passport-scan.pdf', 'holiday in Rome', 'MyRaidVolume')
failed = 0


def say(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += 0 if ok else 1


def disk(member):
    rnd = random.Random(member)
    b = bytearray(SECTORS * S)
    if member == 0:
        # the start of the volume: a GPT made for a larger disk, with a named partition
        b[510:512] = b'\x55\xaa'
        b[S:S + 8] = b'EFI PART'
        struct.pack_into('<QQQQ', b, S + 24, 1, 2 * (SECTORS - 4096) - 1, 34, 2 * (SECTORS - 4096) - 34)
        struct.pack_into('<II', b, S + 80, 128, 128)
        b[2 * S:2 * S + 32] = rnd.randbytes(32)
        b[2 * S + 56:2 * S + 56 + 26] = 'Family photos'.encode('utf-16-le')
    # files between the areas that are read, and into the last one: a document, noise, and file names as NTFS writes them
    b[5000 * S:5010 * S] = b'ZQXJ holiday in Rome ' * 243 + bytes(17)
    b[4000 * S:4001 * S] = rnd.randbytes(S)
    # another made up at 10 MiB, with things that must not come out in it, and a document after it
    e = bytearray(S)
    e[:8] = b'TESTTEN!'
    struct.pack_into('<IIQ', e, 16, 7, member, 0x0102030405060708)
    e[64:64 + 34] = 'passport-scan.pdf'.encode('utf-16-le')
    e[110:124] = b'S6PNNX0T123456'
    b[20480 * S:20481 * S] = e
    b[20490 * S:20500 * S] = b'ZQXJ holiday in Rome ' * 243 + bytes(17)
    # and one just before and one just after what is read, which stay unread
    for at in (16383, 24576):
        b[at * S:at * S + 8] = b'OUTSIDE!'
    at = (SECTORS - 5000) * S
    b[at:at + 40 * S] = rnd.randbytes(40 * S)
    b[at + 40 * S:at + 41 * S] = (b'holiday in Rome, all of it. ' * 19)[:S]
    names = bytearray(S)
    names[:5] = b'FILE0'
    names[0xF2:0xF2 + 34] = 'passport-scan.pdf'.encode('utf-16-le')
    b[at + 42 * S:at + 43 * S] = names
    # the description of the RAID, made up: a mark, numbers, the name of the volume and the serial number of the disk
    d = bytearray(S)
    d[:8] = b'TESTRAID'
    struct.pack_into('<IIIQQ', d, 16, 2, member, 256, 2048, SECTORS - 4096)
    d[64:76] = b'MyRaidVolume'
    d[96:110] = b'S6PNNX0T123456'
    b[(SECTORS - 3) * S:(SECTORS - 2) * S] = d
    return bytes(b)


def sparse(path, data):
    with open(path, 'wb') as f:
        for at in range(0, len(data), 1 << 20):
            piece = data[at:at + (1 << 20)]
            if any(piece):
                f.seek(at)
                f.write(piece)
        f.truncate(len(data))


RAW = [disk(0), disk(1)]


def program(path):
    spec = importlib.util.spec_from_file_location('raid_info', path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def run(m, args, folder):
    """what main says and returns, with every open and read of it"""
    opens, reads, said = [], [], []
    real_open, real_pread = os.open, os.pread

    def see_open(p, flags, *a, **k):
        opens.append((p, flags))
        return real_open(p, flags, *a, **k)

    def see_pread(fd, n, at):
        reads.append((at, n))
        return real_pread(fd, n, at)

    here = os.getcwd()
    os.open, os.pread = see_open, see_pread
    m.print = lambda *a: said.append(' '.join(map(str, a)))
    try:
        os.chdir(folder)
        rc = m.main(args)
    finally:
        os.chdir(here)
        os.open, os.pread = real_open, real_pread
    return rc, '\n'.join(said), opens, reads


class Found(Exception):
    """A check that failed, in a mutation: the first one is enough."""


def everything(path, quiet=False):
    def ok(good, what):
        if not good and quiet:
            raise Found(what)
        if not quiet:
            say(bool(good), what)

    m = program(path)
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    paths = [os.path.join(WORK, f'disk{i}') for i in (0, 1)]
    for p, r in zip(paths, RAW):
        sparse(p, r)
    old = os.umask(0)
    rc, said, opens, reads = run(m, paths, WORK)
    os.umask(old)
    out = os.path.join(WORK, 'hades-raid-info.txt')
    text = open(out, encoding='utf-8').read() if os.path.exists(out) else ''
    ok(rc == 0 and text and [open(p, 'rb').read() for p in paths] == RAW, 'two disks are read, and are the same afterwards')
    ok(all(f & 3 == os.O_RDONLY for p, f in opens if p in paths) and [p for p, f in opens if f & 3 != os.O_RDONLY] == ['hades-raid-info.txt'] and
       sum(p in paths for p, _ in opens) == 2, 'the disks are opened to be read only; the one file that is written is the text')
    ok(reads and all(at + n <= 2048 * S or (at >= 16384 * S and at + n <= 24576 * S) or at >= (SECTORS - 131072) * S for at, n in reads),
       'nothing is read but the first 2048 sectors, those from 8 to 12 MiB and the last 131072')
    ok(os.path.exists(out) and os.stat(out).st_mode & 0o777 == 0o600, 'only who runs it can read the text file')
    low = text.lower()
    hexed = [w.encode().hex(' ') for w in SECRETS] + [' '.join(f'{c:02x}' for c in w.encode('utf-16-le')) for w in SECRETS]
    ok(not any(w.lower() in low for w in SECRETS) and not any(h in low for h in hexed) and
       not any(h[:11] in low for h in hexed if h[:11] != '46 61 6d 69'), 'no name, serial number, file name or text of the disks comes out, not even as bytes')
    ok('54 45 53 54 52 41 49 44' in low and '02 00 00 00 00 00 00 00 00 01 00 00 00 08' in low and '02 00 00 00 01 00 00 00 00 01 00 00 00 08' in low,
       'the mark and the numbers of the description are there, for both disks')
    ok(low.count('54 45 53 54 54 45 4e 21') == 2 and '07 00 00 00 01 00 00 00 08 07 06 05 04 03 02 01' in low and '10.000 MiB from the start (sector 20480)' in text and
       '4f 55 54 53 49 44 45' not in low, 'and those of the one at 10 MiB; nothing of what is beside the part that is read there')
    ok('3 sectors from the end' in text and f'made for a disk of {2 * (SECTORS - 4096)} sectors' in text and '1 in use' in text and
       'larger or smaller than this disk' in text, 'where it is, and that the partition table is of a larger disk')
    ok('a known form' not in text, 'no known form is said where there is none')
    ok(os.path.basename(paths[0]) not in text and 'serial' not in low, 'nor the path of the disk')
    rc, said, _, _ = run(m, paths, WORK)
    ok(rc == 1 and 'already' in said and open(out, encoding='utf-8').read() == text, 'a text that is there already is not replaced')
    os.remove(out)
    os.symlink(os.path.join(WORK, 'elsewhere'), out)
    rc, said, _, _ = run(m, paths, WORK)
    ok(rc == 1 and not os.path.exists(os.path.join(WORK, 'elsewhere')), 'nor is a link followed')
    os.remove(out)

    # the known forms, and what is not a disk
    with open(paths[1], 'r+b') as f:
        f.seek((SECTORS - 1) * S)
        f.write(b'\xde\x11\xde\x11')
    rc, _, _, _ = run(m, paths[1:], WORK)
    ok(rc == 0 and 'known form: DDF' in open(out, encoding='utf-8').read(), 'a DDF is said by its name')
    os.remove(out)
    open(os.path.join(WORK, 'small'), 'wb').write(bytes(1000))
    os.mkfifo(os.path.join(WORK, 'pipe'))
    good = [run(m, [os.path.join(WORK, x)], WORK) for x in ('small', 'pipe', 'nothing')] + [run(m, ['--write'], WORK), run(m, [WORK], WORK)]
    ok(all(r[0] in (1, 2) for r in good) and not os.path.exists(out), 'a file that is too small, a pipe, a folder, nothing or an option: said, and nothing is written')
    full = [m.kind(bytes(S)), m.kind(b'\xff' * S), m.kind(random.Random(1).randbytes(S)), m.kind(b'words and more words ' * 25)]
    ok(full == ['empty', 'empty', 'data', 'data'], 'what is empty and what are files')

    # the controllers, on a /sys of files
    sys_root = os.path.join(WORK, 'sys')
    for address, cls, ids, driver in (('0000:02:00.1', '0x010401', '43bd', None), ('0000:03:00.0', '0x010601', '43eb', 'ahci'), ('0000:04:00.0', '0x010400', '7905', 'ahci')):
        d = os.path.join(sys_root, 'bus/pci/devices', address)
        os.makedirs(d)
        for k, v in (('class', cls), ('vendor', '0x1022'), ('device', '0x' + ids)):
            open(os.path.join(d, k), 'w').write(v + '\n')
        if driver:
            os.makedirs(os.path.join(sys_root, 'bus/pci/drivers', driver), exist_ok=True)
            os.symlink(os.path.join(sys_root, 'bus/pci/drivers', driver), os.path.join(d, 'driver'))
    lines, unseen = m.show_pc(sys_root)
    ok(unseen and len(lines) == 3 and '1022:43bd  class 010401  no driver' in lines[1] and '1022:7905  class 010400  driver ahci' in lines[2],
       'the controller without a driver is said, and one that is not RAID is not')
    d = os.path.join(sys_root, 'bus/pci/devices/0000:02:00.1')
    os.symlink(os.path.join(sys_root, 'bus/pci/drivers/ahci'), os.path.join(d, 'driver'))
    lines, unseen = m.show_pc(sys_root)
    ok(not unseen, 'nothing is missing where each controller has its driver')
    open(os.path.join(d, 'hades_raid_disks'), 'w').write('ata7.00 hidden other-size 500107862016 Samsung SSD 860\nata8.00 shown own 1000204886016 WDC WD10\n')
    lines, unseen = m.show_pc(sys_root)
    ok(unseen and lines[2] == '    left alone (other-size): Samsung SSD 860, 500.1 GB' and lines[3] == '    shown (own): WDC WD10, 1.00 TB',
       'what LibreELEC Hades leaves alone is said, by the model')

    # disks that are so small that the end begins before 12 MiB, or before 8: read once, and inside
    for sectors in (131072 + 20000, 131072 + 5000, 131072, 2048):
        asked = []

        def small(at, n):
            asked.append((at, n))
            return bytes(n)
        m.look(small, sectors, 'x')
        spans = sorted((at, at + n) for at, n in asked if n)
        ok(all(a[1] <= b[0] for a, b in zip(spans, spans[1:])) and spans[-1][1] <= sectors * S, f'a disk of {sectors} sectors is read inside, and nothing twice')


MUTATIONS = (
    ('texts are not covered', "'..' if hidden[at + k] and at + k >= 8 else", "'..' if False else"),
    ('texts of Windows are not covered', 'for step in (1, 2):', 'for step in (1,):'),
    ('the disks are opened to be written', 'os.O_RDONLY | os.O_CLOEXEC | os.O_NONBLOCK', 'os.O_RDWR | os.O_CLOEXEC | os.O_NONBLOCK'),
    ('more of the disk is read', 'HEAD, TAIL = 2048, 131072', 'HEAD, TAIL = 4096, 131072'),
    ('more is read around 10 MiB', 'MIDDLE = 16384, 24576', 'MIDDLE = 16383, 24577'),
    ('the part around 10 MiB is not described', "    lines += [f'  the {count} sectors nearest to 10 MiB", "    bytes_of = []\n    lines += [f'  the {count} sectors nearest to 10 MiB"),
    ('the disks left alone are not said', "'left alone') + f' ({x[2]})", "'shown') + f' ({x[2]})"),
    ('sectors of files come out', "        return 'description'\n    return 'data'", "        return 'description'\n    return 'description'"),
    ('anybody can read the text', '0o600', '0o644'),
    ('a text that is there is replaced', 'os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW', 'os.O_CREAT | os.O_TRUNC'),
)


def mutant(path):
    """One mutation, in a process of its own: the first check that fails, or GOOD."""
    try:
        everything(path, quiet=True)
    except Found as e:
        return 'BAD ' + str(e)
    except Exception as e:  # noqa: BLE001
        # a program that stops where it should not is caught too; a fault of this test is not
        if not any(f.filename == path for f in traceback.extract_tb(e.__traceback__)):
            raise
        return f'BAD {type(e).__name__}: {e}'
    return 'GOOD'


def main():
    everything(PROGRAM)
    source = open(PROGRAM, encoding='utf-8').read()
    jobs = []
    for i, (what, a, b) in enumerate(MUTATIONS, 1):
        if source.count(a) != 1:
            say(False, f'mutation R{i} does not apply ({source.count(a)} times): {what}')
            continue
        p = WORK + f'-mutation-R{i}.py'
        with open(p, 'w', encoding='utf-8') as f:
            f.write(source.replace(a, b))
        jobs.append((i, what, p))
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        runs = list(pool.map(lambda j: subprocess.run([sys.executable, '-IB', os.path.abspath(__file__), j[2], j[2] + '.work', 'mutant'],
                                                      capture_output=True, text=True), jobs))
    for (i, what, p), r in zip(jobs, runs):
        os.remove(p)
        shutil.rmtree(p + '.work', ignore_errors=True)
        out = r.stdout.strip().split('\n')[-1]
        bad = r.returncode == 0 and out.startswith('BAD ')
        say(bad, f'mutation R{i} ' + (f'caught: {what} -> {out[4:94]}' if bad else f'NOT CAUGHT: {what} ({out[:80]}{r.stderr.strip()[-200:]})'))
    shutil.rmtree(WORK, ignore_errors=True)
    print('ALL PASSED' if not failed else f'{failed} FAILED')
    sys.exit(1 if failed else 0)


if sys.argv[3:] == ['mutant']:
    print(mutant(PROGRAM))
else:
    main()
