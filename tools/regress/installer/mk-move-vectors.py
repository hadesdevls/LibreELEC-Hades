#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# mk-move-vectors.py FOLDER: a made-up drive of LibreELEC Hades with a space for films, and what each move of it has to give, for the
# self-tests of the two installers, which have to write the same bytes from the same identifiers. Writes, in FOLDER, MoveVectors.cs
# (tools/hades-installer) and move-vectors.txt (the lines of LibreELEC-Hades-Installer.py). Nothing in it is a secret. The file
# system of its storage is made by mke2fs, and those of the result are checked with e2fsck and, where it is there, fsck.exfat; it also
# needs sgdisk. With CRYPTSETUP=<command of cryptsetup> the header of its encrypted storage is made again, with the options of hades-crypt
# (another one each time: its key is a new one that nobody has); without it, it stays as the installer for Linux has it, and so does the whole drive with KEEP=1
# (another mke2fs makes another one). The hashes are those of the installer for Linux (MovePlan); that the one for Windows gives them too is its self-test.
import base64
import gzip
import hashlib
import importlib.util
import os
import random
import shlex
import shutil
import struct
import subprocess
import sys
import uuid

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
INSTALLER = os.environ.get('INSTALLER') or os.path.join(HERE, '../../hades-installer-linux/LibreELEC-Hades-Installer.py')
MIB = 1 << 20


def installer():
    spec = importlib.util.spec_from_file_location('installer', INSTALLER)
    module = importlib.util.module_from_spec(spec)
    sys.modules['installer'] = module
    spec.loader.exec_module(module)
    return module


def run(*args, ok=(0,)):
    env = dict(os.environ, PATH='/usr/sbin:/sbin:' + os.environ['PATH'], E2FSPROGS_FAKE_TIME='1798000000', LC_ALL='C')
    r = subprocess.run(args, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    if r.returncode not in ok:
        sys.exit(f'{" ".join(args)}: {r.returncode}\n{r.stdout}')
    return r.stdout


def storage(folder, size, uid):
    '''The storage: two groups of blocks more than the first, one of them never used, the slot of the key and the secrets of the drive.'''
    tree, path = folder + '/tree', folder + '/storage.img'
    shutil.rmtree(tree, ignore_errors=True)
    for d in ('.hades-secureboot', '.kodi/userdata', '.config'):
        os.makedirs(f'{tree}/{d}')
    r = random.Random(7)
    files = {'.hades-secureboot/key': b'hades-secureboot-slot 1\n'.ljust(4096, b'\n'), '.hades-secureboot/drive': bytes([0xA5]) * 69632,
             '.kodi/userdata/guisettings.xml': b'<settings version="2"/>\n' * 90, '.config/name': b'Hades\n', 'xplease_resize_me': b'', 'large': b'film ' * 60000,
             'random': r.randbytes(900)}
    for name, data in files.items():
        with open(f'{tree}/{name}', 'wb') as f:
            f.write(data)
        os.utime(f'{tree}/{name}', (1798000000, 1798000000))
    if os.path.exists(path):
        os.unlink(path)
    run('mke2fs', '-q', '-F', '-t', 'ext4', '-b', '1024', '-g', '8192', '-N', '768', '-m', '0', '-J', 'size=1', '-U', uid, '-E', f'hash_seed={uid},root_owner=0:0', '-d', tree,
        path, f'{size >> 10}k')
    with open(path, 'rb') as f:
        return f.read()


def films(inst, start, size):
    '''The space for films, with two files: one in a row, and one in two stretches.'''
    data = bytearray(size)
    pieces, patches = inst.exfat_new(start, size, 0x0BADF00D)
    for at, x in patches:
        data[at:at + len(x)] = x
    s, e = inst.ExShape(size), inst.ExFat(lambda o, n: bytes(data[o:o + n]), size)
    bits, root = bytearray(e.bits), bytearray(e.dir[:96])
    free = sum(n for _, n in e.used) + 2

    def entry(name, first, length, row):
        b = bytearray(96)
        b[0], b[1], b[4], b[32], b[33], b[35], b[64] = 0x85, 2, 0x20, 0xC0, 3 if row else 1, len(name), 0xC1
        struct.pack_into('<III', b, 8, 0x5D960000, 0x5D960000, 0x5D960000)
        h = c = 0
        for x in name.upper().encode('utf-16-le'):
            h = ((h << 15 | h >> 1) + x) & 0xFFFF
        struct.pack_into('<H', b, 36, h)
        struct.pack_into('<QIIQ', b, 40, length, 0, first, length)
        b[66:66 + 2 * len(name)] = name.encode('utf-16-le')
        for i, x in enumerate(b):
            if i not in (2, 3):
                c = ((c << 15 | c >> 1) + x) & 0xFFFF
        struct.pack_into('<H', b, 2, c)
        return bytes(b)

    for name, text, clusters in (('Film.mkv', b'moving pictures ' * 1200, [free, free + 1, free + 2, free + 3, free + 4]),
                                 ('Song.flac', b'la ' * 2000, [free + 5, s.count + 1])):
        for i, c in enumerate(clusters):
            piece = text[i * s.cluster:(i + 1) * s.cluster]
            data[s.at(c):s.at(c) + len(piece)] = piece
            bits[(c - 2) // 8] |= 1 << (c - 2) % 8
            if name == 'Song.flac':
                struct.pack_into('<I', data, s.fat + 4 * c, (clusters[1:] + [0xFFFFFFFF])[i])
        root += entry(name, clusters[0], len(text), name == 'Film.mkv')
    data[s.at(e.root):s.at(e.root) + len(root)] = root
    data[s.at(e.bits_chain[0]):s.at(e.bits_chain[0]) + len(bits)] = bits
    return bytes(data)


def drive(inst, folder):
    '''(its pieces, its size, where its system and its storage are).'''
    fs = '11111111-2222-4333-8444-555555555555'
    menu, grub = inst._menus(fs)
    systems = f'search --no-floppy --fs-uuid --set=hades_storage {fs}\nmenuentry "Other" {{\n}}\n'.encode()
    # (KERNEL is in two stretches, with a cluster of a file that is gone after it)
    files = {'KERNEL': b'kernel ' * 9000, 'syslinux.cfg': menu, 'SYSTEM': b'system ' * 30000,
             'EFI': {'BOOT': {'bootx64.efi': b'grub ' * 900, 'grub.cfg': grub, 'hades-systems': {'menu.cfg': systems}}}, 'HADES-SB.CER': b'\x30\x82\x01\x00' + b'c' * 256}
    start, system, store, more = MIB, 3 * MIB, 20 * MIB, 4 * MIB
    parts = [(inst.DATA_TYPE, start, system, 'system', 4), (inst.LINUX_TYPE, start + system, store, 'storage', 0),
             (inst.DATA_TYPE, start + system + store, more, inst.FILMS_NAME, 0)]
    size = start + system + store + more + MIB
    entries = b''.join(inst.gpt_entry(k, uuid.UUID(int=0x1000 + i), a, n, name, flags) for i, (k, a, n, name, flags) in enumerate(parts))
    head, tail, tail_at = inst.gpt_whole(size, uuid.UUID(int=0xD15C), entries, b'\xeb\x63\x90' + b'boot ' * 80)
    pieces = [(0, head), (tail_at, tail), (parts[1][1], storage(folder, store, fs)), (parts[2][1], films(inst, parts[2][1], more))]
    pieces += [(start + at, x) for at, x in inst._fat_pieces(files, system, 1)]
    return pieces, size


def packed(pieces, size):
    '''The drive: for each stretch of sectors with something in it, where it is and how many (two numbers of 32 bits) and its bytes.'''
    whole = bytearray(size)
    for at, x in pieces:
        whole[at:at + len(x)] = x
    out, first = [], None
    for k in range(size // 512 + 1):
        there = k < size // 512 and any(whole[k * 512:(k + 1) * 512])
        if there and first is None:
            first = k
        elif not there and first is not None:
            out.append(struct.pack('<II', first, k - first) + whole[first * 512:k * 512])
            first = None
    return bytes(whole), gzip.compress(b''.join(out), 9, mtime=0)


def locked(inst, folder):
    '''The start of an encrypted storage: its two headers, gzip.'''
    if not os.environ.get('CRYPTSETUP'):
        return base64.b64decode(inst.LOCKED_TEST_HEAD)
    path = folder + '/locked.img'
    with open(path, 'wb') as f:
        f.truncate(20 * MIB)
    with open(folder + '/locked.key', 'w') as f:
        f.write('nothing that is secret')
    run(*shlex.split(os.environ['CRYPTSETUP']), 'luksFormat', '-q', '--type', 'luks2', '--cipher', 'aes-xts-plain64', '--key-size', '512', '--sector-size', '4096',
        '--luks2-metadata-size', '64k', '--luks2-keyslots-size', '3968k', '--pbkdf', 'pbkdf2', '--pbkdf-force-iterations', '1000',
        '--uuid', '11111111-2222-4333-8444-555555555555', '--key-file', folder + '/locked.key', path)
    with open(path, 'rb') as f:
        return gzip.compress(f.read(128 << 10), 9, mtime=0)


def main():
    folder = os.path.abspath(sys.argv[1])
    os.makedirs(folder, exist_ok=True)
    inst = installer()
    if os.environ.get('KEEP'):
        data = base64.b64decode(inst.MOVE_TEST_DRIVE)
    else:
        whole, data = packed(*drive(inst, folder))
        with open(folder + '/from.img', 'wb') as f:
            f.write(whole)
        print(run('sgdisk', '-v', '-p', folder + '/from.img'))
    text = base64.b64encode(data).decode()
    inst.LOCKED_TEST_HEAD = head = base64.b64encode(locked(inst, folder)).decode()
    said = {}
    for name, (size, inside, no_films, shut) in inst.MOVE_TESTS.items():
        read, found = inst.move_test_drive(data, no_films, shut)
        path = f'{folder}/{name}.img'
        said[name] = inst.move_test_digest(read, found, size, inside, path)
        print(name, said[name], run('sgdisk', '-v', '-p', path))
        gpt = inst.read_gpt(inst.disk_reader(path)[1])
        with open(path, 'rb') as f:
            f.seek(gpt[1][1])
            with open(folder + '/fs.img', 'wb') as g:
                g.write(f.read(20 * MIB))
            if not shut:
                print(run('e2fsck', '-fn', folder + '/fs.img'))
            elif os.environ.get('CRYPTSETUP'):
                print(run(*shlex.split(os.environ['CRYPTSETUP']), 'luksDump', folder + '/fs.img'))
                # (where its key is: after the headers, that the tests have)
                with open(folder + '/locked.img', 'rb') as a, open(folder + '/fs.img', 'r+b') as b:
                    a.seek(128 << 10)
                    b.seek(128 << 10)
                    b.write(a.read((4 << 20) - (128 << 10)))
                run(*shlex.split(os.environ['CRYPTSETUP']), 'open', '--test-passphrase', '--key-file', folder + '/locked.key', folder + '/fs.img')
            if len(gpt) > 2 and os.environ.get('FSCK_EXFAT'):
                f.seek(gpt[2][1])
                with open(folder + '/films.img', 'wb') as g:
                    g.write(f.read(gpt[2][2]))
                print(run(os.environ['FSCK_EXFAT'], '-n', folder + '/films.img'))
    films_said = {x: inst.films_test_digest(*x) for x in inst.FILMS_TESTS}
    lines, heads = ([x[i:i + 120] for i in range(0, len(x), 120)] for x in (text, head))
    with open(folder + '/MoveVectors.cs', 'w', encoding='utf-8', newline='\n') as f:
        f.write('// LibreELEC Hades installer for Windows: a made-up drive of LibreELEC Hades with a space for films, and what each move of it has to give\n'
                '// (tests only). Written by tools/regress/installer/mk-move-vectors.py from the installer for Linux; nothing in it is a secret.\n'
                '// SPDX-License-Identifier: GPL-2.0-or-later\n\nnamespace Hades.Installer\n{\n    static class MoveVectors\n    {\n'
                '        // name, size of the other disk, inside the PC, without the space for films, its storage encrypted, the digest of what it gets\n'
                '        public static readonly object[][] Moves =\n        {\n' +
                ',\n'.join(f'            new object[] {{ "{n}", {s}L, {str(i).lower()}, {str(w).lower()}, {str(k).lower()}, "{said[n]}" }}'
                           for n, (s, i, w, k) in inst.MOVE_TESTS.items()) + '\n        };\n\n'
                '        // a space for films as it is made: where it starts, its size, the digest of what it has\n'
                '        public static readonly object[][] Films =\n        {\n' +
                ',\n'.join(f'            new object[] {{ {a}L, {n}L, "{x}" }}' for (a, n), x in films_said.items()) + '\n        };\n\n'
                '        // the start of its storage, when it is encrypted: the two headers of a LUKS2 of cryptsetup\n'
                '        public const string Locked =\n            ' + ' +\n            '.join(f'"{x}"' for x in heads) + ';\n\n'
                '        public const string Drive =\n            ' + ' +\n            '.join(f'"{x}"' for x in lines) + ';\n    }\n}\n')
    with open(folder + '/move-vectors.txt', 'w', encoding='utf-8', newline='\n') as f:
        f.write('MOVE_TEST_DRIVE = (\n' + '\n'.join(f"    '{x}'" for x in lines) + ')\n')
        f.write('LOCKED_TEST_HEAD = (\n' + '\n'.join(f"    '{x}'" for x in heads) + ')\n')
        f.write('MOVE_TEST_DIGESTS = {' + ',\n                     '.join(f"'{n}': '{x}'" for n, x in said.items()) + '}\n')
        f.write('FILMS_TEST_DIGESTS = [' + ',\n                      '.join(f"'{x}'" for x in films_said.values()) + ']\n')
    print(len(text), 'characters')


if __name__ == '__main__':
    main()
