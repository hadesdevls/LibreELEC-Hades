#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""system_cut_test.py <tree> <build folder> <folder of uml_kernels.sh> <work folder> <folder with the files of 2.0.1>
                   [<case or mutation>...]

(3.0) The power cut at every step of an update, between releases with a system that can be checked, and from and to
2.0.1, whose system has nothing to be checked with. The init of each release, whole, in User-Mode Linux (uml_pc.py,
lab_init.sh); what proves an update (its signature, the update channel) is not here: the update is one that was proven.
The cases, each without Secure Boot and with it (-sb):
  ab   from a release to the next, which is another build, with another key
  ob   from 2.0.1 to a release
  bo   from a release back to 2.0.1
The update runs once whole, and every command of it that writes to a disk, or that makes what is written be on it, is a
step; the steps of the first start of the new release too. It runs whole once more on a boot partition without room for
two systems, as that of an image. The computer waits before each step while its disks are copied: that is what a power
cut there leaves. Once as the disks are then (what was not yet written is lost); and once more, in a second time of the
whole update, with all that was written until then on them, and where the command writes a file, with half of it. From
every one of those disks (once, where they are the same to the last byte after more than one step) the computer starts
again until the system of a release starts, five times at most, with nobody there, and the disks are checked in those
starts as an image does. Every time:
  - a release starts, and KERNEL and SYSTEM are both of it, whole; no start stops, waits or finds no kernel;
  - nothing of the update is left on the boot partition;
and with Secure Boot where somebody was asked, the same again from that cut with a person who says yes.
Then each of the mutations of the init (MUTANTS) must fail in its case. The last line: ALL PASSED, or N FAILED."""
import hashlib
import os
import re
import sys
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from uml_pc import INIT, Lab, Pc, Release, get  # noqa: E402

JOBS = int(os.environ.get('REGRESS_JOBS', '5'))
# (a journal that was not in its place yet is no journal: it stays, as in 2.0.1, until the next update takes it away)
LEFT = re.compile(r'\.hades-update-journal$|(?<!journal)\.new$')


def asked(pc):
    return len(pc.asked) + len(re.findall(r'asks a person at this computer', pc.log))


class World:
    def __init__(self, tree, build, uml, work, old):
        self.lab = lab = Lab(tree, build, uml, work)
        self.init = get(os.path.join(tree, INIT)).decode()
        self.releases = {
            'a': Release(lab, 'A', 'a', self.init, lab.make_system('sys-a', 'LibreELEC Hades A', python=True)),
            'b': Release(lab, 'B', 'b', self.init, lab.make_system('sys-b', 'LibreELEC Hades B', python=True)),
            'o': Release(lab, 'O', 'a', get(os.path.join(old, 'init')).decode(), lab.make_system(
                'sys-o', 'LibreELEC Hades O', (('usr/lib/libreelec/hades-confirm', get(os.path.join(old, 'hades-confirm')), 0o755),),
                python=True), verity=False)}

    def pc(self, case, init=None, name=''):
        """The computer of a case, with the update in its folder, and its two releases."""
        pair, sb = case[:2], case.endswith('-sb')
        old, new = (self.releases[n] for n in pair)
        if init:
            old, new = (r if r.name == 'O' else r.changed(init, None) for r in (old, new))
        pc = Pc(self.lab, f'{case}{name}', old, sb=sb, fsck=True)
        pc.conf = 'LAB_UPDATE=yes\n'
        pc.update(new)
        return pc, old.name, new.name


def ends(pc, person=''):
    """The starts after a cut, until a system runs: what is wrong (or None), and who started."""
    questions = 0
    said = []
    for _ in range(5):
        got = pc.start(person)
        questions += asked(pc)
        said.append(got)
        if got != 'restarts':
            break
    kernel, system = pc.on_flash()
    left = [n for n in pc.names() if LEFT.search(n)]
    started = got[8:] if got.startswith('started ') else None
    if not started or not kernel == system == started or left:
        return f'{", ".join(said)}; KERNEL {kernel}, SYSTEM {system}, left: {left}', questions, started
    return None, questions, started


def steps_of(pc, person=''):
    """How a start with its steps written ends, and those steps: all of them, or none could be trusted."""
    got = pc.start(person, steps=True)
    steps = re.findall(r'LAB STEP (\d+): (.*)$', pc.log, re.M)
    if [int(n) for n, _ in steps] != list(range(1, len(steps) + 1)):
        got = f'{got}, but not every step was seen: {" ".join(n for n, _ in steps)}'
    return got, steps


def disks(pc):
    """What says that nothing can tell two computers apart: every byte of their disks."""
    h = hashlib.sha256()
    for path in pc.flash, pc.disk:
        with open(path, 'rb') as f:
            h.update(hashlib.file_digest(f, 'sha256').digest())
    return h.hexdigest()


def cuts_of(start, steps, name, check, pool, person=''):
    """The power cut at each of these steps of a start: (step, how, command, what check(computer) says of the computer that
    it leaves). The start runs twice, and waits before each command while its disks are copied: as they are then; and with
    all that was written before on them, and with half of what the command writes. Disks that are the same to the last
    byte are checked once: check gets the computer, which is its own, and a cut has the disks and nothing else."""
    out, checks, wanted = [], {}, {int(n): text for n, text in steps}

    def one(pc):
        try:
            return check(pc)
        finally:
            pc.gone()

    for mode, first in ('yes', 'before'), ('synced', 'sync'):
        pc, seen = start.copy(f'{name}-{mode}'), {}
        pc.conf += f'LAB_HOLD={mode}\n'

        def hold(words):
            n, how, text = re.match(r'(\d+) ([\w-]+): (.*)$', words).groups()
            if int(n) not in wanted:
                return
            key = disks(pc)
            if key not in checks:
                left = start.copy(f'{name}-{n}-{how}', of=pc)
                checks[key] = pool.submit(one, left)
            seen.setdefault(int(n), []).append((how, text, key))

        got = pc.start(person, hold=hold, timeout=900)
        pc.gone()
        for n, text in wanted.items():
            here = seen.get(n, [])
            if [t for _, t, _ in here] != [text] * len(here) or [h for h, _, _ in here][:1] != [first]:
                out.append((n, first, text, None, f'it did not wait there: {here}, {got}'))
            else:
                out += [(n, how, text, checks[key], None) for how, _, key in here]
    # (as they were always said: the cuts of a step together)
    for n, how, text, job, bad in sorted(out, key=lambda c: c[0]):
        yield n, how, text, job.result() if job else bad


def one_case(w, case, pool, init=None, only=None):
    """The checks of a case: (what, what is wrong or None). only: the steps to cut (a mutation), as a pattern."""
    first, old, new = w.pc(case, init, f'-{id(init)}' if init else '')
    # (KERNEL.new next to KERNEL and the new SYSTEM in the place of the one of before, and 5 MiB more: what an update asks for)
    tight = first.copy(os.path.basename(first.dir) + '-tight')
    grows = max(0, len(w.releases[case[1]].system) - len(w.releases[case[0]].system))
    tight.write('full', bytes(tight.room() - len(w.releases[case[1]].kernel) - grows - (6 << 20)))
    got = tight.start(), tight.start()
    yield 'no room for two systems on the boot partition', None if got == ('restarts', f'started {new}') and tight.on_flash() == (new, new) else \
        f'{got} {tight.on_flash()} {tight.said[-300:]}'
    tight.gone()
    whole = first.copy(os.path.basename(first.dir) + '-whole')
    got, steps = steps_of(whole)
    yield 'the update, whole, starts the computer again', None if got == 'restarts' else f'{got} {whole.said[-300:]}'
    after = whole.copy(os.path.basename(first.dir) + '-after')
    got, later = steps_of(whole)
    yield 'the new release starts', None if got == f'started {new}' and whole.on_flash() == (new, new) else f'{got} {whole.on_flash()}'
    if not only:
        print(f'     {case}: {len(steps)} steps in the update, {len(later)} in the first start after it', flush=True)

    def check(pc):
        again = pc.copy(os.path.basename(pc.dir) + '-yes') if pc.sb else None
        try:
            wrong, questions, started = ends(pc)
            if not wrong and questions:
                wrong, questions, started = ends(again, 'power')
                wrong = wrong and 'with a person: ' + wrong
                started = (started or '') + ' after a question'
            return wrong, started
        finally:
            if again:
                again.gone()

    count = {}
    for phase, start, at in ('update', first, steps), ('first start', after, later):
        at = [(n, text) for n, text in at if not only or re.search(only, text)]
        for n, how, text, got in cuts_of(start, at, f'{os.path.basename(start.dir)[3:]}-{phase[0]}', check, pool) if at else ():
            wrong, started = got if isinstance(got, tuple) else (got, None)
            count[started] = count.get(started, 0) + 1
            yield f'{phase} {n} ({how}): {text[:90]}', wrong
    if not only:
        print(f'     {case}: ' + ', '.join(f'{v} cuts end in {k}' for k, v in sorted(count.items(), key=str)), flush=True)
    for p in first, whole, after:
        p.gone()


CASES = ('ab', 'ob', 'bo', 'ab-sb', 'ob-sb', 'bo-sb')
# (its name, the case that must fail, the steps that are cut, what is wrong, the text and what is in its place)
MUTANTS = (
    ('C1', 'ab', r'KERNEL', 'an update cut short is not taken back',
     '  [ -f "$HADES_FLASH_JOURNAL" ] || return 0\n  hades_screen_busy', '  return 0\n  hades_screen_busy'),
    ('C2', 'ab', r'KERNEL', 'the new system is written with no journal',
     '  # (the system of before runs from SYSTEM: not any more', '  rm -f "$HADES_FLASH_JOURNAL"\n  # (the system of before runs from SYSTEM: not any more'),
    ('C3', 'ab-sb', r'^nothing$', 'the system in use keeps the file of the one of before, and there is no room for the new one',
     '  if ! hades_system_umount; then\n    rm -f "$HADES_FLASH_JOURNAL"', '  if ! umount /sysroot; then\n    rm -f "$HADES_FLASH_JOURNAL"'),
)


def main():
    w = World(*sys.argv[1:6])
    cases = [c for c in sys.argv[6:] if c in CASES] or ([] if sys.argv[6:] else list(CASES))
    mutants = [m for m in MUTANTS if m[0] in sys.argv[6:] or not sys.argv[6:]]
    bad = good = 0
    with ThreadPoolExecutor(JOBS) as pool:
        for case in cases:
            n = 0
            for what, wrong in one_case(w, case, pool):
                bad, good, n = bad + bool(wrong), good + (not wrong), n + 1
                if wrong:
                    print(f'FAIL {case}: {what}: {wrong}', flush=True)
            print(f'ok   {case}: {n} checks' if not bad else f'     {case}: {n} checks, {bad} failed until here', flush=True)
        for name, case, only, words, text, other in mutants:
            if w.init.count(text) != 1:
                print(f'MUTATION {name} not caught: its text is {w.init.count(text)} times in the init')
                bad += 1
                continue
            caught = next((f'{what}: {wrong}' for what, wrong in one_case(w, case, pool, w.init.replace(text, other), only) if wrong), None)
            print(f'mutation {name} caught ({words}): {caught[:150]}' if caught else f'MUTATION {name} not caught ({words})', flush=True)
            bad, good = bad + (not caught), good + bool(caught)
    print(f'{bad} FAILED of {bad + good}' if bad else f'ALL PASSED: {good} checks')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
