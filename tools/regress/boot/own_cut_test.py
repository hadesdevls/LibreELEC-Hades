#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""own_cut_test.py <tree> <build folder> <folder of uml_kernels.sh> <work folder> <folder with the init of 2.0.1>
                [<case or mutation>...]

(3.0) The power cut at every step of what a start writes for what a person chose, or for what is new in the storage: the
init of the tree, whole, in User-Mode Linux, cut as system_cut_test.py does: just before each command that writes to a
disk and that an ordinary start does not have, and before the one after it, with the disks as they are then, with all
that was written until then on them, and with half of what the command writes. Then the computer starts again, with
nobody there. A step that only reads is not cut, nor the remount after a sync, which would find what the sync left. The
cases, those that sign what they write also with Secure Boot (-sb):
  none    every protection off, with a yes: after the cut it is off, or as it was; never something in between
  on      "ask on", which asks nothing: the next start has it done
  back    from every protection off to as it comes: the next start has it done
  less    "ask off", with a yes: off, or as it was
  tell    something new: whatever the start that is cut said, it is told in the next one, whose interface comes up
  unseen  something new that cannot be looked at: nothing of what was seen before is lost, so it is told once it can be
  no      something new, to be asked about, and nobody there: it does not start after the cut either, nothing deleted
  yes     ... and somebody who allows it: it starts, or it is asked about again
  clean   a clean start asked for in the settings: one, or none; the start after it is as always; every file as it was
  file    ... by a file on the boot partition
  offer   three starts without the interface, and a yes: every start starts, and it is not asked about twice
  build   (-sb only) another build on a drive prepared for Secure Boot, signed here and the key erased: one of the two
          starts, KERNEL and SYSTEM both of it, and the one of before still has its key
Then each of the mutations of the init (MUTANTS) must fail in its case. The last line: ALL PASSED, or N FAILED."""
import os
import re
import sys
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from own_start_test import AS_IT_COMES, HAS, NEW, UNIT, Own, files, owner, protection, request, runs, said, told  # noqa: E402
from system_cut_test import cuts_of, ends, steps_of  # noqa: E402
from system_start_test import Group, md5, questions, sealed  # noqa: E402

JOBS = int(os.environ.get('REGRESS_JOBS', '5'))
NONE = 'level=none seal=off notices=off ask=off'
ASK = AS_IT_COMES.replace('ask=off', 'ask=on')
LIGHT = UNIT % b'light'


def wrong(want, got):
    """None where got is one of what it can be"""
    return None if got in want else f'{got!r}'


def protect(before, asked_for, *after):
    """A change of the protection, from a request of before (or none), and what can be in force after a cut."""
    def make(g, sb):
        pc = owner(g, sb, fsck=True)
        if before:
            request(pc, 'protect', before)
            pc.start('power')
        request(pc, 'protect', asked_for)
        return pc

    def then(pc, cut):
        got = pc.start(), protection(pc), sealed(pc), questions(pc) < 2, runs(pc)
        want = [('started A', p, 'not sealed' if p == NONE else 'sealed', True, ['autostart']) for p in after]
        bad = wrong(want, got)
        again = pc.start(), protection(pc), questions(pc)
        return bad or wrong([('started A', got[1], 0)], again)
    return make, then


def new(before=''):
    def make(g, sb):
        pc = owner(g, sb, fsck=True)
        if before:
            request(pc, 'protect', before)
            pc.start()
        # (the interface came up in the last start)
        pc.store('.hades-starts', b'0\n')
        pc.store(NEW, LIGHT)
        return pc
    return make


def there(pc):
    """Where the new unit is, with what it holds."""
    return [f.split('  ./')[1].replace(NEW, 'NEW') for f in files(pc) if NEW in f and f.startswith(md5(LIGHT))]


def then_told(pc, cut):
    got = pc.start(), told(pc), there(pc)
    pc.store('.hades-starts', b'0\n')
    return wrong([('started A', 'told: ' + NEW, ['NEW'])], got) or wrong([('started A', 'nothing')], (pc.start(), told(pc)))


def make_unseen(g, sb):
    pc = owner(g, sb, fsck=True)
    pc.conf = 'LAB_UPDATE=yes\n'
    pc.update(g.release(g.w.h))
    pc.start()
    pc.store('.hades-starts', b'0\n')
    pc.store(NEW, LIGHT)
    return pc


def then_unseen(pc, cut):
    got = pc.start(), told(pc), there(pc)
    pc.update(next(r for r in pc.releases.values() if r.name == 'A'))
    pc.store('.hades-starts', b'0\n')
    return wrong([('started H', 'unseen: ', ['NEW']), ('started H', 'nothing', ['NEW'])], got) or \
        wrong([('restarts', 'started A', 'told: ' + NEW)], (pc.start(), pc.start(), told(pc)))


def then_no(pc, cut):
    got = pc.start(), questions(pc), told(pc), there(pc)
    return wrong([('started A', 1, 'refused: ' + NEW, ['NEW.off']), ('started A', 0, 'nothing', ['NEW.off'])], got) or \
        wrong([('started A', 0, ['NEW.off'])], (pc.start(), questions(pc), there(pc)))


def then_yes(pc, cut):
    got = pc.start(), questions(pc), told(pc), there(pc)
    return wrong([('started A', 1, 'refused: ' + NEW, ['NEW.off']), ('started A', 0, 'nothing', ['NEW'])], got) or \
        wrong([('started A', 0, got[3])], (pc.start(), questions(pc), there(pc)))


def clean(how):
    def make(g, sb):
        pc = owner(g, sb, fsck=True)
        if how == 'clean':
            request(pc, 'clean', 'once')
        elif how == 'file':
            pc.write('CLEAN-START.TXT', b'x')
        else:
            pc.store('.hades-starts', b'3\n')
        return pc

    def then(pc, cut):
        have = sorted(f'{md5(d)}  ./{n}' for n, d in HAS.items())
        first = pc.start(), said(pc, 'CLEAN'), runs(pc), files(pc) == have, questions(pc) < 2
        usual = 'started A', [''], ['autostart'], True, True
        words = {'clean': 'asked en_gb', 'file': 'file en_gb'}.get(how)
        return wrong([usual] + [('started A', [words], [], True, True)] * bool(words), first) or \
            wrong([(*usual[:4], 0)], (pc.start(), said(pc, 'CLEAN'), runs(pc), files(pc) == have, questions(pc)))
    return make, then


def make_build(g, sb):
    pc = g.pc(g.w.a, sb=True, storage=HAS, fsck=True)
    pc.runs('.config/autostart.sh')
    pc.start()
    pc.conf = 'LAB_UPDATE=other\n'
    pc.another(g.w.x)
    return pc


def then_build(pc, cut):
    again = pc.copy(os.path.basename(pc.dir) + '-yes')
    try:
        for c, person in (pc, ''), (again, 'power'):
            bad, _, started = ends(c, person)
            key = b'BEGIN PRIVATE KEY' in (c.stored('.hades-secureboot/key') or b'')
            if bad or key != (started == 'A'):
                return f'{"somebody" if person else "nobody"} there: {bad or "started " + started}, its key {"there" if key else "gone"}'
    finally:
        again.gone()


CASES = {
    'none': (*protect('', 'none', NONE, AS_IT_COMES), 'power'),
    'on': (*protect('', 'ask=on', ASK), ''),
    'back': (*protect('none', 'seal=on notices=on ask=off dma=off', AS_IT_COMES), ''),
    'less': (*protect('ask=on', 'ask=off', ASK, AS_IT_COMES), 'power'),
    'tell': (new(), then_told, ''),
    'unseen': (make_unseen, then_unseen, ''),
    'no': (new('ask=on'), then_no, ''),
    'yes': (new('ask=on'), then_yes, 'power'),
    'clean': (*clean('clean'), ''),
    'file': (*clean('file'), ''),
    'offer': (*clean('offer'), 'power'),
    'build': (make_build, then_build, 'power'),
}
NAMES = [c for c in CASES if c != 'build'] + ['none-sb', 'tell-sb', 'build-sb']
# (its name, the case that must fail, what is wrong, the text and what is in its place)
MUTANTS = (
    ('B1', 'on', 'the request goes before what it asks for is kept',
     '    if hades_protection_keep; then\n      HADES_PROTECTION_OLD=""\n    else', '    rm -f "$f"\n    if hades_protection_keep; then\n      HADES_PROTECTION_OLD=""\n    else'),
    ('B2', 'no', 'what is new counts as seen before anybody is asked',
     '    if ! hades_confirm autorun "$(cat $d/names)"; then', '    hades_decision_keep hades-autorun <$d/list\n    if ! hades_confirm autorun "$(cat $d/names)"; then'),
    ('B3', 'tell', 'what is new counts as seen before the count of the starts is on the disk',
     '  [ ! -s $d/new ] || sync\n', ''),
    ('B4', 'clean', 'a clean start is not used up before it', '    rm -f "$d/clean"\n    sync\n    if [ -e "$d/clean" ]', '    if false && [ -e "$d/clean" ]'),
    ('B5', 'build-sb', 'the key is erased before the new system is ready', '    [ $own = yes ] || HADES_SB_KEY_GOES=yes\n', '    [ $own = yes ] || hades_sb_key_go\n'),
)


def one_case(w, name, pool, usual, init=None):
    """The checks of a case: (what, what is wrong or None)."""
    make, then, person = CASES[name.split('-')[0]]
    sb = name.endswith('-sb')
    g = Group(w, 'cut-' + name + (f'-{id(init)}' if init else ''), init)
    first = make(g, sb)
    whole = first.copy(os.path.basename(first.dir) + '-whole')
    got, steps = steps_of(whole, person)
    done = {'build': 'restarts', 'unseen': 'started H'}.get(name.split('-')[0], 'started A')
    yield 'the start, whole', None if got == done else f'{got} {whole.said[-300:]}'
    whole.gone()
    # (the ones that an ordinary start does not have, and the one after each: until then all of them were made)
    mine = {int(n) for n, text in steps if text not in usual[sb]}
    same = {int(n) for i, (n, text) in enumerate(steps) if re.fullmatch(r'dd if=\S+ bs=\S+ count=1', text) or
            (text.startswith('mount -o remount,ro ') and steps[i - 1][1] == 'sync')}
    at = [(n, text) for n, text in steps if (int(n) in mine or int(n) - 1 in mine) and int(n) not in same]
    yield 'it writes something of its own', None if mine else 'nothing'
    if not init:
        print(f'     {name}: {len(steps)} steps, {len(mine)} of its own, {len(list(cuts_of(at)))} cuts', flush=True)

    def cut(job):
        n, how, text = job
        pc = first.copy(f'{os.path.basename(first.dir)}-{n}-{how}')
        try:
            got = pc.start(person, cut=n, how=how)
            return f'{n} ({how}): {text[:90]}', then(pc, pc.log) if got == f'cut {n}' else f'it was not cut there: {got}'
        finally:
            pc.gone()

    yield from pool.map(cut, cuts_of(at))
    first.gone()


def main():
    w = Own(*sys.argv[1:6])
    only = sys.argv[6:]
    names = [c for c in only if c in NAMES] or ([] if only else NAMES)
    bad = good = 0
    usual = {}
    for sb in False, True:
        pc = owner(Group(w, f'cut-usual-{sb}'), sb, fsck=True)
        got, steps = steps_of(pc)
        usual[sb] = {text for _, text in steps}
        print(f'     an ordinary start{" with Secure Boot" if sb else ""}: {got}, {len(steps)} steps', flush=True)
        pc.gone()
    with ThreadPoolExecutor(JOBS) as pool:
        for name in names:
            n = failed = 0
            for what, why in one_case(w, name, pool, usual):
                bad, good, n, failed = bad + bool(why), good + (not why), n + 1, failed + bool(why)
                if why:
                    print(f'FAIL {name}: {what}: {why}', flush=True)
            print(f'     {name}: {n} checks, {failed} failed' if failed else f'ok   {name}: {n} checks', flush=True)
        for m, name, words, text, other in MUTANTS:
            if only and m not in only:
                continue
            if w.init.count(text) != 1:
                print(f'MUTATION {m} not caught: its text is {w.init.count(text)} times in the init', flush=True)
                bad += 1
                continue
            caught = next((f'{what}: {why}' for what, why in one_case(w, name, pool, usual, w.init.replace(text, other)) if why), None)
            print(f'mutation {m} caught ({words}): {caught[:150]}' if caught else f'MUTATION {m} not caught ({words})', flush=True)
            bad, good = bad + (not caught), good + bool(caught)
    print(f'{bad} FAILED of {bad + good}' if bad else f'ALL PASSED: {good} checks')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
