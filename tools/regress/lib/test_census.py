#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""census.py on a small bench of two groups: what it accepts, and each thing that it has to refuse."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

BENCH = Path(__file__).resolve().parent.parent
KODI = 'b' * 40
ONE = '''#!/bin/bash
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init one
STAGES="alpha beta"
MUT="$RG_PY $HERE/mutate.py"
mutants() {
  local list=$RG_W/list name t want
  $MUT list "$@" > "$list"
  while read -r name t want; do rg_item "$t.mut.$name" PASSED "caught, $want failures"; done < "$list"
}
stage_alpha() {
  local t
  for t in first second; do rg_item "$t" PASSED "$(python3 "$HERE/$t.py")"; done
  if [ -z "$READY" ]; then rg_item third FAILED "not built"; return; fi
  rg_item third PASSED "$(python3 "$HERE/third_test.py")"
}
stage_beta() {
  mutants first
  rg_item "size-$(python3 "$HERE/size.py")" PASSED "12 of 12 cases"
}
rg_main "$STAGES" "$@"
'''
TWO = '''#!/bin/bash
. "$(dirname "$0")/../lib/regress.sh"
rg_init two
stage_only() { rg_item whole PASSED "ALL PASSED; 7 checks"; }
rg_main "only" "$@"
'''
MUTATE = '''import sys
T = [('early', 'first', 2), ('late', 'first', 1)]
print('\\n'.join('%s %s %d' % r for r in T if not sys.argv[2:] or r[1] in sys.argv[2:]))
'''
ROWS = {'one': {'alpha': [('first', '30 checks passed, 0 failed in 12 s'), ('second', '4 tests'), ('third', '9 of 9 checks')],
                'beta': [('first.mut.early', 'caught, 2 failures'), ('first.mut.late', 'caught, 1 failures'), ('size-40', '12 of 12 cases')]},
        'two': {'only': [('whole', 'ALL PASSED; 7 checks')]}}


class Census(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.top = Path(self.tmp.name)
        self.bench = self.top / 'bench'
        shutil.copytree(BENCH / 'lib', self.bench / 'lib', ignore=shutil.ignore_patterns('__pycache__', 'test_*', 'stub'))
        for name in ('census.py', 'run_partitions.py'):
            shutil.copy(BENCH / name, self.bench / name)
        self.write('run-regress.sh', 'REGRESS_GROUPS=${REGRESS_GROUPS:-"one two"}\n')
        self.write('README.md', '`lib/gles_shim.py` `lib/menu_line.py`\n')
        self.write('update/negative.py', '')
        self.write('one/run-one.sh', ONE)
        self.write('one/mutate.py', MUTATE)
        self.write('one/third_test.py', '')
        self.write('two/run-two.sh', TWO)
        self.env = dict(os.environ, GIT_CONFIG_GLOBAL='/dev/null', GIT_CONFIG_SYSTEM='/dev/null', GIT_AUTHOR_NAME='t', GIT_AUTHOR_EMAIL='t@t',
                        GIT_COMMITTER_NAME='t', GIT_COMMITTER_EMAIL='t@t')
        self.git('init', '-q')
        self.le = self.commit()
        self.rows = json.loads(json.dumps(ROWS))
        self.before = self.top / 'before.json'
        self.save_before({g: {s: ['%s/%s' % (g, n) for n, _ in v] for s, v in st.items()} for g, st in self.rows.items()},
                         {'one/first': ['30 check'], 'one/second': ['4 test'], 'two/whole': ['7 check']})

    def write(self, name, text):
        p = self.bench / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)

    def edit(self, name, old, new):
        text = (self.bench / name).read_text()
        self.assertEqual(text.count(old), 1, old)
        self.write(name, text.replace(old, new))
        self.le = self.commit()

    def git(self, *args):
        return subprocess.run(['git', '-C', self.bench, *args], env=self.env, capture_output=True, text=True, check=True).stdout.strip()

    def commit(self):
        self.git('add', '-A')
        self.git('-c', 'commit.gpgsign=false', 'commit', '-q', '-m', 'x')
        return self.git('rev-parse', 'HEAD')

    def save_before(self, inventory, checks):
        self.before.write_text(json.dumps(dict(source=[self.le], inventory=inventory, checks=checks)))

    def run_logs(self, rows=None, le=None):
        folder = self.top / 'logs'
        shutil.rmtree(folder, ignore_errors=True)
        for group, stages in (rows or self.rows).items():
            le = le or self.le
            text = ['run-%s.sh all, 2026-12-22T00:00:00Z; LibreELEC %s %s; Kodi %s %s' % (group, le, le, KODI, KODI)]
            for stage, items in stages.items():
                text += ['REGRESS-STAGE %s START' % stage]
                text += [i if isinstance(i, str) else 'REGRESS-ITEM %s/%s: %s | %s' % (group, i[0], i[2] if len(i) > 2 else 'PASSED', i[1]) for i in items]
                text += ['REGRESS-STAGE %s END' % stage, 'stage %s: 1 s' % stage]
            (folder / group / 'logs').mkdir(parents=True)
            (folder / group / 'logs/run.log').write_text('\n'.join(text) + '\n')
        return folder

    def census(self, *args):
        r = subprocess.run([sys.executable, '-I', '-B', str(self.bench / 'census.py'), *map(str, args)], env=self.env,
                           capture_output=True, text=True, check=False)
        return r.returncode, r.stdout + r.stderr

    def refused(self, got, *says):
        self.assertEqual(got[0], 1, got[1])
        self.assertIn('CENSUS FAILED', got[1])
        for text in says:
            self.assertIn(text, got[1])

    def take(self, why=None):
        shutil.rmtree(self.top / 'new', ignore_errors=True)
        more = []
        if why is not None:
            (self.top / 'why').write_text(why)
            more = ['--why', self.top / 'why']
        return self.census('take', self.top / 'new', self.le, KODI, self.top / 'logs', '--before', self.before, *more)

    # ---- the declarations
    def test_tree(self):
        code, out = self.census('tree')
        self.assertEqual(code, 0, out)
        self.assertIn('2 groups, 3 stages', out)

    def test_tree_names(self):
        code, out = self.census('tree', '--names', self.top / 'names')
        self.assertEqual(code, 0, out)
        self.assertEqual(json.loads((self.top / 'names').read_text()),
                         {'one': {'alpha': ['first', 'second', 'third'], 'beta': ['first.mut.early', 'first.mut.late', 'size-*']},
                          'two': {'only': ['whole']}})

    def test_stage_that_nobody_calls(self):
        self.edit('one/run-one.sh', 'stage_beta() {', 'stage_gamma() { rg_item lone PASSED "1 check"; }\nstage_beta() {')
        self.refused(self.census('tree'), 'nobody calls: gamma')

    def test_stage_without_its_function(self):
        self.edit('one/run-one.sh', 'STAGES="alpha beta"', 'STAGES="alpha beta gamma"')
        self.refused(self.census('tree'), 'no function: gamma')

    def test_stage_without_a_case(self):
        self.edit('two/run-two.sh', '{ rg_item whole PASSED "ALL PASSED; 7 checks"; }', '{ echo nothing; }')
        self.refused(self.census('tree'), 'the stage only gives no case')

    def test_mutant_that_no_stage_runs(self):
        self.edit('one/mutate.py', "('late', 'first', 1)", "('late', 'first', 1), ('lost', 'second', 1)")
        self.refused(self.census('tree'), 'no stage runs the mutant lost of second')

    def test_test_that_nobody_names(self):
        self.write('one/fourth_test.py', '')
        self.refused(self.census('tree'), 'one/fourth_test.py: no file of the bench names it')

    def test_runner_out_of_the_groups(self):
        self.write('three/run-three.sh', '')
        self.refused(self.census('tree'), 'three/run-three.sh: not a group')
        self.write('README.md', '`lib/gles_shim.py` `lib/menu_line.py`; run-three.sh, by hand\n')
        self.assertEqual(self.census('tree')[0], 0)

    # ---- before a run
    def test_changes(self):
        self.assertEqual(self.census('changes', self.before)[0], 0)
        self.edit('one/mutate.py', "('late', 'first', 1)", "('tardy', 'first', 1)")
        self.refused(self.census('changes', self.before), 'gone since then: one/first.mut.late (stage beta); last commit that touched its name: ')
        (self.top / 'why').write_text('renamed one/first.mut.late one/first.mut.tardy | it says what it does\n')
        code, out = self.census('changes', self.before, '--why', self.top / 'why')
        self.assertEqual(code, 0, out)
        (self.top / 'why').write_text('renamed one/first.mut.late one/first.mut.latest | it says what it does\n')
        self.refused(self.census('changes', self.before, '--why', self.top / 'why'), 'gone since then', 'explains nothing')

    # ---- a complete run
    def test_take_and_check(self):
        self.run_logs()
        code, out = self.take()
        self.assertEqual(code, 0, out)
        data = json.loads((self.top / 'new/census.json').read_text())
        self.assertEqual(data['checks']['one/first'], ['30 check', '0 failed'][:len(data['checks']['one/first'])])
        self.assertEqual(data['checks']['one/third'], ['9/9 check'])
        self.assertEqual(json.loads((self.top / 'new/inventory.json').read_text()), data['inventory'])
        census = self.top / 'new/census.json'
        self.rows['one']['alpha'][0][1] = '30 checks passed, 0 failed in 47 s'
        code, out = self.census('check', census, self.le, KODI, self.run_logs())
        self.assertEqual(code, 0, out)
        self.rows['one']['alpha'][0][1] = '29 checks passed, 0 failed in 47 s'
        self.refused(self.census('check', census, self.le, KODI, self.run_logs()), 'one/first: 29 check')
        self.rows['one']['alpha'][0][1] = '31 checks passed, 0 failed in 47 s'
        self.refused(self.census('check', census, self.le, KODI, self.run_logs()), 'one/first: 31 check')

    def test_check_other_cases(self):
        self.run_logs()
        self.assertEqual(self.take()[0], 0)
        census, whole = self.top / 'new/census.json', json.dumps(self.rows)
        del self.rows['one']['beta'][1]
        self.refused(self.census('check', census, self.le, KODI, self.run_logs()), 'one/first.mut.late: gone')
        self.rows = json.loads(whole)
        self.rows['one']['alpha'].append(['extra', '1 check'])
        self.refused(self.census('check', census, self.le, KODI, self.run_logs()), 'one/extra: not in the census')
        self.rows = json.loads(whole)
        self.rows['one']['alpha'].reverse()
        self.refused(self.census('check', census, self.le, KODI, self.run_logs()), 'in another order')
        self.rows = json.loads(whole)
        self.edit('one/run-one.sh', '. "$HERE/../lib/regress.sh"', '. "$HERE/../lib/regress.sh" # the same')
        with (self.bench / 'lib/shell_names.py').open('a') as f:
            f.write('# another reader\n')
        self.le = self.commit()
        self.refused(self.census('check', census, self.le, KODI, self.run_logs()), 'lib/shell_names.py is not the reader of the census')

    def test_case_that_disappeared(self):
        # (a declared one that did not run; then one taken out of the runner too)
        del self.rows['one']['alpha'][1]
        self.run_logs()
        self.refused(self.take(), 'one/second (stage alpha, line', 'declared, and it did not run', 'gone since then: one/second')
        self.edit('one/run-one.sh', 'for t in first second;', 'for t in first;')
        self.run_logs()
        self.refused(self.take(), 'gone since then: one/second (stage alpha)')
        code, out = self.take('gone one/second | the part it tried is not in the product\n')
        self.assertEqual(code, 0, out)
        self.assertIn('gone    one/second | the part it tried', (self.top / 'new/changes.txt').read_text())

    def test_fewer_checks(self):
        self.rows['two']['only'][0][1] = 'ALL PASSED; 6 checks'
        self.run_logs()
        self.refused(self.take(), 'fewer checks: two/whole: 6 check, before 7 check')
        self.assertEqual(self.take('# why\nfewer two/whole | one was there twice\n')[0], 0)
        self.rows['two']['only'][0][1] = 'ALL PASSED'
        self.run_logs()
        self.refused(self.take(), 'fewer checks: two/whole: no count, before 7 check')

    def test_reasons(self):
        self.run_logs()
        self.refused(self.take('gone one/second | it is still there\n'), 'the reason of line 1 (gone one/second) explains nothing')
        self.refused(self.take('gone one/second\n'), 'line 1: not ')

    def test_case_that_nobody_declares(self):
        self.rows['one']['alpha'].append(['extra', '1 check'])
        self.run_logs()
        self.refused(self.take(), 'one/extra (stage alpha): no line of the runner gives a case of this name')

    def test_run_that_did_not_pass(self):
        whole = json.dumps(self.rows)
        self.rows['one']['alpha'][1].append('FAILED')
        self.run_logs()
        self.refused(self.take(), 'one/second FAILED')
        self.rows = json.loads(whole)
        self.rows['two']['only'][0].append('NOT-RUN')
        self.run_logs()
        self.refused(self.take(), 'two/whole NOT-RUN')
        self.rows = json.loads(whole)
        del self.rows['one']['beta']
        self.run_logs()
        self.refused(self.take(), 'stage beta did not run')
        self.rows = json.loads(whole)
        del self.rows['two']
        self.run_logs()
        self.refused(self.take(), 'no log of the group two')

    def test_run_of_another_tree(self):
        self.run_logs(le='c' * 40)
        self.refused(self.take(), 'one: not a whole run of')
        self.run_logs()
        self.write('one/third_test.py', '# changed\n')
        self.refused(self.take(), 'or has changes')

    def test_reference(self):
        self.save_before(json.loads(self.before.read_text())['inventory'], {})
        inventory = self.top / 'inventory.json'
        inventory.write_text(json.dumps(json.loads(self.before.read_text())['inventory']))
        self.rows['one']['alpha'][1].append('FAILED')
        logs = self.run_logs()
        code, out = self.census('reference', self.top / 'ref.json', self.le, inventory, logs / 'one/logs/run.log', logs / 'two/logs/run.log')
        self.assertEqual(code, 0, out)
        self.assertIn('7 cases, 6 with the line of a run that passed', out)
        self.assertNotIn('one/second', json.loads((self.top / 'ref.json').read_text())['checks'])


if __name__ == '__main__':
    unittest.main()
