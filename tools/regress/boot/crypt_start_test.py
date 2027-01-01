#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""crypt_start_test.py <tree> <build folder> <folder of uml_kernels.sh> <work folder> [<group or mutation>...]

(3.0) A storage that a person encrypts: the init and hades-crypt of the tree, whole, in User-Mode Linux (uml_pc.py), with the
real cryptsetup, device mapper and file system, on a storage with data, which is compared file by file after each step. The
person types on a real input device of that kernel. The TPM is the test's (what hades-tpm does is tested by tpm_test.py): it
gives what it kept in the same computer, and nothing in another one or once it was closed. The groups:
  whole      encrypted with the recovery key, opened with it, used, and the encryption taken off again
  typed      nothing is changed until the recovery key that was written down is typed: another one, Back, nobody there
  tpm        opened by itself on the computer where it was encrypted; on another one the recovery key is asked for, and that one
             can be remembered too; and the other computers are forgotten
  pin        a PIN of the first ones that anybody tries is refused; a wrong one waits; with the TPM, without it, and changed for
             opening by itself, with a yes; a cut that leaves the PIN of before, which is the one that opens it and has to go;
             and nothing that opens it without the PIN is left in the boot partition, nor in its free space
  forged     what whoever has the drive in the hands can write in it: in the state, that the encryption is to be taken off, or
             that it is to open by itself, is done only with a yes at the computer (as where an add-on asks for it); and a
             header with a cipher that does not encrypt is not opened
  recovery   a new recovery key, and the one of before no longer opens it
  pause      the conversion stopped at the computer, the storage used half converted, and gone on with in the next start; but not
             one that nobody with a key of the storage began
  closed     Back at the question: a start without the storage, and nothing of it changed; so is one that cannot be opened
  allowed    a system that was allowed at the computer: the TPM gives it nothing
  room       a boot partition without room, and one that fills up before the end: not begun, and said; so with the way back
  reset      a hard reset of an encrypted storage: made again, encrypted as before
  before     a system that knows nothing of this, on an encrypted storage: it starts, and nothing is written there; and no
             update puts it in the place of this one
  parts      with files, without that kernel: the first block of the way back, with its writes torn in every way that there is;
             a token whose key is gone; the first block of the ext4 half written, which its mount does not take; one that
             is to grow; and a header without any key, for which nothing is asked
Then each mutation (MUTANTS) must fail a check of its group. The last line: ALL PASSED, or N FAILED."""
import ast
import copy
import hashlib
import json
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import types

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from uml_pc import INIT, Lab, Pc, Release, get, put, run  # noqa: E402
import system_start_test  # noqa: E402
from system_start_test import I, decision  # noqa: E402

P = 'hades-crypt'
PROGRAM = 'packages/sysutils/hades-crypt/scripts/hades-crypt'
# what the screen says, as the program has it: {number: text}
SAYS = ast.literal_eval(re.search(r'^TEXTS = ({\n.*?^})', get(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../..', PROGRAM)).decode(),
                                  re.S | re.M).group(1))
LATE = 'PYTHONUTF8=1 /usr/bin/python3 -I /lab-late.py\n'
LOOK = r'''import hashlib, os, shutil, subprocess
def text(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return ''
dev = next((l.split()[0] for l in reversed(open('/proc/mounts').readlines()) if l.split()[1] == '/storage'), '')
print('CRYPT', text('/dev/.hades_crypt') or 'none')
print('ABOUT', text('/dev/.hades_crypt_about'))
print('FROM', dev)
for line in text('/storage/.hades-requests/result').split('\n'):
    print('RESULT', line)
def sums(top):
    out = []
    for d, _, fs in os.walk(top):
        for f in fs:
            p = os.path.join(d, f)
            out.append(os.path.relpath(p, top) + ' ' + (os.readlink(p) if os.path.islink(p) else hashlib.md5(open(p, 'rb').read()).hexdigest()))
    return hashlib.md5('\n'.join(sorted(out)).encode()).hexdigest()
print('DATA', sums('/storage/data'))
st = os.statvfs('/storage')
print('SIZE', st.f_blocks * st.f_frsize >> 20)
print('FLASH', ' '.join(sorted(n for n in os.listdir('/flash') if n.startswith('hades-crypt'))))
# (what the person asks for in the settings, for the next start)
if os.path.exists('/dev/.lab-request'):
    os.makedirs('/storage/.hades-requests', 0o755, exist_ok=True)
    with open('/storage/.hades-requests/crypt', 'w') as f:
        f.write(text('/dev/.lab-request') + '\n')
if os.path.exists('/flash/lab-update'):
    for n in os.listdir('/flash/lab-update'):
        shutil.copy('/flash/lab-update/' + n, '/storage/.update/' + n)
if os.path.exists('/dev/.lab-reset'):
    open('/storage/.cache/reset_hard', 'w').close()
log = os.open('/dev/kmsg', os.O_RDONLY | os.O_NONBLOCK)
while True:
    try:
        line = os.read(log, 8192).decode('utf-8', 'replace').split(';', 1)[1].split('\n')[0]
    except BlockingIOError:
        break
    except OSError:
        continue
    if any(w in line for w in ('hades', 'fsck', 'FAT-fs', 'EXT4-fs')):
        print('LOG', line)
with open('/storage/starts', 'a') as f:
    f.write('one more start\n')
os.sync()
if dev.startswith('/dev/'):
    subprocess.run(['/usr/bin/busybox.lab', 'mount', '-o', 'remount,ro', '/storage'])
    print('FSCK', subprocess.run(['/usr/sbin/e2fsck', '-fn', dev], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode)
'''
# the TPM of the test: what it keeps says of which computer it is, in the clear (hades-tpm is not what is tested here)
TPM = r'''#!/usr/bin/python3 -I
import os, sys
what, who = sys.argv[1], open('/dev/.lab-tpm').read().strip() if os.path.exists('/dev/.lab-tpm') else ''
def no(words):
    sys.exit(sys.stderr.write('hades-tpm: ' + words + '\n') and 1)
if not who:
    no('none: no TPM 2.0')
if os.path.exists('/dev/.lab-tpm-closed'):
    no('closed: closed in this start already')
if what == 'wrap':
    print((who.encode() + b' ' + sys.argv[2][:16].encode() + b' ' + sys.stdin.buffer.read(32)).hex() + '00' * 600)
elif what == 'give':
    b = bytes.fromhex(sys.stdin.read())
    if b.split(b' ')[0] != who.encode():
        no('other: another TPM, or cleared since')
    if b.split(b' ')[1] != sys.argv[2][:16].encode():
        no('damaged: the record is not one of this storage')
    b = b[len(who) + 18:][:32]
    sys.stdout.buffer.write(b)
'''
CLOSER = '#!/usr/bin/sh\n[ "$1" = close ] && : >/dev/.lab-tpm-closed\necho "not given closed: closed in this start already"\n'
EMPTY_KEY = '_·····' + '   ······' * 3 + r'\s+······' + '   ······' * 3      # the question for a recovery key, with nothing typed yet
EMPTY_PIN = r'\n {6}_[ \r]*\n'
YES = r'OK or Enter: yes'


def program(text):
    """the program as a module, for what makes and checks a recovery key, and for the group parts"""
    m = types.ModuleType('hades_crypt')
    exec(compile(text, PROGRAM, 'exec'), m.__dict__)  # pylint: disable=exec-used
    return m


def quick(text):
    """the program with its board of the test, and shorter waits for who does not type"""
    for a, b in (('WAIT_OPEN, WAIT_ASK = 600, 300', 'WAIT_OPEN, WAIT_ASK = 40, 30'), ("BOARD = '/sys/class/dmi/id/'", "BOARD = '/dev/.lab-board-'")):
        if text.count(a) != 1:
            raise RuntimeError(f'the program is not as the test knows it: {a}')
        text = text.replace(a, b)
    return text


def data(top, seed=6, size=90):
    """a folder with files of all sizes, links and folders inside folders: about size MiB"""
    r = random.Random(seed)
    left = size << 20
    n = 0
    while left > 0:
        n += 1
        many = r.choice((0, 1, 100, 4095, 4096, 5000, 20000, 70000, 70000, 300000, 3 << 20 if n % 40 == 0 else 1000))
        d = os.path.join(top, 'data', *(f'folder {r.randrange(9)}'.replace(' ', '-') for _ in range(r.randrange(4))))
        put(os.path.join(d, f'file-{n}'), r.randbytes(many))
        if n % 25 == 0:
            os.symlink(f'file-{n}', os.path.join(d, f'link-{n}'))
        left -= many
    # (with a hole, and one that is only a hole)
    with open(os.path.join(top, 'data/hole'), 'wb') as f:
        f.seek(9 << 20)
        f.write(b'after the hole')
    return top


def sums(top):
    """what LOOK says of it"""
    names = {}
    exec(LOOK[LOOK.index('def sums'):LOOK.index("print('DATA'")], {'os': os, 'hashlib': hashlib}, names)  # pylint: disable=exec-used
    return names['sums'](top)


class World:
    def __init__(self, tree, build, uml, work):
        self.lab = lab = Lab(tree, build, uml, work)
        self.init = get(os.path.join(tree, INIT)).decode()
        crypt = lab.crypt_programs()
        if not crypt:
            raise SystemExit('no cryptsetup in the system of the build folder, nor in REGRESS_CRYPT_FROM')
        self.files = files = (('lab-late.sh', LATE), ('lab-late.py', LOOK), ('usr/bin/hades-tpm', TPM, 0o755))
        self.crypt, self.text = crypt, get(os.path.join(tree, PROGRAM)).decode()
        self.m = program(self.text)
        self.a = Release(lab, 'A', 'a', self.init, self.system('A', self.text))
        # (one that knows nothing of an encrypted storage)
        self.old = Release(lab, 'B', 'b', self.init, lab.make_system('sys-b', 'LibreELEC Hades B', files, python=True))
        # (the system of A as its owner made it again)
        lab.squash(self.system('of mine', self.text), lab.path('mine'))
        self.mine = get(lab.path('mine'))
        self.top = data(lab.path('data'))
        self.sums = sums(os.path.join(self.top, 'data'))
        self.key, self.other = (self.m.recovery_text(random.Random(n).randbytes(16) + b'hades recovery 1') for n in (61, 62))
        self.salt = '5a' * 16

    SOURCE = {P: PROGRAM}

    def with_program(self, name, text):
        """the same, with a system A whose program is this one (a mutation)"""
        w = copy.copy(self)
        w.text = text
        w.a = Release(self.lab, 'A-' + name, 'a', self.init, self.system('A', text, name))
        return w

    def system(self, name, text, folder=''):
        return self.lab.make_system('sys-' + (folder or name.replace(' ', '-')), 'LibreELEC Hades ' + name, (
            *self.files, ('usr/lib/libreelec/hades-crypt', quick(text), 0o755)), python=True, crypt=self.crypt)

    def request(self, do, key=None, **more):
        words = {'do': do, **more}
        if key:
            words.update(salt=self.salt, sum=self.m.check_sum(self.salt, key))
        return ''.join(f'{k} {v}\n' for k, v in words.items()).encode()


class Home:
    """The computer of a person with that storage: its starts, and what each one left"""

    def __init__(self, g, size=224, room=780, tpm='', **kw):
        self.w, self.g, self.tpm, self.board, self.reset = g.w, g, tpm, 'one', False
        self.pc = g.pc(g.w.a, size=size, room=room, tree=g.w.top, **kw)
        self.pc.mem = 1280

    def ask(self, *a, **kw):
        """asked for in the settings (in a storage that is not encrypted)"""
        self.pc.store('.hades-requests/crypt', self.w.request(*a, **kw))

    def start(self, *types, then=None, **kw):
        """types: (what is asked, what is typed). then: a request for the next start, made in this one"""
        extra = [('usr/bin/hades-tpm', 0o100755, CLOSER.encode())]
        self.pc.conf = f'echo {self.board} >/dev/.lab-board-product_uuid\n' + (f'echo {self.tpm} >/dev/.lab-tpm\n' if self.tpm else '') + (
            ': >/dev/.lab-reset\n' if self.reset else '')
        if then:
            self.pc.conf += f"printf '%s' '{then.decode()}' >/dev/.lab-request\n"
        began = time.monotonic()
        if kw.pop('update', False):
            self.pc.conf += 'LAB_UPDATE=yes\n'
        if 'press' in kw:
            self.pc.conf += 'LAB_THEN_TYPES=yes\nlab_press typist /dev/tty1 &\n'
        got = self.pc.start(kw.pop('press', 'typist'), types=types or (('no question at all', ''),), extra=extra, timeout=kw.pop('timeout', 400), **kw)
        if os.environ.get('LAB_LOG_OF'):
            with open(os.environ['LAB_LOG_OF'], 'a', encoding='utf-8') as f:
                f.write(f'\n===== {self.g.name}: {got}, typed {self.pc.typed}, {time.monotonic() - began:.1f} s\n' + self.pc.log)
        return got.removeprefix('started ')

    def said(self, word):
        m = re.search(r'^%s (.*)$' % word, self.pc.log, re.M)
        return m[1].strip() if m else ''

    def logs(self, words):
        """whether the kernel log of that start has them"""
        return any(words in line for line in re.findall(r'^LOG (.*)$', self.pc.log, re.M))

    def keeps_quiet(self, *secrets):
        """nothing of a key or of a PIN, nor how long it is, in what the init and the system keep"""
        log = '\n'.join(line for line in re.findall(r'^(?:LOG|RESULT|CRYPT) .*$', self.pc.log, re.M) if self.pc.dir not in line)
        found = re.findall('.*(?:digits|characters|length|%s).*' % '|'.join(s[i:i + 6] for s in secrets for i in range(0, len(s) - 5, 6)), log)
        return found or 'LOG ' in log

    def about(self):
        """what the settings are told: what opens it each day here, how many others keep a key, and what is not at its end"""
        return tuple(json.loads(self.said('ABOUT') or '{}').values())

    def results(self):
        return re.findall(r'^RESULT (.*)$', self.pc.log, re.M)

    def says(self, more):
        """the state in the boot partition with these words more, as a cut leaves them, or somebody with the drive in the hands"""
        for n in 'hades-crypt', 'hades-crypt.2':
            text = self.pc.read(n).decode().split('\n\n', 1)[1].rsplit('end ', 1)[0]
            self.pc.write(n, decision('hades-crypt', text + more))

    def leaves(self):
        """something in the free space of the boot partition, as a cut leaves what was being written: whether it is there"""
        words = os.urandom(32)
        self.pc.write('left', words * 700)
        self.pc.write('left', None)
        if words not in get(self.pc.flash):
            raise RuntimeError('nothing is left in the free space')
        return lambda: words in get(self.pc.flash)

    def whole(self):
        """what must be true of a storage in every start that has it"""
        return self.said('DATA') == self.w.sums and self.said('FSCK') == '0' and int(self.said('SIZE')) > 850

    def whole_data(self):
        """the same, but for its size (a conversion that has not ended)"""
        return self.said('DATA') == self.w.sums and self.said('FSCK') == '0'

    def state(self):
        return self.said('CRYPT'), self.said('FROM'), self.whole()


PLAIN, OPEN = ('none', '/dev/ubdb', True), '/dev/mapper/hades-storage'


def opened(how):
    return f'open {how}', OPEN, True


def forge(path, change):
    """the two headers of a LUKS2 with their JSON changed, and their sums right: all that somebody with the drive needs"""
    with open(path, 'r+b') as f:
        for at in 0, 64 << 10:
            f.seek(at)
            h = f.read(64 << 10)
            j = json.loads(h[4096:].split(b'\0')[0])
            change(j)
            h = bytearray(h[:4096] + json.dumps(j, separators=(',', ':')).encode().ljust(len(h) - 4096, b'\0'))
            h[448:512] = bytes(64)
            h[448:480] = hashlib.sha256(h).digest()
            f.seek(at)
            f.write(h)


def heads(path):
    """the first 32 bytes of each block of 4096 of a file, but for those that are zeros, as in a hole, and what is shorter"""
    out = set()
    with open(path, 'rb') as f:
        while b := f.read(1 << 20):
            out.update(x for x in (b[i:i + 32] for i in range(0, len(b), 4096)) if len(x) == 32 and any(x))
    return out


def whole(g):
    h, key = Home(g), g.w.key + 'E'
    g.check('a storage that nobody encrypts', ('A', PLAIN, ''), (h.start(), h.state(), h.said('FLASH')))
    h.pc.write('hades-crypt.new', os.urandom(300))
    g.check('what a cut in the first write of all left is gone', ('A', PLAIN, ''), (h.start(), h.state(), h.said('FLASH')))
    # (one more file, and what is left of another, near the end of the partition: the encryption leaves that part behind)
    h.pc.store('gone', os.urandom(1 << 20) * 640)
    h.pc.store('last', os.urandom(8 << 20))
    h.pc.store('gone', None)
    h.ask('encrypt', g.w.key, door='ask')
    was = heads(h.pc.disk)
    files = set().union(*(heads(p) for p in (os.path.join(d, f) for d, _, fs in os.walk(g.w.top) for f in fs) if not os.path.islink(p)))
    g.check('each block of its files is in the clear on the disk', (True, 0), (len(files) > 9000, len(files - was)))
    g.check('encrypted in the start after it was asked for', ('A', opened('recovery'), ['crypt: encrypted ask']),
            (h.start((EMPTY_KEY, key)), h.state(), h.results()))
    g.check('its key was asked for once', [0], h.pc.typed)
    g.check('what is left in the boot partition', 'hades-crypt hades-crypt.2 hades-crypt.header', h.said('FLASH'))
    with open(h.pc.disk, 'rb') as f:
        g.check('nothing of what was on the disk is in the clear, of its files or of its lists', (0, True), (len(was & heads(h.pc.disk)), f.read(6) == b'LUKS\xba\xbe'))
    # (as a cut in the last write of the boot partition leaves it)
    for n in 'hades-crypt.2.new', 'hades-crypt.header.new', 'hades-crypt.fill':
        h.pc.write(n, os.urandom(9000))
    g.check('the next start asks for the key, and opens it', ('A', opened('recovery'), [0]),
            (h.start((EMPTY_KEY, key), then=g.w.request('decrypt')), h.state(), h.pc.typed))
    g.check('... and what a cut left of a file is gone', 'hades-crypt hades-crypt.2 hades-crypt.header', h.said('FLASH'))
    g.check('the encryption taken off, with a yes', ('A', PLAIN, ['crypt: off'], '', (), [0, 1]),
            (h.start((EMPTY_KEY, key), (YES, 'E')), h.state(), h.results(), h.said('FLASH'), h.about(), h.pc.typed))
    g.check('and the next start asks nothing', ('A', PLAIN, []), (h.start((EMPTY_KEY, key)), h.state(), h.pc.typed))


def typed(g):
    h, key = Home(g), g.w.key + 'E'
    h.ask('encrypt', g.w.key, door='ask')
    # (a group that is not right, whose digits go away; a whole key, but another one; and Back)
    got = h.start((EMPTY_KEY, ['000012', g.w.other + 'E', 'B']))
    g.check('a group with a wrong digit, another key, and Back', ('A', PLAIN, ['crypt: not typed'], ''), (got, h.state(), h.results(), h.said('FLASH')))
    g.check('... each one said', (True, True), tuple(SAYS[n] in h.pc.log for n in (34817, 34818)))
    h.ask('encrypt', g.w.key, door='ask')
    g.check('nobody there: it goes on without encrypting', ('A', PLAIN, ['crypt: not typed'], ''),
            (h.start(), h.state(), h.results(), h.said('FLASH')))
    h.ask('encrypt', g.w.key, door='ask')
    # (with the four arrows and OK of a remote: up from nothing is 0, and down from nothing is 9)
    arrows = ''.join('u' * (int(d) + 1) + 'r' if int(d) < 5 else 'd' * (10 - int(d)) + 'r' for d in g.w.key) + 'E'
    g.check('the key chosen with the arrows of a remote', ('A', opened('recovery'), ['crypt: encrypted ask']),
            (h.start((EMPTY_KEY, arrows)), h.state(), h.results()))
    g.check('nothing of the key is in the log', True, h.keeps_quiet(g.w.key))
    got = h.start()
    g.check('nobody types the key of an encrypted storage: the computer is turned off', (True, False), (got.startswith('ended'), 'LAB STARTED' in h.pc.log))


def tpm(g):
    h, key = Home(g, tpm='first'), g.w.key + 'E'
    h.ask('encrypt', g.w.key, door='tpm')
    g.check('encrypted, to open by itself on this computer', ('A', ['crypt: encrypted tpm'], True), (h.start((EMPTY_KEY, key)), h.results(), h.whole()))
    g.check('the next start asks nothing', ('A', opened('tpm'), []), (h.start((EMPTY_KEY, key)), h.state(), h.pc.typed))
    h.tpm, h.board = 'second', 'two'
    g.check('on another computer it asks for the key; not remembered there', ('A', opened('recovery'), [0, 1]),
            (h.start((EMPTY_KEY, key), (YES, 'B')), h.state(), h.pc.typed))
    g.check('... asked again, and remembered', ('A', opened('recovery'), [0, 1]), (h.start((EMPTY_KEY, key), (YES, 'E')), h.state(), h.pc.typed))
    g.check('... which opens by itself from then on', ('A', opened('tpm'), []), (h.start((EMPTY_KEY, key)), h.state(), h.pc.typed))
    h.tpm, h.board = 'first', 'one'
    g.check('and so does the first one', ('A', opened('tpm'), [], ('tpm', 1, '')),
            (h.start((EMPTY_KEY, key), then=g.w.request('computers')), h.state(), h.pc.typed, h.about()))
    g.check('the other computers forgotten', (['crypt: the other computers forgotten'], ('tpm', 0, '')), (h.start((EMPTY_KEY, key)), h.results(), h.about())[1:])
    h.tpm, h.board = 'second', 'two'
    g.check('... the second one asks', ('A', opened('recovery'), [0, 1]), (h.start((EMPTY_KEY, key), (YES, 'B')), h.state(), h.pc.typed))
    h.tpm, h.board = 'first-after-a-firmware-update', 'one'
    g.check('the TPM of the first one no longer gives it: asked for once, with why, and kept again with a yes', ('A', opened('recovery'), [0, 1], True),
            (h.start((EMPTY_KEY, key), (YES, 'E')), h.state(), h.pc.typed, SAYS[34814].split('.')[0] in h.pc.log))
    g.check('... and the next start asks nothing', ('A', opened('tpm'), []), (h.start((EMPTY_KEY, key)), h.state(), h.pc.typed))
    g.check('nothing of the key is in the log', True, h.keeps_quiet(g.w.key))


def pin(g):
    h, key, good, new = Home(g, tpm='first'), g.w.key + 'E', '8352907146', '406173925508'
    h.ask('encrypt', g.w.key, door='pin')
    got = h.start((EMPTY_KEY, key), (EMPTY_PIN, ['1234567890E', good + 'E', good[:-1] + '5E', good + 'E', good + 'E']))
    g.check('a PIN: a common one is refused, two that differ too, then taken', ('A', ['crypt: encrypted pin'], True, [0, 1, 1, 1, 1, 1]),
            (got, h.results(), h.whole(), h.pc.typed))
    g.check('... each one said', (True, True), tuple(SAYS[n] in h.pc.log for n in (34839, 34835)))
    g.check('nothing of the PIN or of the key is in the log', True, h.logs('a PIN opens the storage from now on') and h.keeps_quiet(good, g.w.key))
    g.check('what the TPM kept of the recovery key meanwhile is nowhere in the boot partition', False,
            g.w.m.recovery_bytes(g.w.key).hex().encode() in get(h.pc.flash))
    g.check('the next start asks for the PIN, a wrong one is said, and it opens', ('A', opened('pin'), [0, 0], True, ('pin', 0, '')),
            (h.start((EMPTY_PIN, ['9999999999E', good + 'E'])), h.state(), h.pc.typed, SAYS[34819] in h.pc.log, h.about()))
    h.tpm = ''
    g.check('without that TPM the PIN is not even asked for: the recovery key is', ('A', opened('recovery'), [1]),
            (h.start((EMPTY_PIN, good + 'E'), (EMPTY_KEY, key)), h.state(), h.pc.typed))
    h.tpm, h.board = 'second', 'two'
    g.check('on another computer, a yes to a PIN and then none: it does not open by itself there', ('A', opened('recovery'), [0, 1, 2], ('ask', 1, '')),
            (h.start((EMPTY_KEY, key), (YES, 'E'), (EMPTY_PIN, 'B')), h.state(), h.pc.typed, h.about()))
    h.tpm, h.board = 'first', 'one'
    ask_pin = (EMPTY_PIN, good + 'E')
    h.start(ask_pin, then=g.w.request('door', door='tpm'))
    g.check('to open by itself is asked again there: Back, and the PIN stays', ('A', opened('pin'), ['crypt: not typed'], [0, 1]),
            (h.start(ask_pin, (YES, 'B'), then=g.w.request('door', door='tpm')), h.state(), h.results(), h.pc.typed))
    g.check('changed to open by itself, with a yes', ('A', ['crypt: opens tpm'], [0, 1]), (h.start(ask_pin, (YES, 'E')), h.results(), h.pc.typed))
    g.check('... which it does, and no PIN is left', ('A', opened('tpm'), []), (h.start(ask_pin, then=g.w.request('door', door='pin')), h.state(), h.pc.typed))
    g.check('and back to a PIN, another one', ('A', ['crypt: opens pin'], [0, 0]), (h.start((EMPTY_PIN, new + 'E')), h.results(), h.pc.typed))
    g.check('... which is asked for: it no longer opens by itself', ('A', opened('pin'), [0]),
            (h.start((EMPTY_PIN, new + 'E'), then=g.w.request('door', door='ask')), h.state(), h.pc.typed))
    h.start((EMPTY_PIN, new + 'E'))
    g.check('and to ask for the recovery key at every start', ('A', opened('recovery'), [1]),
            (h.start((EMPTY_PIN, new + 'E'), (EMPTY_KEY, key), (YES, 'B')), h.state(), h.pc.typed[:1]))
    h = Home(g)
    h.ask('encrypt', g.w.key, door='pin')
    g.check('a computer without a TPM', ('A', ['crypt: encrypted pin']), (h.start((EMPTY_KEY, key), (EMPTY_PIN, good + 'E')), h.results()))
    g.check('... opens with the PIN alone', ('A', opened('pin'), [0]), (h.start((EMPTY_PIN, good + 'E')), h.state(), h.pc.typed))
    # (a cut after the new way to open it is there, and before the old one goes, which is the one that opens it now)
    def cut_at(name, more):
        other = copy.copy(h)
        other.pc = h.pc.copy(f'{os.path.basename(h.pc.dir)[3:]}-{name}')
        other.says(more)
        return other

    other = cut_at('door', 'door ask\ncopy old\n')
    left = other.leaves()
    g.check('a cut left the PIN of before, which opens it and goes', ('A', opened('pin'), [0], ('ask', 0, '')),
            (other.start((EMPTY_PIN, good + 'E')), other.state(), other.pc.typed, other.about()))
    g.check('... with what it left in the free space of the boot partition', (False, 'hades-crypt hades-crypt.2 hades-crypt.header'), (left(), other.said('FLASH')))
    g.check('... and the next start does not ask for it', ('A', opened('recovery'), [1]),
            (other.start((EMPTY_PIN, good + 'E'), (EMPTY_KEY, key)), other.state(), other.pc.typed))
    other.pc.gone()
    other = cut_at('keys', 'do encrypt\nstep keys\ndoor pin\n')
    g.check('a cut at the end of a conversion, with its PIN there: it opens with that one, and another is chosen', (
        'A', opened('pin'), [0, 0, 0]),
            (other.start((EMPTY_PIN, [good + 'E', new + 'E', new + 'E'])), other.state(), other.pc.typed))
    g.check('... which opens it from then on', ('A', opened('pin'), [0]), (other.start((EMPTY_PIN, new + 'E')), other.state(), other.pc.typed))
    other.pc.gone()
    got = h.start((EMPTY_PIN, '7777777777E'), (EMPTY_KEY, key), timeout=600)
    g.check('five wrong ones: the recovery key is asked for, and nothing is lost', ('A', opened('recovery'), 6), (got, h.state(), len(h.pc.typed)))
    g.check('... each one after a longer wait', ['2', '5', '15', '30'], re.findall(SAYS[34840].replace('%d', r'(\d+)'), h.pc.log))


def forged(g):
    h, key, good = Home(g, tpm='first'), g.w.key + 'E', '8352907146'
    # (as a cut before the first write leaves it, but for what the TPM kept of the key: only the boot partition says it)
    text = f'uuid {uuid_of(h.pc.disk)}\ndo encrypt\nstep room\ndoor tpm\nsalt {g.w.salt}\nsum {g.w.m.check_sum(g.w.salt, g.w.key)}\n'
    for n in 'hades-crypt', 'hades-crypt.2':
        h.pc.write(n, decision('hades-crypt', text))
    left = h.leaves()
    g.check('an encryption gone on with: the key is typed again, and to open by itself is asked', ('A', True, [0, 1], ('tpm', 0, '')),
            (h.start((EMPTY_KEY, key), (YES, 'E')), h.whole(), h.pc.typed, h.about()))
    g.check('... and what the cut left in the free space of the boot partition is gone', False, left())
    h.start(then=g.w.request('decrypt'))
    g.check('the encryption is not taken off without a yes: Back', ('A', opened('tpm'), ['crypt: not typed'], [0], True),
            (h.start((YES, 'B')), h.state(), h.results(), h.pc.typed, SAYS[34830].split('?')[0] in h.pc.log))
    h.says('do decrypt\nstep room\n')
    g.check('nor where the boot partition says that it was begun, with nobody there', ('A', opened('tpm'), ['crypt: not typed'] * 2, ('tpm', 0, '')),
            (h.start(), h.state(), h.results(), h.about()))
    head = get(h.pc.disk)[:128 << 10]
    forge(h.pc.disk, lambda j: j['segments']['0'].update(encryption='cipher_null-ecb'))
    was = md5_of(h.pc.disk)
    g.check('a header with a cipher that does not encrypt: said, not opened, and nothing written', ('A', 'failed', 'none', True, True),
            (h.start(('OK or Enter: go on', 'E')), *h.state()[:2], md5_of(h.pc.disk) == was, h.logs('the header of the storage has another cipher')))
    with open(h.pc.disk, 'r+b') as f:
        f.write(head)
    h.start(then=g.w.request('door', door='pin'))
    h.start((EMPTY_PIN, good + 'E'))
    h.says('do encrypt\nstep keys\ndoor tpm\n')
    g.check('a storage with a PIN, and a boot partition that says that it is to open by itself: Back', ('A', opened('pin'), [0, 1]),
            (h.start((EMPTY_PIN, good + 'E'), (YES, 'B')), h.state(), h.pc.typed))
    g.check('... and the next start asks for the PIN', ('A', opened('pin'), [0], ('pin', 0, '')),
            (h.start((EMPTY_PIN, good + 'E')), h.state(), h.pc.typed, h.about()))


def recovery(g):
    h, key, new = Home(g, tpm='first'), g.w.key + 'E', g.w.other + 'E'
    h.ask('encrypt', g.w.key, door='tpm')
    h.start((EMPTY_KEY, key), then=g.w.request('recovery', g.w.other))
    g.check('a new recovery key, typed', ('A', ['crypt: new recovery key'], [0]), (h.start((EMPTY_KEY, new)), h.results(), h.pc.typed))
    h.tpm, h.board = '', 'three'
    got = h.start((EMPTY_KEY, [key, new]))
    g.check('the one of before no longer opens it, and the new one does', ('A', opened('recovery'), [0, 0], True),
            (got, h.state(), h.pc.typed, SAYS[34818] in h.pc.log))
    header = h.pc.read('hades-crypt.header')
    g.check('nor is it in the copy of the header', True, header == get(h.pc.disk)[:4 << 20])


def pause(g):
    h, key = Home(g, storage={'large': os.urandom(1 << 20) * 500}), g.w.key + 'E'
    h.ask('encrypt', g.w.key, door='ask')
    got = h.start((EMPTY_KEY, key), ('Converting +[0-9]+ %', 'E'))
    state = h.pc.read('hades-crypt').decode()
    # (OK is typed each time that the percentage is shown, which can be twice before the conversion has stopped)
    g.check('stopped at the computer: the storage is used half converted', ('A', opened('recovery'), True, [0, 1], ('ask', 0, 'encrypt')),
            (got, h.state()[:2] + (h.whole_data(),), 'step convert' in state, sorted(set(h.pc.typed)), h.about()))

    # (a conversion of before, or of the other way round, that somebody wrote into the header: the proof that it was begun by who
    # has a key is not there, and the first version of it had none)
    def unsigned(j):
        slot = next(n for n, k in j['keyslots'].items() if k['type'] == 'reencrypt')
        j['digests'] = {n: d for n, d in j['digests'].items() if slot not in d['keyslots']}
        j['config']['requirements']['mandatory'] = ['online-reencrypt']

    other = copy.copy(h)
    other.pc = h.pc.copy(os.path.basename(h.pc.dir)[3:] + '-unsigned')
    forge(other.pc.disk, unsigned)
    was = md5_of(other.pc.disk)
    g.check('one that nobody with its key began is not gone on with, nor opened, and nothing is written', ('A', 'failed', 'none', True, True),
            (other.start((EMPTY_KEY, key), ('OK or Enter: go on', 'E')), *other.state()[:2], md5_of(other.pc.disk) == was,
             other.logs('the header of the storage has a conversion that nobody with its key began')))
    other.pc.gone()
    g.check('the next start goes on to the end', ('A', opened('recovery'), ['crypt: encrypted ask']), (h.start((EMPTY_KEY, key)), h.state(), h.results()))


def closed(g):
    h, key = Home(g), g.w.key + 'E'
    h.ask('encrypt', g.w.key, door='ask')
    h.start((EMPTY_KEY, key))
    was = md5_of(h.pc.disk)
    g.check('Back at the question: it starts without the storage', ('A', 'closed', 'none', True), (h.start((EMPTY_KEY, 'B')), *h.state()[:2], md5_of(h.pc.disk) == was))
    with open(h.pc.disk, 'r+b') as f:
        f.write(bytes(8192))
    g.check('its first header damaged: the second one opens it', ('A', opened('recovery')), (h.start((EMPTY_KEY, key)), h.state()))
    with open(h.pc.disk, 'r+b') as f:
        f.write(bytes(4 << 20))
    was = md5_of(h.pc.disk)
    got = h.start(('OK or Enter: go on', 'E'))
    g.check('both damaged: it is said, and it starts without the storage, which stays as it is', ('A', 'failed', 'none', True, True),
            (got, *h.state()[:2], md5_of(h.pc.disk) == was, h.logs('the header of the encrypted storage is gone')))
    with open(h.pc.disk, 'r+b') as f:
        f.write(h.pc.read('hades-crypt.header'))
    g.check('and with the copy of the boot partition put back, it opens', ('A', opened('recovery')), (h.start((EMPTY_KEY, key)), h.state()))


def allowed(g):
    h, key = Home(g, tpm='first', sb=True), g.w.key + 'E'
    h.ask('encrypt', g.w.key, door='tpm')
    h.start((EMPTY_KEY, key))
    g.check('with Secure Boot, it opens by itself', ('A', opened('tpm'), []), (h.start((EMPTY_KEY, key)), h.state(), h.pc.typed))
    h.pc.write('SYSTEM', g.w.mine)
    got = h.start((EMPTY_KEY, key), (YES, 'E'), press='once')
    g.check('a system allowed at the computer for this start: the recovery key is asked for', ('of mine', opened('recovery'), [0], ['0']),
            (got, h.state(), h.pc.typed, h.pc.asked))
    g.check('... and it is said why', True, h.logs('the TPM gives it no key of the storage'))


def room(g):
    key = g.w.key + 'E'
    full = os.urandom(1 << 20)
    h = Home(g)
    h.pc.write('films.bin', full * ((h.pc.room() >> 20) - 60))
    h.ask('encrypt', g.w.key, door='ask')
    g.check('a boot partition without room: not begun, nothing asked, and said', (
        'A', PLAIN, ['crypt: failed (there have to be 64 MiB free in the boot partition)'], [], ''),
            (h.start((EMPTY_KEY, key)), h.state(), h.results(), h.pc.typed, h.said('FLASH')))
    # (one that filled up after it was asked for, with a conversion that a cut left before its first write)
    h = Home(g, room=360)
    h.pc.write('films.bin', full * ((h.pc.room() >> 20) - 33))
    text = f'uuid {uuid_of(h.pc.disk)}\ndo encrypt\nstep room\ndoor ask\nsalt {g.w.salt}\nsum {g.w.m.check_sum(g.w.salt, g.w.key)}\n'
    for n in 'hades-crypt', 'hades-crypt.2':
        h.pc.write(n, decision('hades-crypt', text))
    got = h.start((EMPTY_KEY, key))
    g.check('one that filled up before the first write: given up, whole, and said', ('A', PLAIN, True, ''),
            (got, h.state()[:2] + (h.whole_data(),), h.logs('the storage is not encrypted: failed ('), h.said('FLASH')))
    # (the way back)
    h, files = Home(g), 'hades-crypt hades-crypt.2 hades-crypt.header'
    h.ask('encrypt', g.w.key, door='ask')
    h.start((EMPTY_KEY, key), then=g.w.request('decrypt'))
    h.pc.write('films.bin', full * ((h.pc.room() >> 20) - 46))
    g.check('the way back without room in the boot partition: not begun, and said', (
        'A', opened('recovery'), ['crypt: failed (there have to be 48 MiB free in the boot partition)'], [0], files),
            (h.start((EMPTY_KEY, key)), h.state(), h.results(), h.pc.typed, h.said('FLASH')))
    h.pc.write('more.bin', full * ((h.pc.room() >> 20) - 34))
    text = f'uuid {uuid_of(h.pc.disk)}\non yes\ndo decrypt\nstep room\n'
    for n in 'hades-crypt', 'hades-crypt.2':
        h.pc.write(n, decision('hades-crypt', text))
    got = h.start((EMPTY_KEY, key), (YES, 'E'))
    g.check('one that filled up before its first write: the encryption stays, all is whole, and said', ('A', opened('recovery')[:2] + (True,), True, files),
            (got, h.state()[:2] + (h.whole_data(),), h.logs('the encryption stays: '), h.said('FLASH')))


def reset(g):
    h, key = Home(g), g.w.key + 'E'
    h.ask('encrypt', g.w.key, door='ask')
    h.reset = True
    h.start((EMPTY_KEY, key))
    h.reset = False
    got = h.start((EMPTY_KEY, key))
    g.check('a hard reset: a new file system, still encrypted, with the same key', ('A', 'open recovery', OPEN, False, '0'),
            (got, *h.state()[:2], h.said('DATA') == g.w.sums, h.said('FSCK')))
    g.check('... and the log says it', True, h.logs('the hard reset is made: a new file system in ' + OPEN))


def before(g):
    h, key = Home(g, size=420), g.w.key + 'E'
    h.ask('encrypt', g.w.key, door='ask')
    h.pc.folder('lab-update')
    for n, d in (('KERNEL', g.w.old.kernel), ('SYSTEM', g.w.old.system)):
        h.pc.write('lab-update/' + n, d)
        h.pc.write(f'lab-update/{n}.md5', f'{hashlib.md5(d).hexdigest()}  target/{n}\n'.encode())
    h.start((EMPTY_KEY, key))
    h.pc.releases[g.w.old.hash] = g.release(g.w.old)
    got = h.start((EMPTY_KEY, key), update=True)
    g.check('an update to a system that could not open the storage is not made', ('A', opened('recovery'), ('A', 'A')), (got, h.state(), h.pc.on_flash()))
    was = md5_of(h.pc.disk)
    h.pc.write('KERNEL', g.w.old.kernel)
    h.pc.write('SYSTEM', g.w.old.system)
    g.check('that system, put there by hand: it starts without the storage, which stays as it is', ('B', 'failed', 'none', True),
            (h.start((EMPTY_KEY, key)), *h.state()[:2], md5_of(h.pc.disk) == was))


class Cut(Exception):
    pass


def record_file(g):
    """Watch the actual sync points of a harmless file, regardless of where random power cuts fall."""
    marker = b'file allocation test ' * 109
    blank = bytes(len(marker))

    class Interrupted(Exception):
        pass

    for stop in (1, 2, 3, None):
        with tempfile.TemporaryDirectory(dir=g.w.lab.work) as folder:
            m = program(g.w.text)
            m.FLASH, m.RECORD = folder, os.path.join(folder, 'record')
            m.os = types.SimpleNamespace(**vars(os))
            recovered = os.path.join(folder, 'FSCK0000.REC')
            put(recovered, b'other file')
            events, inodes = [], set()

            def keep(fd):
                os.fsync(fd)
                directory = os.path.samestat(os.fstat(fd), os.stat(folder))
                named = os.path.isfile(m.RECORD)
                if named:
                    inodes.add(os.stat(m.RECORD).st_ino)
                value = get(m.RECORD) if named else None
                events.append(('folder' if directory else 'file', 'empty' if value == blank else
                               'written' if value == marker else 'unexpected',
                               named and (directory or os.path.samestat(os.fstat(fd), os.stat(m.RECORD)))))
                if len(events) == stop:
                    raise Interrupted

            m.os.fsync = keep
            stopped = False
            try:
                m.flash_record(marker)
            except Interrupted:
                stopped = True
            expected = [('file', 'empty', True), ('folder', 'empty', True), ('file', 'written', True)]
            g.check(f'file and directory durable before temporary data, stop {stop}', (expected[:stop], 1, stop is not None),
                    (events, len(inodes), stopped))
            m.os = os
            m.flash_drop(m.RECORD)
            g.check(f'the same name cleaned up, recovered files untouched, stop {stop}', (['FSCK0000.REC'], b'other file'),
                    (os.listdir(folder), get(recovered)))


def parts(g):
    record_file(g)
    m, path = program(g.w.text), g.w.lab.path('parts-' + hashlib.md5(g.w.text.encode()).hexdigest()[:8])
    # (the last step of the way back: the block 0 of the ext4, which is in the last one of the partition, to its place. A drive
    # writes a block of 4096 by sectors of 512, and the power can go with any of them written)
    r = random.Random(8)
    block = bytes(1024) + r.randbytes(56) + b'\x53\xef' + r.randbytes(4096 - 1082)
    luks = m.MAGIC + r.randbytes(4090)
    middle = r.randbytes(4 * 4096)
    s = object.__new__(m.Storage)
    s.dev, s.size = path, 6 * 4096
    real, wrong, n = m.write_blocks, [], 0
    for which in range(3):
        for sectors in range(256):
            put(path, luks + middle + block)
            left = [which]

            def torn(dev, blocks):
                blocks = list(blocks)
                if left[0]:
                    left[0] -= 1
                    return real(dev, blocks)
                real(dev, [(at + i, d[i:i + 512]) for at, d in blocks for i in range(0, len(d), 512) if sectors >> i // 512 & 1])
                raise Cut
            m.write_blocks = torn
            try:
                s.first_block()
            except Cut:
                pass
            m.write_blocks = real
            try:
                s.first_block()
            except m.Failed:
                pass
            n += 1
            if get(path) != block + middle + bytes(4096):
                wrong.append((which, f'{sectors:08b}'))
    os.unlink(path)
    g.check('the first block of the way back, with each of its three writes torn in every way', (768, []), (n, wrong))

    # (a cut between a key slot and its token, which goes after it)
    took, real, luks = [], m.cryptsetup, m.Luks('dev')
    luks.read = lambda: {'keyslots': {'0': {}, '2': {}}, 'tokens': {
        '0': {'type': 'hades-pin', 'keyslots': ['0']}, '1': {'type': 'hades-tpm', 'keyslots': []},
        '2': {'type': 'hades-recovery', 'keyslots': ['2']}, '3': {'type': 'of-another-program', 'keyslots': []}}}
    m.cryptsetup = lambda *a, **_: took.append(a)
    luks.sweep()
    m.cryptsetup = real
    g.check('a token whose key slot is gone goes too, and no other', [('token', 'remove', '--token-id', '1', 'dev')], took)

    # (what opens it on another computer says nothing of this one: a cut before this one kept its key leaves the PIN)
    gone = []
    for whose in 'other', 'this':
        real, m.Luks = m.Luks, lambda *_, whose=whose: types.SimpleNamespace(
            tokens=lambda kind=None: [x for x in ((0, {'type': 'hades-pin', 'keyslots': ['1'], 'computer': 'this'}),
                                                  (1, {'type': 'hades-tpm', 'keyslots': ['2'], 'computer': whose})) if kind in (None, x[1]['type'][6:])],
            forget=lambda n, slots: gone.append((whose, n)))
        s = object.__new__(m.Storage)
        s.dev, s.state, s.computer = path, {'do': 'encrypt'}, lambda: 'this'
        s.other_doors('tpm')
        m.Luks = real
    g.check('the PIN goes where this computer opens it by itself, not where another one does', [('this', 0)], gone)

    # (the first block of the ext4 half written: 1 has its time and its number of mounts, 2 its checksum)
    top, told = path + '-d', []
    data(top, size=20)
    m.log = told.append
    for half in 0, 1, 2:
        subprocess.run(['truncate', '-s', '200M', path], check=True)
        run('mke2fs', '-q', '-F', '-t', 'ext4', '-d', top, path)
        # (and with something in its journal, as a mount leaves it: a block that is not in use. The copy of the first block says
        # that there is, as it does once the ext4 has grown while it was mounted)
        put(path + '-j', os.urandom(4096))
        run('debugfs', '-w', '-f', '-', path, input=f'jo\njw -b 51000 {path}-j\njc\n'.encode())
        with open(path, 'r+b') as f:
            f.seek(32768 << 12)
            spare = bytearray(f.read(1024))
            spare[96] |= 4
            f.seek(32768 << 12)
            f.write(spare[:1020] + struct.pack('<I', m.crc32c(spare[:1020])))
        head = bytearray(get(path)[1024:2048])
        head[44:52], head[52:54] = struct.pack('<2I', 1800000000, 1800000000), b'\5\0'
        head[1020:] = struct.pack('<I', m.crc32c(head[:1020]))
        with open(path, 'r+b') as f:
            f.seek(1024 + (512 if half == 2 else 0))
            f.write(head[{0: 0, 1: 0, 2: 512}[half]:{0: 1024, 1: 512, 2: 1024}[half]])
        now = [subprocess.run(['e2fsck', '-p', path], capture_output=True).returncode]
        before = md5_of(path)
        m.mend_ext4(path)
        now.append(subprocess.run(['e2fsck', '-fn', path], capture_output=True).returncode)
        shutil.rmtree(path + '-o', ignore_errors=True)
        os.mkdir(path + '-o')
        subprocess.run(['debugfs', '-R', f'rdump / {path}-o', path], capture_output=True, check=True)
        shutil.rmtree(path + '-o/lost+found', ignore_errors=True)
        same = subprocess.run(['diff', '-r', '--no-dereference', top, path + '-o'], capture_output=True).returncode == 0
        g.check(f'the first block of the ext4, {("whole", "with its first half alone", "with its second half alone")[half]}: '
                'what fsck -p says, what is left, its files, and whether it was mended', ([8, 0] if half else [0, 0], True, bool(half), bool(half)),
                (now, same, md5_of(path) != before, bool(told)))
        told.clear()
    # (and one with something in its journal, that is to grow: played back by e2fsck, and not by the mount)
    left = []
    for state in {}, {'grow': 'yes'}:
        run('mke2fs', '-q', '-F', '-t', 'ext4', path)
        run('debugfs', '-w', '-f', '-', path, input=f'jo\njw -b 51000 {path}-j\njc\n'.encode())
        m.ready_to_grow(state, path)
        left.append(get(path)[1024 + 96] & 4)
    g.check('what the journal of the ext4 has is played back before it grows, and not in any other start', [4, 0], left)
    for d in top, path + '-o':
        shutil.rmtree(d)
    os.unlink(path + '-j')
    os.unlink(path)

    class Asked(Exception):
        pass

    class Header:
        def __init__(self, *_):
            pass

        def read(self):
            return {'keyslots': {'1': {'type': 'reencrypt'}}, 'tokens': {}}

        def own(self):
            pass

        def tokens(self, *_):
            return []

        def opens(self, *_):
            return False

    class Nobody:
        def digits(self, *_, **__):
            raise Asked

    s = object.__new__(m.Storage)
    s.dev, s.state, s.args, s.asker, s.was_here, m.Luks, m.KEY = path, {}, {}, Nobody(), False, Header, path + '-none'
    s.ask, s.tpm = lambda: s.asker, lambda: None
    try:
        s.find_key(None)
        got = 'nothing'
    except Asked:
        got = 'asked'
    except m.Failed as e:
        got = str(e)
    g.check('a header without any key: said, and nothing is asked', 'the header of the storage has no key left', got)


def uuid_of(path):
    """of an ext4, or of a header of LUKS2, which has the one that the ext4 had"""
    head = get(path)[:4096]
    if head[:6] == b'LUKS\xba\xbe':
        return head[168:204].decode()
    return re.search(rb'Filesystem UUID: +(\S+)', run('dumpe2fs', '-h', path))[1].decode()


def md5_of(path):
    return hashlib.md5(get(path)).hexdigest()


GROUPS = {f.__name__: f for f in (whole, typed, tpm, pin, forged, recovery, pause, closed, allowed, room, reset, before, parts)}
MUTANTS = (
    ('P1', P, 'typed', 'any recovery key is taken for the one that was written down', '        if hmac.compare_digest(check_sum(salt, got), want):\n',
     '        if got:\n'),
    ('P2', P, 'typed', 'a group is not checked', 'int(g) % 11 == 0 and int(g) < 11 << 16', 'int(g) >= 0'),
    ('P3', P, 'typed', 'a key in the log', "log('the storage is encrypted')", "log('the storage is encrypted: ' + self.key.decode())"),
    ('P4', P, 'whole', 'what was there before stays in the clear', "start = at = int(self.state['at'])", 'start = at = self.size'),
    ('P5', P, 'tpm', 'it does not say why the key is asked for, nor keep it again', '                self.was_here = True\n', '                pass\n'),
    ('P6', P, 'pin', 'a common PIN is taken', '        if weak(one):', '        if False:'),
    ('P7', P, 'pin', 'a PIN without what the TPM keeps', '        record = tpm.wrap(more)\n', '        record = None\n'),
    ('P8', P, 'pin', 'no wait after a wrong PIN', '            a.wait(34812, wrong, (0, 2, 5, 15, 30)[tries - 1])\n', ''),
    ('P9', P, 'recovery', 'the old recovery key still opens it', '        for n, t in old:\n', '        for n, t in ():\n'),
    ('P10', P, 'pause', 'it cannot be stopped', '                if progress.wants_out() and not stopped:', '                if False:'),
    ('P11', P, 'closed', 'a storage without its headers is taken for one that is not encrypted', "        if st.get('on') and not is_ext4(s.dev):",
     '        if False:'),
    ('P12', P, 'room', 'the boot partition is filled up', '        if (len(held) + 1) * (BLOCK + 8) + BLOCK > room:', '        if False:'),
    ('P13', P, 'room', 'begun without looking at the boot partition', '    if First(s.dev, s.state).list_room() < 32 * MIB:', '    if False:'),
    ('P14', P, 'whole', 'what a cut left of a file stays in the boot partition', "    if not st.get('do'):\n        tidy()\n", ''),
    ('P15', P, 'room', 'the way back begun without looking at the boot partition', "    if r['do'] == 'decrypt' and flash_free() < BACK_ROOM:", '    if False:'),
    ('P16', P, 'room', 'the header of a way back that was given up stays in the boot partition',
     "        with flash_open():\n            flash_drop(OUTSIDE, LIST)\n        log(", '        log('),
    ('P17', P, 'parts', 'the copy of the first block is used again after it was erased in part', '        if read_at(self.dev, 0, 6) == MAGIC:\n            first = read_at(self.dev, last, BLOCK)\n',
     "        first = read_at(self.dev, last, BLOCK)\n        if read_at(self.dev, 0, 6) == MAGIC or first[1080:1082] == b'\\x53\\xef':\n"),
    ('P18', P, 'parts', 'a key is asked for where none is left', "        if not any(k.get('type') == 'luks2'", "        if False and not any(k.get('type') == 'luks2'"),
    ('P19', P, 'parts', 'the name of a key that is gone stays', "            if t.get('type', '').startswith('hades-') and not any(", "            if False and not any("),
    ('P25', P, 'parts', 'what says that it is LUKS does not go last', "            write_blocks(self.dev, [(512, first[512:])])\n            write_blocks(self.dev, [(0, first[:512])])\n",
     "            write_blocks(self.dev, [(0, first)])\n"),
    ('P24', P, 'parts', 'a storage that is to grow is mounted as a cut left it', "    if state.get('grow'):\n        run(", "    if False:\n        run("),
    ('P20', P, 'parts', 'the first block of the ext4 stays half written', "        got = run('/usr/sbin/e2fsck', '-f', '-y', dev, may=None).returncode\n", "        got = 0\n"),
    ('P23', P, 'parts', 'its journal is played back, and the ext4 is not checked', '    for _ in range(3):\n        got = run(', '    for _ in range(1):\n        got = run('),
    ('P21', P, 'pin', 'the storage is opened after the key that opened it is gone', "        s.open()\n        try:\n", "        try:\n"),
    ('P22', P, 'pin', 'after a new PIN, the one that is gone is used', "            self.key = new\n            self.remember()\n", "            pass\n"),
    ('P26', P, 'forged', 'the encryption is taken off because the boot partition says so', "        if not sure(s, 'decrypt'):\n            s.stays('not typed')\n", ''),
    ('P27', P, 'forged', 'the encryption is taken off because an add-on asks for it', "        if not sure(s, 'decrypt'):\n            return 'not typed'\n", ''),
    ('P28', P, 'pin', 'it opens by itself because an add-on asks for it', " and s.by != 'tpm' and not sure(s, 'tpm'):", ' and False:'),
    ('P29', P, 'forged', 'it opens by itself because the boot partition says so', "os.path.exists(ASKED) or sure(self, 'tpm'))", 'True)'),
    ('P30', P, 'tpm', 'it opens by itself again because the header says that it did', '        if s.ask().yes(34812, [34841 if pin else 34831]):',
     '        if s.was_here and not pin or s.ask().yes(34812, [34841 if pin else 34831]):'),
    ('P31', P, 'forged', 'any cipher is taken', "            raise Failed('the header of the storage has another cipher')\n", '            pass\n'),
    ('P32', P, 'pause', 'a conversion that nobody with its key began is gone on with', '        if begun and not (proven and all(', '        if False and not (proven and all('),
    ('P33', P, 'pin', 'what the TPM kept of the recovery key is taken away, and not written over',
     "            with flash_open():\n                flash_drop(RECORD)\n            self.sweep()\n",
     "            with flash_open(), contextlib.suppress(OSError):\n                os.unlink(RECORD)\n            self.sweep()\n"),
    ('P34', P, 'forged', 'what a cut left in the free space of the boot partition stays', '            flash_sweep()\n', '            pass\n'),
    ('P35', P, 'pin', 'what a cut in a change of the keys left there stays', "    if cut:\n", '    if False:\n'),
    ('P36', P, 'pin', 'without the PIN that was asked for, it opens by itself', '            elif not pin:\n', '            else:\n'),
    ('P37', P, 'parts', 'the PIN goes because another computer opens it by itself', "any(t.get('computer') in (None, self.computer()) for _, t in luks.tokens(door)):",
     'luks.tokens(door):'),
    ('I1', I, 'allowed', 'the TPM gives the key to a system that was allowed at the computer', '    once | always)\n      hades-tpm close', '    never)\n      hades-tpm close'),
    ('I2', I, 'closed', 'a start without the storage tries to mount it', '    disk="" LIVE=yes\n  elif [ "$dev"', '    LIVE=no\n  elif [ "$dev"'),
    ('I3', I, 'before', 'an update that could not open the storage', '  if [ -n "$HADES_CRYPT_PART" ] && [ ! -f /update$HADES_CRYPT_PROG ]; then', '  if false; then'),
    ('I4', I, 'reset', 'a hard reset leaves an encrypted storage as it is', ' || [ "$part" = $HADES_CRYPT_DEV ]; } || return 0', '; } || return 0'),
    ('I5', I, 'whole', 'the storage stays smaller than its partition', '  hades_crypt_run grow ', '  : hades_crypt_run grow '),
    ('I6', I, 'whole', 'what a cut in the first write of all left stays in the boot partition', ' || [ -e /flash/hades-crypt.new ] ||', ' ||'),
)

if __name__ == '__main__':
    system_start_test.main(World(*sys.argv[1:5]), sys.argv[5:], GROUPS, MUTANTS)
