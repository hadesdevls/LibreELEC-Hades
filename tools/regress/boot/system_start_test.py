#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""system_start_test.py <tree> <build folder> <folder of uml_kernels.sh> <work folder> [<group or mutation>...]

(3.0) What a start does with a system that it can check and with one that it cannot, with the scripts of the boot
partition, and with what was decided at the computer: the init of the tree, whole, in User-Mode Linux (uml_pc.py), with
two releases that are two builds, each with the key of its own kernel, and keys of a computer made here. The firmware,
the seal of the kernel and who is at the computer are the test's (lab_init.sh, and lab_press.c: real input devices of
that kernel); the rest is what an image has. The groups:
  build      the system of the build of the kernel: checked, nothing asked, with Secure Boot and without; so is the one
             of another build, with another key, started by its own kernel
  other      the system of another build with this kernel, with Secure Boot: asked about before anything of it runs,
             with nobody there, and with the devices that must not count: a keyboard that presses Power, Enter and
             arrows without seeing the screen, the same at the place of the power button, a button held down from
             before, a device of a program, a person who types wrong codes; then with the power button and the code
  mine       a system made again by its owner, allowed always: its tree added, signed for this computer, and not asked
             about again until it changes
  plain      the same two without Secure Boot: they start, nothing is asked or written, and it is said
  block      a bit that is not the one that was signed: an error with Secure Boot, read as it is and said without
  torn       a last block, a tree or a file that is not whole: asked about with Secure Boot
  keep       a yes for always that cannot be kept (no key, no room): said, and it starts
  scripts    post-flash.sh, post-sysroot.sh and mount-storage.sh: as always without Secure Boot; with it, each asked
             about once for each content, a "no" kept too
  forged     a list of allowed scripts written from another system, and one whose two copies are damaged
  unseal     every start without the seal: allowed, signed in two copies, one of them damaged, both, taken back
  before     the same as a release before 3.0 kept it, or written without the signature
  full       the same with no room to keep it
  key        that this computer has a key: said in two copies, and what happens where the key is gone
  renewed    the decisions, and a system allowed always, when the key of the computer is changed
Then each mutation of the init, of hades-verity.c and of hades-ask.c (MUTANTS) must fail a check of its group. With
names, only those groups, and only those mutations (all of the groups named, where none is). The last line: ALL PASSED,
or N FAILED."""
import hashlib
import os
import random
import re
import sys
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from uml_pc import INIT, Lab, Pc, Release, get, sha  # noqa: E402

JOBS = int(os.environ.get('REGRESS_JOBS', '6'))
SOURCE = {p: f'packages/sysutils/hades-verity/src/{p}.c' for p in ('hades-verity', 'hades-ask')}
LATE = '''[ -f /usr/blob ] && busybox.lab md5sum /usr/blob
hades-verity state hades-system
echo "SEAL $(cat /dev/.hades_seal)"
echo "SCRIPTS $(cat /dev/.hades_scripts 2>/dev/null | busybox.lab tr '\\n' ' ')"
[ -f /storage/.hades-requests/result ] && busybox.lab sed 's/^/RESULT /' /storage/.hades-requests/result
'''
BLOB = random.Random(30).randbytes(2 << 20)   # (kept as it is in the system: it does not compress)
SCRIPTS = {n: f'echo "SCRIPT {n}" >/dev/console\n'.encode() + more for n, more in (
    ('post-flash.sh', b''), ('post-sysroot.sh', b''), ('mount-storage.sh', b'mount_part "$disk" "/storage" "rw,noatime"\n'))}
UNSEALED = 'every start of LibreELEC Hades without the seal, allowed at the computer\n'
OTHER_BUILD, NOTHING = 'it is not of the same build as the kernel', 'it has nothing to be checked with'


class Caught(Exception):
    pass


class Group:
    """The checks of one run of a group; with a mutation, up to the first that fails."""

    def __init__(self, w, name, init=None, programs=None):
        self.w, self.name, self.init, self.programs = w, name, init, programs
        self.mutant, self.bad, self.good, self.n = bool(init or programs), 0, 0, 0

    def check(self, what, want, got):
        if want == got:
            self.good += 1
        elif self.mutant:
            raise Caught(f'{what}: {got!r}')
        else:
            self.bad += 1
        if not self.mutant:
            print(f'ok   {self.name}: {what}' if want == got else f'FAIL {self.name}: {what}: {got!r} (must be {want!r})', flush=True)

    def release(self, release):
        """That release, with the mutation if there is one."""
        return release.changed(self.init or self.w.init, self.programs) if self.mutant else release

    def pc(self, release, **kw):
        self.n += 1
        return Pc(self.w.lab, f'{self.name}-{id(self)}-{self.n}', self.release(release), **kw)


class World:
    def __init__(self, tree, build, uml, work, late=LATE):
        self.lab = lab = Lab(tree, build, uml, work)
        self.init = get(os.path.join(tree, INIT)).decode()
        extra = (('usr/blob', BLOB), ('lab-late.sh', late))
        self.a = Release(lab, 'A', 'a', self.init, lab.make_system('sys-a', 'LibreELEC Hades A', extra, python=True))
        self.b = Release(lab, 'B', 'b', self.init, lab.make_system('sys-b', 'LibreELEC Hades B', extra, python=True))
        # the system of A as its owner made it again, twice
        self.mine = []
        for n in '1', '2':
            p = lab.path('mine' + n)
            lab.squash(lab.make_system('sys-mine' + n, 'LibreELEC Hades of mine ' + n, extra, python=True), p)
            self.mine.append(get(p))


def where(pc):
    """What a start left: the state for the settings, and what hades-ask answered."""
    return f'{pc.state} | asked {",".join(pc.asked) or "nothing"}'


def ran(pc):
    return ' '.join(re.findall(r'^SCRIPT (\S+)$', pc.log, re.M)) or 'none'


def questions(pc):
    """How many times hades-confirm asked, once the system was there."""
    return len(re.findall(r'asks a person at this computer', pc.log))


def sealed(pc):
    m = re.search(r'^SEAL (.*)$', pc.log, re.M)
    return m and ('sealed' if m[1].strip() == 'sealed' else 'not sealed')


def md5(data):
    return hashlib.md5(data).hexdigest()


def decision(name, text, count=1, sig='-'):
    """A file of a decision as hades-verity.c writes it."""
    body = f'hades-decision 1\nname {name}\ncount {count}\nsize {len(text.encode())}\nsig {sig}\n\n{text}'.encode()
    return body + b'end ' + sha(body).encode() + b'\n'


def build(g):
    for sb in False, True:
        how = 'Secure Boot' if sb else 'no Secure Boot'
        for r in g.w.a, g.w.b:
            pc = g.pc(r, sb=sb)
            g.check(f'{how}, the system {r.name} with its own kernel', (f'started {r.name}', 'build | asked nothing', 0, 'sealed'),
                    (pc.start(), where(pc), questions(pc), sealed(pc)))
            g.check(f'{how}, ... and the kernel says that every block read was good', True, bool(re.search(r'^good$', pc.log, re.M)))


def other(g):
    pc = g.pc(g.w.a, sb=True)
    pc.write('SYSTEM', g.w.b.system)
    g.check('nobody there: it stops, and says why', ('stopped', ['1'], True), (pc.start(), pc.asked, OTHER_BUILD in pc.log))
    for press, words in (('usb', 'a keyboard that presses Power, Enter and arrows'),
                         ('usb-as-power', 'one that says it is at the place of the power button'),
                         ('held', 'a power button held down from before the question'),
                         ('virtual', 'a power button that a program made')):
        g.check(words, ('stopped', ['1']), (pc.start(press), pc.asked))
        g.check('... while Ctrl+Alt+Del starts nothing', ['0'], re.findall(r'LAB CTRL-ALT-DEL (\d)', pc.log))
    g.check('wrong codes: three, and no fourth', ('stopped', ['1'], 3), (pc.start('wrong', ask=9), pc.asked, pc.log.count('That was not the code')))
    g.check('the power button of the computer: it starts', ('started B', 'once | asked 0'), (pc.start('power'), where(pc)))
    g.check('asked again at the next start; the code', ('started B', 'once | asked 0'), (pc.start('once'), where(pc)))
    g.check('... from a keyboard that was unplugged and plugged in again', ('started B', 'once | asked 0'), (pc.start('again', ask=9), where(pc)))
    g.check('the boot partition as it was', sha(g.w.b.system), sha(pc.read('SYSTEM')))


def mine(g):
    w = g.w
    pc = g.pc(w.a, sb=True)
    pc.write('SYSTEM', w.mine[0])
    g.check('allowed always', ('started of mine 1', 'always | asked 3'), (pc.start('always'), where(pc)))
    kept = pc.read('SYSTEM')
    g.check('its content as it was, and the tree after it', (True, True), (kept.startswith(w.mine[0]), len(kept) > len(w.mine[0])))
    g.check('the next start does not ask, and checks it', ('started of mine 1', 'owner | asked nothing'), (pc.start(), where(pc)))
    g.check('on a computer without that key: asked', ('stopped', ['1']), (pc.start(efi='other'), pc.asked))
    g.check('its certificate in a variable that a program can write: asked', ('stopped', ['1']), (pc.start(efi='attr'), pc.asked))
    g.check('its certificate in the second part of the list', ('started of mine 1', 'owner | asked nothing'), (pc.start(efi='two'), where(pc)))
    pc.write('SYSTEM', w.mine[1])
    g.check('changed: asked again, always', ('started of mine 2', 'always | asked 3'), (pc.start('always'), where(pc)))
    g.check('... which holds', ('started of mine 2', 'owner | asked nothing'), (pc.start(), where(pc)))
    g.check('... also in memory (toram)', ('started of mine 2', 'owner | asked nothing'), (pc.start('power', words='toram'), where(pc)))


def plain(g):
    pc = g.pc(g.w.a)
    for words, data, name, why in (('of another build', g.w.b.system, 'B', OTHER_BUILD), ('made again by its owner', g.w.mine[0], 'of mine 1', NOTHING)):
        pc.write('SYSTEM', data)
        g.check(f'a system {words}: it starts, and it is said', (f'started {name}', f'unchecked: {why} | asked nothing', 0),
                (pc.start(), where(pc), questions(pc)))
        g.check('... and the file is as it was', sha(data), sha(pc.read('SYSTEM')))


def block(g):
    w = g.w
    data = bytearray(w.a.system)
    data[w.a.plain.index(BLOB[1 << 20:(1 << 20) + 64])] ^= 1   # (in the middle of a file that the start does not read)
    for sb in True, False:
        how = 'Secure Boot' if sb else 'no Secure Boot'
        pc = g.pc(w.a, sb=sb)
        pc.write('SYSTEM', bytes(data))
        g.check(f'{how}, a changed bit in a file: the rest starts', ('started A', 'build | asked nothing'), (pc.start(), where(pc)))
        read = re.search(r'^([0-9a-f]{32})  /usr/blob', pc.log, re.M)
        g.check(f'{how}, ... that file {"cannot be read" if sb else "is read all the same, as it is"}',
                (not sb, False), (bool(read), bool(read) and read[1] == hashlib.md5(BLOB).hexdigest()))
        g.check(f'{how}, ... and the kernel says that a block did not match', True, bool(re.search(r'^damaged$', pc.log, re.M)))


def torn(g):
    s, n = g.w.a.system, len(g.w.a.plain)
    for what, data, why in (('nothing after it', s[:n], NOTHING),
                            ('its last block damaged', s[:-2000] + bytes([s[-2000] ^ 1]) + s[-1999:], 'what it is checked with is damaged'),
                            ('its tree damaged', s[:n + 100] + bytes([s[n + 100] ^ 1]) + s[n + 101:], 'its content is not the one that was signed'),
                            ('cut short', s[:n - 40960], NOTHING)):
        pc = g.pc(g.w.a, sb=True)
        pc.write('SYSTEM', data)
        g.check(f'{what}: asked before anything of it runs', ('stopped', ['1'], True), (pc.start(), pc.asked, why in pc.log))
        g.check('... with the file let go before', False, 'still holds its file' in pc.log)


def keep(g):
    w = g.w
    for what in 'the computer has no key', 'there is no room for the tree':
        pc = g.pc(w.a, sb=True)
        pc.write('SYSTEM', w.mine[0])
        if 'key' in what:
            pc.store('.hades-secureboot/key', get(w.lab.path('empty.slot')))
        else:
            pc.write('full', b'x' * (pc.room() - 65536))
        g.check(f'always, and {what}: it starts, once, and it is said', ('started of mine 1', 'once | asked 3', True),
                (pc.start('always'), where(pc), 'could not be kept' in pc.log))
        g.check('... the system as it was', sha(w.mine[0]), sha(pc.read('SYSTEM')))


def scripts(g):
    w, all3 = g.w, ' '.join(SCRIPTS)
    pc = g.pc(w.a, flash=SCRIPTS)
    before = pc.names()
    g.check('no Secure Boot: the three run, and nothing is asked', ('started A', all3, 0), (pc.start(), ran(pc), questions(pc)))
    g.check('... nor written but the list of what starts by itself', sorted([*before, 'hades-autorun', 'hades-autorun.2']), pc.names())
    pc = g.pc(w.a, sb=True)
    g.check('Secure Boot, none there: nothing asked or kept', ('started A', 0, False),
            (pc.start(), questions(pc), any(n.startswith('hades-scripts') for n in pc.names())))
    pc = g.pc(w.a, sb=True, flash=SCRIPTS, storage={'.hades-requests/x': ''})
    g.check('Secure Boot, nobody there: none runs, and it starts', ('started A', 'none', 3), (pc.start(), ran(pc), questions(pc)))
    g.check('... the settings are told', [' '.join('no ' + n for n in SCRIPTS)], [s.strip() for s in re.findall(r'^SCRIPTS (.*)$', pc.log, re.M)])
    g.check('... the next start does not ask again', ('started A', 'none', 0), (pc.start(), ran(pc), questions(pc)))
    pc.store('.hades-requests/scripts', b'ask\n')
    g.check('... unless the settings ask for it: a yes, and it starts again', ('restarts', 'none', 3), (pc.start('power'), ran(pc), questions(pc)))
    g.check('... and from then on they run, and nothing is asked', ('started A', all3, 0), (pc.start(), ran(pc), questions(pc)))
    pc.write('post-flash.sh', SCRIPTS['post-flash.sh'] + b'echo "SCRIPT of somebody" >/dev/console\n')
    g.check('one that was changed does not run, the others do', ('started A', 'post-sysroot.sh mount-storage.sh', 1), (pc.start(), ran(pc), questions(pc)))
    g.check('without Secure Boot in the firmware they run as always', ('started A', 'post-flash.sh of post-sysroot.sh mount-storage.sh', 0),
            (pc.start(secureboot=False), ' '.join(re.findall(r'^SCRIPT (\S+)', pc.log, re.M)), questions(pc)))
    pc.write('post-flash.sh', SCRIPTS['post-flash.sh'])
    g.check('as it was before: asked, since the "no" is of the other content', ('restarts', 1), (pc.start('power'), questions(pc)))
    g.check('... and it runs', ('started A', all3, 0), (pc.start(), ran(pc), questions(pc)))


def forged(g):
    names = 'hades-scripts', 'hades-scripts.2'
    listed = decision(names[0], ''.join(f'run {sha(d)} {n}\n' for n, d in SCRIPTS.items()))
    for what, data in ('written from another system, without the signature', listed), ('damaged', listed[:-3]):
        pc = g.pc(g.w.a, sb=True, flash={**SCRIPTS, **{n: data for n in names}})
        g.check(f'the list {what}: none runs, asked, and it starts', ('started A', 'none', 3), (pc.start(), ran(pc), questions(pc)))


def unseal(g):
    w, names = g.w, ('hades-unsealed', 'hades-unsealed.2')
    pc = g.pc(w.a, sb=True, storage={'.hades-requests/unseal': 'always\n'})
    g.check('asked for, nobody there: sealed', ('started A', 'sealed', 1), (pc.start(), sealed(pc), questions(pc)))
    pc.store('.hades-requests/unseal', b'always\n')
    g.check('with a yes', ('started A', 'not sealed', 1), (pc.start('power'), sealed(pc), questions(pc)))
    kept = {n: pc.read(n) for n in names}
    g.check('... in two copies, signed', [True, True], [bool(d) and b'\nsig -\n' not in d for d in kept.values()])
    g.check('... and the next starts do not ask', ('started A', 'not sealed', 0), (pc.start(), sealed(pc), questions(pc)))
    pc.write('SYSTEM', w.b.system)
    g.check('... nor about a system that cannot be checked, which is said', ('started B', f'unsealed: {OTHER_BUILD} | asked nothing'), (pc.start(), where(pc)))
    pc.write('SYSTEM', w.a.system)
    pc.write(names[0], kept[names[0]][:100])
    g.check('one copy damaged: the other says it', ('started A', 'not sealed', 0), (pc.start(), sealed(pc), questions(pc)))
    pc.write(names[1], b'')
    g.check('both damaged: it starts, sealed, and nothing is asked', ('started A', 'sealed', 0), (pc.start(), sealed(pc), questions(pc)))
    pc = g.pc(w.a, sb=True, flash=kept, storage={'.hades-requests/seal': 'always\n'})
    g.check('taken back: without a question', ('started A', 'sealed', 0), (pc.start(), sealed(pc), questions(pc)))
    g.check('... and no copy is left', [], [n for n in pc.names() if n in names])


def before(g):
    old = {'hades-unsealed': UNSEALED.encode()}
    bare = {n: decision('hades-unsealed', UNSEALED) for n in ('hades-unsealed', 'hades-unsealed.2')}
    for what, files in ('chosen before 3.0', old), ('written without the signature', bare):
        pc = g.pc(g.w.a, flash=files)
        g.check(f'no Secure Boot, {what}: as it was', ('started A', 'not sealed', 0), (pc.start(), sealed(pc), questions(pc)))
        pc = g.pc(g.w.a, sb=True, flash=files)
        yes = g.pc(g.w.a, sb=True, flash=files)
        g.check(f'Secure Boot, {what}: asked, nobody there: sealed', ('started A', 'sealed', 1), (pc.start(), sealed(pc), questions(pc)))
        g.check('... and not asked again', ('started A', 'sealed', 0), (pc.start(), sealed(pc), questions(pc)))
        g.check(f'Secure Boot, {what}: asked, a yes', ('started A', 'not sealed', 1), (yes.start('power'), sealed(yes), questions(yes)))
        g.check('... and not asked again', ('started A', 'not sealed', 0), (yes.start(), sealed(yes), questions(yes)))
    for n in bare:
        bare[n] = bare[n].replace(b'end ', b'end 0')[:-2] + b'\n'
    pc = g.pc(g.w.a, flash=bare)
    g.check('both copies with a sum that is not theirs: sealed', ('started A', 'sealed', 0), (pc.start(), sealed(pc), questions(pc)))
    pc = g.pc(g.w.a, flash={'hades-unsealed': b'something else\n'})
    g.check('a file of that name that says something else: sealed', ('started A', 'sealed', 0), (pc.start(), sealed(pc), questions(pc)))


def full(g):
    pc = g.pc(g.w.a, sb=True, storage={'.hades-requests/unseal': 'always\n'})
    pc.write('full', b'x' * pc.room())
    g.check('no room to keep it: not in force, said, and it starts', ('started A', 'sealed', True),
            (pc.start('power'), sealed(pc), 'RESULT unseal always: failed' in pc.log))


def key(g):
    lab, names = g.w.lab, ['hades-sb-key', 'hades-sb-key.2']
    pc = g.pc(g.w.a, sb=True)
    pc.start()
    g.check('said in two copies', names, [n for n in pc.names() if n in names])
    said = pc.read(names[0])
    pc.store('.hades-secureboot/key', get(lab.path('empty.slot')))
    g.check('the key is gone, nobody there: it stops', ('stopped', 1), (pc.start(), questions(pc)))
    for n in names:
        pc.write(n, said[:40])
    g.check('... also with both copies damaged', ('stopped', 1), (pc.start(), questions(pc)))
    g.check('... with a yes it starts', ('started A', 1), (pc.start('power'), questions(pc)))
    g.check('... and it is not asked again', ('started A', 0), (pc.start(), questions(pc)))
    pc = g.pc(g.w.a, sb=True, flash={names[0]: hashlib.md5(get(lab.path('pc.cer'))).hexdigest().encode() + b'\n'})
    pc.store('.hades-secureboot/key', get(lab.path('empty.slot')))
    g.check('as a release before 3.0 said it: it stops too', ('stopped', 1), (pc.start(), questions(pc)))


def renewed(g):
    lab, w = g.w.lab, g.w
    pc = g.pc(w.a, sb=True, flash=SCRIPTS)
    pc.write('SYSTEM', w.mine[0])
    pc.start('always')
    g.check('a system allowed always, and scripts allowed', ('started of mine 1', 'owner | asked nothing', 'restarts'),
            (pc.start(), where(pc), again(pc)))
    # the start that changes the key: hades-sb-renew has the new key and certificate in their places, which is all that
    # hades_decisions_again looks at
    got = pc.start(extra=(('lab.renew', 0o100644, b''), ('lab.new.cer', 0o100644, get(lab.path('other.cer'))),
                          ('lab.new.slot', 0o100600, get(lab.path('other.slot')))))
    g.check('the start in which the key of the computer is changed', 'started of mine 1', got)
    pc.write('KERNEL', lab.sign(w.a.kernel, 'other'))
    g.check('the next one, with the new certificate alone: nothing is asked', ('started of mine 1', 'owner | asked nothing', ' '.join(SCRIPTS), 0),
            (pc.start(efi='other', who='other'), where(pc), ran(pc), questions(pc)))


def again(pc):
    pc.store('.hades-requests/scripts', b'ask\n')
    return pc.start('power')


GROUPS = {f.__name__: f for f in (build, other, mine, plain, block, torn, keep, scripts, forged, unseal, before, full, key, renewed)}
I, V, A = 'init', 'hades-verity', 'hades-ask'
# (its name, the file, the group that must fail, what is wrong, the text and what is in its place)
MUTANTS = (
    ('I1', I, 'block', 'a changed block is read with Secure Boot', '[ "$HADES_DRIVE_SB" = yes ] || ignore=ignore', 'ignore=ignore'),
    ('I2', I, 'block', 'a changed block is an error without it', '[ "$HADES_DRIVE_SB" = yes ] || ignore=ignore', ':'),
    ('I3', I, 'other', 'nobody is asked', '      case $rc in\n        0) HADES_SYSTEM_IS=once ;;', '      case 0 in\n        0) HADES_SYSTEM_IS=once ;;'),
    ('I4', I, 'plain', 'asked without Secure Boot', '    if [ "$HADES_DRIVE_SB" != yes ]; then\n      HADES_SYSTEM_IS="unchecked', '    if false; then\n      HADES_SYSTEM_IS="unchecked'),
    ('I5', I, 'mine', 'always is not kept', '  if [ "$HADES_SYSTEM_KEEP" != yes ]; then', '  if true; then'),
    ('I6', I, 'keep', 'a yes that could not be kept says always', '    HADES_SYSTEM_IS=once\n    echo "$HADES_SYSTEM_IS" >/dev/.hades_system\n', ''),
    ('I7', I, 'unseal', 'asked with the starts without the seal chosen', '    elif hades_unsealed_always; then\n      HADES_SYSTEM_IS="unsealed', '    elif false; then\n      HADES_SYSTEM_IS="unsealed'),
    ('I8', I, 'scripts', 'the scripts are never asked about', '  hades_drive_setup\n  [ "$HADES_DRIVE_SB" = yes ] || return 0\n  if [ -z "$HADES_SCRIPTS_READ" ]', '  return 0\n  if [ -z "$HADES_SCRIPTS_READ" ]'),
    ('I9', I, 'scripts', 'a script is allowed by its name', 'grep -qxF "run $sum $1"', 'grep -q "^run .* $1\\$"'),
    ('I10', I, 'scripts', 'a "no" is not kept', 'grep -qxF "no $sum $1"', 'grep -qxF "no"'),
    ('I11', I, 'forged', 'the signature of a decision is not asked for', '    hades_with_efivars hades-verity get "$d" "$1"', '    hades-verity get "$d" "$1"'),
    ('I12', I, 'before', 'a file of before 3.0 is taken with Secure Boot', '\n    [ $rc != 4 ] || [ "$HADES_DRIVE_SB" != yes ] || rc=3\n', '\n'),
    ('I13', I, 'before', 'one that was not allowed again stays', '    hades_decision_drop hades-unsealed\n    hades_seal_say "every start', '    hades_seal_say "every start'),
    ('I14', I, 'before', 'any file of that name counts', '[ "$t" = "$HADES_UNSEALED_TEXT" ] && HADES_UNSEALED_IS=yes', 'HADES_UNSEALED_IS=yes'),
    ('I15', I, 'full', 'in force though it was not kept', '  [ $rc = 0 ] || [ $rc = 5 ]\n}\n\n# The lines', '  true\n}\n\n# The lines'),
    ('I16', I, 'key', 'both copies damaged say that there is no key', '    2) echo damaged ;;', '    2) ;;'),
    ('I17', I, 'renewed', 'the scripts keep the signature of the old key', '  HADES_AGAIN_SCRIPTS=$(hades_decision_lines hades-scripts)\n', ''),
    ('I18', I, 'renewed', 'the system keeps the signature of the old key', '    hades_flash_open hades-verity seal "/sysroot/flash/$IMAGE_SYSTEM"', '    : "/sysroot/flash/$IMAGE_SYSTEM"'),
    ('V1', V, 'other', 'the kernel is not given the signature', 'i = (ignore ? 1 : 0) + (f.owner ? 0 : 2);', 'i = ignore ? 1 : 0; f.owner = true;'),
    ('V2', V, 'mine', 'a list that a program can write is believed', 'memcmp(b, "\\x06\\0\\0\\0", 4)', 'false'),
    ('V3', V, 'mine', 'the certificate need not be of this computer', 'cert && enrolled(efivars, cert, cn)', 'cert && efivars'),
    ('V4', V, 'unseal', 'one copy is kept', '\tdone += copy_write(dir, name, !first, out, at);\n', '\tdone++;\n'),
    ('V5', V, 'before', 'a damaged copy is read', 'memcmp(d->raw + at + d->n, "end ", 4) ||', 'false &&'),
    ('V6', V, 'mine', 'only the first part of the list is read', 'k < 64; k++) {\n\t\tif (k)', 'k < 1; k++) {\n\t\tif (k)'),
    ('V7', V, 'torn', 'the program waits for itself to let the file go', '\tclose(loop);\n\tmemset', '\tmemset'),
    ('A1', A, 'other', 'the power key of a keyboard counts', 'd->power = bus == BUS_HOST && bit(keys, KEY_POWER) &&', 'd->power = bit(keys, KEY_POWER) || 0 &&'),
    ('A2', A, 'other', 'the place alone makes a power button', 'd->power = bus == BUS_HOST && ', 'd->power = '),
    ('A3', A, 'other', 'a device of a program counts', '\tif (bus == BUS_VIRTUAL)\n\t\treturn;\n', '\tif (bus == BUS_VIRTUAL)\n\t\tbus = BUS_HOST;\n'),
    ('A4', A, 'other', 'a button held down counts', 'if (e[k].value != 1 || bit(d->held, key))', 'if (0)'),
    ('A5', A, 'other', 'wrong codes without end', '--tries ?', 'tries ?'),
    ('A6', A, 'other', 'Ctrl+Alt+Del starts the computer again', '\tset(proc, "ctrl-alt-del", "0", cad, sizeof(cad));\n', '\tset(proc, "ctrl-alt-del", "", cad, sizeof(cad));\n'),
    ('A7', A, 'other', 'a keyboard plugged in again is not looked at', '\tdev[i] = dev[--devs];\n', '\tdev[i].fd = -1;\n'),
)


def main(w, only, groups, all_mutants):
    """The groups and the mutations of a test of the lab (own_start_test.py has its own), and its last line."""
    names = [n for n in only if n in groups] or list(groups)
    mutants = [m for m in all_mutants if m[0] in only] or [m for m in all_mutants if m[2] in names]
    bad = good = 0

    def one(name):
        g = Group(w, name)
        try:
            groups[name](g)
        except Exception as e:  # (a group that breaks is a failure of its own, and the others go on)
            g.bad += 1
            print(f'FAIL {name}: {type(e).__name__}: {e}', flush=True)
        return g.bad, g.good

    def mutant(m):
        name, where_, group, words, text, other_text = m
        sources = {**SOURCE, **getattr(w, 'SOURCE', {})}
        source = w.init if where_ == I else get(os.path.join(w.lab.tree, sources[where_])).decode()
        if source.count(text) != 1:
            return f'MUTATION {name} not caught: its text is {source.count(text)} times in {where_}'
        source = source.replace(text, other_text)
        try:
            if where_ == I:
                g = Group(w, group, init=source)
            elif where_ not in SOURCE:
                # (a program of the system: the test makes one with it)
                g = Group(w.with_program(name, source), group, init=w.init)
            else:
                flags = ('-Wno-error', '-w')
                g = Group(w, group, programs={where_: w.lab.compile(None, f'{where_}-{name}', *flags, text=source)})
            groups[group](g)
        except Caught as e:
            return f'mutation {name} caught ({words}): {str(e)[:120]}'
        except Exception as e:
            return f'MUTATION {name} not caught: {type(e).__name__}: {e}'
        return f'MUTATION {name} not caught ({words})'

    with ThreadPoolExecutor(JOBS) as pool:
        for b, n in pool.map(one, names):
            bad, good = bad + b, good + n
        for line in pool.map(mutant, mutants):
            print(line, flush=True)
            bad, good = bad + (' not caught' in line.split(':')[0] or line.startswith('MUTATION')), good + line.startswith('mutation')
    print(f'{bad} FAILED of {bad + good}' if bad else f'ALL PASSED: {good} checks')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main(World(*sys.argv[1:5]), sys.argv[5:], GROUPS, MUTANTS)
