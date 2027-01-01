#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check both directions of a prefetch position change with the build JDK."""

from pathlib import Path
import re
import subprocess
import sys


def one(pattern, source):
    parts = re.findall(pattern, source, re.M | re.S)
    if len(parts) != 1:
        raise ValueError('expected one match for ' + pattern)
    return parts[0]


def generate(java):
    locator = (java / 'org/bluray/net/BDLocator.java').read_text()
    handler = (java / 'org/videolan/media/content/playlist/Handler.java').read_text()
    code = Path(__file__).with_name('LocatorTest.java').read_text()
    methods = [one(r'^    (?:public|protected) \w+ ' + name + r'\(.*?^    }$', locator)
               for name in ('getMarkId', 'getPlayItemId', 'setMarkId', 'setPlayItemId', 'getUrl')]
    code = code.replace('/* locator */', '\n'.join(methods))
    for label, key in [('mark', 'MARK'), ('item', 'PLAYITEM')]:
        body = one('case ACTION_SEEK_' + key + r':(.*?)\n +break;', handler)
        branch = one(r'else if \(player.sourceLocator != null\) \{(.*?)\n +}', body)
        code = code.replace('/* ' + label + ' */', branch)
    return code


def check(work, jdk, label, code, mark, item):
    src = work / 'LocatorTest.java'
    src.write_text(code)
    subprocess.run([jdk / 'bin/javac', '-proc:none', '-encoding', 'UTF-8', '-d', work, src],
                   cwd=work, timeout=30, check=True)
    run = subprocess.run([jdk / 'bin/java', '-XX:-UsePerfData', '-cp', work, 'LocatorTest'],
                         cwd=work, capture_output=True, text=True, timeout=15)
    print(label, run.returncode, run.stdout.strip(), flush=True)
    if run.stderr or run.returncode != int(bool(mark or item)) or run.stdout != (
            f'after mark {mark}/27, after item {item}/27\n'):
        raise SystemExit(f'{label}: unexpected result {run.stderr[:300]}')


if __name__ == '__main__':
    tree, work, jdk = map(Path, sys.argv[1:])
    source = generate(tree)
    check(work, jdk, 'locator', source, 0, 0)
    for field, after_mark, after_item in [('playItem', 27, 0), ('mark', 0, 27)]:
        guard = '(id >= -1) && (id != ' + field + ')'
        if source.count(guard) != 1:
            raise SystemExit('missing guard for ' + field)
        check(work, jdk, 'retain-' + field, source.replace(guard, guard.replace('-1', '0')),
              after_mark, after_item)
    print('ALL PASSED: 54 locator checks and 2 negative controls')
