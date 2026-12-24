#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check source order and settings round trips without starting Kodi."""

from pathlib import Path
import subprocess
import sys
import tempfile


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        exe = work / 'home_pins'
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I', Path(sys.argv[1]).resolve() / 'xbmc',
                        Path(__file__).resolve().with_suffix('.cpp'), '-o', exe],
                       check=True, cwd=work)
        sys.exit(subprocess.run([exe], cwd=work, timeout=15).returncode)
