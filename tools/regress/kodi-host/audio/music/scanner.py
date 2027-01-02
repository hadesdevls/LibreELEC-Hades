#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Kodi's scan of the music folders, with a share, a tag reader and a library that can fail at any point.

scanner.py <kodi tree>: takes the methods from MusicInfoScanner.cpp and their members from its header, builds them with
scanner.cpp and runs it.
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path


def one(pattern, text, what):
    found = re.findall(pattern, text, re.M | re.S)
    if len(found) != 1:
        raise ValueError('%d definitions of %s' % (len(found), what))
    return found[0]


def build(tree, work):
    folder = tree / 'xbmc/music/infoscanner'
    source, header = (folder / 'MusicInfoScanner.cpp').read_text(), (folder / 'MusicInfoScanner.h').read_text()
    names = ['DoScan', 'ScanTags', 'RetrieveMusicInfo', 'Start']
    members = [one(r'^  [^\n]*\bRetrieveMusicInfo\([^;]*;', header, 'RetrieveMusicInfo')]
    if 'RetryLater' in header:
        names.append('RetryLater')
        members.append(one(r'^  void RetryLater\([^;]*;', header, 'RetryLater'))
    if 'IsStopping' in header:
        names.append('IsStopping')
        members += [one(r'^  bool IsStopping\(\);', header, 'IsStopping'), one(r'^  bool m_unanswered[^;]*;', header, 'm_unanswered')]
    members.append(one(r'(?:^  enum class DirectoryState\n  \{.*?^  \};\n)?^  [^\n]* m_seenPaths;', header, 'm_seenPaths'))
    methods = [one(r'^[^\n]*\bCMusicInfoScanner::' + n + r'\(.*?^}', source, n) for n in names]
    loop = one(r'^      bool commit = true;\n.*?(?=^      if \(commit\))', source, 'the loop over the folders')
    methods.append('void CMusicInfoScanner::ProcessPaths()\n{\n' + loop + '      static_cast<void>(commit);\n}')
    (work / 'members.inc').write_text('\n'.join(members) + '\n')
    (work / 'scanner.inc').write_text('\n\n'.join(methods) + '\n')
    exe = work / 'scanner'
    subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror', '-pedantic',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', work,
                    Path(__file__).resolve().with_name('scanner.cpp'), '-o', exe], check=True, timeout=120)
    return exe


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as name:
        subprocess.run([build(Path(sys.argv[1]).resolve(), Path(name))], check=True, timeout=30)
