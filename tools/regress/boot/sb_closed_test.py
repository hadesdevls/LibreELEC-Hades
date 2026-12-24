#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""sb_closed_test.py <hades-sb-sign> <work folder> <a kernel of this system>

(3.0) Whether the kernel of another build says that it stays closed with Secure Boot (hades-sb-sign closed), which the
question before that build is signed tells a person: kernels made here, as arch/x86/boot makes them (the header of the
boot protocol, and the kernel packed after it), and the one of this system. Exit status 0 only where the kernel that it
unpacks has the words of the lockdown and those of the lockdown by Secure Boot; 1, with a reason, for all else: without
them, with one of the two alone, with them out of what it unpacks, cut off, packed in a way that is not known, no kernel.
One that unpacks to more than any kernel is given up, with the memory of a small computer. Nothing of a kernel is run.
Then each of the mutations of the program (MUTANTS) must fail a check. The last line: ALL PASSED, or N FAILED."""
import bz2
import gzip
import lzma
import os
import resource
import struct
import subprocess
import sys
from compression import zstd

PROGRAM, WORK, REAL = sys.argv[1:4]
LOCK, BOOT, CONFIG = b'see man kernel_lockdown.7', b'EFI Secure Boot mode\0', b'Kernel configuration\0'
PIECE = 4 << 20
PACK = {'gzip': lambda d: gzip.compress(d, 1), 'xz': lambda d: lzma.compress(d, preset=0), 'zstd': zstd.compress, 'bzip2': lambda d: bz2.compress(d, 1)}


def image(packed, length=None):
    """a bzImage: its boot sector and one more (setup_sects), then what it unpacks, 0x100 bytes into the rest"""
    d = bytearray(0x500)
    d[0x1F1] = 1
    d[0x202:0x206] = b'HdrS'
    struct.pack_into('<H', d, 0x206, 0x20F)
    struct.pack_into('<II', d, 0x248, 0x100, len(packed) if length is None else length)
    return bytes(d) + packed


def body(*words, at=9 << 20):
    d = bytearray(b'\x90' * (16 << 20))
    for w in words:
        d[at:at + len(w)] = w
        at += 1 << 20
    return bytes(d)


def limits():
    resource.setrlimit(resource.RLIMIT_AS, (1 << 30, 1 << 30))


def endless():
    """what unpacks to more than any kernel, and has the words after that: it is given up before them"""
    c, zeros = zstd.ZstdCompressor(), bytes(64 << 20)
    return b''.join([c.compress(zeros) for _ in range(16)] + [c.compress(LOCK + BOOT), c.flush()])


def cases():
    both = body(LOCK, BOOT)
    for how, pack in PACK.items():
        yield f'{how}: closed', image(pack(both)), 0
        yield f'{how}: it says nothing of it', image(pack(body())), 1
    xz = PACK['xz']
    yield 'by the option of the kernel that locks it down (CONFIG_LOCK_DOWN_KERNEL_FORCE_*)', image(xz(body(LOCK, CONFIG))), 0
    yield 'the lockdown, and nothing that turns it on with Secure Boot', image(xz(body(LOCK))), 1
    yield 'Secure Boot, and no lockdown', image(xz(body(BOOT))), 1
    yield 'the words across two of the pieces that are read', image(xz(body(LOCK, at=2 * PIECE - 9)[:12 << 20] + body(BOOT, at=PIECE - 7))), 0
    yield 'the words out of what it unpacks', image(xz(body())) + LOCK + BOOT, 1
    whole = image(xz(both))
    yield 'cut off', whole[:len(whole) // 3], 1
    yield 'packed in a way that is not known (LZ4)', image(b'\x02\x21\x4c\x18' + both[:1 << 20]), 1
    yield 'its length says more than it has', image(xz(both), 0xFFFFFFFF), 0
    yield 'an old boot protocol', whole[:0x206] + b'\x07\x02' + whole[0x208:], 1
    yield 'no kernel: an EFI program', b'MZ' + bytes(0x3A) + b'\x80\0\0\0' + bytes(0x40) + b'PE\0\0' + LOCK + BOOT, 1
    yield 'nothing', b'', 1
    yield 'one that unpacks to more than any kernel', image(endless()), 1


def run(source, name, checks):
    prog = os.path.join(WORK, name)
    with open(prog, 'w', encoding='utf-8') as f:
        f.write(source)
    for what, path, want in checks:
        try:
            r = subprocess.run([sys.executable, '-I', '-B', prog, 'closed', '--in', path], capture_output=True, text=True, timeout=60, preexec_fn=limits)
            got, said = r.returncode, r.stdout.strip()
        except subprocess.TimeoutExpired:
            got, said = 'nothing in 60 s', ''
        good = got == want and said.startswith(path + ': ') and '\n' not in said
        yield what, good, f'{got} {said[len(path) + 2:][:120]}'


MUTANTS = (
    ('X1', 'words across two pieces are missed', '            end = piece[-64:]\n', '            end = b""\n'),
    ('X2', 'one of the two is enough', '    if LOCKDOWN in found and len(found) > 1:\n', '    if found:\n'),
    ('X3', 'it unpacks as much as there is', 'not d.eof and n < KERNEL_MAX:', 'not d.eof:'),
    ('X4', 'what cannot be read is closed', '(a["in"], e))\n        return 1\n', '(a["in"], e))\n        return 0\n'),
    ('X5', 'the words anywhere in the file', '        for piece in unpacked_kernel(data):\n', '        for piece in [data]:\n'),
)


if __name__ == '__main__':
    os.makedirs(WORK, exist_ok=True)
    made = []
    for n, (what, data, want) in enumerate(cases()):
        path = os.path.join(WORK, f'k{n}')
        with open(path, 'wb') as f:
            f.write(data)
        made.append((what, path, want))
    made.append(('the kernel of this system', REAL, 0))
    source = open(PROGRAM, encoding='utf-8').read()
    bad = 0
    for what, good, got in run(source, 'program', made):
        print(f'{"ok  " if good else "FAIL"} {what}: {got}', flush=True)
        bad += not good
    for name, words, old, new in MUTANTS:
        caught = source.count(old) == 1 and next((what for what, good, got in run(source.replace(old, new), name, made) if not good), None)
        print(f'mutation {name} caught ({words}): {caught}' if caught else f'MUTATION {name} not caught ({words})', flush=True)
        bad += not caught
    print(f'{bad} FAILED' if bad else 'ALL PASSED')
    sys.exit(1 if bad else 0)
