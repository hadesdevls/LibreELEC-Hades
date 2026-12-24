#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Drive the audio position estimate with a deterministic clock and cache."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile


def methods(source):
    result = []
    for name in ('GetPlayingPts', 'GetCacheTime', 'Pause', 'Resume', 'Flush'):
        pattern = r'^(?:double|void) CAudioSinkAE::' + name + r'\(\)\n\{.*?^}$'
        method, = re.findall(pattern, source, re.M | re.S)
        result.append(method)
    return '\n\n'.join(result) + '\n'


if __name__ == '__main__':
    video = Path(sys.argv[1]).resolve() / 'xbmc/cores/VideoPlayer'
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work / 'pts.inc').write_text(methods((video / 'AudioSinkAE.cpp').read_text()))
        exe = work / 'position'
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror',
                        '-fno-sanitize-recover=all', '-fsanitize=address,undefined',
                        '-I', work, '-I', video, Path(__file__).resolve().with_suffix('.cpp'),
                        '-o', exe], cwd=work, check=True)
        sys.exit(subprocess.run([exe], cwd=work, timeout=15).returncode)
