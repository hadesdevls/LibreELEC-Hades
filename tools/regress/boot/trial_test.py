#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""trial_test.py <tree> <build folder> <folder of uml_kernels.sh> <work folder> [<name of a case or mutation>...]

(3.1) An update on trial (hades_trial_open and what follows it in the init): a new version that does not get to show its
interface gives way to the one before by itself. The init of each release, whole, in User-Mode Linux (uml_pc.py, lab_init.sh); a
version "lives" where the storage has a file with its name (the settings say so in a real system: hades_protect.interface_up).
  - what a person sees: the version that lives stays and leaves its copy; the one that does not gives way at its fourth start, or
    is tried once more where somebody asks for it; what Secure Boot, a withdrawn version, a copy that is not whole, a version that
    knows nothing of a trial, an update over a version on trial, a storage without room and the request of a person change of it;
  - the power cut at every step of the update, of going back and of the first start after it, as system_cut_test.py makes them:
    from each of those disks a version starts, whole; going back always ends with the version before, and nothing of it is left.
Then each of the mutations (MUTANTS) must fail in its case. The last line: ALL PASSED, or N FAILED."""
import hashlib
import os
import re
import sys
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from system_cut_test import asked, cuts_of, steps_of  # noqa: E402
from uml_pc import INIT, Lab, Pc, Release, get  # noqa: E402

JOBS = int(os.environ.get('REGRESS_JOBS', '5'))
A, B, C, O = 'LibreELEC (Hades 3.1): a', 'LibreELEC (Hades 3.2): b', 'LibreELEC (Hades 3.3): c', 'LibreELEC (Hades 3.0): o'
# (what the client of the update channel says of the version to go back to)
CLIENT = '''import os, sys
if sys.argv[1] == 'check-back':
    old = open('/storage/withdrawn').read().split() if os.path.exists('/storage/withdrawn') else []
    print('hades_update: release', sys.argv[2], 'is' if sys.argv[2] in old else 'is not', 'withdrawn')
    sys.exit(sys.argv[2] in old)
'''
# (the first program of the system: the interface came up, where the storage says that this version lives)
LATE = 'case " $(cat /storage/lives 2>/dev/null) " in *" ${PRETTY_NAME##* } "*) echo 0 >/storage/.hades-starts ;; esac\n'
# (update.sh of a release: the boot files are of the version that put them there)
BOOT_FILES = '''. $SYSTEM_ROOT/etc/os-release
mount -o remount,rw $BOOT_ROOT
echo "${PRETTY_NAME##* } ${HADES_GOING_BACK:-no}" >$BOOT_ROOT/bootfiles.new && sync $BOOT_ROOT/bootfiles.new && mv $BOOT_ROOT/bootfiles.new $BOOT_ROOT/bootfiles
mount -o remount,ro $BOOT_ROOT
'''
THEME = 'if [ -f "${prefix}/hades-trial/trial.cfg" ]; then source "${prefix}/hades-trial/trial.cfg"; fi\n'


class World:
    def __init__(self, tree, build, uml, work):
        self.lab = lab = Lab(tree, build, uml, work)
        self.init = get(os.path.join(tree, INIT)).decode()
        self.releases = {}
        for name, kernel, words, serial, knows in ('a', 'a', A, 31, True), ('b', 'b', B, 32, True), ('c', 'a', C, 33, True), ('o', 'a', O, 30, False):
            files = [('usr/lib/libreelec/lab-client.py', CLIENT.encode()), ('lab-late.sh', LATE.encode()),
                     ('usr/share/bootloader/update.sh', BOOT_FILES.encode()), ('usr/share/grub/hades/theme.cfg', THEME.encode()),
                     ('usr/share/hades/update/release-serial', b'%d\n' % serial)]
            if knows:
                files.append(('usr/lib/libreelec/hades-trial', b'#!/bin/sh\n', 0o755))
            self.releases[name] = Release(lab, name, kernel, self.init, lab.make_system('sys-' + name, words, files, python=True))
        self.n = 0

    def pc(self, first='a', to='b', sb=False, init=None, lives='a', conf='', **more):
        self.n += 1
        rs = {n: r.changed(init, None) if init else r for n, r in self.releases.items()}
        pc = Pc(self.lab, f'trial-{self.n}', rs[first], sb=sb, releases=rs.values(), size=160, room=400,
                storage={'.hades-starts': b'0\n', 'lives': lives.encode() + b'\n', **more.pop('storage', {})}, **more)
        pc.conf = 'LAB_UPDATE=yes\nLAB_TRIAL=yes\n' + conf
        pc.rs = rs
        if to:
            pc.update(rs[to])
        return pc


def text(pc, name):
    return (pc.read(name) or b'').decode('ascii', 'replace')


def count(pc):
    return (pc.stored('.hades-starts') or b'').decode().strip()


def copy_of(pc):
    """The release of the copy in the storage, whole; '' where there is none."""
    k, s = pc.stored('.hades-before/KERNEL'), pc.stored('.hades-before/SYSTEM')
    if not k and not s:
        return ''
    return next((n for n, r in pc.rs.items() if s == r.system and pc.lab.hash(k) == r.hash), 'not whole')


def result(pc):
    return (pc.stored('.cache/hades-update/last-update-result') or b'').decode().split('\n')[:2]


def left(pc):
    """What a trial leaves, on the boot partition and in the storage"""
    out = [n for n in pc.names() if n.startswith('.hades-') or n.endswith('.new')]
    if pc.read('EFI/BOOT/hades-trial/starts') is not None:
        out.append('hades-trial')
    if copy_of(pc):
        out.append('copy ' + copy_of(pc))
    return out


def is_on(pc, name):
    return pc.on_flash() == (name, name)


def version(got):
    m = re.search(r'started .*: (\w)$', got)
    return m[1] if m else got


def other(pc, name):
    """the same computer once more: a name of its own among the scenes that run at the same time"""
    return pc.copy(f'{os.path.basename(pc.dir)[3:]}-{name}')


def until(pc, press='', most=6, **more):
    """starts until a system runs: the starts, each as the version or what came of it"""
    out = []
    while len(out) < most:
        out.append(version(pc.start(press, **more)))
        if out[-1] != 'restarts':
            break
    return out


def many(pc, n, press=''):
    """n sessions, the restarts that the init makes left out"""
    return ''.join(until(pc, press)[-1] for _ in range(n))


SCENES = {}


def scene(f):
    SCENES[f.__name__] = f
    return f


@scene
def lives(w, init):
    """a version that shows its interface stays, and the one before is kept while there is room"""
    pc = w.pc(init=init, lives='a b')
    yield 'installed', until(pc), ['restarts', 'b']
    yield 'on trial, with the copy of the version before', (pc.names()[0:1], copy_of(pc), pc.asked), (['.hades-trial'], 'a', [])
    record = text(pc, '.hades-trial')
    yield 'its record', [re.search(rf'^{k} (.*)$', record, re.M)[1] for k in ('TRIAL', 'VERSION', 'SERIAL', 'NEW-VERSION', 'NEW-SERIAL')], \
        ['failed', '3.1', '31', '3.2', '32']
    yield 'the next start closes the trial', (until(pc), left(pc), is_on(pc, 'b')), (['b'], ['.hades-kept', 'copy a'], True)
    yield 'and nothing changes after it', (many(pc, 4), left(pc), result(pc)), ('bbbb', ['.hades-kept', 'copy a'], [''])
    pc.update(pc.rs['c'])
    pc.store('lives', b'a b c\n')
    yield 'the next update has a trial of its own, with the last one that lived', (until(pc), copy_of(pc), left(pc)), \
        (['restarts', 'c'], 'b', ['.hades-trial', 'copy b'])
    pc.conf += 'LAB_ROOM=99999999\n'
    yield 'with no room to spare the copy goes', (many(pc, 2), left(pc)), ('cc', [])


@scene
def fails(w, init):
    """a version that never shows its interface gives way at its fourth start, with nobody there, once"""
    pc = w.pc(init=init)
    yield 'three starts', many(pc, 3), 'bbb'
    yield 'the count of them', (count(pc), is_on(pc, 'b')), ('3', True)
    quiet = other(pc, 'quiet')
    quiet.store('lives', b'none\n')
    yield 'the starts of the version that comes back are counted from none', (until(quiet), count(quiet)), (['restarts', 'a'], '1')
    yield 'the fourth goes back, and the version before runs', (until(pc), is_on(pc, 'a')), (['restarts', 'a'], True)
    yield 'nothing of it is left', left(pc), []
    yield 'its boot files are its own, and say that it was going back', text(pc, 'bootfiles'), 'a yes\n'
    yield 'what the settings are told', result(pc), ['hades-update-result-1 went-back-failed 32', '3.2, 3.1']
    yield 'and it stays', (many(pc, 5), left(pc), pc.asked), ('aaaaa', [], [])
    pc.store('lives', b'none\n')
    yield 'a version before that fails too goes nowhere', (many(pc, 5)[:3], is_on(pc, 'a')), ('aaa', True)


@scene
def once_more(w, init):
    """who is at the computer tries the new version once more"""
    pc = w.pc(init=init)
    many(pc, 3)
    pc.conf += 'LAB_ENTER=5\n'
    typed = other(pc, 'typed')
    yield 'what was typed before the question is no answer', until(typed), ['restarts', 'a']
    pc.conf += 'LAB_ENTER=7\n'
    yield 'the new version starts', (until(pc), left(pc), count(pc)), (['b'], ['.hades-trial', 'copy a'], '3')
    pc.conf += 'LAB_ENTER=0\n'
    lived = other(pc, 'lived')
    lived.store('lives', b'b\n')
    yield 'and is asked about again at the next', until(pc), ['restarts', 'a']
    lived.conf += 'LAB_ENTER=7\n'
    yield 'unless it lived', (many(lived, 2), left(lived)), ('bb', ['.hades-kept', 'copy a'])


@scene
def secure_boot(w, init):
    """with Secure Boot, going back needs the yes at the computer, each time"""
    pc = w.pc(init=init, sb=True)
    yield 'three starts', (many(pc, 3), pc.asked), ('bbb', [])
    alone = other(pc, 'alone')
    yield 'nobody there: the new one stays', (until(alone), left(alone), asked(alone) > 0, count(alone)), \
        (['b'], ['.hades-trial', 'copy a'], True, '3')
    yield 'and it is asked again', (until(alone), asked(alone) > 0), (['b'], True)
    yield 'a yes, once, and the version before is signed again', until(pc, 'power'), ['restarts', 'a']
    yield 'it is whole, and nothing is left', (pc.on_flash(), left(pc), text(pc, 'bootfiles')), (('a', 'a'), [], 'a yes\n')


@scene
def withdrawn(w, init):
    """a version before that the update channel withdrew does not come back by itself"""
    pc = w.pc(init=init, storage={'withdrawn': b'31\n'})
    many(pc, 3)
    alone = other(pc, 'alone')
    yield 'nobody there: the new one stays', (until(alone), asked(alone) > 0), (['b'], True)
    yield 'with a yes it comes back', until(pc, 'power'), ['restarts', 'a']


@scene
def not_whole(w, init):
    """a copy that is not whole is never written"""
    pc = w.pc(init=init)
    many(pc, 3)
    system = bytearray(pc.stored('.hades-before/SYSTEM'))
    system[len(system) // 2] ^= 1
    pc.store('.hades-before/SYSTEM', bytes(system))
    yield 'the new version stays, and the trial is over', (until(pc)[-1:], is_on(pc, 'b'), left(pc)), (['b'], True, [])


@scene
def unknowing(w, init):
    """a version that knows nothing of a trial gets none, nor does an update over a version that did not live"""
    pc = w.pc(first='a', to='o', init=init)
    yield 'installed, with nothing kept', (until(pc), left(pc), many(pc, 4)), (['restarts', 'o'], [], 'oooo')
    pc = w.pc(init=init, lives='none', storage={'.hades-starts': b'2\n'})
    yield 'over one that did not live', (until(pc), left(pc)), (['restarts', 'b'], [])
    pc = w.pc(init=init)
    pc.write('hades-protection', None)
    pc.store('.config/system.d/kodi.service', b'')
    yield 'a plain file of the person changes nothing', (until(pc), left(pc)), (['restarts', 'b'], ['.hades-trial', 'copy a'])


@scene
def over_a_trial(w, init):
    """an update over a version on trial that did not live: the one that lived stays the one to go back to"""
    pc = w.pc(init=init)
    many(pc, 2)
    pc.update(pc.rs['c'])
    yield 'installed', (until(pc), copy_of(pc), count(pc)), (['restarts', 'c'], 'a', '1')
    yield 'its record', re.findall(r'^(?:VERSION|NEW-VERSION|NEW-SERIAL) (.*)$', text(pc, '.hades-trial'), re.M), ['3.1', '3.3', '33']
    yield 'and going back', (many(pc, 2), until(pc), result(pc), left(pc)), \
        ('cc', ['restarts', 'a'], ['hades-update-result-1 went-back-failed 33', '3.3, 3.1'], [])


@scene
def by_hand(w, init):
    """a person asks for the version before: with a file on the boot partition, or in the settings"""
    pc = w.pc(init=init, lives='a b')
    many(pc, 2)
    pc.write('GO-BACK.TXT', b'')
    alone = other(pc, 'alone')
    yield 'nobody there: nothing changes, and the file is used up', (until(alone), left(alone), 'GO-BACK.TXT' in alone.names(), result(alone)[0][:29]), \
        (['b'], ['.hades-kept', 'copy a'], False, 'hades-update-result-1 other 0')
    yield 'and it is not asked again', (until(alone), asked(alone) > 0), (['b'], False)
    settings = other(alone, 'settings')
    yield 'with a yes the version before comes back', (until(pc, 'power'), is_on(pc, 'a'), left(pc)), (['restarts', 'a'], True, [])
    yield 'and the settings know that it was asked for', result(pc), ['hades-update-result-1 went-back-asked 32', '3.2, 3.1']
    settings.store('.hades-requests/back', b'before\n')
    yield 'the request of the settings', (until(settings, 'power'), is_on(settings, 'a')), (['restarts', 'a'], True)
    pc.folder('go-back')
    yield 'with nothing kept', (until(pc, 'power'), 'go-back' in pc.names(), is_on(pc, 'a')), (['a'], False, True)
    pc.folder('go-back things')
    pc.write('go-back things/letter.txt', b'mine')
    yield 'a folder of the person is not one', (until(pc, 'power'), pc.read('go-back things/letter.txt')), (['a'], b'mine')


@scene
def not_counted(w, init):
    """a start that shows no interface on purpose is not counted"""
    pc = w.pc(init=init)
    until(pc)
    # (the entry that the menu starts by itself, so that nobody has to allow the line at the computer)
    menu = pc.read('EFI/BOOT/grub.cfg').decode()
    pc.write('EFI/BOOT/grub.cfg', menu.replace(pc.line, pc.line + ' textmode').encode())
    yield 'the console, five times', (''.join(version(pc.start(words='textmode')) for _ in range(5)), count(pc)), ('bbbbb', '1')
    pc.write('EFI/BOOT/grub.cfg', menu.encode())
    pc.store('.cache/reset_soft', b'')
    yield 'a reset', (many(pc, 2), count(pc)), ('bb', '1')
    pc.store('.cache/reset_soft', None)
    pc.store('.restore/2026.tar', b'')
    yield 'a restore', (many(pc, 1), count(pc)), ('b', '1')


@scene
def kernel(w, init):
    """a new kernel that never gets to its init: GRUB starts the one of before, which goes back"""
    pc = w.pc(init=init, conf='LAB_EFI=yes\n')
    got = version(pc.start())
    cfg, env = text(pc, 'EFI/BOOT/hades-trial/trial.cfg'), pc.read('EFI/BOOT/hades-trial/starts') or b''
    yield 'installed, with the kernel of before for GRUB', (got, pc.lab.hash(pc.read('EFI/BOOT/hades-trial/KERNEL') or b'') == pc.rs['a'].hash), ('restarts', True)
    line = re.search(r"^  linux \"\$\{prefix\}/hades-trial/KERNEL\" (.*)$", cfg, re.M)
    yield 'its line has the words of the start of before', line and line[1].replace("'", ''), pc.line + ' hades_before'
    yield 'and its count is an environment block', (len(env), env[:25], set(env[25:])), (1024, b'# GRUB Environment Block\n', {35})
    fresh = other(pc, 'fresh')
    yield 'a kernel that gets to its init takes them away', (until(fresh), left(fresh)), (['b'], ['.hades-trial', 'copy a'])
    late = other(pc, 'late')
    start = dict(words='hades_before', kernel='EFI/BOOT/hades-trial/KERNEL')
    yield 'the kernel of before goes back at once', (version(pc.start(**start)), pc.on_flash()), ('restarts', ('a', 'a'))
    yield 'and its version runs', (until(pc), left(pc), result(pc)), (['a'], [], ['hades-update-result-1 went-back-failed 32', '3.2, 3.1'])
    again = other(late, 'again')
    again.conf += 'LAB_ENTER=7\n'
    yield 'once more, where somebody wants it', (version(again.start(**start)), (again.read('EFI/BOOT/hades-trial/starts') or b'')[25:40], again.on_flash()), \
        ('restarts', b'hades_never=xx\n', ('b', 'b'))
    late.write('.hades-trial', None)
    yield 'with no record it gives way to the kernel of the system', (version(late.start(**start)), until(late), left(late)), ('restarts', ['b'], [])


def ended(pc, most=6):
    """after a cut: starts until a system runs, and what is wrong of what is there then"""
    got = until(pc, most=most)
    name = got[-1]
    if not is_on(pc, name):
        return f'{got}; {pc.on_flash()}', name
    rest = left(pc)
    if name == 'a':
        # (what the start of a cut left for the next one is gone at it)
        return (None if not rest else f'{got}: left {rest}'), name
    ok = rest == ['.hades-trial', 'copy a'] and 'VERSION 3.1' in text(pc, '.hades-trial')
    return (None if ok else f'{got}: left {rest}'), name


@scene
def cut_update(w, init, only=None):
    """the power cut at every step of the end of an update"""
    pc = w.pc(init=init, conf='LAB_EFI=yes\n', fsck=True)
    whole = pc.copy('cut-update-whole')
    got, steps = steps_of(whole)
    yield 'whole', got, 'restarts'
    # (what is before the journal is done with is of system_cut_test.py)
    first = next((int(n) for n, t in steps if 'hades-before' in t), len(steps))
    at = [(n, t) for n, t in steps if int(n) >= first - 1 and (not only or re.search(only, t))]
    print(f'     cut_update: {len(at)} of {len(steps)} steps', flush=True)
    yield 'the steps are there', len(at) > 0, True
    ends = {}
    for n, how, t, wrong in cuts_of(pc, at, 'cu', lambda p: ended(p), w.pool):
        wrong, name = wrong if isinstance(wrong, tuple) else (wrong, None)
        ends[name] = ends.get(name, 0) + 1
        yield f'{n} ({how}) {t[:80]}', wrong, None
    print(f'     cut_update: {ends}', flush=True)


def cut_of_back(name, sb, after):
    def run(w, init, only=None):
        pc = w.pc(init=init, sb=sb, fsck=True)
        many(pc, 3)
        if after:
            pc.start('power' if sb else '')
        person = 'power' if sb else ''
        whole = pc.copy(name + '-whole')
        got, steps = steps_of(whole, person)
        yield 'whole', version(got), 'a' if after else 'restarts'
        steps = [(n, t) for n, t in steps if not only or re.search(only, t)]
        print(f'     {name}: {len(steps)} steps', flush=True)
        yield 'the steps are there', len(steps) > 0, True

        def check(p):
            got = until(p, person)
            # (the count of a cut start says 3 or less: what is left of the starts of the new version)
            for _ in range(3):
                if got[-1] != 'b':
                    break
                got += until(p, person)
            return None if got[-1] == 'a' and is_on(p, 'a') and not left(p) and text(p, 'bootfiles') == 'a yes\n' else \
                f'{got}; {p.on_flash()}; left {left(p)}; boot files {text(p, "bootfiles")!r}; {p.said[-200:]}'
        for n, how, t, wrong in cuts_of(pc, steps, name[:2] + str(int(sb)) + str(int(after)), check, w.pool, person):
            yield f'{n} ({how}) {t[:80]}', wrong, None
    run.__doc__ = f'the power cut at every step of {"the first start of the version before" if after else "going back"}{", with Secure Boot" if sb else ""}'
    SCENES[name] = run


cut_of_back('cut_back', False, False)
cut_of_back('cut_back_sb', True, False)
cut_of_back('cut_after', False, True)

# (name, the scene that must fail, the steps that are cut or None, what is wrong, the text and what is in its place)
MUTANTS = (
    ('T1', 'fails', None, 'the starts of a new version are never enough', '    3) hades_trial_back $HADES_TRIAL failed ;;', '    3) ;;'),
    ('T2', 'lives', None, 'a version that lived is still on trial', '    0)\n      hades_flash_open hades_flash_replace', '    never)\n      hades_flash_open hades_flash_replace'),
    ('T3', 'secure_boot', None, 'with Secure Boot it goes back with nobody there', '  if [ "$why" = failed ] && ! hades_sb_installed; then', '  if [ "$why" = failed ]; then'),
    ('T4', 'withdrawn', None, 'a withdrawn version comes back by itself', 'check-back "${serial:-0}" && yes=policy', 'check-back "${serial:-0}"; yes=policy'),
    ('T5', 'not_whole', None, 'the copy is not looked at', '     [ "$(hades_md5_of $HADES_TRIAL_OLD/SYSTEM)" != "$(hades_roll_journal SYSTEM $from)" ] ||\n', ''),
    ('T6', 'unknowing', None, 'any version gets a trial', '  [ -x /update/usr/lib/libreelec/hades-trial ] && [ "${disk', '  [ "${disk'),
    ('T7', 'over_a_trial', None, 'the version that did not live takes the place of the one that did',
     '  if [ -f $HADES_TRIAL ]; then\n    HADES_TRIAL_MAY=more', '  if false; then\n    HADES_TRIAL_MAY=more'),
    ('T8', 'once_more', None, 'nobody is listened to', '  read -r -s -t 60\n', '  false\n'),
    ('T9', 'fails', None, 'the count goes on where it was', '  hades_trial_count_is 0\n  HADES_UPDATE_RESULT=', '  HADES_UPDATE_RESULT='),
    ('T10', 'by_hand', None, 'going back that was asked for needs no yes', '  if [ -z "$yes" ]; then\n    if ! hades_confirm older', '  if [ -z "$yes" ]; then\n    if false && ! hades_confirm older'),
    ('T11', 'not_counted', None, 'a start with the console counts', '{ [ -n "$why" ] || ! hades_start_shows_none; }', 'true'),
    ('T12', 'kernel', None, 'the kernel of before does not know what it was started for', '      HADES_TRIAL_BACK=yes\n', ''),
    ('T13', 'cut_update', r'hades-before|hades-trial', 'a cut does not find the copy where the trial put it', ' && mounted=1 && hades_trial_copy', ' && mounted=1'),
    ('T14', 'cut_update', r'journal|hades-trial', 'a cut leaves the record of an update that was undone', '      hades_trial_undone "$old"\n', ''),
    ('T15', 'cut_back', r'SYSTEM|KERNEL', 'going back is not in the journal',
     '     ! hades_flash_replace "$HADES_FLASH_JOURNAL.new" "$HADES_FLASH_JOURNAL"; then\n    rm -f "$HADES_FLASH_JOURNAL.new" "$HADES_FLASH_JOURNAL"\n    mount -o remount,ro /flash\n    hades_trial_say',
     '     false; then\n    rm -f "$HADES_FLASH_JOURNAL.new" "$HADES_FLASH_JOURNAL"\n    mount -o remount,ro /flash\n    hades_trial_say'),
    ('T16', 'cut_back_sb', r'SYSTEM', 'the system goes first, which the new kernel cannot check', '&& parts="kernel system"', '&& parts="system kernel"'),
    ('T17', 'cut_after', r'.', 'the mark goes before what is left to do', '  hades_screen_busy 35203 34717\n  HADES_GOING_BACK=yes',
     '  hades_screen_busy 35203 34717\n  hades_flash_open mv $HADES_TRIAL_END /tmp/end\n  HADES_TRIAL_END=/tmp/end\n  HADES_GOING_BACK=yes'),
)


def main():
    w = World(*sys.argv[1:5])
    names = sys.argv[5:]
    good = bad = 0

    def run(name, init=None, only=None):
        f = SCENES[name]
        for what, got, want in f(w, init, only) if only else f(w, init):
            yield what, None if got == want else f'{got!r}, not {want!r}'

    scenes = [s for s in SCENES if s in names or not names]
    # (the ones that cut have a pool of their own computers: one after another; the others side by side)
    with ThreadPoolExecutor(JOBS) as w.pool, ThreadPoolExecutor(JOBS) as side:
        quick = {s: side.submit(lambda s=s: list(run(s))) for s in scenes if not s.startswith('cut_')}
        for s in scenes:
            n = 0
            for what, wrong in quick[s].result() if s in quick else run(s):
                good, bad, n = good + (not wrong), bad + bool(wrong), n + 1
                if wrong:
                    print(f'FAIL {s}: {what}: {wrong}', flush=True)
            print(f'ok   {s}: {n} checks' if not bad else f'     {s}: {n} checks, {bad} failed until here', flush=True)
        for name, s, only, words, old, new in MUTANTS:
            if names and name not in names:
                continue
            if w.init.count(old) != 1:
                print(f'MUTATION {name} not caught: its text is {w.init.count(old)} times in the init')
                bad += 1
                continue
            try:
                caught = next((f'{what}: {wrong}' for what, wrong in run(s, w.init.replace(old, new), only) if wrong), None)
            except (TypeError, AttributeError) as e:   # (a file that the scene reads is not there)
                caught = repr(e)
            print(f'mutation {name} caught ({words}): {caught[:150]}' if caught else f'MUTATION {name} not caught ({words})', flush=True)
            good, bad = good + bool(caught), bad + (not caught)
    print(f'{bad} FAILED of {bad + good}' if bad else f'ALL PASSED: {good} checks')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
