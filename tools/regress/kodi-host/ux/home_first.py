#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What there is to go on watching, the rows of the first page of Home and how names are compared, without Kodi."""

from pathlib import Path
import subprocess
import sys
import tempfile

FILES = ('windows/HomeNext.h', 'windows/HomeRows.h', 'windows/HomePins.h', 'windows/HomeCatalogue.h', 'utils/FoldText.h', 'utils/FoldText.cpp')
# What it takes of Kodi: from and to UTF-8
CONVERTER = '''#pragma once
#include <codecvt>
#include <locale>
#include <string>
struct Converter
{
  std::wstring_convert<std::codecvt_utf8<wchar_t>> convert;
  bool utf8ToW(const std::string& from, std::wstring& to, bool) { to = convert.from_bytes(from); return true; }
  bool wToUTF8(const std::wstring& from, std::string& to) { to = convert.to_bytes(from); return true; }
};
inline Converter g_charsetConverter;
'''


def build(windows, work, edits={}):
    """Compile the checks, with the changes of a mutant (home_sources_mutants.py)."""
    for name in FILES:
        source = (windows.parent / name).read_text()
        for old, new in edits.get(name, ()):
            if source.count(old) != 1:
                raise ValueError(f'{name}: expected once: {old!r}')
            source = source.replace(old, new)
        (work / name).parent.mkdir(exist_ok=True)
        (work / name).write_text(source)
    (work / 'utils/CharsetConverter.h').write_text(CONVERTER)
    exe = work / 'home_first'
    subprocess.run(['g++', '-std=c++20', '-O0' if edits else '-O1', '-Wall', '-Wextra', '-w' if edits else '-Werror',
                    '-Wno-deprecated-declarations', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', work,
                    Path(__file__).resolve().with_suffix('.cpp'), work / 'utils/FoldText.cpp', '-o', exe],
                   check=True, cwd=work)
    return exe


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        program = build(Path(sys.argv[1]).resolve() / 'xbmc/windows', Path(folder))
        sys.exit(subprocess.run([program], timeout=30).returncode)
