#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check source order and settings round trips without starting Kodi."""

from pathlib import Path
import subprocess
import sys
import tempfile


def build(windows, work, edits={}):
    """Compile the checks, with the changes of a mutant (home_sources_mutants.py)."""
    if edits:
        source = (windows / 'HomePins.h').read_text()
        for old, new in edits['windows/HomePins.h']:
            if source.count(old) != 1:
                raise ValueError(f'windows/HomePins.h: expected once: {old!r}')
            source = source.replace(old, new)
        (work / 'windows').mkdir()
        (work / 'windows/HomePins.h').write_text(source)
    exe = work / 'home_pins'
    subprocess.run(['g++', '-std=c++20', '-O0' if edits else '-O1', '-Wall', '-Wextra', '-w' if edits else '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-I', work, '-I', windows.parent,
                    Path(__file__).resolve().with_suffix('.cpp'), '-o', exe],
                   check=True, cwd=work)
    return exe


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        program = build(Path(sys.argv[1]).resolve() / 'xbmc/windows', Path(folder))
        sys.exit(subprocess.run([program], timeout=15).returncode)
