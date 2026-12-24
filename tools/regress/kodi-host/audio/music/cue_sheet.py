#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The files that a cue sheet names, matched with the listing of their folder.

cue_sheet.py <kodi tree>: builds Kodi's own reader and filter with cue_sheet.cpp and runs them.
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
    source, header = ((tree / 'xbmc/CueDocument').with_suffix(e).read_text() for e in ('.cpp', '.h'))
    items = (tree / 'xbmc/FileItemList.cpp').read_text()
    form = one(r'^class CCueDocument\n.*?^};\n', header, 'CCueDocument').replace('private:', '')
    # what turns the tracks into songs needs the tags and is not used here
    form = re.sub(r'^  (?:void GetSongs|void AppendSongs|bool LoadTracks|static KODI::)[^;]*;\n', '', form, flags=re.M)
    form = form.replace('class CCueDocument\n{', 'class CCueDocument\n{\npublic:').replace('class CCueTrack', 'struct CCueTrack')
    readers = [one(r'^class ' + n + r'\n.*?^};\n', source, n) for n in ('CueReader', 'BufferReader : public CueReader')]
    names = ('ParseFile', 'UpdateMediaFile', 'GetMediaFiles', 'Clear', 'Parse', 'ExtractInfo', 'ExtractTimeFromIndex',
             'ExtractNumericInfo') + (('ResolvePath',) if 'ResolvePath' in header else ())
    methods = [one(r'^[a-z:]+ CCueDocument::' + n + r'\(.*?^}\n', source, n) for n in names]
    (work / 'document.inc').write_text('\n'.join([form] + readers))
    find = re.findall(r'^(?:///?!? [^\n]*\n)*std::shared_ptr<CFileItem> FindCueMedia\(.*?^}\n', items, re.M | re.S)
    (work / 'filter.inc').write_text('CCueDocument::~CCueDocument() = default;\n' + '\n'.join(
        methods + find + [one(r'^void CFileItemList::FilterCueItems\(\)\n.*?^}\n', items, 'FilterCueItems')]))
    exe = work / 'cue'
    subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-I', work, Path(__file__).resolve().with_name('cue_sheet.cpp'),
                    '-o', exe], check=True, timeout=120)
    return exe


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as name:
        subprocess.run([build(Path(sys.argv[1]).resolve(), Path(name))], check=True, timeout=30)
