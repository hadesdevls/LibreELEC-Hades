#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""home_find.py <Kodi source>: what the search of Hades finds for a few words, and in which order.

windows/HomeFind.h of the source, with its utils/FoldText.cpp. Each of the changes listed below must make the same
checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from home_first import CONVERTER  # noqa: E402

FIND, FOLD = 'windows/HomeFind.h', 'utils/FoldText.cpp'
EITHER = '''title == Match::NONE   ? other
                  : other == Match::NONE ? title
                                         : std::min(title, other)'''
CHANGES = (
    (FIND, EITHER, 'title'),
    (FIND, EITHER, 'std::max(title, other)'),
    (FIND, '-name.weight', 'name.weight'),
    (FIND, 'found.apart < 2 ? name.title.size() : 0,', '0,'),
    (FIND, 'found.apart < 2 ? name.title.size() : 0,', 'name.title.size(),'),
    (FIND, 'std::tuple(found.apart, found.match, ', 'std::tuple(found.apart, '),
    (FIND, 'std::tuple(found.apart, ', 'std::tuple('),
    (FIND, '    if (!names[i].alias && !apart)\n      match = title;\n    else if', '    if'),
    (FIND, 'else if (apart && match == Match::NONE && ', 'else if (match == Match::NONE && '),
    (FIND, 'name.title + L\' \' + name.other', 'name.title + name.other'),
    (FIND, '      apart = 2;\n', ''),
    (FIND, 'if (match == Match::NONE && !names[i].about.empty())', 'if (!names[i].about.empty())'),
    (FIND, 'both() + L\' \' + names[i].about', 'names[i].about'),
    (FIND, '!names[i].alias && title == Match::NONE', 'title == Match::NONE'),
    (FIND, 'std::min(limit, found.size())', 'found.size()'),
    (FIND, 'added && all.size() < limit; ++turn', 'added && turn < 1; ++turn'),
    (FIND, 'if (all.size() < limit && !key.empty()', 'if (!key.empty()'),
    (FIND, ' && !key.empty()', ''),
    (FIND, ' && std::ranges::find(folded, key) == folded.end()', ''),
    (FIND, 'std::ranges::find(folded, key) == folded.end()', 'std::ranges::find(all, group[turn]) == all.end()'),
    (FIND, '!(m_viewer == viewer) || ', ''),
    (FIND, ' || now - m_read >= m_time', ''),
    (FIND, 'now - m_read >= m_time', 'now - m_read > m_time'),
    (FIND, '      m_read = now;\n', ''),
    (FIND, '      m_viewer = viewer;\n', ''),
    (FIND, 'm_given ? m_pieces.empty() : waits && !m_ended', 'waits && !m_ended'),
    (FIND, 'm_given ? m_pieces.empty() : waits && !m_ended', 'm_pieces.empty()'),
    (FIND, 'waits && !m_ended', 'waits'),
    (FIND, 'waits && !m_ended', '!m_ended'),
    (FIND, 'return std::exchange(m_pieces, {});', 'return m_pieces;'),
)


def run(tree, change=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in (FIND, FOLD, 'utils/FoldText.h'):
            text = (tree / 'xbmc' / name).read_text()
            if change and change[0] == name:
                if text.count(change[1]) != 1:
                    raise ValueError(f'{name}: expected once: {change[1]!r}')
                text = text.replace(change[1], change[2])
            (work / name).parent.mkdir(exist_ok=True)
            (work / name).write_text(text)
        (work / 'utils/CharsetConverter.h').write_text(CONVERTER)
        shutil.copy(Path(__file__).with_name('home_find.cpp'), work)
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I.', 'home_find.cpp', FOLD, '-o', 'find'], check=True, cwd=work)
        return subprocess.run([work / 'find'], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    got = run(tree)
    print(got.stdout + got.stderr, end='')
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: run(tree, change).returncode != 0, CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('Not caught:', change, file=sys.stderr)
    print(f'Changes caught: {sum(caught)}/{len(caught)}')
    sys.exit(got.returncode or not all(caught))
