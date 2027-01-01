#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
'''phone_key_test.py: the code for one phone that the installer for Linux leaves in a drive (phone-code), against what others make
and read; and the note that asks Hades for the version before (go-back).

  phone_key_test.py <folder>   the tests, with an empty folder of its own:
      - the QR code of each text of qr_texts, module by module, against what the encoder of Kodi gave (Codes of KeyVectors.cs)
      - what it writes on the partitions of KeyVectors.cs, against Steps, which the self-test of the installer for Windows holds to
        as well: the two write the same bytes in the same order; and so the note of go-back, against BackSteps of BackTests.cs
      - each of those partitions, once written: fsck.fat finds nothing, mcopy gives every other file as it was, and
        hades_key_code() of the init of the image, run by the busybox of the image, finds the same letters in the file; and in
        the files made by hand, what the installer finds in them. With the programs of the build tree of REGRESS_LE_BUILD; NOT-RUN
        without it (exit 77)
  phone_key_test.py --texts           the texts of qr_texts in hexadecimal, for mk-key-vectors.sh
  phone_key_test.py --steps A B       Steps, for mk-key-vectors.sh: A and B are the partitions
'''
import base64
import gzip
import hashlib
import importlib.util
import os
import re
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..')
INSTALLER = os.environ.get('INSTALLER') or os.path.join(TOOLS, 'hades-installer-linux', 'LibreELEC-Hades-Installer.py')
VECTORS = os.path.join(TOOLS, 'hades-installer', 'KeyVectors.cs')
BACK_STEPS = os.path.join(TOOLS, 'hades-installer', 'BackTests.cs')
INIT = os.path.join(TOOLS, '..', 'packages', 'sysutils', 'busybox', 'scripts', 'init')
FIRST, SECOND = 'Lib-reELEC_Hades012345', 'zYxWvUtSrQpOnMlKjIhGfE'  # (codes made up)
NOW = time.struct_time((2026, 12, 22, 5, 6, 7, 1, 356, 0))
failures = 0


def check(what, good):
    global failures
    failures += not good
    print(('ok:   ' if good else 'FAIL: ') + what, flush=True)


def installer():
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location('installer', INSTALLER)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def qr_texts(room):
    '''The texts whose codes are compared: addresses as the installer makes them, with names of the system short and long; none;
    and noise that fills each version, room(version) bytes: byte after byte, the high one of x = x * 1664525 + 1013904223, a number
    of 32 bits that starts at the version.'''
    out = [f'http://{name}.local:8421/#{FIRST}'.encode() for name in ('libreelec', 'tv', 'a' * 63)] + [b'']
    for version in range(1, 26):
        x, text = version, bytearray()
        while len(text) < room(version):
            x = (x * 1664525 + 1013904223) & 0xFFFFFFFF
            text.append(x >> 24)
        out.append(bytes(text))
    return out


def cases(m, boot, used):
    '''(what it is, the partition before, the steps, the partition after, the code that it has then) of each case.'''
    def run(before, letters, only=None):
        steps = m.KeyChange(lambda o, n: bytes(before[o:o + n]), len(before), letters, NOW).steps
        after = bytearray(before)
        for at, data in steps[:only]:
            after[at:at + len(data)] = data
        return steps, bytes(after)

    out = []
    for what, before, letters in (('a drive with no code', boot, FIRST), ('another one in its place', None, SECOND), ('taken off', None, None),
                                  ('files made by hand', used, SECOND), ('... taken off', used, None)):
        before = out[-1][3] if before is None else before
        steps, after = run(before, letters)
        out.append((what, before, steps, after, letters))
    cut = run(boot, FIRST, 2)[1]  # (its data and the second FAT)
    steps, after = run(cut, SECOND)
    out.append(('after one that was cut short', cut, steps, after, SECOND))
    return out


def by_hand(m, before, full=False):
    '''A partition with what somebody made by hand to ask for the version before, as BackByHand of BackTests.cs makes it: a file with a
    long name, an empty one and an empty folder; full: a folder with something in it, which asks for nothing.'''
    fat, p = m.Fat16(lambda o, n: bytes(before[o:o + n]), len(before)), bytearray(before)
    at, free = fat.root_at, [2]
    while p[at]:
        at += 32

    def entry(name, short, first, size, folder=False):
        nonlocal at
        e = bytearray(m._long_name(name, short) if name else short.encode() + bytes(21))
        e[-21], e[-6:] = 0x10 if folder else 0x20, struct.pack('<HI', first, size)
        p[at:at + len(e)] = e
        at += len(e)

    def cluster():
        while p[fat.fat_at + 2 * free[0]] or p[fat.fat_at + 2 * free[0] + 1]:
            free[0] += 1
        for copy in range(2):
            where = fat.fat_at + copy * fat.fat_sectors * m.SECTOR + 2 * free[0]
            p[where:where + 2] = b'\xff\xff'
        return free[0]

    if not full:
        first = cluster()
        where = fat.cluster_at(first)
        p[where:where + 15] = b'go back, please'
        entry('go-back please.txt.txt', 'GO-BAC~1TXT', first, 15)
        entry(None, 'GO-BACK    ', 0, 0)
    first = cluster()
    where = fat.cluster_at(first)
    for i, name in enumerate((b'.          ', b'..         ') + ((b'HOMEWORKTXT',) if full else ())):
        p[where + 32 * i:where + 32 * i + 12] = name + (b' ' if i == 2 else b'\x10')
    p[where + 26:where + 28] = struct.pack('<H', first)  # ("." is the folder itself)
    entry(*(('Go-Back to school', 'GO-BAC~3   ') if full else ('Go-back', 'GO-BAC~2   ')), first, 0, True)
    return bytes(p)


def back_cases(m, boot, used):
    '''As cases(), of the note that asks for the version before; and at the end whether it asks for it.'''
    out = []
    for what, before, put in (('the note goes in', boot, True), ('... next to a folder of somebody', by_hand(m, used, True), True), ('... taken off', None, False),
                              ('those that somebody made by hand, taken off', by_hand(m, used), False)):
        before = out[0][3] if before is None else before
        steps = m.KeyChange.go_back(lambda o, n: bytes(before[o:o + n]), len(before), put, NOW).steps
        after = bytearray(before)
        for at, data in steps:
            after[at:at + len(data)] = data
        out.append((what, before, steps, bytes(after), put))
    return out


def steps_said(steps):
    '''How many steps, and the SHA-256 of them: of each, where it goes (8 bytes, the low one first) and its bytes.'''
    return f'{len(steps)} ' + hashlib.sha256(b''.join(struct.pack('<Q', at) + data for at, data in steps)).hexdigest()


def main(folder):
    m = installer()
    with open(VECTORS, encoding='utf-8') as f:
        said = dict(re.findall(r'public const string (\w+) = "([^"]*)";', f.read()))
    vectors = {k: gzip.decompress(base64.b64decode(v)) for k, v in said.items() if k != 'Steps'}

    def room(v):
        return m.qr_room(v) - (2 if v < 10 else 3)

    codes, at, wrong, masks = vectors['Codes'], 0, [], set()
    texts = qr_texts(room)
    for text in texts:
        rows = m.qr_code(text)
        bits = ''.join(str(v) for row in rows for v in row)
        n = -(-len(bits) // 8)
        kodi = ''.join(f'{b:08b}' for b in codes[at:at + n])[:len(bits)]
        at += n
        differ = sum(a != b for a, b in zip(bits, kodi)) + abs(len(bits) - len(kodi))
        if differ:
            wrong.append(f'{len(text)} bytes: {differ} modules')
        masks.add(rows[8][2:5])  # (the three bits of the mask, in the format)
    check(f'qr: the {len(texts)} codes, of versions 1 to 25, are those of Kodi, module by module' + (f'; NOT: {wrong}' if wrong else ''),
          not wrong and at == len(codes))
    check(f'qr: ... with {len(masks)} of the 8 masks among them', len(masks) >= 6)
    check('qr: a text that does not fit has no code', m.qr_code(bytes(room(25) + 1)) is None)

    all_cases = cases(m, vectors['Boot'], vectors['BootUsed'])
    now = '|'.join(steps_said(c[2]) for c in all_cases)
    check(f'fat: what it writes in each of the {len(all_cases)} cases is what the installer for Windows writes', now == said['Steps'])
    back = back_cases(m, vectors['Boot'], vectors['BootUsed'])
    with open(BACK_STEPS, encoding='utf-8') as f:
        theirs = ''.join(re.findall(r'"([^"]*)"', re.search(r'const string BackSteps = ([^;]*);', f.read()).group(1)))
    now = '|'.join(steps_said(c[2]) for c in back)
    check(f'fat: ... and in the {len(back)} of the note that asks for the version before' + ('' if now == theirs else f': {now}'), now == theirs)

    build = os.environ.get('REGRESS_LE_BUILD')
    if not build:
        print('NOT-RUN: REGRESS_LE_BUILD is not set: the partitions were not read by other programs')
        return 1 if failures else 77
    packages = os.path.join(build, 'install_pkg')
    name = sorted(x for x in os.listdir(packages) if x.startswith('busybox-'))[-1]
    tools, busybox = os.path.join(build, 'toolchain'), os.path.join(packages, name, 'usr', 'bin', 'busybox')
    with open(INIT, encoding='utf-8') as f:
        found = re.search(r'^hades_key_code\(\) \{\n.*?^\}\n', f.read(), re.M | re.S)
    check('init: its hades_key_code is there', found is not None)
    script = os.path.join(folder, 'code.sh')
    with open(script, 'w', encoding='utf-8') as f:
        f.write(''.join(f'{a}() {{ "{busybox}" {a} "$@"; }}\n' for a in ('dd', 'tr', 'sed', 'head', 'awk')) + found.group(0) +
                'hades_key_code "$1"\n')

    def of_init(path):
        # (the init has no language: the bytes of a file are letters one by one)
        r = subprocess.run([busybox, 'sh', script, path], stdout=subprocess.PIPE, universal_newlines=True, check=True, env={'PATH': '/none'})
        return r.stdout.strip() or None

    def files(partition, where):
        '''{name: bytes} of the root folder, as mcopy gives them.'''
        os.mkdir(where)
        subprocess.run([os.path.join(tools, 'bin', 'mcopy'), '-n', '-i', partition, '::/*', where + '/'], check=True)
        out = {}
        for name in os.listdir(where):
            with open(os.path.join(where, name), 'rb') as f:
                out[name] = f.read()
        return out

    for i, (what, before, steps, after, letters) in enumerate(all_cases):
        there = []
        for name, data in (('before', before), ('after', after)):
            path = os.path.join(folder, f'{i}-{name}')
            with open(path, 'wb') as f:
                f.write(data)
            there.append(files(path, path + '-files'))
        r = subprocess.run([os.path.join(tools, 'sbin', 'fsck.fat'), '-n', '-v', os.path.join(folder, f'{i}-after')], stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, universal_newlines=True)
        check(f'{what}: fsck.fat finds nothing' + (f': {r.stdout[-400:]}' if r.returncode else ''), r.returncode == 0)
        ours = {m.PHONE_KEY, m.PHONE_KEY_TWICE}
        kept = [{k: v for k, v in x.items() if k not in ours} for x in there]
        check(f'{what}: the other {len(kept[0])} files are as they were', kept[0] == kept[1] and len(kept[0]) >= 3)
        check(f'{what}: ... and of its own there is ' + ('one' if letters else 'none'),
              {k for k in there[1] if k in ours} == ({m.PHONE_KEY} if letters else set()))
        if letters:
            file = os.path.join(folder, f'{i}-after-files', m.PHONE_KEY)
            check(f'{what}: the init of the image, with its busybox, finds in it the same code', of_init(file) == letters)
        for name in sorted(ours & set(there[0])):
            path = os.path.join(folder, f'{i}-before-files', name)
            check(f'{what}: before, what the installer finds in {name} is what the init finds', m.phone_key_in(there[0][name]) == of_init(path))
    for i, (what, before, steps, after, put) in enumerate(back):
        there = []
        for name, data in (('before', before), ('after', after)):
            path = os.path.join(folder, f'back-{i}-{name}')
            with open(path, 'wb') as f:
                f.write(data)
            os.mkdir(path + '-files')
            subprocess.run([os.path.join(tools, 'bin', 'mcopy'), '-s', '-n', '-i', path, '::/*', path + '-files/'], check=True)
            tree = {}
            for base, folders, names in os.walk(path + '-files'):
                for x in names:
                    with open(os.path.join(base, x), 'rb') as f:
                        tree[os.path.relpath(os.path.join(base, x), path + '-files')] = f.read()
                tree.update({os.path.relpath(os.path.join(base, x), path + '-files') + '/': None for x in folders})
            there.append(tree)
        r = subprocess.run([os.path.join(tools, 'sbin', 'fsck.fat'), '-n', '-v', os.path.join(folder, f'back-{i}-after')], stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, universal_newlines=True)
        check(f'go-back, {what}: fsck.fat finds nothing' + (f': {r.stdout[-400:]}' if r.returncode else ''), r.returncode == 0)
        # (as hades_trial_asked() of the init looks for it: any file whose name starts so, or a folder with nothing in it)
        asks = [[k for k in x if re.match('go-back', k, re.I) and '/' not in k[:-1] and (k[-1] != '/' or not any(o.startswith(k) for o in x if o != k))] for x in there]
        kept = [{k: v for k, v in x.items() if k not in a} for x, a in zip(there, asks)]
        check(f'go-back, {what}: the other {len(kept[0])} files are as they were, and Hades is ' + ('' if put else 'not ') + 'asked for it',
              kept[0] == kept[1] and len(kept[0]) >= 3 and bool(asks[1]) == put and (not put or there[1].get('GO-BACK.TXT') == m.GO_BACK_TEXT))
    # what editors make of a file: the installer says that a code waits only where Hades takes it
    odd = [f'key={FIRST}', f'KEY = {FIRST} ', f'\ufeffkey={FIRST}\r\n', f'\t key\t=\t{FIRST}\t\r\n', f'#key={FIRST}\n',
           f';key={FIRST}\nkey={SECOND}\n', f'key={FIRST}x\n', f'my key={FIRST}\n', 'key=aaaaaaaaaaaaaaaaaaaaaa\n',
           f'key=aaaaaaaaaaaaaaaaaaaaaa\nkey={FIRST}\n', '', 'key=\n', ' ' * 4090 + f'key={FIRST}\n', f'\n\nkey={FIRST}\nkey={SECOND}\n',
           f'key={FIRST} # mine\n']
    different, read = [], 0
    for coding in ('utf-8', 'utf-16-le', 'utf-16-be'):
        for text in odd:
            path = os.path.join(folder, 'odd')
            with open(path, 'wb') as f:
                f.write(text.encode(coding))
            theirs, mine = of_init(path), m.phone_key_in(text.encode(coding))
            read += theirs is not None
            if theirs != mine:
                different.append((coding, text[:40], theirs, mine))
    check(f'odd files: in {3 * len(odd)} of them the installer finds what the init finds ({read} with a code)' +
          (f'; NOT: {different}' if different else ''), not different and 12 <= read <= 36)
    return 1 if failures else 0


if __name__ == '__main__':
    if sys.argv[1:2] == ['--texts']:
        module = installer()
        for t in qr_texts(lambda v: module.qr_room(v) - (2 if v < 10 else 3)):
            print(t.hex())
    elif sys.argv[1:2] == ['--steps']:
        parts = []
        for part in sys.argv[2:4]:
            with open(part, 'rb') as p:
                parts.append(p.read())
        print('        public const string Steps = "{}";'.format('|'.join(steps_said(c[2]) for c in cases(installer(), *parts))))
    else:
        code = main(sys.argv[1])
        print('ALL PASSED' if not code else 'NOT-RUN' if code == 77 else f'FAILED: {failures}')
        sys.exit(code)
