#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Read the times of INDEX 01 with the function of the CUE reader itself."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        text = (Path(sys.argv[1]).resolve() / 'xbmc/CueDocument.cpp').read_text()
        reader, = re.findall(r'^int CCueDocument::ExtractTimeFromIndex\(.*?^}', text, re.M | re.S)
        (work / 'cueindex.inc').write_text(reader + '\n')
        exe = work / 'cueindex'
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror',
                        '-fno-sanitize-recover=all', '-fsanitize=address,undefined',
                        '-I', work, Path(__file__).with_suffix('.cpp').resolve(), '-o', exe],
                       check=True, cwd=work)
        sys.exit(subprocess.run([exe], timeout=15, cwd=work).returncode)
