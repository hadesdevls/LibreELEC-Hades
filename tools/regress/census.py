#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The census of the host tests: which cases there are, how many checks each makes, and what changed since a release.

usage: census.py tree [--names <file>]
           The declarations alone, nothing run: every stage of every group has its function and is called, once; no
           stage function that nobody calls; no runner out of run-regress.sh that README.md does not name; no test or
           table of mutants that no file of the bench names. --names writes the case names read from the runners.
           It reads the shell of every runner and asks every table of mutants: about a minute on a busy PC.
       census.py changes <before> [--why <file>]
           What the runners declare now against an earlier census or inventory: cases that would be gone.
       census.py take <new folder> <LE commit> <Kodi commit> <logs> --before <before> [--why <file>]
           The census of a complete run (the work folder of run-regress.sh, or the "-checked" folder of
           run_partitions.py) of those two commits: writes census.json, inventory.json (for run_partitions.py) and
           changes.txt in a new folder. Refused when a group, a stage or a case is missing, a case did not pass, one
           comes from no line of its runner, one that the runner declares did not run, or one of <before> is gone or
           makes fewer checks and <why> does not say why.
       census.py check <census.json> <LE commit> <Kodi commit> <logs>
           Another run against that census: the same cases in the same order with the same number of checks.
       census.py reference <new file> <LE commit> <inventory> <log>...
           The checks of an earlier release from the logs that are kept of it, for its inventory (as <before>).

<why>: a text file. Each line that is not empty or a comment (#) is "gone <case>", "fewer <case>" or "renamed <case>
<new case>" and, after " | ", the reason. A case may end with * for all the cases that start so. A line that explains
nothing is refused too: the file says what changed, and nothing else.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


names = module('shell_names', HERE / 'lib/shell_names.py')
queue = module('run_partitions', HERE / 'run_partitions.py')
logs = queue.logs
verdict = logs.standard

# The number of checks that the line of a case gives. Times, sizes and process numbers are left out: they are not the
# same in two runs. "3 of 4" keeps both.
CHECKS = re.compile(r'(?<![\w./:-])(\d+)(?: (?:of|out of) (\d+))?,? (?:failed |expected )?'
                    r'(checks?(?:\(s\))?|tests?|cases?|ok|passed|mutants|mutations|failures|modes|clients|transports read)(?![\w-])')


class Problem(Exception):
    pass


def need(ok, note):
    if not ok:
        raise Problem(note)


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def catalogue():
    got = re.findall(r'^REGRESS_GROUPS=.*?"([^"]+)"', (HERE / 'run-regress.sh').read_text(), re.M)
    need(len(got) == 1, 'run-regress.sh does not give the list of groups once')
    groups = got[0].split()
    need(len(groups) == len(set(groups)), 'a group named twice in run-regress.sh')
    return groups


# ------------------------------------------------------------------------------------------------- the declarations
def declared(named=None):
    """{group: {stage: [(case, sure, only when it fails, line)]}} in the order of the runners"""
    out = {}
    for group in catalogue():
        script = queue.runner_path(group)
        text = script.read_text()
        try:
            reader = names.Follow(str(script.parent), script.name)
        except (names.Unreadable, ValueError, IndexError) as exc:
            raise Problem('%s: %s' % (script.name, exc)) from exc
        order = []
        for line in text.splitlines():
            m = re.match(r'^STAGES="(\$STAGES )?([^"$]+)"', line)
            if m:
                order = (order if m[1] else []) + m[2].split()
            m = re.match(r'^rg_(?:parts_main \S+ \S+|main) "([^"$]+)" "\$@"$', line)
            if m:
                order = m[1].split()
        need(order, '%s: no list of stages' % script.name)
        try:
            queue.check_stages(group, dict.fromkeys(order))
        except ValueError as exc:
            functions = set(re.findall(r'^stage_([A-Za-z0-9_+-]+)\s*\(\s*\)', text, re.M))
            alone = sorted(functions - set(order)), sorted(set(order) - functions)
            raise Problem('%s: %s%s%s' % (script.name, exc, '; nobody calls: ' + ' '.join(alone[0]) if alone[0] else '',
                                          '; no function: ' + ' '.join(alone[1]) if alone[1] else '')) from exc
        need(len(order) == len(set(order)), '%s: a stage called twice' % script.name)
        out[group] = {}
        for stage in order:
            try:
                out[group][stage] = reader.names(stage)
            except (names.Unreadable, ValueError, IndexError, subprocess.SubprocessError) as exc:
                raise Problem('%s: %s: %s' % (script.name, stage, exc)) from exc
            need(any(not bad for _, _, bad, _ in out[group][stage]), '%s: the stage %s gives no case' % (script.name, stage))
        # (every mutant of the table is of a test that a stage asks the mutants of)
        if named is not None:
            for r in reader.asked.get('mutate.py', []):
                if r[1] not in reader.mutants_asked:
                    named.setdefault('problems', []).append('%s: no stage runs the mutant %s of %s' % (script.name, r[0], r[1]))
            named[script.parent] = named.get(script.parent, set()) | reader.files_named
    return out


TESTS = re.compile(r'(?:_test|_src|_src_check|_mut|_mutants|_bench)\.(?:c|cc|cpp|py|sh|java)$|^(?:test|mut|check)[_-].*\.(?:c|cpp|py|sh)$|Test\.java$|/mutants/|-mutants/')


def orphans(named):
    """What nobody would run: runners that nothing names, tests that no other file of the bench mentions (named: the
    files that the runners of a folder name through a variable, as declared() found them)."""
    files = [p for p in sorted(HERE.rglob('*')) if p.is_file() and '__pycache__' not in p.parts and '/ref/' not in str(p)]
    readme = (HERE / 'README.md').read_text()
    groups = {queue.runner_path(g) for g in catalogue()}
    bad = named.pop('problems', [])
    for p in HERE.glob('*/run-*.sh'):
        if p not in groups and p.name not in readme and '`%s/`' % p.parent.name not in readme:
            bad.append('%s: not a group of run-regress.sh, nor in README.md as one run by hand' % p.relative_to(HERE))
    texts = {}
    for p in files:
        if p.suffix in ('.sh', '.py', '.md', '.txt', '.mk', '.tsv', '.c', '.cpp', '.h', '.java', ''):
            texts[p] = p.read_text(errors='replace')
    for p in files:
        rel = str(p.relative_to(HERE))
        if not TESTS.search(rel) and not TESTS.search(p.name):
            continue
        if any((names.pattern(n).fullmatch(p.name) if names.ANY in n else n == p.name)
               for folder, given in named.items() if folder in p.parents for n in given if n.strip(names.ANY + '.pychsatjv')):
            continue
        # (by its name, by its name without the ending, or by the folder and the pattern that take all there are in it;
        # in the folder of a test and in those above it, also by the name without "_test")
        stem = p.name.rsplit('.', 1)[0]
        short = re.sub(r'(_test|_src_check|_src|_mutants|_mut|_bench)$', '', stem)
        # (each expression only where its fixed part is: "in" is a hundred times as fast, on 5 MB for every test)
        taken, near = p.parent.name + '/*.', set(p.parents)
        said = any(q != p and (p.name in t or (stem in t and re.search(r'(?<![\w-])%s(?![\w-])' % re.escape(stem), t))
                               or (taken in t and re.search(r'%s\w+' % re.escape(taken), t))
                               or (short in t and q.suffix in ('.sh', '.py') and q.parent in near
                                   and re.search(r'(?<![\w])%s(?![\w])' % re.escape(short), t)))
                   for q, t in texts.items())
        if not said:
            bad.append('%s: no file of the bench names it' % rel)
    return bad


# ------------------------------------------------------------------------------------------------- a run
def log_of(folder, group):
    for p in (folder / group / 'logs/run.log', folder / (group + '.log')):
        if p.is_file():
            return p
    raise Problem('no log of the group %s in %s' % (group, folder))


def count(detail):
    return ['%s%s %s' % (m[1], '/' + m[2] if m[2] else '', re.sub(r's?(\(s\))?$', '', m[3])) for m in CHECKS.finditer(detail)]


def read_run(folder, source, stages_of):
    """({group: {stage: [case]}}, {case: [checks]}) of a complete run where everything passed"""
    inventory, checks = {}, {}
    for group, stages in stages_of.items():
        path = log_of(folder, group)
        rows = path.read_text(errors='replace').splitlines()
        if path.name == 'run.log':
            head = rows[0] if rows else ''
            m = re.fullmatch(r'run-%s\.sh all, \S+; LibreELEC \S+ ([0-9a-f]{40}); Kodi \S+ ([0-9a-f]{40})' % re.escape(group), head)
            need(m and (m[1], m[2]) == source, '%s: not a whole run of %s and %s: %s' % (group, source[0][:10], source[1][:10], head[:160]))
        ok, notes = verdict.verdict(rows, list(stages))
        need(ok, '%s: %s' % (group, '; '.join(notes[:6])))
        inventory[group], cur = {}, None
        for row in rows:
            m = verdict.STAGE.match(row)
            if m:
                cur = m[1]
                inventory[group].setdefault(cur, [])
            m = verdict.ITEM.match(row)
            if m:
                inventory[group][cur].append(m[1])
                checks[m[1]] = count(m[3])
    return inventory, checks


def against(inventory, said):
    """Every case of a run comes from a line of its runner, and every line that must give one did."""
    bad = []
    for group, stages in said.items():
        for stage, given in stages.items():
            ran = [i.split('/', 1)[1] for i in inventory[group][stage]]
            exact = {n for n, _, _, _ in given if names.ANY not in n}
            loose = {n: names.pattern(n) for n, _, _, _ in given if names.ANY in n}
            for name in ran:
                if name not in exact and not any(p.fullmatch(name) for p in loose.values()):
                    bad.append('%s/%s (stage %s): no line of the runner gives a case of this name' % (group, name, stage))
            for name, sure, only_bad, line in given:
                if not sure or only_bad:
                    continue
                if name not in ran if name in exact else not any(loose[name].fullmatch(r) for r in ran):
                    bad.append('%s/%s (stage %s, line %d of the runner): declared, and it did not run'
                               % (group, name.replace(names.ANY, '*'), stage, line))
    return bad


# ------------------------------------------------------------------------------------------------- since a release
def load_before(path):
    data = logs.load(Path(path))
    if 'inventory' in data:
        return data['inventory'], data.get('checks', {}), data.get('source')
    return data, {}, None


def reasons(path):
    out = []
    for n, row in enumerate(Path(path).read_text(encoding='utf-8').splitlines() if path else [], 1):
        if not row.strip() or row.startswith('#'):
            continue
        left, mark, why = row.partition(' | ')
        f = left.split()
        need(mark and why.strip() and f and (f[0], len(f)) in (('gone', 2), ('fewer', 2), ('renamed', 3)),
             '%s line %d: not "gone|fewer <case> | <why>" or "renamed <case> <new> | <why>"' % (path, n))
        out.append(dict(what=f[0], case=f[1], new=f[2] if len(f) == 3 else None, why=why.strip(), used=0, line=n))
    return out


def told(why, what, case, now=None):
    for r in why:
        same = case.startswith(r['case'][:-1]) if r['case'].endswith('*') else case == r['case']
        if not same or (r['what'] != what and not (what == 'gone' and r['what'] == 'renamed')):
            continue
        if r['what'] == 'renamed':
            new = r['new'][:-1] + case[len(r['case']) - 1:] if r['case'].endswith('*') else r['new']
            if now is not None and new not in now:
                continue
            r['used'] += 1
            return 'now %s: %s' % (new, r['why'])
        r['used'] += 1
        return r['why']
    return None


def number(text):
    n = re.match(r'\d+', text)
    return int(n[0]) if n else 0


def history(word, source):
    """The commit since that release that took a word away from the bench, as a help to write the reason."""
    if not source:
        return ''
    r = subprocess.run(['git', '-C', str(HERE), 'log', '--format=%h %s', '-S', word, source[0] + '..HEAD', '--', '.'],
                       capture_output=True, text=True, check=False)
    return r.stdout.splitlines()[0] if r.returncode == 0 and r.stdout else ''


def compare(before, inventory, checks, why, tree_only=False):
    """(lines of the report, problems)"""
    old, old_checks, source = before
    now = {i: (g, s) for g, st in inventory.items() for s, ids in st.items() for i in ids}
    then = {i: (g, s) for g, st in old.items() for s, ids in st.items() for i in ids}
    report, bad = [], []
    gone = [i for i in then if i not in now]
    for i in gone:
        reason = told(why, 'gone', i, now)
        if reason:
            report.append('gone    %s | %s' % (i, reason))
        else:
            word = i.split('/', 1)[1].split('.mut.')[-1]
            hint = history(word, source)
            bad.append('gone since then: %s (stage %s)%s' % (i, then[i][1], '; last commit that touched its name: ' + hint if hint else ''))
    for i, was in then.items():
        if i in now and now[i] != was:
            report.append('moved   %s | from the stage %s to %s' % (i, was[1], now[i][1]))
    same = more = 0
    for i, was in old_checks.items():
        if i not in now or tree_only:
            continue
        got = checks.get(i, [])
        less = len(got) < len(was) or any(number(a) < number(b) for a, b in zip(got, was))
        if less and '.mut.' not in i and 'mutant' not in i:
            reason = told(why, 'fewer', i)
            text = '%s: %s, before %s' % (i, ', '.join(got) or 'no count', ', '.join(was))
            if reason:
                report.append('fewer   %s | %s' % (text, reason))
            else:
                bad.append('fewer checks: ' + text)
        elif got != was:
            more += 1
            report.append('checks  %s: %s, before %s' % (i, ', '.join(got), ', '.join(was)))
        else:
            same += 1
    for g, st in inventory.items():
        for s, ids in st.items():
            new = [i for i in ids if i not in then]
            if new:
                report.append('%s %s/%s: %d case(s): %s' % ('stage  ' if g not in old or s not in old[g] else 'new    ', g, s, len(new),
                                                            ' '.join(i.split('/', 1)[1] for i in new)))
    for r in why:
        if not r['used']:
            bad.append('the reason of line %d (%s %s) explains nothing' % (r['line'], r['what'], r['case']))
    report.append('TOTAL %d cases in %d stages, before %d in %d; %d gone, %d new, %d with the same checks and %d with others'
                  % (len(now), sum(len(s) for s in inventory.values()), len(then), sum(len(s) for s in old.values()),
                     len(gone), len([i for i in now if i not in then]), same, more))
    return report, bad


def finish(bad, good):
    for b in bad:
        print('PROBLEM:', b)
    print('CENSUS %s' % ('FAILED: %d problem(s)' % len(bad) if bad else 'PASSED: ' + good))
    return 1 if bad else 0


# ------------------------------------------------------------------------------------------------- the commands
def tree(opts):
    named = {}
    said = declared(named)
    if opts.names:
        with open(opts.names, 'x', encoding='utf-8') as f:
            json.dump({g: {s: sorted({n.replace(names.ANY, '*') for n, _, only_bad, _ in v if not only_bad}) for s, v in st.items()}
                       for g, st in said.items()}, f, indent=1)
            f.write('\n')
    n = sum(len({x[0] for x in v if not x[2]}) for st in said.values() for v in st.values())
    return finish(orphans(named), '%d groups, %d stages, each with its function and called once; %d case names; no test left out'
                  % (len(said), sum(map(len, said.values())), n))


def changes(opts):
    """Before any run: the cases of the release that no line of the runners gives any more."""
    said = declared()
    old, old_checks, source = load_before(opts.before)
    why = reasons(opts.why)
    now = {}
    for g, st in old.items():
        for s, ids in st.items():
            for i in ids:
                # (in the stage it was in, or in another one: by its name before by a pattern)
                name, there = i.split('/', 1)[1], []
                for s2, given in said.get(g, {}).items():
                    here = [n for n, _, bad, _ in given if not bad and (names.pattern(n).fullmatch(name) if names.ANY in n else n == name)]
                    if here:
                        there.append((s2 != s, name not in here, s2))
                if there:
                    now.setdefault(g, {}).setdefault(min(there, key=lambda t: t[:2])[2], []).append(i)
    # (a new name of a renamed case)
    extra = {'%s/%s' % (g, n) for g, st in said.items() for v in st.values() for n, _, bad, _ in v if not bad}
    for r in why:
        if r['what'] == 'renamed' and not r['case'].endswith('*') and r['new'] in extra:
            now.setdefault('renamed', {}).setdefault('renamed', []).append(r['new'])
        elif r['what'] == 'renamed' and r['case'].endswith('*'):
            now.setdefault('renamed', {}).setdefault('renamed', []).extend(sorted(x for x in extra if x.startswith(r['new'][:-1])))
    # (nothing was run: a reason for fewer checks is of the run)
    for r in why:
        if r['what'] == 'fewer':
            r['used'] = 1
    report, bad = compare((old, old_checks, source), now, {}, why, tree_only=True)
    print('\n'.join(x for x in report if x.startswith(('gone', 'moved'))))
    return finish(bad, '%d cases of then, each still declared or with its reason' % sum(len(i) for s in old.values() for i in s.values()))


def commits(opts):
    source = (opts.le, opts.kodi)
    need(all(re.fullmatch('[0-9a-f]{40}', c) for c in source), 'full commit IDs')
    head = subprocess.run(['git', '-C', str(HERE), 'rev-parse', 'HEAD'], capture_output=True, text=True, check=False).stdout.strip()
    dirty = subprocess.run(['git', '-C', str(HERE), 'status', '--porcelain', '--', '.'], capture_output=True, text=True, check=False).stdout
    need(head == opts.le and not dirty, 'the bench read here is not that of %s, or has changes' % opts.le[:10])
    return source


def readers():
    return {n: digest(HERE / n) for n in ('census.py', 'lib/shell_names.py', 'lib/regress_verdict.py', 'lib/partition_logs.py',
                                          'run_partitions.py', 'update/negative.py')}


def take(opts):
    source = commits(opts)
    named = {}
    said = declared(named)
    bad = orphans(named)
    inventory, checks = read_run(opts.logs, source, said)
    bad += against(inventory, said)
    logs.partition(inventory)
    before = load_before(opts.before)
    report, more = compare(before, inventory, checks, reasons(opts.why))
    bad += more
    print(report[-1])
    if bad:
        return finish(bad, '')
    opts.folder.mkdir(mode=0o755)
    data = dict(source=list(source), before=digest(opts.before), readers=readers(), inventory=inventory, checks=checks)
    (opts.folder / 'census.json').write_text(json.dumps(data, indent=1) + '\n')
    (opts.folder / 'inventory.json').write_text(json.dumps(inventory, indent=1) + '\n')
    (opts.folder / 'changes.txt').write_text('\n'.join(report) + '\n')
    return finish(bad, '%s, sha256 %s' % (opts.folder / 'census.json', digest(opts.folder / 'census.json')))


def check_run(data, inventory, checks):
    bad = []
    for group, stages in data['inventory'].items():
        for stage, ids in stages.items():
            got = inventory.get(group, {}).get(stage, [])
            bad += ['%s: gone' % i for i in ids if i not in got] + ['%s: not in the census' % i for i in got if i not in ids]
            if not bad and got != ids:
                bad.append('%s/%s: the cases in another order' % (group, stage))
    for i, was in data['checks'].items():
        if i in checks and checks[i] != was:
            bad.append('%s: %s, the census says %s' % (i, ', '.join(checks[i]) or 'no count', ', '.join(was) or 'no count'))
    return bad


def check(opts):
    source = commits(opts)
    data = logs.load(opts.census)
    bad = ['%s is not the reader of the census' % n for n, h in data['readers'].items() if digest(HERE / n) != h]
    inventory, checks = read_run(opts.logs, source, {g: dict.fromkeys(s) for g, s in data['inventory'].items()})
    bad += check_run(data, inventory, checks)
    return finish(bad, '%d cases as the census says' % len(checks))


def reference(opts):
    inventory = logs.load(opts.inventory)
    known = {i for s in inventory.values() for ids in s.values() for i in ids}
    checks = {}
    for path in opts.logs:
        for row in Path(path).read_text(errors='replace').splitlines():
            m = verdict.ITEM.match(row)
            # (a case that did not pass in the log kept says nothing of its checks)
            if m and m[1] in known and m[2] == 'PASSED' and m[1] not in checks:
                checks[m[1]] = count(m[3])
    with open(opts.new, 'x', encoding='utf-8') as f:
        json.dump(dict(source=[opts.le], inventory=inventory, checks=checks), f, indent=1)
        f.write('\n')
    print('%d cases, %d with the line of a run that passed' % (len(known), len(checks)))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('tree')
    p.add_argument('--names')
    p = sub.add_parser('changes')
    p.add_argument('before')
    p.add_argument('--why')
    p = sub.add_parser('take')
    p.add_argument('folder', type=Path)
    p.add_argument('le')
    p.add_argument('kodi')
    p.add_argument('logs', type=Path)
    p.add_argument('--before', required=True)
    p.add_argument('--why')
    p = sub.add_parser('check')
    p.add_argument('census', type=Path)
    p.add_argument('le')
    p.add_argument('kodi')
    p.add_argument('logs', type=Path)
    p = sub.add_parser('reference')
    p.add_argument('new')
    p.add_argument('le')
    p.add_argument('inventory', type=Path)
    p.add_argument('logs', nargs='+')
    opts = parser.parse_args()
    return dict(tree=tree, changes=changes, take=take, check=check, reference=reference)[opts.command](opts)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (Problem, OSError, ValueError, KeyError) as error:
        print('PROBLEM: %s' % error)
        sys.exit('CENSUS FAILED')
