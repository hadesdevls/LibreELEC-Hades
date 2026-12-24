#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Drive the real Home controller with in-memory Kodi services and a scripted selector."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile


def callbacks(source):
    methods = []
    for name in ('OnInitWindow', 'OnDeinitWindow', 'OnAction', 'OnMessage'):
        matches = re.findall(r'^(?:bool|void) CGUIWindowHome::' + name + r'\(.*?^}$',
                             source, re.M | re.S)
        if len(matches) != 1:
            raise ValueError(f'Expected one GUIWindowHome definition of {name}')
        methods.append(matches[0])
    return '\n'.join(methods) + '\n'


def build(windows, work):
    # Only the includes for external Kodi services are replaced. Compile the
    # controller, its declarations and the stored settings implementation together.
    for name in ('HomePins.h', 'GUIWindowHome.h', 'HomeSources.cpp'):
        source = (windows / name).read_text()
        source = re.sub(r'^#include "(?!(?:GUIWindowHome|HomePins)\.h").*"$', '', source,
                        flags=re.M)
        (work / name).write_text(source)
    (work / 'callbacks.inc').write_text(callbacks((windows / 'GUIWindowHome.cpp').read_text()))
    exe = work / 'home_sources'
    subprocess.run(['g++', '-std=c++20', '-O1', '-pthread', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', work,
                    Path(__file__).resolve().with_suffix('.cpp'), '-o', exe],
                   cwd=work, check=True)
    return exe


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        exe = build(Path(sys.argv[1]).resolve() / 'xbmc/windows', Path(directory))
        subprocess.run([exe], check=True, timeout=15)
