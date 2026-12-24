#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Verify the music player and tag loader fallback paths without loading add-ons."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path


def factories(xbmc):
    methods = []
    for path, signatures in (
        ('cores/paplayer/CodecFactory.cpp', ['ICodec* CodecFactory::CreateCodec',
                                           'ICodec* CodecFactory::CreateCodecDemux']),
        ('music/tags/MusicInfoTagLoaderFactory.cpp',
         ['IMusicInfoTagLoader* CMusicInfoTagLoaderFactory::CreateLoader']),
    ):
        text = (xbmc / path).read_text()
        for signature in signatures:
            match, = re.findall('^' + re.escape(signature) + r'\(.*?^}', text, re.M | re.S)
            methods.append(match)
    return '\n'.join(methods) + '\n'


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work / 'factory.inc').write_text(factories(Path(sys.argv[1]).resolve() / 'xbmc'))
        exe = work / 'factory'
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror',
                        '-fno-sanitize-recover=all', '-fsanitize=address,undefined',
                        '-DHAS_OPTICAL_DRIVE', '-I', work, Path(__file__).with_suffix('.cpp').resolve(),
                        '-o', exe], check=True, cwd=work)
        sys.exit(subprocess.run([exe], timeout=15, cwd=work).returncode)
