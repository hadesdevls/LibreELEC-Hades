# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# noble.py: the library of the page is its author's, line by line, but for how each file finds the others; and what it
# does not know stops the build. usage: noble_check.py <noble.py> <curves> <ciphers> <hashes> <folder to write in>
import os
import re
import shutil
import subprocess
import sys

maker, curves, ciphers, hashes, work = sys.argv[1:6]
folders = {'curves': curves, 'ciphers': ciphers, 'hashes': hashes}
checks = failed = 0


def check(good, what):
    global checks, failed
    checks += 1
    if not good:
        failed += 1
        print('FAIL: ' + what)


def run(name, **other):
    out = os.path.join(work, name)
    done = subprocess.run([sys.executable, '-I', '-B', maker, *(other.get(p, folders[p]) for p in folders), out],
                          capture_output=True, text=True)
    return out, done


def code(path):
    """The lines of a file of the author without its imports, and with what it exports as a name of its own"""
    lines, comment = [], False
    with open(path, encoding='utf-8', newline='') as f:
        for line in f.read().split('\n'):
            if not comment and re.match(r'(import|export) \{', line):
                check(line.endswith(';'), '%s: an import of several lines' % path)
                continue
            if not comment and line.startswith('export '):
                line = line[len('export '):]
            comment = '/*' in line and '*/' not in line.rsplit('/*', 1)[1] or comment and '*/' not in line
            lines.append(line)
    return [line for line in lines if line]


out, done = run('noble.js')
check(done.returncode == 0, 'it is made: %s' % (done.stdout + done.stderr).strip())
with open(out, encoding='utf-8', newline='') as f:
    text = f.read()
blocks = re.findall(r'(?m)^// ---- @noble/(\w+)/(\S+)\nconst (\w+) = \(\(\) => \{\n((?:const \{ [^\n]* \} = \w+;\n)*)([\s\S]*?)\n'
                    r'return \{ ([^\n]*) \};\n\}\)\(\);$', text)
check(len(blocks) == 19, 'files: %d' % len(blocks))
given = {}
for package, path, name, taken, body, gives in blocks:
    check([line for line in body.split('\n') if line] == code(os.path.join(folders[package], path)),
          '%s/%s is not its author\'s' % (package, path))
    for what, of in re.findall(r'const \{ ([^\n]*) \} = (\w+);', taken):
        check(all(w.split(':')[0] in given.get(of, ()) for w in what.split(', ')), '%s/%s takes %s of %s' % (package, path, what, of))
    given[name] = gives.split(', ')
ends = re.sub(r'(?m)^// ---- @noble/[\s\S]*?\nreturn \{ [^\n]* \};\n\}\)\(\);\n', '', text).split('\n')
check(sorted(re.sub(r' = .*', '', line) for line in ends if line and not line.startswith('//')) ==
      ['export const { %s }' % w for w in ('chacha20poly1305', 'hmac', 'sha256', 'x25519')], 'what the page takes: %s' % ends)

for i, (line, says) in enumerate((("import '@other/x.js';", 'not known'), ('import "./utils.js";', 'not known'),
                                  ("import * as x from './utils.js';", 'not known'), ("import { x } from 'left-pad';", 'asks for left-pad'),
                                  ("import { x } from '@noble/post-quantum/x.js';", 'not of the three'),
                                  ("import { x } from '../../elsewhere.js';", 'not of the three'),
                                  ("const x = await import('./utils.js');", 'not known'), ('export default 1;', 'not known'),
                                  ("import { x } from './hmac.js';", 'needs itself'), ("import { x } from './gone.js';", 'is not there'))):
    changed = os.path.join(work, 'hashes-%d' % i)
    shutil.copytree(hashes, changed)
    with open(os.path.join(changed, 'hmac.js'), 'a', encoding='utf-8', newline='\n') as f:
        f.write(line + '\n')
    out, done = run('out-%d.js' % i, hashes=changed)
    check(done.returncode != 0 and says in done.stderr and not os.path.exists(out), 'it goes on with: %s (%s)' % (line, done.stderr.strip()))

print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, checks))
sys.exit(1 if failed else 0)
