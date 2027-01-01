# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""A few files of Kodi, built with the stand-ins of a check in C++, as they are and with each of a list of changes."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile


def built(tree, files, harness, change=None, also=None):
    """What the check says. Of the files, only what they include of the system is kept: the rest is in the check"""
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in files:
            text = (tree / 'xbmc' / name).read_text()
            if change and change[0] == name:
                if text.count(change[1]) != 1:
                    raise ValueError(f'{name}: expected once: {change[1]!r}')
                text = text.replace(change[1], change[2])
            (work / Path(name).name).write_text(re.sub(r'(?m)^#include ".*\n', '', text))
        shutil.copy(harness, work / 'check.cpp')
        made = subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++20', '-O1', '-Wno-unused', '-fsanitize=address,undefined',
                               '-fno-sanitize-recover=all', 'check.cpp', '-o', 'check'], cwd=work, capture_output=True, text=True)
        if made.returncode:
            return None, made.stderr
        try:
            said = subprocess.run([work / 'check'], capture_output=True, text=True, timeout=60)
        except subprocess.TimeoutExpired:
            return False, 'it does not end'
        good = said.returncode == 0
        if good and also:
            good = also(work / 'check')
        return good, said.stdout + said.stderr


def run(files, changes, harness, also=None):
    tree = Path(sys.argv[1])
    good, said = built(tree, files, harness, also=also)
    print(said.strip()[-4000:])
    if not good:
        sys.exit(1)
    with ThreadPoolExecutor(int(os.environ.get('JOBS', 8))) as pool:
        results = list(pool.map(lambda change: built(tree, files, harness, change, also), changes))
    caught = 0
    for change, (good, said) in zip(changes, results):
        if good is None:
            print(f'IT IS NO PROGRAM: {change[1]!r} -> {change[2]!r}\n{said[:600]}')
        elif good:
            print(f'NOT SEEN: {change[0]}: {change[1]!r} -> {change[2]!r}')
        else:
            caught += 1
    print(f'Changes caught: {caught}/{len(changes)}')
    sys.exit(caught != len(changes))
