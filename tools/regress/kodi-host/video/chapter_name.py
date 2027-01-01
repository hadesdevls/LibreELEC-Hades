#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""chapter_name.py <Kodi source>: the name of a chapter as it is shown (video/ChapterName.h), and who shows it.

The skins, the window of the bookmarks and the phones ask that one place; what another program reads is the name of the
file. Each of the changes listed below must be seen."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'ux'))
from episode_ending import CONVERTER  # noqa: E402

HEADER = 'video/ChapterName.h'
CHANGES = (
    ('text.size() || OnlyCounts(text)', 'text.size()'),
    ('text.empty() || Time(text, true) == text.size() || ', 'text.empty() || '),
    ("(digits.size() != 4 || (digits.front() != '1' && digits.front() != '2'))", 'true'),
    ("(digits.front() != '1' && digits.front() != '2')", "digits.front() != '1'"),
    ('(alsoMinutes ? 1 : 2)', '1'),
    ('(alsoMinutes ? 1 : 2)', '2'),
    ('    at += 1 + Digits(text.substr(at + 1));\n', '    ;\n'),
    ('rest.size() == all.size() ||\n', ''),
    ('(needsSign || (IsDigit(rest.front()) && !parts))', 'needsSign'),
    ('(needsSign || (IsDigit(rest.front()) && !parts))', '(IsDigit(rest.front()) && !parts)'),
    ('IsDigit(rest.front()) && !parts', 'IsDigit(rest.front())'),
    ('      (needsSign && !sign) || ', '      '),
    (" || (!sign && rest.front() >= 'a' && rest.front() <= 'z')", ''),
    ("!sign && rest.front() >= 'a'", "rest.front() >= 'a'"),
    ("  if (rest.size() > 2 && rest.front() == '(' && rest.find(')') == rest.size() - 1)\n", '  if (false)\n'),
    ('"–", "—", ', ''),
    ('static_cast<unsigned char>(after.back()) < 0x80', 'false'),
    (' && isLetter(rest[size]) && static_cast<unsigned char>(after.back()) < 0x80', ' && false'),
    ('return name ? name : rest;', 'return name;'),
    ('blank = one == " " || one == "\\t" || one == "\\u3000";', 'blank = one == " ";'),
    ('at == 0 && digits < 4', 'digits < 4'),
    ('all.find_first_not_of("#(["), at)', 'size_t{0}, at)'),
    ('all.find_last_not_of(".:)]") + 1', 'all.size()'),
    ('== number)\n', '> 0)\n'),
    ('rest = After(after, true);', 'rest = After(after);'),
    ('!rest && digits <= 4', '!rest'),
    (' && !(first.empty() && last.empty())', ''),
    ('word == first && ', ''),
    ('rest = AfterWord(after, last);', 'rest = After(after);'),
    ('"chapter", "chap", "ch", "kapitel"', '"chapters", "chap", "ch", "kapitel"'),
    ('word == "第"', 'false'),
)
#: Who asks for it, and who does not
SHOWN = {
    'guilib/guiinfo/PlayerGUIInfo.cpp': 1,
    'video/dialogs/GUIDialogVideoBookmarks.cpp': 1,
    'network/hadesweb/HadesWeb.cpp': 1,
    'network/hadesweb/ChapterList.h': 0,
    'interfaces/json-rpc/PlayerOperations.cpp': 0,
    'windows/HomeFollows.cpp': 0,
}


def run(xbmc, change=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in (HEADER, 'utils/FoldText.h', 'utils/FoldText.cpp'):
            text = (xbmc / name).read_text(encoding='utf-8')
            if change and name == HEADER:
                if text.count(change[0]) != 1:
                    raise ValueError(f'expected once: {change[0]!r}')
                text = text.replace(*change)
            (work / name).parent.mkdir(exist_ok=True)
            (work / name).write_text(text, encoding='utf-8')
        (work / 'utils/CharsetConverter.h').write_text(CONVERTER)
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-w' if change else '-Werror', '-Wno-deprecated-declarations',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', work,
                        Path(__file__).with_name('chapter_name_test.cpp'), work / 'utils/FoldText.cpp', '-o', work / 'names'], check=True)
        got = subprocess.run([work / 'names'], capture_output=True, text=True, timeout=60)
        return got.returncode, got.stdout + got.stderr


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() / 'xbmc'
    code, said = run(root)
    print(said, end='')
    for name, times in SHOWN.items():
        if (got := (root / name).read_text(encoding='utf-8').count('VIDEO::ChapterName(')) != times:
            print(f'{name}: the name that is shown is asked for {got} times, not {times}')
            code = 1
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: run(root, change)[0] != 0, CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('Not caught:', change, file=sys.stderr)
    print(f'Changes caught: {sum(caught)}/{len(caught)}')
    sys.exit(code or not all(caught))
